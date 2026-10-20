#pragma once
#include "alerts.h"
#include "config.h"
#include "lgfx_board.h"
#include "mapdata.h"
#include "weather.h"

enum Screen : uint8_t {
  SCR_CLOCK,
  SCR_WEATHER,
  SCR_MAP_UA,
  SCR_LOCAL,
  SCR_MENU,
  SCR_PICK_OBLAST,
  SCR_PICK_POINT,
  SCR_INFO,
};

namespace col {
constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
constexpr uint16_t BG = rgb(11, 15, 20);
constexpr uint16_t BAR = rgb(20, 26, 34);
constexpr uint16_t PANEL = rgb(17, 22, 29);
constexpr uint16_t TEXT = rgb(232, 236, 240);
constexpr uint16_t DIM = rgb(140, 150, 162);
constexpr uint16_t EDGE = rgb(95, 125, 110);
constexpr uint16_t EDGE_DIM = rgb(48, 66, 58);
constexpr uint16_t CALM = rgb(30, 62, 45);
constexpr uint16_t FULL = rgb(211, 47, 47);
constexpr uint16_t PART = rgb(239, 108, 0);
constexpr uint16_t YEL = rgb(249, 168, 37);
constexpr uint16_t OK = rgb(56, 142, 60);
constexpr uint16_t ACCENT = rgb(64, 160, 255);
constexpr uint16_t BTN = rgb(36, 46, 58);
constexpr uint16_t BTN_ON = rgb(25, 95, 160);
constexpr uint16_t WHITE = 0xFFFF;
constexpr uint16_t BLACK = 0x0000;
}  // namespace col

struct UiCtx {
  const AlertSnapshot* al = nullptr;
  const Weather* wx = nullptr;
  const MapData* ua = nullptr;
  const MapData* local = nullptr;
  int myUid = -1, myRaion = -1, myHromada = -1;
  bool myPx = false;  // известны координаты пользователя
  float myUaX = 0, myUaY = 0, myLocX = 0, myLocY = 0;
  String myLabel;         // «Золочівська громада» и т.п.
  uint8_t myLevel = 0;    // 0 — тихо, 1 — тревога в части области, 2 — тревога у вас
  int activeCount = 0;    // областей в тревоге (без игнорируемых)
  bool demo = false, wifiOk = false, stale = false, buzzer = true;
  int rssi = 0;
  uint8_t viewMode = 0;
  String ip, alertError;
};

void uiTopBar(LGFX_Sprite& c, const UiCtx& u, const String& title, uint16_t titleColor);
void uiClock(LGFX_Sprite& c, const UiCtx& u);
void uiWeather(LGFX_Sprite& c, const UiCtx& u);
void uiUkraine(LGFX_Sprite& c, const UiCtx& u, bool pick);
void uiLocal(LGFX_Sprite& c, const UiCtx& u, const MapData& m, bool pick);
void uiMenu(LGFX_Sprite& c, const UiCtx& u);
void uiInfo(LGFX_Sprite& c, const String& title, const String& text, uint16_t bg);

int uiMenuHit(int x, int y);         // 0..7 или -1
int uiPanelButtonHit(int x, int y);  // 0 «Вся область», 1 «Назад», -1

uint8_t localRegionLevel(const AlertSnapshot& al, const MapData& m, int idx);
uint16_t oblastColor(const AlertSnapshot& al, int uid);
