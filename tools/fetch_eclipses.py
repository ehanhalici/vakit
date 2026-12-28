#!/usr/bin/env python3
"""Tutulmaların karşılaştırılacağı verileri indirir.

  tests/data/nasa_eclipses.csv  NASA'nın beş bin yıllık kataloglarından 1901-2099: bütün Güneş ve Ay tutulmaları.
                                Anlar yer zamanıdır (TT); UTC'ye çevrilirken yerin dönüşü için öngörü gerekmez.
  tests/data/usno_eclipses.csv  ABD Deniz Gözlemevi'nden geçmiş Güneş tutulmalarının birkaç yerden görünüşü (UT)
"""
import concurrent.futures
import csv
import json
import pathlib
import re
import urllib.error
import urllib.request

OUTPUT = pathlib.Path(__file__).parent.parent / "tests/data"
NASA = "https://eclipse.gsfc.nasa.gov/{0}cat5/{0}{1}.html"
USNO = "https://aa.usno.navy.mil/api/eclipses/solar/date?date={}&coords={},{}&height={}"
MONTHS = "Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec".split()
SITES = [(41.0138, 28.9497, 39), (36.2025, 36.1606, 90), (51.5085, -0.1257, 25), (40.7143, -74.0060, 10), (38.7274, -90.2, 150), (21.4266, 39.8256, 277),
         (-33.9258, 18.4232, 25), (35.6895, 139.6917, 40), (69.6489, 18.9551, 10), (-34.6, -58.38, 25), (28.6, 77.2, 216), (1.29, 103.85, 15)]
DATES = ["1999-08-11", "2003-05-31", "2005-10-03", "2006-03-29", "2009-07-22", "2010-01-15", "2012-05-20", "2015-03-20", "2016-03-09", "2017-08-21"]


def read(url):
    with urllib.request.urlopen(url, timeout=60) as response:
        return response.read().decode("utf-8", "replace")


def catalogue(job):
    kind, years = job
    rows = []
    for line in re.sub(r"<[^>]*>", "", read(NASA.format(kind, years))).splitlines():
        if not re.match(r"\s*\d{5}\s+\d{4} ", line):
            continue
        f = line.split()
        day = f"{f[1]}-{MONTHS.index(f[2]) + 1:02}-{int(f[3]):02}"
        if f[1] == "2100":
            continue
        row = {"kind": "solar" if kind == "SE" else "lunar", "tt": f"{day} {f[4]}", "type": f[8], "gamma": f[10]}
        if kind == "SE":  # tutulmanın en derin olduğu yer
            sign = lambda text: (-1 if text[-1] in "SW" else 1) * int(text[:-1])
            row.update(magnitude=f[11], latitude=sign(f[12]), longitude=sign(f[13]), partial="", total="")
        else:  # süreler dakika
            row.update(magnitude=f[12], latitude="", longitude="", partial=f[14].strip("-"), total=f[15].strip("-"))
        rows.append(row)
    return rows


def local(job):
    date, (latitude, longitude, height) = job
    try:
        data = json.loads(read(USNO.format(date, latitude, longitude, height)))["properties"]
    except (urllib.error.HTTPError, KeyError):
        return None
    if "local_data" not in data:
        return None
    times = {item["phenomenon"]: "{}-{:02}-{:02} {}".format(data["year"], data["month"], int(item["day"]), item["time"]) for item in data["local_data"]}
    names = {"begin": "Eclipse Begins", "maximum": "Maximum Eclipse", "end": "Eclipse Ends", "rise": "Sunrise", "set": "Sunset"}
    return {"date": date, "latitude": latitude, "longitude": longitude, "elevation": height, **{key: times.get(name, "") for key, name in names.items()},
            "obscuration": data.get("obscuration", "").rstrip("%"), "other": ";".join(sorted(set(times) - set(names.values())))}


def write(name, rows):
    with (OUTPUT / name).open("w", newline="") as file:
        writer = csv.DictWriter(file, rows[0], lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    print(f"{name}: {len(rows)} satır")


def main():
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        parts = pool.map(catalogue, [(kind, years) for kind in ("SE", "LE") for years in ("1901-2000", "2001-2100")])
        places = pool.map(local, [(date, site) for date in DATES for site in SITES])
        write("nasa_eclipses.csv", [row for part in parts for row in part])
        write("usno_eclipses.csv", [row for row in places if row])


if __name__ == "__main__":
    main()
