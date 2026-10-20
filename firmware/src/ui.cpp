#include "ui.h"

#include <math.h>

#include <vector>

#include "fonts.h"
#include "names.h"
#include "timeutil.h"

using DT = textdatum_t;

// ---------------------------------------------------------------- helpers

struct Rect {
  int x, y, w, h;
  bool hit(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

static const Rect MENU_BTNS[8] = {
    {30, 60, 360, 72},  {410, 60, 360, 72},  {30, 148, 360, 72}, {410, 148, 360, 72},
    {30, 236, 360, 72}, {410, 236, 360, 72}, {30, 324, 360, 72}, {410, 324, 360, 72},
};
static const Rect PANEL_BTNS[2] = {
    {PANEL_X + 10, 340, PANEL_W - 20, 56},
    {PANEL_X + 10, 410, PANEL_W - 20, 56},
};

static uint16_t kindColor(const KindInfo* k) { return col::rgb(k->r, k->g, k->b); }

static String fmtTemp(float t) {
  if (isnan(t)) return "--°";
  const int v = (int)lroundf(t);
  char b[12];
  if (v == 0) snprintf(b, sizeof b, "0°");
  else snprintf(b, sizeof b, "%+d°", v);
  return String(b);
}

static String fmtClock(time_t t) {
  if (!t) return "";
  tm lt;
  localtime_r(&t, &lt);
  char b[8];
  snprintf(b, sizeof b, "%02d:%02d", lt.tm_hour, lt.tm_min);
  return String(b);
}

// Текст с переносом по словам. Возвращает y после последней строки.
static int drawWrapped(LGFX_Sprite& c, const String& text, int x, int y, int w, int lineH,
                       int maxLines = 4) {
  String line, word;
  int lines = 0;
  auto flush = [&]() {
    if (lines < maxLines) c.drawString(line.c_str(), x, y + lines * lineH);
    ++lines;
    line = "";
  };
  for (size_t i = 0; i <= text.length(); ++i) {
    const char ch = i < text.length() ? text[i] : ' ';
    if (ch == ' ' || ch == '\n') {
      if (word.length()) {
        const String probe = line.length() ? line + " " + word : word;
        if (line.length() && c.textWidth(probe.c_str()) > w) {
          flush();
          line = word;
        } else {
          line = probe;
        }
        word = "";
      }
      if (ch == '\n' && line.length()) flush();
    } else {
      word += ch;
    }
  }
  if (line.length()) flush();
  return y + min(lines, maxLines) * lineH;
}

static void drawButton(LGFX_Sprite& c, const Rect& r, const char* label, bool on) {
  c.fillRoundRect(r.x, r.y, r.w, r.h, 12, on ? col::BTN_ON : col::BTN);
  c.drawRoundRect(r.x, r.y, r.w, r.h, 12, on ? col::ACCENT : col::EDGE_DIM);
  useFont(c, r.w > 200 ? F_TEXT : F_SMALL);
  c.setTextDatum(DT::middle_center);
  c.setTextColor(col::TEXT);
  c.drawString(label, r.x + r.w / 2, r.y + r.h / 2);
}

static void drawLabel(LGFX_Sprite& c, const char* s, int x, int y, uint16_t fg) {
  c.setTextDatum(DT::middle_center);
  c.setTextColor(col::BLACK);
  for (int dx = -1; dx <= 1; ++dx)
    for (int dy = -1; dy <= 1; ++dy)
      if (dx || dy) c.drawString(s, x + dx, y + dy);
  c.setTextColor(fg);
  c.drawString(s, x, y);
}

static void drawBadge(LGFX_Sprite& c, const KindInfo* k, int x, int y) {
  useFont(c, F_SMALL);
  const int w = c.textWidth(k->abbr) + 10;
  c.fillRoundRect(x - w / 2, y - 10, w, 20, 5, col::BLACK);
  c.drawRoundRect(x - w / 2, y - 10, w, 20, 5, kindColor(k));
  c.setTextDatum(DT::middle_center);
  c.setTextColor(kindColor(k));
  c.drawString(k->abbr, x, y + 1);
}

static void drawMarker(LGFX_Sprite& c, int x, int y) {
  c.fillCircle(x, y, 7, col::WHITE);
  c.fillCircle(x, y, 5, col::ACCENT);
}

static void drawWifi(LGFX_Sprite& c, int x, int y, const UiCtx& u) {
  if (!u.wifiOk) {
    c.drawWideLine(x, y, x + 16, y + 16, 1.5f, col::FULL);
    c.drawWideLine(x + 16, y, x, y + 16, 1.5f, col::FULL);
    return;
  }
  const int bars = u.rssi > -55 ? 4 : u.rssi > -65 ? 3 : u.rssi > -75 ? 2 : 1;
  for (int i = 0; i < 4; ++i) {
    const int h = 4 + i * 4;
    c.fillRect(x + i * 5, y + 18 - h, 3, h, i < bars ? col::TEXT : col::EDGE_DIM);
  }
}

// Погодные пиктограммы примитивами (без картинок)
static void drawCloud(LGFX_Sprite& c, int cx, int cy, int s, uint16_t color) {
  c.fillCircle(cx - s / 3, cy, s / 4, color);
  c.fillCircle(cx + s / 8, cy - s / 8, s / 3, color);
  c.fillCircle(cx + s / 2.6, cy + s / 20, s / 4.5, color);
  c.fillRoundRect(cx - s / 1.7, cy, s * 1.15, s / 4, s / 8, color);
}

static void drawWeatherIcon(LGFX_Sprite& c, int cx, int cy, int s, int code, bool day) {
  const int kind = weatherIcon(code);
  const uint16_t sun = col::rgb(255, 196, 0), cloud = col::rgb(200, 208, 218),
                 dark = col::rgb(130, 140, 155), rain = col::rgb(80, 160, 255);
  if (kind == 0 || kind == 1) {
    const int sx = kind == 1 ? cx - s / 4 : cx, sy = kind == 1 ? cy - s / 4 : cy;
    const int r = kind == 1 ? s / 4 : s / 3;
    if (day) {
      for (int i = 0; i < 8; ++i) {
        const float a = i * PI / 4;
        c.drawWideLine(sx + cosf(a) * r * 1.3f, sy + sinf(a) * r * 1.3f, sx + cosf(a) * r * 1.7f,
                       sy + sinf(a) * r * 1.7f, s / 40.0f + 1, sun);
      }
      c.fillCircle(sx, sy, r, sun);
    } else {
      c.fillCircle(sx, sy, r, col::rgb(230, 230, 200));
      c.fillCircle(sx + r / 2, sy - r / 3, r, col::BG);
    }
    if (kind == 1) drawCloud(c, cx + s / 8, cy + s / 8, s * 3 / 4, cloud);
    return;
  }
  const bool heavy = kind >= 4;
  drawCloud(c, cx, cy - s / 8, s, heavy ? dark : cloud);
  const int by = cy + s / 4;
  if (kind == 3) {
    for (int i = 0; i < 3; ++i)
      c.drawWideLine(cx - s / 2, by + i * s / 8, cx + s / 2, by + i * s / 8, s / 40.0f + 1, cloud);
  } else if (kind == 4) {
    for (int i = -1; i <= 1; ++i)
      c.drawWideLine(cx + i * s / 4, by, cx + i * s / 4 - s / 10, by + s / 4, s / 40.0f + 1, rain);
  } else if (kind == 5) {
    for (int i = -1; i <= 1; ++i) c.fillCircle(cx + i * s / 4, by + s / 8 + (i & 1) * s / 10, s / 16 + 1, col::WHITE);
  } else if (kind == 6) {
    c.fillTriangle(cx, by - s / 10, cx - s / 6, by + s / 6, cx, by + s / 6, sun);
    c.fillTriangle(cx - s / 12, by + s / 6, cx + s / 10, by + s / 6, cx - s / 12, by + s / 2.4, sun);
  }
}

uint16_t oblastColor(const AlertSnapshot& al, int uid) {
  if (!al.valid || uid < 0 || uid >= MAX_UID || !al.level[uid]) return col::CALM;
  if (al.yellowOnly[uid]) return col::YEL;
  return al.level[uid] == 2 ? col::FULL : col::PART;
}

uint8_t localRegionLevel(const AlertSnapshot& al, const MapData& m, int idx) {
  if (!al.valid || idx < 0) return 0;
  const MapRegion& r = m[idx];
  if (r.uid >= MAX_UID) return 0;
  if (r.layer == L_OBLAST) return al.level[r.uid];
  if (al.level[r.uid] == 2) return 2;
  if (r.layer == L_RAION) {
    uint8_t lv = 0;
    for (const SubAlert& s : al.subs) {
      if (s.oblast != r.uid) continue;
      if (s.type == SUB_RAION && s.titleKey == r.key) return 2;
      if (s.type != SUB_RAION && s.raionKey == r.key) lv = 1;
    }
    return lv;
  }
  const String* rk = r.parent >= 0 ? &m[r.parent].key : nullptr;
  for (const SubAlert& s : al.subs) {
    if (s.oblast != r.uid) continue;
    if (s.type == SUB_RAION && rk && s.titleKey == *rk) return 2;
    if (s.type != SUB_RAION && (!rk || s.raionKey.isEmpty() || s.raionKey == *rk) &&
        keysMatch(s.titleKey, r.key))
      return 2;
  }
  return 0;
}

static String statusText(const UiCtx& u, uint16_t& color) {
  if (u.alertError.length()) {
    color = col::YEL;
    return u.alertError;
  }
  if (!u.al || !u.al->valid) {
    color = col::DIM;
    return "Очікую дані про тривоги…";
  }
  if (u.viewMode == 0) {
    color = u.activeCount ? col::FULL : col::OK;
    if (!u.activeCount) return "Тривог в Україні немає";
    return "Тривога в " + String(u.activeCount) + " обл.";
  }
  if (u.myUid < 0) {
    color = col::DIM;
    return "Локацію не визначено — оберіть у меню";
  }
  const uint8_t ob = u.al->level[u.myUid];
  if (!ob) {
    color = col::OK;
    return "У вашій області тривоги немає";
  }
  color = u.myLevel == 2 ? col::FULL : col::PART;
  if (ob == 2) return "ТРИВОГА в області";
  return u.myLevel == 2 ? "ТРИВОГА у вашій громаді" : "Тривога в частині області";
}

// ---------------------------------------------------------------- screens

void uiTopBar(LGFX_Sprite& c, const UiCtx& u, const String& title, uint16_t titleColor) {
  c.fillRect(0, 0, SCREEN_W, TOPBAR_H, col::BAR);
  useFont(c, F_TEXT);
  c.setTextDatum(DT::middle_left);
  if (timeValid()) {
    const time_t now = time(nullptr);
    tm t;
    localtime_r(&now, &t);
    char b[24];
    snprintf(b, sizeof b, "%02d:%02d", t.tm_hour, t.tm_min);
    c.setTextColor(col::TEXT);
    c.drawString(b, 12, TOPBAR_H / 2);
    snprintf(b, sizeof b, "%s, %d.%02d", UA_WDAY_SHORT[t.tm_wday], t.tm_mday, t.tm_mon + 1);
    c.setTextColor(col::DIM);
    c.drawString(b, 76, TOPBAR_H / 2);
  }
  c.setTextDatum(DT::middle_center);
  c.setTextColor(titleColor);
  c.drawString(title.c_str(), SCREEN_W / 2, TOPBAR_H / 2);

  int x = SCREEN_W - 30;
  drawWifi(c, x, 11, u);
  x -= 12;
  if (u.stale) {
    c.fillCircle(x - 4, TOPBAR_H / 2, 5, col::PART);
    x -= 18;
  }
  c.setTextDatum(DT::middle_right);
  if (u.wx && u.wx->ok) {
    const String t = fmtTemp(u.wx->temp);
    c.setTextColor(col::TEXT);
    c.drawString(t.c_str(), x, TOPBAR_H / 2);
    x -= c.textWidth(t.c_str()) + 12;
  }
  if (u.demo) {
    c.setTextColor(col::YEL);
    c.drawString("ДЕМО", x, TOPBAR_H / 2);
  }
}

void uiClock(LGFX_Sprite& c, const UiCtx& u) {
  c.fillScreen(col::BG);
  uiTopBar(c, u, "", col::TEXT);
  if (timeValid()) {
    const time_t now = time(nullptr);
    tm t;
    localtime_r(&now, &t);
    char b[48];
    snprintf(b, sizeof b, "%02d:%02d", t.tm_hour, t.tm_min);
    useFont(c, F_CLOCK);
    c.setTextDatum(DT::middle_center);
    c.setTextColor(col::TEXT);
    c.drawString(b, SCREEN_W / 2, 165);
    snprintf(b, sizeof b, "%s, %d %s %d", UA_WDAY[t.tm_wday], t.tm_mday, UA_MONTH_GEN[t.tm_mon],
             t.tm_year + 1900);
    useFont(c, F_TITLE);
    c.setTextColor(col::DIM);
    c.drawString(b, SCREEN_W / 2, 282);
  } else {
    useFont(c, F_TITLE);
    c.setTextDatum(DT::middle_center);
    c.setTextColor(col::DIM);
    c.drawString("Синхронізація часу…", SCREEN_W / 2, 200);
  }

  uint16_t sc;
  const String st = statusText(u, sc);
  c.fillRoundRect(100, 330, 600, 60, 14, sc);
  useFont(c, F_TITLE);
  c.setTextDatum(DT::middle_center);
  c.setTextColor(col::WHITE);
  c.drawString(st.c_str(), SCREEN_W / 2, 361);

  if (u.wx && u.wx->ok) {
    String w;
    if (u.myLabel.length()) w = u.myLabel + ":  ";
    w += fmtTemp(u.wx->temp) + ", " + weatherText(u.wx->code);
    useFont(c, F_TEXT);
    c.setTextColor(col::DIM);
    c.drawString(w.c_str(), SCREEN_W / 2, 435);
  }
}

void uiWeather(LGFX_Sprite& c, const UiCtx& u) {
  c.fillScreen(col::BG);
  uiTopBar(c, u, u.myLabel.length() ? u.myLabel : String("Погода"), col::TEXT);
  if (!u.wx || !u.wx->ok) {
    useFont(c, F_TITLE);
    c.setTextDatum(DT::middle_center);
    c.setTextColor(col::DIM);
    c.drawString(u.myPx ? "Завантаження погоди…" : "Погода зʼявиться після визначення локації",
                 SCREEN_W / 2, SCREEN_H / 2);
    return;
  }
  const Weather& w = *u.wx;
  drawWeatherIcon(c, 175, 165, 170, w.code, w.isDay);

  useFont(c, F_DIGITS);
  c.setTextDatum(DT::middle_left);
  c.setTextColor(col::TEXT);
  c.drawString(fmtTemp(w.temp).c_str(), 320, 140);
  useFont(c, F_TITLE);
  c.setTextColor(col::TEXT);
  c.drawString(weatherText(w.code), 325, 215);

  useFont(c, F_TEXT);
  c.setTextColor(col::DIM);
  char b[64];
  snprintf(b, sizeof b, "Відчувається як %s", fmtTemp(w.feels).c_str());
  c.drawString(b, 325, 255);
  snprintf(b, sizeof b, "Вологість %d%%   Вітер %.0f м/с", w.humidity, isnan(w.wind) ? 0.f : w.wind);
  c.drawString(b, 325, 283);

  // прогноз: сегодня + 3 дня
  for (int i = 0; i < 4; ++i) {
    const DayForecast& d = w.days[i];
    if (d.code < 0) continue;
    const int x = 20 + i * 192, y = 318;
    c.fillRoundRect(x, y, 184, 150, 12, col::PANEL);
    useFont(c, F_TEXT);
    c.setTextDatum(DT::top_center);
    c.setTextColor(i == 0 ? col::ACCENT : col::TEXT);
    snprintf(b, sizeof b, "%s, %d.%02d", i == 0 ? "Сьогодні" : UA_WDAY_SHORT[d.wday], d.mday, d.month);
    c.drawString(b, x + 92, y + 8);
    drawWeatherIcon(c, x + 92, y + 70, 60, d.code, true);
    c.setTextDatum(DT::bottom_center);
    c.setTextColor(col::TEXT);
    const String t = fmtTemp(d.tmax) + " / " + fmtTemp(d.tmin);
    c.drawString(t.c_str(), x + 92, y + 142);
    if (d.precipProb > 0) {
      useFont(c, F_SMALL);
      c.setTextColor(col::rgb(80, 160, 255));
      snprintf(b, sizeof b, "%d%%", d.precipProb);
      c.setTextDatum(DT::top_right);
      c.drawString(b, x + 176, y + 34);
    }
  }
}

static void legendRow(LGFX_Sprite& c, int x, int y, uint16_t color, const char* text) {
  c.fillRoundRect(x, y - 7, 18, 14, 3, color);
  c.setTextDatum(DT::middle_left);
  c.setTextColor(col::DIM);
  c.drawString(text, x + 26, y);
}

void uiUkraine(LGFX_Sprite& c, const UiCtx& u, bool pick) {
  c.fillScreen(col::BG);
  uint16_t tc = col::TEXT;
  String title;
  if (pick) title = "Торкніться вашої області";
  else if (!u.al || !u.al->valid) title = "Карта тривог";
  else {
    const int n = u.al->activeOblasts();
    if (n) title = "Тривога в " + String(n) + " обл.";
    else title = "Тривог немає";
    tc = n ? col::rgb(255, 120, 110) : col::rgb(120, 220, 130);
  }
  uiTopBar(c, u, title, tc);

  const MapData& m = *u.ua;
  static const AlertSnapshot empty;
  const AlertSnapshot& al = u.al ? *u.al : empty;
  for (size_t i = 0; i < m.size(); ++i) m.fill(c, i, oblastColor(al, m[i].uid), MAP_X, MAP_Y);
  for (size_t i = 0; i < m.size(); ++i) m.outline(c, i, col::EDGE, MAP_X, MAP_Y);
  if (u.myUid >= 0) {
    const int mi = m.findUid(u.myUid, L_OBLAST);
    if (mi >= 0) m.outline(c, mi, col::WHITE, MAP_X, MAP_Y, 1.3f);
  }
  if (!pick && al.valid) {
    for (size_t i = 0; i < m.size(); ++i) {
      const KindInfo* k = topKind(al.kinds[m[i].uid]);
      if (k && al.level[m[i].uid]) drawBadge(c, k, MAP_X + m[i].lx, MAP_Y + m[i].ly);
    }
  }
  if (u.myPx) drawMarker(c, MAP_X + (int)u.myUaX, MAP_Y + (int)u.myUaY);
  if (pick) {
    useFont(c, F_SMALL);
    for (size_t i = 0; i < m.size(); ++i)
      drawLabel(c, m[i].shortName.c_str(), MAP_X + m[i].lx, MAP_Y + m[i].ly, col::TEXT);
  }

  // ---- панель
  const int x = PANEL_X;
  c.fillRect(x, TOPBAR_H, PANEL_W, MAP_H, col::PANEL);
  if (pick) {
    useFont(c, F_TEXT);
    c.setTextDatum(DT::top_left);
    c.setTextColor(col::TEXT);
    drawWrapped(c, "Оберіть область, далі — район або громаду.", x + 10, 56, PANEL_W - 20, 26, 6);
    drawButton(c, PANEL_BTNS[1], "Назад", false);
    return;
  }
  useFont(c, F_TITLE);
  c.setTextDatum(DT::top_left);
  c.setTextColor(col::TEXT);
  c.drawString("Тривоги", x + 10, 50);
  useFont(c, F_SMALL);
  int y = 92;
  int hidden = 0;
  if (al.valid) {
    for (size_t i = 0; i < m.size(); ++i) {
      const uint8_t uid = m[i].uid;
      if (!al.level[uid]) continue;
      if (y > 330) {
        ++hidden;
        continue;
      }
      c.fillCircle(x + 15, y, 5, oblastColor(al, uid));
      c.setTextDatum(DT::middle_left);
      c.setTextColor(col::TEXT);
      c.drawString(m[i].shortName.c_str(), x + 26, y);
      if (const KindInfo* k = topKind(al.kinds[uid])) {
        c.setTextDatum(DT::middle_right);
        c.setTextColor(kindColor(k));
        c.drawString(k->abbr, x + PANEL_W - 8, y);
      }
      y += 20;
    }
    if (hidden) {
      c.setTextDatum(DT::middle_left);
      c.setTextColor(col::DIM);
      c.drawString(("…ще " + String(hidden)).c_str(), x + 26, y);
    }
    if (y == 92) {
      c.setTextDatum(DT::middle_left);
      c.setTextColor(col::rgb(120, 220, 130));
      c.drawString("Немає активних", x + 12, y);
    }
  } else if (u.alertError.length()) {
    c.setTextDatum(DT::top_left);
    c.setTextColor(col::YEL);
    drawWrapped(c, u.alertError, x + 10, 84, PANEL_W - 20, 20, 8);
  }
  legendRow(c, x + 12, 382, col::FULL, "Вся область");
  legendRow(c, x + 12, 404, col::PART, "Частково");
  legendRow(c, x + 12, 426, col::YEL, "Загроза");
  legendRow(c, x + 12, 448, col::CALM, "Спокійно");
}

void uiLocal(LGFX_Sprite& c, const UiCtx& u, const MapData& m, bool pick) {
  c.fillScreen(col::BG);
  static const AlertSnapshot empty;
  const AlertSnapshot& al = (u.al && !pick) ? *u.al : empty;
  int uid = -1;
  for (size_t i = 0; i < m.size() && uid < 0; ++i)
    if (m[i].layer != L_OBLAST) uid = m[i].uid;
  String oblName;
  if (u.ua && uid >= 0) {
    const int oi = u.ua->findUid(uid, L_OBLAST);
    if (oi >= 0) oblName = (*u.ua)[oi].name;
  }

  uint16_t tc = col::TEXT;
  String title = oblName;
  if (pick) title = "Торкніться вашої громади";
  else if (al.valid && uid >= 0 && al.level[uid]) {
    tc = col::rgb(255, 120, 110);
    title = "Тривога: " + oblName;
  }
  uiTopBar(c, u, title, tc);

  std::vector<uint8_t> lv(m.size(), 0);
  if (al.valid)
    for (size_t i = 0; i < m.size(); ++i) lv[i] = localRegionLevel(al, m, (int)i);
  const bool yellow = al.valid && uid >= 0 && al.yellowOnly[uid];
  auto colorOf = [&](uint8_t l) -> uint16_t {
    if (!l) return col::CALM;
    if (yellow) return col::YEL;
    return l == 2 ? col::FULL : col::PART;
  };

  for (size_t i = 0; i < m.size(); ++i)
    if (m[i].layer == L_RAION) m.fill(c, i, colorOf(lv[i]), MAP_X, MAP_Y);
    else if (m[i].layer == L_OBLAST) m.fill(c, i, oblastColor(al, m[i].uid), MAP_X, MAP_Y);
  for (size_t i = 0; i < m.size(); ++i)
    if (m[i].layer == L_HROMADA && lv[i] == 2 && (m[i].parent < 0 || lv[m[i].parent] != 2))
      m.fill(c, i, colorOf(2), MAP_X, MAP_Y);
  for (size_t i = 0; i < m.size(); ++i)
    if (m[i].layer == L_HROMADA) m.outline(c, i, pick ? col::EDGE : col::EDGE_DIM, MAP_X, MAP_Y);
  for (size_t i = 0; i < m.size(); ++i)
    if (m[i].layer != L_HROMADA) m.outline(c, i, col::rgb(170, 190, 180), MAP_X, MAP_Y, 0.9f);

  if (!pick) {
    if (u.myHromada >= 0) m.outline(c, u.myHromada, col::WHITE, MAP_X, MAP_Y, 1.4f);
    else if (u.myRaion >= 0) m.outline(c, u.myRaion, col::WHITE, MAP_X, MAP_Y, 1.4f);
  }
  useFont(c, F_SMALL);
  for (size_t i = 0; i < m.size(); ++i)
    if (m[i].layer != L_HROMADA)
      drawLabel(c, m[i].shortName.c_str(), MAP_X + m[i].lx, MAP_Y + m[i].ly, col::TEXT);
  if (u.myPx && !pick) drawMarker(c, MAP_X + (int)u.myLocX, MAP_Y + (int)u.myLocY);

  // ---- панель
  const int x = PANEL_X, w = PANEL_W - 20;
  c.fillRect(x, TOPBAR_H, PANEL_W, MAP_H, col::PANEL);
  if (pick) {
    useFont(c, F_TEXT);
    c.setTextDatum(DT::top_left);
    c.setTextColor(col::TEXT);
    drawWrapped(c, "Торкніться місця, де ви знаходитесь.", x + 10, 56, w, 26, 6);
    drawButton(c, PANEL_BTNS[0], "Вся область", false);
    drawButton(c, PANEL_BTNS[1], "Назад", false);
    return;
  }

  useFont(c, F_SMALL);
  c.setTextDatum(DT::top_left);
  c.setTextColor(col::DIM);
  c.drawString("Ваша локація", x + 10, 50);
  useFont(c, F_TEXT);
  c.setTextColor(col::TEXT);
  int y = drawWrapped(c, u.myLabel.length() ? u.myLabel : String("—"), x + 10, 70, w, 22, 2);

  // статус
  y += 6;
  uint16_t sc = col::OK;
  const char* st = "Спокійно";
  if (!al.valid) {
    sc = col::BTN;
    st = "Немає даних";
  } else if (u.myLevel == 2) {
    sc = yellow ? col::YEL : col::FULL;
    st = "ТРИВОГА";
  } else if (uid >= 0 && al.level[uid]) {
    sc = col::PART;
    st = "Поруч";
  }
  c.fillRoundRect(x + 10, y, w, 44, 10, sc);
  useFont(c, F_TITLE);
  c.setTextDatum(DT::middle_center);
  c.setTextColor(col::WHITE);
  c.drawString(st, x + PANEL_W / 2, y + 23);
  y += 50;

  useFont(c, F_SMALL);
  c.setTextDatum(DT::top_left);
  if (al.valid && uid >= 0 && al.level[uid] && al.since[uid]) {
    c.setTextColor(col::DIM);
    const String s = "з " + fmtClock(al.since[uid]) + " (" + fmtDuration(time(nullptr) - al.since[uid]) + ")";
    c.drawString(s.c_str(), x + 10, y);
    y += 22;
  }
  if (al.valid && uid >= 0) {
    for (int i = 0; i < KIND_COUNT && y < 300; ++i) {
      const KindInfo& k = KIND_INFO[i];
      if (!(al.kinds[uid] & k.bit)) continue;
      if (k.bit == K_AIR && topKind(al.kinds[uid])) continue;
      c.fillCircle(x + 15, y + 8, 4, kindColor(&k));
      c.setTextColor(col::TEXT);
      c.drawString(k.name, x + 25, y);
      y += 20;
    }
    // активные районы/громады
    y += 4;
    int hidden = 0;
    for (const SubAlert& s : al.subs) {
      if (s.oblast != uid) continue;
      if (y > 450) {
        ++hidden;
        continue;
      }
      String t = s.title;
      const int sp = t.indexOf(' ');
      if (sp > 0 && s.type != SUB_CITY) t = t.substring(0, sp);
      if (t.length() > 26) t = t.substring(0, 26);
      c.setTextColor(s.red ? col::rgb(255, 140, 120) : col::YEL);
      c.drawString(("• " + t).c_str(), x + 10, y);
      y += 19;
    }
    if (hidden) {
      c.setTextColor(col::DIM);
      c.drawString(("…ще " + String(hidden)).c_str(), x + 10, y);
    }
  }
}

void uiMenu(LGFX_Sprite& c, const UiCtx& u) {
  c.fillScreen(col::BG);
  uiTopBar(c, u, "Меню", col::TEXT);
  drawButton(c, MENU_BTNS[0], u.viewMode == 0 ? "Режим: вся Україна" : "Режим: моя локація", true);
  drawButton(c, MENU_BTNS[1], "Обрати локацію на карті", false);
  drawButton(c, MENU_BTNS[2], "Визначити автоматично", false);
  drawButton(c, MENU_BTNS[3], u.buzzer ? "Звук: увімкнено" : "Звук: вимкнено", u.buzzer);
  drawButton(c, MENU_BTNS[4], "Яскравість  −", false);
  drawButton(c, MENU_BTNS[5], "Яскравість  +", false);
  drawButton(c, MENU_BTNS[6], u.demo ? "Демо-режим: увімк." : "Демо-режим: вимк.", u.demo);
  drawButton(c, MENU_BTNS[7], "Закрити", false);
  useFont(c, F_SMALL);
  c.setTextDatum(DT::middle_center);
  c.setTextColor(col::DIM);
  const String s = "Налаштування: http://" + u.ip + "  або  http://alarmmap.local      v" FW_VERSION;
  c.drawString(s.c_str(), SCREEN_W / 2, 430);
  c.drawString("Довге натискання — меню, коротке — наступний екран", SCREEN_W / 2, 455);
}

int uiMenuHit(int x, int y) {
  for (int i = 0; i < 8; ++i)
    if (MENU_BTNS[i].hit(x, y)) return i;
  return -1;
}

int uiPanelButtonHit(int x, int y) {
  for (int i = 0; i < 2; ++i)
    if (PANEL_BTNS[i].hit(x, y)) return i;
  return -1;
}

void uiInfo(LGFX_Sprite& c, const String& title, const String& text, uint16_t bg) {
  c.fillScreen(bg);
  useFont(c, F_BIG);
  c.setTextDatum(DT::middle_center);
  c.setTextColor(col::WHITE);
  c.drawString(title.c_str(), SCREEN_W / 2, 150);
  useFont(c, F_TEXT);
  c.setTextDatum(DT::top_center);
  // построчно, '\n' — разделитель
  int y = 220, from = 0;
  while (from <= (int)text.length()) {
    int nl = text.indexOf('\n', from);
    if (nl < 0) nl = text.length();
    c.drawString(text.substring(from, nl).c_str(), SCREEN_W / 2, y);
    y += 30;
    from = nl + 1;
  }
}
