#!/usr/bin/env python3
"""NASA JPL Horizons'tan güneş konumu referansı üretir: tests/data/horizons.csv

DUT1 (UT1-UTC) ve kutup hareketi IERS'ten alınır; böylece test, güneş
modelinin hatasını yer dönüşünün tahmin edilemeyen kısmından ayırabilir.
"""
import csv
import io
import pathlib
import random
import time
import urllib.error
import urllib.parse
import urllib.request

OUTPUT = pathlib.Path(__file__).parent.parent / "tests/data/horizons.csv"
HORIZONS = "https://ssd.jpl.nasa.gov/api/horizons.api"
IERS = "https://datacenter.iers.org/data/csv/finals2000A.all.csv"
UNIX_EPOCH_JD, UNIX_EPOCH_MJD = 2440587.5, 40587
SAMPLES = 40
FIRST_DAY, LAST_DAY = 8035, 20680  # 1992-01-01 .. 2026-08-15

SITES = [  # enlem, boylam, rakım (m)
    (41.0138, 28.9497, 40), (38.72868, 34.38236, 1054), (21.4266, 39.8256, 300),
    (0.0, 0.0, 0), (-1.2833, 36.8167, 1700), (-0.2299, -78.5250, 2850),
    (35.6895, 139.6917, 40), (-33.9258, 18.4232, 25), (-54.8, -68.3, 10),
    (-13.8333, -171.7667, 5), (51.5085, -0.1257, 25), (59.9127, 10.7461, 26),
    (69.6489, 18.9551, 12), (78.2232, 15.6469, 10), (-77.85, 166.6667, 24),
    (89.5, 45.0, 0),
]


def get(url):
    for attempt in range(5):
        try:
            with urllib.request.urlopen(url, timeout=60) as response:
                return response.read().decode()
        except urllib.error.HTTPError as error:
            if error.code != 503 or attempt == 4:
                raise
            time.sleep(2 * (attempt + 1))


def earth_orientation_table():
    rows = csv.DictReader(io.StringIO(get(IERS)), delimiter=";")
    return {int(r["MJD"]): tuple(float(r[k]) for k in ("UT1-UTC", "x_pole", "y_pole"))
            for r in rows if r["UT1-UTC"] and r["x_pole"]}


def earth_orientation(table, minute):
    day, fraction = divmod(minute / 1440, 1)
    today, tomorrow = (table[UNIX_EPOCH_MJD + int(day) + i] for i in (0, 1))
    if tomorrow[0] - today[0] > 0.5:  # artık saniyede UT1-UTC 1 saniye sıçrar
        tomorrow = (tomorrow[0] - 1, *tomorrow[1:])
    return [f"{a + (b - a) * fraction:.6f}" for a, b in zip(today, tomorrow)]


def horizons(site, minutes):
    latitude, longitude, elevation = site
    times = " ".join(f"'{UNIX_EPOCH_JD + m / 1440:.9f}'" for m in minutes)
    query = {
        "format": "text", "COMMAND": "'10'", "OBJ_DATA": "NO",
        "MAKE_EPHEM": "YES", "EPHEM_TYPE": "OBSERVER", "CENTER": "'coord@399'",
        "COORD_TYPE": "GEODETIC",
        "SITE_COORD": f"'{longitude},{latitude},{elevation / 1000}'",
        "TLIST": times, "TLIST_TYPE": "JD", "TIME_TYPE": "UT",
        "QUANTITIES": "'2,4,20'", "APPARENT": "AIRLESS", "ANG_FORMAT": "DEG",
        "EXTRA_PREC": "YES", "CSV_FORMAT": "YES", "CAL_FORMAT": "JD",
    }
    text = get(HORIZONS + "?" + urllib.parse.urlencode(query))
    if "$$SOE" not in text:
        raise RuntimeError(text[-800:])
    lines = text.split("$$SOE")[1].split("$$EOE")[0].strip().splitlines()
    if len(lines) != len(minutes):
        raise RuntimeError(f"{len(minutes)} an istendi, {len(lines)} geldi")
    for minute, line in zip(minutes, lines):
        field = [f.strip() for f in line.split(",")]
        assert abs(float(field[0]) - UNIX_EPOCH_JD - minute / 1440) < 1e-6
        ra, dec, azimuth, altitude, distance = field[3:8]
        yield (*site, minute * 60, altitude, azimuth, ra, dec, distance)


def main():
    generator = random.Random(1448)
    table = earth_orientation_table()
    jobs = [(site, sorted(generator.randrange(FIRST_DAY * 1440, LAST_DAY * 1440)
                          for _ in range(SAMPLES))) for site in SITES]
    # JPL aynı anda tek istek kabul ediyor; paralel istek 503 alıyor.
    results = [list(horizons(*job)) for job in jobs]
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    with OUTPUT.open("w", newline="") as file:
        writer = csv.writer(file, lineterminator="\n")
        writer.writerow("latitude longitude elevation unix_time altitude azimuth "
                        "ra dec distance_au dut1 polar_x polar_y".split())
        for row in (r for rows in results for r in rows):
            writer.writerow([*row, *earth_orientation(table, row[3] // 60)])
    print(f"{OUTPUT}: {len(SITES) * SAMPLES} satır")


if __name__ == "__main__":
    main()
