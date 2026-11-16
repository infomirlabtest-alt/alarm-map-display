#include "buzzer.h"

#include "audio.h"
#include "config.h"
#include "settings.h"

const uint16_t BEEP_ALERT[] = {600, 300, 600, 300, 600, 0};
const uint16_t BEEP_URGENT[] = {150, 100, 150, 100, 150, 400, 150, 100, 150, 100, 150, 0};
const uint16_t BEEP_CLEAR[] = {120, 120, 120, 0};

static const uint16_t* g_pat = nullptr;
static uint8_t g_step = 0;
static uint32_t g_at = 0;

void buzzerBegin() {
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
}

void buzzerPlay(const uint16_t* pattern) {
  if (!settings.buzzer) return;
  if (audioAvailable()) {  // есть динамик — сирена/голос вместо пищалки
    audioPlay(pattern == BEEP_URGENT ? SND_URGENT : pattern == BEEP_CLEAR ? SND_CLEAR : SND_ALERT);
    return;
  }
  g_pat = pattern;
  g_step = 0;
  g_at = millis();
  tone(BUZZER_PIN, 2700);  // активная пищалка тоже звучит от меандра
}

void buzzerLoop() {
  if (!g_pat) return;
  if (millis() - g_at < g_pat[g_step]) return;
  g_at = millis();
  ++g_step;
  if (!g_pat[g_step]) {
    noTone(BUZZER_PIN);
    g_pat = nullptr;
    return;
  }
  if (g_step & 1) noTone(BUZZER_PIN);
  else tone(BUZZER_PIN, 2700);
}
