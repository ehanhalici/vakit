#include "prayer.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <utility>

namespace vakit {
namespace {

constexpr double kDay = 86400, kHour = 3600, kMinute = 60;
constexpr double kDegree = 0.017453292519943295;  // radyan
constexpr double kNever = std::numeric_limits<double>::quiet_NaN();

constexpr double kImsakAltitude = -18;
constexpr double kYatsiAltitude = -17;
constexpr double kYatsiAltitudeNorth = -16;

// Temkin
constexpr double kGunesMargin = -7 * kMinute;
constexpr double kOgleMargin = 5 * kMinute;
constexpr double kIkindiMargin = 4 * kMinute;
constexpr double kAksamMargin = 7 * kMinute;

// Kerahat; hepsi güneşin açısıyladır. Diyanet sabahın sonu için 5 derece (bir mızrak boyu) der, bayram
// namazı saatleri de budur (test_diyanet). İkindi için açı yazmaz, sabahla aynı süreyi verir; Türkiye
// Takvimi açıkça 5 derece der.
constexpr double kKerahatAltitude = 5;
// Öğle kerahati, güneş tepe noktasına 1,25 derecelik saat açısı kala başlar, onu 1,25 derece geçince
// biter. Bitişi öğle vaktidir: öğlenin temkini bu açının süresidir. Diyanet'in "öğleye 10 dakika kala"
// ölçüsü de budur; güneş 2,5 dereceyi dünyanın her yerinde 10 dakikada alır.
constexpr double kIstivaHourAngle = 1.25;
constexpr double kSecondsPerDegree = 240;  // güneşin saat açısı saatte 15 derece ilerler
static_assert(kOgleMargin == kIstivaHourAngle * kSecondsPerDegree);

// Takdir
// Bu enlemin hem kuzeyinde hem güneyinde yeri olup tamamında 16° kullanılan ülkeler.
// Diyanet'in listesindeki bütün ülkelerden birer yer 2027 tablolarıyla ölçülerek bulundu.
// Kuzeyde küçük bir ucu olan Japonya ile Özbekistan güneyde 17° kullanıyor.
constexpr std::string_view kNorthernCountries[] = {"BA", "CA", "CN", "FR", "HR", "IT",
                                                   "KZ", "MN", "RO", "RS", "RU", "US"};
constexpr double kShortest = 5 * kHour;            // en kısa gündüz ve gece
constexpr double kTransition = 20 * kMinute;       // tedrici geçiş payı
constexpr double kSteadyMargin = 90;               // saniye; yayımlanan tablolardan
constexpr double kImsakFactor = 1 + 2.0 / 16;      // imsak süresi / yatsı süresi
constexpr int kSeasonHalf = 200;                   // gün; takvim yılını örter

// Güneşin `altitude` yüksekliğindeki saat açısı, saniye. Oraya hiç ulaşmıyorsa NaN.
double hour_angle(double latitude, double declination, double altitude) {
    double cosine = (std::sin(altitude * kDegree) -
                     std::sin(latitude * kDegree) * std::sin(declination * kDegree)) /
                    (std::cos(latitude * kDegree) * std::cos(declination * kDegree));
    return std::fabs(cosine) <= 1 ? std::acos(cosine) / kDegree * 240 : kNever;
}

// Cismin gölgesinin öğle gölgesinden bir (asr-ı evvel) veya iki (asr-ı sani) boy uzun olduğu yükseklik.
double asr_altitude(double noon_zenith, Asr asr) {
    if (noon_zenith >= 90) return kNever;  // güneş doğmuyor, gölge yok
    return std::atan(1 / ((asr == Asr::Sani ? 2 : 1) + std::tan(noon_zenith * kDegree))) / kDegree;
}

// `midnight`ten başlayarak `count` günün 00:00 UTC'sinde güneşin konumu; yere bağlı değildir. Bir mevsimlik hesabın
// hemen bütün süresi budur; saklanınca başka bir yerin mevsimi, haritada da bütün enlemlerinki hemen çıkar.
// Hepsi birden alınır: iş parçacıkları her gün için ayrı ayrı kilit beklemesin.
std::vector<SunEphemeris> midnight_ephemerides(double midnight, int count) {
    static std::mutex mutex;
    static std::map<double, SunEphemeris> known;
    std::vector<SunEphemeris> found;
    found.reserve(count);
    std::lock_guard<std::mutex> lock(mutex);
    if (known.size() > 5000) known.clear();
    auto next = known.lower_bound(midnight);
    for (int i = 0; i < count; ++i, ++next) {
        const double day = midnight + i * kDay;
        if (next == known.end() || next->first != day) next = known.emplace_hint(next, day, sun_ephemeris(day));
        found.push_back(next->second);
    }
    return found;
}

double yatsi_altitude(const Location& location, std::string_view country) {
    bool northern = location.latitude > kEstimationLatitude ||
                    std::count(std::begin(kNorthernCountries),
                               std::end(kNorthernCountries), country) > 0;
    return northern ? kYatsiAltitudeNorth : kYatsiAltitude;
}

}  // namespace

SolarPrayerTimes solar_prayer_times(Date date, const Location& location,
                                    std::string_view country, double utc_offset, Asr method) {
    const double transit =
        solar_transit(unix_time(date) + kDay / 2 - utc_offset, location);
    auto crossing = [&](double altitude, Side side) {
        return sun_crossing(transit, location, altitude, side);
    };
    double noon_zenith = 90 - sun_position(transit, location).altitude;
    SunEvent asr{EventStatus::AlwaysBelow, 0};
    if (noon_zenith < 90) asr = crossing(asr_altitude(noon_zenith, method), Side::Evening);
    return {crossing(kImsakAltitude, Side::Morning),
            crossing(kStandardHorizon, Side::Morning),
            transit,
            asr,
            crossing(kStandardHorizon, Side::Evening),
            crossing(yatsi_altitude(location, country), Side::Evening)};
}

PrayerCalendar::PrayerCalendar(const Location& location, std::string_view country, Method method)
    : location_(location), yatsi_altitude_(yatsi_altitude(location, country)), method_(method) {}

PrayerCalendar::Day PrayerCalendar::solar_day(const SunEphemeris& at_midnight) const {
    const double latitude = location_.latitude;
    const double mean_noon = kDay / 2 - location_.longitude * 240;

    const double declination = at_midnight.declination;
    const double transit = mean_noon - at_midnight.equation_of_time;
    auto crossing = [&](double altitude, int side) {
        return transit + side * hour_angle(latitude, declination, altitude);
    };

    Day day;
    double sunrise = crossing(kStandardHorizon, -1);
    double sunset = crossing(kStandardHorizon, +1);
    if (std::isnan(sunrise) || std::isnan(sunset)) {
        bool polar_day = declination * latitude > 0;
        sunrise = transit - (polar_day ? kDay / 2 : 0);
        sunset = transit + (polar_day ? kDay / 2 : 0);
    }
    day.ogle = transit + kOgleMargin;
    day.gunes = std::min(sunrise + kGunesMargin, day.ogle - kShortest / 2);
    day.aksam = std::max(sunset + kAksamMargin, day.ogle + kShortest / 2);
    day.imsak = crossing(kImsakAltitude, -1);
    day.yatsi = crossing(yatsi_altitude_, +1);
    double asr = crossing(asr_altitude(std::fabs(latitude - declination), method_.asr), +1);
    day.ikindi = std::isnan(asr) ? day.ogle : std::max(day.ogle, asr + kIkindiMargin);
    day.israk = crossing(kKerahatAltitude, -1);
    day.isfirar = crossing(kKerahatAltitude, +1);
    if (std::isnan(day.israk)) {
        const bool always_low = 90 - std::fabs(latitude - declination) < kKerahatAltitude;
        day.israk = always_low ? day.ogle : day.gunes;
        day.isfirar = always_low ? day.ogle : day.aksam;
    }
    day.imsak_estimated = day.yatsi_estimated = false;
    return day;
}

// İmsak ve yatsıyı gecenin seçilen payıyla sınırlar; oluşmayan alamet (NaN) da payın ucuna gelir.
// Diyanet güneşin yerini günde bir alır; alaca karanlık ufka teğetken bu 15 dakikayı bulur. Burada
// Diyanet'le birebirlik aranmadığından alamet, güneşin o andaki yeriyle bulunur.
void PrayerCalendar::limit_twilight(const std::vector<SunEphemeris>& midnights) {
    const double mean_noon = kDay / 2 - location_.longitude * 240;
    auto crossing = [&](std::size_t i, double altitude, int side, double time) {
        const SunEphemeris &from = midnights[i], &to = midnights[i + 1];
        for (int step = 0; step < 6; ++step) {
            const double part = time / kDay;
            const double declination = from.declination + part * (to.declination - from.declination);
            const double equation = from.equation_of_time + part * (to.equation_of_time - from.equation_of_time);
            time = mean_noon - equation + side * hour_angle(location_.latitude, declination, altitude);
        }
        return time;
    };
    auto portion = [&](double altitude) {
        return method_.high_latitude == HighLatitude::Middle    ? 1.0 / 2
               : method_.high_latitude == HighLatitude::Seventh ? 1.0 / 7
                                                                : -altitude / 60;
    };
    for (std::size_t i = 0; i < season_.size(); ++i) {
        Day& day = season_[i];
        day.imsak = crossing(i, kImsakAltitude, -1, day.gunes);
        day.yatsi = crossing(i, yatsi_altitude_, +1, day.aksam);
        const double night = kDay + day.gunes - day.aksam;
        const double imsak = day.gunes - portion(kImsakAltitude) * night;
        const double yatsi = day.aksam + portion(yatsi_altitude_) * night;
        if (!(day.imsak >= imsak)) day.imsak = imsak, day.imsak_estimated = true;
        if (!(day.yatsi <= yatsi)) day.yatsi = yatsi, day.yatsi_estimated = true;
    }
}

// Gündönümü ortada olmak üzere bir yıllık vakitler; takdir burada uygulanır.
// Aşağıda "dışarı" gündönümünden uzaklaşan yön demektir.
bool PrayerCalendar::build_season(int solstice_year) {
    const double solstice =
        unix_time({solstice_year, location_.latitude > 0 ? 6 : 12, 21});
    const int middle = kSeasonHalf, count = 2 * kSeasonHalf + 1;
    std::vector<Day>& days = season_;
    days.clear();
    const std::vector<SunEphemeris> midnights = midnight_ephemerides(solstice - middle * kDay, count + 1);
    for (int i = 0; i < count; ++i) days.push_back(solar_day(midnights[i]));

    // 1. Gece en az 5 saat: güneş ve akşam, öğleden en çok 9,5 saat uzaktadır.
    // Gündönümünde akşam da bu sınıra dayanıyorsa sınır günden güne geri
    // oynatılmaz: güneş için gün ile gündönümü arasındaki en geç, akşam için
    // gündönümünden önce o güne kadarki en geç, sonra en erken sınır geçerlidir.
    const double reach = (kDay - kShortest) / 2;
    const bool steady = days[middle].aksam > days[middle].ogle + reach - kSteadyMargin;
    std::vector<double> earliest(count), latest(count);
    for (int i = 0; i < count; ++i) {
        earliest[i] = days[i].ogle - reach;
        latest[i] = days[i].ogle + reach;
    }
    if (steady) {
        for (int i = middle - 1; i >= 0; --i) earliest[i] = std::max(earliest[i], earliest[i + 1]);
        for (int i = middle + 1; i < count; ++i) {
            earliest[i] = std::max(earliest[i], earliest[i - 1]);
            latest[i] = std::min(latest[i], latest[i - 1]);
        }
        for (int i = 1; i <= middle; ++i) {
            if (days[i - 1].aksam > latest[i - 1]) latest[i] = std::max(latest[i], latest[i - 1]);
        }
    }
    for (int i = 0; i < count; ++i) {
        // Kerahatin süresi değişmez; güneş ve akşamla birlikte kayar.
        const double later = std::max(0.0, earliest[i] - days[i].gunes);
        const double sooner = std::max(0.0, days[i].aksam - latest[i]);
        days[i].gunes += later, days[i].israk += later;
        days[i].aksam -= sooner, days[i].isfirar -= sooner;
    }
    if (method_.high_latitude != HighLatitude::Diyanet) {
        limit_twilight(midnights);
        return true;
    }

    // 2. İmsakın oluşmadığı günler [first, last]. Oran, son oluşan imsak gününde
    // şer'î gecenin (akşam-imsak) üçte birinin örfî geceye (akşam-güneş) oranıdır.
    int formed = middle;
    while (formed >= 0 && std::isnan(days[formed].imsak)) --formed;
    int last = middle;
    while (last < count && std::isnan(days[last].imsak)) ++last;
    if (formed < 0 || last >= count) return false;
    int first = middle;
    const bool always_formed = formed == middle;
    if (!always_formed) first = formed + 1, --last;

    auto night = [&](int i) { return kDay + days[i].gunes - days[i].aksam; };
    const double ratio =
        (kDay + days[formed].imsak - days[formed].aksam) / 3 / night(formed);
    std::vector<Day> estimate(days.begin() + first, days.begin() + last + 1);
    for (int i = first; i <= last; ++i) {
        estimate[i - first].yatsi = days[i].aksam + ratio * night(i);
        estimate[i - first].imsak = days[i].gunes - kImsakFactor * ratio * night(i);
    }

    // Güney yarımkürede Diyanet takdir uygulamıyor: oluşan alametin gerçek vaktini,
    // oluşmayan için 00:00 yayımlıyor. Boş kalan vakitleri aynı oranla dolduruyoruz.
    if (location_.latitude < 0) {
        for (int i = first; i <= last && !always_formed; ++i) {
            days[i].imsak = estimate[i - first].imsak, days[i].imsak_estimated = true;
            if (std::isnan(days[i].yatsi)) days[i].yatsi = estimate[i - first].yatsi, days[i].yatsi_estimated = true;
        }
        return true;
    }

    // 3. Tedrici geçiş: gerçek vakit, takdirî vaktin 20 dakika uzağına geldiği
    // günden itibaren takdirî vakte doğrusal olarak yaklaşır.
    auto approach = [&](int inner, int step, double Day::*prayer, bool Day::*estimated, int sign) {
        const double target = estimate[inner - first].*prayer;
        const double start = target - sign * kTransition;
        int outer = inner;
        while (outer + step >= 0 && outer + step < count &&
               !(sign * (days[outer + step].*prayer - start) < 0)) {
            outer += step;
        }
        for (int i = outer; i != inner; i -= step) {
            days[i].*prayer = start + (target - start) * (i - outer) / (inner - outer);
            days[i].*estimated = true;
        }
    };
    for (auto [inner, step] : {std::pair{first, -1}, {last, +1}}) {
        approach(inner, step, &Day::yatsi, &Day::yatsi_estimated, +1);
        approach(inner, step, &Day::imsak, &Day::imsak_estimated, -1);
    }
    for (int i = first; i <= last; ++i) {
        days[i].yatsi = estimate[i - first].yatsi;
        days[i].imsak = estimate[i - first].imsak;
        days[i].imsak_estimated = days[i].yatsi_estimated = true;
    }
    if (steady) {
        for (int i = middle + 1; i <= last; ++i) {
            days[i].imsak = std::max(days[i].imsak, days[i - 1].imsak);
            days[i].yatsi = std::min(days[i].yatsi, days[i - 1].yatsi);
        }
        for (int i = middle - 1; i >= first; --i) {
            days[i].imsak = std::max(days[i].imsak, days[i + 1].imsak);
            days[i].yatsi = std::min(days[i].yatsi, days[i + 1].yatsi);
        }
    }
    return true;
}

std::optional<PrayerTimes> PrayerCalendar::times(Date date, double utc_offset, bool rounded) {
    const double midnight = unix_time(date);
    Day day;
    if (std::fabs(location_.latitude) > kEstimationLatitude) {
        // Gündönümü bu güne en yakın olan mevsim.
        int year = date.year;
        if (location_.latitude < 0 && date.month <= 6) --year;
        if (year != season_year_) {
            season_valid_ = build_season(year);
            season_year_ = year;
        }
        if (!season_valid_) return std::nullopt;
        double solstice = unix_time({year, location_.latitude > 0 ? 6 : 12, 21});
        long index = std::lround((midnight - solstice) / kDay) + kSeasonHalf;
        index = std::clamp(index, 0L, long(season_.size()) - 1);
        day = season_[index];
    } else {
        day = solar_day(midnight_ephemerides(midnight, 1).front());
    }

    if (std::isnan(day.imsak) || std::isnan(day.yatsi)) return std::nullopt;

    // Tarih çizgisi: öğle, istenen yerel güne düşmeli.
    double shift = -kDay * std::round((day.ogle + utc_offset - kDay / 2) / kDay);
    auto finish = [&](double time) {
        return midnight + (rounded ? std::round((time + shift) / kMinute) * kMinute : time + shift);
    };
    PrayerTimes times{finish(day.imsak),  finish(day.gunes), finish(day.ogle),
                      finish(day.ikindi), finish(day.aksam), finish(day.yatsi),
                      finish(day.israk),  0,                 finish(day.isfirar), day.imsak_estimated, day.yatsi_estimated};
    // 81 derecenin ötesinde takdirî 5 saatlik gündüz veya gece, gerçek alametleri aşabilir; sıra korunur.
    times.imsak = std::min(times.imsak, times.gunes);
    times.ikindi = std::min(times.ikindi, times.aksam);
    times.yatsi = std::max(times.yatsi, times.aksam);
    // Kışın yüksek enlemde kerahatler kuşluğun veya ikindinin tamamını kaplayabilir, onları aşamaz.
    times.istiva = std::max(times.gunes, finish(day.ogle - 2 * kIstivaHourAngle * kSecondsPerDegree));
    times.israk = std::clamp(times.israk, times.gunes, times.istiva);
    times.isfirar = std::clamp(times.isfirar, times.ikindi, times.aksam);
    return times;
}

Period period_at(const PrayerTimes& t, double time) {
    if (time < t.imsak) time += kDay;
    else if (time >= t.imsak + kDay) time -= kDay;
    const std::pair<double, Period> starts[] = {
        {t.gunes, Period::Sabah},   {t.israk, Period::GunesKerahati},    {t.istiva, Period::Kusluk},
        {t.ogle, Period::OgleKerahati}, {t.ikindi, Period::Ogle},        {t.isfirar, Period::Ikindi},
        {t.aksam, Period::IkindiKerahati}, {t.yatsi, Period::Aksam}};
    for (auto [end, period] : starts) if (time < end) return period;
    return Period::Yatsi;
}

Turn turn_at(const PrayerTimes& today, const std::optional<PrayerTimes>& yesterday,
             const std::optional<PrayerTimes>& tomorrow, double time) {
    // Üç günün vakitleri art arda. Yüksek enlemde dünün akşamı ve yatsısı bugün, yarının imsakı bu gece girebilir.
    const PrayerTimes* const days[] = {yesterday ? &*yesterday : nullptr, &today, tomorrow ? &*tomorrow : nullptr};
    auto moment = [&](int i) { return i >= 0 && i < 18 && days[i / 6] ? days[i / 6]->*kPrayerTimes[i % 6] : NAN; };
    const int first = yesterday ? 0 : 5;  // dün tanımsızsa imsaka kadar yatsı sayılır
    int current = 17;
    while (current > first && !(moment(current) <= time)) --current;
    return {current % 6, (current + 1) % 6, moment(current), moment(current + 1)};
}

std::array<Kerahat, 3> kerahats_of(const PrayerTimes& t) {
    // Güneş hiç 5 dereceye çıkmıyorsa sabahınki öğleninkiyle birleşir.
    return {{{t.gunes, t.israk < t.istiva ? t.israk : t.ogle}, {t.istiva, t.ogle}, {t.isfirar, t.aksam}}};
}

}  // namespace vakit
