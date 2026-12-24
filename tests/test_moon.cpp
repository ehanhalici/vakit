#include "../src/moon.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

#include "../src/internal.hpp"
#include "check.hpp"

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
        const double jd = number(row, "jd_tt");
        double time = (jd - internal::kUnixEpochJd) * 86400;
        for (int i = 0; i < 3; ++i) {  // TT'si jd olan an
            auto tt = internal::utc_to_tt(internal::to_jd(time));
            time -= ((tt.day - jd) + tt.fraction) * 86400;
        }
        auto phase = moon_phase(time);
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
        double start = unix_time(date) - offset;
        MoonEvents events = moon_events(start, start + 86400, location_of(row));
        auto first = [](const std::vector<double>& times) {
            return times.empty() ? std::nullopt : std::optional<double>(times.front());
        };
        const std::pair<const char*, std::optional<double>> expected[] = {
            {"rise", first(events.rises)}, {"transit", events.transit}, {"set", first(events.sets)}};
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
        double start = unix_time({2026, 2, day}) - 3600;
        MoonEvents events = moon_events(start, start + 86400, {78.22, 15.65});
        if (events.rises.empty() && events.sets.empty()) ++(events.up_at_start ? up : down);
    }
    check(up > 3 && down > 3, "78° kuzeyde şubatta batmayan %d, doğmayan %d gün", up, down);
}

// Yüksek enlemde bir günde iki doğuş veya iki batış. Saatler USNO'dan, 72 güney, 0 doğu (UTC).
void test_two_events() {
    const struct {
        Date date;
        std::vector<double> rises, sets;  // günün dakikası
    } days[] = {{{2026, 1, 6}, {50, 1421}, {289}},
                {{2026, 12, 3}, {30, 1435}, {916}},
                {{2026, 12, 16}, {635}, {24, 1432}},
                {{2026, 12, 28}, {3, 1404}, {495}}};
    for (const auto& day : days) {
        const double start = unix_time(day.date);
        MoonEvents events = moon_events(start, start + 86400, {-72, 0});
        auto same = [&](const std::vector<double>& ours, const std::vector<double>& expected) {
            if (ours.size() != expected.size()) return false;
            for (std::size_t i = 0; i < ours.size(); ++i) {
                if (std::fabs(ours[i] - start - expected[i] * 60) > 32) return false;
            }
            return true;
        };
        check(same(events.rises, day.rises) && same(events.sets, day.sets),
              "%d-%02d-%02d: iki doğuş veya batış", day.date.year, day.date.month, day.date.day);
    }

    // Ay'ın birkaç dakika görünüp battığı günler: bütün günün 20 sn'lik taramasıyla aynı sonuç.
    int short_visits = 0;
    std::mutex mutex;
    parallel_for(120, [&](std::size_t i) {
        const double start = unix_time({2026, 1, 1}) + double(i) * 86400;
        // O gün meridyende üst kenarı ufku ancak 0,005 derece aşan enlem.
        auto top = [&](double latitude) {
            MoonEvents events = moon_events(start, start + 86400, {latitude, 0});
            if (!events.transit) return std::nan("");
            MoonPosition moon = moon_position(*events.transit, {latitude, 0});
            return moon.altitude + moon.semidiameter + 34.0 / 60;
        };
        double low = 45, high = 89;
        if (!(top(low) > 0) || !(top(high) < 0)) return;
        for (int k = 0; k < 24; ++k) (top((low + high) / 2) > 0.005 ? low : high) = (low + high) / 2;
        const Location location{low, 0};
        MoonEvents events = moon_events(start, start + 86400, location);
        std::size_t rises = 0, sets = 0;
        bool up = events.up_at_start;
        for (double time = start + 20; time <= start + 86400; time += 20) {
            MoonPosition moon = moon_position(time, location);
            bool now = moon.altitude + moon.semidiameter + 34.0 / 60 > 0;
            rises += now && !up, sets += up && !now, up = now;
        }
        check(events.rises.size() == rises && events.sets.size() == sets,
              "gün %zu enlem %.3f: kısa görünme %zu/%zu, tarama %zu/%zu", i, low, events.rises.size(),
              events.sets.size(), rises, sets);
        std::lock_guard<std::mutex> lock(mutex);
        short_visits += rises > 0;
    });
    check(short_visits > 20, "kısa görünme az sınandı: %d", short_visits);
}

// Tepe noktasında Ay başucundadır.
void test_overhead() {
    for (double time = unix_time({2024, 1, 1}); time < unix_time({2027, 1, 1}); time += 3.37 * 86400) {
        double altitude = moon_position(time, sublunar_point(time)).altitude;
        check(altitude > 89.999, "%.0f: tepe noktasında Ay %.4f derece", time, altitude);
    }
}

}  // namespace

int main() {
    test_position();
    test_phase();
    test_usno();
    test_consistency();
    test_two_events();
    test_overhead();
    return report("test_moon");
}
