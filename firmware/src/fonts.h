#pragma once
#include "lgfx_board.h"

enum FontId : int8_t {
  F_SMALL = 0,  // 16 px
  F_TEXT,       // 20 px
  F_TITLE,      // 28 px bold
  F_BIG,        // 44 px bold
  F_DIGITS,     // 96 px bold, только цифры/знаки
  F_CLOCK,      // 150 px bold, только цифры и ':'
  F_COUNT
};

// Загружает VLW-шрифты из LittleFS (/fonts) в PSRAM. false — если чего-то нет.
bool fontsLoad();
bool fontsOk();
void useFont(LGFX_Sprite& c, FontId id);
