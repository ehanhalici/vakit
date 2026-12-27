#!/usr/bin/env python3
"""Kıyı, ülke, il ve ilçe sınırlarını çıkarır: .cache/borders/borders.raw. Programın okuduğu
data/borders.bin'i ondan `make data` üretir.

Kaynak: geoBoundaries CGAZ (CC BY 4.0). Yalnız ilçe (ADM2) çizgileri kullanılır; iki
ilçe ayrı illerdeyse aralarındaki çizgi il, ayrı ülkelerdeyse ülke sınırıdır. Böylece
bütün düzeyler üst üste oturur. Her ilçenin ili, il (ADM1) alanlarıyla bulunur. Göller
Natural Earth 1:10m'dendir (kamu malı).

Küçük uçlu biçim: u32 çizgi sayısı; her çizgi için u8 tür (0 kıyı, 1 ülke, 2 il,
3 ilçe, 4 göl), u16 nokta sayısı, iki int32 (ilk noktanın boylam ve enlemi) ve sonraki her
nokta için önceki noktadan farkı veren iki int16. Birim 1/STEPS derecedir.
"""
import array
import collections
import gc
import itertools
import json
import math
import multiprocessing
import sqlite3
import struct
import urllib.request

from build_map import NATURAL_EARTH, cached, rings_of as map_rings
from fetch_diyanet import ROOT

CACHE = ROOT / ".cache/borders"
URL = ("https://media.githubusercontent.com/media/wmgeolab/geoBoundaries/main/"
       "releaseData/CGAZ/geoBoundariesCGAZ_ADM{}.gpkg")
STEPS = 5000        # derece başına adım; 22 m
TOLERANCE = 10      # sadeleştirmede en büyük sapma, adım; 220 m
SMALLEST = 15       # bundan küçük adalar atılır, adım
SHIFT = 1 << 22     # nokta anahtarı: x * SHIFT + y
COAST, COUNTRY, PROVINCE, DISTRICT, LAKE = range(5)
WORKERS = min(16, multiprocessing.cpu_count())


def database(level):
    path = CACHE / f"ADM{level}.gpkg"
    if not path.exists():
        CACHE.mkdir(parents=True, exist_ok=True)
        urllib.request.urlretrieve(URL.format(level), path.with_suffix(".yarim"))
        path.with_suffix(".yarim").rename(path)
    return sqlite3.connect(f"file:{path}?mode=ro", uri=True)


def rings_of(blob):
    """GeoPackage çokgeninin halkaları; yinelenen noktalar atılmış anahtar listeleri."""
    at = 8 + (0, 32, 48, 48, 64)[blob[3] >> 1 & 7]
    kind, count = struct.unpack_from("<II", blob, at + 1)
    if kind == 6:
        at += 9
    elif kind == 3:
        count = 1
    else:
        raise ValueError(f"beklenmeyen geometri: {kind}")
    for _ in range(count):
        rings, = struct.unpack_from("<I", blob, at + 5)
        at += 9
        for _ in range(rings):
            points, = struct.unpack_from("<I", blob, at)
            values = array.array("d", blob[at + 4:at + 4 + 16 * points])
            at += 4 + 16 * points
            keys = [round((x + 180) * STEPS) * SHIFT + round((y + 90) * STEPS)
                    for x, y in zip(values[::2], values[1::2])]
            keys = [key for key, _ in itertools.groupby(keys)]  # sonuncusu ilkiyle aynıdır
            if len(keys) > 3:
                yield keys


def read_units(job):
    level, part = job
    rows = database(level).execute(
        f"select fid, shapeGroup, shapeName, geom from globalADM{level} where fid % {WORKERS} = {part}")
    return [(fid, group, name, [array.array("q", ring) for ring in rings_of(blob)])
            for fid, group, name, blob in rows]


def crossings(rings, y):
    """Yatay doğrunun çokgeni kestiği yerler, soldan sağa."""
    found = []
    for ring in rings:
        for (x1, y1), (x2, y2) in zip(ring, ring[1:]):
            if (y1 > y) != (y2 > y):
                found.append(x1 + (x2 - x1) * (y - y1) / (y2 - y1))
    return sorted(found)


def coarse(rings):
    """Noktaları en az 0,01 derece aralıklı kaba çokgen; ilçenin ilini bulmaya yeter."""
    result = []
    for ring in rings:
        points = [divmod(ring[0], SHIFT)]
        for key in ring:
            x, y = divmod(key, SHIFT)
            if abs(x - points[-1][0]) + abs(y - points[-1][1]) > STEPS // 100:
                points.append((x, y))
        if len(points) > 2:
            result.append(points + points[:1])
    return result


def find_provinces(job):
    """Her ilçe için, içindeki birkaç noktanın çoğunun düştüğü il."""
    districts, provinces = job
    provinces = [(name, coarse(rings)) for name, rings in provinces]
    boxes = [(min(y for r in rings for _, y in r), max(y for r in rings for _, y in r)) if rings else (1, 0)
             for _, rings in provinces]
    result = {}
    for fid, rings in districts:
        largest = [divmod(key, SHIFT) for key in max(rings, key=len)]
        low, high = min(y for _, y in largest), max(y for _, y in largest)
        votes = collections.Counter()
        for part in (0.5, 0.3, 0.7, 0.15, 0.85):
            y = low + (high - low) * part + 0.5
            cuts = crossings([largest], y)
            if len(cuts) < 2:
                continue
            left, right = max(zip(cuts[::2], cuts[1::2]), key=lambda pair: pair[1] - pair[0])
            x = (left + right) / 2
            for i, (_, shape) in enumerate(provinces):
                if boxes[i][0] <= y <= boxes[i][1] and sum(cut < x for cut in crossings(shape, y)) % 2:
                    votes[i] += 1
                    break
        result[fid] = votes.most_common(1)[0][0] if votes else -1
    return result


def simplify(points):
    """Douglas-Peucker; uçlar kalır."""
    keep = [False] * len(points)
    keep[0] = keep[-1] = True
    stack = [(0, len(points) - 1)]
    while stack:
        first, last = stack.pop()
        if last - first < 2:
            continue
        (x1, y1), (x2, y2) = points[first], points[last]
        dx, dy = x2 - x1, y2 - y1
        length = dx * dx + dy * dy
        worst, index = 0, 0
        for i in range(first + 1, last):
            x, y = points[i][0] - x1, points[i][1] - y1
            t = min(1, max(0, (x * dx + y * dy) / length)) if length else 0
            distance = (x - t * dx) ** 2 + (y - t * dy) ** 2
            if distance > worst:
                worst, index = distance, i
        if worst > TOLERANCE ** 2:
            keep[index] = True
            stack += [(first, index), (index, last)]
    return [point for point, k in zip(points, keep) if k]


def encode(job):
    kind, keys = job
    points = [divmod(key, SHIFT) for key in keys]
    xs, ys = [p[0] for p in points], [p[1] for p in points]
    if keys[0] == keys[-1] and max(max(xs) - min(xs), max(ys) - min(ys)) < SMALLEST:
        return b""
    points = simplify(points)
    full = points[:1]
    for (x1, y1), (x2, y2) in zip(points, points[1:]):  # fark int16'ya sığsın
        parts = math.ceil(max(abs(x2 - x1), abs(y2 - y1)) / 32767)
        full += [(x1 + (x2 - x1) * i // parts, y1 + (y2 - y1) * i // parts) for i in range(1, parts + 1)]
    out = b""
    for start in range(0, len(full) - 1, 65534):
        piece = full[start:start + 65535]
        deltas = [v for a, b in zip(piece, piece[1:]) for v in (b[0] - a[0], b[1] - a[1])]
        out += struct.pack("<BHii", kind, len(piece), piece[0][0] - 180 * STEPS, piece[0][1] - 90 * STEPS)
        out += struct.pack(f"<{len(deltas)}h", *deltas)
    return out


def arcs_of(units, kind_of):
    """Aynı ilçeleri ayıran kenarlar birer kez, uç uca eklenmiş olarak."""
    owners = {}  # kenar -> iki yanındaki ilçeler
    for index, (_, _, _, rings) in enumerate(units):
        for ring in rings:
            for a, b in zip(ring, ring[1:]):
                edge = (a, b) if a < b else (b, a)
                before = owners.get(edge, ())
                # Kendi üstüne dönen kenarın iki yanı da aynı ilçedir; sınır değildir.
                owners[edge] = tuple(i for i in before if i != index) if index in before else before + (index,)
    for index, (_, _, _, rings) in enumerate(units):
        for ring in rings:
            sides = [owners[(a, b) if a < b else (b, a)] for a, b in zip(ring, ring[1:])]
            start = next((i for i in range(1, len(sides)) if sides[i] != sides[i - 1]), 0)
            sides = sides[start:] + sides[:start]
            points = ring[start:-1] + ring[:start + 1]
            at = 0
            for side, run in itertools.groupby(sides):
                end = at + sum(1 for _ in run)
                if side and side[0] == index:
                    yield kind_of(side), points[at:end + 1]
                at = end


def natural_earth(name, url):
    """Natural Earth alanları: (özellikler, adım cinsinden halkalar)."""
    for feature in json.loads(cached(name, NATURAL_EARTH + url))["features"]:
        yield feature["properties"], [[((p[0] + 180) * STEPS, (p[1] + 90) * STEPS) for p in ring]
                                      for ring in map_rings(feature)]


def separate_north_cyprus(units):
    """Kaynak Kıbrıs'ı tek ülke sayar; kuzeydeki yerleşimler map.bin'deki gibi XC olur."""
    sides = {p["NAME"]: rings for p, rings in natural_earth("countries.geojson", "ne_50m_admin_0_countries.geojson")
             if p["NAME"] in ("N. Cyprus", "Cyprus")}
    for i, (fid, group, name, rings) in enumerate(units):
        if group == "CYP" and rings:
            points = [divmod(key, SHIFT) for key in max(rings, key=len)]
            center = [sum(values) / len(values) for values in zip(*points)]
            # Kaba kıyının dışında kalan yerleşim en yakın tarafındır.
            distance = {side: 0 if sum(cut < center[0] for cut in crossings(shape, center[1])) % 2 else
                        min(math.dist(center, p) for ring in shape for p in ring) for side, shape in sides.items()}
            if distance["N. Cyprus"] < distance["Cyprus"]:
                units[i] = fid, "XC", name, rings


def lakes_on_land(arcs):
    """Kıyı çizgilerinin dışarıda bırakmadığı göller; Kanada'nın büyük gölleri gibi
    kaynakta zaten oyulmuş olanlar ikinci kez çizilmez."""
    coast = []
    for kind, keys in arcs:
        if kind == COAST:
            points = [divmod(key, SHIFT) for key in keys]
            coast.append((min(y for _, y in points), max(y for _, y in points), points))
    for _, rings in natural_earth("lakes10.geojson", "ne_10m_lakes.geojson"):
        ys = [y for _, y in rings[0]]
        y = (min(ys) + max(ys)) / 2
        cuts = crossings(rings, y)
        left, right = max(zip(cuts[::2], cuts[1::2]), key=lambda pair: pair[1] - pair[0])
        x = (left + right) / 2
        if sum(cut < x for cut in crossings([c[2] for c in coast if c[0] <= y <= c[1]], y)) % 2:
            for ring in rings:
                yield LAKE, [round(px) * SHIFT + round(py) for px, py in ring]


def main():
    gc.disable()  # milyonlarca kalıcı nesne; çöp toplayıcı yalnız yavaşlatır
    jobs = [(level, part) for level in (1, 2) for part in range(WORKERS)]
    with multiprocessing.Pool(WORKERS) as pool:
        parts = pool.map(read_units, jobs, 1)
        provinces = collections.defaultdict(list)
        for unit in itertools.chain(*parts[:WORKERS]):
            provinces[unit[1]].append((unit[2], unit[3]))
        units = sorted(itertools.chain(*parts[WORKERS:]), key=lambda unit: unit[0])
        groups = collections.defaultdict(list)
        for fid, group, _, rings in units:
            if rings:
                groups[group].append((fid, rings))
        work = [(districts[i:i + 200], provinces[group])
                for group, districts in groups.items() for i in range(0, len(districts), 200)]
        province = {}
        for found in pool.imap_unordered(find_provinces, work):
            province.update(found)
        lost = sum(index < 0 for index in province.values())
        print(f"{len(units)} ilçe, {sum(map(len, provinces.values()))} il; ili bulunamayan {lost} ilçe", flush=True)

        separate_north_cyprus(units)  # iller bulunduktan sonra

        def kind_of(side):
            if len(side) % 2:  # kaynakta üst üste binen adacıklarda üç de olabilir
                return COAST
            a, b = units[side[0]], units[side[1]]
            if a[1] != b[1]:
                return COUNTRY
            # İli bulunamayan ilçe (çoğu, il alanlarında olmayan küçük ada) sınır üretmez.
            known = province[a[0]] >= 0 and province[b[0]] >= 0
            return PROVINCE if known and province[a[0]] != province[b[0]] else DISTRICT

        arcs = list(arcs_of(units, kind_of))
        arcs += lakes_on_land(arcs)
        print("çizgi ve nokta:", {k: (sum(a[0] == k for a in arcs), sum(len(a[1]) for a in arcs if a[0] == k))
                                  for k in range(5)}, flush=True)
        encoded = [data for data in pool.imap(encode, arcs, 500) if data]
    # Çok uzun çizgi parçalanmış olabilir; sayım dosyadan yapılır.
    body, count, at, points = b"".join(encoded), 0, 0, collections.Counter()
    while at < len(body):
        kind, n = struct.unpack_from("<BH", body, at)
        points[kind] += n
        at += 11 + 4 * (n - 1)
        count += 1
    (CACHE / "borders.raw").write_bytes(struct.pack("<I", count) + body)
    print(f"{count} çizgi, {sum(points.values())} nokta {dict(points)}, {len(body) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
