// Haritadaki renk kuşakları: eğriler, vakitlerin kendisiyle ve güneşin yüksekliğiyle aynı şeyi söylemeli, dişsiz olmalı.
#include "../ui/bands.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <mutex>
#include <random>

#include "check.hpp"

using namespace vakit;

namespace {

constexpr double kMinute = 0.25;  // derece

// Noktanın düştüğü kuşak ve en yakın kenara uzaklığı (derece); tanımsızsa -1. Çizimdeki gibi satırların arası düzdür.
struct Found {
    int band;
    double away;
    bool jump;  // iki yanı başka olan bir enlemin üstünde
};
Found find(const Bands& bands, double latitude, double longitude) {
    const int row = std::clamp(int(std::lower_bound(bands.latitudes.begin(), bands.latitudes.end(), latitude, std::greater<>()) - bands.latitudes.begin()), 1, int(bands.latitudes.size()) - 1);
    const double height = bands.latitudes[row - 1] - bands.latitudes[row], part = (bands.latitudes[row - 1] - latitude) / height;
    const float *above = &bands.starts[std::size_t(row - 1) * bands.count], *below = above + bands.count;
    if (std::isnan(above[0]) || std::isnan(below[0])) return {-1, 0, false};
    auto start = [&](int k) { return above[k] + part * (below[k] - above[k]); };
    const double x = start(0) + std::fmod(std::fmod(longitude - start(0), 360) + 360, 360);
    Found found{bands.count - 1, start(0) + 360 - x, height < 0.002};
    for (int k = bands.count - 1; k >= 0; --k) {
        found.away = std::min(found.away, std::fabs(x - start(k)));
        if (x < start(k)) found.band = k - 1;
    }
    return found;
}

Bands curves_of(PeriodCurves& curves, Date date, const Method& method) {
    curves.start(unix_time(date), method);
    curves.measure(0, PeriodCurves::kRows), curves.refine(0, PeriodCurves::kRows);
    return curves.take();
}

void check_shape(const Bands& bands, const std::string& what) {
    const std::size_t rows = bands.latitudes.size();
    check(rows * bands.count == bands.starts.size() && bands.latitudes.front() == 90 && bands.latitudes.back() == -90, "%s: satırlar eksik", what.c_str());
    for (std::size_t i = 0; i < rows; ++i) {
        const float* starts = &bands.starts[i * bands.count];
        if (i) check(bands.latitudes[i] < bands.latitudes[i - 1], "%s: enlemler sırasız", what.c_str());
        if (std::isnan(starts[0])) continue;
        check(std::is_sorted(starts, starts + bands.count) && starts[bands.count - 1] <= starts[0] + 360.001f, "%s %.2f: kuşaklar sırasız", what.c_str(), bands.latitudes[i]);
    }
}

void test_periods() {
    const Date dates[] = {{2026, 12, 27}, {2027, 1, 20}, {2027, 2, 14}, {2027, 3, 21}, {2027, 4, 10}, {2027, 4, 28}, {2027, 5, 15}, {2027, 6, 5},
                          {2027, 6, 21}, {2027, 7, 12}, {2027, 8, 3}, {2027, 8, 25}, {2027, 9, 23}, {2027, 10, 16}, {2027, 11, 8}, {2027, 12, 1}};
    const HighLatitude rules[] = {HighLatitude::Diyanet, HighLatitude::Middle, HighLatitude::Seventh, HighLatitude::Angle};
    std::atomic<int> most{0}, compared{0}, corrected{0};
    std::mutex mutex;
    double farthest = 0, polar = 0, sharpest = 0;
    std::vector<std::pair<Method, Date>> days;
    for (std::size_t d = 0; d < std::size(dates); ++d) {
        for (HighLatitude rule : rules) if (rule == HighLatitude::Diyanet || d % 3 == 0) days.push_back({{d % 2 ? Asr::Sani : Asr::Evvel, rule}, dates[d]});
    }
    parallel_for(days.size(), [&](std::size_t j) {
        std::mt19937 random(static_cast<unsigned>(j));
        const auto [method, date] = days[j];
        const std::string what = "yöntem " + std::to_string(int(method.high_latitude)) + ", " + std::to_string(date.month) + "/" + std::to_string(date.day);
        PeriodCurves curves;
        const Bands bands = curves_of(curves, date, method);
        check_shape(bands, what);
        most = std::max(most.load(), int(bands.latitudes.size()));
        const double midnight = unix_time(date);
        for (int i = 0; i < 1200; ++i) {
            const double latitude = std::uniform_real_distribution<>(-89.8, 89.8)(random);
            const auto times = PrayerCalendar({latitude, 0}, "", method).times(date, 0);
            for (int n = 0; n < 30; ++n) {
                const double time = std::uniform_real_distribution<>(0, 360)(random);
                const Found found = find(bands, latitude, time);
                if (found.jump || !times) continue;
                ++compared;
                if (found.band == int(period_at(*times, midnight + time * 240))) continue;
                // Yuvarlama yarım dakikadır; takdir bölgesinde imsak ve yatsı dişlerin ortasından geçer.
                const bool dawn = found.band == int(Period::Yatsi) || found.band == int(Period::Sabah) || found.band == int(Period::Aksam);
                const bool estimated = dawn && (times->imsak_estimated || times->yatsi_estimated) && method.high_latitude == HighLatitude::Diyanet;
                // Kutba yaklaştıkça takdir günden güne yarım saatten çok oynar; ortasının anlamı kalmaz.
                const double away = std::fabs(latitude);
                if (estimated && away > 85) continue;
                corrected += estimated;
                check(found.away < (!estimated ? 0.6 : away > 75 ? 30 : 8) * kMinute, "%s, enlem %.3f, %.1f derece: harita %d, vakit %d; kenara %.1f dk", what.c_str(), latitude, time,
                      found.band, int(period_at(*times, midnight + time * 240)), found.away / kMinute);
                std::lock_guard<std::mutex> lock(mutex);
                double& most_away = away > 75 ? polar : farthest;
                most_away = std::max(most_away, found.away / kMinute);
            }
        }
        // Diş: kenarın bir satırda sapıp sonrakinde geri dönmesi.
        for (std::size_t i = 2; i + 2 < bands.latitudes.size(); ++i) {
            for (int k : {0, bands.count - 1}) {
                auto step = [&](std::size_t row) { return bands.starts[row * bands.count + k] - bands.starts[(row - 1) * bands.count + k]; };
                const float in = step(i), out = step(i + 1);
                if (std::isnan(in) || std::isnan(out) || in * out >= 0 || std::fabs(bands.latitudes[i]) > 85) continue;
                if (std::min(bands.latitudes[i - 1] - bands.latitudes[i], bands.latitudes[i] - bands.latitudes[i + 1]) < 0.002) continue;  // sıçramanın ucu
                const double tooth = std::min(std::fabs(in), std::fabs(out)) / kMinute;
                check(tooth < 0.5, "%s, enlem %.2f: %.1f dakikalık diş", what.c_str(), bands.latitudes[i], tooth);
                std::lock_guard<std::mutex> lock(mutex);
                sharpest = std::max(sharpest, tooth);
            }
        }
    });
    std::printf("  %d nokta karşılaştırıldı; takdirde %d tanesi düzeltmenin içinde, en uzağı kenardan %.1f dk (75 derecenin ötesinde %.1f). En büyük diş %.2f dk, en çok %d satır\n",
                compared.load(), corrected.load(), farthest, polar, sharpest, most.load());
    check(compared > 1000000, "az nokta karşılaştırıldı: %d", compared.load());
}

void test_night() {
    std::mt19937 random(7);
    for (double sun = -23.44; sun <= 23.44; sun += 0.37) {
        const Bands bands = night_bands(sun);
        check_shape(bands, "gece");
        for (int i = 0; i < 20000; ++i) {
            const double latitude = std::uniform_real_distribution<>(-89.8, 89.8)(random), away = std::uniform_real_distribution<>(0, 360)(random);
            const double degree = std::acos(-1.0) / 180;
            const double altitude = std::asin(std::sin(latitude * degree) * std::sin(sun * degree) + std::cos(latitude * degree) * std::cos(sun * degree) * std::cos(away * degree)) / degree;
            if (std::fabs(altitude - kStandardHorizon) < (std::fabs(latitude) > 85 ? 0.1 : 0.01)) continue;
            check((find(bands, latitude, away).band == 0) == (altitude < kStandardHorizon), "Güneş %.2f, enlem %.2f, %.2f derece ötesi: yükseklik %.3f", sun, latitude, away, altitude);
        }
    }
}

}  // namespace

int main() {
    test_periods();
    test_night();
    return report("test_bands");
}
