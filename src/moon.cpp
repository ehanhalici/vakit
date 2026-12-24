#include "moon.hpp"

#include <algorithm>
#include <cmath>

#include "internal.hpp"
#include "moon_data.inc"
#include "sofam.h"

namespace vakit {

using namespace internal;

namespace {

constexpr double kAuKm = DAU / 1000;
constexpr double kMoonRadiusKm = 1737.4;
constexpr double kDay = DAYSEC;
constexpr double kSynodicMonth = 29.530588853 * kDay;
constexpr double kHorizonRefraction = 34.0 / 60;

// Yer merkezinden Ay, GCRS, au ve au/gün.
void geocentric_moon(Jd tt, double pv[2][3]) {
    iauMoon98(tt.day, tt.fraction, pv);
    double days = (tt.day - kFirstDay) + tt.fraction;
    int segment = int(std::floor(days / kSpan));
    if (segment < 0 || segment >= kSegments) return;
    double x = 2 * (days / kSpan - segment) - 1;
    for (int axis = 0; axis < 3; ++axis) {
        const short* c = kCorrection[segment][axis];
        double b1 = 0, b2 = 0;  // Clenshaw
        for (int n = kTerms - 1; n > 0; --n) {
            double b = 2 * x * b1 - b2 + c[n];
            b2 = b1, b1 = b;
        }
        pv[0][axis] += (x * b1 - b2 + c[0]) * kUnit / kAuKm;
    }
}

Direction moon_direction(Jd tt, const iauASTROM& astrom) {
    double heliocentric[2][3], earth[2][3], moon[2][3];
    iauEpv00(tt.day, tt.fraction, heliocentric, earth);
    geocentric_moon(tt, moon);
    iauPvppv(earth, moon, moon);
    return apparent_direction(moon, astrom);
}

// Ay olaylarının kökü: işareti [low, high] içinde değişen işlev, 1 ms.
template <class Function>
double root(Function function, double low, double high) {
    bool rising = function(high) > 0;
    while (high - low > 1e-3) {
        double middle = (low + high) / 2;
        ((function(middle) > 0) == rising ? high : low) = middle;
    }
    return high;
}

}  // namespace

MoonPosition moon_position(double time, const Location& location,
                           const Atmosphere& atmosphere, const EarthOrientation& earth) {
    Jd utc = to_jd(time);
    iauASTROM astrom = observer(utc, location, earth);
    Direction direction = moon_direction(utc_to_tt(utc), astrom);
    Horizontal moon = to_horizontal(direction, astrom);
    double distance = direction.distance_au * kAuKm;
    return {moon.altitude, moon.altitude + refraction(moon.altitude, atmosphere),
            moon.azimuth, moon.hour_angle, distance,
            std::asin(kMoonRadiusKm / distance) * DR2D};
}

Location sublunar_point(double time) {
    Jd utc = to_jd(time), tt = utc_to_tt(utc);
    iauASTROM astrom;
    double equation_of_origins;
    iauApci13(tt.day, tt.fraction, &astrom, &equation_of_origins);
    return overhead_point(moon_direction(tt, astrom), astrom, utc);
}

MoonPhase moon_phase(double time) {
    Jd tt = utc_to_tt(to_jd(time));
    iauASTROM astrom;
    double equation_of_origins, ecliptic[3][3];
    iauApci13(tt.day, tt.fraction, &astrom, &equation_of_origins);
    Direction sun = sun_direction(tt, astrom), moon = moon_direction(tt, astrom);

    iauEcm06(tt.day, tt.fraction, ecliptic);
    double vector[3], sun_longitude, moon_longitude, latitude;
    iauRxp(ecliptic, sun.unit, vector);
    iauC2s(vector, &sun_longitude, &latitude);
    iauRxp(ecliptic, moon.unit, vector);
    iauC2s(vector, &moon_longitude, &latitude);

    double elongation = iauSepp(sun.unit, moon.unit);
    // Ay'dan bakınca güneş ile yer arasındaki açı.
    double phase_angle = std::atan2(sun.distance_au * std::sin(elongation),
                                    moon.distance_au - sun.distance_au * std::cos(elongation));
    return {iauAnp(moon_longitude - sun_longitude) * DR2D, elongation * DR2D,
            (1 + std::cos(phase_angle)) / 2, moon.distance_au * kAuKm};
}

PhaseName phase_name(const MoonPhase& phase) {
    constexpr double kHalfDay = 180 * kDay / kSynodicMonth;  // 12 saatlik ilerleme, derece
    int quarter = int(std::lround(phase.longitude / 90));
    if (std::fabs(phase.longitude - quarter * 90) < kHalfDay) {
        return PhaseName(quarter % 4 * 2);
    }
    return PhaseName(int(phase.longitude / 90) * 2 + 1);
}

double moon_phase_time(double near, double longitude) {
    double time = near;
    // Ay'ın hızı ortalamadan en çok beşte bir ayrılır; her adımda hata o kadar küçülür.
    for (int i = 0; i < 20; ++i) {
        double step = wrap_degrees(longitude - moon_phase(time).longitude) / 360 * kSynodicMonth;
        time += step;
        if (std::fabs(step) < 1e-3) break;
    }
    return time;
}

double next_moon_phase(double after, double longitude) {
    double ahead = iauAnp((longitude - moon_phase(after).longitude) * DD2R) / D2PI;
    double time = moon_phase_time(after + ahead * kSynodicMonth, longitude);
    return time > after ? time : moon_phase_time(time + kSynodicMonth, longitude);
}

double previous_moon_phase(double before, double longitude) {
    double behind = iauAnp((moon_phase(before).longitude - longitude) * DD2R) / D2PI;
    double time = moon_phase_time(before - behind * kSynodicMonth, longitude);
    return time <= before ? time : moon_phase_time(time - kSynodicMonth, longitude);
}

MoonEvents moon_events(double start, double end, const Location& location,
                       const EarthOrientation& earth) {
    constexpr double kStep = 600;
    // İki örnek arasında yükseklik, uçları birleştiren doğrudan en çok bu kadar ayrılır:
    // saat açısının ivmesi, derece/s^2, çarpı aralığın karesinin sekizde biri.
    constexpr double kBulge = DR2D * 7.2921e-5 * 7.2921e-5 / 8;
    struct Sample {
        double time, limb, hour_angle;  // limb: üst kenarın ufuktan yüksekliği
    };
    auto sample = [&](double time) {
        MoonPosition moon = moon_position(time, location, {}, earth);
        return Sample{time, moon.altitude + moon.semidiameter + kHorizonRefraction, moon.hour_angle};
    };
    auto upper_limb = [&](double time) { return sample(time).limb; };
    auto hour_angle = [&](double time) { return sample(time).hour_angle; };

    Sample last = sample(start);
    MoonEvents events{{}, {}, {}, last.limb > 0};
    // Yüksek enlemde Ay birkaç dakikalığına doğup batabilir. Uçların ikisi de aynı yanda ama
    // ufka yakınsa aralık, arada geçiş olamayacağı anlaşılana dek bölünür.
    auto find_horizon = [&](auto& self, const Sample& a, const Sample& b) -> void {
        const double span = b.time - a.time;
        if ((a.limb > 0) != (b.limb > 0)) {
            (b.limb > 0 ? events.rises : events.sets).push_back(root(upper_limb, a.time, b.time));
        } else if (span > 1 && std::min(std::fabs(a.limb), std::fabs(b.limb)) < kBulge * span * span) {
            const Sample middle = sample((a.time + b.time) / 2);
            self(self, a, middle);
            self(self, middle, b);
        }
    };
    while (last.time < end) {
        const Sample next = sample(std::min(last.time + kStep, end));
        find_horizon(find_horizon, last, next);
        if (last.hour_angle <= 0 && next.hour_angle > 0 && next.hour_angle < 90) {
            events.transit = root(hour_angle, last.time, next.time);
        }
        last = next;
    }
    return events;
}

}  // namespace vakit
