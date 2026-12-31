#include "alarm.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace vakit {

namespace {

constexpr double kDay = 86400;
constexpr const char* kNames[] = {"İmsak", "Güneş", "Öğle", "İkindi", "Akşam", "Yatsı"};
constexpr const char* kTo[] = {"İmsaka", "Güneşe", "Öğleye", "İkindiye", "Akşama", "Yatsıya"};
constexpr const char* kOf[] = {"Sabah namazının", "", "Öğlenin", "İkindinin", "Akşamın", "Yatsının"};
constexpr const char* kOver[] = {"Sabah namazının vakti", "", "Öğle vakti", "İkindi vakti", "Akşam vakti", "Yatsı vakti"};

struct Due {
    int prayer;
    AlarmEdge edge;
    double time;
    AlarmSpan span;
};

std::string clock_of(double time, const TimeZone& zone) {
    const double local = time + zone.offset(time);
    const int minutes = int((local - std::floor(local / kDay) * kDay) / 60);
    char text[16];
    std::snprintf(text, sizeof text, "%02d:%02d", minutes / 60, minutes % 60);
    return text;
}

// Hedefin saati; kerahatte başı ve sonu
std::string detail_of(const Due& due, const PrayerTimes& day, const TimeZone& zone, const std::string& place) {
    std::string text;
    if (due.edge == AlarmEdge::Kerahat || (due.edge == AlarmEdge::Exit && due.prayer == 1)) {
        const Kerahat k = kerahats_of(day)[due.edge == AlarmEdge::Exit ? 0 : due.prayer == 1 ? 1 : 2];
        text = clock_of(k.from, zone) + " – " + clock_of(k.to, zone);
    } else {
        const int target = due.edge == AlarmEdge::Enter ? due.prayer : (due.prayer + 1) % 6;
        text = std::string(kNames[target]) + " " + clock_of(due.span.to, zone);
    }
    return place.empty() ? text : text + " · " + place;
}

}  // namespace

std::string minutes_text(int minutes) {
    const std::string rest = std::to_string(minutes % 60) + " dk";
    if (minutes < 60) return rest;
    return std::to_string(minutes / 60) + " sa" + (minutes % 60 ? " " + rest : "");
}

std::string alarm_text(int prayer, AlarmEdge edge, int minutes) {
    const std::string left = " " + minutes_text(minutes);
    switch (edge) {
        case AlarmEdge::Enter:
            return minutes > 0 ? kTo[prayer] + left : std::string(kNames[prayer]) + " vakti girdi";
        case AlarmEdge::Kerahat: {
            const std::string name = prayer == 1 ? "Öğle" : "İkindi";
            return minutes > 0 ? name + " kerahatine" + left : name + " kerahati başladı";
        }
        case AlarmEdge::Exit:
            break;
    }
    if (prayer == 1) return minutes > 0 ? "Sabah kerahatinin bitmesine" + left : "Sabah kerahati bitti";
    return minutes > 0 ? std::string(kOf[prayer]) + " çıkmasına" + left : std::string(kOver[prayer]) + " çıktı";
}

std::optional<AlarmSpan> alarm_span(const PrayerTimes& day, const std::optional<PrayerTimes>& tomorrow, int prayer, AlarmEdge edge) {
    if (!alarm_exists(prayer, edge)) return {};
    const double start = day.*kPrayerTimes[prayer];
    AlarmSpan span{start, start};
    switch (edge) {
        case AlarmEdge::Enter:
            return AlarmSpan{start - 60 * alarm_limit(prayer, edge), start};
        case AlarmEdge::Kerahat: {
            const Kerahat k = kerahats_of(day)[prayer == 1 ? 1 : 2];
            if (!(k.to > k.from)) return {};
            // Güneş 5 dereceye çıkmıyorsa sabah kerahati öğleye dek sürer, öğleninki ayrıca başlamaz.
            span = {prayer == 1 ? day.israk : start, k.from};
            if (prayer == 1 && !(span.to > span.from)) return {};
            break;
        }
        case AlarmEdge::Exit:
            if (prayer == 1) span.to = day.israk;
            else if (prayer < 5) span.to = day.*kPrayerTimes[prayer + 1];
            else if (tomorrow) span.to = tomorrow->imsak;
            if (!(span.to > span.from)) return {};
            break;
    }
    return span;
}

std::optional<Ring> next_ring(const SavedPlace& place, const TimeZone& zone, const Alarms& alarms, double after) {
    if (!alarms.any()) return {};
    PrayerCalendar calendar(place.location, place.country, place.method);
    const double midnight = unix_time(utc_date(after + zone.offset(after)));
    auto times = [&](int day) {
        const double local = midnight + day * kDay;
        return calendar.times(utc_date(local), zone.offset(zone.from_local(local + kDay / 2)));
    };
    std::vector<Due> first;  // en erken çalacaklar
    std::vector<std::string> titles;
    std::string detail;
    // Yatsının çıkışı ertesi güne, yarının ilk alarmı bu geceye düşebilir: bulunca bir gün daha bakılır.
    std::optional<PrayerTimes> today = times(-1);
    int last = 370;
    for (int day = -1; day <= last; ++day) {
        const std::optional<PrayerTimes> tomorrow = times(day + 1);
        for (int prayer = 0; today && prayer < 6; ++prayer) {
            for (const AlarmEdge edge : kAlarmEdges) {
                const int minutes = alarms.at(prayer, edge);
                if (minutes < 0) continue;
                const auto span = alarm_span(*today, tomorrow, prayer, edge);
                if (!span) continue;
                const Due due{prayer, edge, span->at(minutes), *span};
                if (!(due.time > after) || (!first.empty() && due.time > first[0].time)) continue;
                if (!first.empty() && due.time < first[0].time) first.clear(), titles.clear();
                if (first.empty()) detail = detail_of(due, *today, zone, place.name), last = std::min(last, day + 1);
                first.push_back(due), titles.push_back(alarm_text(prayer, edge, int(std::lround((span->to - due.time) / 60))));  // vakit kısaysa ayarlanan değil, gerçekten kalan süre
            }
        }
        today = tomorrow;
    }
    if (first.empty()) return {};
    // Biten vakit ile giren vakit aynı andır; ikisi de kuruluysa girenin yazısı yeter.
    std::string title;
    std::optional<Sound> sound;
    bool endless = false;
    for (std::size_t i = 0; i < first.size(); ++i) {
        bool told = false;
        for (const Due& other : first) told |= first[i].edge == AlarmEdge::Exit && other.edge == AlarmEdge::Enter && other.span.to == first[i].span.to;
        const Sound& own = alarms.sound(first[i].prayer, first[i].edge);
        endless |= own.endless;
        if (told) continue;
        title += (title.empty() ? "" : " · ") + titles[i];
        if (!sound) sound = own;
    }
    return Ring{first[0].time, title, detail, {sound->name, endless}};
}

}  // namespace vakit
