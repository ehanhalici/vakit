#include "../src/moon.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include "check.hpp"
#include "sofa.h"

using namespace vakit;

namespace {

constexpr double kDegree = M_PI / 180;

Location location_of(const Row& row) {
    return {number(row, "latitude"), number(row, "longitude"),
            row.count("elevation") ? number(row, "elevation") : 0};
}

Date parse_date(const std::string& text) {
    return {std::stoi(text.substr(0, 4)), std::stoi(text.substr(5, 2)),
            std::stoi(text.substr(8, 2))};
}

// NASA JPL Horizons, yeryüzünden. Azimut düzeltmesi için test_sun.cpp'ye bakın.
void test_position() {
    double worst_altitude = 0, worst_azimuth = 0, worst_distance = 0, worst_plain = 0;
    auto rows = read_csv("tests/data/horizons_moon.csv");
    for (const Row& row : rows) {
        double time = number(row, "unix_time"), altitude = number(row, "altitude");
        Location location = location_of(row);
        EarthOrientation earth{number(row, "dut1"), number(row, "polar_x"),
                               number(row, "polar_y")};
        auto moon = moon_position(time, location, {}, earth);
        double longitude = location.longitude * kDegree;
        double cosine = std::cos(location.latitude * kDegree);
        double north_offset = (earth.polar_x * std::sin(longitude) +
                               earth.polar_y * std::cos(longitude)) / cosine / 3600;
        double azimuth = number(row, "azimuth") - north_offset;
        double d_altitude = std::fabs(moon.altitude - altitude) * 3600;
        double d_azimuth = std::fabs(std::remainder(moon.azimuth - azimuth, 360)) * 3600 *
                           std::cos(altitude * kDegree);
        double d_distance = std::fabs(moon.distance_km - number(row, "distance_km"));
        worst_altitude = std::max(worst_altitude, d_altitude);
        worst_azimuth = std::max(worst_azimuth, d_azimuth);
        worst_distance = std::max(worst_distance, d_distance);
        worst_plain = std::max(
            worst_plain, std::fabs(moon_position(time, location).altitude - altitude) * 3600);
        check(d_altitude < 1 && d_azimuth < 1 + 0.01 / cosine && d_distance < 1,
              "Horizons enlem %.2f t=%.0f: yükseklik %.2f\", azimut %.2f\", uzaklık %.2f km",
              location.latitude, time, d_altitude, d_azimuth, d_distance);
    }
    std::printf("  Horizons, %zu an: en büyük fark yükseklik %.3f\", azimut %.3f\", "
                "uzaklık %.2f km; yer dönüş verisi verilmezse yükseklik %.1f\"\n",
                rows.size(), worst_altitude, worst_azimuth, worst_distance, worst_plain);
}

// JPL Horizons, yer merkezinden; JPL düzeltmesinin bütün aralığı (1900-2100).
void test_phase() {
    double worst_elongation = 0, worst_distance = 0, worst_light = 0;
    auto rows = read_csv("tests/data/horizons_phase.csv");
    for (const Row& row : rows) {
        double tai, tai_fraction, utc, utc_fraction;
        double jd = number(row, "jd_tt"), day = std::floor(jd - 0.5) + 0.5;
        iauTttai(day, jd - day, &tai, &tai_fraction);
        iauTaiutc(tai, tai_fraction, &utc, &utc_fraction);
        auto phase = moon_phase(((utc - 2440587.5) + utc_fraction) * 86400);
        double elongation = std::fabs(phase.elongation - number(row, "elongation")) * 3600;
        double distance = std::fabs(phase.distance_km - number(row, "distance_km"));
        double light = std::fabs(phase.illuminated * 100 - number(row, "illuminated_percent"));
        worst_elongation = std::max(worst_elongation, elongation);
        worst_distance = std::max(worst_distance, distance);
        worst_light = std::max(worst_light, light);
        check(elongation < 1 && distance < 1 && light < 0.01,
              "JD %.4f: açı %.2f\", uzaklık %.2f km, aydınlık %.4f", jd, elongation, distance,
              light);
    }
    std::printf("  Horizons 1900-2100, %zu an: en büyük fark açı %.2f\", uzaklık %.2f km, "
                "aydınlık %%%.4f\n", rows.size(), worst_elongation, worst_distance, worst_light);
}

// USNO dakika tabloları: doğuş, meridyen geçişi, batış ve evreler.
void test_usno() {
    int compared = 0;
    double worst = 0;
    for (const Row& row : read_csv("tests/data/usno_moon.csv")) {
        Date date = parse_date(row.at("date"));
        double offset = number(row, "utc_offset") * 3600;
        MoonEvents events = moon_events(date, location_of(row), offset);
        const std::pair<const char*, std::optional<double>> expected[] = {
            {"rise", events.rise}, {"transit", events.transit}, {"set", events.set}};
        for (auto& [name, event] : expected) {
            const std::string& text = row.at(name);
            const char *day = row.at("date").c_str(), *latitude = row.at("latitude").c_str();
            double ours = event ? (*event + offset - unix_time(date)) / 60 : -1;
            if (text.empty()) {
                // USNO ufkun altındaki geçişi yazmaz; gün sınırındaki olay komşu güne yuvarlanır.
                bool hidden = std::string(name) == "transit" && event &&
                              moon_position(*event, location_of(row)).altitude < 0;
                check(!event || hidden || ours > 1439.5, "%s %s enlem %s: olay beklenmiyordu",
                      day, name, latitude);
                continue;
            }
            check(event.has_value(), "%s %s enlem %s: olay yok", day, name, latitude);
            if (!event) continue;
            double minute = std::stoi(text.substr(0, 2)) * 60 + std::stoi(text.substr(3));
            double difference = std::fabs(ours - minute) * 60;
            worst = std::max(worst, difference);
            ++compared;
            check(difference <= 32, "%s %s enlem %s: fark %.0f sn", day, name, latitude, difference);
        }
    }
    std::printf("  USNO, %d olay: en büyük fark %.1f sn (yuvarlama payı 30 sn)\n", compared, worst);

    const std::map<std::string, double> longitudes = {
        {"New Moon", 0}, {"First Quarter", 90}, {"Full Moon", 180}, {"Last Quarter", 270}};
    // USNO dakikaya yuvarlar ve gelecekteki yıllarda kendi yer dönüşü (Delta T)
    // tahminini kullanır: fark her evrede aynı yönde, yıldan yıla düzgün büyür
    // (1970'te 0, 2030'da 14 sn). Açının kendisini test_phase JPL ile sınar. Burada
    // yıl içi dağılım yuvarlamayı, ortası da bu kaymayı aşmamalı.
    std::map<std::string, std::pair<double, double>> range;
    auto rows = read_csv("tests/data/usno_phases.csv");
    for (const Row& row : rows) {
        const std::string& utc = row.at("utc");
        double expected = unix_time(parse_date(utc)) + std::stoi(utc.substr(11, 2)) * 3600 +
                          std::stoi(utc.substr(14, 2)) * 60;
        double longitude = longitudes.at(row.at("phase"));
        double difference = moon_phase_time(expected + 90000, longitude) - expected;
        auto& [low, high] = range.try_emplace(utc.substr(0, 4), difference, difference).first->second;
        low = std::min(low, difference), high = std::max(high, difference);
    }
    std::printf("  USNO, %zu evre; yıl: en küçük..en büyük fark (sn):", rows.size());
    for (auto& [year, limits] : range) {
        auto [low, high] = limits;
        std::printf(" %s: %+.0f..%+.0f", year.c_str(), low, high);
        check(high - low < 62 && std::fabs(high + low) / 2 < 15, "%s evreleri", year.c_str());
    }
    std::printf("\n");
}

void test_consistency() {
    double time = unix_time({2026, 12, 24});
    for (int day = 0; day < 60; ++day) {
        double now = time + day * 86400.0;
        for (double longitude : {0.0, 90.0, 180.0, 270.0}) {
            double next = next_moon_phase(now, longitude), last = previous_moon_phase(now, longitude);
            check(last <= now && now < next && next - last > 28 * 86400 && next - last < 31 * 86400,
                  "evre aralığı gün %d", day);
            check(phase_name(moon_phase(next)) == PhaseName(int(longitude / 90) * 2), "evre adı");
        }
    }
    check(phase_name({45, 0, 0, 0}) == PhaseName::WaxingCrescent, "büyüyen hilal");
    check(phase_name({300, 0, 0, 0}) == PhaseName::WaningCrescent, "küçülen hilal");
    check(phase_name({359, 0, 0, 0}) == PhaseName::NewMoon, "359 derece yeni aydır");

    // JPL düzeltmesinin iki ucunda ve parça sınırlarında sıçrama olmamalı.
    Location istanbul{41, 29};
    for (int day = 0; day < 48; ++day) {
        double at = unix_time({2026, 1, 1}) + day * 43200.0;
        double before = moon_position(at - 1, istanbul).altitude;
        double middle = moon_position(at, istanbul).altitude;
        double after = moon_position(at + 1, istanbul).altitude;
        check(std::fabs(before + after - 2 * middle) < 1e-5, "süreksizlik gün %d", day);
    }
    // Kutup çevresinde Ay günlerce batmaz veya doğmaz.
    int up = 0, down = 0;
    for (int day = 1; day <= 28; ++day) {
        MoonEvents events = moon_events({2026, 2, day}, {78.22, 15.65}, 3600);
        if (!events.rise && !events.set) ++(events.up_at_start ? up : down);
    }
    check(up > 3 && down > 3, "78° kuzeyde şubatta batmayan %d, doğmayan %d gün", up, down);
}

// Tepe noktasında Ay başucundadır; paralaks orada yok denecek kadar azdır.
void test_overhead() {
    for (double time = unix_time({2024, 1, 1}); time < unix_time({2027, 1, 1}); time += 3.37 * 86400) {
        double altitude = moon_position(time, sublunar_point(time)).altitude;
        check(altitude > 89.99, "%.0f: tepe noktasında Ay %.4f derece", time, altitude);
    }
}

}  // namespace

int main() {
    test_position();
    test_phase();
    test_usno();
    test_consistency();
    test_overhead();
    return report("test_moon");
}
