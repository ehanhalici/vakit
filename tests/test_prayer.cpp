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
    check(!real.estimated && estimated.estimated, "takdir 44,38 ile 44,39 arasında başlamalı");
    check(std::fabs(real.yatsi - estimated.yatsi) <= 60, "gündönümünde yatsı farkı %.0f sn",
          real.yatsi - estimated.yatsi);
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
    test_undefined_near_pole();
    return report("test_prayer");
}
