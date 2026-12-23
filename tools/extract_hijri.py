#!/usr/bin/env python3
"""Namaz vakti tablolarındaki günlük hicri tarihleri çıkarır: tests/data/hijri_days.csv

Kaynak, tools/fetch_diyanet.py'nin önbelleğidir; ağa bağlanmaz.

tests/data/hijri_months.csv (2022-2035 ay başları) elle derlendi:
vakithesaplama.diyanet.gov.tr > Dini Günler Listesi. Site betik isteklerini
reddettiği (403) için listeler tarayıcıda açılıp kopyalandı.
"""
import collections
import csv
import datetime
import html
import pathlib
import re

ROOT = pathlib.Path(__file__).parent.parent
GREGORIAN = "OCAK ŞUBAT MART NİSAN MAYIS HAZİRAN TEMMUZ AĞUSTOS EYLÜL EKİM KASIM ARALIK".split()
HIJRI = [  # her ayın geçen yazılışları
    ("MUHARREM",), ("SAFER",), ("REBİÜLEVVEL", "R.EVVEL", "REBIULEVVEL"),
    ("REBİÜLAHİR", "R.AHİR", "REBIULAHIR"), ("CEMAZİYELEVVEL", "C.EVVEL", "CEMAZIYELEVVEL"),
    ("CEMAZİYELAHİR", "C.AHİR", "CEMAZIYELAHIR"), ("RECEP", "RECEB"), ("ŞABAN",), ("RAMAZAN",),
    ("ŞEVVAL",), ("ZİLKADE", "ZILKADE"), ("ZİLHİCCE", "ZILHICCE"),
]


def upper(text):
    return text.replace("i", "İ").replace("ı", "I").upper()


def hijri_month(name):
    name = upper(name)
    matches = [i for i, names in enumerate(HIJRI, 1)
               if any(name == n or name == upper(n) or name.replace("İ", "I") == n for n in names)]
    if len(matches) != 1:
        raise ValueError(f"bilinmeyen hicri ay: {name}")
    return matches[0]


def cells(page):
    for row in re.findall(r"<tr[^>]*>(.*?)</tr>", page, re.S | re.I):
        yield [" ".join(html.unescape(re.sub("<[^>]+>", " ", cell)).split())
               for cell in re.findall(r"<td[^>]*>(.*?)</td>", row, re.S | re.I)]


def table_days():
    """Gün -> {hicri tarih: kaç sayfada}."""
    days = collections.defaultdict(collections.Counter)
    for path in sorted((ROOT / ".cache/diyanet").glob("*/*.html")):
        if path.parent.name not in ("archive", "live"):
            continue
        page = path.read_text("utf8", "replace")
        # 2023'ten eski tablolarda hicri sütun yok; yalnız ilk satırın (sayfanın alındığı
        # günün) hicri tarihi sayfa başında yazıyor.
        title = re.search(r'ti-hicri">\s*([^<]*?)\s*<', page)
        for i, cell in enumerate(c for c in cells(page) if len(c) >= 7):
            hijri = re.fullmatch(r"(\d{1,2}) (\S+) (14\d\d)", cell[1])
            if not hijri and i == 0 and title and len(cell) == 7:
                hijri = re.fullmatch(r"(\d{1,2}) (\S+) (14\d\d)", title[1])
            dotted = re.fullmatch(r"(\d\d)\.(\d\d)\.(\d{4})", cell[0])
            named = re.match(r"(\d\d) (\S+) (\d{4})", cell[0])
            if not hijri or not (dotted or named):
                continue
            if dotted:
                day = datetime.date(*map(int, dotted.groups()[::-1]))
            elif upper(named[2]) in GREGORIAN:
                day = datetime.date(int(named[3]), GREGORIAN.index(upper(named[2])) + 1,
                                    int(named[1]))
            else:
                continue
            days[day][int(hijri[3]), hijri_month(hijri[2]), int(hijri[1])] += 1
    return days


def main():
    days = table_days()
    rows = [(day, *hijri, pages) for day in sorted(days)
            for hijri, pages in sorted(days[day].items())]
    with (ROOT / "tests/data/hijri_days.csv").open("w", newline="") as file:
        writer = csv.writer(file, lineterminator="\n")
        writer.writerow("date year month day pages".split())
        writer.writerows(rows)
    print(f"{len(days)} gün, {len(rows)} satır")


if __name__ == "__main__":
    main()
