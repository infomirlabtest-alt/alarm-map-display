#include "mapdata.h"

#include <LittleFS.h>

#include <string>

#include "names.h"

template <typename T>
static T rd(const uint8_t* p) {
  T v;
  memcpy(&v, p, sizeof v);
  return v;
}

bool MapData::load(const char* path) {
  unload();
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  _len = f.size();
  _buf = (uint8_t*)ps_malloc(_len);
  if (!_buf || f.read(_buf, _len) != _len) {
    f.close();
    unload();
    return false;
  }
  f.close();

  size_t p = 0;
  auto need = [&](size_t n) { return p + n <= _len; };
  if (!need(34) || memcmp(_buf, "AMP1", 4) != 0) {
    unload();
    return false;
  }
  p = 4;
  p += 4;  // boxW, boxH (не используются: окно фиксировано)
  _lonMin = rd<float>(_buf + p);
  _latMax = rd<float>(_buf + p + 4);
  _kx = rd<float>(_buf + p + 8);
  _ky = rd<float>(_buf + p + 12);
  _offX = rd<float>(_buf + p + 16);
  _offY = rd<float>(_buf + p + 20);
  p += 24;
  const uint16_t count = rd<uint16_t>(_buf + p);
  p += 2;
  _regions.reserve(count);

  for (uint16_t i = 0; i < count; ++i) {
    MapRegion r;
    if (!need(10)) goto bad;
    r.layer = _buf[p];
    r.uid = _buf[p + 1];
    r.parent = rd<int16_t>(_buf + p + 2);
    r.lx = rd<int16_t>(_buf + p + 4);
    r.ly = rd<int16_t>(_buf + p + 6);
    p += 8;
    for (int s = 0; s < 2; ++s) {
      const uint8_t n = _buf[p++];
      if (!need(n)) goto bad;
      std::string str((const char*)_buf + p, n);
      (s == 0 ? r.name : r.shortName) = String(str.c_str());
      p += n;
    }
    if (p & 1) ++p;
    if (!need(2)) goto bad;
    r.triCount = rd<uint16_t>(_buf + p);
    p += 2;
    if (!need((size_t)r.triCount * 12)) goto bad;
    r.tris = (const int16_t*)(_buf + p);
    p += (size_t)r.triCount * 12;
    if (!need(2)) goto bad;
    {
      const uint16_t rc = rd<uint16_t>(_buf + p);
      p += 2;
      r.minX = r.minY = INT16_MAX;
      r.maxX = r.maxY = INT16_MIN;
      for (uint16_t k = 0; k < rc; ++k) {
        if (!need(2)) goto bad;
        const uint16_t n = rd<uint16_t>(_buf + p);
        p += 2;
        if (!need((size_t)n * 4)) goto bad;
        const int16_t* pts = (const int16_t*)(_buf + p);
        for (uint16_t j = 0; j < n; ++j) {
          r.minX = min(r.minX, pts[j * 2]);
          r.maxX = max(r.maxX, pts[j * 2]);
          r.minY = min(r.minY, pts[j * 2 + 1]);
          r.maxY = max(r.maxY, pts[j * 2 + 1]);
        }
        r.rings.push_back(pts);
        r.ringLen.push_back(n);
        p += (size_t)n * 4;
      }
    }
    r.key = nameKey(r.name);
    _regions.push_back(std::move(r));
  }
  _path = path;
  return true;

bad:
  log_e("map %s corrupted at %u", path, (unsigned)p);
  unload();
  return false;
}

void MapData::unload() {
  _regions.clear();
  _regions.shrink_to_fit();
  free(_buf);
  _buf = nullptr;
  _len = 0;
  _path = "";
}

int MapData::findUid(uint8_t uid, uint8_t layer) const {
  for (size_t i = 0; i < _regions.size(); ++i)
    if (_regions[i].uid == uid && _regions[i].layer == layer) return (int)i;
  return -1;
}

void MapData::geoToPx(float lat, float lon, float& x, float& y) const {
  x = _offX + (lon - _lonMin) * _kx;
  y = _offY + (_latMax - lat) * _ky;
}

void MapData::pxToGeo(float x, float y, float& lat, float& lon) const {
  lon = _lonMin + (x - _offX) / _kx;
  lat = _latMax - (y - _offY) / _ky;
}

static inline float edge(float ax, float ay, float bx, float by, float px, float py) {
  return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}

int MapData::hitTest(float x, float y, int layer) const {
  int found = -1;  // последний совпавший — он нарисован поверх (например, Киев над Киевщиной)
  for (size_t i = 0; i < _regions.size(); ++i) {
    const MapRegion& r = _regions[i];
    if (layer >= 0 && r.layer != layer) continue;
    if (x < r.minX - 1 || x > r.maxX + 1 || y < r.minY - 1 || y > r.maxY + 1) continue;
    const int16_t* t = r.tris;
    for (uint16_t k = 0; k < r.triCount; ++k, t += 6) {
      const float d1 = edge(t[0], t[1], t[2], t[3], x, y);
      const float d2 = edge(t[2], t[3], t[4], t[5], x, y);
      const float d3 = edge(t[4], t[5], t[0], t[1], x, y);
      const bool neg = d1 < 0 || d2 < 0 || d3 < 0;
      const bool pos = d1 > 0 || d2 > 0 || d3 > 0;
      if (!(neg && pos)) {
        found = (int)i;
        break;
      }
    }
  }
  return found;
}

void MapData::fill(LGFX_Sprite& c, size_t i, uint16_t color, int ox, int oy) const {
  const MapRegion& r = _regions[i];
  const int16_t* t = r.tris;
  for (uint16_t k = 0; k < r.triCount; ++k, t += 6)
    c.fillTriangle(t[0] + ox, t[1] + oy, t[2] + ox, t[3] + oy, t[4] + ox, t[5] + oy, color);
}

void MapData::outline(LGFX_Sprite& c, size_t i, uint16_t color, int ox, int oy, float width) const {
  const MapRegion& r = _regions[i];
  for (size_t k = 0; k < r.rings.size(); ++k) {
    const int16_t* p = r.rings[k];
    const uint16_t n = r.ringLen[k];
    for (uint16_t j = 0; j < n; ++j) {
      const uint16_t q = (j + 1) % n;
      const int x0 = p[j * 2] + ox, y0 = p[j * 2 + 1] + oy;
      const int x1 = p[q * 2] + ox, y1 = p[q * 2 + 1] + oy;
      if (width > 0) c.drawWideLine(x0, y0, x1, y1, width, color);
      else c.drawLine(x0, y0, x1, y1, color);
    }
  }
}
