#include "fonts.h"

#include <LittleFS.h>

static const char* const FILES[F_COUNT] = {"/fonts/f16.vlw",  "/fonts/f20.vlw",  "/fonts/f28b.vlw",
                                           "/fonts/f44b.vlw", "/fonts/d96b.vlw", "/fonts/d150b.vlw"};
static uint8_t* g_data[F_COUNT] = {};
static int g_current = -1;
static bool g_ok = false;

bool fontsLoad() {
  g_ok = true;
  for (int i = 0; i < F_COUNT; ++i) {
    File f = LittleFS.open(FILES[i], "r");
    if (!f) {
      log_e("font missing: %s", FILES[i]);
      g_ok = false;
      continue;
    }
    const size_t n = f.size();
    g_data[i] = (uint8_t*)ps_malloc(n);
    if (!g_data[i] || f.read(g_data[i], n) != n) {
      free(g_data[i]);
      g_data[i] = nullptr;
      g_ok = false;
    }
    f.close();
  }
  return g_ok;
}

bool fontsOk() { return g_ok; }

void useFont(LGFX_Sprite& c, FontId id) {
  if (g_current == id) return;
  c.setTextSize(1);
  if (g_data[id] && c.loadFont(g_data[id])) {
    g_current = id;
  } else {
    // Встроенный шрифт без кириллицы — только чтобы показать ошибку
    c.unloadFont();
    c.setFont(&fonts::Font2);
    c.setTextSize(id >= F_BIG ? 3 : (id >= F_TITLE ? 2 : 1));
    g_current = -1;
  }
}
