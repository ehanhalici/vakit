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

void test_order(Method method, int day_step) {
    struct Place {
        double latitude, longitude;
    };
    std::vector<Place> places;
    for (double latitude : {-66.0, -54.8, -45.0, -44.0, -20.0, 0.0, 21.4, 39.9, 44.4, 44.6, 48.6,
                            52.5, 59.9, 60.3, 65.0, 69.6, 72.0}) {
        for (double longitude : {-171.8, 32.9, 178.4}) places.push_back({latitude, longitude});
    }
    parallel_for(places.size(), [&](size_t j) {
        auto [latitude, longitude] = places[j];
        double offset = longitude < -170 ? 13 * 3600 : std::round(longitude / 15) * 3600;
        PrayerCalendar calendar({latitude, longitude}, "", method);
        for (int i = 0; i < 365; i += day_step) {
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
        PrayerCalendar calendar({latitudes[j], 10}, "", Method::Astronomical);
        std::optional<PrayerTimes> previous;
        for (int day = 60; day < 300; ++day) {
            auto times = calendar.times(day_of_year(2027, day), 3600);
            if (previous) {
                for (auto field : {&PrayerTimes::imsak, &PrayerTimes::yatsi}) {
                    double jump = std::fabs((*times).*field - (*previous).*field - 86400) / 60;
                    check(jump < 8, "enlem %.1f gün %d: %.1f dk sıçrama", latitudes[j], day, jump);
                }
            }
            previous = times;
        }
    });
}

void test_yatsi_country() {
    Location rome{41.9, 12.5};
    Date date{2027, 3, 1};
    double italy = PrayerCalendar(rome, "IT").times(date, 3600)->yatsi;
    double turkey = PrayerCalendar(rome, "TR").times(date, 3600)->yatsi;
    check(turkey - italy >= 240 && turkey - italy <= 420, "16° ile 17° farkı %.0f sn", turkey - italy);
}

void test_undefined_near_pole() {
    check(!PrayerCalendar({89, 0}, "").times({2027, 12, 21}, 0), "kutup gecesinde vakit tanımsız olmalı");
    check(PrayerCalendar({82, 0}, "").times({2027, 12, 21}, 0).has_value(), "82° tanımlı olmalı");
}

}  // namespace

int main() {
    test_order(Method::DiyanetCalendar, 1);
    test_order(Method::Astronomical, 7);
    test_continuity();
    test_yatsi_country();
    test_undefined_near_pole();
    return report("test_prayer");
}
