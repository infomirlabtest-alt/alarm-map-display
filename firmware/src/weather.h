#pragma once
#include <Arduino.h>

struct DayForecast {
  uint8_t wday = 0;  // 0 = неділя
  uint8_t mday = 0, month = 0;
  float tmin = NAN, tmax = NAN;
  int code = -1;
  int precipProb = -1;
};

struct Weather {
  bool ok = false;
  time_t updated = 0;
  float temp = NAN, feels = NAN, wind = NAN;
  int humidity = -1;
  int code = -1;  // WMO weather code
  bool isDay = true;
  DayForecast days[4];
};

// Open-Meteo: бесплатно, без ключа.
bool fetchWeather(float lat, float lon, Weather& out);
const char* weatherText(int code);
// 0 ясно, 1 малохмарно, 2 хмарно, 3 туман, 4 дощ, 5 сніг, 6 гроза
int weatherIcon(int code);
