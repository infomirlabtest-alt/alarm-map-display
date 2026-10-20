#include "weather.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include "timeutil.h"

bool fetchWeather(float lat, float lon, Weather& out) {
  char url[400];
  snprintf(url, sizeof url,
           "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&current=temperature_2m,relative_humidity_2m,apparent_temperature,weather_code,"
           "wind_speed_10m,is_day"
           "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
           "&wind_speed_unit=ms&timezone=auto&forecast_days=4",
           lat, lon);
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(15000);
  if (!http.begin(client, url)) return false;
  const int code = http.GET();
  if (code != 200) {
    log_w("open-meteo: %d", code);
    http.end();
    return false;
  }
  JsonDocument doc;
  const DeserializationError err = deserializeJson(doc, http.getString());
  http.end();
  if (err) return false;

  Weather w;
  JsonObjectConst cur = doc["current"];
  w.temp = cur["temperature_2m"] | NAN;
  w.feels = cur["apparent_temperature"] | NAN;
  w.humidity = cur["relative_humidity_2m"] | -1;
  w.wind = cur["wind_speed_10m"] | NAN;
  w.code = cur["weather_code"] | -1;
  w.isDay = (cur["is_day"] | 1) != 0;

  JsonObjectConst d = doc["daily"];
  JsonArrayConst times = d["time"];
  for (size_t i = 0; i < 4 && i < times.size(); ++i) {
    int Y = 0, M = 0, D = 0;
    sscanf(times[i] | "", "%d-%d-%d", &Y, &M, &D);
    DayForecast& f = w.days[i];
    f.wday = (uint8_t)((daysFromCivil(Y, M, D) % 7 + 11) % 7);  // 1970-01-01 — четверг
    f.mday = D;
    f.month = M;
    f.tmax = d["temperature_2m_max"][i] | NAN;
    f.tmin = d["temperature_2m_min"][i] | NAN;
    f.code = d["weather_code"][i] | -1;
    f.precipProb = d["precipitation_probability_max"][i] | -1;
  }
  w.ok = !isnan(w.temp);
  w.updated = time(nullptr);
  if (w.ok) out = w;
  return w.ok;
}

const char* weatherText(int c) {
  switch (c) {
    case 0: return "Ясно";
    case 1: return "Переважно ясно";
    case 2: return "Мінлива хмарність";
    case 3: return "Хмарно";
    case 45: case 48: return "Туман";
    case 51: case 53: case 55: return "Мряка";
    case 56: case 57: return "Крижана мряка";
    case 61: return "Невеликий дощ";
    case 63: return "Дощ";
    case 65: return "Сильний дощ";
    case 66: case 67: return "Крижаний дощ";
    case 71: return "Невеликий сніг";
    case 73: return "Сніг";
    case 75: return "Сильний сніг";
    case 77: return "Снігова крупа";
    case 80: case 81: return "Злива";
    case 82: return "Сильна злива";
    case 85: case 86: return "Снігопад";
    case 95: return "Гроза";
    case 96: case 99: return "Гроза з градом";
    default: return "—";
  }
}

int weatherIcon(int c) {
  if (c <= 0) return 0;
  if (c == 1) return 1;
  if (c == 2) return 1;
  if (c == 3) return 2;
  if (c == 45 || c == 48) return 3;
  if ((c >= 71 && c <= 77) || c == 85 || c == 86) return 5;
  if (c >= 95) return 6;
  return 4;
}
