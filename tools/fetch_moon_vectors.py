#!/usr/bin/env python3
"""JPL Horizons'tan (DE441) Ay'ın yer merkezli konumlarını indirir.

1900-2100 arası 12 saatte bir, ICRF eksenlerinde, km: .cache/moon/vectors.csv
tools/build_moon.cpp bu dosyadan src/moon_data.inc'i üretir.
"""
import pathlib
import urllib.parse
import urllib.request

OUTPUT = pathlib.Path(__file__).parent.parent / ".cache/moon/vectors.csv"
HORIZONS = "https://ssd.jpl.nasa.gov/api/horizons.api"
FIRST, LAST, STEP = 2415020.0, 2488080.0, 0.5  # JD (TDB): 1899-12-31 .. 2100-01-12
CHUNK = 20000  # istek başına satır


def fetch(start, count):
    query = {
        "format": "text", "COMMAND": "'301'", "OBJ_DATA": "NO", "MAKE_EPHEM": "YES",
        "EPHEM_TYPE": "VECTORS", "CENTER": "'500@399'", "REF_PLANE": "FRAME",
        "REF_SYSTEM": "ICRF", "VEC_TABLE": "'1'", "VEC_CORR": "NONE", "OUT_UNITS": "KM-S",
        "CSV_FORMAT": "YES", "TIME_TYPE": "TDB", "START_TIME": f"'JD{start}'",
        "STOP_TIME": f"'JD{start + (count - 1) * STEP}'", "STEP_SIZE": f"'{count - 1}'",
    }
    with urllib.request.urlopen(HORIZONS + "?" + urllib.parse.urlencode(query),
                                timeout=300) as response:
        text = response.read().decode()
    if "$$SOE" not in text:
        raise RuntimeError(text[-800:])
    rows = []
    for line in text.split("$$SOE")[1].split("$$EOE")[0].strip().splitlines():
        field = [f.strip() for f in line.split(",")]
        rows.append((float(field[0]), *(float(x) for x in field[2:5])))
    assert len(rows) == count, (len(rows), count)
    return rows


def main():
    total = round((LAST - FIRST) / STEP) + 1
    rows = []
    while len(rows) < total:
        rows += fetch(FIRST + len(rows) * STEP, min(CHUNK, total - len(rows)))
        print(f"{len(rows)}/{total}", flush=True)
    for i, row in enumerate(rows):
        assert abs(row[0] - FIRST - i * STEP) < 1e-6
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    with OUTPUT.open("w") as file:
        file.writelines("%.1f,%.3f,%.3f,%.3f\n" % row for row in rows)


if __name__ == "__main__":
    main()
