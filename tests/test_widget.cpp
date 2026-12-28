// Widget'ın gösterdikleri: süren ve sıradaki vakit, geri sayımın hedefi, bir sonraki yenileme.
#include "../src/widget.hpp"

#include <array>
#include <cmath>
#include <cstdio>

#include "check.hpp"

using namespace vakit;

namespace {

double at(Date date, int hour, int minute, double offset) { return unix_time(date) + hour * 3600 + minute * 60 - offset; }

void test_day(const std::string& zones) {
    const SavedPlace place{"Gümüşkent (17 km)", "TR", "Europe/Istanbul", {38.72868, 34.38236, 1068}};
    const TimeZone zone(zones, place.zone);
    const Date date{2026, 12, 26};
    const struct {
        int hour, minute;
        int current, next;
        const char *hijri, *weekday, *kerahat;
        bool in_kerahat;
        int refresh_hour, refresh_minute;
    } cases[] = {
        {0, 0, 5, 0, "17 Recep 1448", "Cumartesi", "", false, 6, 23},
        {6, 23, 0, 1, "17 Recep 1448", "Cumartesi", "07:52 – 08:34", false, 7, 52},
        {8, 0, 1, 2, "17 Recep 1448", "Cumartesi", "07:52 – 08:34", true, 8, 34},
        {10, 0, 1, 2, "17 Recep 1448", "Cumartesi", "12:38 – 12:48", false, 12, 38},
        {14, 20, 2, 3, "17 Recep 1448", "Cumartesi", "16:51 – 17:34", false, 15, 13},
        {17, 0, 3, 4, "17 Recep 1448", "Cumartesi", "16:51 – 17:34", true, 17, 34},
        {17, 34, 4, 5, "18 Recep 1448", "Pazar", "", false, 18, 57},
        {22, 0, 5, 0, "18 Recep 1448", "Pazar", "", false, 24, 0},
    };
    for (const auto& c : cases) {
        const double time = at(date, c.hour, c.minute, 10800);
        const WidgetState s = widget_state(place, zone, time);
        const char* const when = "%02d:%02d";
        char name[16];
        std::snprintf(name, sizeof name, when, c.hour, c.minute);
        check(s.current == c.current && s.next == c.next, "%s: vakit %d, sıradaki %d", name, s.current, s.next);
        check(s.hijri == c.hijri && s.weekday == c.weekday, "%s: %s %s", name, s.hijri.c_str(), s.weekday.c_str());
        check(s.kerahat == c.kerahat && s.in_kerahat == c.in_kerahat, "%s: kerahat %s", name, s.kerahat.c_str());
        check(std::fabs(s.refresh - at(date, c.refresh_hour, c.refresh_minute, 10800)) < 60, "%s: yenileme %.0f dk", name,
              (s.refresh - at(date, 0, 0, 10800)) / 60);
        check(s.next_time > time && s.clocks[3] == "15:13", "%s: sıradaki vakit geçmişte veya ikindi %s", name, s.clocks[3].c_str());
    }
    SavedPlace hanafi = place;
    hanafi.method.asr = Asr::Sani;
    const WidgetState s = widget_state(hanafi, zone, at(date, 10, 0, 10800));
    check(s.clocks[3] == "15:51", "Hanefi seçilince ikindi %s", s.clocks[3].c_str());
}

// Yüksek enlemde gecenin iki ucu başka günlere taşar.
void test_midnight(const std::string& zones) {
    const Method middle{Asr::Sani, HighLatitude::Middle};
    // Yarının imsakı 23:40'ta girer.
    const SavedPlace kazan{"Kazan", "RU", "Europe/Moscow", {55.79, 49.12, 0}, middle};
    WidgetState s = widget_state(kazan, TimeZone(zones, kazan.zone), at({2027, 5, 6}, 23, 50, 10800));
    check(s.current == 0 && s.next == 1 && s.clocks[0] == "23:40" && s.clocks[1] == s.next_clock, "Kazan 23:50: vakit %d, sıradaki %d, imsak %s", s.current, s.next, s.clocks[0].c_str());
    s = widget_state(kazan, TimeZone(zones, kazan.zone), at({2027, 5, 6}, 23, 0, 10800));
    check(s.current == 5 && s.next == 0 && s.next_clock == "23:40" && std::fabs(s.refresh - s.next_time) < 1, "Kazan 23:00: imsakta yenilenmeli");
    // Dünün akşamı 00:38'de girer; o ana dek ikindinin kerahatidir.
    const SavedPlace nome{"Nome", "US", "America/Nome", {64.5, -165.4, 0}, kUsualMethod};
    s = widget_state(nome, TimeZone(zones, nome.zone), at({2027, 6, 20}, 0, 10, -8 * 3600));
    check(s.current == 3 && s.next == 4 && s.in_kerahat && s.kerahat.find("– 00:38") != std::string::npos, "Nome 00:10: vakit %d, sıradaki %d, kerahat %s", s.current, s.next, s.kerahat.c_str());
}

bool same(const WidgetState& a, const WidgetState& b) {
    const auto equal = [](double x, double y) { return x == y || (std::isnan(x) && std::isnan(y)); };
    for (std::size_t i = 0; i < a.times.size(); ++i) if (!equal(a.times[i], b.times[i])) return false;
    for (std::size_t i = 0; i < a.kerahats.size(); ++i) {
        if (!equal(a.kerahats[i].from, b.kerahats[i].from) || !equal(a.kerahats[i].to, b.kerahats[i].to)) return false;
    }
    return a.hijri == b.hijri && a.weekday == b.weekday && a.kerahat == b.kerahat && a.in_kerahat == b.in_kerahat && a.clocks == b.clocks &&
           a.current == b.current && a.next == b.next && a.next_clock == b.next_clock && equal(a.next_time, b.next_time) &&
           a.day_start == b.day_start && a.day_end == b.day_end && a.refresh == b.refresh;
}

// Bütün yıl, her enlemde: yenileme hep ileridedir, günde birkaç kez olur ve arada hiçbir şey değişmez.
void test_refresh(const std::string& zones) {
    const struct { double latitude, longitude; const char *country, *zone; Method method = kUsualMethod; } places[] = {
        {41.01, 28.95, "TR", "Europe/Istanbul"}, {52.52, 13.4, "DE", "Europe/Berlin"}, {59.9, 30.3, "RU", "Europe/Moscow"},
        {69.65, 18.96, "NO", "Europe/Oslo"},     {85, 0, "", "Etc/GMT+0"},             {-33.87, 151.2, "AU", "Australia/Sydney"},
        {21.4, 39.8, "SA", "Asia/Riyadh"},       {40.7, -74, "US", "America/New_York"},
        {64.5, -165.4, "US", "America/Nome"},    {64.18, -51.7, "GL", "America/Nuuk"}, {55.79, 49.12, "RU", "Europe/Moscow", {Asr::Sani, HighLatitude::Middle}}};
    std::array<int, 12> istanbul{};
    parallel_for(std::size(places) * 12, [&](size_t i) {
        const auto& p = places[i / 12];
        const SavedPlace place{"", p.country, p.zone, {p.latitude, p.longitude, 0}, p.method};
        const TimeZone zone(zones, p.zone);
        const double start = unix_time({2026, int(i % 12) + 1, 9}), end = start + 2 * 86400;
        int count = 0;
        const auto ahead = widget_states(place, zone, start, end);  // saatin bir kerede aldığı
        for (double time = start; time < end;) {
            const WidgetState s = widget_state(place, zone, time);
            const bool given = std::size_t(count) < ahead.size() && ahead[std::size_t(count)].from == time;
            check(given && same(ahead[std::size_t(count)].state, s), "%g ay %zu: toplu hesap farklı", p.latitude, i % 12 + 1);
            check(s.refresh > time, "%g ay %zu: yenileme ilerlemiyor", p.latitude, i % 12 + 1);
            if (!(s.refresh > time) || ++count > 40) break;
            check(!(s.next_time <= time), "%g ay %zu: sıradaki vakit geçmişte", p.latitude, i % 12 + 1);
            check(std::isnan(s.next_time) || s.next_time >= s.refresh, "%g ay %zu: vakit yenilemeden önce giriyor", p.latitude, i % 12 + 1);
            if (count % 4 == 0) {
                const WidgetState late = widget_state(place, zone, s.refresh - 1);
                check(late.current == s.current && late.next == s.next && late.hijri == s.hijri && late.kerahat == s.kerahat &&
                          late.in_kerahat == s.in_kerahat && late.clocks == s.clocks && late.refresh == s.refresh,
                      "%g ay %zu: yenilemeler arasında değişiyor", p.latitude, i % 12 + 1);
            }
            time = s.refresh;
        }
        check(ahead.size() == std::size_t(count), "%g ay %zu: toplu hesapta %zu durum, %d olmalı", p.latitude, i % 12 + 1, ahead.size(), count);
        if (i < 12) istanbul[i] = count;
        check(count >= 2 && count <= 28, "%g ay %zu: iki günde %d yenileme", p.latitude, i % 12 + 1, count);
    });
    int sum = 0;
    for (int count : istanbul) sum += count;
    std::printf("İstanbul'da günde %.1f yenileme\n", sum / 24.0);  // tools/benchmark.py okur
}

}  // namespace

int main() {
    std::ifstream file("data/zones.tsv", std::ios::binary);
    std::stringstream zones;
    zones << file.rdbuf();
    test_day(zones.str());
    test_midnight(zones.str());
    test_refresh(zones.str());
    return report("test_widget");
}
