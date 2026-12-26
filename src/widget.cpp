#include "widget.hpp"

#include <cmath>
#include <cstdio>

#include "hijri.hpp"

namespace vakit {

WidgetState widget_state(const SavedPlace& place, const TimeZone& zone, double time) {
    constexpr double kDay = 86400;
    PrayerCalendar calendar(place.location, place.country, place.method);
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
    if (yesterday) change_at(yesterday->aksam), change_at(yesterday->yatsi);  // yüksek enlemde gece yarısını aşarlar
    const Turn turn = turn_at(*today, yesterday, tomorrow, time);
    state.current = turn.current, state.next = turn.next, state.next_time = turn.next_time;
    state.next_clock = std::isnan(turn.next_time) ? "--:--" : clock_of(turn.next_time);
    if (turn.next == 0) state.clocks[0] = state.next_clock;  // yatsıdan sonra yarının imsakı

    state.kerahats = kerahats_of(*today);
    constexpr int kOwners[] = {1, 1, 3};  // kerahatin içinde bulunduğu vakit
    for (int i = 0; i < 3; ++i) {
        const Kerahat& k = state.kerahats[i];
        if (!(k.to > k.from)) continue;
        change_at(k.from), change_at(k.to);
        if (time >= k.to || !state.kerahat.empty() || turn.next == 0) continue;
        if (kOwners[i] != turn.current && kOwners[i] != turn.next) continue;
        state.kerahat = clock_of(k.from) + " – " + clock_of(k.to);
        state.in_kerahat = time >= k.from;
    }
    return state;
}

}  // namespace vakit
