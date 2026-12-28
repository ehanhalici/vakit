#include "scene.hpp"

#include <algorithm>
#include <iterator>
#include <map>
#include <mutex>

using namespace vakit;

namespace {

constexpr double kPathStep = 1800;

Date local_date(double time, const TimeZone& zone) { return utc_date(std::floor(time) + zone.offset(time)); }

// Tepe noktaları pahalıdır (0,07 ms). Yollar sabit aralıklı anlardan çizilir ki zaman
// ilerleyince yalnız yeni gelen birkaç an hesaplansın.
struct Overhead {
    Location sun, moon;
};
Overhead overhead(double time) {
    static std::mutex mutex;
    static std::map<double, Overhead> known;
    const std::lock_guard<std::mutex> lock(mutex);
    if (const auto found = known.find(time); found != known.end()) return found->second;
    if (known.size() > 5000) known.clear();
    return known[time] = {subsolar_point(time), sublunar_point(time)};
}

void calculate_phases(Phases& phases, double time) {
    if (time >= phases.from && time < phases.to) return;
    phases.last_new_moon = previous_moon_phase(time, 0);
    phases.from = phases.last_new_moon;
    for (int i = 0; i < 4; ++i) {
        if (i > 0) phases.from = std::max(phases.from, previous_moon_phase(time, i * 90));
        phases.next[i] = next_moon_phase(time, i * 90);
        phases.to = i > 0 ? std::min(phases.to, phases.next[i]) : phases.next[i];
    }
    // Evrenin anı köşeyi yuvarlamayla kaçırabilir; an aralığın dışında kalırsa hesap durmadan yinelenirdi.
    phases.from = std::min(phases.from, time), phases.to = std::max(phases.to, time + 1);
}

void calculate_now(Now& out, const Location& location, const Day& that_day, double time) {
    out.time = time;
    out.sun = sun_position(time, location, atmosphere(location));
    out.moon = moon_position(time, location, atmosphere(location));
    out.phase = moon_phase(time);
    out.subsolar = subsolar_point(time);
    out.sublunar = sublunar_point(time);
    out.sun_path = {out.subsolar}, out.moon_path = {out.sublunar}, out.marks.clear();
    // `after` anından sonraki, `step`in katı olan i. an
    auto mark = [](double after, double step, int i) { return (std::floor(after / step) + i) * step; };
    for (int i = 1; mark(time, kPathStep, i) < time + kDay; ++i) {
        const Overhead at = overhead(mark(time, kPathStep, i));
        out.sun_path.push_back(at.sun);
        out.moon_path.push_back(at.moon);
    }
    for (int i = 1; mark(time + that_day.offset, kMarkStep, i) - that_day.offset < time + kDay; ++i) {
        const double t = mark(time + that_day.offset, kMarkStep, i) - that_day.offset;
        const Overhead at = overhead(t);
        out.marks.push_back({t, at.sun, at.moon});
    }
    out.eclipse.reset();
    if (const auto& e = that_day.eclipse; e && time >= e->start && time < e->end) out.eclipse = {eclipse_view(e->solar, time, location), eclipse_view(e->solar, time)};
    out.religious = *std::find_if(that_day.religious, std::end(that_day.religious) - 1, [&](const ReligiousDay& d) { return time < d.end; });
}

}  // namespace

Atmosphere atmosphere(const Location& location) { return {standard_pressure(location.elevation)}; }

Scene SceneCalculator::scene(const Wanted& w) {
    if (w.changed || !calendar_) calendar_ = std::make_unique<PrayerCalendar>(w.spot.location, w.spot.country, w.method);
    Scene result{w.spot, w.zone, w.method, w.time, {}, {}, {}};
    Day& out = result.day;
    const Location& location = w.spot.location;
    out.date = local_date(w.time, w.zone);
    const double midnight = unix_time(out.date);
    out.offset = w.zone.offset(w.zone.from_local(midnight + kDay / 2));
    out.start = w.zone.from_local(midnight), out.end = w.zone.from_local(midnight + kDay);
    out.diyanet = calendar_->times(out.date, out.offset);
    out.tomorrow = calendar_->times(utc_date(midnight + kDay), out.offset);
    out.yesterday = calendar_->times(utc_date(midnight - kDay), out.offset);
    out.sun = sun_events(out.date, location, out.offset);
    out.starts_light = sun_position(out.start, location).altitude > kStandardHorizon;
    out.eclipse = find_eclipse(out.start, out.end, location);
    if (const auto& e = out.eclipse; e && e->visible) {
        const double times[] = {e->from, (e->from + e->peak) / 2, e->peak, (e->peak + e->to) / 2, e->to};
        for (std::size_t i = 0; i < std::size(times); ++i) out.eclipse_steps[i] = {times[i], eclipse_view(e->solar, times[i], location)};
    }
    for (int i = 0; i < 3; ++i) {
        const Date that = utc_date(midnight + (i - 1) * kDay);
        const HijriDate hijri = hijri_date(that);
        out.religious[i] = {religious_day_end(that, out.offset, *calendar_), hijri, weekday_of(that), hijri_month(hijri.year, hijri.month)};
    }
    calculate_now(result.now, location, out, w.time);
    return result;
}

Details SceneCalculator::details(const Scene& scene) {
    calculate_phases(phases_, scene.time);
    const Spot& s = scene.spot;
    return {solar_prayer_times(scene.day.date, s.location, s.country, scene.day.offset, scene.method.asr),
            moon_events(scene.day.start, scene.day.end, s.location), phases_};
}

void Stage::open(double clock) {
    wanted.time = clock;
    shown = calculator_->scene(wanted);
    wanted.changed = false;
}

// Gök, Güneş haritada yarım piksel ilerleyince veya dakika değişince yeniden hesaplanır.
void Stage::update(Worker& worker, double clock, double pixels_per_degree) {
    if (live) wanted.time = clock;
    if (arrived(calculating_)) {
        shown = calculating_.get();
        detailing_ = {};  // önceki sahnenindi
    }
    if (arrived(detailing_)) shown.details = detailing_.get();
    if (calculating_.valid()) return;  // hazır olana dek bir önceki görünür
    const Date date = local_date(wanted.time, wanted.zone), &day = shown.day.date;
    if (wanted.changed || date.year != day.year || date.month != day.month || date.day != day.day) {
        calculating_ = worker.start([calculator = calculator_, w = wanted] { return calculator->scene(w); }, true);
        wanted.changed = false;
        return;
    }
    shown.time = wanted.time;
    const double age = shown.time - shown.now.time, step = live ? 0.5 / pixels_per_degree * 240 : 0;  // derecesi 240 saniye
    const bool same_minute = std::floor(shown.time / 60) == std::floor(shown.now.time / 60);
    if (!(age == 0 || (age > 0 && age < step && same_minute))) calculate_now(shown.now, shown.spot.location, shown.day, shown.time);
    if (!details() && !detailing_.valid()) {
        detailing_ = worker.start([calculator = calculator_, scene = shown] { return calculator->details(scene); });
    }
}

const Details* Stage::details() const {
    if (!shown.details) return nullptr;
    const Phases& phases = shown.details->phases;
    return shown.time >= phases.from && shown.time < phases.to ? &*shown.details : nullptr;
}
