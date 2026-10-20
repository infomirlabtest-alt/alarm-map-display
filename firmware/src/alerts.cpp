#include "alerts.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include "names.h"
#include "timeutil.h"

static const uint8_t OBLAST_UIDS[] = {3,  4,  5,  8,  9,  10, 11, 12, 13, 14, 15, 16, 17, 18,
                                      19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31};

bool isOblastUid(int uid) {
  for (auto u : OBLAST_UIDS)
    if (u == uid) return true;
  return false;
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

struct SpiRamAllocator : ArduinoJson::Allocator {
  void* allocate(size_t n) override { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM); }
  void deallocate(void* p) override { heap_caps_free(p); }
  void* reallocate(void* p, size_t n) override { return heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM); }
};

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
  for (const char* k : {"location_type", "location_uid", "location_oblast_uid", "location_title",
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
    const int ob = toInt(a["location_oblast_uid"]);
    const char* lt = a["location_type"] | "";
    uint16_t k = kindFromAlertType(a["alert_type"] | "air_raid");
    for (JsonObjectConst t : a["threats"].as<JsonArrayConst>()) k |= kindFromThreat(t["threat_type"] | "");
    const bool isRed = strcmp(a["alert_level"] | "red", "yellow") != 0;
    const time_t st = parseIsoUtc(a["started_at"] | "");

    if (isOblastUid(uid)) {  // область целиком, Киев, Севастополь, Крым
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
  for (int i = 0; i < MAX_UID; ++i) s.yellowOnly[i] = s.level[i] && !red[i];
  s.valid = true;
  s.fetchedAt = time(nullptr);
  out = std::move(s);
  lastModified = lm;
  return 200;
}
