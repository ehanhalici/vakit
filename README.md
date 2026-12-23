# Vakit

Sun and Moon positions, rise and set times, Moon phases, and the Diyanet (Turkey) prayer times and Hijri calendar for any place on Earth. The calculation is a small C++17 library built on the official IAU SOFA routines and JPL data. It does not depend on the graphical interface, a Dear ImGui window with a world map that shows the results.

## Features

* **Sun position:** altitude, azimuth and hour angle for an observer on the ground, including light time, aberration, precession, nutation, parallax and optional refraction.
* **Sun events:** sunrise, sunset and solar noon for a local date, using the standard -50' horizon. Polar day and polar night are reported as such instead of returning a made-up time.
* **Moon:** topocentric position, rise, transit and set, phase, illumination, age, and the times of new moon, quarters and full moon.
* **Prayer times, in two layers:** the moments when each sign really occurs in the sky (`solar_prayer_times`), and the calendar Diyanet derives from them (`PrayerCalendar`), including the estimation (takdir) rule for high latitudes. Hover over a prayer in the interface to see the difference.
* **Hijri calendar:** the date by the current Diyanet rule, with the conjunction and the first possible sighting of the crescent for each month. `religious_date` moves to the next day at Diyanet's akşam rather than at midnight.
* **Places:** 237,887 cities, towns and districts with Turkish names, time zone and elevation, including every district of Turkey. Search by name or look up the nearest place, country and elevation of any point.

## Interface

* **Sky:** a world map with the Sun, the Moon in its current phase, their paths over the next 24 hours, and day, twilight and night. The top shows only the Hijri and the Gregorian date.
* **Place selection** (`Yer seç`): zoom, drag and click anywhere, or search for a city or district. Province borders appear as you zoom in, then district borders.
* The strip at the bottom shows the selected place with its UTC offset and elevation, and its prayer times. Drag the day bar to change the time; click the date for a calendar. Hover over the Sun, the Moon, the Hijri date or a prayer for details.

The last selected place is kept in `vakit.conf` and restored at the next start:

| System | Folder |
|---|---|
| Linux | `$XDG_CONFIG_HOME/vakit`, by default `~/.config/vakit` |
| macOS | `~/Library/Application Support/vakit` |
| Windows | `%APPDATA%\vakit` |
| Android | given by the app (its internal data path) |

Only the Linux interface exists today; the other rules are in [src/settings.cpp](src/settings.cpp) for later ones.

## Library

```cpp
#include "hijri.hpp"
#include "moon.hpp"
#include "prayer.hpp"
using namespace vakit;

Location istanbul{41.01384, 28.94966};
Date date{2027, 1, 1};
double utc_offset = 3 * 3600;                         // seconds

SunEvents sun = sun_events(date, istanbul, utc_offset);
PrayerCalendar calendar(istanbul, "TR");              // ISO country code
auto times = calendar.times(date, utc_offset);        // empty if undefined (polar night near the pole)
SolarPrayerTimes sky = solar_prayer_times(date, istanbul, "TR", utc_offset);  // no margins or rounding

MoonPosition moon = moon_position(sun.sunset.time, istanbul);
MoonPhase phase = moon_phase(sun.sunset.time);
HijriDate hijri = hijri_date(date);
HijriDate tonight = hijri_date(religious_date(sun.sunset.time + 3600, utc_offset, calendar));
```

All times are Unix seconds (UTC). `make lib` produces `build/libvakit.a`; add `src/` to the include path. See [src/sun.hpp](src/sun.hpp), [src/moon.hpp](src/moon.hpp), [src/prayer.hpp](src/prayer.hpp), [src/hijri.hpp](src/hijri.hpp) and [src/places.hpp](src/places.hpp).

## Prayer time method

| | Sun | Margin (temkin) |
|---|---|---|
| İmsak | -18° | 0 |
| Güneş | -0.8333° | -7 min |
| Öğle | solar noon | +5 min |
| İkindi | shadow = object + noon shadow | +4 min |
| Akşam | -0.8333° | +7 min |
| Yatsı | -17°, or -16° (see below) | 0 |

The angles, margins and high-latitude rule come from the [published criteria](https://awqatsalah.com/sub/34/tespit-kriterleri) and the [temkin page](https://vakithesaplama.diyanet.gov.tr/temkin.php). These details are not documented; they were inferred from the published tables:

* The Sun's position is taken once a day, at 00:00 UTC, and the result is rounded to the nearest minute.
* Yatsı uses -16° north of 44.5°, and also in the whole of every country in this list: BA, CA, CN, FR, HR, IT, KZ, MN, RO, RS, RU, US.
* The start, end and smoothing of the high-latitude estimation period.

## Hijri month method

Diyanet [states](https://vakithesaplama.diyanet.gov.tr/haritalar.php) the criteria of the 1978 Istanbul conference: at least 8° between Moon and Sun after conjunction, and the Moon at least 5° high at sunset. A crescent that can be seen anywhere on Earth counts for everyone. Sighting means [after sunset](https://vakithesaplama.diyanet.gov.tr/hicri_farki.php), so the classical question of a crescent seen by day, before or after noon, does not arise.

The date follows the single calendar adopted at the 2016 Istanbul congress. Its rule is written out in the [booklet](https://tarjih.or.id/wp-content/uploads/2025/06/Pocket-Book-of-KHGT.pdf) of Muhammadiyah, which uses the same calendar, and in a [study](https://ejournal.um.edu.my/index.php/RIS/article/download/31861/13456/139810) of it (Zakuwa and Sa'adan, 2021):

* The month starts on the day after the UTC date of the first sighting. That is the moment the geocentric angle reaches 8°, as measured from Diyanet's maps.
* If that moment is past midnight UTC but the crescent can still be seen that evening on the American mainland (5°), the month starts one day earlier, provided that the conjunction came before dawn in New Zealand. Dawn is taken at -18° in Wellington, which reproduces the booklet's example to within a second. That the 5° include refraction was inferred from the published months.
* Two months of the official calendar do not follow this rule and are listed as exceptions in [src/hijri.cpp](src/hijri.cpp). Diyanet gives no reason for either.
  * Zilkade 1444 (May 2023): the conditions are met with room to spare, and Diyanet's own map shows western Alaska inside the visible area. The study above also finds them met, which gives 20 May; the official date is 21 May.
  * Zilhicce 1453 (March 2032): a borderline case. On the mainland only the western tip of Alaska qualifies, by 0.03° or two minutes.

`hijri_date` gives one date to the whole civil day, as in Diyanet's tables. Religiously the day begins at akşam, so the interface changes the Hijri date at Diyanet's akşam time.

## Map and place data

| File | Source |
|---|---|
| `data/places.tsv` | [GeoNames](https://www.geonames.org) (CC BY 4.0), with names from Diyanet's place list; made by [tools/build_places.py](tools/build_places.py) |
| `data/map.bin` | [Natural Earth](https://www.naturalearthdata.com) 1:50m (public domain); made by [tools/build_map.py](tools/build_map.py) |
| `data/borders.bin` | Coasts, provinces and districts from [geoBoundaries](https://www.geoboundaries.org) CGAZ (CC BY 4.0), simplified to about 220 m; lakes from Natural Earth 1:10m; made by [tools/build_borders.py](tools/build_borders.py) |
| `data/elevation.bin` | NOAA ETOPO1 (public domain), averaged to 10'; made by [tools/build_map.py](tools/build_map.py) |

Diyanet publishes no coordinates, so its places are matched to GeoNames by name: 867 of 869 in Turkey and 6,908 of 7,648 elsewhere. Most of the rest are spelled differently in Diyanet's list. The borders show what the source calls the first and second level below the country; in some countries the second level is larger than a district.

For a point away from any town the elevation is an average over about 18 km, marked with ≈.

## Accuracy

| Compared with | Result |
|---|---|
| NASA JPL Horizons, 640 positions | altitude within 0.43", azimuth within 1.12" (above 1" only at latitude 89.5°) |
| USNO, 293 events | within 31.2 s; USNO rounds to the minute, which alone accounts for 30 s |
| JPL Horizons, Moon, 640 positions | altitude within 0.47", azimuth within 1.14" (above 1" only at latitude 89.5°) |
| JPL Horizons, Moon from 1900 to 2100, 400 moments | angle to the Sun within 0.20", distance within 0.1 km |
| USNO, 172 Moon rise, transit and set times | within 30.4 s, again mostly rounding |
| Diyanet month starts, 2022 to 2035 | all 174 identical, 2 of them through the exception list |
| Diyanet daily Hijri dates, 2021 to 2027 | all 1,635 days identical |
| Diyanet crescent maps, 45 months | conjunction and first sighting within 1 minute |
| Diyanet, below 44.5° latitude, 137,051 times | 94.4% identical, 100% within 1 minute |
| Diyanet, above 44.5° latitude, 121,386 times | 92.1% identical, 99.0% within 1 minute |

The Horizons figures use measured Earth orientation data. Without it (the default) the error in altitude reaches about 11", or roughly one second of time.

The Diyanet data covers 131 places in 50 countries, 2021 to 2027. Diyanet does not publish the coordinates it uses, so the test takes them from GeoNames. If the coordinates are instead fitted on half of the days and checked on the other half, 98.8% (below 44.5°) and 97.5% (above) are identical, so most one-minute differences come from the coordinates.

Known limits:

* Outside 1900-2100 the Moon has no JPL correction and is off by up to about 20". Before 1960 the UTC time scale itself is uncertain by up to about half a minute.
* Published USNO phase times drift from these by up to 14 s towards 2030, in the same direction for every phase. This looks like a different forecast of the Earth's rotation.
* One archived Diyanet page gives wrong Hijri dates for 18 days of 2024; the date shown by the other pages is used there.
* Diyanet did not always apply the current month rule before 2016. Of 15 maps read from those years, one month start differs.
* The worldwide comparison rests on the 2027 table (79 places, plus the last days of 2026). Diyanet only serves the current table; older ones come from the Wayback Machine and cover fewer places: 8 in 2021, 43 in 2022 (38 of them in Turkey), 12 in 2023, 16 in 2024 and 14 in 2025. The 2021-2023 copies hold one to three months each.
* Above 44.5° only the rule in use since 2023 is implemented. The -16° yatsı in the countries above is also newer than May 2022, when Toronto still used -17°.
* Near the latitude where the Sun just reaches -18° in summer, a kilometre can move the last day with a real imsak. Imsak and yatsı then differ by several minutes (up to 4 in Stuttgart and Deggendorf, 12 in Lillestrøm and Yakutsk).
* Longyearbyen (78° N) differs by up to 37 minutes on a few days in early November. The cause is not known.
* South of -44.5° Diyanet prints 00:00 when a sign does not occur; this library returns an estimate with `estimated = true`.
* In March 2021 Diyanet's table for Brisbane is one hour late, as if daylight saving time applied there. Those 31 days are left out of the figures.

## Screenshot

![Example Interface](example.png)

## Prerequisites

If you are running NixOS or have the Nix package manager installed, no manual dependency installation is required. Otherwise, ensure you have the following installed:

* A C++17 compatible compiler (e.g., `g++`)
* `make`
* GLFW 3 (`libglfw3-dev`)
* OpenGL libraries (`libgl1-mesa-dev`)

## Build and Installation

1. Clone with the ImGui submodule: `git clone --recursive https://github.com/ehanhalici/vakit.git`, or run `git submodule update --init` in an existing clone. Then enter the project directory.
2. (Optional) If you use Nix, drop into the development shell to automatically load all required dependencies:

```bash
   nix-shell

```

3. Build and start the interface:

```bash
make
```

```bash
./main
```

## Tests

The library and its tests need neither GLFW nor OpenGL, and run offline against the reference data in `tests/data/`:

```bash
make -j5 test
```

To print the Diyanet comparison place by place, run `build/test_diyanet all`. The reference data can be downloaded again with the scripts in `tools/`.
