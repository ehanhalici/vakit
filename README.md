# Vakit

Sun position, sunrise, sunset and Diyanet (Turkey) prayer times for any place on Earth. The calculation is a small C++17 library built on the official IAU SOFA routines. It does not depend on the graphical interface, a Dear ImGui window that shows the results.

## Features

* **Sun position:** altitude, azimuth and hour angle for an observer on the ground, including light time, aberration, precession, nutation, parallax and optional refraction.
* **Sun events:** sunrise, sunset and solar noon for a local date, using the standard -50' horizon. Polar day and polar night are reported as such instead of returning a made-up time.
* **Prayer times:** imsak, güneş, öğle, ikindi, akşam and yatsı by the current Diyanet method, including the estimation (takdir) rule for high latitudes.

## Library

```cpp
#include "prayer.hpp"
using namespace vakit;

Location istanbul{41.01384, 28.94966};
Date date{2027, 1, 1};
double utc_offset = 3 * 3600;                         // seconds

SunEvents sun = sun_events(date, istanbul, utc_offset);
PrayerCalendar calendar(istanbul, "TR");              // ISO country code
auto times = calendar.times(date, utc_offset);        // empty if undefined (polar night near the pole)
```

All times are Unix seconds (UTC). `make lib` produces `build/libvakit.a`; add `src/` to the include path. See [src/sun.hpp](src/sun.hpp) and [src/prayer.hpp](src/prayer.hpp).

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

`Method::DiyanetCalendar` (default) reproduces the published calendar. `Method::Astronomical` keeps the same angles and margins but uses the Sun's position at the moment of each prayer, without rounding.

## Accuracy

| Compared with | Result |
|---|---|
| NASA JPL Horizons, 640 positions | altitude within 0.43", azimuth within 1.12" (above 1" only at latitude 89.5°) |
| USNO, 293 events | within 31.2 s; USNO rounds to the minute, which alone accounts for 30 s |
| Diyanet, below 44.5° latitude, 137,051 times | 94.4% identical, 100% within 1 minute |
| Diyanet, above 44.5° latitude, 121,386 times | 92.1% identical, 99.0% within 1 minute |

The Horizons figures use measured Earth orientation data. Without it (the default) the error in altitude reaches about 11", or roughly one second of time.

The Diyanet data covers 131 places in 50 countries, 2021 to 2027. Diyanet does not publish the coordinates it uses, so the test takes them from GeoNames. If the coordinates are instead fitted on half of the days and checked on the other half, 98.8% (below 44.5°) and 97.5% (above) are identical, so most one-minute differences come from the coordinates.

Known limits:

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
* GLEW (`libglew-dev`)
* OpenGL libraries (`libgl1-mesa-dev`)

## Build and Installation

1. Navigate to the project directory.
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
make test
```

To print the Diyanet comparison place by place, run `build/test_diyanet all`. The reference data can be downloaded again with the scripts in `tools/`.
