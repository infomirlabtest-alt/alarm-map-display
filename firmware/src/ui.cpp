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
  useFont(c, r.w > 200 || strlen(label) <= 4 ? F_TEXT : F_SMALL);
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

// Пиктограммы угроз примитивами: s — размер (ширина/высота), bg — цвет фона под значком
void drawKindIcon(LGFX_Sprite& c, uint16_t bit, int cx, int cy, int s, uint16_t fg, uint16_t bg) {
  const float h = s / 2.0f;
  switch (bit) {
    case K_DRONE: {  // «шахед»: треугольное крыло с вырезом и килями
      c.fillTriangle(cx, cy - h, cx - h, cy + h * 0.6f, cx + h, cy + h * 0.6f, fg);
      c.fillTriangle(cx - h * 0.22f, cy + h * 0.6f + 1, cx + h * 0.22f, cy + h * 0.6f + 1, cx, cy + h * 0.38f, bg);
      c.fillRect(cx - h * 0.85f, cy + h * 0.3f, 2, h * 0.5f, fg);
      c.fillRect(cx + h * 0.85f - 1, cy + h * 0.3f, 2, h * 0.5f, fg);
      break;
    }
    case K_BALLISTIC:
    case K_MISSILE: {  // ракета по диагонали вниз-влево: корпус, острый нос, хвостовое оперение
      const float dx = -0.7071f, dy = 0.7071f;  // направление полёта
      const float px = -dy, py = dx;            // поперёк
      const float L = h * 0.95f, W = max(2.0f, s / 9.0f);
      const float tx = cx - dx * L, ty = cy - dy * L;          // хвост
      const float nx = cx + dx * L * 0.55f, ny = cy + dy * L * 0.55f;  // начало носа
      const float fx = cx + dx * L, fy = cy + dy * L;          // остриё
      c.fillTriangle(tx + px * W, ty + py * W, tx - px * W, ty - py * W, nx + px * W, ny + py * W, fg);
      c.fillTriangle(tx - px * W, ty - py * W, nx - px * W, ny - py * W, nx + px * W, ny + py * W, fg);
      c.fillTriangle(nx + px * W, ny + py * W, nx - px * W, ny - py * W, fx, fy, fg);
      const float qx = tx + dx * L * 0.45f, qy = ty + dy * L * 0.45f;  // перед оперения
      for (int sd : {-1, 1})
        c.fillTriangle(qx + px * W * sd, qy + py * W * sd, tx + px * W * sd, ty + py * W * sd,
                       tx + px * W * 3.2f * sd - dx * W, ty + py * W * 3.2f * sd - dy * W, fg);
      if (bit == K_BALLISTIC) {  // дуга траектории за хвостом
        c.drawArc(cx + h * 0.35f, cy + h * 0.35f, h * 1.25f, h * 1.25f - 1.6f, 195, 255, fg);
      }
      break;
    }
    case K_CRUISE: {  // крылатая ракета горизонтально
      const int w = max(3, (int)(s / 5));
      c.fillRect(cx - h, cy - w / 2, s * 0.75f, w, fg);
      c.fillTriangle(cx - h + s * 0.75f, cy - w / 2, cx - h + s * 0.75f, cy + w / 2, cx + h, cy, fg);
      c.fillTriangle(cx - h * 0.1f, cy, cx + h * 0.25f, cy, cx - h * 0.25f, cy - h * 0.7f, fg);
      c.fillTriangle(cx - h * 0.1f, cy, cx + h * 0.25f, cy, cx - h * 0.25f, cy + h * 0.7f, fg);
      c.fillTriangle(cx - h, cy, cx - h * 0.7f, cy, cx - h, cy - h * 0.45f, fg);
      break;
    }
    case K_KAB: {  // авиабомба
      c.fillEllipse(cx, cy + h * 0.2f, h * 0.42f, h * 0.75f, fg);
      c.fillTriangle(cx, cy - h * 0.5f, cx - h * 0.55f, cy - h, cx + h * 0.55f, cy - h, fg);
      c.fillRect(cx - 1, cy - h, 2, h * 0.6f, bg);
      break;
    }
    case K_TACAVIA:
    case K_STRATAVIA:
    case K_MIG31: {  // самолёт сверху
      const int w = max(2, (int)(s / 7));
      c.fillRect(cx - w / 2, cy - h, w + 1, s, fg);
      c.fillTriangle(cx, cy - h * 0.35f, cx - h, cy + h * 0.25f, cx + h, cy + h * 0.25f, fg);
      c.fillTriangle(cx, cy + h * 0.55f, cx - h * 0.45f, cy + h, cx + h * 0.45f, cy + h, fg);
      break;
    }
    case K_ART: {  // взрыв
      for (int i = 0; i < 8; ++i) {
        const float a = i * PI / 4, b = a + PI / 8, d = a - PI / 8;
        c.fillTriangle(cx + cosf(a) * h, cy + sinf(a) * h, cx + cosf(b) * h * 0.4f, cy + sinf(b) * h * 0.4f,
                       cx + cosf(d) * h * 0.4f, cy + sinf(d) * h * 0.4f, fg);
      }
      c.fillCircle(cx, cy, h * 0.45f, fg);
      break;
    }
    case K_URBAN: {  // скрещённые линии
      c.drawWideLine(cx - h * 0.8f, cy - h * 0.8f, cx + h * 0.8f, cy + h * 0.8f, s / 10.0f + 1, fg);
      c.drawWideLine(cx + h * 0.8f, cy - h * 0.8f, cx - h * 0.8f, cy + h * 0.8f, s / 10.0f + 1, fg);
      break;
    }
    case K_AIRDEF: {  // щит
      c.fillRect(cx - h * 0.75f, cy - h * 0.8f, s * 0.75f, h * 0.9f, fg);
      c.fillTriangle(cx - h * 0.75f, cy + h * 0.1f, cx + h * 0.75f, cy + h * 0.1f, cx, cy + h, fg);
      break;
    }
    case K_NUKE: {  // знак радиации
      c.fillArc(cx, cy, h, h * 0.35f, 270 - 30, 270 + 30, fg);
      c.fillArc(cx, cy, h, h * 0.35f, 30 - 30, 30 + 30, fg);
      c.fillArc(cx, cy, h, h * 0.35f, 150 - 30, 150 + 30, fg);
      c.fillCircle(cx, cy, h * 0.22f, fg);
      break;
    }
    case K_CHEM: {  // колба
      c.fillRect(cx - h * 0.2f, cy - h, h * 0.4f, h * 0.7f, fg);
      c.fillTriangle(cx - h * 0.2f, cy - h * 0.3f, cx + h * 0.2f, cy - h * 0.3f, cx - h * 0.85f, cy + h, fg);
      c.fillTriangle(cx + h * 0.2f, cy - h * 0.3f, cx - h * 0.85f, cy + h, cx + h * 0.85f, cy + h, fg);
      break;
    }
    default: {  // общая тревога: восклицательный знак в треугольнике
      c.fillTriangle(cx, cy - h, cx - h, cy + h * 0.8f, cx + h, cy + h * 0.8f, fg);
      c.fillRect(cx - 1, cy - h * 0.35f, 3, h * 0.6f, bg);
      c.fillRect(cx - 1, cy + h * 0.4f, 3, 3, bg);
      break;
    }
  }
}

// Значок угрозы на карте: тёмный кружок с пиктограммой
static void drawBadge(LGFX_Sprite& c, const KindInfo* k, int x, int y) {
  c.fillCircle(x, y, 14, col::BLACK);
  c.drawCircle(x, y, 14, kindColor(k));
  drawKindIcon(c, k->bit, x, y, 18, kindColor(k), col::BLACK);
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
  if (!al.valid) return col::NODATA;  // не зелёный: «нет данных» — это не «спокойно»
  if (uid < 0 || uid >= MAX_UID || !al.level[uid]) return col::CALM;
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

// «о 17:43» или «28.12 о 17:43», если не сегодня
static String lastDataText(const UiCtx& u) {
  if (!u.lastDataAt) return "";
  const time_t now = time(nullptr);
  tm a, b;
  localtime_r(&now, &a);
  localtime_r(&u.lastDataAt, &b);
  String s;
  if (a.tm_yday != b.tm_yday || a.tm_year != b.tm_year) {
    char d[12];
    snprintf(d, sizeof d, "%d.%02d ", b.tm_mday, b.tm_mon + 1);
    s = d;
  }
  return s + "о " + fmtClock(u.lastDataAt);
}

// Плашка поверх серой карты
static void drawNoData(LGFX_Sprite& c, const UiCtx& u) {
  const int w = 460, h = 118, x = MAP_X + (MAP_W - w) / 2, y = MAP_Y + (MAP_H - h) / 2;
  c.fillRoundRect(x, y, w, h, 16, col::BAR);
  c.drawRoundRect(x, y, w, h, 16, col::YEL);
  c.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 15, col::YEL);
  c.setTextDatum(DT::middle_center);
  useFont(c, F_BIG);
  c.setTextColor(col::WHITE);
  c.drawString(u.noData ? "Немає даних" : "Завантаження…", x + w / 2, y + 44);
  useFont(c, F_TEXT);
  c.setTextColor(col::DIM);
  const String last = lastDataText(u);
  c.drawString(last.length() ? ("Остання відповідь " + last).c_str() : "Очікую дані про тривоги", x + w / 2, y + 90);
}

static String statusText(const UiCtx& u, uint16_t& color) {
  if (u.noData) {
    color = col::rgb(150, 100, 20);
    String last = lastDataText(u);
    last.replace("о ", "");
    return last.length() ? "Немає даних про тривоги з " + last : String("Немає даних про тривоги");
  }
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
  } else if (u.activeSrc != u.primarySrc) {  // основной источник не отвечает — данные из резерва
    useFont(c, F_SMALL);
    c.setTextColor(col::DIM);
    c.drawString("резерв", x, TOPBAR_H / 2);
  }
}

// Приглушённая карта Украины фоном для часов: тревоги видны краем глаза, текст читается
static void drawMapBackdrop(LGFX_Sprite& c, const UiCtx& u) {
  if (!u.ua || !u.ua->ok()) return;
  const MapData& m = *u.ua;
  static const AlertSnapshot empty;
  const AlertSnapshot& al = u.al ? *u.al : empty;
  const int ox = (SCREEN_W - MAP_W) / 2, oy = MAP_Y;
  for (size_t i = 0; i < m.size(); ++i) {
    const int uid = m[i].uid;
    uint16_t cl = al.valid ? col::rgb(17, 27, 23) : col::rgb(26, 28, 31);
    if (al.valid && uid < MAX_UID && al.level[uid]) {
      if (al.yellowOnly[uid]) cl = col::rgb(66, 50, 14);
      else cl = al.level[uid] == 2 ? col::rgb(78, 22, 22) : col::rgb(76, 40, 10);
    }
    m.fill(c, i, cl, ox, oy);
  }
  for (size_t i = 0; i < m.size(); ++i) m.outline(c, i, col::rgb(34, 48, 42), ox, oy);
  if (u.myUid >= 0) {
    const int mi = m.findUid(u.myUid, L_OBLAST);
    if (mi >= 0) m.outline(c, mi, col::rgb(90, 100, 110), ox, oy, 1.0f);
  }
}

void uiClock(LGFX_Sprite& c, const UiCtx& u) {
  c.fillScreen(col::BG);
  drawMapBackdrop(c, u);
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
  else if (u.noData) title = "Немає даних про тривоги", tc = col::YEL;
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
  for (size_t i = 0; i < m.size(); ++i)
    m.fill(c, i, pick && !al.valid ? col::CALM : oblastColor(al, m[i].uid), MAP_X, MAP_Y);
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

  if (!pick && !al.valid) drawNoData(c, u);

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
      int nameW = PANEL_W - 26 - 8;
      if (const KindInfo* k = topKind(al.kinds[uid])) {
        drawKindIcon(c, k->bit, x + PANEL_W - 16, y, 15, kindColor(k), col::PANEL);
        nameW -= 26;
      }
      c.setClipRect(x + 26, y - 12, nameW, 24);  // длинное название не наезжает на значок угрозы
      c.setTextDatum(DT::middle_left);
      c.setTextColor(col::TEXT);
      c.drawString(m[i].shortName.c_str(), x + 26, y);
      c.clearClipRect();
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
  legendRow(c, x + 12, 448, al.valid ? col::CALM : col::NODATA, al.valid ? "Спокійно" : "Немає даних");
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
  else if (u.noData) tc = col::YEL;
  uiTopBar(c, u, title, tc);

  std::vector<uint8_t> lv(m.size(), 0);
  if (al.valid)
    for (size_t i = 0; i < m.size(); ++i) lv[i] = localRegionLevel(al, m, (int)i);
  const bool yellow = al.valid && uid >= 0 && al.yellowOnly[uid];
  auto colorOf = [&](uint8_t l) -> uint16_t {
    if (!l) return al.valid || pick ? col::CALM : col::NODATA;
    if (yellow) return col::YEL;
    return l == 2 ? col::FULL : col::PART;
  };

  for (size_t i = 0; i < m.size(); ++i)
    if (m[i].layer == L_RAION) m.fill(c, i, colorOf(lv[i]), MAP_X, MAP_Y);
    else if (m[i].layer == L_OBLAST) m.fill(c, i, pick ? col::CALM : oblastColor(al, m[i].uid), MAP_X, MAP_Y);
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

  if (!pick && !al.valid) drawNoData(c, u);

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
    st = u.noData ? "Немає" : "Чекаю";  // подробности — на плашке поверх карты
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
      drawKindIcon(c, k.bit, x + 17, y + 9, 15, kindColor(&k), col::PANEL);
      c.setTextColor(col::TEXT);
      c.setClipRect(x + 32, y - 2, PANEL_W - 40, 22);
      c.drawString(k.name, x + 32, y);
      c.clearClipRect();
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

// ---------------------------------------------------------------- меню настроек

namespace {

enum WKind : uint8_t { W_TAB, W_BUTTON, W_TOGGLE, W_SLIDER, W_STEPPER, W_RADIO, W_TEXT, W_INFO };

struct Widget {
  Rect r;
  uint8_t kind = W_TEXT, act = MA_NONE;
  int arg = 0;
  String label, text;
  bool on = false;
  int val = 0, vmin = 0, vmax = 100;
};

constexpr int TAB_W = 190, CX = 205, CW = SCREEN_W - CX - 12, ROW0 = 50, ROW_H = 62, ROW_STEP = 71;
constexpr int TAB_H = 46, TAB_STEP = 53;

Rect row(int i) { return {CX, ROW0 + i * ROW_STEP, CW, ROW_H}; }
Rect half(int i, int side) {
  Rect r = row(i);
  r.w = (CW - 10) / 2;
  if (side) r.x += r.w + 10;
  return r;
}

Rect part(int i, int k, int n, int gap = 8) {  // k-я из n кнопок в строке
  Rect r = row(i);
  r.w = (CW - gap * (n - 1)) / n;
  r.x += k * (r.w + gap);
  return r;
}

String pct(int v) { return String((v * 100 + 127) / 255) + "%"; }
String hh(int h) {
  char b[8];
  snprintf(b, sizeof b, "%02d:00", h);
  return b;
}

String httpText(int code) {
  switch (code) {
    case 0: return "ще не опитувалось";
    case 200:
    case 304: return "працює";
    case -100: return "немає токена / ключа";
    case -3: return "не вдалося завантажити регіони";
    case 401:
    case 403: return "невірний токен / ключ";
    case 429: return "забагато запитів";
    default: return code < 0 ? String("немає зв'язку") : "помилка " + String(code);
  }
}

std::vector<Widget> buildMenu(const UiCtx& u) {
  std::vector<Widget> w;
  auto add = [&](const Rect& r, uint8_t kind, uint8_t act, const String& label, int arg = 0) -> Widget& {
    Widget x;
    x.r = r;
    x.kind = kind;
    x.act = act;
    x.label = label;
    x.arg = arg;
    w.push_back(x);
    return w.back();
  };
  w.reserve(32);
  static const char* const TABS[MP_COUNT] = {"Основне", "Екран", "Звук", "Джерело", "Слайди", "Світло", "Мережа"};
  for (int i = 0; i < MP_COUNT; ++i)
    add({10, ROW0 + i * TAB_STEP, TAB_W - 20, TAB_H}, W_TAB, MA_PAGE, TABS[i], i).on = u.menuPage == i;
  add({10, ROW0 + MP_COUNT * TAB_STEP, TAB_W - 20, TAB_H}, W_TAB, MA_CLOSE, "Закрити");

  switch (u.menuPage) {
    case MP_MAIN: {
      add(half(0, 0), W_BUTTON, MA_VIEW, "Моя локація", VIEW_LOCAL).on = u.viewMode == VIEW_LOCAL;
      add(half(0, 1), W_BUTTON, MA_VIEW, "Вся Україна", VIEW_UKRAINE).on = u.viewMode == VIEW_UKRAINE;
      add(row(1), W_TEXT, MA_NONE, "Локація: " + (u.myLabel.length() ? u.myLabel : String("не визначена")));
      add(half(2, 0), W_BUTTON, MA_PICKLOC, "Обрати на карті");
      add(half(2, 1), W_BUTTON, MA_AUTOLOC, "Визначити автоматично");
      add(row(3), W_TOGGLE, MA_DEMO, "Демо-режим (вигадані тривоги)").on = u.demo;
      add(row(4), W_TEXT, MA_NONE,
          "Токени, координати та оновлення: http://" + u.ip + "  або  http://alarmmap.local");
      add(row(5), W_TEXT, MA_NONE, "Прошивка v" FW_VERSION ".  Коротке натискання — наступний екран, довге — меню.");
      break;
    }
    case MP_SCREEN: {
      Widget& d = add(row(0), W_SLIDER, MA_BR_DAY, "Яскравість вдень");
      d.vmin = BRIGHT_MIN_DAY, d.vmax = 255, d.val = settings.brightness, d.text = pct(settings.brightness);
      Widget& n = add(row(1), W_SLIDER, MA_BR_NIGHT, "Яскравість вночі");
      n.vmin = 0, n.vmax = 255, n.val = settings.nightBrightness, n.text = pct(settings.nightBrightness);
      add(row(2), W_STEPPER, MA_NIGHT_FROM, "Ніч починається").text = hh(settings.nightFrom);
      add(row(3), W_STEPPER, MA_NIGHT_TO, "Ніч закінчується").text = hh(settings.nightTo);
      add(row(4), W_STEPPER, MA_SLIDE_SEC, "Тривалість слайду").text = String(settings.slideSec) + " с";
      add(row(5), W_TOGGLE, MA_ANIM, "Анімація зміни екранів").on = settings.anim;
      break;
    }
    case MP_SOUND: {
      add(row(0), W_TOGGLE, MA_SOUND, "Звук при тривозі та відбої").on = settings.buzzer;
      if (u.audio) {
        Widget& v = add(row(1), W_SLIDER, MA_VOL, "Гучність");
        v.vmin = 0, v.vmax = 100, v.val = settings.volume, v.text = String(settings.volume) + "%";
        add(half(2, 0), W_BUTTON, MA_TEST_ALERT, "Тест: тривога");
        add(half(2, 1), W_BUTTON, MA_TEST_CLEAR, "Тест: відбій");
        add(row(3), W_TEXT, MA_NONE, "Тривога у вашому районі — швидка сирена, в області — повільна.");
      } else {
        add(row(1), W_TEXT, MA_NONE, "Динамік не знайдено: працює пищалка на IO17.");
      }
      break;
    }
    case MP_SOURCE: {
      for (uint8_t s = SRC_AUTO; s < SRC_COUNT; ++s) {
        Widget& r = add(row(s), W_RADIO, MA_SRC, srcName(s), s);
        r.on = settings.alertSrc == s;
        String t;
        if (s == SRC_AUTO) t = "за наявності токена, інакше siren.pp.ua";
        else if (s == SRC_ALERTSINUA) t = u.hasToken ? "типи загроз · " + httpText(u.srcHttp[s]) : String("потрібен токен");
        else if (s == SRC_UKRAINEALARM) t = u.hasKey ? httpText(u.srcHttp[s]) : String("потрібен ключ");
        else t = "без ключа · " + httpText(u.srcHttp[s]);
        if (s != SRC_AUTO && s == u.activeSrc) t += "  ·  ЗАРАЗ";
        r.text = t;
      }
      add(row(4), W_TOGGLE, MA_FALLBACK, "Резерв siren.pp.ua при збої основного").on = settings.fallback;
      add(row(5), W_TEXT, MA_NONE, "Токен alerts.in.ua і ключ ukrainealarm.com вводяться у веб-налаштуваннях.");
      break;
    }
    case MP_SLIDES: {
      add(row(0), W_TOGGLE, MA_SLIDE_BIT, "Годинник і дата", SL_CLOCK).on = settings.slides & SL_CLOCK;
      add(row(1), W_TOGGLE, MA_SLIDE_BIT, "Погода", SL_WEATHER).on = settings.slides & SL_WEATHER;
      add(row(2), W_TOGGLE, MA_SLIDE_BIT, "Карта України", SL_MAP).on = settings.slides & SL_MAP;
      add(row(3), W_TOGGLE, MA_SLIDE_BIT, "Курс валют (НБУ, monobank)", SL_FX).on = settings.slides & SL_FX;
      add(row(4), W_TOGGLE, MA_SLIDE_BIT, "Повідомлення Повітряних сил (під час тривоги)", SL_FEED).on =
          settings.slides & SL_FEED;
      add(row(5), W_TOGGLE, MA_SLIDE_BIT, "Графік відключень світла", SL_POWER).on = settings.slides & SL_POWER;
      break;
    }
    case MP_POWER: {
      add(half(0, 0), W_BUTTON, MA_PW_VIEW, "Моя черга", PV_MINE).on = settings.pwView == PV_MINE;
      add(half(0, 1), W_BUTTON, MA_PW_VIEW, "Усі черги", PV_ALL).on = settings.pwView == PV_ALL;
      for (int i = 0; i < PR_COUNT; ++i)
        add(part(1, i, PR_COUNT), W_BUTTON, MA_PW_REGION, powerRegionName(i), i).on = settings.pwRegion == i;
      const int n = powerGroupCount(settings.pwRegion);
      if (n <= 12) {
        for (int i = 0; i < n; ++i) {
          const String g = powerGroupName(settings.pwRegion, i);
          add(part(2 + i / 6, i % 6, 6), W_BUTTON, MA_PW_GROUP, g, i).on = settings.pwGroup == g;
        }
      } else {
        add(row(2), W_STEPPER, MA_PW_STEP, "Номер черги").text =
            settings.pwGroup.length() ? settings.pwGroup : String("—");
      }
      String a = settings.pwAddr.length() ? "Адреса: " + settings.pwAddr : String("Адресу можна підписати у веб-налаштуваннях.");
      add(row(4), W_TEXT, MA_NONE,
          settings.pwGroup.length() ? a : "Оберіть чергу. Дізнатися її за адресою: посилання на сайт ДТЕК є у веб-налаштуваннях.");
      String st = "Графік ще не завантажено.";
      if (!(settings.slides & SL_POWER)) st = "Слайд вимкнено у вкладці «Слайди» — графік не завантажується.";
      else if (u.power && u.power->ok) st = "ДТЕК оновив " + u.power->dtekUpdate + ", перевірено " + fmtClock(u.power->srcUpdated) + ".";
      add(row(5), W_TEXT, MA_NONE, st + " Це план: аварійні відключення в ньому не видно.");
      break;
    }
    case MP_NET: {
      int i = 0;
      auto info = [&](const char* label, const String& text) {
        add({CX, ROW0 + i++ * 40, CW, 36}, W_INFO, MA_NONE, label).text = text;
      };
      const NetInfo& n = u.net;
      info("Мережа", u.wifiOk ? u.ssid + "  ·  канал " + String(u.channel) : String("немає зв'язку"));
      if (u.wifiOk) {
        const char* q = u.rssi > -55 ? "відмінний" : u.rssi > -65 ? "добрий" : u.rssi > -75 ? "слабкий" : "дуже слабкий";
        info("Сигнал", String(u.rssi) + " dBm, " + q);
      } else {
        info("Спроби", String(n.tries) + (n.failReason ? ", " + netReasonText(n.failReason) : String()));
      }
      info("IP-адреса", u.wifiOk ? u.ip : String("—"));
      info("Шлюз, DNS", u.wifiOk ? u.gateway + ",  " + u.dns : String("—"));
      info("MAC", u.mac);
      info(n.up ? "На зв'язку" : "Без зв'язку",
           fmtDuration((millis() - (n.up ? n.upSinceMs : n.downSinceMs)) / 1000) +
               (u.alertsAgeS >= 0 ? ",  тривоги оновлено " + (u.alertsAgeS < 120 ? String(u.alertsAgeS) + " с" : fmtDuration(u.alertsAgeS)) + " тому" : String()));
      info("Обриви", n.losses ? String(n.losses) + ",  останній " + fmtClock(n.lossAt) + ": " + netReasonText(n.lossReason) : String("не було"));
      const int by = ROW0 + 7 * 40 + 6;
      Rect b0 = half(0, 0), b1 = half(0, 1);
      b0.y = b1.y = by;
      add(b0, W_BUTTON, MA_NET_RECONNECT, "Перепідключити");
      add(b1, W_BUTTON, MA_NET_PORTAL, u.netConfirm ? "Натисніть ще раз" : "Змінити мережу Wi-Fi").on = u.netConfirm;
      add({CX, by + 66, CW, 50}, W_TEXT, MA_NONE,
          "Зміна мережі: екран створить точку " + String(AP_NAME) + " на 5 хв, підключіться до неї телефоном. Стара мережа збережеться.");
      break;
    }
  }
  return w;
}

// кнопки степпера «−» и «+» справа
Rect stepBtn(const Rect& r, int dir) { return {r.x + r.w - (dir < 0 ? 240 : 66), r.y + 8, 58, r.h - 16}; }
Rect sliderTrack(const Rect& r) { return {r.x + 20, r.y + 44, r.w - 40, 8}; }

int sliderValue(const Widget& w, int x) {
  const Rect t = sliderTrack(w.r);
  return w.vmin + (int)((long)constrain(x - t.x, 0, t.w) * (w.vmax - w.vmin) / t.w);
}

void drawWidget(LGFX_Sprite& c, const Widget& w) {
  const Rect& r = w.r;
  switch (w.kind) {
    case W_TAB: {
      if (w.on) c.fillRoundRect(r.x, r.y, r.w, r.h, 12, col::BTN_ON);
      else c.drawRoundRect(r.x, r.y, r.w, r.h, 12, w.act == MA_CLOSE ? col::EDGE : col::EDGE_DIM);
      useFont(c, F_TEXT);
      c.setTextDatum(DT::middle_center);
      c.setTextColor(w.on ? col::WHITE : col::TEXT);
      c.drawString(w.label.c_str(), r.x + r.w / 2, r.y + r.h / 2);
      break;
    }
    case W_BUTTON: drawButton(c, r, w.label.c_str(), w.on); break;
    case W_TOGGLE: {
      c.fillRoundRect(r.x, r.y, r.w, r.h, 12, col::BTN);
      useFont(c, F_TEXT);
      c.setTextDatum(DT::middle_left);
      c.setTextColor(col::TEXT);
      c.drawString(w.label.c_str(), r.x + 18, r.y + r.h / 2);
      const int sx = r.x + r.w - 84, sy = r.y + (r.h - 34) / 2;
      c.fillRoundRect(sx, sy, 66, 34, 17, w.on ? col::ACCENT : col::EDGE_DIM);
      c.fillCircle(w.on ? sx + 49 : sx + 17, sy + 17, 13, col::WHITE);
      break;
    }
    case W_SLIDER: {
      c.fillRoundRect(r.x, r.y, r.w, r.h, 12, col::BTN);
      useFont(c, F_TEXT);
      c.setTextColor(col::TEXT);
      c.setTextDatum(DT::middle_left);
      c.drawString(w.label.c_str(), r.x + 18, r.y + 20);
      c.setTextDatum(DT::middle_right);
      c.drawString(w.text.c_str(), r.x + r.w - 18, r.y + 20);
      const Rect t = sliderTrack(r);
      const int kx = t.x + (int)((long)(w.val - w.vmin) * t.w / max(1, w.vmax - w.vmin));
      c.fillRoundRect(t.x, t.y, t.w, t.h, 4, col::EDGE_DIM);
      c.fillRoundRect(t.x, t.y, kx - t.x + 4, t.h, 4, col::ACCENT);
      c.fillCircle(kx, t.y + t.h / 2, 11, col::WHITE);
      break;
    }
    case W_STEPPER: {
      c.fillRoundRect(r.x, r.y, r.w, r.h, 12, col::BTN);
      useFont(c, F_TEXT);
      c.setTextDatum(DT::middle_left);
      c.setTextColor(col::TEXT);
      c.drawString(w.label.c_str(), r.x + 18, r.y + r.h / 2);
      for (int dir : {-1, 1}) {
        const Rect b = stepBtn(r, dir);
        c.fillRoundRect(b.x, b.y, b.w, b.h, 10, col::BTN_ON);
        useFont(c, F_TITLE);
        c.setTextDatum(DT::middle_center);
        c.setTextColor(col::WHITE);
        c.drawString(dir < 0 ? "−" : "+", b.x + b.w / 2, b.y + b.h / 2);
      }
      useFont(c, F_TITLE);
      c.setTextDatum(DT::middle_center);
      c.setTextColor(col::TEXT);
      c.drawString(w.text.c_str(), r.x + r.w - 124, r.y + r.h / 2);
      break;
    }
    case W_RADIO: {
      c.fillRoundRect(r.x, r.y, r.w, r.h, 12, w.on ? col::rgb(22, 52, 84) : col::BTN);
      if (w.on) c.drawRoundRect(r.x, r.y, r.w, r.h, 12, col::ACCENT);
      const int cx = r.x + 30, cy = r.y + r.h / 2;
      c.drawCircle(cx, cy, 12, w.on ? col::ACCENT : col::DIM);
      c.drawCircle(cx, cy, 11, w.on ? col::ACCENT : col::DIM);
      if (w.on) c.fillCircle(cx, cy, 7, col::ACCENT);
      useFont(c, F_TEXT);
      c.setTextDatum(DT::middle_left);
      c.setTextColor(col::TEXT);
      c.drawString(w.label.c_str(), r.x + 56, r.y + 20);
      useFont(c, F_SMALL);
      c.setTextColor(w.text.indexOf("ЗАРАЗ") >= 0 ? col::rgb(120, 220, 130) : col::DIM);
      c.drawString(w.text.c_str(), r.x + 56, r.y + 44);
      break;
    }
    case W_INFO: {
      c.fillRoundRect(r.x, r.y, r.w, r.h, 10, col::PANEL);
      c.setTextDatum(DT::middle_left);
      useFont(c, F_SMALL);
      c.setTextColor(col::DIM);
      c.drawString(w.label.c_str(), r.x + 14, r.y + r.h / 2);
      useFont(c, c.textWidth(w.text.c_str()) > 360 ? F_SMALL : F_TEXT);
      c.setTextColor(col::TEXT);
      c.drawString(w.text.c_str(), r.x + 130, r.y + r.h / 2);
      break;
    }
    case W_TEXT: {
      useFont(c, F_SMALL);
      c.setTextDatum(DT::top_left);
      c.setTextColor(col::DIM);
      drawWrapped(c, w.label, r.x + 6, r.y + 8, r.w - 12, 22, 2);
      break;
    }
  }
}

}  // namespace

void uiMenu(LGFX_Sprite& c, const UiCtx& u) {
  c.fillScreen(col::BG);
  uiTopBar(c, u, "Налаштування", col::TEXT);
  c.drawFastVLine(TAB_W - 2, TOPBAR_H + 10, SCREEN_H - TOPBAR_H - 20, col::EDGE_DIM);
  for (const Widget& w : buildMenu(u)) drawWidget(c, w);
}

MenuHit uiMenuHit(const UiCtx& u, int x, int y) {
  MenuHit h;
  for (const Widget& w : buildMenu(u)) {
    if (!w.r.hit(x, y)) continue;
    h.act = w.act;
    h.value = w.arg;
    switch (w.kind) {
      case W_SLIDER:
        h.value = sliderValue(w, x);
        h.slider = true;
        break;
      case W_STEPPER:
        if (stepBtn(w.r, -1).hit(x, y)) h.value = -1;
        else if (stepBtn(w.r, 1).hit(x, y)) h.value = 1;
        else h.act = MA_NONE;
        break;
      case W_INFO:
      case W_TEXT: h.act = MA_NONE; break;
      default: break;
    }
    return h;
  }
  return h;
}

int uiMenuSlider(const UiCtx& u, uint8_t act, int x) {
  for (const Widget& w : buildMenu(u))
    if (w.kind == W_SLIDER && w.act == act) return sliderValue(w, x);
  return -1;
}

// ---------------------------------------------------------------- курс валют

static String fmtRate(float v) {
  if (isnan(v)) return "--";
  char b[16];
  snprintf(b, sizeof b, "%.2f", v);
  return b;
}

void uiFx(LGFX_Sprite& c, const UiCtx& u) {
  c.fillScreen(col::BG);
  uiTopBar(c, u, "Курс валют", col::TEXT);
  if (!u.fx || !u.fx->ok) {
    useFont(c, F_TITLE);
    c.setTextDatum(DT::middle_center);
    c.setTextColor(col::DIM);
    c.drawString("Завантаження курсів…", SCREEN_W / 2, SCREEN_H / 2);
    return;
  }
  const FxRates& f = *u.fx;
  static const char* const NAMES[3] = {"Долар США", "Євро", "Польський злотий"};
  useFont(c, F_SMALL);
  c.setTextColor(col::DIM);
  c.setTextDatum(DT::middle_left);
  c.drawString("Офіційний курс НБУ", 200, 62);
  if (f.monoOk) {
    c.setTextDatum(DT::middle_center);
    c.drawString("monobank: купівля / продаж", 660, 62);
  }
  for (int i = 0; i < 3; ++i) {
    const FxRate& r = f.r[i];
    const int y = 78 + i * 122;
    c.fillRoundRect(12, y, SCREEN_W - 24, 112, 14, col::PANEL);
    useFont(c, F_BIG);
    c.setTextDatum(DT::middle_left);
    c.setTextColor(col::TEXT);
    c.drawString(r.code, 30, y + 44);
    useFont(c, F_SMALL);
    c.setTextColor(col::DIM);
    c.drawString(NAMES[i], 30, y + 86);

    useFont(c, F_DIGITS);
    c.setTextColor(col::WHITE);
    c.drawString(fmtRate(r.nbu).c_str(), 190, y + 58);

    if (!isnan(r.nbu) && !isnan(r.nbuPrev)) {
      const float d = r.nbu - r.nbuPrev;
      const bool flat = fabsf(d) < 0.005f;
      // курс растёт — гривна дешевеет: красный
      const uint16_t dc = flat ? col::DIM : d > 0 ? col::rgb(255, 110, 100) : col::rgb(120, 220, 130);
      const int ax = 465, ay = y + 44;
      if (!flat) {
        if (d > 0) c.fillTriangle(ax, ay + 8, ax + 18, ay + 8, ax + 9, ay - 8, dc);
        else c.fillTriangle(ax, ay - 8, ax + 18, ay - 8, ax + 9, ay + 8, dc);
      }
      char b[16];
      snprintf(b, sizeof b, "%+.2f", d);
      useFont(c, F_TITLE);
      c.setTextColor(dc);
      c.setTextDatum(DT::middle_left);
      c.drawString(b, ax + 26, ay);
      useFont(c, F_SMALL);
      c.setTextColor(col::DIM);
      c.drawString("за добу", ax + 26, ay + 30);
    }
    if (f.monoOk && !isnan(r.buy)) {
      useFont(c, F_TITLE);
      c.setTextColor(col::TEXT);
      c.setTextDatum(DT::middle_center);
      const String s = fmtRate(r.buy) + " / " + fmtRate(r.sell);
      c.drawString(s.c_str(), 660, y + 56);
    }
  }
  useFont(c, F_SMALL);
  c.setTextDatum(DT::middle_center);
  c.setTextColor(col::DIM);
  String foot = String("Курс НБУ на ") + f.nbuDate;
  if (f.updated) foot += "  ·  оновлено " + fmtClock(f.updated);
  c.drawString(foot.c_str(), SCREEN_W / 2, 460);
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

// ---------------------------------------------------------------- Повітряні сили

void uiFeed(LGFX_Sprite& c, const UiCtx& u) {
  c.fillScreen(col::BG);
  uiTopBar(c, u, "Повітряні сили ЗСУ", col::TEXT);
  if (!u.feed || !u.feed->ok) {
    useFont(c, F_TITLE);
    c.setTextDatum(DT::middle_center);
    c.setTextColor(col::DIM);
    c.drawString("Завантаження повідомлень…", SCREEN_W / 2, SCREEN_H / 2);
    return;
  }
  const time_t now = time(nullptr);
  int y = 50, shown = 0;
  // сначала сообщения про вашу область, потом остальные (каждая группа — от новых к старым)
  std::vector<const FeedMsg*> order;
  for (int pass = 0; pass < 2; ++pass)
    for (const FeedMsg& m : u.feed->msgs) {
      if (m.t && now - m.t > FEED_MAX_AGE_S) break;  // дальше только старее
      if (m.rel == (pass == 0)) order.push_back(&m);
    }
  bool othersHdr = false;
  for (const FeedMsg* mp : order) {
    const FeedMsg& m = *mp;
    if (!m.rel && shown && !othersHdr) {  // разделитель между группами
      othersHdr = true;
      if (order.front()->rel) {
        useFont(c, F_SMALL);
        c.setTextDatum(DT::middle_left);
        c.setTextColor(col::DIM);
        c.drawString("Інші регіони", 20, y + 8);
        y += 20;
      }
    }
    if (y > SCREEN_H - 100) break;
    const uint16_t bg = m.rel ? col::rgb(52, 26, 26) : col::PANEL;
    c.fillRoundRect(12, y, SCREEN_W - 24, 72, 12, bg);
    if (m.rel) c.fillRoundRect(12, y, 6, 72, 3, col::FULL);
    useFont(c, F_TITLE);
    c.setTextDatum(DT::middle_left);
    c.setTextColor(m.rel ? col::WHITE : col::DIM);
    c.drawString(fmtClock(m.t).c_str(), 28, y + 36);
    const KindInfo* k = nullptr;
    for (int i = 0; i < KIND_COUNT && !k; ++i)
      if (m.kinds & KIND_INFO[i].bit) k = &KIND_INFO[i];
    if (k) drawKindIcon(c, k->bit, 136, y + 36, 30, kindColor(k), bg);
    useFont(c, F_TEXT);
    c.setTextDatum(DT::top_left);
    c.setTextColor(m.rel ? col::TEXT : col::DIM);
    drawWrapped(c, m.text, 166, y + 10, SCREEN_W - 166 - 24, 26, 2);
    y += 78;
    ++shown;
  }
  useFont(c, F_SMALL);
  c.setTextDatum(DT::middle_center);
  c.setTextColor(col::DIM);
  if (!shown) {
    useFont(c, F_TITLE);
    c.drawString("За останні години повідомлень немає", SCREEN_W / 2, SCREEN_H / 2);
    useFont(c, F_SMALL);
  }
  String foot = "t.me/kpszsu  ·  оновлено " + fmtClock(u.feed->updated);
  if (u.myLabel.length()) foot += "  ·  червоним — про вашу область";
  c.drawString(foot.c_str(), SCREEN_W / 2, 462);
}

// ---------------------------------------------------------------- графики отключений света

static const uint16_t PW_ON = col::rgb(46, 110, 60), PW_OFF_HI = col::rgb(196, 60, 50),
                      PW_MAYBE = col::rgb(190, 140, 30), PW_NONE = col::rgb(24, 29, 36);

static uint16_t slotColor(uint8_t s) {
  return s == PS_ON ? PW_ON : s == PS_OFF ? PW_OFF_HI : s == PS_MAYBE ? PW_MAYBE : PW_NONE;
}

static String halfClock(int half) {
  char b[8];
  snprintf(b, sizeof b, "%02d:%02d", half / 2, half % 2 * 30);
  return b;
}

// «08:00–11:00, 18:00–21:00»
static String offList(const PowerDay& d, int g) {
  String s;
  for (int h = 0; h < 48;) {
    const uint8_t st = d.at(g, h);
    if (st != PS_OFF && st != PS_MAYBE) {
      ++h;
      continue;
    }
    int e = h;
    while (e < 48 && d.at(g, e) == st) ++e;
    if (s.length()) s += ",  ";
    s += halfClock(h) + "–" + halfClock(e);
    if (st == PS_MAYBE) s += " (можливо)";
    h = e;
  }
  return s;
}

static bool dayKnown(const PowerDay& d, int g) {
  for (int h = 0; h < 48; ++h)
    if (d.at(g, h) != PS_UNKNOWN) return true;
  return false;
}

static void powerBar(LGFX_Sprite& c, const PowerDay* d, int g, int x, int y, int w, int h, int nowHalf, bool labels) {
  c.fillRect(x, y, w, h, PW_NONE);
  if (d)
    for (int i = 0; i < 48; ++i) {
      const int x0 = x + i * w / 48, x1 = x + (i + 1) * w / 48;
      c.fillRect(x0, y, x1 - x0, h, slotColor(d->at(g, i)));
    }
  for (int i = 1; i < 24; ++i) c.drawFastVLine(x + i * w / 24, y, h, col::BG);
  if (labels) {
    useFont(c, F_SMALL);
    c.setTextDatum(DT::top_center);
    c.setTextColor(col::DIM);
    for (int i = 0; i <= 24; i += 3) c.drawString(String(i).c_str(), x + i * w / 24, y + h + 5);
  }
  if (nowHalf >= 0) {
    const time_t now = time(nullptr);
    tm t;
    localtime_r(&now, &t);
    const int nx = x + (t.tm_hour * 60 + t.tm_min) * w / 1440;
    c.fillRect(nx - 1, y - 5, 3, h + 10, col::WHITE);
  }
}

static void powerFooter(LGFX_Sprite& c, const UiCtx& u) {
  const Power& p = *u.power;
  useFont(c, F_SMALL);
  c.setTextDatum(DT::middle_center);
  const bool stale = timeValid() && p.srcUpdated && time(nullptr) - p.srcUpdated > POWER_STALE_S;
  c.setTextColor(stale ? col::YEL : col::DIM);
  String s = stale ? "Увага: джерело не оновлювалось " + fmtDuration(time(nullptr) - p.srcUpdated)
                   : "За графіком ДТЕК від " + p.dtekUpdate + "  ·  аварійні відключення тут не видно";
  c.drawString(s.c_str(), SCREEN_W / 2, 464);
}

static void powerMine(LGFX_Sprite& c, const UiCtx& u, int g) {
  const Power& p = *u.power;
  const time_t now = time(nullptr);
  tm t;
  localtime_r(&now, &t);
  const int half = t.tm_hour * 2 + (t.tm_min >= 30);
  const PowerDay* today = p.day(powerYmd(now));
  t.tm_mday += 1;
  t.tm_hour = 12;
  t.tm_isdst = -1;
  const PowerDay* tom = p.day(powerYmd(mktime(&t)));
  if (tom && !dayKnown(*tom, g)) tom = nullptr;
  const uint8_t st = today ? today->at(g, half) : (uint8_t)PS_UNKNOWN;

  // крупно: что сейчас и когда изменится
  const uint16_t bg = st == PS_ON ? col::rgb(22, 66, 38) : st == PS_OFF ? col::rgb(92, 26, 24)
                      : st == PS_MAYBE ? col::rgb(84, 62, 12) : col::PANEL;
  c.fillRoundRect(12, 50, SCREEN_W - 24, 108, 14, bg);
  c.setTextDatum(DT::middle_left);
  useFont(c, F_BIG);
  c.setTextColor(col::WHITE);
  c.drawString(st == PS_ON ? "Світло є" : st == PS_OFF ? "Світла немає" : st == PS_MAYBE ? "Можливе відключення" : "Немає даних",
               34, 90);
  int next = -1;
  if (st != PS_UNKNOWN) {
    for (int i = half + 1; i < 96; ++i) {
      const PowerDay* d = i < 48 ? today : tom;
      const uint8_t s = d ? d->at(g, i % 48) : (uint8_t)PS_UNKNOWN;
      if (s == PS_UNKNOWN) break;
      if (s != st) {
        next = i;
        break;
      }
    }
  }
  String line;
  localtime_r(&now, &t);
  if (next >= 0) {
    const long mins = next * 30L - (t.tm_hour * 60 + t.tm_min);
    const char* what = st == PS_ON ? "До відключення " : st == PS_OFF ? "До увімкнення " : "Зміна через ";
    line = String(what) + fmtDuration(mins * 60) + "  (" + (next >= 48 ? "завтра о " : "о ") + halfClock(next % 48) + ")";
  } else if (st == PS_ON) {
    line = tom ? "До кінця завтрашнього дня відключень не заплановано" : "Сьогодні відключень більше не заплановано";
  } else if (st == PS_UNKNOWN) {
    line = "Графік на сьогодні ще не опубліковано";
  }
  useFont(c, F_TEXT);
  c.setTextColor(col::TEXT);
  c.drawString(line.c_str(), 36, 134);

  // сутки: сегодня и завтра
  auto dayRow = [&](int y, const char* title, const PowerDay* d, int nh) {
    useFont(c, F_TEXT);
    c.setTextDatum(DT::middle_left);
    c.setTextColor(col::TEXT);
    c.drawString(title, 24, y + 12);
    String s = d ? offList(*d, g) : String("графік ще не опубліковано");
    if (d && !s.length()) s = "без відключень";
    c.setTextColor(d && offList(*d, g).length() ? col::rgb(255, 150, 135) : col::DIM);
    if (c.textWidth(s.c_str()) > SCREEN_W - 150) useFont(c, F_SMALL);
    c.drawString(s.c_str(), 130, y + 12);
    powerBar(c, d, g, 24, y + 32, SCREEN_W - 48, 36, nh, true);
  };
  dayRow(168, "Сьогодні", today, half);
  dayRow(272, "Завтра", tom, -1);

  if (p.notice.length()) {  // объявление ДТЕК: там бывает «графіки не діють»
    useFont(c, F_SMALL);
    c.setTextDatum(DT::top_left);
    c.setTextColor(col::rgb(230, 200, 130));
    drawWrapped(c, p.notice, 24, 374, SCREEN_W - 48, 20, 4);
  }
}

static void powerAll(LGFX_Sprite& c, const UiCtx& u, int mine) {
  const Power& p = *u.power;
  const time_t now = time(nullptr);
  tm t;
  localtime_r(&now, &t);
  const int half = t.tm_hour * 2 + (t.tm_min >= 30);
  // страницы: по 12 очередей, сегодня и (если есть) завтра
  const PowerDay* days[2] = {p.day(powerYmd(now)), nullptr};
  t.tm_mday += 1;
  t.tm_hour = 12;
  t.tm_isdst = -1;
  days[1] = p.day(powerYmd(mktime(&t)));
  const int n = powerGroupCount(p.region), per = 12, gp = (n + per - 1) / per;
  const int pages = gp * (days[1] ? 2 : 1), page = u.powerPage % pages;
  const bool tomorrow = page >= gp;
  const PowerDay* d = days[tomorrow];
  const int first = page % gp * per;

  useFont(c, F_TEXT);
  c.setTextDatum(DT::middle_left);
  c.setTextColor(tomorrow ? col::YEL : col::TEXT);
  c.drawString(tomorrow ? "Завтра" : "Сьогодні", 14, 58);
  if (!d) {
    useFont(c, F_TITLE);
    c.setTextDatum(DT::middle_center);
    c.setTextColor(col::DIM);
    c.drawString("Графік на сьогодні ще не опубліковано", SCREEN_W / 2, SCREEN_H / 2);
    return;
  }
  const int x = 110, w = SCREEN_W - x - 16, y0 = 72, rh = 31;
  useFont(c, F_SMALL);
  c.setTextDatum(DT::middle_center);
  c.setTextColor(col::DIM);
  for (int i = 0; i <= 24; i += 2) c.drawString(String(i).c_str(), x + i * w / 24, 60);
  for (int k = 0; k < per && first + k < n; ++k) {
    const int g = first + k, y = y0 + k * rh;
    const bool me = g == mine;
    if (me) c.fillRoundRect(8, y - 1, SCREEN_W - 16, rh, 6, col::BTN_ON);
    useFont(c, F_TEXT);
    c.setTextDatum(DT::middle_left);
    c.setTextColor(me ? col::WHITE : col::TEXT);
    c.drawString(powerGroupName(p.region, g).c_str(), 22, y + rh / 2 - 1);
    if (!tomorrow) c.fillCircle(90, y + rh / 2 - 1, 6, slotColor(d->at(g, half)));
    powerBar(c, d, g, x, y + 3, w, rh - 8, -1, false);
  }
  if (!tomorrow) {
    localtime_r(&now, &t);
    const int nx = x + (t.tm_hour * 60 + t.tm_min) * w / 1440;
    c.fillRect(nx - 1, y0 - 2, 2, per * rh, col::WHITE);
  }
}

void uiPower(LGFX_Sprite& c, const UiCtx& u) {
  c.fillScreen(col::BG);
  const bool ok = u.power && u.power->ok && timeValid();
  const int g = powerGroupIndex(settings.pwRegion, settings.pwGroup);
  const bool all = settings.pwView == PV_ALL || g < 0;
  String title = all ? String("Відключення світла: ") + powerRegionName(settings.pwRegion)
                     : "Світло: черга " + settings.pwGroup;
  if (!all && settings.pwAddr.length()) {
    useFont(c, F_TEXT);
    const String full = title + "  ·  " + settings.pwAddr;
    if (c.textWidth(full.c_str()) < 440) title = full;
  }
  uiTopBar(c, u, title, col::TEXT);
  if (!ok) {
    useFont(c, F_TITLE);
    c.setTextDatum(DT::middle_center);
    c.setTextColor(col::DIM);
    c.drawString("Завантаження графіка…", SCREEN_W / 2, SCREEN_H / 2);
    return;
  }
  if (all) powerAll(c, u, g);
  else powerMine(c, u, g);
  powerFooter(c, u);
}
