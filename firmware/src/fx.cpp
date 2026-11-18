#include "fx.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include "alerts.h"  // SpiRamAllocator
#include "timeutil.h"

static const uint16_t ISO[3] = {840, 978, 985};  // USD, EUR, PLN

static int getJson(const String& url, JsonDocument& doc) {
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(15000);
  if (!http.begin(client, url)) return -1;
  http.setUserAgent("AlarmMapDisplay/" FW_VERSION);
  const int code = http.GET();
  if (code != 200) {
    http.end();
    return code;
  }
  const DeserializationError err = deserializeJson(doc, http.getStream());
  http.end();
  return err ? -2 : 200;
}

// Курсы НБУ на дату (YYYYMMDD) или текущие (date = nullptr)
static bool nbu(const char* date, float out[3], char* dateStr) {
  String url = "https://bank.gov.ua/NBUStatService/v1/statdirectory/exchange?json";
  if (date) url += String("&date=") + date;
  SpiRamAllocator alloc;
  JsonDocument doc(&alloc);
  if (getJson(url, doc) != 200) return false;
  int found = 0;
  for (JsonObjectConst o : doc.as<JsonArrayConst>()) {
    const int r030 = o["r030"] | 0;
    for (int i = 0; i < 3; ++i)
      if (r030 == ISO[i]) {
        out[i] = o["rate"] | NAN;
        ++found;
        if (dateStr) strlcpy(dateStr, o["exchangedate"] | "", 12);
      }
  }
  return found > 0;
}

bool fetchFx(FxRates& out) {
  float cur[3] = {NAN, NAN, NAN}, prev[3] = {NAN, NAN, NAN};
  char d[12] = "";
  if (!nbu(nullptr, cur, d)) return false;
  // предыдущий день относительно даты курса (НБУ отдаёт курс и на выходные)
  int D = 0, M = 0, Y = 0;
  if (sscanf(d, "%d.%d.%d", &D, &M, &Y) == 3) {
    const time_t t = (time_t)(daysFromCivil(Y, M, D) - 1) * 86400;
    tm g;
    gmtime_r(&t, &g);
    char q[12];
    snprintf(q, sizeof q, "%04d%02d%02d", g.tm_year + 1900, g.tm_mon + 1, g.tm_mday);
    nbu(q, prev, nullptr);
  }
  FxRates r = out;  // monobank из прошлого раза остаётся, если сейчас не ответит
  for (int i = 0; i < 3; ++i) {
    r.r[i].nbu = cur[i];
    r.r[i].nbuPrev = prev[i];
  }
  strlcpy(r.nbuDate, d, sizeof r.nbuDate);

  static uint32_t monoAt = 0;
  if (!monoAt || millis() - monoAt > 5UL * 60 * 1000) {
    monoAt = millis();
    SpiRamAllocator alloc;
    JsonDocument doc(&alloc);
    if (getJson("https://api.monobank.ua/bank/currency", doc) == 200) {
      for (JsonObjectConst o : doc.as<JsonArrayConst>()) {
        if ((o["currencyCodeB"] | 0) != 980) continue;
        const int a = o["currencyCodeA"] | 0;
        for (int i = 0; i < 3; ++i)
          if (a == ISO[i]) {
            const float cross = o["rateCross"] | NAN;
            r.r[i].buy = o["rateBuy"] | cross;
            r.r[i].sell = o["rateSell"] | cross;
          }
      }
      r.monoOk = true;
    }
  }
  r.ok = true;
  r.updated = time(nullptr);
  out = r;
  return true;
}
