// Alarmların anı ve yazısı: on üç noktanın her biri her gün bir kez, doğru anda.
#include "../src/alarm.hpp"

#include <cmath>
#include <set>

#include "check.hpp"

using namespace vakit;

namespace {

const SavedPlace kIstanbul{"İstanbul", "TR", "Europe/Istanbul", {41.0138, 28.9497, 39}};

double at(Date date, int hour, int minute, double offset) { return unix_time(date) + hour * 3600 + minute * 60 - offset; }

Alarms one(int prayer, AlarmEdge edge, int minutes) {
    Alarms alarms;
    alarms.at(prayer, edge) = minutes;
    return alarms;
}

void test_texts(const std::string& zones) {
    const TimeZone zone(zones, kIstanbul.zone);
    const Date date{2026, 12, 27};
    const struct {
        int prayer;
        AlarmEdge edge;
        int minutes, hour, minute;
        const char *title, *detail;
    } cases[] = {
        {0, AlarmEdge::Enter, 30, 6, 19, "İmsaka 30 dk", "İmsak 06:49 · İstanbul"},
        {0, AlarmEdge::Enter, 90, 5, 19, "İmsaka 1 sa 30 dk", "İmsak 06:49 · İstanbul"},
        {0, AlarmEdge::Enter, 245, 2, 44, "İmsaka 4 sa 5 dk", "İmsak 06:49 · İstanbul"},
        {0, AlarmEdge::Enter, 300, 1, 49, "İmsaka 5 sa", "İmsak 06:49 · İstanbul"},
        {0, AlarmEdge::Exit, 20, 8, 1, "Sabah namazının çıkmasına 20 dk", "Güneş 08:21 · İstanbul"},
        {1, AlarmEdge::Exit, 0, 9, 5, "Sabah kerahati bitti", "08:21 – 09:05 · İstanbul"},
        {1, AlarmEdge::Kerahat, 10, 12, 50, "Öğle kerahatine 10 dk", "13:00 – 13:10 · İstanbul"},
        {2, AlarmEdge::Enter, 0, 13, 10, "Öğle vakti girdi", "Öğle 13:10 · İstanbul"},
        {2, AlarmEdge::Exit, 20, 15, 8, "Öğlenin çıkmasına 20 dk", "İkindi 15:28 · İstanbul"},
        {3, AlarmEdge::Kerahat, 0, 17, 5, "İkindi kerahati başladı", "17:05 – 17:49 · İstanbul"},
        {4, AlarmEdge::Exit, 0, 19, 16, "Akşam vakti çıktı", "Yatsı 19:16 · İstanbul"},
        {5, AlarmEdge::Enter, 60, 18, 16, "Yatsıya 1 sa", "Yatsı 19:16 · İstanbul"},
    };
    for (const auto& c : cases) {
        const double expected = at(date, c.hour, c.minute, 10800);
        const auto ring = next_ring(kIstanbul, zone, one(c.prayer, c.edge, c.minutes), at(date, 0, 0, 10800));
        check(ring && std::fabs(ring->time - expected) < 1, "%s: %.0f dk fark", c.title, ring ? (ring->time - expected) / 60 : NAN);
        check(ring && ring->title == c.title && ring->detail == c.detail, "'%s' '%s', beklenen '%s' '%s'", ring ? ring->title.c_str() : "",
              ring ? ring->detail.c_str() : "", c.title, c.detail);
        const auto again = ring ? next_ring(kIstanbul, zone, one(c.prayer, c.edge, c.minutes), ring->time) : std::nullopt;
        check(again && again->time > expected + 23.9 * 3600 && again->time < expected + 24.1 * 3600, "%s: ertesi gün", c.title);
    }
    check(!next_ring(kIstanbul, zone, {}, 0), "alarm yokken çaldı");
    // Yatsının çıkışı yarının imsakıdır.
    const auto night = next_ring(kIstanbul, zone, one(5, AlarmEdge::Exit, 30), at(date, 22, 0, 10800));
    check(night && night->title == "Yatsının çıkmasına 30 dk" && std::fabs(night->time - at({2026, 12, 28}, 6, 19, 10800)) < 61, "yatsının çıkışı");

    Alarms both;  // aynı an: çıkan ile giren tek yazı, başka bir alarm ona eklenir
    both.at(2, AlarmEdge::Exit) = 20, both.at(3, AlarmEdge::Enter) = 20;
    both.sound(2, AlarmEdge::Exit) = {"damla", true}, both.sound(3, AlarmEdge::Enter) = {"kus", false};
    auto ring = next_ring(kIstanbul, zone, both, at(date, 14, 0, 10800));
    check(ring && ring->title == "İkindiye 20 dk", "birleşen: %s", ring ? ring->title.c_str() : "");
    check(ring && ring->sound == Sound{"kus", true}, "birleşenin sesi: %s", ring ? ring->sound.name.c_str() : "");
    both.common = Sound{"yukselen", false};
    ring = next_ring(kIstanbul, zone, both, at(date, 14, 0, 10800));
    check(ring && ring->sound == Sound{"yukselen", false}, "ortak ses: %s", ring ? ring->sound.name.c_str() : "");
    both = one(3, AlarmEdge::Kerahat, 0), both.at(3, AlarmEdge::Exit) = 44;
    ring = next_ring(kIstanbul, zone, both, at(date, 16, 0, 10800));
    check(ring && ring->title == "İkindi kerahati başladı · İkindinin çıkmasına 44 dk", "birleşen: %s", ring ? ring->title.c_str() : "");
}

// Her alarm iki yıl boyunca her gün, takvimin söylediği anda ve bir kez çalar.
void test_years(const std::string& zones, const SavedPlace& place, int imsak) {
    const TimeZone zone(zones, place.zone);
    Alarms alarms;
    int minutes = 0;
    for (int prayer = 0; prayer < 6; ++prayer) {
        for (const AlarmEdge edge : kAlarmEdges) if (alarm_exists(prayer, edge)) alarms.at(prayer, edge) = minutes % (alarm_limit(prayer, edge) + 1), minutes += 7;
    }
    alarms.at(0, AlarmEdge::Enter) = imsak;
    const double start = unix_time({2026, 1, 1}), end = unix_time({2028, 1, 1});
    std::set<double> expected;
    PrayerCalendar calendar(place.location, place.country, place.method);
    auto times = [&](double local) { return calendar.times(utc_date(local), zone.offset(zone.from_local(local + 43200))); };
    for (double day = start - 2 * 86400; day < end + 3 * 86400; day += 86400) {
        const auto today = times(day), tomorrow = times(day + 86400);
        for (int prayer = 0; today && prayer < 6; ++prayer) {
            for (const AlarmEdge edge : kAlarmEdges) {
                const auto span = alarm_span(*today, tomorrow, prayer, edge);
                check(!span || span->to >= span->from, "%s: ters aralık", place.name.c_str());
                if (alarms.at(prayer, edge) < 0 || !span) continue;
                if (const double time = span->at(alarms.at(prayer, edge)); time > start && time < end) expected.insert(time);
            }
        }
    }
    std::set<double> rung;
    double time = start;
    while (const auto ring = next_ring(place, zone, alarms, time)) {
        check(ring->time > time && !ring->title.empty(), "%s: zaman ilerlemiyor", place.name.c_str());
        if (ring->time <= time || ring->time >= end) break;
        rung.insert(time = ring->time);
    }
    check(rung == expected, "%s: %zu alarm çaldı, beklenen %zu", place.name.c_str(), rung.size(), expected.size());
    check(!rung.empty(), "%s: hiç çalmadı", place.name.c_str());
}

}  // namespace

int main() {
    std::ifstream file("data/zones.tsv");
    const std::string zones((std::istreambuf_iterator<char>(file)), {});
    test_texts(zones);
    const SavedPlace places[] = {
        kIstanbul,
        {"Berlin", "DE", "Europe/Berlin", {52.52, 13.405, 34}},  // yaz saati
        {"Tromsø", "NO", "Europe/Oslo", {69.6492, 18.9553, 0}},   // güneşin batmadığı ve doğmadığı günler
        {"Kazan", "RU", "Europe/Moscow", {55.79, 49.12, 0}, {Asr::Sani, HighLatitude::Middle}},  // imsak gece yarısından önce
        {"Quito", "EC", "America/Guayaquil", {-0.18, -78.47, 2850}},
        {"Kutup", "", "Etc/GMT-1", {85, 0, 0}},  // aylarca vakit yok
        {"Auckland", "NZ", "Pacific/Auckland", {-36.85, 174.76, 0}},
    };
    parallel_for(std::size(places), [&](std::size_t i) { test_years(zones, places[i], 0), test_years(zones, places[i], alarm_limit(0, AlarmEdge::Enter)); });
    return report("test_alarm");
}
