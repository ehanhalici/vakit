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

void test_borders(const World& world, const Borders& borders) {
    using Kind = Borders::Kind;
    // Kıyılar ve göller kapalı halkalar oluşturmalı; açık uç, haritada boydan boya kara çizer.
    std::map<std::pair<float, float>, int> ends;
    for (Kind kind : {Kind::Coast, Kind::Lake}) {
        for (const Borders::Line& line : borders.lines(kind)) {
            for (const World::Point& p : {line.points[0], line.points[line.count - 1]}) ++ends[{p.longitude, p.latitude}];
        }
    }
    for (const auto& [point, count] : ends) check(count % 2 == 0, "açık kıyı ucu %.4f %.4f", point.second, point.first);

    // Batıdaki kıyı kesişimlerinin sayısı tekse nokta karadadır; ülke haritasıyla aynı çıkmalı.
    std::mt19937 random(1448);
    std::uniform_real_distribution<float> sine(-0.85f, 0.98f), east(-180, 180);
    std::vector<World::Point> points(3000);
    for (World::Point& p : points) p = {east(random), std::asin(sine(random)) * 180 / float(M_PI)};
    std::atomic<int> different = 0;
    parallel_for(points.size(), [&](size_t k) {
        bool land = false;
        for (const Borders::Line& line : borders.lines(Kind::Coast)) {
            if (line.low.latitude > points[k].latitude ||
                line.high.latitude < points[k].latitude || line.low.longitude > points[k].longitude) continue;
            for (size_t i = 1; i < line.count; ++i) {
                const World::Point &a = line.points[i - 1], &b = line.points[i];
                if ((a.latitude > points[k].latitude) == (b.latitude > points[k].latitude)) continue;
                land ^= points[k].longitude > a.longitude + (b.longitude - a.longitude) *
                                                  (points[k].latitude - a.latitude) / (b.latitude - a.latitude);
            }
        }
        different += land != (world.country_at(points[k].latitude, points[k].longitude) != nullptr);
    });
    std::printf("  Kara ve deniz, %zu noktanın %d tanesinde ülke haritasından farklı\n", points.size(), different.load());
    check(different < 60, "kıyı çizgileri ülke haritasına uymuyor");

    // Bilinen iki yer arasındaki doğru parçasının kestiği sınırlar
    const struct {
        World::Point from, to;
        Kind kind;
        bool crossed;
    } cases[] = {{{32.85f, 39.92f}, {30.52f, 39.77f}, Kind::Province, true},    // Ankara - Eskişehir
                 {{32.85f, 39.92f}, {30.52f, 39.77f}, Kind::Country, false},
                 {{32.86f, 39.90f}, {32.80f, 39.79f}, Kind::District, true},    // Çankaya - Gölbaşı
                 {{32.86f, 39.90f}, {32.80f, 39.79f}, Kind::Province, false},
                 {{26.56f, 41.68f}, {25.87f, 40.85f}, Kind::Country, true},     // Edirne - Dedeağaç
                 {{33.36f, 35.25f}, {33.36f, 35.10f}, Kind::Country, true},     // Lefkoşa'nın kuzeyi ve güneyi
                 {{2.35f, 48.85f}, {4.83f, 45.76f}, Kind::Province, true},      // Paris - Lyon
                 {{-118.2f, 34.05f}, {-115.1f, 36.2f}, Kind::Province, true},   // Los Angeles - Las Vegas
                 {{139.7f, 35.7f}, {138.6f, 35.66f}, Kind::Province, true}};    // Tokyo - Kofu
    for (const auto& c : cases) {
        auto side = [](World::Point a, World::Point b, World::Point p) {
            return (double(b.longitude) - a.longitude) * (double(p.latitude) - a.latitude) >
                   (double(b.latitude) - a.latitude) * (double(p.longitude) - a.longitude);
        };
        bool crossed = false;
        for (const Borders::Line& line : borders.lines(c.kind)) {
            for (size_t i = 1; i < line.count && !crossed; ++i) {
                World::Point a = line.points[i - 1], b = line.points[i];
                crossed = side(c.from, c.to, a) != side(c.from, c.to, b) && side(a, b, c.from) != side(a, b, c.to);
            }
        }
        check(crossed == c.crossed, "%.2f %.2f - %.2f %.2f: tür %d sınırı %s", c.from.latitude, c.from.longitude,
              c.to.latitude, c.to.longitude, int(c.kind), crossed ? "var" : "yok");
    }

    // Sadeleştirilmiş çizgi, atılan noktalardan söz verilenden çok uzaklaşmamalı.
    const float limit = 0.02f;
    double worst = 0;
    size_t kept = 0, all = 0;
    for (const Borders::Line& line : borders.lines(Kind::Province)) {
        size_t last = 0;
        for (size_t i = 1; i < line.count; ++i) {
            if (line.detail[i] < limit) continue;
            const World::Point a = line.points[last], b = line.points[i];
            double dx = double(b.longitude) - a.longitude, dy = double(b.latitude) - a.latitude;
            for (size_t j = last + 1; j < i; ++j) {
                double x = double(line.points[j].longitude) - a.longitude, y = double(line.points[j].latitude) - a.latitude;
                double t = dx || dy ? std::clamp((x * dx + y * dy) / (dx * dx + dy * dy), 0.0, 1.0) : 0;
                worst = std::max(worst, std::hypot(x - t * dx, y - t * dy));
            }
            last = i, ++kept;
        }
        all += line.count;
    }
    // Uçlar atlanırsa parçalar birleşmez; kıyıda bu, boydan boya yanlış boyanan satır demektir.
    int loose = 0;
    for (int kind = 0; kind < Borders::kKinds; ++kind) {
        for (const Borders::Line& line : borders.lines(Kind(kind))) loose += line.detail[0] < 360 || line.detail[line.count - 1] < 360;
    }
    check(loose == 0, "%d parçanın ucu atlanabiliyor", loose);
    std::printf("  %.2f derecelik sadeleştirme: noktaların %%%.0f'i kalıyor, en büyük sapma %.4f\n", limit, 100.0 * kept / all, worst);
    check(worst < 2 * limit && kept < all / 3, "sadeleştirme");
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
    test_borders(world, Borders(read_file("data/borders.bin")));
    return report("test_places");
}
