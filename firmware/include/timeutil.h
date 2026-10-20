#pragma once
#include <Arduino.h>
#include <time.h>

// Количество дней от 1970-01-01 (алгоритм Howard Hinnant), без зависимости от TZ.
inline int32_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int32_t)doe - 719468;
}

// "2026-10-20T12:34:56.000Z" (UTC) -> time_t
inline time_t parseIsoUtc(const char* s) {
  if (!s || !*s) return 0;
  int Y, M, D, h, m, sec;
  if (sscanf(s, "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &m, &sec) != 6) return 0;
  return (time_t)daysFromCivil(Y, M, D) * 86400 + h * 3600 + m * 60 + sec;
}

inline bool timeValid() { return time(nullptr) > 1700000000; }

static const char* const UA_WDAY[] = {"Неділя", "Понеділок", "Вівторок", "Середа",
                                      "Четвер", "П'ятниця", "Субота"};
static const char* const UA_WDAY_SHORT[] = {"Нд", "Пн", "Вт", "Ср", "Чт", "Пт", "Сб"};
static const char* const UA_MONTH_GEN[] = {"січня",  "лютого",  "березня",  "квітня",
                                           "травня", "червня",  "липня",    "серпня",
                                           "вересня", "жовтня", "листопада", "грудня"};

// "1 год 25 хв" / "12 хв"
inline String fmtDuration(time_t sec) {
  if (sec < 0) sec = 0;
  long m = sec / 60;
  char b[32];
  if (m >= 60) snprintf(b, sizeof b, "%ld год %02ld хв", m / 60, m % 60);
  else snprintf(b, sizeof b, "%ld хв", m);
  return String(b);
}
