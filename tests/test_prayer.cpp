// Tabloya bakmadan her yerde ve her gün geçerli olması gereken özellikler.
#include "../src/prayer.hpp"

#include <cmath>

#include "check.hpp"

using namespace vakit;

namespace {

Date day_of_year(int year, int day) {
    static const int length[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int month = 0;
    while (day >= length[month]) day -= length[month++];
    return {year, month + 1, day + 1};
}

void test_order() {
    struct Place {
        double latitude, longitude;
    };
    std::vector<Place> places;
    for (double latitude : {-66.0, -54.8, -45.0, -44.0, -20.0, 0.0, 21.4, 39.9, 44.3, 44.4, 48.6,
                            52.5, 59.9, 60.3, 65.0, 69.6, 72.0}) {
        for (double longitude : {-171.8, 32.9, 178.4}) places.push_back({latitude, longitude});
    }
    parallel_for(places.size(), [&](size_t j) {
        auto [latitude, longitude] = places[j];
        double offset = longitude < -170 ? 13 * 3600 : std::round(longitude / 15) * 3600;
        PrayerCalendar calendar({latitude, longitude}, "");
        for (int i = 0; i < 365; ++i) {
            Date date = day_of_year(2027, i);
            double midnight = unix_time(date);
            auto times = calendar.times(date, offset);
            check(times.has_value(), "enlem %.1f: vakit yok", latitude);
            if (!times) return;
            const PrayerTimes& t = *times;
            check(t.imsak < t.gunes && t.gunes < t.ogle && t.ogle <= t.ikindi &&
                      t.ikindi < t.aksam && t.aksam < t.yatsi,
                  "enlem %.1f boylam %.0f %d-%02d-%02d: sıra bozuk (%.0f %.0f %.0f %.0f %.0f %.0f)",
                  latitude, longitude, date.year, date.month, date.day, t.imsak - midnight,
                  t.gunes - midnight, t.ogle - midnight, t.ikindi - midnight,
                  t.aksam - midnight, t.yatsi - midnight);
            check(t.gunes <= t.israk && t.israk <= t.istiva && t.istiva == t.ogle - 600 &&
                      t.ikindi <= t.isfirar && t.isfirar <= t.aksam,
                  "enlem %.1f %d-%02d-%02d: kerahat sırası bozuk (%.0f %.0f %.0f)", latitude, date.year,
                  date.month, date.day, t.israk - midnight, t.istiva - midnight, t.isfirar - midnight);
            double local_noon = (t.ogle + offset - midnight) / 3600;
            check(local_noon > 10 && local_noon < 15, "öğle yanlış günde: %.1f", local_noon);
            check(t.aksam - t.gunes >= 5 * 3600 - 60, "gündüz 5 saatten kısa");
        }
    });
}

// Kuzeyde takdire geçiş ve dönüş günden güne sıçrama yapmamalı.
void test_continuity() {
    const double latitudes[] = {45.5, 48.9, 52.5, 57.0, 60.0};
    parallel_for(std::size(latitudes), [&](size_t j) {
        PrayerCalendar calendar({latitudes[j], 10}, "");
        std::optional<PrayerTimes> previous;
        for (int day = 60; day < 300; ++day) {
            auto times = calendar.times(day_of_year(2027, day), 3600);
            if (previous) {
                for (auto field : {&PrayerTimes::imsak, &PrayerTimes::yatsi}) {
                    double jump = std::fabs((*times).*field - (*previous).*field - 86400) / 60;
                    check(jump < 9, "enlem %.1f gün %d: %.1f dk sıçrama", latitudes[j], day, jump);
                }
            }
            previous = times;
        }
    });
}

// Astronomik vakitler tanımlarını tam sağlamalı; Diyanet vakti temkin çıkarılınca
// bunlardan yalnız yuvarlama ve günlük tek konum kadar (en çok 3 dk) ayrılmalı.
void test_solar() {
    const double latitudes[] = {-40, -20, 0, 21.4, 39.9, 44.3};
    std::atomic<int> worst = 0;
    parallel_for(std::size(latitudes), [&](size_t j) {
        Location location{latitudes[j], 32.9};
        PrayerCalendar calendar(location, "TR");
        for (int day = 0; day < 365; day += 5) {
            Date date = day_of_year(2027, day);
            SolarPrayerTimes sun = solar_prayer_times(date, location, "TR", 10800);
            PrayerTimes diyanet = *calendar.times(date, 10800);
            auto altitude = [&](double time) { return sun_position(time, location).altitude; };
            check(std::fabs(altitude(sun.imsak.time) + 18) < 1e-4, "imsak yüksekliği");
            check(std::fabs(altitude(sun.yatsi.time) + 17) < 1e-4, "yatsı yüksekliği");
            auto shadow = [&](double time) { return 1 / std::tan(altitude(time) * M_PI / 180); };
            check(std::fabs(shadow(sun.ikindi.time) - shadow(sun.ogle) - 1) < 1e-4, "ikindi gölgesi");
            const std::pair<double, double> pairs[] = {
                {sun.imsak.time, diyanet.imsak}, {sun.gunes.time - 420, diyanet.gunes},
                {sun.ogle + 300, diyanet.ogle}, {sun.ikindi.time + 240, diyanet.ikindi},
                {sun.aksam.time + 420, diyanet.aksam}, {sun.yatsi.time, diyanet.yatsi}};
            // Fetvalar kitabı ılıman bölge için 40-50 dakika der; güneşin eğimine göre biraz oynar.
            check(std::fabs(altitude(diyanet.israk) - 5) < 0.4 && std::fabs(altitude(diyanet.isfirar) - 5) < 0.4,
                  "enlem %.1f gün %d: kerahatte güneş %.2f ve %.2f derece", latitudes[j], day,
                  altitude(diyanet.israk), altitude(diyanet.isfirar));
            for (double length : {diyanet.israk - diyanet.gunes, diyanet.aksam - diyanet.isfirar}) {
                check(length >= 30 * 60 && length <= 50 * 60, "enlem %.1f gün %d: kerahat %.0f dk", latitudes[j], day, length / 60);
            }
            for (auto [exact, published] : pairs) {
                int difference = int(std::fabs(exact - published));
                if (difference > worst) worst = difference;
                check(difference < 180, "enlem %.1f gün %d: %d sn", latitudes[j], day, difference);
            }
        }
    });
    std::printf("  Temkin çıkarılınca Diyanet ile astronomik vakit farkı en çok %d sn\n", worst.load());

    SolarPrayerTimes berlin = solar_prayer_times({2027, 6, 21}, {52.5, 13.4}, "DE", 7200);
    check(berlin.imsak.status == EventStatus::AlwaysAbove, "Berlin'de haziranda gerçek imsak yok");
    check(berlin.gunes.status == EventStatus::Occurs, "ama güneş doğar");
}

void test_yatsi_country() {
    Location rome{41.9, 12.5};
    Date date{2027, 3, 1};
    double italy = PrayerCalendar(rome, "IT").times(date, 3600)->yatsi;
    double turkey = PrayerCalendar(rome, "TR").times(date, 3600)->yatsi;
    check(turkey - italy >= 240 && turkey - italy <= 420, "16° ile 17° farkı %.0f sn", turkey - italy);
}

// Takdir sınırının iki yanında gündönümü yatsısı aynı olmalı: 16°'lik gerçek yatsı orada
// takdirî yatsıyla karşılaşır. İmsak sınırda gerçekten sıçrar; Diyanet'in tablosu da öyledir.
void test_estimation_limit() {
    PrayerCalendar south({44.38, 12}, "IT"), north({44.39, 12}, "IT");
    double largest = 0;
    for (int day = 0; day < 365; ++day) {
        Date date = day_of_year(2027, day);
        largest = std::max(largest, std::fabs(south.times(date, 3600)->yatsi - north.times(date, 3600)->yatsi));
    }
    std::printf("  Takdir sınırının iki yanında yatsı farkı en çok %.0f dk\n", largest / 60);
    PrayerTimes real = *south.times({2027, 6, 21}, 3600), estimated = *north.times({2027, 6, 21}, 3600);
    check(!real.imsak_estimated && !real.yatsi_estimated && estimated.imsak_estimated && estimated.yatsi_estimated, "takdir 44,38 ile 44,39 arasında başlamalı");
    check(std::fabs(real.yatsi - estimated.yatsi) <= 60, "gündönümünde yatsı farkı %.0f sn",
          real.yatsi - estimated.yatsi);
}

// Yüksek enlem yöntemleri ve asr-ı sani, api.aladhan.com ile. Orada temkin yoktur; bizde pay, temkinli
// akşam ile güneş arasındaki geceden alındığından fark temkinin izin verdiği aralıkta kalmalı.
void test_methods() {
    const std::map<std::string, HighLatitude> names = {
        {"gece-yarisi", HighLatitude::Middle}, {"yedide-bir", HighLatitude::Seventh}, {"aci", HighLatitude::Angle}};
    double worst = 0, worst_asr = 0;
    int limited = 0, grazing = 0;
    const auto rows = read_csv("tests/data/aladhan.csv");
    for (const Row& row : rows) {
        const std::string date = row.at("date");
        const Date day{std::stoi(date), std::stoi(date.substr(5)), std::stoi(date.substr(8))};
        const HighLatitude rule = names.at(row.at("method"));
        const Location location{number(row, "latitude"), number(row, "longitude")};
        // Karşılaştırma verisinde yatsı her yerde 16 derecedir; ABD kuralı güneyde de onu verir.
        const auto times = PrayerCalendar(location, "US", {Asr::Sani, rule}).times(day, std::round(location.longitude / 15) * 3600);
        check(times.has_value(), "%s %s: vakit yok", row.at("place").c_str(), date.c_str());
        if (!times) continue;
        // Bizim vaktimizden farkı, dakika; veri yalnız saati verdiğinden günün farkı atılır.
        auto difference = [&](double time, const char* key) {
            const double clock = std::stoi(row.at(key)) * 60 + std::stoi(row.at(key).substr(3));
            return std::remainder(time / 60 - clock, 1440);
        };
        auto portion = [&](double angle) { return rule == HighLatitude::Middle ? 0.5 : rule == HighLatitude::Seventh ? 1.0 / 7 : angle / 60; };
        // Payın ucu temkinle kayar: gece 14 dakika kısadır, uçları 7'şer dakika içeridedir.
        const double sahur = -7 + 14 * portion(18), yatsi = 7 - 14 * portion(16);
        const double got[] = {difference(times->imsak, "fajr"), difference(times->yatsi, "isha")};
        const double shift[] = {sahur, yatsi};
        for (int i = 0; i < 2; ++i) {
            const double outside = std::max({0.0, std::min(0.0, shift[i]) - got[i], got[i] - std::max(0.0, shift[i])});
            // Alaca karanlığın ufka teğet kaldığı günde 0,02 derece birkaç dakika eder. Orada ölçü güneşin açısıdır.
            const double angle = sun_position(i ? times->yatsi : times->imsak, location).altitude + (i ? 16 : 18);
            if (outside > 2 && std::fabs(angle) < 0.03) {
                ++grazing;
                continue;
            }
            worst = std::max(worst, outside);
            check(outside <= 2, "%s %s %s: %s %.1f dk", row.at("place").c_str(), date.c_str(), row.at("method").c_str(),
                  i ? "yatsı" : "imsak", got[i]);
        }
        limited += times->imsak_estimated || times->yatsi_estimated;
        const double asr = std::fabs(difference(times->ikindi, "asr") - 4);
        worst_asr = std::max(worst_asr, asr);
        check(asr <= 2, "%s %s: asr-ı sani %.1f dk", row.at("place").c_str(), date.c_str(), asr);
    }
    std::printf("  Aladhan, %zu gün (%d tanesinde pay sınırlıyor): imsak ve yatsı en çok %.1f dk, asr-ı sani %.1f dk; "
                "%d vakit açısıyla doğrulandı\n", rows.size(), limited, worst, worst_asr, grazing);
    check(grazing <= 3, "açıyla doğrulanan vakit çok: %d", grazing);
}

// Yöntem her enlemde ve her gün vakit vermeli; Türkiye'de yalnız ikindi değişmeli.
void test_method_range() {
    const HighLatitude rules[] = {HighLatitude::Middle, HighLatitude::Seventh, HighLatitude::Angle};
    parallel_for(181, [&](size_t j) {
        const double latitude = std::clamp(double(j) - 90, -89.9, 89.9);
        for (HighLatitude rule : rules) {
            PrayerCalendar calendar({latitude, 10}, "", {Asr::Sani, rule});
            for (int i = 0; i < 365; i += 3) {
                const auto t = calendar.times(day_of_year(2027, i), 3600);
                check(t && t->imsak <= t->gunes && t->gunes <= t->israk && t->israk <= t->istiva && t->istiva < t->ogle &&
                          t->ogle <= t->ikindi && t->ikindi <= t->isfirar && t->isfirar <= t->aksam && t->aksam <= t->yatsi &&
                          t->yatsi - 86400 <= t->imsak + 120,
                      "enlem %.1f gün %d yöntem %d: sıra bozuk", latitude, i, int(rule));
                if (t && std::fabs(latitude) < 80) {
                    check(t->imsak < t->gunes && t->ikindi < t->aksam && t->aksam < t->yatsi, "enlem %.1f gün %d: vakit yok oldu", latitude, i);
                }
            }
        }
    });
    PrayerCalendar plain({41, 29}, "TR");
    double least = 1e9, most = 0;
    for (HighLatitude rule : rules) {
        PrayerCalendar other({41, 29}, "TR", {Asr::Sani, rule});
        for (int i = 0; i < 365; ++i) {
            const PrayerTimes a = *plain.times(day_of_year(2027, i), 10800), b = *other.times(day_of_year(2027, i), 10800);
            check(a.imsak == b.imsak && a.gunes == b.gunes && a.ogle == b.ogle && a.aksam == b.aksam && a.yatsi == b.yatsi &&
                      a.israk == b.israk && a.isfirar == b.isfirar, "İstanbul'da yalnız ikindi değişmeli, gün %d", i);
            least = std::min(least, b.ikindi - a.ikindi), most = std::max(most, b.ikindi - a.ikindi);
        }
    }
    std::printf("  İstanbul'da asr-ı sani, asr-ı evvelden %.0f-%.0f dk sonra\n", least / 60, most / 60);
}

// Kerahatin uçlarında güneşin açısı, dünyanın her yerinde.
void test_kerahat_angles() {
    double low = 1e9, high = -1e9;
    for (double latitude : {-50.0, -30.0, 0.0, 21.4, 39.9, 52.5, 58.0}) {
        const Location location{latitude, 32.9};
        PrayerCalendar calendar(location, "");
        for (int i = 0; i < 365; i += 7) {
            const Date date = day_of_year(2027, i);
            const PrayerTimes t = *calendar.times(date, 10800);
            const double transit = solar_transit(unix_time(date) + 43200 - 10800, location);
            for (double time : {t.istiva, t.ogle}) {
                const double angle = std::fabs(time - transit) / 240;  // güneş saatte 15 derece döner
                low = std::min(low, angle), high = std::max(high, angle);
            }
        }
    }
    std::printf("  Öğle kerahatinin iki ucunda saat açısı %.2f-%.2f derece\n", low, high);
    check(low > 1.25 - 0.22 && high < 1.25 + 0.22, "öğle kerahatinin saat açısı %.2f-%.2f", low, high);  // yuvarlama payı
    // Kutup dairesinin iki yanı: kışın güneş 5 dereceye çıkmaz, yazın altına inmez.
    const PrayerTimes winter = *PrayerCalendar({64, 20}, "").times({2027, 12, 21}, 3600);
    check(winter.israk == winter.istiva && winter.isfirar == winter.ikindi, "64. enlemde kışın gündüz hep kerahat olmalı");
    const PrayerTimes summer = *PrayerCalendar({80, 20}, "").times({2027, 6, 21}, 3600);
    check(summer.israk == summer.gunes && summer.isfirar == summer.aksam, "80. enlemde yazın kerahat olmamalı");
}

// Her vaktin ilk ve son anı doğru vakte düşmeli.
void test_periods() {
    const PrayerTimes t = *PrayerCalendar({39.9, 32.9}, "TR").times({2027, 3, 1}, 10800);
    const std::pair<double, Period> starts[] = {
        {t.imsak, Period::Sabah}, {t.gunes, Period::GunesKerahati}, {t.israk, Period::Kusluk},
        {t.istiva, Period::OgleKerahati}, {t.ogle, Period::Ogle}, {t.ikindi, Period::Ikindi},
        {t.isfirar, Period::IkindiKerahati}, {t.aksam, Period::Aksam}, {t.yatsi, Period::Yatsi}};
    Period before = Period::Yatsi;
    for (auto [start, period] : starts) {
        check(period_at(t, start - 1) == before, "%.0f öncesi yanlış vakit", start);
        check(period_at(t, start) == period, "%.0f başında yanlış vakit", start);
        before = period;
    }
    // Yazın kuzeyde yatsı gece yarısından sonra girer; o ana dek akşamdır.
    const PrayerTimes summer = *PrayerCalendar({57, 0}, "GB").times({2027, 6, 21}, 7200);
    const double midnight = unix_time({2027, 6, 21}) - 7200;
    check(summer.yatsi > midnight + 86400, "57. enlemde haziranda yatsı gece yarısını aşmalı");
    check(period_at(summer, midnight + 60) == Period::Aksam, "gece yarısından hemen sonra hâlâ akşam");
}

// Bütün yıl, dört yöntemle: gece yarısını aşan akşam ve yatsı, ondan önce giren imsak da doğru günden sayılmalı.
void test_turns() {
    const struct { const char* name; Location location; const char* country; double offset; } places[] = {
        {"İstanbul", {41.01, 28.98}, "TR", 3}, {"Kazan", {55.79, 49.12}, "RU", 3}, {"Nome", {64.5, -165.4}, "US", -8},
        {"Nuuk", {64.18, -51.7}, "GL", -1},    {"Oslo", {59.91, 10.75}, "NO", 2},  {"Fuyuan", {48.36, 134.3}, "CN", 8},
        {"Vorkuta", {67.5, 64.06}, "RU", 3},   {"Ushuaia", {-54.8, -68.3}, "AR", -3}};
    std::atomic<int> late{0}, early{0};
    parallel_for(std::size(places) * 4, [&](size_t i) {
        const auto& p = places[i / 4];
        const double offset = p.offset * 3600;
        PrayerCalendar calendar(p.location, p.country, {Asr::Sani, HighLatitude(i % 4)});
        for (int d = 0; d < 365; ++d) {
            const double midnight = unix_time({2027, 1, 1}) + d * 86400.0, start = midnight - offset;
            std::optional<PrayerTimes> days[4];  // dün, bugün, yarın, öbür gün
            for (int k = 0; k < 4; ++k) days[k] = calendar.times(utc_date(midnight + (k - 1) * 86400.0), offset);
            late += days[0]->aksam > start, early += days[2]->imsak < start + 86400;
            // Harita ve gün çubuğu komşu günlere bakmaz, onların vakitlerini bugünküyle aynı sayar. Vakitler günden güne
            // sıçramıyorsa (güneyde takdirin başladığı gün sıçrar), vaktin ucundan uzakta aynısını demelidirler.
            const bool smooth = std::fabs(days[1]->yatsi - days[0]->yatsi - 86400) < 2400 && std::fabs(days[2]->imsak - days[1]->imsak - 86400) < 2400;
            for (double time = start; time < start + 86400; time += 300) {
                const Turn turn = turn_at(*days[1], days[0], days[2], time);
                check(turn.current_time <= time && time < turn.next_time && turn.next == (turn.current + 1) % 6, "%s, yöntem %zu, gün %d, %.0f. dk: süren %d (%.0f dk), sıradaki %d (%.0f dk)",
                      p.name, i % 4, d, (time - start) / 60, turn.current, (turn.current_time - time) / 60, turn.next, (turn.next_time - time) / 60);
                for (int k = 0; k < 3; ++k) {
                    for (auto prayer : kPrayerTimes) {
                        const double other = (*days[k]).*prayer;  // gecenin yarısında buluşan yatsı ile ertesi imsak iki dakika yer değiştirebilir
                        check(!(other <= time && other > turn.current_time + 120), "%s, yöntem %zu, gün %d: araya giren vakit atlandı", p.name, i % 4, d);
                    }
                }
                constexpr int kGroups[] = {0, 1, 1, 1, 2, 3, 3, 4, 5};
                if (smooth && time - turn.current_time > 2400 && turn.next_time - time > 2400) {
                    check(kGroups[int(period_at(*days[1], time))] == turn.current, "%s, yöntem %zu, gün %d, %.0f. dk: rengi başka vaktin", p.name, i % 4, d, (time - start) / 60);
                }
            }
            // Gece yarısı, bugünden de yarından da bakılsa aynı vakittir.
            const Turn from_today = turn_at(*days[1], days[0], days[2], start + 86400), from_tomorrow = turn_at(*days[2], days[1], days[3], start + 86400);
            check(from_today.current == from_tomorrow.current && from_today.current_time == from_tomorrow.current_time && from_today.next_time == from_tomorrow.next_time,
                  "%s, yöntem %zu, gün %d: gece yarısı vakit değişiyor", p.name, i % 4, d);
        }
    });
    std::printf("  Gece yarısını aşan akşam %d, ondan önce giren imsak %d kez sınandı\n", late.load(), early.load());
    check(late > 100 && early > 100, "sınanacak gece kalmadı");
    // Dün tanımsızsa imsaka kadar yatsı sayılır, başı bilinmez; yarın tanımsızsa sıradakinin saati bilinmez.
    const PrayerTimes t = *PrayerCalendar({39.9, 32.9}, "TR").times({2027, 3, 1}, 10800);
    const Turn before = turn_at(t, {}, {}, t.imsak - 60), after = turn_at(t, {}, {}, t.yatsi + 60);
    check(before.current == 5 && std::isnan(before.current_time) && before.next == 0 && before.next_time == t.imsak, "dün tanımsızken");
    check(after.current == 5 && after.current_time == t.yatsi && after.next == 0 && std::isnan(after.next_time), "yarın tanımsızken");
}

void test_undefined_near_pole() {
    check(!PrayerCalendar({89, 0}, "").times({2027, 12, 21}, 0), "kutup gecesinde vakit tanımsız olmalı");
    check(PrayerCalendar({82, 0}, "").times({2027, 12, 21}, 0).has_value(), "82° tanımlı olmalı");
}

}  // namespace

int main() {
    test_order();
    test_solar();
    test_continuity();
    test_yatsi_country();
    test_estimation_limit();
    test_methods();
    test_method_range();
    test_kerahat_angles();
    test_periods();
    test_turns();
    test_undefined_near_pole();
    return report("test_prayer");
}
