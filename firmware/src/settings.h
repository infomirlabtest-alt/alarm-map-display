#pragma once
#include <Arduino.h>

enum ViewMode : uint8_t { VIEW_UKRAINE = 0, VIEW_LOCAL = 1 };
enum LocMode : uint8_t { LOC_AUTO = 0, LOC_OBLAST = 1, LOC_COORDS = 2 };

// Источник данных о тревогах
enum AlertSrc : uint8_t {
  SRC_AUTO = 0,         // alerts.in.ua (если есть токен) → ukrainealarm (если есть ключ) → siren.pp.ua
  SRC_ALERTSINUA = 1,   // api.alerts.in.ua — с типами угроз, нужен токен
  SRC_UKRAINEALARM = 2, // api.ukrainealarm.com — нужен ключ
  SRC_SIREN = 3,        // siren.pp.ua — публичное зеркало ukrainealarm, без ключа
  SRC_COUNT
};

// Слайды в спокойное время (битовая маска)
inline const char* srcName(uint8_t s) {
  static const char* const N[SRC_COUNT] = {"Авто", "alerts.in.ua", "ukrainealarm.com", "siren.pp.ua"};
  return s < SRC_COUNT ? N[s] : "?";
}

enum SlideBit : uint8_t { SL_CLOCK = 1, SL_WEATHER = 2, SL_MAP = 4, SL_FX = 8, SL_FEED = 16, SL_POWER = 32 };
constexpr uint8_t SL_ALL = 63;
constexpr int SL_COUNT = 6;

enum PowerView : uint8_t { PV_MINE = 0, PV_ALL = 1 };

struct Settings {
  String token;                       // токен alerts.in.ua
  String uaKey;                       // ключ api.ukrainealarm.com
  uint8_t alertSrc = SRC_AUTO;
  bool fallback = true;               // при сбое основного источника — siren.pp.ua
  uint8_t slides = SL_ALL;
  bool anim = true;                   // анимация смены экранов
  uint8_t pwRegion = 0;               // PowerRegion: чей график отключений
  String pwGroup;                     // очередь «4.1», пусто — не выбрана
  uint8_t pwView = PV_MINE;           // моя очередь или таблица всех
  String pwAddr;                      // адрес — только подпись на экране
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
  // Разовая просьба открыть точку настройки Wi-Fi после перезагрузки
  static void requestPortal();
  static bool takePortalRequest();
};

extern Settings settings;
