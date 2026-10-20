#pragma once
#include <Arduino.h>

// Геолокация по окружающим Wi-Fi точкам через BeaconDB (бесплатный, без ключа,
// совместим с Mozilla Location Service). Точность обычно 30–300 м.
bool geoLocateWifi(float& lat, float& lon, float& accuracy);

// Запасной вариант: по внешнему IP (ip-api.com). Точность — город/область, иногда хуже.
bool geoLocateIp(float& lat, float& lon, String& city);
