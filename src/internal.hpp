// sun.cpp, moon.cpp ve eclipse.cpp'nin ortak zaman ölçeği ve indirgeme adımları. Dışa açık değildir.
#pragma once

#include "sofa.h"
#include "sun.hpp"

namespace vakit::internal {

constexpr double kUnixEpochJd = 2440587.5;
constexpr double kAuKm = 149597870.7;
constexpr double kMoonRadiusKm = 1737.4;

struct Jd {  // SOFA'nın iki parçalı tarihi
    double day, fraction;
};

// 1960 öncesinde UTC yoktu; orada Unix zamanı UT1 sayılır ve TT ondan Delta T ile bulunur.
Jd to_jd(double time);  // UTC
Jd utc_to_tt(Jd utc);
Jd utc_to_ut1(Jd utc, double dut1);
double wrap_degrees(double angle);  // (-180, 180]

struct Direction {
    double unit[3];  // GCRS eksenlerinde, ışık süresi ve aberasyon dahil
    double distance_au;
};

// Güneş sistemi merkezine göre konumu ve hızı verilen cismin, astrom'daki
// gözlemciden (yer merkezi veya yüzey) görünen doğrultusu.
Direction apparent_direction(const double barycentric[2][3], const iauASTROM& astrom);

// GCRS doğrultusunun CIRS sağ açıklığı ve dik açıklığı, radyan.
void to_cirs(const Direction& direction, const iauASTROM& astrom, double* ra, double* dec);

Direction sun_direction(Jd tt, const iauASTROM& astrom);
Direction moon_direction(Jd tt, const iauASTROM& astrom);

// Yer merkezinden görünen cismin yeryüzünde tam tepede olduğu nokta.
Location overhead_point(const Direction& direction, const iauASTROM& astrom, Jd utc);

// Yüzeydeki gözlemci için astrom; kırılma uygulanmaz.
iauASTROM observer(Jd utc, const Location& location, const EarthOrientation& earth);

struct Horizontal {  // derece
    double altitude, azimuth, hour_angle;
};
Horizontal to_horizontal(const Direction& direction, iauASTROM astrom);

}  // namespace vakit::internal
