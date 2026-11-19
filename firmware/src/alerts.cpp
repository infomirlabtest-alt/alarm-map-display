#include "alerts.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include <algorithm>

#include "names.h"
#include "timeutil.h"

static const uint8_t OBLAST_UIDS[] = {3,  4,  5,  8,  9,  10, 11, 12, 13, 14, 15, 16, 17, 18,
                                      19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31};

bool isOblastUid(int uid) {
  for (auto u : OBLAST_UIDS)
    if (u == uid) return true;
  return false;
}

// UID области по названию из поля location_oblast. Поле location_oblast_uid для районов и громад
// ненадёжно: у громад там бывает UID самой громады (например, 1313 у Вовчанской).
static int oblastUidByName(const char* name) {
  if (!name || !*name) return -1;
  struct N {
    const char* stem;
    uint8_t uid;
  };
  static const N T[] = {{"Хмельницьк", 3},  {"Вінницьк", 4},   {"Рівненськ", 5},   {"Волинськ", 8},
                        {"Дніпропетровськ", 9}, {"Житомирськ", 10}, {"Закарпатськ", 11}, {"Запорізьк", 12},
                        {"Івано-Франківськ", 13}, {"Київськ", 14},  {"Кіровоградськ", 15}, {"Луганськ", 16},
                        {"Миколаївськ", 17}, {"Одеськ", 18},     {"Полтавськ", 19},   {"Сумськ", 20},
                        {"Тернопільськ", 21}, {"Харківськ", 22},  {"Херсонськ", 23},   {"Черкаськ", 24},
                        {"Чернігівськ", 25}, {"Чернівецьк", 26}, {"Львівськ", 27},    {"Донецьк", 28},
                        {"Автономна Республіка Крим", 29}, {"м. Севастополь", 30}, {"м. Київ", 31}};
  for (const N& n : T)
    if (!strncmp(name, n.stem, strlen(n.stem))) return n.uid;
  return -1;
}

const KindInfo KIND_INFO[] = {
    {K_NUKE, "ЯДЕР", "Ядерна загроза", 230, 0, 230},
    {K_CHEM, "ХІМ", "Хімічна загроза", 150, 220, 0},
    {K_BALLISTIC, "БАЛ", "Балістичні ракети", 255, 50, 50},
    {K_URBAN, "БОЇ", "Вуличні бої", 190, 0, 0},
    {K_CRUISE, "КР", "Крилаті ракети", 255, 90, 60},
    {K_MISSILE, "РАК", "Ракетна небезпека", 255, 110, 70},
    {K_MIG31, "МіГ", "Зліт МіГ-31К", 255, 130, 0},
    {K_KAB, "КАБ", "Керовані авіабомби", 255, 160, 0},
    {K_STRATAVIA, "СТР", "Стратегічна авіація", 255, 180, 60},
    {K_TACAVIA, "АВІА", "Тактична авіація", 255, 190, 80},
    {K_DRONE, "БпЛА", "Ударні БпЛА", 255, 210, 0},
    {K_ART, "АРТ", "Артобстріл", 230, 120, 40},
    {K_AIRDEF, "ППО", "Робота ППО", 100, 180, 255},
    {K_AIR, "ТРИВ", "Повітряна тривога", 211, 47, 47},
};
const int KIND_COUNT = sizeof(KIND_INFO) / sizeof(KIND_INFO[0]);

const KindInfo* topKind(uint16_t kinds) {
  for (int i = 0; i < KIND_COUNT; ++i)
    if (KIND_INFO[i].bit != K_AIR && (kinds & KIND_INFO[i].bit)) return &KIND_INFO[i];
  return nullptr;
}

static uint16_t kindFromAlertType(const char* t) {
  if (!t || !strcmp(t, "air_raid")) return K_AIR;
  if (!strcmp(t, "artillery_shelling")) return K_ART;
  if (!strcmp(t, "urban_fights")) return K_URBAN;
  if (!strcmp(t, "chemical")) return K_CHEM;
  if (!strcmp(t, "nuclear")) return K_NUKE;
  return K_AIR;
}

static uint16_t kindFromThreat(const char* t) {
  if (!t) return 0;
  if (!strcmp(t, "drones")) return K_DRONE;
  if (!strcmp(t, "ballistic_missiles")) return K_BALLISTIC;
  if (!strcmp(t, "cruise_missiles")) return K_CRUISE;
  if (!strcmp(t, "unspecified_missiles")) return K_MISSILE;
  if (!strcmp(t, "guided_aerial_bombs")) return K_KAB;
  if (!strcmp(t, "tactic_aircraft_activity")) return K_TACAVIA;
  if (!strcmp(t, "strategic_aircraft_activity")) return K_STRATAVIA;
  if (!strcmp(t, "mig31k_departure")) return K_MIG31;
  if (!strcmp(t, "air_defense")) return K_AIRDEF;
  return 0;  // unknown
}

static int toInt(JsonVariantConst v) {
  if (v.is<const char*>()) return atoi(v.as<const char*>());
  return v.as<int>();
}

int fetchAlerts(const String& token, AlertSnapshot& out, String& lastModified) {
  WiFiClientSecure client;
  client.setInsecure();  // без пиннинга сертификата: устройство только читает публичные данные
  HTTPClient http;
  http.useHTTP10(true);  // без chunked — чтобы парсить поток напрямую
  http.setTimeout(15000);
  if (!http.begin(client, "https://api.alerts.in.ua/v1/alerts/active.json")) return -1;
  http.addHeader("Authorization", "Bearer " + token);
  http.setUserAgent("AlarmMapDisplay/" FW_VERSION);
  if (lastModified.length()) http.addHeader("If-Modified-Since", lastModified);
  const char* keys[] = {"Last-Modified"};
  http.collectHeaders(keys, 1);

  const int code = http.GET();
  if (code != 200) {
    http.end();
    return code;
  }

  JsonDocument filter;
  JsonObject fa = filter["alerts"].add<JsonObject>();
  for (const char* k : {"location_type", "location_uid", "location_oblast_uid", "location_oblast", "location_title",
                        "location_raion", "alert_type", "alert_level", "started_at"})
    fa[k] = true;
  fa["threats"][0]["threat_type"] = true;

  SpiRamAllocator alloc;
  JsonDocument doc(&alloc);
  const DeserializationError err =
      deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  const String lm = http.header("Last-Modified");
  http.end();
  if (err) {
    log_e("alerts json: %s", err.c_str());
    return -2;
  }

  AlertSnapshot s;
  bool red[MAX_UID] = {};
  for (JsonObjectConst a : doc["alerts"].as<JsonArrayConst>()) {
    const int uid = toInt(a["location_uid"]);
    int ob = oblastUidByName(a["location_oblast"] | "");
    if (ob < 0) ob = toInt(a["location_oblast_uid"]);
    const char* lt = a["location_type"] | "";
    uint16_t k = kindFromAlertType(a["alert_type"] | "air_raid");
    for (JsonObjectConst t : a["threats"].as<JsonArrayConst>()) k |= kindFromThreat(t["threat_type"] | "");
    const bool isRed = strcmp(a["alert_level"] | "red", "yellow") != 0;
    const time_t st = parseIsoUtc(a["started_at"] | "");

    const bool whole = isOblastUid(uid) && (!strcmp(lt, "oblast") || uid == 30 || uid == 31);
    if (whole) {  // область целиком, Киев, Севастополь, Крым
      s.level[uid] = 2;
      s.kinds[uid] |= k;
      if (!s.since[uid] || (st && st < s.since[uid])) s.since[uid] = st;
      red[uid] |= isRed;
    } else if (isOblastUid(ob)) {
      if (s.level[ob] < 1) s.level[ob] = 1;
      s.kinds[ob] |= k;
      red[ob] |= isRed;
      if (!s.since[ob] || (st && st < s.since[ob])) s.since[ob] = st;
      SubAlert sa;
      sa.oblast = ob;
      sa.type = !strcmp(lt, "raion") ? SUB_RAION : (!strcmp(lt, "city") ? SUB_CITY : SUB_HROMADA);
      sa.red = isRed;
      sa.kinds = k;
      sa.since = st;
      sa.title = a["location_title"] | "";
      sa.raion = a["location_raion"] | "";
      sa.titleKey = nameKey(sa.title);
      sa.raionKey = nameKey(sa.raion);
      s.subs.push_back(std::move(sa));
    }
  }
  // Районов в области (по справочнику ukrainealarm, 2026). Если тревога во всех районах — это вся область.
  static const uint8_t RAIONS[MAX_UID] = {0, 0, 0, 3, 6, 4, 0, 0, 4, 7, 4, 6, 5, 6, 7, 4,
                                          4, 4, 7, 4, 5, 3, 7, 5, 4, 5, 3, 7, 8, 0, 0, 0};
  for (int ob = 0; ob < MAX_UID; ++ob) {
    if (!RAIONS[ob] || s.level[ob] != 1) continue;
    std::vector<String> seen;
    for (const SubAlert& sa : s.subs)
      if (sa.oblast == ob && sa.type == SUB_RAION &&
          std::find(seen.begin(), seen.end(), sa.titleKey) == seen.end())
        seen.push_back(sa.titleKey);
    if (seen.size() >= RAIONS[ob]) s.level[ob] = 2;
  }
  for (int i = 0; i < MAX_UID; ++i) s.yellowOnly[i] = s.level[i] && !red[i];
  s.valid = true;
  s.fetchedAt = time(nullptr);
  out = std::move(s);
  lastModified = lm;
  return 200;
}

// Отладка: начало сырого ответа alerts.in.ua (без If-Modified-Since). Токен в ответ не попадает.
String fetchAlertsRaw(const String& token, size_t maxLen) {
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(15000);
  if (!http.begin(client, "https://api.alerts.in.ua/v1/alerts/active.json")) return "begin failed";
  http.addHeader("Authorization", "Bearer " + token);
  http.setUserAgent("AlarmMapDisplay/" FW_VERSION);
  const int code = http.GET();
  String out = "HTTP " + String(code) + " len " + String(http.getSize()) + "\n";
  if (code == 200) {
    WiFiClient* s = http.getStreamPtr();
    const uint32_t t0 = millis();
    while (out.length() < maxLen && millis() - t0 < 8000 && (s->connected() || s->available())) {
      while (s->available() && out.length() < maxLen) out += (char)s->read();
      delay(5);
    }
  }
  http.end();
  return out;
}
