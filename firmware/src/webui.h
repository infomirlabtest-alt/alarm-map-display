#pragma once
#include <Arduino.h>

class MapData;

enum WebChange : uint8_t {
  WEB_NONE = 0,
  WEB_LOCATION = 1,  // поменялся способ/место определения локации
  WEB_DISPLAY = 2,   // режим, яркость и т.п.
  WEB_TOKEN = 4,
};

// Веб-настройки: http://<ip>/ или http://alarmmap.local/
void webBegin(const MapData* ua, void (*onChange)(uint8_t flags));
void webLoop();

class WebServer;
WebServer& webServer();  // для дополнительных обработчиков (снимок экрана)
