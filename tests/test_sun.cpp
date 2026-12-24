#include "../src/internal.hpp"
#include "../src/moon.hpp"

#include <algorithm>
#include <cmath>

#include "check.hpp"

using namespace vakit;

namespace {

constexpr double kDegree = M_PI / 180;

double wrap(double degrees) { return std::remainder(degrees, 360); }

Location location_of(const Row& row) {
    return {number(row, "latitude"), number(row, "longitude"),
            row.count("elevation") ? number(row, "elevation") : 0};
}

// NASA JPL Horizons (DE441) ile havasız yükseklik, azimut ve uzaklık.
//
// Horizons azimutu yerin anlık dönme kutbundan, SOFA ise haritaların jeodezik
// kuzeyinden ölçer. İki kuzey arasındaki açı (x sin L + y cos L) / cos(enlem);
// karşılaştırmadan önce referans jeodezik kuzeye çevrilir.
void test_position() {
    double worst_altitude = 0, worst_azimuth = 0, worst_without_dut1 = 0;
    auto rows = read_csv("tests/data/horizons.csv");
    for (const Row& row : rows) {
        double time = number(row, "unix_time"), altitude = number(row, "altitude");
        Location location = location_of(row);
        EarthOrientation earth{number(row, "dut1"), number(row, "polar_x"),
                               number(row, "polar_y")};
        auto sun = sun_position(time, location, {}, earth);
        double longitude = location.longitude * kDegree;
        double north_offset =
            (earth.polar_x * std::sin(longitude) + earth.polar_y * std::cos(longitude)) /
            std::cos(location.latitude * kDegree) / 3600;
        double azimuth = number(row, "azimuth") - north_offset;
        auto plain = sun_position(time, location);
        double d_altitude = std::fabs(sun.altitude - altitude) * 3600;
        // Azimut farkının gökyüzündeki karşılığı.
        double d_azimuth = std::fabs(wrap(sun.azimuth - azimuth)) * 3600 *
                           std::cos(altitude * kDegree);
        worst_altitude = std::max(worst_altitude, d_altitude);
        worst_azimuth = std::max(worst_azimuth, d_azimuth);
        worst_without_dut1 =
            std::max(worst_without_dut1, std::fabs(plain.altitude - altitude) * 3600);
        // Kutup yerindeki 0,01" belirsizlik azimutta 1/cos(enlem) kadar büyür.
        double azimuth_limit = 1 + 0.01 / std::cos(location.latitude * kDegree);
        check(d_altitude < 1 && d_azimuth < azimuth_limit,
              "Horizons enlem %.2f t=%.0f: yükseklik %.2f\", azimut %.2f\"",
              location.latitude, time, d_altitude, d_azimuth);
        double distance = sun_ephemeris(time).distance_au;
        check(std::fabs(distance - number(row, "distance_au")) < 5e-5,
              "uzaklık %.7f != %s", distance, row.at("distance_au").c_str());
    }
    std::printf("  Horizons, %zu an: en büyük fark yükseklik %.3f\", azimut %.3f\"; "
                "yer dönüş verisi verilmezse yükseklik %.1f\"\n",
                rows.size(), worst_altitude, worst_azimuth, worst_without_dut1);
}

// Horizons, 1905-2090: yer dönüş verisi verilmeden. UTC'nin bulunmadığı 1960 öncesinde
// asıl sınanan, TT-UT farkıdır (Delta T).
void test_eras() {
    std::map<std::string, double> worst;
    double worst_delta_t = 0;
    for (const Row& row : read_csv("tests/data/horizons_eras.csv")) {
        double time = number(row, "unix_time"), altitude = number(row, "altitude");
        bool sun = row.at("body") == "10", before_utc = time < unix_time({1960, 1, 1});
        double ours = sun ? sun_position(time, location_of(row)).altitude
                          : moon_position(time, location_of(row)).altitude;
        double difference = std::fabs(ours - altitude) * 3600;
        double& w = worst[before_utc ? "1960 öncesi" : "sonrası"];
        w = std::max(w, difference);
        // UTC döneminde UT1-UTC en çok 0,9 sn, yani 13,5" yazar.
        check(difference < (before_utc ? 1 : 13.5), "Horizons %s t=%.0f: %.2f\"",
              sun ? "güneş" : "Ay", time, difference);
        auto utc = internal::to_jd(time), tt = internal::utc_to_tt(utc);
        double delta_t = ((tt.day - utc.day) + (tt.fraction - utc.fraction)) * 86400;
        worst_delta_t = std::max(worst_delta_t, std::fabs(delta_t - number(row, "delta_t")));
    }
    check(worst_delta_t < 1.5, "TT-UT farkı %.2f sn", worst_delta_t);
    std::printf("  Horizons 1905-2090, güneş ve Ay: 1960 öncesinde en büyük fark %.2f\", sonrasında "
                "%.1f\"; TT-UT en çok %.1f sn farklı\n",
                worst["1960 öncesi"], worst["sonrası"], worst_delta_t);
}

// Gece yarısının hemen altındaki an, bölmenin yuvarlanması yüzünden yarına kaymamalı.
void test_midnight() {
    int rounded = 0;
    for (int day = 0; day < 60000; ++day) {
        double time = std::nextafter(day * 86400.0, -1);
        if (std::floor(time / 86400) != day) continue;  // yalnız yuvarlananlar
        ++rounded;
        double jump = sun_position(time, {41, 29}).altitude - sun_position(time - 0.01, {41, 29}).altitude;
        check(std::fabs(jump) < 1e-3, "%d. günün gece yarısı: %.4f derece sıçrama", day, jump);
    }
    check(rounded > 0, "gece yarısı yuvarlaması sınanmadı");
}

// USNO dakika tabloları.
void test_events() {
    int compared = 0;
    double worst = 0;
    for (const Row& row : read_csv("tests/data/usno.csv")) {
        Date date;
        std::sscanf(row.at("date").c_str(), "%d-%d-%d", &date.year, &date.month, &date.day);
        double offset = number(row, "utc_offset") * 3600;
        Location location = location_of(row);
        SunEvents events = sun_events(date, location, offset);
        const std::pair<const char*, SunEvent> expected[] = {
            {"civil_dawn", events.civil_dawn}, {"sunrise", events.sunrise},
            {"transit", {EventStatus::Occurs, events.transit}},
            {"sunset", events.sunset}, {"civil_dusk", events.civil_dusk}};
        for (auto& [name, event] : expected) {
            const std::string& text = row.at(name);
            if (text.empty()) {
                // USNO, ufkun altında kalan öğle geçişini listelemiyor.
                if (event.time == events.transit) continue;
                check(event.status != EventStatus::Occurs, "%s %s enlem %.2f: olay beklenmiyordu",
                      row.at("date").c_str(), name, location.latitude);
                continue;
            }
            double minute = std::stoi(text.substr(0, 2)) * 60 + std::stoi(text.substr(3));
            double ours = (event.time + offset - unix_time(date)) / 60;
            double difference = std::fabs(std::remainder(ours - minute, 1440)) * 60;
            worst = std::max(worst, difference);
            ++compared;
            // Referans dakikaya yuvarlı (30 sn); USNO'nun kendi hatası için 2 sn pay.
            // Saniye altı doğruluğu test_position ve test_crossing_consistency sınar.
            check(event.status == EventStatus::Occurs && difference <= 32,
                  "%s %s enlem %.2f: fark %.0f sn", row.at("date").c_str(), name,
                  location.latitude, difference);
        }
    }
    std::printf("  USNO, %d olay: en büyük fark %.1f sn (yuvarlama payı 30 sn)\n", compared, worst);
}

// Olay anı, aynı modelde tam olarak istenen yüksekliğe denk gelmeli.
void test_crossing_consistency() {
    for (double latitude : {-60.0, -23.0, 0.0, 41.0, 59.0}) {
        Location location{latitude, 30};
        double transit = solar_transit(unix_time({2026, 4, 10}) + 36000, location);
        check(std::fabs(sun_position(transit, location).hour_angle) < 1e-6, "öğle saat açısı");
        for (double altitude : {-18.0, -6.0, kStandardHorizon, 5.0}) {
            for (Side side : {Side::Morning, Side::Evening}) {
                SunEvent event = sun_crossing(transit, location, altitude, side);
                check(event.status == EventStatus::Occurs &&
                          std::fabs(sun_position(event.time, location).altitude - altitude) < 1e-5,
                      "enlem %.0f yükseklik %.2f", latitude, altitude);
                check((event.time < transit) == (side == Side::Morning), "olay yanlış tarafta");
            }
        }
        // Alt geçişte ufka neredeyse teğet: küçük yükseklik hatası büyük zaman hatası demektir.
        double lowest = sun_position(transit - 43200, location).altitude;
        for (double above : {1e-6, 1e-7}) {
            SunEvent event = sun_crossing(transit, location, lowest + above, Side::Morning);
            check(std::fabs(sun_position(event.time, location).altitude - lowest - above) < 2e-8,
                  "enlem %.0f: teğet geçiş", latitude);
        }
    }
}

// Eski calculate_sun_angle() hataları geri gelmesin.
void test_regressions() {
    // 21 Haziran 2026 11:00 UTC: eski kod azimutu 206,6 veriyordu, doğrusu 232,0.
    Location old_default{38.72868, 34.38236, 1054};
    double time = unix_time({2026, 6, 21}) + 11 * 3600;
    double azimuth = sun_position(time, old_default).azimuth;
    check(std::fabs(azimuth - 231.98) < 0.05, "azimut %.2f", azimuth);

    check(refraction(-5.11) == 0 && refraction(-18) == 0, "ufkun altında kırılma");
    check(std::fabs(refraction(0) - 0.483) < 0.01, "ufukta kırılma %.3f", refraction(0));
    for (double altitude = -0.8; altitude < 90; altitude += 0.1) {
        check(refraction(altitude) > refraction(altitude + 0.1), "kırılma tekdüze azalmalı");
    }
}

void test_polar() {
    Location tromso{69.6489, 18.9551};
    check(sun_events({2026, 6, 21}, tromso, 7200).sunset.status == EventStatus::AlwaysAbove,
          "Tromsø'da haziranda güneş batmaz");
    SunEvents winter = sun_events({2026, 12, 21}, tromso, 3600);
    check(winter.sunrise.status == EventStatus::AlwaysBelow, "Tromsø'da aralıkta güneş doğmaz");
    check(winter.civil_dawn.status == EventStatus::Occurs, "ama sivil tan olur");
    for (double latitude : {90.0, -90.0}) {
        SunEvents pole = sun_events({2026, 6, 21}, {latitude, 0}, 0);
        check(pole.sunrise.status != EventStatus::Occurs, "kutupta günlük doğuş yok");
    }
}

// Güneş öğlesi, UTC farkı ne olursa olsun istenen yerel güne düşmeli.
void test_date_line() {
    for (auto [longitude, hours] : {std::pair{-171.77, 13.0}, {-157.4, 14.0}, {-176.6, -10.0},
                                    {178.4, 12.0}, {75.99, 8.0}}) {
        double transit = sun_events({2026, 3, 1}, {-13.8, longitude}, hours * 3600).transit;
        double local_hour = (transit + hours * 3600 - unix_time({2026, 3, 1})) / 3600;
        check(local_hour > 9 && local_hour < 16, "boylam %.1f: öğle %.1f", longitude, local_hour);
    }
}

// Tepe noktasında güneş başucundadır.
void test_overhead() {
    for (double time = unix_time({2024, 1, 1}); time < unix_time({2027, 1, 1}); time += 9.37 * 86400) {
        double altitude = sun_position(time, subsolar_point(time)).altitude;
        check(altitude > 89.999, "%.0f: tepe noktasında güneş %.4f derece", time, altitude);
    }
}

}  // namespace

int main() {
    test_position();
    test_eras();
    test_midnight();
    test_events();
    test_crossing_consistency();
    test_regressions();
    test_polar();
    test_date_line();
    test_overhead();
    return report("test_sun");
}
