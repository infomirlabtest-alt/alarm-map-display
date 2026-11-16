#pragma once
#include <Arduino.h>

enum ViewMode : uint8_t { VIEW_UKRAINE = 0, VIEW_LOCAL = 1 };
enum LocMode : uint8_t { LOC_AUTO = 0, LOC_OBLAST = 1, LOC_COORDS = 2 };

struct Settings {
  String token;                       // токен alerts.in.ua
  uint8_t viewMode = VIEW_LOCAL;      // что считать «тревогой» и что показывать
  uint8_t locMode = LOC_AUTO;         // как определять местоположение
  uint8_t manualUid = 31;             // область при LOC_OBLAST
  float lat = NAN, lon = NAN;         // координаты при LOC_COORDS
  uint8_t brightness = 200;           // дневная яркость
  uint8_t nightBrightness = 25;       // ночная яркость
  uint8_t nightFrom = 23, nightTo = 7;
  uint8_t slideSec = 10;              // длительность слайда
  bool buzzer = true;
  uint8_t volume = 70;                // громкость динамика, %
  bool demo = false;
  // Области, которые не считаются «тревогой» в режиме «Вся Україна»
  // (по умолчанию — постоянно оккупированные: Луганская, Крым, Севастополь).
  uint32_t ignoreMask = (1UL << 16) | (1UL << 29) | (1UL << 30);

  void load();
  void save();
};

extern Settings settings;
