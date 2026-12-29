#pragma once
#include <Arduino.h>

// Наблюдение за Wi-Fi: причина и число обрывов, восстановление связи.
enum NetBoot : uint8_t { NB_NORMAL, NB_WIFI_LOST, NB_NET_STUCK, NB_NO_DATA };

struct NetInfo {
  bool up = false;
  uint32_t upSinceMs = 0, downSinceMs = 0;
  uint32_t losses = 0;      // обрывов с момента включения
  uint8_t lossReason = 0;   // причина последнего обрыва (код esp_wifi)
  time_t lossAt = 0;
  uint8_t failReason = 0;   // почему не удаётся подключиться сейчас
  uint32_t tries = 0;       // попыток переподключения после обрыва
  uint8_t bootCause = NB_NORMAL;
  uint8_t bootReason = 0;   // причина обрыва, из-за которого перезагрузились
};

void netMemInit();                // первым делом в setup(): резерв памяти под TLS
uint32_t netTlsMisses();          // сколько раз резерва не хватило
void netmonBegin();               // до подключения к Wi-Fi
NetInfo netInfo();
String netReasonText(uint8_t r);  // «точку не знайдено (201)»
void netRequestReconnect();       // просьба из интерфейса: выполнит сетевая задача
// Из сетевой задачи: чинит связь. lastOkMs — последний успешный ответ источника тревог (0 — не было).
void netWatch(uint32_t lastOkMs);
void netBeat();                   // сетевая задача жива
void netWatchdog();               // из loop(): перезагрузка, если сетевая задача зависла
