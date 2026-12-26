#!/usr/bin/env python3
"""tests/data/aladhan.csv: yüksek enlem yöntemleri ve asr-ı sani için bağımsız karşılaştırma verisi.

Kaynak: api.aladhan.com. Açılar Diyanet'inkiler (18 ve kuzeyde 16), temkin yok, saatler UTC.
Her yerin 2027 yılından on günde bir alınır.
"""
import csv
import json
import pathlib
import time
import urllib.parse
import urllib.request

PLACES = [("Paris", 48.8566, 2.3522), ("Londra", 51.5074, -0.1278), ("Berlin", 52.52, 13.405),
          ("Kopenhag", 55.6761, 12.5683), ("Stockholm", 59.3293, 18.0686), ("Ushuaia", -54.8019, -68.303)]
METHODS = {"gece-yarisi": 1, "yedide-bir": 2, "aci": 3}  # latitudeAdjustmentMethod
FIELDS = ["Fajr", "Sunrise", "Dhuhr", "Asr", "Sunset", "Isha"]


def fetch(latitude, longitude, method):
    query = urllib.parse.urlencode({
        "latitude": latitude, "longitude": longitude, "method": 99, "methodSettings": "18,null,16", "school": 1,
        "latitudeAdjustmentMethod": method, "timezonestring": "UTC", "iso8601": "true"})
    request = urllib.request.Request(f"https://api.aladhan.com/v1/calendar/2027?{query}", headers={"User-Agent": "Mozilla/5.0"})
    for attempt in range(4):
        try:
            with urllib.request.urlopen(request, timeout=40) as response:
                return json.load(response)["data"]
        except OSError:
            time.sleep(3 * (attempt + 1))
    raise SystemExit("api.aladhan.com yanıt vermedi")


target = pathlib.Path(__file__).parent.parent / "tests/data/aladhan.csv"
with target.open("w", newline="") as file:
    writer = csv.writer(file, lineterminator="\n")
    writer.writerow(["place", "latitude", "longitude", "method", "date"] + [f.lower() for f in FIELDS])
    for place, latitude, longitude in PLACES:
        for name, method in METHODS.items():
            months = fetch(latitude, longitude, method)
            days = [day for month in sorted(months, key=int) for day in months[month]]
            for day in days[::10]:
                date = "-".join(reversed(day["date"]["gregorian"]["date"].split("-")))
                writer.writerow([place, latitude, longitude, name, date] + [day["timings"][f][11:16] for f in FIELDS])
            time.sleep(0.5)
