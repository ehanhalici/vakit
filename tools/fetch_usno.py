#!/usr/bin/env python3
"""ABD Deniz Gözlemevi'nden (USNO) doğuş/batış/tan referansı üretir.

  tests/data/usno.csv         güneş; tests/data/usno_moon.csv  Ay
  tests/data/usno_phases.csv  Ay evreleri (UTC)

Saatler yereldir (utc_offset) ve en yakın dakikaya yuvarlanmıştır. Olmayan olay boş bırakılır.
"""
import concurrent.futures
import csv
import json
import pathlib
import urllib.request

OUTPUT = pathlib.Path(__file__).parent.parent / "tests/data"
API = "https://aa.usno.navy.mil/api/rstt/oneday?date={}&coords={},{}&tz={}"
PHENOMENA = {
    "Begin Civil Twilight": "civil_dawn", "Rise": "sunrise",
    "Upper Transit": "transit", "Set": "sunset",
    "End Civil Twilight": "civil_dusk",
}
MOON_PHENOMENA = {"Rise": "rise", "Upper Transit": "transit", "Set": "set"}
PHASES = "https://aa.usno.navy.mil/api/moon/phases/year?year={}"
PHASE_YEARS = [1970, 1995, 2010, 2021, 2024, 2026, 2030]
SITES = [  # enlem, boylam, UTC farkı (saat)
    (41.0138, 28.9497, 3), (21.4266, 39.8256, 3), (0.0, 0.0, 0),
    (35.6895, 139.6917, 9), (-33.9258, 18.4232, 2), (-13.8333, -171.7667, 13),
    (51.5085, -0.1257, 0), (59.9127, 10.7461, 1), (69.6489, 18.9551, 1),
    (40.7143, -74.0060, -5),
]
DATES = ["2021-01-15", "2022-03-20", "2023-06-21", "2024-09-05", "2025-10-28",
         "2026-12-21"]


def load(url):
    with urllib.request.urlopen(url, timeout=60) as response:
        return json.load(response)


def fetch(job):
    date, (latitude, longitude, offset) = job
    data = load(API.format(date, latitude, longitude, offset))["properties"]["data"]
    rows = []
    for key, names in (("sundata", PHENOMENA), ("moondata", MOON_PHENOMENA)):
        row = dict.fromkeys(names.values(), "")
        row.update((names[item["phen"]], item["time"][:5]) for item in data[key]
                   if item["phen"] in names)
        rows.append({"date": date, "latitude": latitude, "longitude": longitude,
                     "utc_offset": offset, **row})
    return rows


def write(name, rows):
    with (OUTPUT / name).open("w", newline="") as file:
        writer = csv.DictWriter(file, rows[0], lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    print(f"{name}: {len(rows)} satır")


def main():
    jobs = [(date, site) for site in SITES for date in DATES]
    OUTPUT.mkdir(parents=True, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        sun, moon = zip(*pool.map(fetch, jobs))
        years = pool.map(load, [PHASES.format(year) for year in PHASE_YEARS])
        phases = [{"utc": "{year}-{month:02}-{day:02} {time}".format(**item),
                   "phase": item["phase"]}
                  for year in years for item in year["phasedata"]]
    write("usno.csv", sun)
    write("usno_moon.csv", moon)
    write("usno_phases.csv", phases)


if __name__ == "__main__":
    main()
