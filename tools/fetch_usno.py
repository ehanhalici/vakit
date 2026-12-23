#!/usr/bin/env python3
"""ABD Deniz Gözlemevi'nden (USNO) doğuş/batış/tan referansı üretir: tests/data/usno.csv

Saatler yereldir (utc_offset) ve en yakın dakikaya yuvarlanmıştır. Olmayan olay boş bırakılır.
"""
import concurrent.futures
import csv
import json
import pathlib
import urllib.request

OUTPUT = pathlib.Path(__file__).parent.parent / "tests/data/usno.csv"
API = "https://aa.usno.navy.mil/api/rstt/oneday?date={}&coords={},{}&tz={}"
PHENOMENA = {
    "Begin Civil Twilight": "civil_dawn", "Rise": "sunrise",
    "Upper Transit": "transit", "Set": "sunset",
    "End Civil Twilight": "civil_dusk",
}
SITES = [  # enlem, boylam, UTC farkı (saat)
    (41.0138, 28.9497, 3), (21.4266, 39.8256, 3), (0.0, 0.0, 0),
    (35.6895, 139.6917, 9), (-33.9258, 18.4232, 2), (-13.8333, -171.7667, 13),
    (51.5085, -0.1257, 0), (59.9127, 10.7461, 1), (69.6489, 18.9551, 1),
    (40.7143, -74.0060, -5),
]
DATES = ["2021-01-15", "2022-03-20", "2023-06-21", "2024-09-05", "2025-10-28",
         "2026-12-21"]


def fetch(job):
    date, (latitude, longitude, offset) = job
    with urllib.request.urlopen(API.format(date, latitude, longitude, offset),
                                timeout=60) as response:
        data = json.load(response)["properties"]["data"]["sundata"]
    row = dict.fromkeys(PHENOMENA.values(), "")
    row.update((PHENOMENA[item["phen"]], item["time"][:5]) for item in data
               if item["phen"] in PHENOMENA)
    return {"date": date, "latitude": latitude, "longitude": longitude,
            "utc_offset": offset, **row}


def main():
    jobs = [(date, site) for site in SITES for date in DATES]
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        rows = list(pool.map(fetch, jobs))
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    with OUTPUT.open("w", newline="") as file:
        writer = csv.DictWriter(file, rows[0], lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    print(f"{OUTPUT}: {len(rows)} satır")


if __name__ == "__main__":
    main()
