#pragma once
// Данные, которыми обмениваются сетевая задача (ядро 0) и интерфейс (ядро 1).
#include <Arduino.h>

#include "alerts.h"
#include "weather.h"

struct Shared {
  SemaphoreHandle_t mtx = nullptr;
  AlertSnapshot alerts;
  Weather weather;
  String token;
  int lastHttp = 0;          // последний код alerts.in.ua (-100 — нет токена)
  uint32_t alertsOkMs = 0;   // millis() последнего успешного ответа (200/304)

  float lat = NAN, lon = NAN;
  bool geoOk = false;
  bool autoLoc = true;
  String geoSource;
  uint32_t geoVersion = 0;

  bool relocateReq = false;
  bool weatherReq = false;
};

extern Shared sh;

struct ShLock {
  ShLock() { xSemaphoreTake(sh.mtx, portMAX_DELAY); }
  ~ShLock() { xSemaphoreGive(sh.mtx); }
};
