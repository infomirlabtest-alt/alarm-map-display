#!/usr/bin/env python3
"""
Генератор карт для прошивки «Карта тривог».

Берёт административные границы из OpenStreetMap (Overpass API):
  * admin_level=4 — области, АР Крым, Киев, Севастополь;
  * admin_level=6 — районы (реформа 2020 года);
  * admin_level=7 — территориальные громады.
Обрезает морские части границ по суше, проецирует в пиксели экрана,
упрощает, триангулирует и пишет компактные бинарные файлы:

  firmware/data/maps/ua.bin     — вся Украина по областям
  firmware/data/maps/o<UID>.bin — область по районам и громадам

UID — идентификаторы alerts.in.ua (3..31).

Использование:
  pip install -r tools/requirements.txt
  python tools/build_map.py                  # всё
  python tools/build_map.py --oblasts 22 14  # только выбранные области
  python tools/build_map.py --no-hromadas    # без громад (меньше файлы)
  python tools/build_map.py --preview        # плюс PNG-превью в tools/preview/

Данные © участники OpenStreetMap, ODbL. Скачанные ответы кэшируются в tools/cache/.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import struct
import sys
import time
import urllib.parse
import urllib.request
from pathlib import Path

import mapbox_earcut as earcut
import numpy as np
from shapely import make_valid
from shapely.geometry import LineString, MultiPolygon, Polygon, shape
from shapely.ops import linemerge, polylabel, polygonize, transform, unary_union

ROOT = Path(__file__).resolve().parent
CACHE = ROOT / "cache"
OUT = ROOT.parent / "firmware" / "data" / "maps"
PREVIEW = ROOT / "preview"

# Область карты на экране 800x480: слева 640x440 под картой, справа 160 px панель.
BOX_W, BOX_H, MARGIN = 640, 440, 8

OVERPASS = [
    "https://overpass-api.de/api/interpreter",
    "https://overpass.kumi.systems/api/interpreter",
    "https://overpass.private.coffee/api/interpreter",
]
LAND_URL = ("https://github.com/wmgeolab/geoBoundaries/raw/9469f09/releaseData/"
            "gbOpen/UKR/ADM0/geoBoundaries-UKR-ADM0.geojson")

# UID alerts.in.ua -> варианты name:uk в OSM
OBLASTS: dict[int, list[str]] = {
    3: ["Хмельницька область"], 4: ["Вінницька область"], 5: ["Рівненська область"],
    8: ["Волинська область"], 9: ["Дніпропетровська область"], 10: ["Житомирська область"],
    11: ["Закарпатська область"], 12: ["Запорізька область"], 13: ["Івано-Франківська область"],
    14: ["Київська область"], 15: ["Кіровоградська область"], 16: ["Луганська область"],
    17: ["Миколаївська область"], 18: ["Одеська область"], 19: ["Полтавська область"],
    20: ["Сумська область"], 21: ["Тернопільська область"], 22: ["Харківська область"],
    23: ["Херсонська область"], 24: ["Черкаська область"], 25: ["Чернігівська область"],
    26: ["Чернівецька область"], 27: ["Львівська область"], 28: ["Донецька область"],
    29: ["Автономна Республіка Крим"], 30: ["Севастополь", "м. Севастополь"],
    31: ["Київ", "м. Київ"],
}
SHORT = {29: "Крим", 30: "Севастополь", 31: "Київ"}
CITY_UIDS = (31, 30)          # рисуются поверх областей
NO_DETAIL = (29, 30, 31)      # для них отдельная карта не строится (Киев входит в o14)

L_OBLAST, L_RAION, L_HROMADA = 0, 1, 2


# ----------------------------------------------------------------------------- загрузка
def http_get(url: str, data: bytes | None = None, timeout: int = 400) -> bytes:
    req = urllib.request.Request(url, data=data, headers={"User-Agent": "alarm-map-builder/1.0"})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


def overpass(query: str, nonempty: bool = False) -> dict:
    CACHE.mkdir(exist_ok=True)
    key = hashlib.sha1(query.encode()).hexdigest()[:16]
    f = CACHE / f"op_{key}.json"
    if f.exists():
        return json.loads(f.read_text(encoding="utf-8"))
    body = urllib.parse.urlencode({"data": query}).encode()
    last = None
    for attempt in range(12):
        url = OVERPASS[attempt % len(OVERPASS)]
        try:
            print(f"    Overpass: {url} (спроба {attempt + 1})", flush=True)
            raw = http_get(url, body)
            js = json.loads(raw)
            if nonempty and not js.get("elements"):
                # Зеркала с устаревшей/неполной базой иногда отвечают пустым списком
                raise ValueError("порожня відповідь " + js.get("remark", "")[:120])
            f.write_text(json.dumps(js), encoding="utf-8")
            return js
        except Exception as e:  # noqa: BLE001
            last = e
            pause = min(20 * (attempt + 1), 120)
            print(f"    помилка: {e}; чекаю {pause} с", flush=True)
            time.sleep(pause)
    raise RuntimeError(f"Overpass недоступний: {last}")


def load_land():
    CACHE.mkdir(exist_ok=True)
    f = CACHE / "ukr_adm0.geojson"
    if not f.exists():
        print("  Завантажую контур суші (geoBoundaries ADM0)...")
        try:
            f.write_bytes(http_get(LAND_URL, timeout=120))
        except Exception as e:  # noqa: BLE001
            print(f"  ! не вдалося ({e}) — морські межі не обрізатимуться")
            return None
    gj = json.loads(f.read_text(encoding="utf-8"))
    geoms = [shape(ft["geometry"]) for ft in gj["features"]]
    return make_valid(unary_union(geoms)).buffer(0.003)


def rel_to_geom(rel: dict):
    outer, inner = [], []
    for m in rel.get("members", []):
        if m.get("type") != "way" or not m.get("geometry"):
            continue
        pts = [(p["lon"], p["lat"]) for p in m["geometry"] if p]
        if len(pts) < 2:
            continue
        (inner if m.get("role") == "inner" else outer).append(LineString(pts))

    def build(lines):
        if not lines:
            return None
        polys = list(polygonize(linemerge(lines)))
        return unary_union(polys) if polys else None

    o = build(outer)
    if o is None or o.is_empty:
        return None
    i = build(inner)
    g = o.difference(i) if i is not None else o
    g = make_valid(g)
    return g if not g.is_empty else None


def name_uk(tags: dict) -> str:
    return (tags.get("name:uk") or tags.get("name") or "").strip()


def admin_rels(level: int, area: str | None = None, bbox: tuple | None = None) -> list[dict]:
    """area — Overpass-область (для всієї країни), bbox — (lon0, lat0, lon1, lat1) для області.
    Запит по bbox не залежить від бази областей сервера, зайве відсікається геометрією."""
    sel = '["boundary"="administrative"]["admin_level"="%d"]' % level
    if bbox is not None:
        w, s_, e, n = bbox
        q = f"[out:json][timeout:300];rel{sel}({s_:.4f},{w:.4f},{n:.4f},{e:.4f});out geom;"
    else:
        q = f"[out:json][timeout:300];{area}->.a;rel(area.a){sel};out geom;"
    return [e for e in overpass(q, nonempty=True)["elements"] if e["type"] == "relation"]


# ----------------------------------------------------------------------------- геометрия
def polys_of(g):
    if isinstance(g, Polygon):
        return [g]
    if isinstance(g, MultiPolygon):
        return list(g.geoms)
    if hasattr(g, "geoms"):
        out = []
        for x in g.geoms:
            out += polys_of(x)
        return out
    return []


class Projection:
    def __init__(self, bounds, w=BOX_W, h=BOX_H, margin=MARGIN):
        lon0, lat0, lon1, lat1 = bounds
        c = math.cos(math.radians((lat0 + lat1) / 2))
        s = min((w - 2 * margin) / ((lon1 - lon0) * c), (h - 2 * margin) / (lat1 - lat0))
        self.lon_min, self.lat_max = lon0, lat1
        self.kx, self.ky = s * c, s
        self.off_x = (w - (lon1 - lon0) * self.kx) / 2
        self.off_y = (h - (lat1 - lat0) * self.ky) / 2

    def __call__(self, x, y, z=None):
        x = np.asarray(x)
        y = np.asarray(y)
        return (self.off_x + (x - self.lon_min) * self.kx,
                self.off_y + (self.lat_max - y) * self.ky)


def short_name(name: str, layer: int, uid: int) -> str:
    if layer == L_OBLAST:
        return SHORT.get(uid, name.replace(" область", ""))
    for w in (" район", " міська", " селищна", " сільська", " територіальна", " громада"):
        name = name.split(w)[0]
    return name


class Region:
    def __init__(self, layer, uid, name, geom_px, parent=-1):
        self.layer, self.uid, self.name, self.parent = layer, uid, name, parent
        self.short = short_name(name, layer, uid)
        self.tris: list[tuple] = []
        self.rings: list[list[tuple[int, int]]] = []
        self.label = (0, 0)
        self._build(geom_px)

    def _build(self, g, tol=0.55):
        g = make_valid(g.simplify(tol, preserve_topology=True))
        parts = [p for p in polys_of(g) if p.area >= 1.5]
        if not parts:
            return
        biggest = max(parts, key=lambda p: p.area)
        try:
            lp = polylabel(biggest, tolerance=1.0)
        except Exception:  # noqa: BLE001
            lp = biggest.representative_point()
        self.label = (int(round(lp.x)), int(round(lp.y)))
        for p in parts:
            rings = [list(p.exterior.coords)[:-1]] + [list(r.coords)[:-1] for r in p.interiors]
            rings = [r for r in rings if len(r) >= 3]
            if not rings:
                continue
            verts = np.array([pt for r in rings for pt in r], dtype=np.float32)
            ends = np.cumsum([len(r) for r in rings]).astype(np.uint32)
            idx = earcut.triangulate_float32(verts, ends)
            for k in range(0, len(idx), 3):
                a, b, c = (verts[idx[k]], verts[idx[k + 1]], verts[idx[k + 2]])
                t = tuple(int(round(v)) for v in (*a, *b, *c))
                if (t[2] - t[0]) * (t[5] - t[1]) - (t[3] - t[1]) * (t[4] - t[0]) != 0:
                    self.tris.append(t)
            for r in rings:
                ir = []
                for x, y in r:
                    q = (int(round(x)), int(round(y)))
                    if not ir or ir[-1] != q:
                        ir.append(q)
                if len(ir) >= 3:
                    self.rings.append(ir)


def write_map(path: Path, proj: Projection, regions: list[Region]):
    b = bytearray()
    b += b"AMP1" + struct.pack("<HH", BOX_W, BOX_H)
    b += struct.pack("<ffffff", proj.lon_min, proj.lat_max, proj.kx, proj.ky, proj.off_x, proj.off_y)
    b += struct.pack("<H", len(regions))
    for r in regions:
        b += struct.pack("<BBhhh", r.layer, r.uid, r.parent, *r.label)
        for s in (r.name, r.short):
            e = s.encode("utf-8")[:255]
            b += struct.pack("<B", len(e)) + e
        if len(b) % 2:
            b += b"\0"
        b += struct.pack("<H", len(r.tris))
        for t in r.tris:
            b += struct.pack("<6h", *t)
        b += struct.pack("<H", len(r.rings))
        for ring in r.rings:
            b += struct.pack("<H", len(ring))
            for x, y in ring:
                b += struct.pack("<hh", x, y)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(bytes(b))
    print(f"  -> {path.relative_to(ROOT.parent)}  {len(b) / 1024:.0f} KB, регіонів: {len(regions)}")


def preview(path: Path, regions: list[Region]):
    try:
        from PIL import Image, ImageDraw, ImageFont
    except ImportError:
        return
    font = None
    for f in ("C:/Windows/Fonts/segoeui.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"):
        if Path(f).exists():
            font = ImageFont.truetype(f, 12)
            break
    img = Image.new("RGB", (BOX_W, BOX_H), (11, 15, 20))
    d = ImageDraw.Draw(img)
    pal = {L_OBLAST: (40, 80, 60), L_RAION: (40, 70, 90), L_HROMADA: (60, 60, 80)}
    for r in regions:
        for t in r.tris:
            d.polygon([(t[0], t[1]), (t[2], t[3]), (t[4], t[5])], fill=pal[r.layer])
    for r in regions:
        col = (150, 150, 150) if r.layer != L_HROMADA else (90, 90, 110)
        for ring in r.rings:
            d.line(ring + [ring[0]], fill=col, width=1)
    for r in regions:
        if r.layer != L_HROMADA:
            d.text(r.label, r.short, fill=(230, 230, 230), anchor="mm", font=font)
    PREVIEW.mkdir(exist_ok=True)
    img.save(PREVIEW / (path.stem + ".png"))


# ----------------------------------------------------------------------------- main
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--oblasts", nargs="*", type=int, help="UID областей для детальних карт")
    ap.add_argument("--no-hromadas", action="store_true", help="не додавати громади")
    ap.add_argument("--preview", action="store_true", help="зберегти PNG-превʼю")
    a = ap.parse_args()

    land = load_land()

    print("[1/3] Області (admin_level=4)...")
    ua_area = 'area["ISO3166-1"="UA"]["admin_level"="2"]'
    oblast_geo: dict[int, object] = {}
    oblast_rel: dict[int, int] = {}
    lookup = {n: uid for uid, names in OBLASTS.items() for n in names}
    for rel in admin_rels(4, ua_area):
        uid = lookup.get(name_uk(rel.get("tags", {})))
        if uid is None or uid in oblast_geo:
            continue
        g = rel_to_geom(rel)
        if g is None:
            continue
        if land is not None:
            g = make_valid(g.intersection(land))
        oblast_geo[uid], oblast_rel[uid] = g, rel["id"]
    missing = sorted(set(OBLASTS) - set(oblast_geo))
    if missing:
        print(f"  ! не знайдено в OSM: {missing}")

    allg = unary_union(list(oblast_geo.values()))
    proj = Projection(allg.bounds)
    order = sorted(oblast_geo, key=lambda u: (u in CITY_UIDS, u))
    regions = []
    for uid in order:
        name = OBLASTS[uid][0] if uid not in CITY_UIDS else "м. " + OBLASTS[uid][0]
        regions.append(Region(L_OBLAST, uid, name, transform(proj, oblast_geo[uid])))
    write_map(OUT / "ua.bin", proj, regions)
    if a.preview:
        preview(OUT / "ua.bin", regions)

    targets = a.oblasts or [u for u in sorted(oblast_geo) if u not in NO_DETAIL]
    print(f"[2/3] Райони і громади для {len(targets)} областей...")
    failed: list[int] = []
    for uid in targets:
        if uid not in oblast_geo or uid in NO_DETAIL:
            print(f"  пропускаю {uid}")
            continue
        og = oblast_geo[uid]
        bbox = og.buffer(0.02).bounds
        print(f"  {OBLASTS[uid][0]} (uid {uid})")

        def collect(level):
            out, seen = [], set()
            for rel in admin_rels(level, bbox=bbox):
                nm = name_uk(rel.get("tags", {}))
                if not nm or nm in seen:
                    continue
                g = rel_to_geom(rel)
                if g is None:
                    continue
                if not og.contains(g.representative_point()):
                    continue  # сусіди, що торкаються межі
                g = make_valid(g.intersection(og))
                if g.is_empty:
                    continue
                seen.add(nm)
                out.append((nm, g))
            return sorted(out, key=lambda x: x[0])

        try:
            raions = collect(6)
            hromadas = [] if a.no_hromadas else collect(7)
        except RuntimeError as e:
            print(f"    ! пропускаю: {e}")
            failed.append(uid)
            continue
        bounds_geo = og
        extra = []
        if uid == 14 and 31 in oblast_geo:          # Київ всередині Київщини
            extra.append(("м. Київ", oblast_geo[31]))
            bounds_geo = unary_union([og, oblast_geo[31]])
        p = Projection(bounds_geo.bounds)
        regs: list[Region] = []
        for nm, g in raions:
            regs.append(Region(L_RAION, uid, nm, transform(p, g)))
        raion_geo = [g for _, g in raions]
        for nm, g in hromadas:
            rp = g.representative_point()
            parent = next((i for i, rg in enumerate(raion_geo) if rg.contains(rp)), -1)
            regs.append(Region(L_HROMADA, uid, nm, transform(p, g), parent))
        for nm, g in extra:
            regs.append(Region(L_OBLAST, 31, nm, transform(p, g)))
        print(f"    районів: {len(raions)}, громад: {len(hromadas)}")
        write_map(OUT / f"o{uid}.bin", p, regs)
        if a.preview:
            preview(OUT / f"o{uid}.bin", regs)

    if failed:
        print(f"[3/3] Не вдалося завантажити: {failed}. Повторіть пізніше: "
              f"python tools/build_map.py --oblasts {' '.join(map(str, failed))}")
        return 1
    print("[3/3] Готово. Залийте файлову систему: pio run -t uploadfs")


if __name__ == "__main__":
    sys.exit(main())
