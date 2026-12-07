#pragma once
#include <Arduino.h>

#include <vector>

// Графики отключений электричества (по очередям). Данные ДТЕК из открытого репозитория
// github.com/uapowerguardkit/outage-data-ua (запасное зеркало — osinniy/outage-data-ua-clean). Это план: аварийные отключения в нём не видны.
enum PowerRegion : uint8_t { PR_ODESA, PR_KYIV, PR_KYIV_REGION, PR_DNIPRO, PR_COUNT };
enum PowerSlot : uint8_t { PS_UNKNOWN, PS_ON, PS_OFF, PS_MAYBE };

const char* powerRegionName(uint8_t r);   // «Одеса»
const char* powerRegionUrl(uint8_t r);    // страница ДТЕК, где очередь ищется по адресу
int powerGroupCount(uint8_t r);           // 12 очередей, в Киеве 60
String powerGroupName(uint8_t r, int i);  // 0 → «1.1»
int powerGroupIndex(uint8_t r, const String& name);  // −1 — такой очереди нет

struct PowerDay {
  int ymd = 0;  // 20261125 по местному времени
  std::vector<uint8_t> slots;  // [очередь * 48 + получас]
  uint8_t at(int g, int half) const {
    if (g < 0 || half < 0 || half >= 48) return PS_UNKNOWN;
    const size_t i = (size_t)g * 48 + half;
    return i < slots.size() ? slots[i] : (uint8_t)PS_UNKNOWN;
  }
};

struct Power {
  bool ok = false;
  uint8_t region = 0;
  time_t updated = 0;     // когда скачали
  time_t srcUpdated = 0;  // когда источник проверял сайт ДТЕК
  String dtekUpdate;      // «25.11.2026 13:42»
  String notice;          // объявление ДТЕК
  std::vector<PowerDay> days;

  const PowerDay* day(int ymd) const {
    for (const PowerDay& d : days)
      if (d.ymd == ymd) return &d;
    return nullptr;
  }
};

int powerYmd(time_t t);
bool fetchPower(uint8_t region, Power& out);
int powerMirror();  // 0 — основной источник, 1 — зеркало
