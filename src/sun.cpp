#include "sun.hpp"

#include <cmath>

#include "internal.hpp"
#include "sofam.h"

namespace vakit {
namespace internal {

Jd to_jd(double time) {
    double day = std::floor(time / DAYSEC), seconds = time - day * DAYSEC;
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

Jd utc_to_tt(Jd utc) {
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
    Jd ut1;
    double ra, dec;
    iauUtcut1(utc.day, utc.fraction, 0, &ut1.day, &ut1.fraction);
    to_cirs(direction, astrom, &ra, &dec);
    return {dec * DR2D, wrap_degrees((ra - iauEra00(ut1.day, ut1.fraction)) * DR2D)};
}

iauASTROM observer(Jd utc, const Location& location, const EarthOrientation& earth) {
    iauASTROM astrom;
    double equation_of_origins;
    // Basınç 0: SOFA kırılma uygulamasın, geometrik yükseklik gelsin.
    iauApco13(utc.day, utc.fraction, earth.dut1, location.longitude * DD2R,
              location.latitude * DD2R, location.elevation, earth.polar_x * DAS2R,
              earth.polar_y * DAS2R, 0, 0, 0, 0.55, &astrom, &equation_of_origins);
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
    Jd utc = to_jd(time), tt = utc_to_tt(utc), ut1;
    iauUtcut1(utc.day, utc.fraction, earth.dut1, &ut1.day, &ut1.fraction);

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

    // Illinois yöntemi: kökü hep aralıkta tutan, hızlı yakınsayan kiriş yöntemi.
    double time = low;
    for (int i = 0, last = 0; i < 60; ++i) {
        double next = (low * at_high - high * at_low) / (at_high - at_low);
        bool converged = std::fabs(next - time) < 1e-3;
        time = next;
        double value = height(time);
        if (converged || value == 0) break;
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
