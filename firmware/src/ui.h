#pragma once
#include "alerts.h"
#include "config.h"
#include "lgfx_board.h"
#include "mapdata.h"
#include "feed.h"
#include "fx.h"
#include "netmon.h"
#include "power.h"
#include "settings.h"
#include "weather.h"

enum Screen : uint8_t {
  SCR_CLOCK,
  SCR_WEATHER,
  SCR_MAP_UA,
  SCR_LOCAL,
  SCR_FX,
  SCR_FEED,
  SCR_POWER,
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
constexpr uint16_t NODATA = rgb(62, 66, 72);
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
  const FxRates* fx = nullptr;
  const Feed* feed = nullptr;
  bool audio = false;            // есть динамик
  uint8_t menuPage = 0;
  uint8_t primarySrc = 0, activeSrc = 0;
  int srcHttp[SRC_COUNT] = {};
  bool hasToken = false, hasKey = false;
  bool noData = false;      // источники тревог давно не отвечают
  time_t lastDataAt = 0;    // когда был последний ответ (0 — не было)
  const Power* power = nullptr;
  int powerPage = 0;
  // вкладка «Мережа»
  NetInfo net;
  String ssid, gateway, dns, mac;
  int channel = 0;
  bool netConfirm = false;
  long alertsAgeS = -1;
};

// Экранные настройки: вкладки слева, строки с элементами справа.
enum MenuPage : uint8_t { MP_MAIN, MP_SCREEN, MP_SOUND, MP_SOURCE, MP_SLIDES, MP_POWER, MP_NET, MP_COUNT };
enum MenuAct : uint8_t {
  MA_NONE, MA_PAGE, MA_CLOSE,
  MA_VIEW, MA_PICKLOC, MA_AUTOLOC, MA_DEMO,
  MA_BR_DAY, MA_BR_NIGHT, MA_NIGHT_FROM, MA_NIGHT_TO, MA_SLIDE_SEC, MA_ANIM,
  MA_SOUND, MA_VOL, MA_TEST_ALERT, MA_TEST_CLEAR,
  MA_SRC, MA_FALLBACK,
  MA_SLIDE_BIT,
  MA_PW_VIEW, MA_PW_REGION, MA_PW_GROUP, MA_PW_STEP,
  MA_NET_RECONNECT, MA_NET_PORTAL,
};
struct MenuHit {
  uint8_t act = MA_NONE;
  int value = 0;        // номер вкладки, ±1 для степпера, значение слайдера, бит слайда…
  bool slider = false;  // можно тянуть пальцем
};

void uiTopBar(LGFX_Sprite& c, const UiCtx& u, const String& title, uint16_t titleColor);
void uiClock(LGFX_Sprite& c, const UiCtx& u);
void uiWeather(LGFX_Sprite& c, const UiCtx& u);
void uiUkraine(LGFX_Sprite& c, const UiCtx& u, bool pick);
void uiLocal(LGFX_Sprite& c, const UiCtx& u, const MapData& m, bool pick);
void uiMenu(LGFX_Sprite& c, const UiCtx& u);
void uiFx(LGFX_Sprite& c, const UiCtx& u);
void uiFeed(LGFX_Sprite& c, const UiCtx& u);
void uiPower(LGFX_Sprite& c, const UiCtx& u);
void drawKindIcon(LGFX_Sprite& c, uint16_t bit, int cx, int cy, int s, uint16_t fg, uint16_t bg);
void uiInfo(LGFX_Sprite& c, const String& title, const String& text, uint16_t bg);

MenuHit uiMenuHit(const UiCtx& u, int x, int y);
int uiMenuSlider(const UiCtx& u, uint8_t act, int x);  // значение слайдера при перетаскивании
int uiPanelButtonHit(int x, int y);  // 0 «Вся область», 1 «Назад», -1

uint8_t localRegionLevel(const AlertSnapshot& al, const MapData& m, int idx);
uint16_t oblastColor(const AlertSnapshot& al, int uid);
