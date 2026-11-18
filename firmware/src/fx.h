#pragma once
#include <Arduino.h>

// Курсы валют: официальный курс НБУ (+ изменение к предыдущему дню) и курс monobank.
// Оба API бесплатные и без ключа.
struct FxRate {
  const char* code = "";     // "USD"
  float nbu = NAN;           // официальный курс на дату nbuDate
  float nbuPrev = NAN;       // на предыдущий день
  float buy = NAN, sell = NAN;  // monobank
};

struct FxRates {
  bool ok = false;
  time_t updated = 0;
  char nbuDate[12] = "";     // "18.11.2026"
  bool monoOk = false;
  FxRate r[3];
  FxRates() {
    r[0].code = "USD";
    r[1].code = "EUR";
    r[2].code = "PLN";
  }
};

// Обновляет out; false — если НБУ не ответил (monobank — по возможности, не чаще раза в 5 мин).
bool fetchFx(FxRates& out);
