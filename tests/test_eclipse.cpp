// Tutulmalar: 1901-2099 arasındakilerin tamamı NASA'nın kataloğuyla, bir yerden görünüşleri ABD Deniz
// Gözlemevi'yle karşılaştırılır (tools/fetch_eclipses.py).
#include "../src/eclipse.hpp"

#include <cmath>
#include <mutex>
#include <random>

#include "../src/internal.hpp"
#include "../src/moon.hpp"
#include "check.hpp"

using namespace vakit;

namespace {

constexpr double kDay = 86400;

// "2027-08-02 10:07:50" veya "2003-05-31 02:35"
double time_of(const std::string& text) {
    const Date date{std::stoi(text.substr(0, 4)), std::stoi(text.substr(5, 2)), std::stoi(text.substr(8, 2))};
    const std::vector<std::string> clock = split(text.substr(11), ':');
    return unix_time(date) + std::stod(clock[0]) * 3600 + std::stod(clock[1]) * 60 + (clock.size() > 2 ? std::stod(clock[2]) : 0);
}

double utc_of(double tt) {
    double time = tt;
    for (int i = 0; i < 3; ++i) {
        const internal::Jd utc = internal::to_jd(time), there = internal::utc_to_tt(utc);
        time = tt - ((there.day - utc.day) + (there.fraction - utc.fraction)) * kDay;
    }
    return time;
}

struct Worst {
    std::mutex mutex;
    double value = 0;
    void add(double next) {
        const std::lock_guard<std::mutex> lock(mutex);
        value = std::max(value, std::fabs(next));
    }
};

void test_catalogue() {
    const std::vector<Row> rows = read_csv("tests/data/nasa_eclipses.csv");
    Worst greatest[2], partial, total;
    const double first = unix_time({1960, 1, 1}), last = unix_time({2060, 1, 1});  // her günü de aranan yıllar
    std::atomic<int> expected{0};
    parallel_for(rows.size(), [&](size_t i) {
        const Row& row = rows[i];
        const bool solar = row.at("kind") == "solar";
        const char *const name = row.at("tt").c_str(), type = row.at("type")[0];
        const double time = utc_of(time_of(row.at("tt")));
        const Location place = solar ? Location{number(row, "latitude"), number(row, "longitude")} : sublunar_point(time);
        const auto found = find_eclipse(time - kDay / 2, time + kDay / 2, place);
        if (type == 'N') return check(!found, "%s: yarı gölge tutulması sayıldı", name);
        expected += time >= first && time < last;
        if (!found || found->solar != solar) return check(false, "%s: tutulma bulunamadı", name);
        greatest[solar].add(found->greatest - time);
        check(std::fabs(found->greatest - time) < 8, "%s: en büyük an %.0f sn ötede", name, found->greatest - time);
        check(found->start < found->greatest && found->greatest < found->end, "%s: sırası bozuk", name);
        if (solar) {
            // Kataloğun yeri tam dereceye yuvarlıdır; dar kuşağın dışına düşebilir.
            if (type != 'P') check(found->visible && found->covered > std::min(1.0, std::pow(number(row, "magnitude"), 2)) - 0.08, "%s: yerinde yalnız %.2f örtülü", name, found->covered);
            return;
        }
        check(found->visible && !found->rises && !found->sets, "%s: tam altından görünmüyor", name);
        check(found->full() == (type == 'T'), "%s: tam tutulma olup olmadığı yanlış", name);
        const double lasts = (found->to - found->from) / 60 - number(row, "partial");
        partial.add(lasts);
        check(std::fabs(lasts) < 1.5, "%s: %.1f dakika farklı sürüyor", name, lasts);
        if (type != 'T') return;
        const double full = (found->full_to - found->full_from) / 60 - number(row, "total");
        total.add(full);
        check(std::fabs(full) < 3, "%s: tam tutulma %.1f dakika farklı sürüyor", name, full);
        check(found->covered == 1, "%s: tam tutulmada %.3f örtülü", name, found->covered);
    });
    // Başka hiçbir gün tutulma bulunmamalı.
    std::atomic<int> count{0};
    parallel_for(size_t((last - first) / kDay), [&](size_t i) {
        const double midnight = first + double(i) * kDay;
        const auto found = find_eclipse(midnight, midnight + kDay, {0, 0});
        if (!found) return;
        check(found->start < midnight + kDay && found->end > midnight, "tutulma günün dışında");
        count += found->greatest >= midnight && found->greatest < midnight + kDay;
    });
    check(count == expected, "%d tutulma bulundu, katalogda %d var", count.load(), expected.load());
    std::printf("  NASA, %zu tutulma: en büyük an en çok %.1f sn (Güneş) ve %.1f sn (Ay); Ay tutulmasının süresi %.1f dk, tam tutulma %.1f dk farklı\n",
                rows.size(), greatest[1].value, greatest[0].value, partial.value, total.value);
}

void test_places() {
    const std::vector<Row> rows = read_csv("tests/data/usno_eclipses.csv");
    Worst seconds, horizon, area;
    int annular = 0;
    for (const Row& row : rows) {
        const Location place{number(row, "latitude"), number(row, "longitude"), number(row, "elevation")};
        const char* const name = row.at("date").c_str();
        const double noon = unix_time({std::stoi(row.at("date").substr(0, 4)), std::stoi(row.at("date").substr(5, 2)), std::stoi(row.at("date").substr(8, 2))}) + kDay / 2;
        const auto found = find_eclipse(noon - kDay * 0.6, noon + kDay * 0.6, place);
        if (!found || !found->solar || !found->visible) {
            check(false, "%s %.1f %.1f: görünmüyor", name, place.latitude, place.longitude);
            continue;
        }
        auto compare = [&](const char* key, double time) {
            if (row.at(key).empty()) return;
            seconds.add(time - time_of(row.at(key)));
            check(std::fabs(time - time_of(row.at(key))) < 5, "%s %.1f %.1f: %s %.1f sn farklı", name, place.latitude, place.longitude, key, time - time_of(row.at(key)));
        };
        const bool rises = row.at("begin").empty(), sets = row.at("end").empty();
        check(found->rises == rises && found->sets == sets, "%s %.1f %.1f: doğuşu veya batışı yanlış", name, place.latitude, place.longitude);
        if (!rises) compare("begin", found->from);
        else horizon.add(found->from - time_of(row.at("rise"))), check(std::fabs(found->from - time_of(row.at("rise"))) < 90, "%s: doğuş farklı", name);  // dakikaya yuvarlı
        if (!sets) compare("end", found->to);
        else horizon.add(found->to - time_of(row.at("set"))), check(std::fabs(found->to - time_of(row.at("set"))) < 90, "%s: batış farklı", name);
        if (!row.at("maximum").empty()) {
            compare("maximum", found->peak);
            const double percent = found->covered * 100 - number(row, "obscuration");
            area.add(percent);
            check(std::fabs(percent) < 0.3, "%s %.1f %.1f: örtülen alan %.2f farklı", name, place.latitude, place.longitude, percent);
        }
        const bool ring = row.at("other").find("Annularity") != std::string::npos;
        annular += ring;
        check(found->full() == ring && (!ring || found->annular), "%s: halkalı olup olmadığı yanlış", name);
    }
    check(rows.size() > 40 && annular > 0, "karşılaştırılacak veri az");
    std::printf("  USNO, %zu yer: anlar en çok %.1f sn, doğuş ve batış %.0f sn, örtülen alan %%%.2f farklı\n", rows.size(), seconds.value, horizon.value, area.value);
}

// Haritadaki gölge, aynı noktadan bakınca görünenle; görünen, Güneş ile Ay'ın gökteki konumlarıyla aynı olmalı.
void test_shadow() {
    std::mt19937 random(7);
    const int width = 720, height = 360;
    Worst worst;
    for (const double time : {unix_time({2027, 8, 2}) + 36400, unix_time({2027, 8, 2}) + 30600, unix_time({2028, 1, 26}) + 54480, unix_time({2025, 3, 29}) + 38880}) {
        const std::vector<unsigned char> shadow = eclipse_shadow(time, width, height);
        int dark = 0;
        for (int i = 0; i < 20000; ++i) {
            const int x = int(random() % width), y = int(random() % height);
            const Location place{90 - (y + 0.5) * 180 / height, (x + 0.5) * 360 / width - 180};
            const SunPosition sun = sun_position(time, place);
            const int seen = shadow[size_t(y) * width + x];
            if (sun.altitude < kStandardHorizon) {
                check(seen == 0, "gecede gölge var");
                continue;
            }
            const EclipseView view = eclipse_view(true, time, place);
            if (sun.altitude > 2) worst.add(view.covered - seen / 255.0), check(std::fabs(view.covered - seen / 255.0) < 0.01, "%.1f %.1f: haritada %.3f, gökte %.3f", place.latitude, place.longitude, seen / 255.0, view.covered);
            if (view.covered == 0 || sun.altitude > 70) continue;  // başucuna yakın, yön küçük açıyla bulunamaz
            ++dark;
            const MoonPosition moon = moon_position(time, place);
            const double radius = std::asin(695700 / (sun_ephemeris(time).distance_au * 149597870.7)) * 180 / M_PI;
            const double right = std::remainder(moon.azimuth - sun.azimuth, 360) * std::cos((moon.altitude + sun.altitude) / 2 * M_PI / 180) / radius, up = (moon.altitude - sun.altitude) / radius;
            check(std::hypot(view.x - right, view.y - up) < 0.03, "%.1f %.1f: Ay %.2f %.2f yerine %.2f %.2f", place.latitude, place.longitude, right, up, view.x, view.y);
        }
        check(dark > 200, "gölgeye yalnız %d nokta düştü", dark);
    }
    std::printf("  Haritadaki gölge, gökte görünenden en çok %%%.2f farklı\n", worst.value * 100);
}

}  // namespace

int main() {
    test_catalogue();
    test_places();
    test_shadow();
    return report("test_eclipse");
}
