#!/usr/bin/env python3
"""Dünyanın şehir, ilçe ve kasabalarını toplar: .cache/places/places.tsv. Programın okuduğu
data/places.bin'i ondan `make data` üretir.

  * GeoNames cities500: nüfusu 500'den çok olan veya idari merkez olan yerler
  * GeoNames TR: Türkiye'nin bütün ilçeleri (cities500 büyükşehir ilçelerinin çoğunu atlar)
  * GeoNames alternateNamesV2 (200 MB): Türkçe adlar (Mekke, Kahire, Londra)
  * Diyanet yer listesi: Türkiye'deki ve başka kaynakta Türkçesi olmayan yerlerin adları.
    Diyanet koordinat yayımlamadığı için yerler
    ülke, il ve ada göre GeoNames'le eşleştirilir; eşleşme oranı ekrana yazılır.

Biçim (sekmeyle ayrılmış): ilk üç satır saat dilimleri, bölgeler ve KOD=ülke adları;
sonraki her satır ad, öbür ad, ülke kodu, bölge, dilim, enlem, boylam, rakım, nüfus.
Satırlar nüfusa göre azalan sıradadır. İndirilenler .cache altında kalır.
"""
import collections
import concurrent.futures
import json
import re
import zipfile

import fetch_diyanet as diyanet
from fetch_diyanet import GEONAMES, ROOT, normalize

DUMP = ROOT / ".cache/places"
COUNTRIES = ROOT / ".cache/map/countries.geojson"  # tools/build_map.py indirir
ABANDONED = {"PPLQ", "PPLH", "PPLW", "PPLCH"}
# fetch_diyanet'in koordinat aramadığı bölgeler
EXTRA_CODES = {"NORTHERN CYPRUS": "CY", "CRIMEA": "UA", "CHECHNYA": "RU", "PITCAIRN ISLANDS": "PN"}
NORTH_CYPRUS_ZONE, NORTH_CYPRUS = "Asia/Famagusta", "XC"  # ISO kodu yok; X ile başlayanlar serbesttir
TURKISH = set("çğıöşüÇĞİÖŞÜ")
EXONYM_POPULATION = 50000

Row = collections.namedtuple("Row", "name alt code region zone latitude longitude elevation population")


def download(name):
    path = DUMP / name
    if not path.exists():
        DUMP.mkdir(parents=True, exist_ok=True)
        path.write_bytes(diyanet.get(GEONAMES + name))
    return path


def read_dump(name):
    text = zipfile.ZipFile(download(name + ".zip")).read(name + ".txt").decode()
    return [line.split("\t") for line in text.splitlines()]


def turkish_names(keys):
    """GeoNames kimliği -> Türkçe ad; tercih edilen ad önceliklidir, eski adlar atılır."""
    names = {}
    with zipfile.ZipFile(download("alternateNamesV2.zip")).open("alternateNamesV2.txt") as file:
        for line in file:
            if b"\ttr\t" not in line:
                continue
            f = line.decode().rstrip("\n").split("\t")
            if f[2] == "tr" and f[1] in keys and f[7] != "1" and (f[4] == "1" or f[1] not in names):
                names[f[1]] = f[3]
    return names


def title(name):
    """DİYARBAKIR -> Diyarbakır (Türkçe harf kuralıyla)."""
    lower = name.strip().replace("I", "ı").replace("İ", "i").lower()
    return re.sub(r"(^|[\s(/-])(\w)", lambda m: m[1] + {"i": "İ"}.get(m[2], m[2].upper()), lower)


def bare(name):
    """Diyanet'in ayırt etmek için eklediği (A), (S) gibi ekleri atar."""
    return re.sub(r"\(.*?\)", "", name).strip()


def province(name):
    return name.removesuffix(" Province").replace("Istanbul", "İstanbul").replace("Canakkale", "Çanakkale")


def best_spelling(record, name):
    """GeoNames'in öbür adları içinde Diyanet adının düzgün yazılışı."""
    options = [n for n in [record[1], *record[3].split(",")]
               if normalize(n) == normalize(name) and n != n.upper()]
    # Eşitlikte listenin başındaki, yani GeoNames'in asıl adı kalır.
    return max(options, key=lambda n: sum(c in TURKISH for c in n), default=None)


def diyanet_places():
    """(ülke kodu, il veya None, Türkçe ad, İngilizce ad)"""
    codes = diyanet.load_country_codes() | EXTRA_CODES
    countries = json.loads(diyanet.cached("geonames/ulkeler.json", "https://ezanvakti.emushaf.net/ulkeler"))

    def places_of(country):
        first = diyanet.region_list("country", CountryId=country["UlkeID"])
        states = first["StateList"] or []
        groups = [(None, first["StateRegionList"] or [])]
        if len(states) > 1:
            groups = [(s["SehirAdi"], diyanet.region_list("state", CountryId=country["UlkeID"],
                                                         StateId=s["SehirID"])["StateRegionList"] or [])
                      for s in states]
        code = codes[country["UlkeAdiEn"].upper()]
        return [(code, state, bare(r["IlceAdi"]), bare(r["IlceAdiEn"])) for state, regions in groups
                for r in regions]

    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        return [place for places in pool.map(places_of, countries) for place in places]


def country_names():
    names = {}
    for line in diyanet.cached("geonames/countryInfo.txt", GEONAMES + "countryInfo.txt").decode().splitlines():
        if not line.startswith("#"):
            names[line.split("\t")[0]] = line.split("\t")[4]
    for feature in json.loads(COUNTRIES.read_text())["features"]:
        p = feature["properties"]
        if p["ISO_A2_EH"] in names and p["TYPE"] != "Indeterminate" and p["NAME_TR"]:
            if p["ISO_A2"] == p["ISO_A2_EH"] or p["ISO_A2_EH"] in ("NO", "FR", "XK"):
                names[p["ISO_A2_EH"]] = p["NAME_TR"]
    return names | {NORTH_CYPRUS: "Kuzey Kıbrıs Türk Cumhuriyeti"}


def main():
    states = dict(line.split("\t")[:2] for line in
                  download("admin1CodesASCII.txt").read_text().splitlines())
    turkey = read_dump("TR")
    records = {f[0]: f for f in read_dump("cities500") if f[7] not in ABANDONED}

    # Türkiye'nin ilçeleri: varsa aynı adlı merkez yerleşim, yoksa ilçenin kendi noktası.
    districts = {f[11]: f for f in turkey if f[7] == "ADM2" and f[11]}
    towns = collections.defaultdict(list)
    for f in turkey:
        if f[6] == "P" and f[11] in districts and f[7] not in ABANDONED:
            towns[f[11]].append(f)
    district_names, seats = {}, {}
    for code, district in districts.items():
        name = district[1].removesuffix(" İlçesi").removesuffix(" District").strip()
        district_names[code] = name
        same = [f for f in towns[code] if f[7] in ("PPLA2", "PPLA", "PPLC") or normalize(f[1]) == normalize(name)]
        seat = max(same, key=lambda f: (f[7] in ("PPLC", "PPLA", "PPLA2"), int(f[14] or 0)), default=district)
        seat = list(seat)
        if seat[7] not in ("PPLC", "PPLA"):  # il merkezi kendi adını korur
            seat[1] = name
            seat[14] = str(max(int(seat[14] or 0), int(district[14] or 0)))
        records[seat[0]] = seat
        seats[normalize(states["TR." + district[10]].removesuffix(" Province")), normalize(name)] = seat[0]

    index = collections.defaultdict(set)
    for key, f in records.items():
        for name in {normalize(n) for n in [f[1], f[2], *f[3].split(",")]}:
            if name:
                index[f[8], name].add(key)

    matched, total = collections.Counter(), collections.Counter()
    unmatched = []
    names = {key: name for key, name in turkish_names(records).items() if records[key][8] != "TR"}
    for code, state, turkish, english in diyanet_places():
        group = "Türkiye" if code == "TR" else "öbür ülkeler"
        total[group] += 1
        found = set(index[code, normalize(english)] | index[code, normalize(turkish)])
        if code == "TR":
            state_key = normalize(state)
            found = {k for k in found if normalize(province(states["TR." + records[k][10]])) == state_key}
            seat = seats.get((state_key, normalize(turkish)))
            found = {seat} if seat else found
        elif state:
            same = {k for k in found if normalize(states.get(f"{code}.{records[k][10]}", "")) == normalize(state)}
            found = same or found
        if not found:
            unmatched.append((code, state, turkish))
            continue
        matched[group] += 1
        key = max(found, key=lambda k: int(records[k][14] or 0))
        f = records[key]
        north_cyprus = f[17] == NORTH_CYPRUS_ZONE
        exonym = normalize(turkish) != normalize(english) and int(f[14] or 0) >= EXONYM_POPULATION
        if code == "TR" or north_cyprus or (exonym and key not in names):
            names[key] = best_spelling(f, turkish) or (title(turkish) if code == "TR" else turkish.title())

    rows = []
    for key, f in records.items():
        name = names.get(key, f[1])
        if f[8] == "TR":
            region = province(states.get("TR." + f[10], ""))
            district = district_names.get(f[11])
            if district and district != "Merkez" and normalize(district) not in (normalize(name), normalize(region)):
                region = f"{district}, {region}"
        else:
            region = states.get(f"{f[8]}.{f[10]}", "")
        elevation = int(f[15] or f[16] or 0)
        rows.append(Row(name, f[1] if f[1] != name else "", NORTH_CYPRUS if f[17] == NORTH_CYPRUS_ZONE else f[8],
                        region, f[17], float(f[4]), float(f[5]), 0 if elevation == -9999 else elevation,
                        int(f[14] or 0)))
    rows.sort(key=lambda r: (-r.population, r.code, r.name, r.latitude, r.longitude))

    regions = {name: i for i, name in enumerate(sorted({r.region for r in rows}))}
    zones = {name: i for i, name in enumerate(sorted({r.zone for r in rows}))}
    used = {r.code for r in rows}
    lines = ["\t".join(zones), "\t".join(regions),
             "\t".join(f"{code}={name}" for code, name in sorted(country_names().items()) if code in used)]
    lines += [f"{r.name}\t{r.alt}\t{r.code}\t{regions[r.region]}\t{zones[r.zone]}\t{r.latitude:.4f}\t"
              f"{r.longitude:.4f}\t{r.elevation}\t{r.population}" for r in rows]
    path = DUMP / "places.tsv"
    path.write_text("\n".join(lines) + "\n")
    print(f"{len(rows)} yer, {len(used)} ülke, {len(zones)} saat dilimi, {len(districts)} Türkiye ilçesi, "
          f"{path.stat().st_size / 1e6:.1f} MB")
    for group in total:
        print(f"Diyanet listesi, {group}: {total[group]} yerin {matched[group]} tanesi eşleşti")
    (DUMP / "unmatched.txt").write_text("\n".join(map(str, unmatched)))


if __name__ == "__main__":
    main()
