#!/usr/bin/env python3
"""Diyanet'in yayımladığı vakitleri toplar: tests/data/diyanet.csv, diyanet_places.csv,
diyanet_bayram.csv

Kaynaklar:
  * namazvakitleri.diyanet.gov.tr: içinde bulunulan/gelecek yılın tam tablosu
  * web.archive.org: aynı sayfaların 2021'den bu yana saklanmış kopyaları
  * GeoNames: koordinat ve saat dilimi. Diyanet koordinat yayımlamadığı için
    bağımsız kaynaktan alınır; adı ülkesinde tek olmayan yerler seçilmez.

Yerler sabit tohumla rasgele seçilir. İndirilen sayfalar .cache altında tutulur,
araç yarıda kesilirse kaldığı yerden devam eder.
"""
import collections
import concurrent.futures
import csv
import datetime
import html
import io
import json
import pathlib
import random
import re
import sys
import time
import unicodedata
import urllib.error
import urllib.request
import zipfile
import zoneinfo

ROOT = pathlib.Path(__file__).parent.parent
CACHE = ROOT / ".cache/diyanet"
DATA = ROOT / "tests/data"
SITE = "https://namazvakitleri.diyanet.gov.tr"
ARCHIVE = "https://web.archive.org"
GEONAMES = "https://download.geonames.org/export/dump/"
SEED = 1448
TAKDIR_LATITUDE = 44.385
ARCHIVE_YEARS = range(2021, 2027)
# Diyanet 45. enlemin kuzeyinde bugünkü kurala 2023 takvimiyle geçti.
TAKDIR_FIRST_YEAR = 2023
PLACES_PER_COUNTRY_ARCHIVE = 3
CAPTURES_PER_YEAR = 3
# İlk yılların kopyası az; bu yıllar için ayrıca rasgele kopya seçilir.
SPARSE_YEARS = ("2021", "2022")
SPARSE_CAPTURES = 80
PRAYERS = ["imsak", "gunes", "ogle", "ikindi", "aksam", "yatsi"]
MONTHS = ("Ocak Şubat Mart Nisan Mayıs Haziran Temmuz Ağustos Eylül Ekim Kasım "
          "Aralık").split()

# Güncel yıl için kuşak başına yer sayısı. Türkiye dışında her ülke bir kez seçilir.
QUOTAS = {"turkiye": 6, "kuzey": 12, "guney": 9, "ekvator": 6, "diger": 9}

# Takdir kuralının ayrıntıları bu yerlerin 2027 tablosundan çıkarıldı; kuralı
# sınarken rasgele seçilenlerle karıştırılmamalı.
RULE_PLACES = ["9541", "9206", "11002", "14096", "15702", "15689", "14694", "16156",
               "12923", "14400", "16317", "12929", "13382", "16037", "15701",
               "13686"]
# Elle seçilen sınır durumları: tarih çizgisi, güney yarımkürede yüksek
# enlem, 60. enlem, ülkeye göre yatsı açısı.
EDGE_PLACES = ["16182", "12821", "8753", "11195", "11201", "16710", "14364", "12874",
               "15650", "14788", "14262", "13415", "9099", "16129", "14908", "15952",
               "16228", "13702", "11986", "12377",
               # takdirin başladığı enlemin iki yanı: Rodez, Ravenna, Bologna
               "13343", "14659", "14691"]
# Yatsı açısı ülkeye bağlı olduğundan geri kalan her ülkeden de bir yer alınır; tabloyu
# büyütmesin diye her 10 günde bir gün.
COUNTRY_DAY_STEP = 10

# Diyanet'in İngilizce ülke adı -> ISO kodu (GeoNames'te farklı yazılanlar).
COUNTRY_ALIASES = {
    "NORTHERN CYPRUS": None, "TÜRKİYE": "TR", "NETHERLANDS": "NL",
    "BOSNIA-HERZEGOVINA": "BA", "VATICAN CITY": "VA", "CRIMEA": None,
    "CHECHNYA": None, "CURAÇAO": "CW", "MACAU": "MO", "RÉUNION": "RE",
    "CÔTE D'IVOIRE": "CI", "SVALBARD": "SJ", "TIMOR-LESTE": "TL",
    "PITCAIRN ISLANDS": None, "PALESTINE": "PS",
}

Place = collections.namedtuple("Place", "id country code name latitude longitude zone")


def get(url, attempts=5):
    request = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"})
    for attempt in range(attempts):
        try:
            with urllib.request.urlopen(request, timeout=60) as response:
                body = response.read()
            if b"Temporarily Offline" not in body[:400]:
                return body
        except urllib.error.HTTPError as error:
            if error.code == 404:
                raise
        except OSError:
            pass
        time.sleep(5 * (attempt + 1))
    raise RuntimeError(f"alınamadı: {url}")


def cached(name, url):
    path = CACHE / name
    if not path.exists():
        body = get(url)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(body)
    return path.read_bytes()


def normalize(name):
    name = name.replace("ı", "i").replace("İ", "I")
    ascii_name = unicodedata.normalize("NFKD", name).encode("ascii", "ignore").decode()
    return re.sub(r"[^A-Z]", "", ascii_name.upper())


def load_cities():
    """(ülke kodu, ad) -> GeoNames kaydı; adı ülkede birden çok olanlar atılır."""
    archive = zipfile.ZipFile(io.BytesIO(cached("geonames/cities15000.zip",
                                                GEONAMES + "cities15000.zip")))
    cities = collections.defaultdict(list)
    for line in archive.read("cities15000.txt").decode().splitlines():
        field = line.split("\t")
        for name in {normalize(field[1]), normalize(field[2])}:
            cities[field[8], name].append(
                (float(field[4]), float(field[5]), field[17]))
    return {key: found[0] for key, found in cities.items() if len(found) == 1}


def load_country_codes():
    lines = cached("geonames/countryInfo.txt", GEONAMES + "countryInfo.txt").decode()
    codes = {f[4].upper(): f[0] for f in (line.split("\t") for line in lines.splitlines())
             if not f[0].startswith("#")}
    return codes | COUNTRY_ALIASES


def region_list(kind, **parameters):
    query = "&".join(f"{key}={value}" for key, value in parameters.items())
    name = f"regions/{kind}-" + "-".join(map(str, parameters.values())) + ".json"
    return json.loads(cached(
        name, f"{SITE}/tr-TR/home/GetRegList?ChangeType={kind}&{query}&Culture=tr-TR"))


def load_places():
    """GeoNames ile eşleşen bütün Diyanet yerleri."""
    cities, codes = load_cities(), load_country_codes()
    countries = json.loads(cached("geonames/ulkeler.json",
                                  "https://ezanvakti.emushaf.net/ulkeler"))

    def places_of(country):
        code = codes.get(country["UlkeAdiEn"].upper())
        if not code:
            return []
        first = region_list("country", CountryId=country["UlkeID"])
        regions = list(first["StateRegionList"] or [])
        states = first["StateList"] or []
        if len(states) > 1:
            for state in states:
                regions += region_list("state", CountryId=country["UlkeID"],
                                       StateId=state["SehirID"])["StateRegionList"] or []
        found = {}
        for region in regions:
            city = cities.get((code, normalize(region["IlceAdiEn"])))
            if city:
                found[region["IlceID"]] = Place(region["IlceID"], country["UlkeAdiEn"], code,
                                                region["IlceAdiEn"].strip(), *city)
        return list(found.values())

    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        return [place for places in pool.map(places_of, countries) for place in places]


def band(place):
    if place.country == "TÜRKİYE":
        return "turkiye"
    if place.latitude > TAKDIR_LATITUDE:
        return "kuzey"
    if abs(place.latitude) < 10:
        return "ekvator"
    return "guney" if place.latitude < 0 else "diger"


def choose_current(places):
    generator = random.Random(SEED)
    places = sorted(places, key=lambda place: int(place.id))
    generator.shuffle(places)
    chosen, countries, counts = [], set(), collections.Counter()
    for place in places:
        if place.id in RULE_PLACES or place.id in EDGE_PLACES:
            continue
        kind = band(place)
        if counts[kind] < QUOTAS[kind] and (kind == "turkiye" or place.country not in countries):
            chosen.append(place)
            countries.add(place.country)
            counts[kind] += 1
    return chosen


def choose_countries(places, chosen):
    """Seçilenlerde bulunmayan her ülkeden bir yer; varsa takdir bölgesinin güneyinden."""
    generator = random.Random(SEED)
    by_country = collections.defaultdict(list)
    for place in sorted(places, key=lambda place: int(place.id)):
        by_country[place.country].append(place)
    for country in {place.country for place in chosen}:
        by_country.pop(country, None)
    return [generator.choice([p for p in found if abs(p.latitude) < TAKDIR_LATITUDE] or found)
            for _, found in sorted(by_country.items())]


def parse_tables(page):
    """Sayfadaki bütün tablolardan {tarih: [altı vakit]}."""
    days = {}
    for row in re.findall(r"(?s)<tr.*?</tr>", page):
        cells = [" ".join(html.unescape(re.sub(r"<[^>]+>", " ", cell)).split())
                 for cell in re.findall(r"(?s)<td.*?</td>", row)]
        match = re.match(r"(\d{1,2}) (\w+) (\d{4})", cells[0]) if len(cells) >= 7 else None
        if not match or match[2] not in MONTHS:
            continue
        times = cells[-6:]
        if all(re.fullmatch(r"\d\d:\d\d", t) for t in times):
            day = datetime.date(int(match[3]), MONTHS.index(match[2]) + 1, int(match[1]))
            days[day] = times
    return days


def parse_eids(page):
    """Sayfadaki bayram namazı saatleri, {tarih: saat}. Güneş doğduktan sonraki kerahatin bittiği andır."""
    box = re.search(r'(?s)<div class="bayram-vakit-wrapper".*?<div class="today-day-info', page)
    text = " ".join(html.unescape(re.sub(r"<[^>]+>", " ", box[0])).split()) if box else ""
    return {datetime.date(int(year), MONTHS.index(month) + 1, int(day)): time
            for day, month, year, time in re.findall(
                r"(\d{1,2}) (\w+) (\d{4}) \w+ \d{1,2} \w+ 14\d\d .*?(\d\d:\d\d):\d\d", text)
            if month in MONTHS}


def current_days(place):
    page = cached(f"live/{place.id}.html", f"{SITE}/tr-TR/{place.id}/x-icin-namaz-vakti")
    page = page.decode("utf8", "replace")
    return parse_tables(page), parse_eids(page)


def archive_index():
    """Yer kimliği -> arşiv kopyaları [(zaman damgası, adres)]."""
    captures = collections.defaultdict(dict)
    for language in ("tr-TR", "en-US"):
        for digit in "12389":  # Diyanet yer kimliklerinin ilk rakamları
            try:
                text = cached(f"cdx/{language}_{digit}.txt",
                              f"{ARCHIVE}/cdx/search/cdx?url=namazvakitleri.diyanet.gov.tr/"
                              f"{language}/{digit}*&from=2021&to=2026&filter=statuscode:200"
                              "&fl=timestamp,original&limit=60000").decode()
            except (RuntimeError, urllib.error.HTTPError) as error:
                print(f"  arşiv dizini eksik, {error}", file=sys.stderr)
                continue
            for line in text.splitlines():
                timestamp, _, url = line.partition(" ")
                match = re.search(r"/(\d{3,6})(?:/|$)", url)
                if match:
                    captures[match[1]][timestamp] = url
    return captures


def choose_archived(places, captures):
    """Arşivde en az üç ayrı yılı bulunan yerler; ülke başına en çok üç."""
    generator = random.Random(SEED)
    candidates = sorted((p for p in places if p.id in captures), key=lambda p: int(p.id))
    generator.shuffle(candidates)
    counts, jobs = collections.Counter(), []
    for place in candidates:
        first = TAKDIR_FIRST_YEAR if place.latitude > TAKDIR_LATITUDE else ARCHIVE_YEARS[0]
        by_year = collections.defaultdict(list)
        for timestamp in sorted(captures[place.id]):
            if int(timestamp[:4]) >= first:
                by_year[timestamp[:4]].append(timestamp)
        if len(by_year) < 3 or counts[place.country] >= PLACES_PER_COUNTRY_ARCHIVE:
            continue
        counts[place.country] += 1
        for stamps in by_year.values():
            step = max(1, len(stamps) // CAPTURES_PER_YEAR)
            jobs += [(place, t, captures[place.id][t])
                     for t in stamps[::step][:CAPTURES_PER_YEAR]]

    # Yer başına bir kopya; Türkiye payı yarıyı geçmez.
    sparse, turkish = [], 0
    for place in candidates:
        stamps = [t for t in sorted(captures[place.id]) if t[:4] in SPARSE_YEARS]
        if not stamps or abs(place.latitude) > TAKDIR_LATITUDE:
            continue
        if place.country == "TÜRKİYE":
            if turkish >= SPARSE_CAPTURES // 2:
                continue
            turkish += 1
        timestamp = generator.choice(stamps)
        sparse.append((place, timestamp, captures[place.id][timestamp]))
    return jobs + sparse[:SPARSE_CAPTURES]


def archived_days(job):
    place, timestamp, url = job
    try:
        page = cached(f"archive/{place.id}-{timestamp}.html",
                      f"{ARCHIVE}/web/{timestamp}id_/{url}")
    except (RuntimeError, urllib.error.HTTPError) as error:
        print(f"  atlandı, {error}", file=sys.stderr)
        return place, {}, {}
    page = page.decode("utf8", "replace")
    return place, parse_tables(page), parse_eids(page)


def utc_offset_minutes(place, day):
    noon = datetime.datetime.combine(day, datetime.time(12),
                                     zoneinfo.ZoneInfo(place.zone))
    return int(noon.utcoffset().total_seconds() // 60)


def main():
    places = load_places()
    print(f"GeoNames ile eşleşen Diyanet yeri: {len(places)}")
    by_id = {place.id: place for place in places}
    rows, eids, used = {}, {}, {}

    def add(place, days, eid_days):
        for day, times in days.items():
            used[place.id] = place
            rows[int(place.id), day] = [place.id, day, utc_offset_minutes(place, day), *times]
        for day, time in eid_days.items():
            eids[int(place.id), day] = [place.id, day, utc_offset_minutes(place, day), time]

    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        chosen = choose_current(places)
        chosen += [by_id[i] for i in RULE_PLACES + EDGE_PLACES if i in by_id]
        for place, found in zip(chosen, pool.map(current_days, chosen)):
            add(place, *found)
        countries = choose_countries(places, chosen)
        for place, (days, eid_days) in zip(countries, pool.map(current_days, countries)):
            add(place, {day: times for day, times in days.items()
                        if day.toordinal() % COUNTRY_DAY_STEP == 0}, eid_days)
    country_ids = {place.id for place in countries}
    print(f"Güncel tablo: {len(chosen)} + {len(countries)} yer, {len(rows)} gün")

    jobs = choose_archived(places, archive_index())
    print(f"Arşiv: {len({job[0].id for job in jobs})} yer, {len(jobs)} kopya")
    # Arşiv yükü sınırlıyor; ikiden fazla eşzamanlı istek reddediliyor.
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        for place, days, eid_days in pool.map(archived_days, jobs):
            add(place, days, eid_days)

    DATA.mkdir(parents=True, exist_ok=True)
    with (DATA / "diyanet_places.csv").open("w", newline="") as file:
        writer = csv.writer(file, lineterminator="\n")
        writer.writerow([*Place._fields, "group"])
        for place in sorted(used.values(), key=lambda place: int(place.id)):
            group = ("rule" if place.id in RULE_PLACES else
                     "edge" if place.id in EDGE_PLACES else
                     "country" if place.id in country_ids else "random")
            writer.writerow([*place, group])
    with (DATA / "diyanet.csv").open("w", newline="") as file:
        writer = csv.writer(file, lineterminator="\n")
        writer.writerow(["place", "date", "utc_offset", *PRAYERS])
        writer.writerows(row for _, row in sorted(rows.items()))
    with (DATA / "diyanet_bayram.csv").open("w", newline="") as file:
        writer = csv.writer(file, lineterminator="\n")
        writer.writerow(["place", "date", "utc_offset", "bayram"])
        writer.writerows(row for (place, _), row in sorted(eids.items()) if str(place) in used)
    years = collections.Counter(day.year for _, day in rows)
    print(f"Toplam {len(used)} yer, {len(rows)} gün: {dict(sorted(years.items()))}")


if __name__ == "__main__":
    main()
