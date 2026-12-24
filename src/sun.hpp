// Güneş konumu ve gün olayları (IAU SOFA tabanlı).
// Bu dosyanın arayüzle veya saat dilimi veritabanıyla ilgisi yoktur: bütün
// anlar Unix zamanı (UTC, saniye), bütün açılar derecedir.
#pragma once

namespace vakit {

struct Date {
    int year, month, day;
};

struct Location {
    double latitude;       // kuzey +
    double longitude;      // doğu +
    double elevation = 0;  // metre (WGS84)
};

struct Atmosphere {
    double pressure_hpa = 1013.25;
    double temperature_c = 10.0;
};

// Yerin dönüşünün modellenemeyen kısmı (IERS bültenleri). Sıfır bırakılırsa
// saat açısı en çok 0,9 saniye, kutup doğrultusu yaklaşık 0,5" hatalı olur.
// Artık saniyeler SOFA'nın iauDat tablosundandır: IERS Bülten C 72'ye göre 2026 sonuna
// kadar değişiklik yok. Uzak gelecekte UTC'nin yerin dönüşünden sapması bilinemez.
struct EarthOrientation {
    double dut1 = 0;     // UT1-UTC, saniye
    double polar_x = 0;  // yay saniyesi
    double polar_y = 0;
};

// Yer merkezinden görünen konum. Yalnızca zamana bağlıdır.
struct SunEphemeris {
    double right_ascension;   // günün ekinoksuna göre, [0, 360)
    double declination;
    double distance_au;
    double equation_of_time;  // görünen - ortalama güneş zamanı, saniye
};

// Gözlemciden görünen konum.
struct SunPosition {
    double altitude;           // kırılmasız (geometrik) yükseklik
    double apparent_altitude;  // kırılma eklenmiş; ufkun altında altitude'a eşit
    double azimuth;            // kuzeyden doğuya, [0, 360)
    double hour_angle;         // batı +, (-180, 180]
};

enum class EventStatus {
    Occurs,
    AlwaysAbove,  // güneş o gün bu yüksekliğin altına inmiyor
    AlwaysBelow,  // güneş o gün bu yüksekliğe çıkmıyor
};

struct SunEvent {
    EventStatus status;
    double time;  // yalnızca status == Occurs iken anlamlı
};

struct SunEvents {
    double transit;  // güneş öğlesi (meridyen geçişi)
    SunEvent astronomical_dawn, nautical_dawn, civil_dawn, sunrise;
    SunEvent sunset, civil_dusk, nautical_dusk, astronomical_dusk;
};

// Doğuş/batış tanımı: üst kenar ufukta; 34' kırılma + 16' yarıçap (USNO, NOAA).
constexpr double kStandardHorizon = -50.0 / 60.0;

enum class Side { Morning, Evening };

// Verilen tarihin 00:00 UTC anı.
double unix_time(Date date);
// Verilen anın UTC tarihi.
Date utc_date(double time);

SunEphemeris sun_ephemeris(double time, const EarthOrientation& earth = {});
SunPosition sun_position(double time, const Location& location,
                         const Atmosphere& atmosphere = {},
                         const EarthOrientation& earth = {});

// Güneşin o an tam tepede olduğu yer. Rakım 0'dır.
Location subsolar_point(double time);

// Kırılma miktarı. Yükseklik kStandardHorizon'un altındaysa 0 (NREL SPA).
double refraction(double altitude, const Atmosphere& atmosphere = {});

// Standart atmosferde rakıma göre basınç (hPa).
double standard_pressure(double elevation);

// `near` anına en yakın meridyen geçişi.
double solar_transit(double near, const Location& location,
                     const EarthOrientation& earth = {});

// Güneşin, `transit` ile önceki (Morning) veya sonraki (Evening) alt geçiş
// arasında verilen geometrik yükseklikten geçtiği an.
SunEvent sun_crossing(double transit, const Location& location, double altitude,
                      Side side, const EarthOrientation& earth = {});

// Yerel takvim gününün olayları. Olaylar güneş öğlesine göre sabah/akşam olarak
// atanır; yüksek enlemlerde batış yerel gece yarısından sonraya düşebilir.
SunEvents sun_events(Date date, const Location& location, double utc_offset,
                     double horizon = kStandardHorizon,
                     const EarthOrientation& earth = {});

}  // namespace vakit
