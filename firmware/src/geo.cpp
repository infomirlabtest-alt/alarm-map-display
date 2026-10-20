#include "geo.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include <algorithm>
#include <vector>

#include "config.h"

bool geoLocateWifi(float& lat, float& lon, float& accuracy) {
  const int n = WiFi.scanNetworks(false, true);
  if (n < 2) {
    WiFi.scanDelete();
    return false;
  }
  std::vector<int> idx;
  for (int i = 0; i < n; ++i) {
    // Владельцы, добавившие _nomap к имени сети, просят не использовать её для геолокации
    if (WiFi.SSID(i).endsWith("_nomap")) continue;
    idx.push_back(i);
  }
  std::sort(idx.begin(), idx.end(), [](int a, int b) { return WiFi.RSSI(a) > WiFi.RSSI(b); });
  if (idx.size() > 20) idx.resize(20);

  JsonDocument req;
  req["considerIp"] = false;
  JsonArray aps = req["wifiAccessPoints"].to<JsonArray>();
  for (int i : idx) {
    JsonObject o = aps.add<JsonObject>();
    o["macAddress"] = WiFi.BSSIDstr(i);
    o["signalStrength"] = WiFi.RSSI(i);
    o["channel"] = WiFi.channel(i);
  }
  WiFi.scanDelete();
  if (aps.size() < 2) return false;
  String body;
  serializeJson(req, body);

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(15000);
  if (!http.begin(client, "https://api.beacondb.net/v1/geolocate")) return false;
  http.addHeader("Content-Type", "application/json");
  http.setUserAgent("AlarmMapDisplay/" FW_VERSION);
  const int code = http.POST(body);
  if (code != 200) {
    log_w("beacondb: %d", code);
    http.end();
    return false;
  }
  JsonDocument res;
  const DeserializationError err = deserializeJson(res, http.getString());
  http.end();
  if (err) return false;
  lat = res["location"]["lat"] | NAN;
  lon = res["location"]["lng"] | NAN;
  accuracy = res["accuracy"] | 1e6f;
  return !isnan(lat) && !isnan(lon) && accuracy < 30000;
}

bool geoLocateIp(float& lat, float& lon, String& city) {
  WiFiClient client;
  HTTPClient http;
  http.setTimeout(10000);
  if (!http.begin(client, "http://ip-api.com/json/?fields=status,lat,lon,city")) return false;
  const int code = http.GET();
  if (code != 200) {
    http.end();
    return false;
  }
  JsonDocument res;
  const DeserializationError err = deserializeJson(res, http.getString());
  http.end();
  if (err || strcmp(res["status"] | "", "success") != 0) return false;
  lat = res["lat"] | NAN;
  lon = res["lon"] | NAN;
  city = res["city"] | "";
  return !isnan(lat) && !isnan(lon);
}
