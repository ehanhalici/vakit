#include "../src/places.hpp"

#include <cmath>
#include <limits>
#include <random>

#include "check.hpp"

using namespace vakit;

namespace {

std::string read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

// Aranan metnin ilk sonucu beklenen yer ve koordinat mı?
void test_search(const Places& places) {
    const struct {
        const char *text, *name, *region, *zone;
        double latitude, longitude;
    } cases[] = {
        {"istanbul", "İstanbul", "İstanbul", "Europe/Istanbul", 41.01, 28.95},
        {"USKUDAR", "Üsküdar", "İstanbul", "Europe/Istanbul", 41.02, 29.02},
        {"kadıköy istanbul", "Kadıköy", "İstanbul", "Europe/Istanbul", 40.98, 29.05},
        {"çankaya", "Çankaya", "Ankara", "Europe/Istanbul", 39.90, 32.86},
        {"ardanuc", "Ardanuç", "Artvin", "Europe/Istanbul", 41.13, 42.06},
        {"londra", "Londra", "England", "Europe/London", 51.51, -0.13},
        {"london", "Londra", "England", "Europe/London", 51.51, -0.13},
        {"mekke", "Mekke", "Mecca Region", "Asia/Riyadh", 21.42, 39.83},
        {"girne", "Girne", "Keryneia", "Asia/Famagusta", 35.34, 33.32},
        {"sao paulo", "Sao Paulo", "São Paulo", "America/Sao_Paulo", -23.55, -46.64},
    };
    for (const auto& c : cases) {
        auto found = places.search(c.text, 5);
        check(!found.empty(), "'%s' bulunamadı", c.text);
        if (found.empty()) continue;
        const Place& place = *found[0];
        std::string got = std::string(place.name) + " / " + std::string(place.region) + " / " + std::string(place.zone);
        check(place.name == c.name && place.region == c.region && place.zone == c.zone &&
                  distance_km(place.location.latitude, place.location.longitude, c.latitude, c.longitude) < 6,
              "'%s' -> %s %.3f %.3f", c.text, got.c_str(), place.location.latitude, place.location.longitude);
    }
    check(places.search("", 5).empty() && places.search("  ", 5).empty(), "boş arama sonuç verdi");
    check(places.search("zzzzqqq", 5).empty(), "olmayan yer bulundu");
    check(places.search("a", 7).size() == 7, "sonuç sınırı");
}

// Türkiye'nin 81 ili ve sınama verisindeki Diyanet yerleri listede olmalı.
void test_coverage(const Places& places) {
    std::map<std::string, int> provinces;
    for (const Place& place : places.all()) {
        if (place.country == "TR") {
            std::string region(place.region);
            ++provinces[region.substr(region.rfind(", ") == std::string::npos ? 0 : region.rfind(", ") + 2)];
        }
        check(!place.name.empty() && !place.zone.empty() && !places.country_name(place.country).empty(),
              "eksik kayıt: %.*s", int(place.name.size()), place.name.data());
    }
    provinces.erase("");
    check(provinces.size() == 81, "%zu il var", provinces.size());
    int far = 0;
    auto rows = read_csv("tests/data/diyanet_places.csv");
    for (const Row& row : rows) {
        const Place* place = places.nearest(number(row, "latitude"), number(row, "longitude"));
        far += distance_km(number(row, "latitude"), number(row, "longitude"), place->location.latitude,
                           place->location.longitude) > 1 || place->zone != row.at("zone");
    }
    check(far == 0, "%zu Diyanet yerinin %d tanesi listede yok veya dilimi farklı", rows.size(), far);
}

// Izgaralı arama, bütün listeyi taramakla aynı sonucu vermeli.
void test_nearest(const Places& places) {
    std::mt19937 random(1448);
    std::uniform_real_distribution<double> sine(-1, 1), longitude(-180, 180);
    std::vector<std::pair<double, double>> points = {{90, 0}, {-90, 0}, {89.9, 170}, {-17, 179.99}, {52, -180}, {0, 180}};
    while (points.size() < 600) points.push_back({std::asin(sine(random)) * 180 / M_PI, longitude(random)});
    parallel_for(points.size(), [&](size_t i) {
        auto [latitude, east] = points[i];
        const char* country = i % 3 == 0 ? "NZ" : "";
        double best = std::numeric_limits<double>::max();
        for (const Place& place : places.all()) {
            if (*country && place.country != country) continue;
            best = std::min(best, distance_km(latitude, east, place.location.latitude, place.location.longitude));
        }
        const Place* found = places.nearest(latitude, east, country);
        check(found && distance_km(latitude, east, found->location.latitude, found->location.longitude) < best + 1e-6,
              "%.2f %.2f %s: en yakın yer yanlış", latitude, east, country);
    });
    check(!places.nearest(0, 0, "QQ"), "olmayan ülkede yer bulundu");
}

void test_world(const Places& places, const World& world) {
    const struct {
        double latitude, longitude;
        const char* code;  // boş: deniz
    } cases[] = {{39.93, 32.86, "TR"}, {35.25, 33.4, "XC"}, {34.7, 33.0, "CY"}, {46.95, 7.45, "CH"},
                 {41.902, 12.435, "VA"}, {-29.6, 28.2, "LS"}, {-28.5, 25, "ZA"}, {42.85, -2.7, "ES"},
                 {35, 18, ""}, {0, -150, ""}, {43, 34, ""}, {-85, 40, "AQ"}, {66, -175, "RU"}};
    for (const auto& c : cases) {
        const World::Country* country = world.country_at(c.latitude, c.longitude);
        std::string code(country ? country->code : "");
        check(code == c.code, "%.2f %.2f: ülke '%s', beklenen '%s'", c.latitude, c.longitude, code.c_str(), c.code);
    }
    // Harita ile yer listesi aynı ülkeyi göstermeli; kıyı ve sınır payı bırakılır.
    std::atomic<int> same = 0, different = 0;
    parallel_for(5000, [&](size_t i) {
        const Place& place = places.all()[i];
        const World::Country* country = world.country_at(place.location.latitude, place.location.longitude);
        if (country) ++(country->code == place.country ? same : different);
    });
    std::printf("  En büyük 5000 şehir: harita ülkesi %d tanesinde aynı, %d tanesinde farklı\n", same.load(), different.load());
    check(same > 4700 && different < 60, "harita ile yer listesi uyuşmuyor");

    // Izgara 18 km'lik ortalama; düz yerlerde yakın, dağda kaba olur.
    check(std::fabs(world.elevation(39.93, 32.86) - 1000) < 200, "Ankara %.0f m", world.elevation(39.93, 32.86));
    check(world.elevation(31.5, 35.5) < -250, "Ölüdeniz %.0f m", world.elevation(31.5, 35.5));
    check(world.elevation(11.3, 142.2) < -7000, "Mariana %.0f m", world.elevation(11.3, 142.2));
    for (double longitude : {-180.0, 0.0, 180.0, 540.0}) {
        for (double latitude : {-90.0, 90.0}) check(std::isfinite(world.elevation(latitude, longitude)), "kenar");
    }
    check(std::fabs(world.elevation(10, -180) - world.elevation(10, 180)) < 1e-9, "tarih çizgisi");
}

}  // namespace

int main() {
    Places places(read_file("data/places.tsv"));
    World world(read_file("data/map.bin"), read_file("data/elevation.bin"));
    std::printf("  %zu yer, %zu sınır halkası\n", places.all().size(), world.rings().size());
    test_search(places);
    test_coverage(places);
    test_nearest(places);
    test_world(places, world);
    return report("test_places");
}
