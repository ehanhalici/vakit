#!/usr/bin/env python3
"""data/map.bin ve data/elevation.bin üretir.

  * map.bin: ülke ve göl sınırları, Natural Earth 1:50m (kamu malı), ülke adları Türkçe
  * elevation.bin: 10' aralıklı rakım ve deniz derinliği, NOAA ETOPO1 (kamu malı).
    Kuzeyden güneye 1081 satır, 180 batıdan doğuya 2160 sütun, int16, metre.

map.bin, küçük uçlu: u16 ülke sayısı; her ülke için iki harf kod, u8 uzunluk, ad.
Sonra u32 halka sayısı; her halka için u16 ülke (65535: göl), u32 nokta sayısı ve
noktalar (float32 boylam, enlem). Bir ülkenin delikleri de halka olarak yazılır.
"""
import array
import json
import struct
import sys

from fetch_diyanet import ROOT, get

CACHE = ROOT / ".cache/map"
NATURAL_EARTH = "https://raw.githubusercontent.com/nvkelso/natural-earth-vector/master/geojson/"
# ETOPO1, 5' adımla: 2161 enlem (güneyden), 4321 boylam
ETOPO = ("https://coastwatch.pfeg.noaa.gov/erddap/griddap/etopo180.nc?"
         "altitude%5B0:5:10800%5D%5B0:5:21600%5D")
ROWS, COLUMNS = 2161, 4321
LAKE = 0xFFFF


def cached(name, url):
    path = CACHE / name
    if not path.exists():
        CACHE.mkdir(parents=True, exist_ok=True)
        path.write_bytes(get(url))
    return path.read_bytes()


def rings_of(feature):
    geometry = feature["geometry"]
    polygons = geometry["coordinates"]
    if geometry["type"] == "Polygon":
        polygons = [polygons]
    return [ring for polygon in polygons for ring in polygon]


def build_map():
    countries = json.loads(cached("countries.geojson", NATURAL_EARTH + "ne_50m_admin_0_countries.geojson"))
    lakes = json.loads(cached("lakes.geojson", NATURAL_EARTH + "ne_50m_lakes.geojson"))
    # Uluslararası kodu olmayan bölgeler
    codes = {"N. Cyprus": "XC", "Somaliland": "SO", "Siachen Glacier": "IN"}
    table, rings = [], []
    for feature in countries["features"]:
        p = feature["properties"]
        code = p["ISO_A2_EH"] if p["ISO_A2_EH"] != "-99" else codes[p["NAME"]]
        rings += [(len(table), ring) for ring in rings_of(feature)]
        table.append((code, p["NAME_TR"] or p["NAME"]))
    for feature in lakes["features"]:
        rings += [(LAKE, ring) for ring in rings_of(feature)]
    with open(ROOT / "data/map.bin", "wb") as out:
        out.write(struct.pack("<H", len(table)))
        for code, name in table:
            encoded = name.encode()
            out.write(code.encode() + struct.pack("<B", len(encoded)) + encoded)
        out.write(struct.pack("<I", len(rings)))
        for country, ring in rings:
            out.write(struct.pack("<HI", country, len(ring)))
            out.write(struct.pack(f"<{2 * len(ring)}f", *(v for point in ring for v in point[:2])))
    print(f"{len(table)} ülke, {len(rings)} halka, {sum(len(r) for _, r in rings)} nokta")


def build_elevation():
    raw = cached("etopo5.nc", ETOPO)
    size = ROWS * COLUMNS * 2
    padding = -size % 4  # NetCDF-3 değişkenleri 4 bayta tamamlar; rakım son değişkendir
    grid = array.array("h", raw[len(raw) - size - padding:len(raw) - padding])
    if sys.byteorder == "little":
        grid.byteswap()
    out = array.array("h")
    width = COLUMNS - 1
    for row in range(ROWS - 1, -1, -2):  # 10' düğümü çevresinde 1-2-1 ağırlıklı ortalama
        lines = [(max(row - 1, 0) * COLUMNS, 1), (row * COLUMNS, 2), (min(row + 1, ROWS - 1) * COLUMNS, 1)]
        for column in range(0, width, 2):
            left, right = (column - 1) % width, column + 1
            total = sum(w * (grid[k + left] + 2 * grid[k + column] + grid[k + right]) for k, w in lines)
            out.append(round(total / 16))
    if sys.byteorder == "big":
        out.byteswap()
    (ROOT / "data/elevation.bin").write_bytes(out.tobytes())
    print(f"rakım {len(out)} nokta, {min(out)}..{max(out)} m")


if __name__ == "__main__":
    (ROOT / "data").mkdir(exist_ok=True)
    build_map()
    build_elevation()
