#pragma once
#include <Arduino.h>

// Звук через I2S-усилитель MAX98357A.
// Если в LittleFS есть /sounds/<имя>.wav (PCM 16 бит, моно/стерео) — играет его,
// иначе — синтезированную сирену/сигнал.
enum Sound : uint8_t {
  SND_ALERT = 0,   // тревога в области (не у вас)  — /sounds/alert.wav
  SND_URGENT,      // тревога у вас / по Украине   — /sounds/urgent.wav
  SND_CLEAR,       // отбой                          — /sounds/clear.wav
  SND_BEEP,        // короткий сигнал (проверка громкости)
  SND_COUNT
};

bool audioBegin();      // false — если звук отключён при сборке или I2S не поднялся
bool audioAvailable();
void audioPlay(Sound s);  // прерывает текущий звук
void audioStop();
