#include "power.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include <algorithm>

#include "alerts.h"  // SpiRamAllocator
#include "config.h"
#include "timeutil.h"

struct RegionInfo {
  const char *id, *name, *url;
};
static const RegionInfo REG[PR_COUNT] = {
    {"odesa", "Одеса", "https://www.dtek-oem.com.ua/ua/shutdowns"},
    {"kyiv", "Київ", "https://www.dtek-kem.com.ua/ua/shutdowns"},
    {"kyiv-region", "Київ обл.", "https://www.dtek-krem.com.ua/ua/shutdowns"},
    {"dnipro", "Дніпро", "https://www.dtek-dnem.com.ua/ua/shutdowns"},
};

const char* powerRegionName(uint8_t r) { return REG[r < PR_COUNT ? r : 0].name; }
const char* powerRegionUrl(uint8_t r) { return REG[r < PR_COUNT ? r : 0].url; }
int powerGroupCount(uint8_t r) { return r == PR_KYIV ? 60 : 12; }

String powerGroupName(uint8_t r, int i) {
  if (r == PR_KYIV) return String(i + 1) + ".1";
  return String(i / 2 + 1) + "." + String(i % 2 + 1);
}

int powerGroupIndex(uint8_t r, const String& name) {
  if (name.length())
    for (int i = 0; i < powerGroupCount(r); ++i)
      if (powerGroupName(r, i) == name) return i;
  return -1;
}

int powerYmd(time_t t) {
  tm lt;
  localtime_r(&t, &lt);
  return (lt.tm_year + 1900) * 10000 + (lt.tm_mon + 1) * 100 + lt.tm_mday;
}

// Значение часа → состояние двух получасов
static void hourSlots(const char* v, uint8_t& a, uint8_t& b) {
  a = b = PS_UNKNOWN;
  if (!v) return;
  if (!strcmp(v, "yes")) a = b = PS_ON;
  else if (!strcmp(v, "no")) a = b = PS_OFF;
  else if (!strcmp(v, "maybe")) a = b = PS_MAYBE;
  else if (!strcmp(v, "first")) a = PS_OFF, b = PS_ON;
  else if (!strcmp(v, "second")) a = PS_ON, b = PS_OFF;
  else if (!strcmp(v, "mfirst")) a = PS_MAYBE, b = PS_ON;
  else if (!strcmp(v, "msecond")) a = PS_ON, b = PS_MAYBE;
}

bool fetchPower(uint8_t region, Power& out) {
  if (region >= PR_COUNT) return false;
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(15000);
  const String url =
      String("https://raw.githubusercontent.com/Baskerville42/outage-data-ua/main/data/") + REG[region].id + ".json";
  if (!http.begin(client, url)) return false;
  http.setUserAgent("AlarmMapDisplay/" FW_VERSION);
  const int code = http.GET();
  if (code != 200) {
    log_w("power: %d", code);
    http.end();
    return false;
  }
  JsonDocument filter;
  filter["lastUpdated"] = true;
  filter["fact"]["data"] = true;
  filter["fact"]["update"] = true;
  filter["attention"]["text"] = true;
  SpiRamAllocator alloc;
  JsonDocument doc(&alloc);
  const DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (err) {
    log_e("power json: %s", err.c_str());
    return false;
  }

  Power p;
  p.region = region;
  p.srcUpdated = parseIsoUtc(doc["lastUpdated"] | "");
  p.dtekUpdate = doc["fact"]["update"] | "";
  p.notice = doc["attention"]["text"] | "";
  p.notice.replace("\n", " ");
  const int n = powerGroupCount(region);
  for (JsonPairConst kv : doc["fact"]["data"].as<JsonObjectConst>()) {
    PowerDay d;
    d.ymd = powerYmd((time_t)strtoll(kv.key().c_str(), nullptr, 10));
    d.slots.assign((size_t)n * 48, PS_UNKNOWN);
    for (JsonPairConst g : kv.value().as<JsonObjectConst>()) {
      const char* name = g.key().c_str();
      if (strncmp(name, "GPV", 3)) continue;
      const int gi = powerGroupIndex(region, name + 3);
      if (gi < 0) continue;
      for (JsonPairConst h : g.value().as<JsonObjectConst>()) {
        const int hour = atoi(h.key().c_str()) - 1;  // «1» — с 00:00 до 01:00
        if (hour < 0 || hour > 23) continue;
        uint8_t a, b;
        hourSlots(h.value().as<const char*>(), a, b);
        d.slots[(size_t)gi * 48 + hour * 2] = a;
        d.slots[(size_t)gi * 48 + hour * 2 + 1] = b;
      }
    }
    p.days.push_back(std::move(d));
  }
  if (p.days.empty()) return false;
  std::sort(p.days.begin(), p.days.end(), [](const PowerDay& a, const PowerDay& b) { return a.ymd < b.ymd; });
  p.ok = true;
  p.updated = time(nullptr);
  out = std::move(p);
  return true;
}
