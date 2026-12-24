#include "sun.hpp"

#include <algorithm>
#include <cmath>

#include "internal.hpp"
#include "sofam.h"

namespace vakit {
namespace internal {
namespace {

constexpr double kUtcBegins = 2436934.5;  // 1 Ocak 1960

// TT-UT1, saniye. Espenak ve Meeus'un NASA'da kullanılan çokterimlileri:
// https://eclipse.gsfc.nasa.gov/SEcat5/deltatpoly.html
double delta_t(double year) {
    static constexpr struct {
        double until, origin, unit;
        double coefficients[8];
    } kPieces[] = {
        {500, 0, 100, {10583.6, -1014.41, 33.78311, -5.952053, -0.1798452, 0.022174192, 0.0090316521}},
        {1600, 1000, 100, {1574.2, -556.01, 71.23472, 0.319781, -0.8503463, -0.005050998, 0.0083572073}},
        {1700, 1600, 1, {120, -0.9808, -0.01532, 1 / 7129.0}},
        {1800, 1700, 1, {8.83, 0.1603, -0.0059285, 0.00013336, -1 / 1174000.0}},
        {1860, 1800, 1, {13.72, -0.332447, 0.0068612, 0.0041116, -0.00037436, 0.0000121272,
                         -0.0000001699, 0.000000000875}},
        {1900, 1860, 1, {7.62, 0.5737, -0.251754, 0.01680668, -0.0004473624, 1 / 233174.0}},
        {1920, 1900, 1, {-2.79, 1.494119, -0.0598939, 0.0061966, -0.000197}},
        {1941, 1920, 1, {21.20, 0.84493, -0.076100, 0.0020936}},
        {1961, 1950, 1, {29.07, 0.407, -1 / 233.0, 1 / 2547.0}},
    };
    if (year < -500) return -20 + 32 * std::pow((year - 1820) / 100, 2);
    const auto* piece = kPieces;
    while (year >= piece->until) ++piece;
    double value = 0, x = (year - piece->origin) / piece->unit;
    for (int i = 7; i >= 0; --i) value = value * x + piece->coefficients[i];
    return value;
}

bool before_utc(Jd utc) { return utc.day + utc.fraction < kUtcBegins; }

}  // namespace

Jd to_jd(double time) {
    double day = std::floor(time / DAYSEC);
    // Gece yarısının hemen altında bölme yukarı yuvarlanabilir; kalan eksi olmamalı.
    double seconds = std::max(0.0, time - day * DAYSEC);
    if (kUnixEpochJd + day < kUtcBegins) return {kUnixEpochJd + day, seconds / DAYSEC};
    int year, month, month_day, hour = int(seconds / 3600);
    double fraction;
    iauJd2cal(kUnixEpochJd, day, &year, &month, &month_day, &fraction);
    seconds -= hour * 3600.0;
    int minute = int(seconds / 60);
    seconds -= minute * 60.0;
    // Dtf2d, artık saniye eklenen günün 86401 saniye sürdüğünü hesaba katar.
    Jd utc;
    iauDtf2d("UTC", year, month, month_day, hour, minute, seconds, &utc.day, &utc.fraction);
    return utc;
}

Jd utc_to_ut1(Jd utc, double dut1) {
    if (before_utc(utc)) return {utc.day, utc.fraction + dut1 / DAYSEC};
    Jd ut1;
    iauUtcut1(utc.day, utc.fraction, dut1, &ut1.day, &ut1.fraction);
    return ut1;
}

Jd utc_to_tt(Jd utc) {
    if (before_utc(utc)) {
        double year = 2000 + (utc.day + utc.fraction - 2451544.5) / 365.2425;
        return {utc.day, utc.fraction + delta_t(year) / DAYSEC};
    }
    Jd tai, tt;
    iauUtctai(utc.day, utc.fraction, &tai.day, &tai.fraction);
    iauTaitt(tai.day, tai.fraction, &tt.day, &tt.fraction);
    return tt;
}

double wrap_degrees(double angle) {  // (-180, 180]
    return iauAnpm(angle * DD2R) * DR2D;
}

Direction apparent_direction(const double barycentric[2][3], const iauASTROM& astrom) {
    constexpr double kLightTimePerAu = 499.004784 / DAYSEC;  // gün
    auto position = const_cast<double*>(barycentric[0]);
    auto velocity = const_cast<double*>(barycentric[1]);
    double vector[3];
    iauPmp(position, const_cast<double*>(astrom.eb), vector);
    double light_time = iauPm(vector) * kLightTimePerAu;
    iauPpsp(vector, -light_time, velocity, vector);

    Direction result;
    double geometric[3];
    iauPn(vector, &result.distance_au, geometric);
    iauAb(geometric, const_cast<double*>(astrom.v), astrom.em, astrom.bm1, result.unit);
    return result;
}

void to_cirs(const Direction& direction, const iauASTROM& astrom, double* ra, double* dec) {
    double cirs[3];
    iauRxp(const_cast<double(*)[3]>(astrom.bpn), const_cast<double*>(direction.unit), cirs);
    iauC2s(cirs, ra, dec);
}

Direction sun_direction(Jd tt, const iauASTROM& astrom) {
    double heliocentric[2][3], barycentric[2][3], sun[2][3];
    iauEpv00(tt.day, tt.fraction, heliocentric, barycentric);
    iauPvmpv(barycentric, heliocentric, sun);
    return apparent_direction(sun, astrom);
}

Location overhead_point(const Direction& direction, const iauASTROM& astrom, Jd utc) {
    Jd ut1 = utc_to_ut1(utc, 0);
    double cirs[3], ra, latitude, height;
    iauRxp(const_cast<double(*)[3]>(astrom.bpn), const_cast<double*>(direction.unit), cirs);
    // Yer basık olduğundan, yakındaki Ay için haritadaki enlem dik açıklıktan biraz farklıdır.
    iauSxp(direction.distance_au * DAU, cirs, cirs);
    iauGc2gd(WGS84, cirs, &ra, &latitude, &height);
    return {latitude * DR2D, wrap_degrees((ra - iauEra00(ut1.day, ut1.fraction)) * DR2D)};
}

iauASTROM observer(Jd utc, const Location& location, const EarthOrientation& earth) {
    // iauApco13'ün adımları; ondan farkı 1960 öncesinde TT'nin Delta T ile bulunmasıdır.
    const Jd tt = utc_to_tt(utc), ut1 = utc_to_ut1(utc, earth.dut1);
    double heliocentric[2][3], barycentric[2][3], bpn[3][3], x, y;
    iauEpv00(tt.day, tt.fraction, heliocentric, barycentric);
    iauPnm06a(tt.day, tt.fraction, bpn);
    iauBpn2xy(bpn, &x, &y);
    iauASTROM astrom;
    // Kırılma katsayıları 0: geometrik yükseklik gelsin.
    iauApco(tt.day, tt.fraction, barycentric, heliocentric[0], x, y,
            iauS06(tt.day, tt.fraction, x, y), iauEra00(ut1.day, ut1.fraction),
            location.longitude * DD2R, location.latitude * DD2R, location.elevation,
            earth.polar_x * DAS2R, earth.polar_y * DAS2R, iauSp00(tt.day, tt.fraction), 0, 0,
            &astrom);
    return astrom;
}

Horizontal to_horizontal(const Direction& direction, iauASTROM astrom) {
    double ra, dec, azimuth, zenith, hour_angle, observed_dec, observed_ra;
    to_cirs(direction, astrom, &ra, &dec);
    iauAtioq(ra, dec, &astrom, &azimuth, &zenith, &hour_angle, &observed_dec, &observed_ra);
    return {90 - zenith * DR2D, iauAnp(azimuth) * DR2D, wrap_degrees(hour_angle * DR2D)};
}

}  // namespace internal

using namespace internal;

double unix_time(Date date) {
    double epoch, mjd;
    iauCal2jd(date.year, date.month, date.day, &epoch, &mjd);
    return (epoch - kUnixEpochJd + mjd) * DAYSEC;
}

Date utc_date(double time) {
    Date date;
    double fraction;
    iauJd2cal(kUnixEpochJd, std::floor(time / DAYSEC), &date.year, &date.month, &date.day,
              &fraction);
    return date;
}

SunEphemeris sun_ephemeris(double time, const EarthOrientation& earth) {
    Jd utc = to_jd(time), tt = utc_to_tt(utc), ut1 = utc_to_ut1(utc, earth.dut1);

    iauASTROM astrom;
    double equation_of_origins, ra, dec;
    iauApci13(tt.day, tt.fraction, &astrom, &equation_of_origins);
    Direction sun = sun_direction(tt, astrom);
    to_cirs(sun, astrom, &ra, &dec);

    double greenwich_hour_angle = iauEra00(ut1.day, ut1.fraction) - ra;
    double mean_hour_angle = (ut1.fraction + (ut1.day - utc.day) - 0.5) * D2PI;
    return {iauAnp(ra - equation_of_origins) * DR2D, dec * DR2D, sun.distance_au,
            iauAnpm(greenwich_hour_angle - mean_hour_angle) / D2PI * DAYSEC};
}

SunPosition sun_position(double time, const Location& location,
                         const Atmosphere& atmosphere, const EarthOrientation& earth) {
    Jd utc = to_jd(time);
    iauASTROM astrom = observer(utc, location, earth);
    Horizontal sun = to_horizontal(sun_direction(utc_to_tt(utc), astrom), astrom);
    return {sun.altitude, sun.altitude + refraction(sun.altitude, atmosphere), sun.azimuth,
            sun.hour_angle};
}

Location subsolar_point(double time) {
    Jd utc = to_jd(time), tt = utc_to_tt(utc);
    iauASTROM astrom;
    double equation_of_origins;
    iauApci13(tt.day, tt.fraction, &astrom, &equation_of_origins);
    return overhead_point(sun_direction(tt, astrom), astrom, utc);
}

double refraction(double altitude, const Atmosphere& atmosphere) {
    if (altitude < kStandardHorizon) return 0;
    // Saemundsson (Meeus, denklem 16.4)
    double arcmin = 1.02 / std::tan((altitude + 10.3 / (altitude + 5.11)) * DD2R);
    return arcmin / 60 * (atmosphere.pressure_hpa / 1010) *
           (283 / (273.15 + atmosphere.temperature_c));
}

double standard_pressure(double elevation) {
    return 1013.25 * std::pow(1 - 2.25577e-5 * elevation, 5.25588);
}

double solar_transit(double near, const Location& location,
                     const EarthOrientation& earth) {
    double time = near;
    for (int i = 0; i < 4; ++i) {
        time -= sun_position(time, location, {}, earth).hour_angle * 240;
    }
    return time;
}

SunEvent sun_crossing(double transit, const Location& location, double altitude,
                      Side side, const EarthOrientation& earth) {
    auto height = [&](double time) {
        return sun_position(time, location, {}, earth).altitude - altitude;
    };
    double low = transit + (side == Side::Morning ? -0.5 : 0.5) * DAYSEC;
    double high = transit;
    double at_low = height(low), at_high = height(high);
    if (at_low >= 0) return {EventStatus::AlwaysAbove, 0};
    if (at_high <= 0) return {EventStatus::AlwaysBelow, 0};

    // Illinois yöntemi: kökü hep aralıkta tutan, hızlı yakınsayan kiriş yöntemi. Ufka
    // teğet geçişte zaman çok duyarlıdır; bu yüzden durma ölçütü yüksekliktir.
    constexpr double kTolerance = 1e-8;  // derece; olağan geçişte birkaç mikrosaniye
    double time = low;
    for (int i = 0, last = 0; i < 60; ++i) {
        time = (low * at_high - high * at_low) / (at_high - at_low);
        double value = height(time);
        if (std::fabs(value) < kTolerance) break;
        if (value < 0) {
            low = time, at_low = value;
            if (last < 0) at_high /= 2;
            last = -1;
        } else {
            high = time, at_high = value;
            if (last > 0) at_low /= 2;
            last = 1;
        }
    }
    return {EventStatus::Occurs, time};
}

SunEvents sun_events(Date date, const Location& location, double utc_offset,
                     double horizon, const EarthOrientation& earth) {
    double local_noon = unix_time(date) + DAYSEC / 2 - utc_offset;
    double transit = solar_transit(local_noon, location, earth);
    auto crossing = [&](double altitude, Side side) {
        return sun_crossing(transit, location, altitude, side, earth);
    };
    return {transit,
            crossing(-18, Side::Morning),
            crossing(-12, Side::Morning),
            crossing(-6, Side::Morning),
            crossing(horizon, Side::Morning),
            crossing(horizon, Side::Evening),
            crossing(-6, Side::Evening),
            crossing(-12, Side::Evening),
            crossing(-18, Side::Evening)};
}

}  // namespace vakit
