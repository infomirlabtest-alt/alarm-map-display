#pragma once
#include <Arduino.h>

#include <ArduinoJson.h>

#include <vector>

#include "config.h"

// Виды угроз: alert_type + threats[].threat_type из API alerts.in.ua, одной битовой маской.
enum KindBit : uint16_t {
  K_AIR = 1u << 0,         // повітряна тривога
  K_ART = 1u << 1,         // артобстріл
  K_URBAN = 1u << 2,       // вуличні бої
  K_CHEM = 1u << 3,        // хімічна
  K_NUKE = 1u << 4,        // ядерна
  K_DRONE = 1u << 5,       // БпЛА
  K_BALLISTIC = 1u << 6,   // балістика
  K_CRUISE = 1u << 7,      // крилаті ракети
  K_MISSILE = 1u << 8,     // ракети (не уточнено)
  K_KAB = 1u << 9,         // КАБ
  K_TACAVIA = 1u << 10,    // тактична авіація
  K_STRATAVIA = 1u << 11,  // стратегічна авіація
  K_MIG31 = 1u << 12,      // зліт МіГ-31К
  K_AIRDEF = 1u << 13,     // робота ППО
};

enum SubType : uint8_t { SUB_RAION = 1, SUB_HROMADA = 2, SUB_CITY = 3 };

struct SubAlert {  // тревога ниже уровня области
  uint8_t oblast = 0;
  uint8_t type = SUB_RAION;
  bool red = true;
  uint16_t kinds = 0;
  time_t since = 0;
  String title, raion;        // как в API
  String titleKey, raionKey;  // nameKey()
};

struct AlertSnapshot {
  bool valid = false;
  uint8_t source = 0;      // AlertSrc, откуда пришли данные
  bool hasThreats = true;  // источник сообщает типы угроз (БпЛА, балістика…)
  uint32_t version = 0;
  time_t fetchedAt = 0;
  uint8_t level[MAX_UID] = {};     // 0 — нет, 1 — частично (район/громада), 2 — вся область
  bool yellowOnly[MAX_UID] = {};   // только «жёлтый» уровень
  uint16_t kinds[MAX_UID] = {};
  time_t since[MAX_UID] = {};
  std::vector<SubAlert> subs;

  int activeOblasts() const {
    int n = 0;
    for (int i = 0; i < MAX_UID; ++i) n += level[i] > 0;
    return n;
  }
};

struct KindInfo {
  uint16_t bit;
  const char* abbr;
  const char* name;
  uint8_t r, g, b;
};
extern const KindInfo KIND_INFO[];  // по убыванию приоритета
extern const int KIND_COUNT;
const KindInfo* topKind(uint16_t kinds);  // самая опасная угроза, кроме «просто тревоги»

bool isOblastUid(int uid);

// HTTP-код: 200 — out заполнен, 304 — без изменений, <0 — сеть/парсинг.
int fetchAlerts(const String& token, AlertSnapshot& out, String& lastModified);
String fetchAlertsRaw(const String& token, size_t maxLen);

// api.ukrainealarm.com и siren.pp.ua (один формат API v3). base — "https://…/api/v3", key — "" для siren.
// Справочник регионов (область ← район ← громада) грузится один раз.
bool uaRegionsReady();
bool uaFetchRegions(const char* base, const String& key);
// 200 — индекс получен; idx меняется при любом изменении тревог
int uaFetchStatus(const char* base, const String& key, uint64_t& idx);
int uaFetchAlerts(const char* base, const String& key, AlertSnapshot& out);

struct SpiRamAllocator : ArduinoJson::Allocator {
  void* allocate(size_t n) override { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM); }
  void deallocate(void* p) override { heap_caps_free(p); }
  void* reallocate(void* p, size_t n) override { return heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM); }
};
