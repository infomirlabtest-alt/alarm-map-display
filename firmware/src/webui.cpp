#include "webui.h"

#include <ArduinoJson.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiManager.h>

#include "audio.h"
#include "config.h"
#include "mapdata.h"
#include "netmon.h"
#include "power.h"
#include "settings.h"
#include "shared.h"

static WebServer server(80);
static const MapData* g_ua = nullptr;
static void (*g_onChange)(uint8_t) = nullptr;

static const char CSS[] PROGMEM = R"(
<meta name=viewport content="width=device-width,initial-scale=1"><meta charset=utf-8>
<style>body{font-family:system-ui,sans-serif;background:#0b0f14;color:#e8ecf0;max-width:720px;margin:auto;padding:16px}
h1{font-size:22px}fieldset{border:1px solid #2a3542;border-radius:10px;margin:14px 0;padding:12px}
legend{color:#40a0ff}label{display:block;margin:8px 0}input,select{background:#141a22;color:#e8ecf0;border:1px solid #2a3542;border-radius:6px;padding:7px;font-size:15px}
input[type=text],input[type=password],select{width:100%;box-sizing:border-box}.row{display:flex;gap:10px}.row>*{flex:1}
button{background:#1f5fa0;color:#fff;border:0;border-radius:8px;padding:10px 18px;font-size:15px;margin:4px 4px 4px 0;cursor:pointer}
.sec{background:#2a3542}.warn{background:#a03030}.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(200px,1fr))}
.muted{color:#8c96a2;font-size:13px}code{color:#ffd27a}a{color:#40a0ff}</style>)";

static String esc(const String& s) {
  String o;
  o.reserve(s.length());
  for (char c : s) {
    if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;";
    else if (c == '"') o += "&quot;";
    else if (c == '&') o += "&amp;";
    else o += c;
  }
  return o;
}

static String sel(bool b) { return b ? " selected" : ""; }
static String chk(bool b) { return b ? " checked" : ""; }

static void handleRoot() {
  float lat, lon;
  bool geoOk;
  String src;
  int http[SRC_COUNT];
  uint8_t primary, active;
  {
    ShLock l;
    lat = sh.lat;
    lon = sh.lon;
    geoOk = sh.geoOk;
    src = sh.geoSource;
    for (int i = 0; i < SRC_COUNT; ++i) http[i] = sh.src[i].http;
    primary = sh.primary;
    active = sh.active;
  }
  auto st = [&](uint8_t s) -> String {
    const int c = http[s];
    if (c == 0) return "ще не опитувалось";
    if (c == 200 || c == 304) return "OK";
    if (c == -100) return "немає токена / ключа";
    return "помилка " + String(c);
  };
  String h;
  h.reserve(12000);
  h += FPSTR(CSS);
  h += "<title>Карта тривог</title><h1>Карта тривог <span class=muted>v" FW_VERSION "</span></h1>";
  h += "<p class=muted>IP: " + WiFi.localIP().toString() + " · Wi-Fi: " + esc(WiFi.SSID()) + " (" +
       String(WiFi.RSSI()) + " dBm, канал " + String(WiFi.channel()) + ") · MAC: " + WiFi.macAddress() +
       "<br>Шлюз: " + WiFi.gatewayIP().toString() + " · DNS: " + WiFi.dnsIP().toString();
  {
    const NetInfo n = netInfo();
    h += " · на зв'язку " + String((millis() - n.upSinceMs) / 60000) + " хв · обривів: " + String(n.losses);
    if (n.losses) h += " (останній: " + netReasonText(n.lossReason) + ")";
    if (n.bootCause == NB_WIFI_LOST) h += " · перезавантажено через втрату Wi-Fi: " + netReasonText(n.bootReason);
    else if (n.bootCause == NB_NET_STUCK) h += " · перезавантажено: мережева задача зависла";
    else if (n.bootCause == NB_NO_DATA) h += " · перезавантажено: сервери не відповідали 30 хв";
  }
  h += "<br>Локація: ";
  if (geoOk) h += String(lat, 4) + ", " + String(lon, 4) + " — " + esc(src);
  else h += "не визначена";
  h += "<br>Тривоги: " + String(srcName(active)) + " — " + st(active);
  if (active != primary) h += " (резерв; " + String(srcName(primary)) + ": " + st(primary) + ")";
  h += "</p><form method=post action=/save>";

  h += "<fieldset><legend>Джерело даних</legend><label>Звідки брати тривоги<select name=src>";
  static const char* const SRC_DESC[SRC_COUNT] = {
      "Авто: alerts.in.ua, якщо є токен; інакше ukrainealarm.com, якщо є ключ; інакше siren.pp.ua",
      "alerts.in.ua — з типами загроз (БпЛА, балістика, КАБ…), потрібен токен",
      "ukrainealarm.com — офіційний API «Повітряної тривоги», потрібен ключ",
      "siren.pp.ua — публічне дзеркало ukrainealarm, без ключа"};
  for (int s = 0; s < SRC_COUNT; ++s)
    h += "<option value=" + String(s) + sel(settings.alertSrc == s) + ">" + SRC_DESC[s] + "</option>";
  h += "</select></label><label><input type=checkbox name=fb" + chk(settings.fallback) +
       "> Резерв: якщо основне джерело не відповідає — siren.pp.ua</label>";
  h += "<label>Токен API alerts.in.ua "
       "<a href='https://alerts.in.ua/api-request' target=_blank>(отримати)</a>"
       "<input type=password name=token placeholder='";
  h += settings.token.length() ? "збережено — залиште порожнім, щоб не змінювати" : "вставте токен";
  h += "'></label><label>Ключ API ukrainealarm.com "
       "<a href='https://api.ukrainealarm.com/' target=_blank>(отримати)</a>"
       "<input type=password name=uakey placeholder='";
  h += settings.uaKey.length() ? "збережено — залиште порожнім, щоб не змінювати" : "вставте ключ";
  h += "'></label><label><input type=checkbox name=delkeys> Видалити збережені токен і ключ</label>";
  h += "<label><input type=checkbox name=demo" + chk(settings.demo) +
       "> Демо-режим (вигадані тривоги для перевірки екрана)</label></fieldset>";

  h += "<fieldset><legend>Що показувати</legend><label>Режим<select name=view>";
  h += "<option value=1" + sel(settings.viewMode == 1) + ">Моя локація: при тривозі в області — карта області по районах</option>";
  h += "<option value=0" + sel(settings.viewMode == 0) + ">Вся Україна: при будь-якій тривозі — карта України</option>";
  h += "</select></label><label>Тривалість слайду, с <input type=number min=3 max=120 name=slide value=" +
       String(settings.slideSec) + "></label><p>Слайди у спокійний час:</p><div class=grid>";
  static const char* const SL_NAMES[] = {"Годинник і дата", "Погода", "Карта України", "Курс валют",
                                         "Повідомлення Повітряних сил (під час тривоги)", "Графік відключень світла"};
  for (int i = 0; i < SL_COUNT; ++i)
    h += "<label><input type=checkbox name=sl" + String(i) + chk(settings.slides >> i & 1) + "> " + SL_NAMES[i] +
         "</label>";
  h += "</div><label><input type=checkbox name=anim" + chk(settings.anim) +
       "> Анімація зміни екранів</label></fieldset>";

  h += "<fieldset><legend>Світло: графік відключень</legend><label>Показувати<select name=pwview>";
  h += "<option value=0" + sel(settings.pwView == PV_MINE) + ">Мою чергу</option><option value=1" +
       sel(settings.pwView == PV_ALL) + ">Таблицю всіх черг</option></select></label>";
  h += "<div class=row><label>Область<select name=pwreg>";
  for (int i = 0; i < PR_COUNT; ++i)
    h += "<option value=" + String(i) + sel(settings.pwRegion == i) + ">" + powerRegionName(i) + "</option>";
  h += "</select></label><label>Черга, напр. 4.1 <input type=text name=pwgrp maxlength=5 pattern='[0-9]{1,2}\\.[0-9]' value='" +
       esc(settings.pwGroup) + "' placeholder='не обрано'></label></div>";
  h += "<label>Адреса (лише підпис на екрані)<input type=text name=pwaddr maxlength=60 value=\"" + esc(settings.pwAddr) +
       "\"></label><p class=muted>Черга за адресою — на сайті ДТЕК: ";
  for (int i = 0; i < PR_COUNT; ++i)
    h += String("<a target=_blank rel=noopener href='") + powerRegionUrl(i) + "'>" + powerRegionName(i) + "</a> ";
  h += "<br>Черги 1.1–6.2 (Київ: 1.1–60.1). Це план, аварійні відключення в ньому не видно.</p></fieldset>";

  h += "<fieldset><legend>Локація</legend><label>Спосіб<select name=loc>";
  h += "<option value=0" + sel(settings.locMode == 0) + ">Автоматично (Wi-Fi, потім IP)</option>";
  h += "<option value=1" + sel(settings.locMode == 1) + ">Обрана область / місто</option>";
  h += "<option value=2" + sel(settings.locMode == 2) + ">Координати вручну</option></select></label>";
  h += "<label>Область / місто<select name=uid>";
  if (g_ua)
    for (size_t i = 0; i < g_ua->size(); ++i)
      if ((*g_ua)[i].layer == L_OBLAST)
        h += "<option value=" + String((*g_ua)[i].uid) + sel(settings.manualUid == (*g_ua)[i].uid) + ">" +
             esc((*g_ua)[i].name) + "</option>";
  h += "</select></label><div class=row><label>Широта<input type=text name=lat value='";
  if (!isnan(settings.lat)) h += String(settings.lat, 5);
  h += "' placeholder='50.4501'></label><label>Довгота<input type=text name=lon value='";
  if (!isnan(settings.lon)) h += String(settings.lon, 5);
  h += "' placeholder='30.5234'></label></div><p class=muted>Координати можна скопіювати з Google Maps "
       "(правий клік по точці). Також локацію можна обрати пальцем: довге натискання → «Обрати локацію на "
       "карті».</p></fieldset>";

  h += "<fieldset><legend>Екран і звук</legend><div class=row>";
  h += "<label>Яскравість вдень<input type=number min=60 max=255 name=br value=" + String(settings.brightness) + "></label>";
  h += "<label>Яскравість вночі<input type=number min=0 max=255 name=nbr value=" + String(settings.nightBrightness) + "></label></div>";
  h += "<div class=row><label>Ніч з, год<input type=number min=0 max=23 name=nfrom value=" + String(settings.nightFrom) + "></label>";
  h += "<label>Ніч до, год<input type=number min=0 max=23 name=nto value=" + String(settings.nightTo) + "></label></div>";
  h += "<label><input type=checkbox name=buzz" + chk(settings.buzzer) + "> Звуковий сигнал</label>";
  if (audioAvailable())
    h += "<label>Гучність динаміка, %<input type=number min=0 max=100 name=vol value=" + String(settings.volume) + "></label>";
  h += "<p class=muted>Під час тривоги в вашій області екран вмикається на денну яркість.</p></fieldset>";

  h += "<fieldset><legend>Не вважати тривогою (режим «Вся Україна»)</legend><div class=grid>";
  if (g_ua)
    for (size_t i = 0; i < g_ua->size(); ++i) {
      const MapRegion& r = (*g_ua)[i];
      if (r.layer != L_OBLAST) continue;
      h += "<label><input type=checkbox name=ig" + String(r.uid) + chk(settings.ignoreMask >> r.uid & 1) + "> " +
           esc(r.shortName) + "</label>";
    }
  h += "</div></fieldset><button>Зберегти</button></form>";

  h += "<form method=post action=/relocate style=display:inline><button class=sec>Визначити локацію заново</button></form>";
  h += "<form method=post action=/reboot style=display:inline><button class=sec>Перезавантажити</button></form>";
  h += "<form method=post action=/wifireset style=display:inline onsubmit=\"return confirm('Скинути Wi-Fi?')\">"
       "<button class=warn>Скинути Wi-Fi</button></form>";
  if (audioAvailable())
    h += "<form method=post action=/testsound style=display:inline>"
         "<button class=sec name=s value=0>Тест: тривога поруч</button>"
         "<button class=sec name=s value=1>Тест: тривога у вас</button>"
         "<button class=sec name=s value=2>Тест: відбій</button></form>";
  h += "<p><a href=/update>Оновлення прошивки / карт</a> · <a href=/api/state>Стан (JSON)</a></p>";
  h += "<p class=muted>Дані тривог: alerts.in.ua, ukrainealarm.com, siren.pp.ua · Курси: НБУ, monobank · Повідомлення: t.me/kpszsu · Відключення: ДТЕК через outage-data-ua · Погода: Open-Meteo · Геолокація: BeaconDB, ip-api.com · "
       "Карти: © OpenStreetMap contributors (ODbL)</p>";
  server.send(200, "text/html; charset=utf-8", h);
}

static void redirectHome() {
  server.sendHeader("Location", "/");
  server.send(303);
}

static void handleSave() {
  uint8_t flags = WEB_DISPLAY;
  const String token = server.arg("token");
  if (token.length()) {
    settings.token = token;
    settings.token.trim();
    flags |= WEB_TOKEN;
  }
  const String uakey = server.arg("uakey");
  if (uakey.length()) {
    settings.uaKey = uakey;
    settings.uaKey.trim();
    flags |= WEB_TOKEN;
  }
  if (server.hasArg("delkeys")) {
    settings.token = "";
    settings.uaKey = "";
    flags |= WEB_TOKEN;
  }
  settings.alertSrc = constrain(server.arg("src").toInt(), 0, SRC_COUNT - 1);
  settings.fallback = server.hasArg("fb");
  uint8_t slides = 0;
  for (int i = 0; i < SL_COUNT; ++i)
    if (server.hasArg("sl" + String(i))) slides |= 1 << i;
  settings.slides = slides ? slides : SL_CLOCK;
  settings.anim = server.hasArg("anim");
  if (server.hasArg("pwreg")) {
    settings.pwRegion = constrain(server.arg("pwreg").toInt(), 0, PR_COUNT - 1);
    settings.pwView = server.arg("pwview").toInt() ? PV_ALL : PV_MINE;
    String g = server.arg("pwgrp");
    g.trim();
    settings.pwGroup = powerGroupIndex(settings.pwRegion, g) >= 0 ? g : String();
    settings.pwAddr = server.arg("pwaddr");
    settings.pwAddr.trim();
  }
  settings.demo = server.hasArg("demo");
  settings.viewMode = server.arg("view").toInt() ? VIEW_LOCAL : VIEW_UKRAINE;
  settings.slideSec = constrain(server.arg("slide").toInt(), 3, 120);

  const uint8_t loc = constrain(server.arg("loc").toInt(), 0, 2);
  const uint8_t uid = server.arg("uid").toInt();
  const String slat = server.arg("lat"), slon = server.arg("lon");
  const float lat = slat.length() ? slat.toFloat() : NAN, lon = slon.length() ? slon.toFloat() : NAN;
  if (loc != settings.locMode || uid != settings.manualUid ||
      (loc == LOC_COORDS && (lat != settings.lat || lon != settings.lon)))
    flags |= WEB_LOCATION;
  settings.locMode = loc;
  settings.manualUid = uid;
  if (!isnan(lat) && !isnan(lon) && lat > 40 && lat < 56 && lon > 20 && lon < 42) {
    settings.lat = lat;
    settings.lon = lon;
  } else if (loc == LOC_COORDS) {
    settings.locMode = LOC_AUTO;  // некорректные координаты
  }

  settings.brightness = constrain(server.arg("br").toInt(), BRIGHT_MIN_DAY, 255);
  settings.nightBrightness = constrain(server.arg("nbr").toInt(), 0, 255);
  settings.nightFrom = constrain(server.arg("nfrom").toInt(), 0, 23);
  settings.nightTo = constrain(server.arg("nto").toInt(), 0, 23);
  settings.buzzer = server.hasArg("buzz");
  if (server.hasArg("vol")) settings.volume = constrain(server.arg("vol").toInt(), 0, 100);
  uint32_t mask = 0;
  for (int i = 0; i < MAX_UID; ++i)
    if (server.hasArg("ig" + String(i))) mask |= 1UL << i;
  settings.ignoreMask = mask;
  settings.save();
  if (g_onChange) g_onChange(flags);
  redirectHome();
}

static void handleState() {
  JsonDocument d;
  {
    ShLock l;
    d["lat"] = sh.lat;
    d["lon"] = sh.lon;
    d["geoSource"] = sh.geoSource;
    d["alertsHttp"] = sh.lastHttp;
    d["alertsSource"] = srcName(sh.active);
    d["alertsPrimary"] = srcName(sh.primary);
    d["alertsAgeSec"] = sh.alertsOkMs ? (long)((millis() - sh.alertsOkMs) / 1000) : -1L;
    JsonObject lv = d["levels"].to<JsonObject>();
    for (int i = 0; i < MAX_UID; ++i)
      if (sh.alerts.level[i]) lv[String(i)] = sh.alerts.level[i];
    JsonArray subs = d["subs"].to<JsonArray>();
    for (const SubAlert& s : sh.alerts.subs) {
      JsonObject o = subs.add<JsonObject>();
      o["oblast"] = s.oblast;
      o["title"] = s.title;
      o["raion"] = s.raion;
      o["key"] = s.titleKey;
    }
    d["weatherTemp"] = sh.weather.temp;
    JsonObject pw = d["power"].to<JsonObject>();
    pw["ok"] = sh.power.ok;
    pw["region"] = powerRegionName(sh.power.region);
    pw["days"] = sh.power.days.size();
    pw["dtek"] = sh.power.dtekUpdate;
    pw["mirror"] = powerMirror();
    pw["srcAgeMin"] = sh.power.srcUpdated ? (long)((time(nullptr) - sh.power.srcUpdated) / 60) : -1L;
  }
  d["heap"] = ESP.getFreeHeap();
  d["psram"] = ESP.getFreePsram();
  d["uptimeSec"] = millis() / 1000;
  String out;
  serializeJsonPretty(d, out);
  server.send(200, "application/json; charset=utf-8", out);
}

static void handleUpdatePage() {
  String h = FPSTR(CSS);
  h += "<h1>Оновлення</h1><p>Прошивка: <code>.pio/build/&lt;env&gt;/firmware.bin</code><br>"
       "Карти й шрифти: <code>.pio/build/&lt;env&gt;/littlefs.bin</code> (ім'я файлу має містити «littlefs»)</p>"
       "<form method=post enctype=multipart/form-data><input type=file name=f><button>Завантажити</button></form>";
  server.send(200, "text/html; charset=utf-8", h);
}

static void handleUpdateUpload() {
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    const int cmd = up.filename.indexOf("littlefs") >= 0 ? U_SPIFFS : U_FLASH;
    if (!Update.begin(UPDATE_SIZE_UNKNOWN, cmd)) Update.printError(Serial);
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (Update.write(up.buf, up.currentSize) != up.currentSize) Update.printError(Serial);
  } else if (up.status == UPLOAD_FILE_END) {
    if (!Update.end(true)) Update.printError(Serial);
  }
}

static void handleUpdateDone() {
  const bool ok = !Update.hasError();
  server.sendHeader("Connection", "close");
  server.send(200, "text/plain; charset=utf-8", ok ? "OK, перезавантаження…" : "Помилка оновлення");
  delay(800);
  if (ok) ESP.restart();
}

void webBegin(const MapData* ua, void (*onChange)(uint8_t)) {
  g_ua = ua;
  g_onChange = onChange;
  server.on("/", HTTP_GET, handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/relocate", HTTP_POST, [] {
    settings.locMode = LOC_AUTO;
    settings.save();
    if (g_onChange) g_onChange(WEB_LOCATION);
    redirectHome();
  });
  server.on("/reboot", HTTP_POST, [] {
    server.send(200, "text/plain; charset=utf-8", "Перезавантаження…");
    delay(500);
    ESP.restart();
  });
  server.on("/wifireset", HTTP_POST, [] {
    server.send(200, "text/plain; charset=utf-8", "Wi-Fi скинуто. Підключіться до мережі " + String(AP_NAME));
    delay(500);
    WiFiManager wm;
    wm.resetSettings();
    ESP.restart();
  });
  server.on("/testsound", HTTP_POST, [] {
    audioPlay((Sound)constrain(server.arg("s").toInt(), 0, SND_COUNT - 1));
    redirectHome();
  });
  server.on("/api/state", HTTP_GET, handleState);
  server.on("/update", HTTP_GET, handleUpdatePage);
  server.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  server.begin();
}

void webLoop() { server.handleClient(); }

WebServer& webServer() { return server; }
