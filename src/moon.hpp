// Ay'ın konumu, evresi ve gün olayları (IAU SOFA + JPL DE441).
// Anlar Unix zamanı (UTC, saniye), açılar derecedir. 1900-2100 dışında JPL
// düzeltmesi yoktur; konum hatası 0,1" yerine en çok yaklaşık 20" olur.
#pragma once

#include <optional>

#include "sun.hpp"

namespace vakit {

// Gözlemciden görünen konum; paralaks dahildir.
struct MoonPosition {
    double altitude;           // merkezin kırılmasız yüksekliği
    double apparent_altitude;  // kırılma eklenmiş; ufkun altında altitude'a eşit
    double azimuth;            // kuzeyden doğuya, [0, 360)
    double hour_angle;         // batı +, (-180, 180]
    double distance_km;        // gözlemciden
    double semidiameter;       // görünen yarıçap
};

// Yer merkezinden Ay ile güneşin durumu.
struct MoonPhase {
    double longitude;    // Ay eksi güneş ekliptik boylamı, [0, 360); 0 yeni ay, 180 dolunay
    double elongation;   // Ay ile güneş arasındaki açı
    double illuminated;  // aydınlık yüzey oranı, 0-1
    double distance_km;
};

// Dört ana evrenin adı, evre anının 12 saat yakınında kullanılır.
enum class PhaseName {
    NewMoon, WaxingCrescent, FirstQuarter, WaxingGibbous,
    FullMoon, WaningGibbous, LastQuarter, WaningCrescent,
};

struct MoonEvents {
    // Ay her gün yaklaşık 50 dakika geciktiğinden bir günde hiç doğmayabilir,
    // batmayabilir veya meridyenden geçmeyebilir.
    std::optional<double> rise, transit, set;
    bool up_at_start;  // gün başında ufkun üstünde; rise ve set boşsa bütün gün öyle
};

MoonPosition moon_position(double time, const Location& location,
                           const Atmosphere& atmosphere = {},
                           const EarthOrientation& earth = {});
// Ay'ın o an tam tepede olduğu yer. Rakım 0'dır.
Location sublunar_point(double time);
MoonPhase moon_phase(double time);
PhaseName phase_name(const MoonPhase& phase);

// Boylam farkının `longitude` olduğu, `near` anına en yakın an.
double moon_phase_time(double near, double longitude);
double next_moon_phase(double after, double longitude);
double previous_moon_phase(double before, double longitude);

// Yerel takvim gününün (24 saat) doğuş, meridyen geçişi ve batışı. Doğuş ve batış
// üst kenarın, 34' kırılmayla ufka değdiği andır (USNO).
MoonEvents moon_events(Date date, const Location& location, double utc_offset,
                       const EarthOrientation& earth = {});

}  // namespace vakit
