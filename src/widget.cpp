#include "widget.hpp"

#include <cmath>
#include <cstdio>

#include "hijri.hpp"

namespace vakit {

namespace {

WidgetState state_at(PrayerCalendar& calendar, const TimeZone& zone, double time) {
    constexpr double kDay = 86400;
    const Date date = utc_date(time + zone.offset(time));
    const double midnight = unix_time(date), offset = zone.offset(zone.from_local(midnight + kDay / 2));

    WidgetState state = {};
    state.day_start = zone.from_local(midnight), state.day_end = zone.from_local(midnight + kDay);
    const Date religious = religious_date(time, offset, calendar);
    const HijriDate hijri = hijri_date(religious);
    state.hijri = std::to_string(hijri.day) + " " + kHijriMonths[hijri.month - 1] + " " + std::to_string(hijri.year);
    state.weekday = kDays[weekday_of(religious)];
    state.times.fill(NAN), state.clocks.fill("--:--");
    state.current = state.next = -1, state.next_time = NAN, state.refresh = state.day_end;
    auto clock_of = [&](double moment) {
        const double local = moment + zone.offset(moment);
        const int minutes = int((local - std::floor(local / kDay) * kDay) / 60);
        char text[16];
        std::snprintf(text, sizeof text, "%02d:%02d", minutes / 60, minutes % 60);
        return std::string(text);
    };
    auto change_at = [&](double moment) {
        if (moment > time && moment < state.refresh) state.refresh = moment;
    };
    const auto today = calendar.times(date, offset);
    if (!today) {
        change_at(midnight - offset + 18 * 3600);  // hicri gün o zaman burada değişir
        return state;
    }
    const auto yesterday = calendar.times(utc_date(midnight - kDay), offset);
    const auto tomorrow = calendar.times(utc_date(midnight + kDay), offset);
    for (int i = 0; i < 6; ++i) {
        const double moment = state.times[i] = (*today).*kPrayerTimes[i];
        state.clocks[i] = clock_of(moment);
        change_at(moment);
    }
    if (tomorrow) state.times[6] = tomorrow->imsak;
    // Yüksek enlemde akşam ve yatsı gece yarısını aşar, imsak ondan önce girebilir.
    if (yesterday) change_at(yesterday->aksam), change_at(yesterday->yatsi);
    if (tomorrow) change_at(tomorrow->imsak);
    const Turn turn = turn_at(*today, yesterday, tomorrow, time);
    state.current = turn.current, state.next = turn.next, state.next_time = turn.next_time;
    state.next_clock = std::isnan(turn.next_time) ? "--:--" : clock_of(turn.next_time);
    // Yatsıdan sonraki imsak yarınındır; gece yarısından önce girdiyse güneş de öyle.
    const bool next_tomorrow = tomorrow && turn.next_time >= tomorrow->imsak, already_tomorrow = tomorrow && turn.current_time >= tomorrow->imsak;
    if (next_tomorrow) state.clocks[turn.next] = state.next_clock;
    if (already_tomorrow) state.clocks[turn.current] = clock_of(turn.current_time);

    state.kerahats = kerahats_of(*today);
    // Dünün akşamı daha girmediyse süren, onun ikindisidir.
    const bool still_yesterday = yesterday && time < yesterday->aksam;
    const std::array<Kerahat, 3> kerahats = still_yesterday ? kerahats_of(*yesterday) : already_tomorrow ? kerahats_of(*tomorrow) : state.kerahats;
    constexpr int kOwners[] = {1, 1, 3};  // kerahatin içinde bulunduğu vakit
    for (int i = 0; i < 3; ++i) {
        const Kerahat& k = kerahats[i];
        if (!(k.to > k.from)) continue;
        change_at(k.from), change_at(k.to);
        if (time >= k.to || !state.kerahat.empty() || turn.next == 0) continue;
        if (kOwners[i] != turn.current && kOwners[i] != turn.next) continue;
        state.kerahat = clock_of(k.from) + " – " + clock_of(k.to);
        state.in_kerahat = time >= k.from;
    }
    return state;
}

}  // namespace

WidgetState widget_state(const SavedPlace& place, const TimeZone& zone, double time) {
    PrayerCalendar calendar(place.location, place.country, place.method);
    return state_at(calendar, zone, time);
}

std::vector<TimedState> widget_states(const SavedPlace& place, const TimeZone& zone, double from, double to) {
    PrayerCalendar calendar(place.location, place.country, place.method);
    std::vector<TimedState> states;
    double time = from;
    while (time < to) {
        states.push_back({time, state_at(calendar, zone, time)});
        time = states.back().state.refresh;
    }
    return states;
}

}  // namespace vakit
