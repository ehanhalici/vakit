#!/usr/bin/env python3
"""NASA JPL Horizons'tan güneş ve Ay referansı üretir.

  tests/data/horizons.csv       güneş, yeryüzünden
  tests/data/horizons_moon.csv  Ay, aynı yer ve anlarda
  tests/data/horizons_phase.csv Ay, yer merkezinden, 1900-2100
  tests/data/horizons_eras.csv  güneş (10) ve Ay (301), rasgele yerlerden, 1905-2090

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

OUTPUT = pathlib.Path(__file__).parent.parent / "tests/data"
HORIZONS = "https://ssd.jpl.nasa.gov/api/horizons.api"
IERS = "https://datacenter.iers.org/data/csv/finals2000A.all.csv"
UNIX_EPOCH_JD, UNIX_EPOCH_MJD = 2440587.5, 40587
SAMPLES = 40
PHASE_SAMPLES = 400
ERAS = [(2416846, 2435108), (2436935, 2447892), (2448623, 2461400), (2461410, 2484400)]  # JD
ERA_SITES, ERA_SAMPLES = 4, 40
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


def horizons(body, center, jds, quantities, time_type):
    """Verilen anlardaki satırların `quantities` sütunları."""
    query = {
        "format": "text", "COMMAND": f"'{body}'", "OBJ_DATA": "NO",
        "MAKE_EPHEM": "YES", "EPHEM_TYPE": "OBSERVER", **center,
        "TLIST": " ".join(f"'{jd:.9f}'" for jd in jds), "TLIST_TYPE": "JD",
        "TIME_TYPE": time_type, "QUANTITIES": f"'{quantities}'", "APPARENT": "AIRLESS",
        "ANG_FORMAT": "DEG", "EXTRA_PREC": "YES", "CSV_FORMAT": "YES", "CAL_FORMAT": "JD",
        "RANGE_UNITS": "KM" if body == 301 else "AU",
    }
    text = get(HORIZONS + "?" + urllib.parse.urlencode(query))
    if "$$SOE" not in text:
        raise RuntimeError(text[-800:])
    lines = text.split("$$SOE")[1].split("$$EOE")[0].strip().splitlines()
    if len(lines) != len(jds):
        raise RuntimeError(f"{len(jds)} an istendi, {len(lines)} geldi")
    for jd, line in zip(jds, lines):
        field = [f.strip() for f in line.split(",")]
        assert abs(float(field[0]) - jd) < 1e-6
        yield field[3:]


def from_site(body, site, minutes, quantities):
    latitude, longitude, elevation = site
    center = {"CENTER": "'coord@399'", "COORD_TYPE": "GEODETIC",
              "SITE_COORD": f"'{longitude},{latitude},{elevation / 1000}'"}
    fields = horizons(body, center, [UNIX_EPOCH_JD + m / 1440 for m in minutes],
                      quantities, "UT")
    return [(site, minute, field) for minute, field in zip(minutes, fields)]


def write(name, header, rows):
    with (OUTPUT / name).open("w", newline="") as file:
        writer = csv.writer(file, lineterminator="\n")
        writer.writerow(header.split())
        writer.writerows(rows)
    print(f"{name}: {len(rows)} satır", flush=True)


def write_eras():
    """Yer dönüş verisi verilmeden; TT-UT farkı da (Delta T) sınansın diye UT ile."""
    generator = random.Random(77)
    rows = []
    for first, last in ERAS:
        for _ in range(ERA_SITES):
            site = (round(generator.uniform(-75, 75), 3), round(generator.uniform(-180, 180), 3), 0)
            minutes = sorted(round((generator.uniform(first, last) - UNIX_EPOCH_JD) * 1440)
                             for _ in range(ERA_SAMPLES))
            for body in (10, 301):
                rows += [(body, *site[:2], minute * 60, altitude, azimuth, delta_t)
                         for _, minute, (azimuth, altitude, _, _, delta_t, *_)
                         in from_site(body, site, minutes, "4,20,30")]
    write("horizons_eras.csv", "body latitude longitude unix_time altitude azimuth delta_t", rows)


def main():
    write_eras()
    generator = random.Random(1448)
    table = earth_orientation_table()
    jobs = [(site, sorted(generator.randrange(FIRST_DAY * 1440, LAST_DAY * 1440)
                          for _ in range(SAMPLES))) for site in SITES]
    OUTPUT.mkdir(parents=True, exist_ok=True)
    # JPL aynı anda tek istek kabul ediyor; paralel istek 503 alıyor.
    sun = [x for job in jobs for x in from_site(10, *job, "2,4,20")]
    write("horizons.csv", "latitude longitude elevation unix_time altitude azimuth "
          "ra dec distance_au dut1 polar_x polar_y",
          [(*site, minute * 60, altitude, azimuth, ra, dec, distance,
            *earth_orientation(table, minute))
           for site, minute, (ra, dec, azimuth, altitude, distance, *_) in sun])
    moon = [x for job in jobs for x in from_site(301, *job, "4,20")]
    write("horizons_moon.csv", "latitude longitude elevation unix_time altitude azimuth "
          "distance_km dut1 polar_x polar_y",
          [(*site, minute * 60, altitude, azimuth, distance, *earth_orientation(table, minute))
           for site, minute, (azimuth, altitude, distance, *_) in moon])

    # Yer dönüşüne bağlı olmayan nicelikler; TT ile bütün JPL düzeltmesi aralığında.
    days = sorted(generator.uniform(2415030, 2488060) for _ in range(PHASE_SAMPLES))
    days = [round(day * 1440) / 1440 for day in days]
    rows = []
    for i in range(0, len(days), 50):
        chunk = days[i:i + 50]
        for jd, field in zip(chunk, horizons(301, {"CENTER": "'500@399'"}, chunk,
                                             "10,20,23", "TT")):
            illuminated, distance, _, elongation, *_ = field
            rows.append((f"{jd:.9f}", illuminated, distance, elongation))
    write("horizons_phase.csv", "jd_tt illuminated_percent distance_km elongation", rows)


if __name__ == "__main__":
    main()
