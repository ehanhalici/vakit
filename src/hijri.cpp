#include "hijri.hpp"

#include <cmath>
#include <iterator>
#include <map>
#include <mutex>

#include "america_coast.inc"
#include "moon.hpp"

namespace vakit {
namespace {

constexpr double kDay = 86400, kHour = 3600;
constexpr double kDegree = 0.017453292519943295;  // radyan
constexpr double kSynodicMonth = 29.530588853 * kDay;

constexpr double kElongation = 8;
constexpr double kAltitude = 5;

// Wellington; imsak -18 derece. KHGT kitapçığının örneğindeki imsakı (8 Mart 2027
// 16:35:16 UTC) bu nokta ve açı 1 saniye farkla verir.
constexpr Location kNewZealand{-41.29, 174.78};

// Resmî takvimin kuraldan ayrıldığı aylar; sebepleri yayımlanmadı.
//  - 1444/11: şartlar rahatça sağlanıyor (Alaska'nın batısında açı 8,5 dereceye varıyor,
//    içtima imsaktan yaklaşık 2 saat önce). Kurala göre 20 Mayıs olmalıydı.
//  - 1453/12: sınırda. Hilal ana karada yalnız Alaska'nın batı ucunda, 8 dereceyi
//    0,03 derece (2 dakika) aşarak görülebiliyor.
struct Exception {
    int year, month;
    Date first_day;
};
constexpr Exception kExceptions[] = {
    {1444, 11, {2023, 5, 21}},
    {1453, 12, {2032, 3, 13}},
};

// 1 Muharrem 1448'in içtimaı: 15 Haziran 2026 02:54 UTC.
constexpr double kEpochConjunction = 1781492040;
constexpr int kEpochMonth = (1448 - 1) * 12;

int floor_divide(int a, int b) { return a / b - (a % b < 0); }

double first_visibility(double conjunction) {
    double low = conjunction, high = conjunction + 2 * kDay;
    while (high - low > 0.5) {
        double middle = (low + high) / 2;
        (moon_phase(middle).elongation < kElongation ? low : high) = middle;
    }
    return high;
}

// Boylamın yerel `evening` gününde güneşin battığı an; 1-2 sn. Batmıyorsa NaN.
double sunset(double evening, const Location& location) {
    double time = evening + kDay * 0.75 - location.longitude * 240;
    for (int i = 0; i < 2; ++i) {
        SunEphemeris sun = sun_ephemeris(time);
        double cosine = (std::sin(kStandardHorizon * kDegree) -
                         std::sin(location.latitude * kDegree) * std::sin(sun.declination * kDegree)) /
                        (std::cos(location.latitude * kDegree) * std::cos(sun.declination * kDegree));
        time = evening + kDay / 2 - location.longitude * 240 - sun.equation_of_time +
               std::acos(cosine) / kDegree * 240;
        if (std::isnan(time)) break;
    }
    return time;
}

// Hilal, `evening` tarihinin akşamında Amerika ana karasında görülebilir mi?
bool visible_in_america(double evening, double visibility) {
    for (int i = std::size(kCoastLongitude) - 1; i >= 0; --i) {
        Location location{kCoastSouth + i * kCoastStep, kCoastLongitude[i]};
        double time = sunset(evening, location);
        if (time >= visibility &&
            moon_position(time, location).apparent_altitude >= kAltitude) return true;
    }
    return false;
}

// 1 Muharrem 1'den başlayan ay sayısı -> yıl ve ay.
HijriMonth calculate_month(int index) {
    int year = floor_divide(index, 12);
    HijriMonth month{year + 1, index - year * 12 + 1, 0, 0, {}, false};
    month.conjunction =
        moon_phase_time(kEpochConjunction + (index - kEpochMonth) * kSynodicMonth, 0);
    month.first_visibility = first_visibility(month.conjunction);

    double day = std::floor(month.first_visibility / kDay) * kDay;
    bool early = false;
    if (month.first_visibility < day + 12 * kHour) {
        double transit = solar_transit(day + kDay / 2 - kNewZealand.longitude * 240, kNewZealand);
        double imsak = sun_crossing(transit, kNewZealand, -18, Side::Morning).time;
        early = month.conjunction < imsak &&
                visible_in_america(day - kDay, month.first_visibility);
    }
    month.first_day = utc_date(early ? day : day + kDay);
    for (const Exception& e : kExceptions) {
        if (e.year == month.year && e.month == month.month) {
            month.first_day = e.first_day;
            month.exception = true;
        }
    }
    return month;
}

// Bir ayın hesabı milisaniyeler sürer; art arda günler aynı bir iki ayı ister.
HijriMonth month_at(int index) {
    static std::mutex mutex;
    static std::map<int, HijriMonth> known;
    {
        const std::lock_guard<std::mutex> lock(mutex);
        if (const auto found = known.find(index); found != known.end()) return found->second;
    }
    const HijriMonth month = calculate_month(index);
    const std::lock_guard<std::mutex> lock(mutex);
    if (known.size() > 100) known.clear();
    return known[index] = month;
}

}  // namespace

HijriMonth hijri_month(int year, int month) { return month_at((year - 1) * 12 + month - 1); }

HijriDate hijri_date(Date date) {
    double time = unix_time(date);
    // Ay, içtimadan 1-3 gün sonra başlar; tahmin en çok bir ay şaşar.
    int index = kEpochMonth + int(std::floor((time - kEpochConjunction) / kSynodicMonth));
    HijriMonth month = month_at(index);
    while (unix_time(month.first_day) > time) month = month_at(--index);
    for (;;) {
        HijriMonth next = month_at(index + 1);
        if (unix_time(next.first_day) > time) break;
        month = next, ++index;
    }
    int day = int(std::lround((time - unix_time(month.first_day)) / kDay)) + 1;
    return {month.year, month.month, day};
}

int weekday_of(Date date) {
    return (int(std::floor(unix_time(date) / kDay)) % 7 + 7 + 3) % 7;  // 1.1.1970 perşembe
}

double religious_day_end(Date date, double utc_offset, PrayerCalendar& calendar) {
    const auto prayers = calendar.times(date, utc_offset);
    return prayers ? prayers->aksam : unix_time(date) - utc_offset + 18 * kHour;
}

Date religious_date(double time, double utc_offset, PrayerCalendar& calendar) {
    // Yüksek enlemde akşam yerel gece yarısını aşabilir; bu yüzden önceki günden başlanır.
    for (double midnight = std::floor((time + utc_offset) / kDay) * kDay - kDay;; midnight += kDay) {
        const Date date = utc_date(midnight);
        if (time < religious_day_end(date, utc_offset, calendar)) return date;
    }
}

}  // namespace vakit
