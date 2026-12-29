#include "netmon.h"

#include <WiFi.h>
#include <esp_heap_caps.h>
#include <mbedtls/platform.h>

// Сроки без связи: переподключение → перезапуск радио → перезагрузка
static constexpr uint32_t RETRY_FIRST_MS = 20000, RETRY_MS = 30000;
static constexpr uint32_t RADIO_MS = 5UL * 60000, REBOOT_MS = 30UL * 60000;
static constexpr uint32_t NO_DATA_MS = 5UL * 60000;  // Wi-Fi «подключён», но запросы не проходят
static constexpr uint32_t STUCK_MS = 6UL * 60000;    // сетевая задача не подаёт признаков жизни

static constexpr uint8_t REASON_NO_DATA = 255;       // своя причина: связь есть, ответов нет

static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static NetInfo g;
static volatile uint32_t beatMs = 0;
static volatile bool reconnectReq = false;

// переживает программную перезагрузку
RTC_NOINIT_ATTR static uint32_t rtcMagic, rtcCause, rtcReason;
static constexpr uint32_t MAGIC = 0xA1A2319E;

static void rebootWith(NetBoot cause) {
  rtcMagic = MAGIC;
  rtcCause = cause;
  rtcReason = netInfo().lossReason;
  ESP.restart();
}

static void onEvent(WiFiEvent_t e, WiFiEventInfo_t info) {
  const uint32_t now = millis();
  const time_t t = time(nullptr);
  portENTER_CRITICAL(&mux);
  if (e == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
    g.up = true;
    g.upSinceMs = now;
    g.tries = 0;
    g.failReason = 0;
  } else if (e == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    const uint8_t r = info.wifi_sta_disconnected.reason;
    if (g.up) {  // первый обрыв рабочей связи — настоящая причина, дальше идут наши же попытки
      g.up = false;
      g.downSinceMs = now;
      g.losses++;
      g.lossReason = r;
      g.lossAt = t;
    } else if (r != WIFI_REASON_ASSOC_LEAVE) {
      g.failReason = r;
    }
  } else if (e == ARDUINO_EVENT_WIFI_STA_LOST_IP && g.up) {
    g.up = false;
    g.downSinceMs = now;
    g.losses++;
    g.lossReason = 0;
    g.lossAt = t;
  }
  portEXIT_CRITICAL(&mux);
}

// TLS просит два цельных куска по ~16 КБ. Во внутренней памяти за недели работы их не остаётся
// (12.2026: «SSL - Memory allocation failed», тревоги не обновлялись 43 часа). В PSRAM их класть нельзя:
// оттуда непрерывно читается кадр экрана, и при каждом запросе картинка дёргалась. Поэтому два куска
// внутренней памяти занимаем при старте навсегда; мелочь идёт из общей кучи, запасной путь — PSRAM.
static constexpr size_t TLS_SLOT = 17 * 1024, TLS_BIG = 8 * 1024;
static constexpr int TLS_SLOTS = 2;
static uint8_t* tlsSlot[TLS_SLOTS] = {};
static bool tlsBusy[TLS_SLOTS] = {};
static uint32_t tlsMiss = 0;  // сколько раз куска не хватило

static void* tlsCalloc(size_t n, size_t size) {
  if (size && n > SIZE_MAX / size) return nullptr;
  const size_t len = n * size;
  if (len >= TLS_BIG && len <= TLS_SLOT) {
    uint8_t* got = nullptr;
    portENTER_CRITICAL(&mux);
    for (int i = 0; i < TLS_SLOTS && !got; ++i)
      if (tlsSlot[i] && !tlsBusy[i]) {
        tlsBusy[i] = true;
        got = tlsSlot[i];
      }
    if (!got) ++tlsMiss;
    portEXIT_CRITICAL(&mux);
    if (got) {
      memset(got, 0, len);
      return got;
    }
  }
  return heap_caps_calloc_prefer(n, size, 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

static void tlsFree(void* ptr) {
  if (!ptr) return;
  for (int i = 0; i < TLS_SLOTS; ++i)
    if (ptr == tlsSlot[i]) {
      portENTER_CRITICAL(&mux);
      tlsBusy[i] = false;
      portEXIT_CRITICAL(&mux);
      return;
    }
  heap_caps_free(ptr);
}

void netMemInit() {
  for (auto& s : tlsSlot) s = (uint8_t*)heap_caps_malloc(TLS_SLOT, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  mbedtls_platform_set_calloc_free(tlsCalloc, tlsFree);
}

uint32_t netTlsMisses() { return tlsMiss; }

void netmonBegin() {
  if (rtcMagic == MAGIC && esp_reset_reason() == ESP_RST_SW) {
    g.bootCause = rtcCause;
    g.bootReason = rtcReason;
  }
  rtcMagic = 0;
  g.downSinceMs = millis();
  WiFi.onEvent(onEvent);
}

NetInfo netInfo() {
  portENTER_CRITICAL(&mux);
  const NetInfo c = g;
  portEXIT_CRITICAL(&mux);
  return c;
}

String netReasonText(uint8_t r) {
  const char* t = "причина";
  switch (r) {
    case REASON_NO_DATA: return "сервер не відповідав";
    case 0: return "втрачено IP-адресу";
    case WIFI_REASON_NO_AP_FOUND: t = "точку не знайдено"; break;
    case WIFI_REASON_BEACON_TIMEOUT: t = "точка зникла"; break;
    case WIFI_REASON_AUTH_EXPIRE: t = "авторизація застаріла"; break;
    case WIFI_REASON_AUTH_LEAVE: t = "точка відключила"; break;
    case WIFI_REASON_ASSOC_LEAVE: t = "від'єднано"; break;
    case WIFI_REASON_AUTH_FAIL: t = "відмова авторизації"; break;
    case WIFI_REASON_ASSOC_FAIL: t = "відмова точки"; break;
    case WIFI_REASON_ASSOC_TOOMANY: t = "забагато клієнтів"; break;
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT: t = "пароль або сигнал"; break;
    case WIFI_REASON_CONNECTION_FAIL: t = "не вдалося підключитися"; break;
    default: break;
  }
  return String(t) + " (" + String(r) + ")";
}

void netRequestReconnect() { reconnectReq = true; }

static void reconnect(uint8_t lossReason = 0) {
  portENTER_CRITICAL(&mux);
  g.tries++;
  if (g.up) {  // рвём связь сами: обрывом считается только отсутствие ответов
    g.up = false;
    g.downSinceMs = millis();
    if (lossReason) {
      g.losses++;
      g.lossReason = lossReason;
      g.lossAt = time(nullptr);
    }
  }
  portEXIT_CRITICAL(&mux);
  WiFi.disconnect();
  delay(100);
  WiFi.begin();  // сохранённые сеть и пароль
}

void netWatch(uint32_t lastOkMs) {
  static uint32_t nextTry = 0, radioAt = 0, forcedAt = 0;
  const uint32_t now = millis();
  const NetInfo n = netInfo();
  if (reconnectReq) {
    reconnectReq = false;
    nextTry = now + RETRY_MS;
    reconnect();
    return;
  }
  if (n.up && WiFi.status() == WL_CONNECTED) {
    nextTry = now + RETRY_FIRST_MS;
    radioAt = now + RADIO_MS;
    // связь формально есть, но запросы давно не проходят
    const uint32_t quiet = min(now - n.upSinceMs, now - lastOkMs);
    if (now - lastOkMs > REBOOT_MS) rebootWith(NB_NO_DATA);  // переподключение не помогло
    if (quiet > NO_DATA_MS && now - forcedAt > NO_DATA_MS) {
      forcedAt = now;
      log_e("no data for %u s, reconnecting", (unsigned)(quiet / 1000));
      reconnect(REASON_NO_DATA);
    }
    return;
  }
  if (!n.up && now - n.downSinceMs > REBOOT_MS) rebootWith(NB_WIFI_LOST);
  if (!nextTry) nextTry = now + RETRY_FIRST_MS;
  if (!radioAt) radioAt = now + RADIO_MS;
  if ((int32_t)(now - radioAt) >= 0) {
    radioAt = now + RADIO_MS;
    nextTry = now + RETRY_MS;
    log_e("wifi radio restart, reason %u/%u", n.lossReason, n.failReason);
    WiFi.mode(WIFI_OFF);
    delay(500);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    reconnect();
  } else if ((int32_t)(now - nextTry) >= 0) {
    nextTry = now + RETRY_MS;
    log_e("wifi reconnect, reason %u/%u", n.lossReason, n.failReason);
    reconnect();
  }
}

void netBeat() { beatMs = millis(); }

void netWatchdog() {
  const uint32_t b = beatMs;
  const uint32_t now = millis();
  if (b && (int32_t)(now - b) > (int32_t)STUCK_MS) rebootWith(NB_NET_STUCK);
}
