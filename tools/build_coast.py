#!/usr/bin/env python3
"""src/america_coast.inc üretir: Amerika ana karasının her enlemdeki en batı boylamı.

Bir enlemde güneş en son batı ucunda battığından Ay güneşten en çok orada açılır;
hilal ana karada görünüyorsa bu noktalardan birinde görünür. Kaynak: Natural Earth
1:10m kara çokgenleri (kamu malı), .cache/coast/ne_10m_land.geojson:
https://raw.githubusercontent.com/nvkelso/natural-earth-vector/master/geojson/ne_10m_land.geojson
"""
import json
import pathlib

ROOT = pathlib.Path(__file__).parent.parent
FIRST, LAST, STEP = -53.5, 71.0, 0.5


def main():
    data = json.loads((ROOT / ".cache/coast/ne_10m_land.geojson").read_text())
    rings = []
    for feature in data["features"]:
        geometry = feature["geometry"]
        polygons = geometry["coordinates"]
        rings += [p[0] for p in (polygons if geometry["type"] == "MultiPolygon" else [polygons])]
    # Kuzey ve Güney Amerika tek çokgendir; içinde 40 kuzey, 100 batı bulunur.
    mainland = max((r for r in rings if min(x for x, _ in r) < -160 and
                    -40 < max(x for x, _ in r) < -30), key=len)
    values = []
    for i in range(round((LAST - FIRST) / STEP) + 1):
        latitude = FIRST + i * STEP
        crossings = [x1 + (x2 - x1) * (latitude - y1) / (y2 - y1)
                     for (x1, y1), (x2, y2) in zip(mainland, mainland[1:])
                     if (y1 > latitude) != (y2 > latitude)]
        values.append(min(crossings))
    lines = ["// tools/build_coast.py üretti; elle değiştirmeyin.",
             f"constexpr double kCoastSouth = {FIRST}, kCoastStep = {STEP};  // derece",
             "constexpr double kCoastLongitude[] = {"]
    for i in range(0, len(values), 10):
        lines.append("    " + " ".join(f"{v:.2f}," for v in values[i:i + 10]))
    (ROOT / "src/america_coast.inc").write_text("\n".join(lines + ["};", ""]))
    print(f"{len(values)} enlem, en batı {min(values):.2f}")


if __name__ == "__main__":
    main()
