#include "audio.h"

#if AUDIO_I2S

#include <LittleFS.h>
#include <driver/i2s.h>
#include <math.h>

#include "settings.h"

#ifndef I2S_BCLK_PIN
#define I2S_BCLK_PIN 12
#endif
#ifndef I2S_LRC_PIN
#define I2S_LRC_PIN 11
#endif
#ifndef I2S_DOUT_PIN
#define I2S_DOUT_PIN 13
#endif

static constexpr i2s_port_t PORT = I2S_NUM_0;
static constexpr uint32_t SYNTH_RATE = 22050;
static const char* const FILES[SND_COUNT] = {"/sounds/alert.wav", "/sounds/urgent.wav", "/sounds/clear.wav",
                                             nullptr};

static QueueHandle_t g_queue = nullptr;
static volatile bool g_stop = false;
static bool g_ok = false;
static int16_t g_buf[512];

static void setRate(uint32_t rate) { i2s_set_clk(PORT, rate, I2S_BITS_PER_SAMPLE_16BIT, I2S_CHANNEL_MONO); }

static void out(int16_t* s, size_t n) {
  const int32_t vol = settings.volume;  // 0..100
  for (size_t i = 0; i < n; ++i) s[i] = (int16_t)((int32_t)s[i] * vol / 100);
  size_t written;
  i2s_write(PORT, s, n * sizeof(int16_t), &written, portMAX_DELAY);
}

// ------------------------------------------------------------- WAV из LittleFS
static bool playWav(const char* path) {
  if (!path) return false;
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  uint8_t hdr[12];
  if (f.read(hdr, 12) != 12 || memcmp(hdr, "RIFF", 4) || memcmp(hdr + 8, "WAVE", 4)) return false;
  uint16_t channels = 1, bits = 16;
  uint32_t rate = SYNTH_RATE, dataLen = 0;
  while (f.available()) {
    uint8_t ch[8];
    if (f.read(ch, 8) != 8) return false;
    uint32_t len;
    memcpy(&len, ch + 4, 4);
    if (!memcmp(ch, "fmt ", 4)) {
      uint8_t fmt[16];
      if (len < 16 || f.read(fmt, 16) != 16) return false;
      memcpy(&channels, fmt + 2, 2);
      memcpy(&rate, fmt + 4, 4);
      memcpy(&bits, fmt + 14, 2);
      f.seek(f.position() + (len - 16) + (len & 1));
    } else if (!memcmp(ch, "data", 4)) {
      dataLen = len;
      break;
    } else {
      f.seek(f.position() + len + (len & 1));
    }
  }
  if (!dataLen || bits != 16 || channels < 1 || channels > 2) return false;

  setRate(rate);
  while (dataLen && !g_stop) {
    const size_t want = min<uint32_t>(sizeof(g_buf), dataLen);
    const size_t got = f.read((uint8_t*)g_buf, want);
    if (!got) break;
    dataLen -= got;
    size_t n = got / 2;
    if (channels == 2) {
      for (size_t i = 0; i < n / 2; ++i) g_buf[i] = (int16_t)(((int32_t)g_buf[2 * i] + g_buf[2 * i + 1]) / 2);
      n /= 2;
    }
    out(g_buf, n);
  }
  return true;
}

// ------------------------------------------------------------- синтез
// Синус с плавным изменением частоты f0→f1 и огибающей без щелчков.
static void sweep(float f0, float f1, uint32_t ms, float amp, float& phase, bool decay = false) {
  const uint32_t total = SYNTH_RATE * ms / 1000;
  const uint32_t fade = SYNTH_RATE / 200;  // 5 мс
  uint32_t i = 0;
  while (i < total && !g_stop) {
    size_t n = 0;
    for (; n < sizeof(g_buf) / 2 && i < total; ++n, ++i) {
      const float t = (float)i / total;
      const float f = f0 + (f1 - f0) * t;
      phase += 2.f * PI * f / SYNTH_RATE;
      if (phase > 2.f * PI) phase -= 2.f * PI;
      float env = amp;
      if (i < fade) env *= (float)i / fade;
      if (total - i < fade) env *= (float)(total - i) / fade;
      if (decay) env *= expf(-3.f * t);
      // 3-я гармоника — «сиреннее» звучание на маленьком динамике
      g_buf[n] = (int16_t)((sinf(phase) + 0.25f * sinf(3.f * phase)) * env * 26000.f);
    }
    out(g_buf, n);
  }
}

static void silence(uint32_t ms) {
  float ph = 0;
  sweep(0, 0, ms, 0, ph);
}

static void synth(Sound s) {
  setRate(SYNTH_RATE);
  float ph = 0;
  switch (s) {
    case SND_URGENT:  // быстрая сирена ~4 с
      for (int i = 0; i < 8 && !g_stop; ++i) {
        sweep(650, 1350, 250, 0.9f, ph);
        sweep(1350, 650, 250, 0.9f, ph);
      }
      break;
    case SND_ALERT:  // медленная сирена ~5 с
      for (int i = 0; i < 2 && !g_stop; ++i) {
        sweep(500, 1100, 1200, 0.8f, ph);
        sweep(1100, 500, 1200, 0.8f, ph);
      }
      break;
    case SND_BEEP:
      sweep(880, 880, 180, 0.7f, ph, true);
      break;
    case SND_CLEAR:  // мягкий двухтональный сигнал
    default:
      sweep(988, 988, 350, 0.7f, ph, true);
      silence(60);
      sweep(784, 784, 600, 0.7f, ph, true);
      break;
  }
}

static void audioTask(void*) {
  Sound s;
  for (;;) {
    if (xQueueReceive(g_queue, &s, portMAX_DELAY) != pdTRUE) continue;
    g_stop = false;
    if (!playWav(FILES[s])) synth(s);
    silence(30);
    i2s_zero_dma_buffer(PORT);
  }
}

bool audioBegin() {
  i2s_config_t cfg = {};
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
  cfg.sample_rate = SYNTH_RATE;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.dma_buf_count = 8;
  cfg.dma_buf_len = 256;
  cfg.tx_desc_auto_clear = true;
  if (i2s_driver_install(PORT, &cfg, 0, nullptr) != ESP_OK) return false;
  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = I2S_BCLK_PIN;
  pins.ws_io_num = I2S_LRC_PIN;
  pins.data_out_num = I2S_DOUT_PIN;
  pins.data_in_num = I2S_PIN_NO_CHANGE;
  if (i2s_set_pin(PORT, &pins) != ESP_OK) return false;
  i2s_zero_dma_buffer(PORT);
  g_queue = xQueueCreate(1, sizeof(Sound));
  xTaskCreatePinnedToCore(audioTask, "audio", 4096, nullptr, 3, nullptr, 0);
  g_ok = true;
  return true;
}

bool audioAvailable() { return g_ok; }

void audioPlay(Sound s) {
  if (!g_ok || s >= SND_COUNT) return;
  g_stop = true;  // прервать текущий звук
  xQueueOverwrite(g_queue, &s);
}

void audioStop() { g_stop = true; }

#else  // звук не собран

bool audioBegin() { return false; }
bool audioAvailable() { return false; }
void audioPlay(Sound) {}
void audioStop() {}

#endif
