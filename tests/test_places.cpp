#include "../src/places.hpp"

#include <algorithm>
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
        const Place& place = found[0];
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
    for (size_t i = 0; i < places.size(); ++i) {
        const Place place = places.at(i);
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
        const auto place = places.nearest(number(row, "latitude"), number(row, "longitude"));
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
        for (size_t j = 0; j < places.size(); ++j) {
            const Place place = places.at(j);
            if (*country && place.country != country) continue;
            best = std::min(best, distance_km(latitude, east, place.location.latitude, place.location.longitude));
        }
        const auto found = places.nearest(latitude, east, country);
        check(found && distance_km(latitude, east, found->location.latitude, found->location.longitude) < best + 1e-6,
              "%.2f %.2f %s: en yakın yer yanlış", latitude, east, country);
        check(!places.nearest(latitude, east, country, best * 0.999 - 0.001) && places.nearest(latitude, east, country, best * 1.001 + 0.001),
              "%.2f %.2f %s: uzaklık sınırı", latitude, east, country);
    });
    check(!places.nearest(0, 0, "QQ"), "olmayan ülkede yer bulundu");
}

// Karelerle bulunanlar, bütün listeyi taramakla aynı olmalı; tarih çizgisini ve kutbu aşan kutularda da.
void test_within(const Places& places) {
    parallel_for(400, [&](size_t i) {
        std::uniform_real_distribution<double> latitude(-90, 90), longitude(-540, 540), size(0.01, 25);
        std::mt19937 own(unsigned(i * 7919 + 1));
        const double south = latitude(own), north = south + size(own), west = longitude(own), width = size(own);
        std::vector<int> found, expected;
        places.within(south, north, west, width, 1000000, found);
        for (int j = 0; j < int(places.size()); ++j) {
            const Location l = places.at(j).location;
            const double east = l.longitude - west - 360 * std::floor((l.longitude - west) / 360);
            if (l.latitude >= south && l.latitude <= north && east <= width) expected.push_back(j);
        }
        check(found == expected, "%.2f..%.2f, %.2f + %.2f: %zu yer, beklenen %zu", south, north, west, width, found.size(), expected.size());
        const std::vector<int> all = found;
        places.within(south, north, west, width, 10, found);
        check(found.size() <= 10 && std::includes(all.begin(), all.end(), found.begin(), found.end()) && (all.empty() || found[0] == all[0]),
              "%.2f..%.2f, %.2f + %.2f: en kalabalık yer eksik", south, north, west, width);
    });
    std::vector<int> found;
    places.within(-90, 90, -180, 360, 4000, found);
    check(found.size() == 4000 && found[0] == 0, "bütün dünya: %zu yer", found.size());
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
        const Place place = places.at(i);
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

// Kıyıda ızgaranın ortalamasına deniz dibi karışır; yazılan rakım karadaki yerlerin rakımıyla bağdaşmalı.
void test_land_elevation(const Places& places, const World& world) {
    auto at = [&](double latitude, double longitude) { return land_elevation(world, *places.nearest(latitude, longitude), latitude, longitude); };
    int coast = 0;
    for (double latitude = 35.8; latitude < 42.2; latitude += 0.05) {
        for (double longitude = 25.6; longitude < 45; longitude += 0.05) {
            const World::Country* country = world.country_at(latitude, longitude);
            if (!country || country->code != "TR") continue;
            const Place near = *places.nearest(latitude, longitude);
            const double raw = world.elevation(latitude, longitude), shown = land_elevation(world, near, latitude, longitude);
            coast += raw < 0;
            check(shown >= std::min(0.0, near.location.elevation) && (raw < 0 || shown == raw), "%.2f %.2f: rakım %.0f m, ızgarada %.0f m", latitude, longitude, shown, raw);
        }
    }
    check(coast > 50, "eksi rakımlı kıyı noktası kalmadı: %d", coast);
    check(world.elevation(40.855, 29.249) < -50 && at(40.855, 29.249) == 0, "Pendik kıyısı %.0f m", at(40.855, 29.249));
    check(at(31.55, 35.47) < -200, "Lut Gölü kıyısı %.0f m", at(31.55, 35.47));
}

void test_borders(const World& world, const Borders& borders) {
    using Kind = Borders::Kind;
    // Kıyılar ve göller kapalı halkalar oluşturmalı; açık uç, haritada boydan boya kara çizer.
    std::map<std::pair<float, float>, int> ends;
    for (Kind kind : {Kind::Coast, Kind::Lake}) {
        for (const Borders::Line& line : borders.lines(kind)) {
            World::Point points[Borders::kLongest];
            check(borders.points(line, Borders::kEndsOnly, points) == 2, "çizginin iki ucu yok");
            for (const World::Point& p : {points[0], points[1]}) ++ends[{p.longitude, p.latitude}];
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
            if (line.low().latitude > points[k].latitude ||
                line.high().latitude < points[k].latitude || line.low().longitude > points[k].longitude) continue;
            World::Point part[Borders::kLongest];
            const size_t count = borders.points(line, 0, part);
            for (size_t i = 1; i < count; ++i) {
                const World::Point &a = part[i - 1], &b = part[i];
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
            World::Point part[Borders::kLongest];
            const size_t count = borders.points(line, 0, part);
            for (size_t i = 1; i < count && !crossed; ++i) {
                World::Point a = part[i - 1], b = part[i];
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
        World::Point points[Borders::kLongest], rough[Borders::kLongest];
        const size_t count = borders.points(line, 0, points), few = borders.points(line, Borders::level(limit), rough);
        size_t last = 0;
        for (size_t i = 1, next = 1; i < count && next < few; ++i) {
            if (points[i].longitude != rough[next].longitude || points[i].latitude != rough[next].latitude) continue;
            ++next;
            const World::Point a = points[last], b = points[i];
            double dx = double(b.longitude) - a.longitude, dy = double(b.latitude) - a.latitude;
            for (size_t j = last + 1; j < i; ++j) {
                double x = double(points[j].longitude) - a.longitude, y = double(points[j].latitude) - a.latitude;
                double t = dx || dy ? std::clamp((x * dx + y * dy) / (dx * dx + dy * dy), 0.0, 1.0) : 0;
                worst = std::max(worst, std::hypot(x - t * dx, y - t * dy));
            }
            last = i, ++kept;
        }
        check(points[last].longitude == points[count - 1].longitude && points[last].latitude == points[count - 1].latitude, "sadeleşen çizgi yarıda kaldı");
        all += count;
    }
    // Kutu, noktaların tamı tamına sınırıdır; küçük kalsa görünen çizgi atlanır.
    int outside = 0;
    for (int kind = 0; kind < Borders::kKinds; ++kind) {
        for (const Borders::Line& line : borders.lines(Kind(kind))) {
            World::Point points[Borders::kLongest];
            const size_t count = borders.points(line, 0, points);
            const World::Point low = line.low(), high = line.high();
            for (size_t i = 0; i < count; ++i) {
                outside += points[i].longitude < low.longitude || points[i].longitude > high.longitude || points[i].latitude < low.latitude || points[i].latitude > high.latitude;
            }
        }
    }
    check(outside == 0, "%d nokta kendi kutusunun dışında", outside);
    std::printf("  %.2f derecelik sadeleştirme: noktaların %%%.0f'i kalıyor, en büyük sapma %.4f\n", limit, 100.0 * kept / all, worst);
    check(worst < 2 * limit && kept < all / 3, "sadeleştirme");
}

}  // namespace

int main() {
    const std::string files[] = {read_file("data/places.bin"), read_file("data/map.bin"), read_file("data/elevation.bin"), read_file("data/borders.bin")};
    const Places places(files[0]);
    const World world(files[1], files[2]);
    std::printf("  %zu yer, %zu sınır halkası\n", places.size(), world.rings().size());
    test_search(places);
    test_coverage(places);
    test_nearest(places);
    test_within(places);
    test_world(places, world);
    test_land_elevation(places, world);
    test_borders(world, Borders(files[3]));
    return report("test_places");
}
