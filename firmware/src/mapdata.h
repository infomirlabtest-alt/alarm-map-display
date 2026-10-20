#pragma once
#include <Arduino.h>

#include <vector>

#include "lgfx_board.h"

enum Layer : uint8_t { L_OBLAST = 0, L_RAION = 1, L_HROMADA = 2 };

struct MapRegion {
  uint8_t layer = 0;
  uint8_t uid = 0;       // UID области alerts.in.ua
  int16_t parent = -1;   // для громады — индекс района
  int16_t lx = 0, ly = 0;  // точка для подписи
  int16_t minX = 0, minY = 0, maxX = 0, maxY = 0;
  String name, shortName, key;
  uint16_t triCount = 0;
  const int16_t* tris = nullptr;  // triCount * 6
  std::vector<const int16_t*> rings;
  std::vector<uint16_t> ringLen;
};

// Карта, сгенерированная tools/build_map.py. Координаты — пиксели внутри окна карты 640x440.
class MapData {
 public:
  ~MapData() { unload(); }
  bool load(const char* path);
  void unload();
  bool ok() const { return _buf != nullptr; }
  const String& path() const { return _path; }
  size_t size() const { return _regions.size(); }
  const MapRegion& operator[](size_t i) const { return _regions[i]; }

  int findUid(uint8_t uid, uint8_t layer) const;
  void geoToPx(float lat, float lon, float& x, float& y) const;
  void pxToGeo(float x, float y, float& lat, float& lon) const;
  int hitTest(float x, float y, int layer) const;  // -1 если мимо

  void fill(LGFX_Sprite& c, size_t i, uint16_t color, int ox, int oy) const;
  void outline(LGFX_Sprite& c, size_t i, uint16_t color, int ox, int oy, float width = 0) const;

 private:
  uint8_t* _buf = nullptr;
  size_t _len = 0;
  String _path;
  float _lonMin = 0, _latMax = 0, _kx = 1, _ky = 1, _offX = 0, _offY = 0;
  std::vector<MapRegion> _regions;
};
