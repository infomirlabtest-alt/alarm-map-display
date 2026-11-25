#include "settings.h"

#include <Preferences.h>

#include "config.h"
#include "power.h"

Settings settings;

void Settings::load() {
  Preferences p;
  p.begin("amap", true);
  token = p.getString("token", token);
  uaKey = p.getString("uakey", uaKey);
  alertSrc = p.getUChar("src", alertSrc);
  fallback = p.getBool("fb", fallback);
  slides = p.getUChar("slides", slides);
  const uint8_t slv = p.getUChar("slv", 0);
  if (slv < 1) slides |= SL_FEED;   // слайд появился в 1.2 — включить у старых настроек
  if (slv < 2) slides |= SL_POWER;  // появился в 1.3
  pwRegion = p.getUChar("pwreg", pwRegion);
  pwGroup = p.getString("pwgrp", pwGroup);
  pwView = p.getUChar("pwview", pwView);
  pwAddr = p.getString("pwaddr", pwAddr);
  anim = p.getBool("anim", anim);
  viewMode = p.getUChar("view", viewMode);
  locMode = p.getUChar("loc", locMode);
  manualUid = p.getUChar("uid", manualUid);
  lat = p.getFloat("lat", lat);
  lon = p.getFloat("lon", lon);
  brightness = p.getUChar("br", brightness);
  nightBrightness = p.getUChar("nbr", nightBrightness);
  nightFrom = p.getUChar("nfrom", nightFrom);
  nightTo = p.getUChar("nto", nightTo);
  slideSec = p.getUChar("slide", slideSec);
  buzzer = p.getBool("buzz", buzzer);
  volume = p.getUChar("vol", volume);
  demo = p.getBool("demo", demo);
  ignoreMask = p.getULong("ignore", ignoreMask);
  p.end();
  if (slideSec < 3) slideSec = 3;
  if (brightness < BRIGHT_MIN_DAY) brightness = BRIGHT_MIN_DAY;
  if (pwRegion >= PR_COUNT) pwRegion = PR_ODESA;
  if (powerGroupIndex(pwRegion, pwGroup) < 0) pwGroup = "";
  if (alertSrc >= SRC_COUNT) alertSrc = SRC_AUTO;
  if (!(slides & SL_ALL)) slides = SL_CLOCK;
}

void Settings::save() {
  Preferences p;
  p.begin("amap", false);
  p.putString("token", token);
  p.putString("uakey", uaKey);
  p.putUChar("src", alertSrc);
  p.putBool("fb", fallback);
  p.putUChar("slides", slides);
  p.putUChar("slv", 2);
  p.putUChar("pwreg", pwRegion);
  p.putString("pwgrp", pwGroup);
  p.putUChar("pwview", pwView);
  p.putString("pwaddr", pwAddr);
  p.putBool("anim", anim);
  p.putUChar("view", viewMode);
  p.putUChar("loc", locMode);
  p.putUChar("uid", manualUid);
  p.putFloat("lat", lat);
  p.putFloat("lon", lon);
  p.putUChar("br", brightness);
  p.putUChar("nbr", nightBrightness);
  p.putUChar("nfrom", nightFrom);
  p.putUChar("nto", nightTo);
  p.putUChar("slide", slideSec);
  p.putBool("buzz", buzzer);
  p.putUChar("vol", volume);
  p.putBool("demo", demo);
  p.putULong("ignore", ignoreMask);
  p.end();
}

void Settings::requestPortal() {
  Preferences p;
  p.begin("amap", false);
  p.putBool("portal", true);
  p.end();
}

bool Settings::takePortalRequest() {
  Preferences p;
  p.begin("amap", false);
  const bool v = p.getBool("portal", false);
  if (v) p.putBool("portal", false);
  p.end();
  return v;
}
