#pragma once
// Данные, которыми обмениваются сетевая задача (ядро 0) и интерфейс (ядро 1).
#include <Arduino.h>

#include "alerts.h"
#include "feed.h"
#include "fx.h"
#include "power.h"
#include "settings.h"
#include "weather.h"

struct SrcState {          // состояние одного источника тревог
  int http = 0;            // последний код (-100 — нет токена/ключа, 0 — ещё не опрашивался)
  uint32_t okMs = 0;       // millis() последнего успешного ответа
};

struct Shared {
  SemaphoreHandle_t mtx = nullptr;
  AlertSnapshot alerts;
  Weather weather;
  FxRates fx;
  Feed feed;
  bool wantFeed = true;
  bool feedFast = false;  // идёт тревога — обновлять ленту чаще

  // настройки источника (копия settings, чтобы не трогать String из другого ядра)
  String token, uaKey;
  uint8_t alertSrc = SRC_AUTO;
  bool fallback = true;
  bool wantFx = true;

  bool wantPower = true;
  uint8_t powerRegion = 0;
  Power power;

  SrcState src[SRC_COUNT];
  uint8_t primary = SRC_SIREN;  // какой источник выбран (SRC_AUTO уже раскрыт)
  uint8_t active = SRC_SIREN;   // откуда сейчас берутся данные (может быть резервный)
  int lastHttp = 0;             // код основного источника
  uint32_t alertsOkMs = 0;      // millis() последнего успешного ответа активного источника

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
