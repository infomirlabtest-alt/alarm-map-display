// Карта тривог — дисплей с картой тревог Украины на ESP32-S3 (Sunton ESP32-8048S043C).
//
// Ядро 0: сетевая задача (alerts.in.ua, погода, геолокация).
// Ядро 1 (loop): тач, логика экранов, отрисовка, веб-настройки.

#include <Arduino.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <WebServer.h>
#include <WiFiManager.h>

#include "alerts.h"
#include "audio.h"
#include "buzzer.h"
#include "config.h"
#include "fonts.h"
#include "feed.h"
#include "fx.h"
#include "geo.h"
#include "lgfx_board.h"
#include "mapdata.h"
#include "names.h"
#include "netmon.h"
#include "power.h"
#include "settings.h"
#include "shared.h"
#include "timeutil.h"
#include "ui.h"
#include "weather.h"
#include "webui.h"

Shared sh;

// LovyanGFX кладёт растр каждого символа VLW-шрифта на стек (alloca w*h):
// цифра часов 150 px — ~10 КБ, больше стандартных 8 КБ стека loopTask.
SET_LOOP_TASK_STACK_SIZE(32 * 1024);

static LGFX tft;
static LGFX_Sprite canvas(&tft);
static MapData uaMap, localMap, pickMap;

// --- копии данных для отрисовки
static constexpr uint32_t DEMO_VERSION = 0xFFFFFFFE;
static AlertSnapshot alView;
static uint32_t alSeen = UINT32_MAX;
static Weather wxView;
static FxRates fxView;
static Feed feedView;
static Power powerView;
static int powerPage = 0;             // страница таблицы «все очереди»
static uint32_t netConfirmUntil = 0;  // «Змінити мережу» ждёт второго нажатия
static bool feedWorthShowing();
static uint8_t primarySrc = SRC_SIREN, activeSrc = SRC_SIREN;
static int srcHttp[SRC_COUNT] = {};
static uint32_t geoSeen = UINT32_MAX;
static int lastHttp = 0;
static uint32_t alertsOkMs = 0;
static uint32_t goodMs = 0;           // последний ответ любого источника (не сбрасывается при смене источника)
static bool noData = false;
static uint32_t simNoDataUntil = 0;   // проверка: POST /api/simnodata

// --- местоположение пользователя
static float myLat = NAN, myLon = NAN;
static int myUid = -1, myRaion = -1, myHromada = -1;
static bool myPx = false;
static float myUaX = 0, myUaY = 0, myLocX = 0, myLocY = 0;
static String myLabel;

// --- экраны
static Screen screen = SCR_CLOCK;
static Screen rot[10];
static uint8_t menuPage = MP_MAIN;
static uint8_t dragAct = MA_NONE;
static int dragLastX = 0;  // слайдер, который тянут пальцем
static int rotN = 0, rotIdx = 0;
static bool rotAlarm = false;
static uint8_t rotLevel = 0;
static uint32_t slideAt = 0, modalAt = 0, infoUntil = 0;
static String infoTitle, infoText;
static uint16_t infoBg = col::OK;
static int pickUid = -1;
static bool dirty = true;
static uint32_t lastRender = 0;

// --- события
static bool haveData = false, alarmNow = false, alarmPrev = false;
static uint8_t myLevelNow = 0, myLevelPrev = 0;
static uint32_t boostUntil = 0;
static uint8_t curBright = 0;
static uint8_t pendingWeb = 0;
static bool dataMissing = false;

static inline bool due(uint32_t now, uint32_t at) { return (int32_t)(now - at) >= 0; }
static bool isModal(Screen s) {
  return s == SCR_MENU || s == SCR_PICK_OBLAST || s == SCR_PICK_POINT || s == SCR_INFO;
}

// ============================================================ сеть (ядро 0)

static void locateAuto() {
  float lat, lon, acc;
  String src;
  if (geoLocateWifi(lat, lon, acc)) {
    src = "Wi-Fi, ±" + String((int)acc) + " м";
  } else {
    String city;
    if (!geoLocateIp(lat, lon, city)) return;
    src = "IP (" + city + ")";
  }
  ShLock l;
  if (!sh.autoLoc) return;  // пока искали, пользователь выбрал вручную
  sh.lat = lat;
  sh.lon = lon;
  sh.geoOk = true;
  sh.geoSource = src;
  sh.geoVersion++;
  sh.weatherReq = true;
}

// --- опрос источников тревог
static const char* const UA_BASE = "https://api.ukrainealarm.com/api/v3";
static const char* const SIREN_BASE = "https://siren.pp.ua/api/v3";

struct SrcPoll {
  uint32_t next = 0;      // когда опрашивать
  String lastMod;         // alerts.in.ua: If-Modified-Since
  uint64_t idx = 0;       // ukrainealarm/siren: lastActionIndex
  uint32_t fullAt = 0;    // когда последний раз забирали полный список
  void reset(uint32_t now) {
    lastMod = "";
    idx = 0;
    fullAt = 0;
    next = now;
  }
};

static uint8_t resolvePrimary(uint8_t src, const String& token, const String& key) {
  if (src != SRC_AUTO) return src;
  if (token.length()) return SRC_ALERTSINUA;
  if (key.length()) return SRC_UKRAINEALARM;
  return SRC_SIREN;
}

// Опрос одного источника. 200 — snap заполнен, 304 — без изменений, иначе ошибка.
static int pollSource(uint8_t src, SrcPoll& p, const String& token, const String& key, AlertSnapshot& snap) {
  if (src == SRC_ALERTSINUA) {
    if (token.isEmpty()) return -100;
    return fetchAlerts(token, snap, p.lastMod);
  }
  const char* base = src == SRC_UKRAINEALARM ? UA_BASE : SIREN_BASE;
  const String k = src == SRC_UKRAINEALARM ? key : String();
  if (src == SRC_UKRAINEALARM && k.isEmpty()) return -100;
  if (!uaRegionsReady() && !uaFetchRegions(base, k)) return -3;
  uint64_t idx = 0;
  const int sc = uaFetchStatus(base, k, idx);
  if (sc != 200) return sc;
  // полный список — при изменении индекса и для страховки раз в 5 минут
  if (idx == p.idx && p.fullAt && millis() - p.fullAt < 300000) return 304;
  const int code = uaFetchAlerts(base, k, snap);
  if (code == 200) {
    p.idx = idx;
    p.fullAt = millis();
  }
  return code;
}

static void netTask(void*) {
  SrcPoll poll[SRC_COUNT];
  String prevToken, prevKey;
  uint8_t prevPrimary = 255, prevActive = 255;
  uint32_t nextWeather = 0, nextGeo = 0, nextFx = 0, nextFeed = 0, nextPower = 0;
  uint8_t prevPowerRegion = 255;
  uint32_t aliveMs = millis();  // последний ответ сервера тревог (любой код HTTP)
  for (;;) {
    netBeat();
    netWatch(aliveMs);
    if (WiFi.status() != WL_CONNECTED) {
      vTaskDelay(pdMS_TO_TICKS(1000));
      continue;
    }
    const uint32_t now = millis();
    bool reloc, autoLoc, geoOk, fallback, wantFx, wantFeed, feedFast, wantPower;
    uint8_t srcSel, powerRegion;
    String token, key;
    {
      ShLock l;
      reloc = sh.relocateReq;
      sh.relocateReq = false;
      autoLoc = sh.autoLoc;
      geoOk = sh.geoOk;
      token = sh.token;
      key = sh.uaKey;
      srcSel = sh.alertSrc;
      fallback = sh.fallback;
      wantFx = sh.wantFx;
      wantFeed = sh.wantFeed;
      feedFast = sh.feedFast;
      wantPower = sh.wantPower;
      powerRegion = sh.powerRegion;
    }
    if (autoLoc && (reloc || (!geoOk && due(now, nextGeo)))) {
      nextGeo = now + GEO_RETRY_MS;
      locateAuto();
    }

    // ---- тревоги
    const uint8_t primary = resolvePrimary(srcSel, token, key);
    if (token != prevToken) poll[SRC_ALERTSINUA].reset(now);
    if (key != prevKey) poll[SRC_UKRAINEALARM].reset(now);
    prevToken = token;
    prevKey = key;
    if (primary != prevPrimary) poll[primary].reset(now);
    prevPrimary = primary;

    auto runPoll = [&](uint8_t src, bool publish) {
      if (!due(millis(), poll[src].next)) return;
      poll[src].next = millis() + ALERTS_POLL_MS;
      AlertSnapshot snap;
      const int code = pollSource(src, poll[src], token, key, snap);
      if (code > 0 || code == -100) aliveMs = millis();
      if (code == 429) poll[src].next = millis() + 60000;
      else if (code == 401 || code == 403 || code == -100) poll[src].next = millis() + 300000;
      ShLock l;
      sh.src[src].http = code;
      if (code == 200 || code == 304) sh.src[src].okMs = millis();
      if (publish && code == 200) {
        snap.source = src;
        snap.version = sh.alerts.version + 1;
        sh.alerts = std::move(snap);
      }
    };

    // основной источник: его свежие данные публикуются всегда
    runPoll(primary, true);
    int primaryHttp;
    {
      ShLock l;
      primaryHttp = sh.src[primary].http;
    }
    // резерв: основной не отвечает (или нет токена) — берём siren.pp.ua
    const bool primaryBad = primaryHttp != 0 && primaryHttp != 200 && primaryHttp != 304;
    const bool useFb = (fallback || srcSel == SRC_AUTO) && primary != SRC_SIREN && primaryBad;
    const uint8_t active = useFb ? SRC_SIREN : primary;
    if (active != prevActive && useFb) {
      poll[SRC_SIREN].reset(now);  // сразу полный список из резерва
      // основной после восстановления должен отдать полный список, а не «304 без изменений»
      poll[primary].lastMod = "";
      poll[primary].idx = 0;
      poll[primary].fullAt = 0;
    }
    prevActive = active;
    if (useFb) runPoll(SRC_SIREN, true);
    {
      ShLock l;
      sh.primary = primary;
      sh.active = active;
      sh.lastHttp = sh.src[primary].http;
      sh.alertsOkMs = sh.src[active].okMs;
    }

    netBeat();
    // ---- погода
    float lat, lon;
    bool wreq;
    {
      ShLock l;
      lat = sh.lat;
      lon = sh.lon;
      geoOk = sh.geoOk;
      wreq = sh.weatherReq;
      sh.weatherReq = false;
    }
    if (geoOk && (wreq || due(now, nextWeather))) {
      Weather w;
      if (fetchWeather(lat, lon, w)) {
        ShLock l;
        sh.weather = w;
        nextWeather = millis() + WEATHER_POLL_MS;
      } else {
        nextWeather = millis() + 60000;
      }
    }

    netBeat();
    // ---- курсы валют
    if (wantFx && due(now, nextFx)) {
      FxRates fx;
      {
        ShLock l;
        fx = sh.fx;
      }
      if (fetchFx(fx)) {
        ShLock l;
        sh.fx = fx;
        nextFx = millis() + FX_POLL_MS;
      } else {
        nextFx = millis() + 120000;
      }
    }
    netBeat();
    // ---- графики отключений света
    if (powerRegion != prevPowerRegion) nextPower = millis();
    prevPowerRegion = powerRegion;
    if (wantPower && due(millis(), nextPower)) {
      Power pw;
      if (fetchPower(powerRegion, pw)) {
        ShLock l;
        sh.power = std::move(pw);
        nextPower = millis() + POWER_POLL_MS;
      } else {
        nextPower = millis() + 120000;
      }
    }
    netBeat();
    // ---- Повітряні сили
    if (wantFeed && (due(now, nextFeed) || (feedFast && nextFeed - now > FEED_POLL_FAST_MS))) {
      Feed f;
      const bool ok = fetchFeed(f);
      if (ok) {
        ShLock l;
        sh.feed = std::move(f);
      }
      nextFeed = millis() + (ok ? (feedFast ? FEED_POLL_FAST_MS : FEED_POLL_MS) : 120000);
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

static void syncSourceSettings() {
  ShLock l;
  sh.token = settings.token;
  sh.uaKey = settings.uaKey;
  sh.alertSrc = settings.alertSrc;
  sh.fallback = settings.fallback;
  sh.wantFx = settings.slides & SL_FX;
  sh.wantFeed = settings.slides & SL_FEED;
  sh.wantPower = settings.slides & SL_POWER;
  sh.powerRegion = settings.pwRegion;
}

// ============================================================ локация

static String localMapPath(int uid) {
  if (uid == 31) uid = 14;  // Киев — на карте Киевской области
  if (uid < 0 || uid == 29 || uid == 30) return "";
  return "/maps/o" + String(uid) + ".bin";
}

static void ensureLocalMap(int uid) {
  const String p = localMapPath(uid);
  if (p.isEmpty()) {
    localMap.unload();
    return;
  }
  if (localMap.ok() && localMap.path() == p) return;
  if (!localMap.load(p.c_str())) log_w("no local map %s", p.c_str());
}

static void resolveLocation() {
  myUid = myRaion = myHromada = -1;
  myPx = false;
  myLabel = "";
  const bool byOblast = settings.locMode == LOC_OBLAST;
  if (byOblast) myUid = settings.manualUid;
  if (!isnan(myLat) && uaMap.ok() && !byOblast) {
    uaMap.geoToPx(myLat, myLon, myUaX, myUaY);
    const int i = uaMap.hitTest(myUaX, myUaY, L_OBLAST);
    if (i >= 0) {
      myUid = uaMap[i].uid;
      myPx = true;
    }
  }
  ensureLocalMap(myUid);
  if (localMap.ok() && myPx) {
    localMap.geoToPx(myLat, myLon, myLocX, myLocY);
    if (localMap.hitTest(myLocX, myLocY, L_OBLAST) < 0) {  // не внутри города Киева
      myRaion = localMap.hitTest(myLocX, myLocY, L_RAION);
      myHromada = localMap.hitTest(myLocX, myLocY, L_HROMADA);
    }
  }
  if (myHromada >= 0) myLabel = localMap[myHromada].shortName + " громада";
  else if (myRaion >= 0) myLabel = localMap[myRaion].shortName + " район";
  else if (myUid >= 0) {
    const int i = uaMap.findUid(myUid, L_OBLAST);
    if (i >= 0) myLabel = uaMap[i].name;
  }
  log_i("location: uid=%d raion=%d hromada=%d %s", myUid, myRaion, myHromada, myLabel.c_str());
}

static void applyLocationSettings() {
  ShLock l;
  if (settings.locMode == LOC_COORDS && !isnan(settings.lat) && !isnan(settings.lon)) {
    sh.lat = settings.lat;
    sh.lon = settings.lon;
    sh.geoOk = true;
    sh.geoSource = "вручну";
    sh.autoLoc = false;
  } else if (settings.locMode == LOC_OBLAST) {
    float la = 50.45f, lo = 30.52f;
    const int i = uaMap.findUid(settings.manualUid, L_OBLAST);
    if (i >= 0) uaMap.pxToGeo(uaMap[i].lx, uaMap[i].ly, la, lo);
    sh.lat = la;
    sh.lon = lo;
    sh.geoOk = true;
    sh.geoSource = "обрана область";
    sh.autoLoc = false;
  } else {
    sh.autoLoc = true;
    sh.relocateReq = true;
  }
  sh.geoVersion++;
  sh.weatherReq = true;
}

// ============================================================ демо-режим

static void makeDemo(AlertSnapshot& s) {
  s = AlertSnapshot();
  s.valid = true;
  s.fetchedAt = time(nullptr);
  const int phase = (millis() / 40000) % 3;  // тихо → частично → тревога, по 40 с
  const time_t now = time(nullptr);
  auto full = [&](int uid, uint16_t k) {
    s.level[uid] = 2;
    s.kinds[uid] |= K_AIR | k;
    s.since[uid] = now - 300 - uid * 97;
  };
  full(16, 0);
  full(29, 0);
  if (phase >= 1) {
    full(22, K_KAB | K_BALLISTIC);
    full(20, K_DRONE);
    full(28, K_ART | K_KAB);
    full(23, K_DRONE | K_ART);
    full(12, K_KAB);
  }
  if (phase == 1 && localMap.ok()) {
    for (size_t i = 0; i < localMap.size(); ++i) {
      const MapRegion& r = localMap[i];
      if (r.layer != L_RAION || (int)i == myRaion) continue;
      SubAlert a;
      a.oblast = r.uid;
      a.type = SUB_RAION;
      a.kinds = K_AIR | K_DRONE;
      a.since = now - 240;
      a.title = r.name;
      a.titleKey = r.key;
      s.level[r.uid] = max<uint8_t>(s.level[r.uid], 1);
      s.kinds[r.uid] |= a.kinds;
      s.since[r.uid] = a.since;
      s.subs.push_back(a);
      break;
    }
  }
  if (phase == 2) {
    full(myUid >= 0 ? myUid : 14, K_BALLISTIC | K_DRONE | K_CRUISE);
    for (int u : {8, 27, 14, 31, 18, 9}) full(u, K_CRUISE);
  }
}

// ============================================================ логика экранов

static int activeCount(const AlertSnapshot& a) {
  int n = 0;
  if (a.valid)
    for (int i = 0; i < MAX_UID; ++i) n += a.level[i] && !((settings.ignoreMask >> i) & 1);
  return n;
}

static uint8_t computeMyLevel(const AlertSnapshot& a) {
  if (!a.valid || myUid < 0) return 0;
  const uint8_t ob = a.level[myUid];
  if (ob != 1) return ob;
  if (localMap.ok()) {
    if (myHromada >= 0 && localRegionLevel(a, localMap, myHromada) == 2) return 2;
    if (myRaion >= 0 && localRegionLevel(a, localMap, myRaion) == 2) return 2;
  }
  return 1;
}

static bool computeAlarm(const AlertSnapshot& a) {
  if (!a.valid) return false;
  if (settings.viewMode == VIEW_LOCAL) return myUid >= 0 && a.level[myUid] > 0;
  return activeCount(a) > 0;
}

static void setRotation(bool alarm) {
  rotN = 0;
  if (alarm && settings.viewMode == VIEW_LOCAL && localMap.ok() && myLevelNow == 2) {
    rot[rotN++] = SCR_LOCAL;
    rot[rotN++] = SCR_LOCAL;  // тревога у вас: область показывается вдвое дольше, только карты
    if (settings.slides & SL_FEED) rot[rotN++] = SCR_FEED;  // пропускается, если показывать нечего
    rot[rotN++] = SCR_MAP_UA;
  } else if (alarm && settings.viewMode == VIEW_LOCAL && localMap.ok()) {
    // тревога в другой части области: карта области и Украины, между ними — обычные слайды
    rot[rotN++] = SCR_LOCAL;
    if (settings.slides & SL_CLOCK) rot[rotN++] = SCR_CLOCK;
    rot[rotN++] = SCR_MAP_UA;
    if (settings.slides & SL_WEATHER) rot[rotN++] = SCR_WEATHER;
    rot[rotN++] = SCR_LOCAL;
    if (settings.slides & SL_FEED) rot[rotN++] = SCR_FEED;  // пропускается, если показывать нечего
    if (settings.slides & SL_FX) rot[rotN++] = SCR_FX;
    if (settings.slides & SL_POWER) rot[rotN++] = SCR_POWER;
  } else if (alarm) {
    rot[rotN++] = SCR_MAP_UA;
    if (settings.slides & SL_FEED) rot[rotN++] = SCR_FEED;  // пропускается, если показывать нечего
    rot[rotN++] = SCR_MAP_UA;
    if (settings.slides & SL_CLOCK) rot[rotN++] = SCR_CLOCK;
    if (settings.slides & SL_WEATHER) rot[rotN++] = SCR_WEATHER;
    if (settings.slides & SL_FX) rot[rotN++] = SCR_FX;
    if (settings.slides & SL_POWER) rot[rotN++] = SCR_POWER;
  } else {
    if (settings.slides & SL_CLOCK) rot[rotN++] = SCR_CLOCK;
    if (settings.slides & SL_WEATHER) rot[rotN++] = SCR_WEATHER;
    if (settings.slides & SL_MAP) rot[rotN++] = SCR_MAP_UA;
    if (settings.slides & SL_FX) rot[rotN++] = SCR_FX;
    if (settings.slides & SL_POWER) rot[rotN++] = SCR_POWER;
    if (!rotN) rot[rotN++] = SCR_CLOCK;
  }
  rotIdx = 0;
  rotAlarm = alarm;
  rotLevel = myLevelNow;
  slideAt = millis();
  if (!isModal(screen)) screen = rot[0];
  dirty = true;
}

static void nextSlide(bool distinct) {
  const Screen from = screen;
  for (int i = 0; i < rotN; ++i) {
    rotIdx = (rotIdx + 1) % rotN;
    if (rot[rotIdx] == SCR_FEED && !feedWorthShowing()) continue;  // лента без сообщений про вас
    if (rot[rotIdx] == SCR_POWER && !powerView.ok && rotN > 1) continue;  // графики ещё не загружены
    if (!distinct || rot[rotIdx] != from) break;
  }
  screen = rot[rotIdx];
  slideAt = millis();
  dirty = true;
}

static void closeModal() {
  screen = rot[rotIdx];
  slideAt = millis();
  pickMap.unload();
  dirty = true;
}

static void showInfo(const String& title, const String& text, uint16_t bg, uint32_t ms) {
  infoTitle = title;
  infoText = text;
  infoBg = bg;
  infoUntil = millis() + ms;
  screen = SCR_INFO;
  dirty = true;
}

static void applyBrightness(bool force = false) {
  uint8_t b = settings.brightness;
  if (timeValid() && !alarmNow) {
    const time_t now = time(nullptr);
    tm t;
    localtime_r(&now, &t);
    const int h = t.tm_hour, from = settings.nightFrom, to = settings.nightTo;
    const bool night = from > to ? (h >= from || h < to) : (h >= from && h < to);
    if (night) b = settings.nightBrightness;
  }
  if (!due(millis(), boostUntil)) b = max(b, settings.brightness);
  if (b != curBright || force) {
    curBright = b;
    tft.setBrightness(b);
  }
}

static void processEvents() {
  alarmNow = computeAlarm(alView);
  myLevelNow = computeMyLevel(alView);
  if (!alView.valid) return;
  if (!haveData) {
    haveData = true;
    alarmPrev = alarmNow;
    myLevelPrev = myLevelNow;
    setRotation(alarmNow);
    return;
  }
  if (alarmNow && !alarmPrev) {
    buzzerPlay(myLevelNow == 2 || settings.viewMode == VIEW_UKRAINE ? BEEP_URGENT : BEEP_ALERT);
    if (screen == SCR_INFO) screen = SCR_CLOCK;
    setRotation(true);
  } else if (!alarmNow && alarmPrev) {
    buzzerPlay(BEEP_CLEAR);
    setRotation(false);
    if (!isModal(screen) || screen == SCR_INFO)
      showInfo("Відбій тривоги", settings.viewMode == VIEW_LOCAL ? myLabel : String("по всій Україні"),
               col::OK, 15000);
  } else if (alarmNow && settings.viewMode == VIEW_LOCAL && myLevelNow == 2 && myLevelPrev < 2) {
    buzzerPlay(BEEP_URGENT);  // тревога перешла с соседнего района на ваш
    if (!isModal(screen)) {
      rotIdx = 0;
      screen = rot[0];
      slideAt = millis();
    }
  }
  if (rotAlarm != alarmNow || (alarmNow && rotLevel != myLevelNow)) setRotation(alarmNow);
  if (alarmNow != alarmPrev) applyBrightness(true);
  alarmPrev = alarmNow;
  myLevelPrev = myLevelNow;
}

// ============================================================ тач

static bool wakeIfDim() {
  if (curBright >= settings.brightness / 2 || !due(millis(), boostUntil)) return false;
  boostUntil = millis() + 30000;
  applyBrightness(true);
  return true;
}

static UiCtx makeCtx();
static void render();

static void onLongPress() {
  if (screen == SCR_MENU) return;
  if (wakeIfDim()) return;
  menuPage = MP_MAIN;
  screen = SCR_MENU;
  modalAt = millis();
  dirty = true;
}

static const uint8_t SLIDE_STEPS[] = {3, 5, 7, 10, 15, 20, 30, 45, 60, 90, 120};

static void menuAction(const MenuHit& h) {
  if (h.act != MA_NET_PORTAL) netConfirmUntil = 0;
  switch (h.act) {
    case MA_PAGE: menuPage = h.value; break;
    case MA_CLOSE: closeModal(); break;
    case MA_VIEW:
      settings.viewMode = h.value;
      settings.save();
      setRotation(computeAlarm(alView));
      break;
    case MA_PICKLOC: screen = SCR_PICK_OBLAST; break;
    case MA_AUTOLOC:
      settings.locMode = LOC_AUTO;
      settings.save();
      applyLocationSettings();
      break;
    case MA_DEMO:
      settings.demo = !settings.demo;
      settings.save();
      alSeen = UINT32_MAX;  // перечитать данные
      haveData = false;
      break;
    case MA_BR_DAY:  // слайдеры: применяются сразу, сохраняются, когда палец отпущен
      settings.brightness = max<int>(BRIGHT_MIN_DAY, h.value);
      tft.setBrightness(settings.brightness);
      break;
    case MA_BR_NIGHT:
      settings.nightBrightness = h.value;
      tft.setBrightness(max(3, h.value));  // показать, как будет ночью
      break;
    case MA_VOL: settings.volume = h.value; break;
    case MA_NIGHT_FROM:
      settings.nightFrom = (settings.nightFrom + h.value + 24) % 24;
      settings.save();
      applyBrightness(true);
      break;
    case MA_NIGHT_TO:
      settings.nightTo = (settings.nightTo + h.value + 24) % 24;
      settings.save();
      applyBrightness(true);
      break;
    case MA_SLIDE_SEC: {
      const int n = sizeof SLIDE_STEPS;
      int i = 0;
      while (i < n - 1 && SLIDE_STEPS[i] < settings.slideSec) ++i;
      if (h.value > 0 && SLIDE_STEPS[i] <= settings.slideSec) i = min(i + 1, n - 1);
      else if (h.value < 0) i = max(i - 1, 0);
      settings.slideSec = SLIDE_STEPS[i];
      settings.save();
      break;
    }
    case MA_ANIM:
      settings.anim = !settings.anim;
      settings.save();
      break;
    case MA_SOUND:
      settings.buzzer = !settings.buzzer;
      settings.save();
      if (settings.buzzer) buzzerPlay(BEEP_CLEAR);
      break;
    case MA_TEST_ALERT: audioPlay(SND_URGENT); break;
    case MA_TEST_CLEAR: audioPlay(SND_CLEAR); break;
    case MA_SRC:
      settings.alertSrc = h.value;
      settings.save();
      syncSourceSettings();
      break;
    case MA_FALLBACK:
      settings.fallback = !settings.fallback;
      settings.save();
      syncSourceSettings();
      break;
    case MA_SLIDE_BIT: {
      const uint8_t mask = settings.slides ^ h.value;
      if (!(mask & SL_ALL)) break;  // хотя бы один слайд
      settings.slides = mask;
      settings.save();
      syncSourceSettings();  // курсы валют грузятся, только если слайд включён
      setRotation(computeAlarm(alView));
      break;
    }
    case MA_PW_VIEW:
      settings.pwView = h.value;
      settings.save();
      break;
    case MA_PW_REGION:
      if (settings.pwRegion != h.value) {
        settings.pwRegion = h.value;
        if (powerGroupIndex(settings.pwRegion, settings.pwGroup) < 0) settings.pwGroup = "";
        settings.save();
        syncSourceSettings();
      }
      break;
    case MA_PW_GROUP: {
      const String g = powerGroupName(settings.pwRegion, h.value);
      settings.pwGroup = settings.pwGroup == g ? String() : g;  // повторное нажатие снимает выбор
      settings.pwView = PV_MINE;
      settings.save();
      break;
    }
    case MA_PW_STEP: {  // много очередей (Киев) — выбор кнопками − и +
      const int n = powerGroupCount(settings.pwRegion);
      const int i = powerGroupIndex(settings.pwRegion, settings.pwGroup);
      settings.pwGroup = powerGroupName(settings.pwRegion, i < 0 ? 0 : (i + h.value + n) % n);
      settings.save();
      break;
    }
    case MA_NET_RECONNECT: netRequestReconnect(); break;
    case MA_NET_PORTAL:
      if (netConfirmUntil && !due(millis(), netConfirmUntil)) {
        Settings::requestPortal();
        uiInfo(canvas, "Зміна мережі Wi-Fi", "Перезавантаження…", col::BTN_ON);
        canvas.pushSprite(0, 0);
        delay(500);
        ESP.restart();
      }
      netConfirmUntil = millis() + 6000;
      break;
    default: break;
  }
  dirty = true;
}

static void menuSliderRelease(uint8_t act) {
  settings.save();
  if (act == MA_VOL) audioPlay(SND_BEEP);
  else applyBrightness(true);
  dirty = true;
}

static void onTap(int x, int y) {
  if (wakeIfDim()) return;
  boostUntil = millis() + 30000;
  modalAt = millis();
  dirty = true;
  switch (screen) {
    case SCR_MENU: {
      const MenuHit h = uiMenuHit(makeCtx(), x, y);
      if (!h.slider) menuAction(h);
      break;
    }

    case SCR_PICK_OBLAST:
      if (x >= PANEL_X) {
        if (uiPanelButtonHit(x, y) == 1) screen = SCR_MENU;
      } else {
        const int i = uaMap.hitTest(x - MAP_X, y - MAP_Y, L_OBLAST);
        if (i < 0) break;
        pickUid = uaMap[i].uid;
        const String p = localMapPath(pickUid);
        if (p.length() && pickMap.load(p.c_str())) {
          screen = SCR_PICK_POINT;
        } else {  // Крым/Севастополь — без детальной карты
          settings.locMode = LOC_OBLAST;
          settings.manualUid = pickUid;
          settings.save();
          applyLocationSettings();
          closeModal();
        }
      }
      break;

    case SCR_PICK_POINT:
      if (x >= PANEL_X) {
        const int b = uiPanelButtonHit(x, y);
        if (b == 0) {
          settings.locMode = LOC_OBLAST;
          settings.manualUid = pickUid;
          settings.save();
          applyLocationSettings();
          closeModal();
        } else if (b == 1) {
          pickMap.unload();
          screen = SCR_PICK_OBLAST;
        }
      } else {
        const float mx = x - MAP_X, my = y - MAP_Y;
        if (pickMap.hitTest(mx, my, -1) < 0) break;
        float lat, lon;
        pickMap.pxToGeo(mx, my, lat, lon);
        settings.locMode = LOC_COORDS;
        settings.lat = lat;
        settings.lon = lon;
        settings.save();
        applyLocationSettings();
        closeModal();
      }
      break;

    case SCR_INFO:
      closeModal();
      break;

    default:
      nextSlide(true);
      break;
  }
}

// Имитация касания из веб-интерфейса: POST /api/touch?x=..&y=..&ms=.. (проверка интерфейса удалённо)
static volatile int simX = 0, simY = 0;
// диагностика: время отрисовки и касания
static uint32_t diagRenderLast = 0, diagRenderMax = 0, diagTouchDowns = 0, diagTaps = 0, diagShort = 0;
static String diagLog;
static volatile uint32_t simUntil = 0;

// Тач опрашивается отдельной задачей каждые 10 мс: отрисовка кадра занимает 100–500 мс,
// и если опрашивать из loop(), короткие касания теряются. События копятся в очереди.
enum TouchEvType : uint8_t { TE_DOWN, TE_MOVE, TE_UP };
struct TouchEv {
  uint8_t type;
  int16_t x, y;
  uint32_t t;
};
static QueueHandle_t touchQ = nullptr;

static void touchTask(void*) {
  bool down = false;
  uint32_t lastSeen = 0;
  int lx = 0, ly = 0;
  for (;;) {
    lgfx::touch_point_t tp;
    bool touched = tft.getTouch(&tp, 1) > 0;
    if (!touched && simUntil && !due(millis(), simUntil)) {
      touched = true;
      tp.x = simX;
      tp.y = simY;
    } else if (simUntil && due(millis(), simUntil)) {
      simUntil = 0;
    }
    const uint32_t now = millis();
    TouchEv e;
    if (touched) {
      lastSeen = now;
      if (!down) {
        down = true;
        e = {TE_DOWN, (int16_t)tp.x, (int16_t)tp.y, now};
        xQueueSend(touchQ, &e, 0);
      } else if (abs(tp.x - lx) > 2 || abs(tp.y - ly) > 2) {
        e = {TE_MOVE, (int16_t)tp.x, (int16_t)tp.y, now};
        xQueueSend(touchQ, &e, 0);
      }
      lx = tp.x;
      ly = tp.y;
    } else if (down && now - lastSeen > 50) {  // GT911 иногда «моргает» посреди касания
      down = false;
      e = {TE_UP, (int16_t)lx, (int16_t)ly, lastSeen};
      xQueueSend(touchQ, &e, 0);
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

static void handleTouch() {
  static bool down = false, longFired = false;
  static uint32_t downAt = 0;
  static int dx = 0, dy = 0;
  TouchEv e;
  while (touchQ && xQueueReceive(touchQ, &e, 0) == pdTRUE) {
    switch (e.type) {
      case TE_DOWN:
        ++diagTouchDowns;
        down = true;
        longFired = false;
        downAt = e.t;
        dx = e.x;
        dy = e.y;
        if (screen == SCR_MENU) {
          const MenuHit h = uiMenuHit(makeCtx(), e.x, e.y);
          if (h.slider) {
            dragAct = h.act;
            dragLastX = e.x;
            modalAt = millis();
            menuAction(h);
          }
        }
        break;
      case TE_MOVE:
        if (dragAct) {
          MenuHit h;
          h.act = dragAct;
          h.value = uiMenuSlider(makeCtx(), dragAct, e.x);
          h.slider = true;
          // при отпускании GT911 иногда отдаёт случайную точку — резкий скачок не считаем движением
          if (abs(e.x - dragLastX) < 160 && h.value >= 0) menuAction(h);
          dragLastX = e.x;
        }
        break;
      case TE_UP: {
        if (!down) break;
        down = false;
        const uint32_t dur = e.t - downAt;
        if (dragAct) {
          menuSliderRelease(dragAct);
          dragAct = MA_NONE;
        } else if (!longFired && dur > 1000) {
          longFired = true;  // касание целиком прошло, пока рисовался кадр
          onLongPress();
        } else if (!longFired) {
          ++diagTaps;
          onTap(dx, dy);
        }
        diagLog += String(dx) + "," + String(dy) + ":" + String(dur) + " ";
        if (diagLog.length() > 400) diagLog.remove(0, diagLog.length() - 400);
        break;
      }
    }
  }
  if (down && !longFired && !dragAct && millis() - downAt > 1000) {
    longFired = true;
    onLongPress();
  }
}

// ============================================================ данные и отрисовка

// Упоминает ли сообщение вашу область: основы названий области, областного центра и
// районов/громад из детальной карты («Одещин», «Одес», «Баштан»…)
static const char* const OBLAST_STEMS[MAX_UID] = {
    nullptr, nullptr, nullptr,
    "Хмельницьк|Хмельниччин",                 // 3
    "Вінницьк|Вінниччин|Вінниц",               // 4
    "Рівненськ|Рівненщин|Рівн",                // 5
    nullptr, nullptr,
    "Волинськ|Волин|Луцьк",                    // 8
    "Дніпропетровськ|Дніпропетровщин|Дніпр",   // 9
    "Житомирськ|Житомирщин|Житомир",           // 10
    "Закарпатськ|Закарпатт|Ужгород",           // 11
    "Запорізьк|Запоріжж|Запоріж",              // 12
    "Івано-Франківськ|Прикарпатт|Франківськ",  // 13
    "Київськ|Київщин|Київ",                    // 14
    "Кіровоградськ|Кіровоградщин|Кропивницьк", // 15
    "Луганськ|Луганщин",                       // 16
    "Миколаївськ|Миколаївщин|Миколаєв|Миколаїв",  // 17
    "Одеськ|Одещин|Одес",                      // 18
    "Полтавськ|Полтавщин|Полтав",              // 19
    "Сумськ|Сумщин|Сум",                       // 20
    "Тернопільськ|Тернопільщин|Тернопол|Тернопіль",  // 21
    "Харківськ|Харківщин|Харків",              // 22
    "Херсонськ|Херсонщин|Херсон",              // 23
    "Черкаськ|Черкащин|Черкас",                // 24
    "Чернігівськ|Чернігівщин|Чернігів|Чернігов",  // 25
    "Чернівецьк|Буковин|Чернівц",              // 26
    "Львівськ|Львівщин|Львів|Львов",           // 27
    "Донецьк|Донеччин",                        // 28
    "Крим|Сімферопол",                         // 29
    "Севастопол",                              // 30
    "Київ",                                    // 31
};

static void markFeedRelevance() {
  std::vector<String> keys;
  const int uid = myUid;
  if (uid >= 0 && uid < MAX_UID && OBLAST_STEMS[uid]) {
    String s = OBLAST_STEMS[uid];
    int from = 0;
    while (from <= (int)s.length()) {
      int bar = s.indexOf('|', from);
      if (bar < 0) bar = s.length();
      keys.push_back(s.substring(from, bar));
      from = bar + 1;
    }
  }
  if (uid == 31 && OBLAST_STEMS[14]) keys.push_back("Київщин");
  if (localMap.ok())
    for (size_t i = 0; i < localMap.size(); ++i)
      if (localMap[i].layer != L_OBLAST && localMap[i].key.length() >= 10) keys.push_back(localMap[i].key);
  for (FeedMsg& m : feedView.msgs) {
    m.rel = false;
    for (const String& k : keys)
      if (m.text.indexOf(k) >= 0) {
        m.rel = true;
        break;
      }
  }
}

static bool feedWorthShowing() {
  if (!(settings.slides & SL_FEED) || !feedView.ok) return false;
  const time_t now = time(nullptr);
  for (const FeedMsg& m : feedView.msgs) {
    if (m.t && now - m.t > FEED_SLIDE_AGE_S) break;
    if (settings.viewMode == VIEW_UKRAINE || m.rel) return true;
  }
  return false;
}

static void syncData() {
  bool newGeo = false;
  {
    ShLock l;
    if (!settings.demo && sh.alerts.version != alSeen) {
      alView = sh.alerts;
      alSeen = sh.alerts.version;
      dirty = true;
    }
    if (sh.weather.updated != wxView.updated) {
      wxView = sh.weather;
      dirty = true;
    }
    if (sh.geoVersion != geoSeen) {
      geoSeen = sh.geoVersion;
      myLat = sh.lat;
      myLon = sh.lon;
      newGeo = true;
    }
    if (sh.feed.updated != feedView.updated) {
      feedView = sh.feed;
      markFeedRelevance();
      if (screen == SCR_FEED) dirty = true;
    }
    sh.feedFast = alarmNow;
    if (sh.power.updated != powerView.updated || sh.power.region != powerView.region) {
      powerView = sh.power;
      if (screen == SCR_POWER || screen == SCR_MENU) dirty = true;
    }
    if (powerView.region != settings.pwRegion) powerView.ok = false;  // ждём данные другой области
    if (sh.fx.updated != fxView.updated) {
      fxView = sh.fx;
      if (screen == SCR_FX) dirty = true;
    }
    lastHttp = sh.lastHttp;
    alertsOkMs = sh.alertsOkMs;
    primarySrc = sh.primary;
    activeSrc = sh.active;
    for (int i = 0; i < SRC_COUNT; ++i) srcHttp[i] = sh.src[i].http;
  }
  // Источники молчат 10 минут — старые тревоги не показываем: серая карта вместо чужого прошлого.
  // Звука «відбій» при этом нет: alarmPrev хранит прежнее состояние до первого свежего ответа.
  if (alertsOkMs && (int32_t)(alertsOkMs - goodMs) > 0) goodMs = alertsOkMs;
  if (simNoDataUntil && due(millis(), simNoDataUntil)) simNoDataUntil = 0;
  const bool nd = !settings.demo && (simNoDataUntil || millis() - goodMs > ALERTS_NODATA_MS);
  if (nd != noData) {
    noData = nd;
    dirty = true;
    if (nd && rotAlarm) setRotation(false);
    if (!nd) alSeen = UINT32_MAX;  // вернуть данные, даже если сервер ответил «без изменений»
  }
  if (noData && alView.valid) {
    alView.valid = false;
    dirty = true;
  }
  if (newGeo) {
    resolveLocation();
    markFeedRelevance();
    dirty = true;
    if (haveData) setRotation(computeAlarm(alView));
  }
  if (settings.demo) {
    static uint32_t lastDemo = 0;
    if (alSeen != DEMO_VERSION || millis() - lastDemo > 2000) {
      makeDemo(alView);
      alSeen = DEMO_VERSION;
      lastDemo = millis();
      dirty = true;
    }
  }
}

static String alertError() {
  if (settings.demo) return "";
  const String ip = WiFi.localIP().toString();
  const String name = srcName(activeSrc);
  const int code = activeSrc == primarySrc ? lastHttp : srcHttp[activeSrc];
  switch (code) {
    case -100:
      return activeSrc == SRC_UKRAINEALARM ? "Додайте ключ ukrainealarm.com: http://" + ip
                                           : "Додайте токен alerts.in.ua: http://" + ip;
    case 401: return name + ": невірний токен";
    case 403: return name + ": доступ заборонено";
    case 429: return name + ": забагато запитів";
    default: break;
  }
  if (alertsOkMs && millis() - alertsOkMs > ALERTS_STALE_MS) return "Немає зв'язку з " + name;
  return "";
}

static UiCtx makeCtx() {
  UiCtx u;
  u.al = &alView;
  u.wx = &wxView;
  u.ua = &uaMap;
  u.local = &localMap;
  u.myUid = myUid;
  u.myRaion = myRaion;
  u.myHromada = myHromada;
  u.myPx = myPx;
  u.myUaX = myUaX;
  u.myUaY = myUaY;
  u.myLocX = myLocX;
  u.myLocY = myLocY;
  u.myLabel = myLabel;
  u.myLevel = myLevelNow;
  u.activeCount = activeCount(alView);
  u.demo = settings.demo;
  u.buzzer = settings.buzzer;
  u.viewMode = settings.viewMode;
  u.wifiOk = WiFi.status() == WL_CONNECTED;
  u.rssi = WiFi.RSSI();
  u.ip = WiFi.localIP().toString();
  u.alertError = alertError();
  u.stale = !settings.demo && alertsOkMs && millis() - alertsOkMs > ALERTS_STALE_MS;
  u.fx = &fxView;
  u.feed = &feedView;
  u.noData = noData;
  u.lastDataAt = goodMs && timeValid() ? time(nullptr) - (time_t)((millis() - goodMs) / 1000) : 0;
  u.power = &powerView;
  u.powerPage = powerPage;
  if (screen == SCR_MENU && menuPage == MP_NET) {
    u.net = netInfo();
    u.ssid = WiFi.SSID();
    u.channel = WiFi.channel();
    u.gateway = WiFi.gatewayIP().toString();
    u.dns = WiFi.dnsIP().toString();
    u.mac = WiFi.macAddress();
    u.netConfirm = netConfirmUntil && !due(millis(), netConfirmUntil);
    u.alertsAgeS = alertsOkMs ? (long)((millis() - alertsOkMs) / 1000) : -1;
  }
  u.audio = audioAvailable();
  u.menuPage = menuPage;
  u.primarySrc = primarySrc;
  u.activeSrc = activeSrc;
  for (int i = 0; i < SRC_COUNT; ++i) u.srcHttp[i] = srcHttp[i];
  u.hasToken = settings.token.length() > 0;
  u.hasKey = settings.uaKey.length() > 0;
  return u;
}

// Новый экран «наезжает» справа поверх старого (~0.3 с)
static void pushAnimated() {
  const uint32_t t0 = millis(), dur = 320;
  for (;;) {
    const float t = (millis() - t0) / (float)dur;
    if (t >= 1) break;
    const float e = 1 - (1 - t) * (1 - t) * (1 - t);
    canvas.pushSprite((int)(SCREEN_W * (1 - e)), 0);
  }
  canvas.pushSprite(0, 0);
}

static void render() {
  static Screen shown = SCR_INFO;
  static bool shownOk = false;
  if (screen == SCR_POWER && shown != SCR_POWER) ++powerPage;  // таблица листается при каждом показе
  const UiCtx u = makeCtx();

  switch (screen) {
    case SCR_CLOCK: uiClock(canvas, u); break;
    case SCR_WEATHER: uiWeather(canvas, u); break;
    case SCR_MAP_UA: uiUkraine(canvas, u, false); break;
    case SCR_LOCAL:
      if (localMap.ok()) uiLocal(canvas, u, localMap, false);
      else uiUkraine(canvas, u, false);
      break;
    case SCR_FX: uiFx(canvas, u); break;
    case SCR_FEED: uiFeed(canvas, u); break;
    case SCR_POWER: uiPower(canvas, u); break;
    case SCR_MENU: uiMenu(canvas, u); break;
    case SCR_PICK_OBLAST: uiUkraine(canvas, u, true); break;
    case SCR_PICK_POINT: uiLocal(canvas, u, pickMap, true); break;
    case SCR_INFO: uiInfo(canvas, infoTitle, infoText, infoBg); break;
  }
  const bool anim = settings.anim && shownOk && screen != shown && !isModal(screen) && !isModal(shown);
  shown = screen;
  shownOk = true;
  if (anim) pushAnimated();
  else canvas.pushSprite(0, 0);
}

static void onWebChange(uint8_t flags) { pendingWeb |= flags; }

// GET /screenshot.bmp — текущий кадр (BMP 16 бит, 565), чтобы проверить интерфейс без камеры
static void handleScreenshot() {
  WebServer& srv = webServer();
  const uint32_t rowBytes = SCREEN_W * 2, img = rowBytes * SCREEN_H, off = 14 + 40 + 12;
  uint8_t h[off] = {};
  auto le32 = [&](int p, uint32_t v) { memcpy(h + p, &v, 4); };
  h[0] = 'B';
  h[1] = 'M';
  le32(2, off + img);
  le32(10, off);
  le32(14, 40);
  le32(18, SCREEN_W);
  le32(22, (uint32_t)SCREEN_H);
  h[26] = 1;
  h[28] = 16;
  le32(30, 3);  // BI_BITFIELDS
  le32(34, img);
  le32(54, 0xF800);
  le32(58, 0x07E0);
  le32(62, 0x001F);
  srv.setContentLength(off + img);
  srv.send(200, "image/bmp", "");
  srv.sendContent((const char*)h, off);
  const uint16_t* buf = (const uint16_t*)canvas.getBuffer();
  static uint16_t row[SCREEN_W];
  for (int y = SCREEN_H - 1; y >= 0; --y) {  // BMP хранит строки снизу вверх
    const uint16_t* src = buf + (size_t)y * SCREEN_W;
    for (int x = 0; x < SCREEN_W; ++x) row[x] = __builtin_bswap16(src[x]);  // спрайт хранит 565 big-endian
    srv.sendContent((const char*)row, rowBytes);
  }
}

// ============================================================ setup / loop

void setup() {
  netMemInit();
  Serial.begin(115200);
  sh.mtx = xSemaphoreCreateMutex();
  settings.load();
  syncSourceSettings();
  buzzerBegin();
  if (!audioBegin()) log_w("audio disabled");

  tft.init();
  curBright = settings.brightness;
  tft.setBrightness(curBright);
  canvas.setColorDepth(16);
  canvas.setPsram(true);
  if (!canvas.createSprite(SCREEN_W, SCREEN_H)) {
    tft.fillScreen(TFT_RED);
    tft.setTextSize(2);
    tft.drawString("PSRAM sprite failed - check board (N16R8)", 10, 10);
    for (;;) delay(1000);
  }

  const bool fsOk = LittleFS.begin(false);
  const bool fOk = fsOk && fontsLoad();
  const bool mOk = fsOk && uaMap.load("/maps/ua.bin");
  dataMissing = !(fOk && mOk);
  if (dataMissing) {
    uiInfo(canvas, "No maps/fonts in LittleFS",
           "1) python tools/make_fonts.py\n2) python tools/build_map.py\n3) pio run -t uploadfs\n"
           "or upload littlefs.bin via http://alarmmap.local/update",
           col::FULL);
  } else {
    uiInfo(canvas, "Карта тривог", "Підключення до Wi-Fi…", col::BG);
  }
  canvas.pushSprite(0, 0);

  netmonBegin();
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOSTNAME);
  WiFiManager wm;
  WiFiManagerParameter pToken("token", "Токен alerts.in.ua (можна додати пізніше)", "", 200);
  wm.addParameter(&pToken);
  wm.setTitle("Карта тривог");
  wm.setConnectTimeout(30);
  wm.setAPCallback([](WiFiManager*) {
    uiInfo(canvas, fontsOk() ? "Налаштування Wi-Fi" : "Wi-Fi setup",
           String(fontsOk() ? "Підключіться телефоном до мережі " : "Connect to Wi-Fi ") + AP_NAME +
               "\n" + (fontsOk() ? "і відкрийте " : "and open ") + "http://192.168.4.1",
           col::BTN_ON);
    canvas.pushSprite(0, 0);
  });
  const bool saved = wm.getWiFiIsSaved();
  if (Settings::takePortalRequest()) {  // «Змінити мережу» в меню: старая сеть остаётся, если новую не ввели
    wm.setConfigPortalTimeout(300);
    if (!wm.startConfigPortal(AP_NAME)) ESP.restart();
  } else {
    // роутер после отключения света поднимается дольше нас — не застревать в точке настройки навсегда
    wm.setConnectRetries(2);
    if (saved) wm.setConfigPortalTimeout(180);
    if (!wm.autoConnect(AP_NAME)) ESP.restart();
  }
  if (strlen(pToken.getValue())) {
    settings.token = pToken.getValue();
    settings.token.trim();
    settings.save();
    syncSourceSettings();
  }
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);  // питание от USB: экономия не нужна, связь устойчивее

  configTzTime(TZ_INFO, "pool.ntp.org", "time.google.com", "ua.pool.ntp.org");
  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);
  webBegin(&uaMap, onWebChange);
  webServer().on("/screenshot.bmp", HTTP_GET, handleScreenshot);
  webServer().on("/api/rawalerts", HTTP_GET, [] {
    String token;
    {
      ShLock l;
      token = sh.token;
    }
    webServer().send(200, "text/plain; charset=utf-8", token.length() ? fetchAlertsRaw(token, 6000) : String("no token"));
  });
  webServer().on("/api/diag", HTTP_GET, [] {
    String s = "screen=" + String(screen) + " renderLast=" + String(diagRenderLast) + " renderMax=" + String(diagRenderMax) +
               " downs=" + String(diagTouchDowns) + " taps=" + String(diagTaps) + " short=" + String(diagShort) +
               " | log x,y:ms  " + diagLog;
    const NetInfo n = netInfo();
    s += " | net: boot=" + String(n.bootCause) + "/" + String(n.bootReason) + " reset=" + String((int)esp_reset_reason()) +
         " losses=" + String(n.losses) + " lastReason=" + String(n.lossReason) + " lossAt=" + String((long)n.lossAt) +
         " fail=" + String(n.failReason) + " heap=" + String(ESP.getFreeHeap()) + " tlsMiss=" + String(netTlsMisses()) +
         " minHeap=" + String(ESP.getMinFreeHeap()) + " maxBlock=" + String(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)) +
         " psram=" + String(ESP.getFreePsram());
    diagRenderMax = 0;
    webServer().send(200, "text/plain", s);
  });
  webServer().on("/api/simnodata", HTTP_POST, [] {  // показать экран «Немає даних» на s секунд
    const int s = constrain(webServer().arg("s").toInt(), 0, 120);
    simNoDataUntil = s ? millis() + s * 1000UL : 0;
    webServer().send(200, "text/plain", "ok");
  });
  webServer().on("/api/touch", HTTP_POST, [] {
    WebServer& s = webServer();
    simX = constrain(s.arg("x").toInt(), 0, SCREEN_W - 1);
    simY = constrain(s.arg("y").toInt(), 0, SCREEN_H - 1);
    simUntil = millis() + constrain(s.hasArg("ms") ? s.arg("ms").toInt() : 100, 40, 3000);
    s.send(200, "text/plain", "ok");
  });
  log_i("ready: http://%s/", WiFi.localIP().toString().c_str());

  if (dataMissing) return;  // остаётся только веб для загрузки littlefs.bin
  applyLocationSettings();
  xTaskCreatePinnedToCore(netTask, "net", 16384, nullptr, 1, nullptr, 0);
  touchQ = xQueueCreate(32, sizeof(TouchEv));
  xTaskCreatePinnedToCore(touchTask, "touch", 4096, nullptr, 2, nullptr, 1);
  setRotation(false);
}

void loop() {
  webLoop();
  if (dataMissing) {
    delay(10);
    return;
  }
  buzzerLoop();
  handleTouch();
  netWatchdog();

  if (pendingWeb) {
    const uint8_t f = pendingWeb;
    pendingWeb = 0;
    syncSourceSettings();
    setRotation(computeAlarm(alView));
    if (f & WEB_LOCATION) applyLocationSettings();
    alSeen = UINT32_MAX;
    haveData = false;
    applyBrightness(true);
    dirty = true;
  }

  syncData();
  processEvents();

  const uint32_t now = millis();
  if (screen == SCR_INFO && due(now, infoUntil)) closeModal();
  if (isModal(screen) && screen != SCR_INFO && now - modalAt > 60000) closeModal();
  if (!isModal(screen) && now - slideAt >= settings.slideSec * 1000UL) nextSlide(false);

  static uint32_t lastBright = 0;
  if (now - lastBright > 5000) {
    lastBright = now;
    applyBrightness();
  }

  // перерисовка: по событию, при смене минуты (часы в строке сверху) и для страховки раз в 10 с
  static int lastMinute = -1;
  const int minute = timeValid() ? (int)(time(nullptr) / 60 % 60) : -1;
  const bool live = screen == SCR_MENU && menuPage == MP_NET;  // сведения о связи — чаще
  if (dirty || minute != lastMinute || now - lastRender >= (live ? 1500 : 10000)) {
    lastMinute = minute;
    dirty = false;
    lastRender = now;
    const uint32_t t0 = millis();
    render();
    diagRenderLast = millis() - t0;
    if (diagRenderLast > diagRenderMax) diagRenderMax = diagRenderLast;
  }
  delay(5);
}
