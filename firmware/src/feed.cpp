#include "feed.h"

#include <HTTPClient.h>
#include <algorithm>
#include <WiFiClientSecure.h>

#include "alerts.h"
#include "timeutil.h"

static constexpr size_t PAGE_MAX = 260 * 1024;

String utf8Lower(const String& s) {
  String o;
  o.reserve(s.length());
  const uint8_t* p = (const uint8_t*)s.c_str();
  for (size_t i = 0; i < s.length(); ++i) {
    uint8_t c = p[i];
    if (c < 0x80) {
      o += (char)tolower(c);
      continue;
    }
    if ((c == 0xD0 || c == 0xD1 || c == 0xD2) && i + 1 < s.length()) {
      uint16_t cp = ((c & 0x1F) << 6) | (p[i + 1] & 0x3F);
      ++i;
      if (cp >= 0x410 && cp <= 0x42F) cp += 0x20;       // А..Я
      else if (cp >= 0x400 && cp <= 0x40F) cp += 0x50;  // Ѐ..Џ (Є, І, Ї)
      else if (cp == 0x490) cp = 0x491;                 // Ґ
      o += (char)(0xC0 | (cp >> 6));
      o += (char)(0x80 | (cp & 0x3F));
      continue;
    }
    o += (char)c;
  }
  return o;
}

// Символы, которые есть в шрифтах устройства: ASCII, кириллица и немного типографики
static bool supported(uint32_t cp) {
  if (cp >= 0x20 && cp < 0x7F) return true;
  if (cp >= 0x400 && cp <= 0x4FF) return true;
  switch (cp) {
    case 0xB0: case 0xAB: case 0xBB: case 0x2014: case 0x2013: case 0x2026:
    case 0x2116: case 0x2019: case 0x2BC: case 0xB7: case 0x2022: case 0x2212:
      return true;
  }
  return false;
}

static void putCp(String& o, uint32_t cp) {
  if (cp == 0xA0) cp = ' ';
  if (!supported(cp)) return;
  if (cp < 0x80) {
    if (cp == ' ' && (o.isEmpty() || o[o.length() - 1] == ' ')) return;
    o += (char)cp;
  } else if (cp < 0x800) {
    o += (char)(0xC0 | (cp >> 6));
    o += (char)(0x80 | (cp & 0x3F));
  } else {
    o += (char)(0xE0 | (cp >> 12));
    o += (char)(0x80 | ((cp >> 6) & 0x3F));
    o += (char)(0x80 | (cp & 0x3F));
  }
}

// HTML фрагмент сообщения → чистый текст
static String cleanHtml(const char* s, const char* e) {
  String o;
  o.reserve(e - s);
  while (s < e) {
    const uint8_t c = *s;
    if (c == '<') {
      if (!strncmp(s, "<br", 3)) putCp(o, ' ');
      const char* q = (const char*)memchr(s, '>', e - s);
      s = q ? q + 1 : e;
      continue;
    }
    if (c == '&') {
      const char* q = (const char*)memchr(s, ';', min<ptrdiff_t>(e - s, 10));
      if (q) {
        uint32_t cp = 0;
        if (s[1] == '#') cp = s[2] == 'x' ? strtoul(s + 3, nullptr, 16) : strtoul(s + 2, nullptr, 10);
        else if (!strncmp(s, "&amp;", 5)) cp = '&';
        else if (!strncmp(s, "&quot;", 6)) cp = '"';
        else if (!strncmp(s, "&lt;", 4)) cp = '<';
        else if (!strncmp(s, "&gt;", 4)) cp = '>';
        else if (!strncmp(s, "&nbsp;", 6)) cp = ' ';
        if (cp) putCp(o, cp);
        s = q + 1;
        continue;
      }
    }
    uint32_t cp;
    int n;
    if (c < 0x80) cp = c, n = 1;
    else if ((c & 0xE0) == 0xC0) cp = c & 0x1F, n = 2;
    else if ((c & 0xF0) == 0xE0) cp = c & 0x0F, n = 3;
    else cp = c & 0x07, n = 4;
    for (int i = 1; i < n && s + i < e; ++i) cp = (cp << 6) | (s[i] & 0x3F);
    if (cp == '\n' || cp == '\t') cp = ' ';
    putCp(o, cp);
    s += n;
  }
  o.trim();
  return o;
}

static uint16_t kindsOf(const String& text) {
  const String t = utf8Lower(text);
  uint16_t k = 0;
  auto has = [&](const char* w) { return t.indexOf(w) >= 0; };
  if (has("балістичн")) k |= K_BALLISTIC;
  if (has("крилат")) k |= K_CRUISE;
  if (has("бомб") || has("каб")) k |= K_KAB;
  if (has("бпла") || has("шахед") || has("дрон")) k |= K_DRONE;
  if (has("ракет") && !(k & (K_BALLISTIC | K_CRUISE))) k |= K_MISSILE;
  if (has("міг-31") || has("міг31")) k |= K_MIG31;
  else if (has("авіаці") || has("літак")) k |= (k & K_KAB) ? 0 : K_TACAVIA;
  return k;
}

bool fetchFeed(Feed& out) {
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(15000);
  if (!http.begin(client, "https://t.me/s/kpszsu")) return false;
  http.setUserAgent("Mozilla/5.0 (AlarmMapDisplay/" FW_VERSION ")");
  const int code = http.GET();
  if (code != 200) {
    log_w("feed: %d", code);
    http.end();
    return false;
  }
  char* buf = (char*)heap_caps_malloc(PAGE_MAX + 1, MALLOC_CAP_SPIRAM);
  if (!buf) {
    http.end();
    return false;
  }
  size_t len = 0;
  WiFiClient* st = http.getStreamPtr();
  uint32_t last = millis();
  while (len < PAGE_MAX && millis() - last < 8000) {
    const int a = st->available();
    if (a > 0) {
      len += st->readBytes(buf + len, min<size_t>(a, PAGE_MAX - len));
      last = millis();
    } else if (!st->connected()) {
      break;
    } else {
      delay(5);
    }
  }
  http.end();
  buf[len] = 0;

  Feed f;
  static const char MARK[] = "class=\"tgme_widget_message_text js-message_text\"";
  const char* p = buf;
  while ((p = strstr(p, MARK))) {
    const char* s = strchr(p, '>');
    if (!s) break;
    ++s;
    const char* e = strstr(s, "</div>");
    if (!e) break;
    FeedMsg m;
    m.text = cleanHtml(s, e);
    const char* tm = strstr(e, "<time datetime=\"");
    const char* nextMsg = strstr(e, MARK);
    if (tm && (!nextMsg || tm < nextMsg)) m.t = parseIsoUtc(tm + 16);  // "2026-11-19T14:00:22+00:00"
    p = e;
    if (m.text.isEmpty()) continue;
    m.kinds = kindsOf(m.text);
    f.msgs.push_back(std::move(m));
  }
  heap_caps_free(buf);
  if (f.msgs.empty()) return false;
  std::reverse(f.msgs.begin(), f.msgs.end());  // на странице старые сверху
  f.ok = true;
  f.updated = time(nullptr);
  out = std::move(f);
  return true;
}
