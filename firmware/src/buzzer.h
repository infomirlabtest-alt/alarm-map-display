#pragma once
#include <Arduino.h>

// Неблокирующие звуковые паттерны: {вкл_мс, выкл_мс, вкл_мс, ..., 0}
extern const uint16_t BEEP_ALERT[];   // тревога в вашей области / по Украине
extern const uint16_t BEEP_URGENT[];  // тревога именно в вашем районе/громаде
extern const uint16_t BEEP_CLEAR[];   // отбой

void buzzerBegin();
void buzzerPlay(const uint16_t* pattern);
void buzzerLoop();
