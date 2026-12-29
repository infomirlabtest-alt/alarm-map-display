#pragma once
#include <Arduino.h>

#define FW_VERSION "1.3.3"

#ifndef BUZZER_PIN
#define BUZZER_PIN 17
#endif

// Геометрия экрана: верхняя строка, карта 640x440 слева, информационная панель справа.
constexpr int SCREEN_W = 800;
constexpr int SCREEN_H = 480;
constexpr int TOPBAR_H = 40;
constexpr int MAP_X = 0;
constexpr int MAP_Y = TOPBAR_H;
constexpr int MAP_W = 640;
constexpr int MAP_H = SCREEN_H - TOPBAR_H;
constexpr int PANEL_X = MAP_W;
constexpr int PANEL_W = SCREEN_W - MAP_W;

// alerts.in.ua: мягкий лимит 8–10 запросов/мин с IP. 15 c = 4 запроса/мин.
constexpr uint32_t ALERTS_POLL_MS = 15000;
constexpr uint32_t ALERTS_STALE_MS = 120000;
constexpr uint32_t ALERTS_NODATA_MS = 10UL * 60 * 1000;  // старым тревогам больше не верим: серая карта
constexpr uint32_t WEATHER_POLL_MS = 15UL * 60 * 1000;
constexpr uint32_t FX_POLL_MS = 30UL * 60 * 1000;
// Повітряні сили (t.me/s/kpszsu): чаще во время тревоги
constexpr uint32_t FEED_POLL_FAST_MS = 60UL * 1000;
constexpr uint32_t FEED_POLL_MS = 5UL * 60 * 1000;
constexpr time_t FEED_MAX_AGE_S = 3 * 3600;   // старше — не показываем
constexpr time_t FEED_SLIDE_AGE_S = 2 * 3600; // слайд в ротации, если есть сообщение не старше
constexpr uint32_t POWER_POLL_MS = 10UL * 60 * 1000;  // графики отключений
constexpr time_t POWER_STALE_S = 3 * 3600;             // источник давно не обновлялся — предупредить
constexpr uint32_t GEO_RETRY_MS = 5UL * 60 * 1000;

constexpr const char* TZ_INFO = "EET-2EEST,M3.5.0/3,M10.5.0/4";  // Europe/Kyiv
constexpr const char* HOSTNAME = "alarmmap";
constexpr const char* AP_NAME = "AlarmMap-Setup";

// Подсветка ниже ~20% на этой панели гаснет совсем — днём не опускаем ниже
constexpr uint8_t BRIGHT_MIN_DAY = 60;

constexpr int MAX_UID = 32;  // UID областей alerts.in.ua: 3..31
