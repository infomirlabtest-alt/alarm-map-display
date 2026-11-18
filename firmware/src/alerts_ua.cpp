// Тревоги из api.ukrainealarm.com (официальный API приложения «Повітряна тривога», нужен ключ)
// и siren.pp.ua (публичное зеркало того же API, без ключа). Формат v3 одинаковый:
//   /regions        — справочник: область → район → громада
//   /alerts/status  — lastActionIndex, меняется при любом изменении тревог
//   /alerts         — активные тревоги, по записи на регион (область, район, громада)
// Типов угроз (БпЛА, балістика…) здесь нет — только вид тревоги и уровень Red/Yellow.

#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include <algorithm>

#include "alerts.h"
#include "names.h"
#include "timeutil.h"

namespace {

enum RegType : uint8_t { RT_DISTRICT = 1, RT_COMMUNITY = 2 };

struct Reg {
  uint16_t id;
  uint8_t oblast;   // UID области (как в alerts.in.ua)
  uint8_t type;     // RegType
  uint16_t parent;  // для громады — id района
};

std::vector<Reg> g_regs;                 // отсортировано по id
std::vector<std::pair<uint16_t, String>> g_distNames;  // id района → название
uint8_t g_distCount[MAX_UID] = {};       // районов в области
bool g_ready = false;

// Области в справочнике ukrainealarm совпадают с UID alerts.in.ua, кроме Крыма.
// Харьков и Запорожье (город + громада) вынесены на верхний уровень отдельными записями.
int oblastOf(int stateId) {
  if (stateId == 9999) return 29;
  if (stateId == 1293) return 22;
  if (stateId == 564) return 12;
  return isOblastUid(stateId) ? stateId : -1;
}

const Reg* findReg(int id) {
  auto it = std::lower_bound(g_regs.begin(), g_regs.end(), id,
                             [](const Reg& r, int v) { return r.id < v; });
  return it != g_regs.end() && it->id == id ? &*it : nullptr;
}

const String* distName(int id) {
  for (auto& d : g_distNames)
    if (d.first == id) return &d.second;
  return nullptr;
}

int toInt(JsonVariantConst v) {
  if (v.is<const char*>()) return atoi(v.as<const char*>());
  return v.as<int>();
}

bool begin(HTTPClient& http, WiFiClientSecure& client, const char* base, const char* path, const String& key) {
  client.setInsecure();
  http.useHTTP10(true);
  http.setTimeout(15000);
  if (!http.begin(client, String(base) + path)) return false;
  if (key.length()) http.addHeader("Authorization", key);
  http.setUserAgent("AlarmMapDisplay/" FW_VERSION);
  return true;
}

uint16_t kindOf(const char* t) {
  if (!t || !strcmp(t, "AIR")) return K_AIR;
  if (!strcmp(t, "ARTILLERY")) return K_ART;
  if (!strcmp(t, "URBAN_FIGHTS")) return K_URBAN;
  if (!strcmp(t, "CHEMICAL")) return K_CHEM;
  if (!strcmp(t, "NUCLEAR")) return K_NUKE;
  return 0;  // INFO, UNKNOWN — не тревога
}

}  // namespace

bool uaRegionsReady() { return g_ready; }

bool uaFetchRegions(const char* base, const String& key) {
  WiFiClientSecure client;
  HTTPClient http;
  if (!begin(http, client, base, "/regions", key)) return false;
  const int code = http.GET();
  if (code != 200) {
    log_w("regions: %d", code);
    http.end();
    return false;
  }
  JsonDocument filter;
  JsonObject fs = filter["states"].add<JsonObject>();
  fs["regionId"] = true;
  JsonObject fd = fs["regionChildIds"].add<JsonObject>();
  fd["regionId"] = true;
  fd["regionName"] = true;
  fd["regionChildIds"][0]["regionId"] = true;

  SpiRamAllocator alloc;
  JsonDocument doc(&alloc);
  const DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (err) {
    log_e("regions json: %s", err.c_str());
    return false;
  }

  std::vector<Reg> regs;
  std::vector<std::pair<uint16_t, String>> names;
  uint8_t cnt[MAX_UID] = {};
  for (JsonObjectConst s : doc["states"].as<JsonArrayConst>()) {
    const int ob = oblastOf(toInt(s["regionId"]));
    if (ob < 0) continue;
    for (JsonObjectConst d : s["regionChildIds"].as<JsonArrayConst>()) {
      const int did = toInt(d["regionId"]);
      regs.push_back({(uint16_t)did, (uint8_t)ob, RT_DISTRICT, 0});
      names.emplace_back((uint16_t)did, String(d["regionName"] | ""));
      ++cnt[ob];
      for (JsonObjectConst c : d["regionChildIds"].as<JsonArrayConst>())
        regs.push_back({(uint16_t)toInt(c["regionId"]), (uint8_t)ob, RT_COMMUNITY, (uint16_t)did});
    }
  }
  if (regs.size() < 100) return false;  // явно что-то не то
  std::sort(regs.begin(), regs.end(), [](const Reg& a, const Reg& b) { return a.id < b.id; });
  g_regs = std::move(regs);
  g_distNames = std::move(names);
  memcpy(g_distCount, cnt, sizeof cnt);
  g_ready = true;
  log_i("regions: %u entries", (unsigned)g_regs.size());
  return true;
}

int uaFetchStatus(const char* base, const String& key, uint64_t& idx) {
  WiFiClientSecure client;
  HTTPClient http;
  if (!begin(http, client, base, "/alerts/status", key)) return -1;
  const int code = http.GET();
  if (code != 200) {
    http.end();
    return code;
  }
  // число больше 2^53 — читаем строкой, чтобы не потерять точность
  const String body = http.getString();
  http.end();
  const int p = body.indexOf("lastActionIndex");
  if (p < 0) return -2;
  int i = body.indexOf(':', p);
  if (i < 0) return -2;
  uint64_t v = 0;
  for (++i; i < (int)body.length(); ++i) {
    const char c = body[i];
    if (c >= '0' && c <= '9') v = v * 10 + (c - '0');
    else if (c != ' ' && c != '"') break;
  }
  idx = v;
  return 200;
}

int uaFetchAlerts(const char* base, const String& key, AlertSnapshot& out) {
  if (!g_ready) return -3;
  WiFiClientSecure client;
  HTTPClient http;
  if (!begin(http, client, base, "/alerts", key)) return -1;
  const int code = http.GET();
  if (code != 200) {
    http.end();
    return code;
  }
  JsonDocument filter;
  JsonObject fa = filter.add<JsonObject>();
  fa["regionId"] = true;
  fa["regionType"] = true;
  fa["regionName"] = true;
  JsonObject fx = fa["activeAlerts"].add<JsonObject>();
  fx["type"] = true;
  fx["lastUpdate"] = true;
  fx["activeAlertLevels"][0]["alertLevel"] = true;
  fx["activeAlertLevels"][0]["createdAt"] = true;

  SpiRamAllocator alloc;
  JsonDocument doc(&alloc);
  const DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (err) {
    log_e("ua alerts json: %s", err.c_str());
    return -2;
  }

  AlertSnapshot s;
  s.hasThreats = false;
  bool red[MAX_UID] = {};
  uint8_t distActive[MAX_UID] = {};
  auto since = [](time_t& dst, time_t st) {
    if (st && (!dst || st < dst)) dst = st;
  };

  for (JsonObjectConst e : doc.as<JsonArrayConst>()) {
    const int id = toInt(e["regionId"]);
    const char* rt = e["regionType"] | "";
    uint16_t k = 0;
    bool isRed = false;
    time_t st = 0;
    for (JsonObjectConst a : e["activeAlerts"].as<JsonArrayConst>()) {
      const uint16_t kk = kindOf(a["type"] | "AIR");
      if (!kk) continue;
      k |= kk;
      JsonArrayConst lv = a["activeAlertLevels"];
      if (lv.size() == 0) isRed = true;  // старый формат без уровней
      for (JsonObjectConst l : lv) {
        if (strcmp(l["alertLevel"] | "Red", "Yellow") != 0) isRed = true;
        since(st, parseIsoUtc(l["createdAt"] | ""));
      }
      if (!st) since(st, parseIsoUtc(a["lastUpdate"] | ""));
    }
    if (!k) continue;

    int ob = -1;
    SubAlert sa;
    if (!strcmp(rt, "State")) {
      ob = oblastOf(id);
      if (ob < 0) continue;
      if (id == ob || id == 9999) {  // вся область
        s.level[ob] = 2;
        s.kinds[ob] |= k;
        red[ob] |= isRed;
        since(s.since[ob], st);
        continue;
      }
      sa.type = SUB_CITY;  // Харьков / Запорожье с громадой
    } else {
      const Reg* r = findReg(id);
      if (!r) continue;
      ob = r->oblast;
      if (r->type == RT_DISTRICT) {
        sa.type = SUB_RAION;
        ++distActive[ob];
      } else {
        sa.type = SUB_HROMADA;
        if (const String* dn = distName(r->parent)) sa.raion = *dn;
      }
    }
    if (s.level[ob] < 1) s.level[ob] = 1;
    s.kinds[ob] |= k;
    red[ob] |= isRed;
    since(s.since[ob], st);
    sa.oblast = ob;
    sa.red = isRed;
    sa.kinds = k;
    sa.since = st;
    sa.title = e["regionName"] | "";
    sa.titleKey = nameKey(sa.title);
    sa.raionKey = nameKey(sa.raion);
    s.subs.push_back(std::move(sa));
  }
  // ukrainealarm часто объявляет тревогу всеми районами вместо области целиком
  for (int i = 0; i < MAX_UID; ++i)
    if (g_distCount[i] && distActive[i] >= g_distCount[i]) s.level[i] = 2;
  for (int i = 0; i < MAX_UID; ++i) s.yellowOnly[i] = s.level[i] && !red[i];
  s.valid = true;
  s.fetchedAt = time(nullptr);
  out = std::move(s);
  return 200;
}
