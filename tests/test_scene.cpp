// Görünen sahne ile sonradan gelen ayrıntıları. Yer, gün ve yöntem hızla değişirken bir yerin ayrıntısı
// başkasınınkiyle görünmemeli, beklenen her sonuç gelmeli, hesap kendini durmadan yinelememeli.
// `make analyze` bunu ThreadSanitizer ile de çalıştırır.
#include "../ui/scene.hpp"

#include <chrono>
#include <random>
#include <thread>
#include <tuple>

#include "check.hpp"

using namespace vakit;

namespace {

std::string zones;

struct Place {
    const char *name, *country, *zone;
    double latitude, longitude, elevation;
};
const Place kPlaces[] = {{"İstanbul", "TR", "Europe/Istanbul", 41.01, 28.98, 40},   {"New York", "US", "America/New_York", 40.71, -74.01, 10},
                         {"Oslo", "NO", "Europe/Oslo", 59.91, 10.75, 23},           {"Tromsö", "NO", "Europe/Oslo", 69.65, 18.96, 0},
                         {"Apia", "WS", "Pacific/Apia", -13.83, -171.77, 2},        {"Kuzey kutbu", "", "Etc/GMT", 89.5, 0, 0}};

Spot spot_of(const Place& place) {
    Spot spot;
    spot.location = {place.latitude, place.longitude, place.elevation};
    spot.name = place.name, spot.country = place.country, spot.zone = place.zone;
    return spot;
}

bool same(const SunEvent& a, const SunEvent& b) { return a.status == b.status && (a.status != EventStatus::Occurs || a.time == b.time); }
bool same(const Details& a, const Details& b) {
    const SolarPrayerTimes &x = a.solar, &y = b.solar;
    return same(x.imsak, y.imsak) && same(x.gunes, y.gunes) && x.ogle == y.ogle && same(x.ikindi, y.ikindi) && same(x.aksam, y.aksam) &&
           same(x.yatsi, y.yatsi) && a.moon.rises == b.moon.rises && a.moon.sets == b.moon.sets && a.moon.transit == b.moon.transit;
}

bool same(const std::optional<PrayerTimes>& a, const std::optional<PrayerTimes>& b) {
    if (!a || !b) return !a && !b;
    return a->israk == b->israk && a->istiva == b->istiva && a->isfirar == b->isfirar &&
           std::all_of(std::begin(kPrayerTimes), std::end(kPrayerTimes), [&](auto time) { return (*a).*time == (*b).*time; });
}

bool same(const std::optional<Eclipse>& a, const std::optional<Eclipse>& b) {
    if (!a || !b) return !a && !b;
    return a->solar == b->solar && a->start == b->start && a->end == b->end && a->visible == b->visible && a->from == b->from && a->to == b->to && a->covered == b->covered;
}

// Görünen yer, yöntem ve gün için olması gereken; işçisiz ve önbelleksiz, bir kez hesaplanır.
const Scene& expected(const Scene& shown) {
    thread_local std::map<std::tuple<std::string, int, double>, Scene> known;
    const auto key = std::make_tuple(shown.spot.name, int(shown.method.asr), unix_time(shown.day.date));
    if (const auto found = known.find(key); found != known.end()) return found->second;
    SceneCalculator calculator;
    Scene scene = calculator.scene({shown.spot, shown.zone, shown.method, shown.time, true});
    scene.details = calculator.details(scene);
    return known[key] = std::move(scene);
}

void verify(const Stage& stage) {
    const Scene& scene = stage.shown;
    const Date date = utc_date(std::floor(scene.time) + scene.zone.offset(scene.time)), &day = scene.day.date;
    check(date.year == day.year && date.month == day.month && date.day == day.day, "%s: görünen an, görünen günde değil", scene.spot.name.c_str());
    const Day& right = expected(scene).day;
    check(scene.day.offset == right.offset && same(scene.day.diyanet, right.diyanet) && same(scene.day.yesterday, right.yesterday) && same(scene.day.tomorrow, right.tomorrow),
          "%s %d-%d-%d: vakitler başka bir yerin, yöntemin veya günün", scene.spot.name.c_str(), day.year, day.month, day.day);
    const auto& eclipse = scene.day.eclipse;
    check(same(eclipse, right.eclipse), "%s %d-%d-%d: tutulma başka bir yerin veya günün", scene.spot.name.c_str(), day.year, day.month, day.day);
    check(scene.now.eclipse.has_value() == (eclipse && scene.time >= eclipse->start && scene.time < eclipse->end), "tutulma, sürmediği anda görünüyor veya sürerken görünmüyor");
    const Details* details = stage.details();
    if (!details) return;
    check(same(*details, *expected(scene).details), "%s %d-%d-%d: ayrıntılar başka bir yerin veya günün", scene.spot.name.c_str(), day.year, day.month, day.day);
    const Phases& p = details->phases;
    check(p.last_new_moon <= scene.time + 1 && *std::min_element(p.next, p.next + 4) >= scene.time - 1, "evreler seçilen anı sarmıyor");
}

// Kullanıcı durunca her şey gelmeli ve arka plan boş kalmalı.
void settle(Stage& stage, Worker& worker, double clock) {
    const auto start = std::chrono::steady_clock::now();
    while (stage.update(worker, clock, 3), stage.calculating() || stage.detailing() || !stage.details()) {
        verify(stage);
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(60)) return check(false, "%s: ayrıntılar hiç gelmedi", stage.shown.spot.name.c_str());
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    verify(stage);
    const Scene &shown = stage.shown, wanted_scene{stage.wanted.spot, {}, stage.wanted.method, stage.wanted.time, {}, {}, {}};
    check(shown.spot.name == wanted_scene.spot.name && shown.method == wanted_scene.method && shown.time == wanted_scene.time, "görünen, istenen değil");
    for (int i = 0; i < 20; ++i) stage.update(worker, clock, 3), check(!stage.calculating() && !stage.detailing(), "iş bitti ama hesap yineleniyor");
}

void test_random(unsigned seed, Date first) {
    std::mt19937 random(seed);
    auto pick = [&](int count) { return int(random() % unsigned(count)); };
    Worker worker;
    Stage stage;
    double clock = unix_time(first) + pick(86400);
    auto choose = [&](const Place& place) { stage.wanted.spot = spot_of(place), stage.wanted.zone = TimeZone(zones, place.zone), stage.wanted.changed = true; };
    choose(kPlaces[0]);
    stage.open(clock);
    check(!stage.details(), "ayrıntılar ilk kareyi bekletti");
    for (int step = 0; step < 120; ++step) {
        switch (pick(8)) {
            case 0: case 1: choose(kPlaces[pick(int(std::size(kPlaces)))]); break;
            case 2: stage.wanted.method.asr = pick(2) ? Asr::Sani : Asr::Evvel, stage.wanted.changed = true; break;
            case 3: case 4: stage.wanted.time += (pick(3) - 1) * kDay, stage.live = false; break;
            case 5: stage.wanted.time += pick(7200) - 3600, stage.live = false; break;
            case 6: stage.live = true; break;
            case 7: clock += pick(40000); break;  // gece yarısı da geçilir
        }
        // Sonuçlar, işin her anına denk gelsin.
        for (int frame = pick(6); frame >= 0; --frame) {
            stage.update(worker, clock += 0.016, 3);
            verify(stage);
            std::this_thread::sleep_for(std::chrono::microseconds(pick(12000)));
        }
        if (step % 40 == 39) settle(stage, worker, clock);
    }
    stage.live = pick(2);
    if (pick(2)) stage.forget();  // kapanırken iş sürüyor olabilir
}

// Evrenin tam anında ve hemen yanında aralık yine o anı sarmalı.
void test_phases() {
    SceneCalculator calculator;
    Scene scene{spot_of(kPlaces[0]), TimeZone(zones, kPlaces[0].zone), {}, 0, {}, {}, {}};
    double time = unix_time({2026, 1, 1});
    for (int i = 0; i < 6; ++i) {
        for (double shift : {-1e-3, -1e-6, 0.0, 1e-6, 1e-3, 1.0}) {
            scene.time = time + shift, scene.day.date = utc_date(scene.time), scene.day.offset = 10800;
            const Phases p = SceneCalculator().details(scene).phases;
            check(p.from <= scene.time && scene.time < p.to, "evrenin anında aralık boş");
        }
        const Phases p = calculator.details(scene).phases;
        time = *std::min_element(p.next, p.next + 4);
        check(time > scene.time - 1 && time < scene.time + 9 * kDay, "sonraki evre bir haftadan uzakta");
    }
}

// Saatin değiştiği gün 24 saat değildir. Gün çubuğunun iki ucu yine o günün içinde kalmalı.
void test_clock_change() {
    int changed = 0;
    for (const char* name : {"Europe/Berlin", "Europe/London", "America/New_York", "America/Santiago", "America/Havana", "Africa/Cairo", "Asia/Beirut", "Australia/Sydney", "Europe/Istanbul"}) {
        SceneCalculator calculator;
        Wanted wanted{spot_of({name, "", name, 45, 0, 0}), TimeZone(zones, name), {}, 0, true};
        for (double midnight = unix_time({2027, 1, 1}); midnight < unix_time({2028, 1, 1}); midnight += kDay) {
            const double start = wanted.zone.from_local(midnight), end = wanted.zone.from_local(midnight + kDay);
            if (end - start == kDay) continue;
            ++changed;
            wanted.time = wanted.zone.from_local(midnight + kDay / 2);
            const Day day = calculator.scene(wanted).day;
            wanted.changed = false;
            auto midnight_of = [&](double time) { return std::floor((time + wanted.zone.offset(time)) / kDay) * kDay; };
            check(day.start == start && day.end == end, "%s: günün uçları yanlış", name);
            check(midnight_of(day.start) == midnight && midnight_of(day.end - 60) == midnight && midnight_of(day.start - 1) < midnight && midnight_of(day.end) > midnight,
                  "%s, %d. gün: çubuğun ucu başka güne düşüyor", name, int((midnight - unix_time({2027, 1, 1})) / kDay));
        }
    }
    check(changed >= 12, "saatin değiştiği yalnız %d gün bulundu", changed);  // ülkeler kuralını değiştirebilir
}

}  // namespace

int main() {
    std::ifstream file("data/zones.tsv", std::ios::binary);
    std::stringstream content;
    content << file.rdbuf();
    zones = content.str();
    test_phases();
    test_clock_change();
    // Aynı anda birkaç uygulama gibi: motorun ortak önbellekleri de sınanır.
    std::vector<std::thread> users;
    // Yaz saatine geçiş, Güneş tutulması ve Ay tutulması yakınken.
    const Date days[] = {{2026, 3, 28}, {2027, 8, 2}, {2026, 3, 28}, {2028, 12, 31}};
    for (unsigned i = 0; i < 4; ++i) users.emplace_back(test_random, i + 1, days[i]);
    for (std::thread& user : users) user.join();
    return report("test_scene");
}
