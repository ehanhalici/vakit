#include "bands.hpp"

#include <algorithm>
#include <cmath>
#include <functional>

using namespace vakit;

namespace {

constexpr double kDegree = 0.017453292519943295;  // radyan
constexpr double kSecondsPerDegree = 240;         // yer 4 dakikada bir derece döner
constexpr double kSpacing = 180.0 / (PeriodCurves::kRows - 1);
constexpr double kPole = 90 - kSpacing;  // kutbun kendisinde saat açısı yoktur, vakitler de oynar; komşu satırınki alınır
constexpr double kFlat = 0.005;       // iki satırın arası bu kadar eğikse düz sayılır, derece
constexpr double kNarrowest = 0.001;  // bundan yakın iki satırın arasına girilmez, derece
constexpr double kReach = 2.5;        // takdir bu kadar enlemde düzeltilir

int estimated_index(int start) { return start == 0 ? 0 : start == PeriodCurves::kPeriods - 1 ? 1 : -1; }

}  // namespace

PeriodCurves::Row PeriodCurves::row(PrayerCalendar& calendar, double latitude) const {
    const auto times = calendar.times(utc_date(midnight_), 0, false);
    if (!times) return {latitude, false, {}, {}};
    const PrayerTimes& t = *times;
    Row row{latitude, true, {t.imsak_estimated, t.yatsi_estimated}, {t.imsak, t.gunes, t.israk, t.istiva, t.ogle, t.ikindi, t.isfirar, t.aksam, t.yatsi}};
    for (double& start : row.starts) start = (start - midnight_) / kSecondsPerDegree;
    return row;
}

void PeriodCurves::start(double midnight, const Method& method) {
    if (calendars_.empty() || !(method_ == method)) {
        calendars_.clear(), method_ = method;
        for (int i = 0; i < kRows; ++i) calendars_.emplace_back(Location{std::clamp(90 - i * kSpacing, -kPole, kPole), 0}, "", method);
    }
    midnight_ = midnight;
    rows_.assign(kRows, {}), between_.assign(kRows, {});
}

void PeriodCurves::measure(int first, int last) {
    for (int i = first; i < last; ++i) rows_[i] = row(calendars_[i], 90 - i * kSpacing);
}

// Ucu yatay biten eğrilerde (kutup gündüzünün sınırı) ve sıçramalarda çeyrek derece kabadır; araya satır girer.
void PeriodCurves::refine(int first, int last) {
    for (int i = std::max(first, 1); i < std::min(last, kRows - 2); ++i) {  // kutba bitişik aralıklar düzdür
        const Row &above = rows_[i], &below = rows_[i + 1];
        bool rough = above.defined != below.defined;
        for (int j = std::max(1, i); j <= std::min(i + 1, kRows - 2) && !rough; ++j) {
            const Row &before = rows_[j - 1], &row = rows_[j], &after = rows_[j + 1];
            if (!before.defined || !row.defined || !after.defined) continue;
            for (int k = 0; k < kPeriods; ++k) {
                const int e = estimated_index(k);
                if (e >= 0 && before.estimated[e] && row.estimated[e] && after.estimated[e]) continue;
                // Eğrinin iki satır arasındaki kabarıklığı, ikinci farkının sekizde biridir.
                rough |= std::fabs(before.starts[k] - 2 * row.starts[k] + after.starts[k]) > 8 * kFlat;
            }
        }
        if (rough) split(above, below, between_[i]);
    }
}

void PeriodCurves::split(const Row& above, const Row& below, std::vector<Row>& out) const {
    if (above.latitude - below.latitude < kNarrowest || (!above.defined && !below.defined)) return;
    const double latitude = (above.latitude + below.latitude) / 2;
    PrayerCalendar calendar({std::clamp(latitude, -kPole, kPole), 0}, "", method_);
    const Row middle = row(calendar, latitude);
    bool flat = above.defined && below.defined && middle.defined;
    for (int k = 0; k < kPeriods && flat; ++k) {
        const int e = estimated_index(k);
        if (e >= 0 && above.estimated[e] && below.estimated[e]) continue;  // yalnız dişleri vardır, bkz. smooth
        flat = std::fabs((above.starts[k] + below.starts[k]) / 2 - middle.starts[k]) < kFlat;
    }
    if (flat) return;
    split(above, middle, out);
    out.push_back(middle);
    split(middle, below, out);
}

// Diyanet'in takdiri oranını alametin oluştuğu son günden alır. Enlem değiştikçe o gün birer birer atlar ve vakit birkaç
// dakika ileri geri oynar; haritada diş diş görünür. Burada yakın enlemlerin ortasından geçen doğru çizilir. Yazılan
// vakitler bundan etkilenmez.
void PeriodCurves::smooth(std::vector<Row>& rows) const {
    if (method_.high_latitude != HighLatitude::Diyanet) return;
    const int count = int(rows.size());
    for (int e : {0, 1}) {  // imsak ve yatsı
        const int k = e ? kPeriods - 1 : 0;
        // Kuzeyde gerçek vakitten takdire yavaş yavaş geçilir; 44,385 derecede ve güneyde ise birden.
        auto jump = [&](int above, int below) {
            const Row &a = rows[above], &b = rows[below];
            return !a.defined || !b.defined || (a.estimated[e] != b.estimated[e] && b.latitude < kEstimationLatitude);
        };
        // Satırın iki yanındakileri, sıçramaya veya kReach'e dek body'ye verir; o false dönerse o yanı bırakır.
        auto around = [&](int i, auto body) {
            auto near = [&](int j) { return std::fabs(rows[j].latitude - rows[i].latitude) < kReach; };
            for (int j = i + 1; j < count && !jump(j - 1, j) && near(j) && body(j); ++j) {}
            for (int j = i - 1; j >= 0 && !jump(j, j + 1) && near(j) && body(j); --j) {}
        };
        auto fit = [&](int i) {
            double w = 0, wx = 0, wy = 0, wxx = 0, wxy = 0;
            auto add = [&](int j) {
                const double x = (rows[j].latitude - rows[i].latitude) / kReach, y = rows[j].starts[k];
                const double width = rows[std::max(j - 1, 0)].latitude - rows[std::min(j + 1, count - 1)].latitude;  // sık satırlar ağır basmasın
                const double weight = (1 - x * x) * (1 - x * x) * width;
                w += weight, wx += weight * x, wy += weight * y, wxx += weight * x * x, wxy += weight * x * y;
                return true;
            };
            add(i), around(i, add);
            const double spread = w * wxx - wx * wx;
            return spread > 1e-9 * w * w ? (wxx * wy - wx * wxy) / spread : rows[i].starts[k];
        };
        std::vector<double> smoothed(count);
        for (int i = 0; i < count; ++i) {
            smoothed[i] = rows[i].starts[k];
            if (!rows[i].defined || !rows[i].estimated[e]) continue;
            smoothed[i] = fit(i);
            // Takdirin başladığı yerde gerçek vakitle birleşir; oradaki fark uzaklaştıkça söner.
            double pull = 0, total = 0, most = 0;
            around(i, [&](int j) {
                if (rows[j].estimated[e]) return true;
                const double away = std::fabs(rows[j].latitude - rows[i].latitude) / kReach, weight = (1 - away) * (1 - away);
                pull += weight * (rows[j].starts[k] - fit(j)), total += weight, most = std::max(most, weight);
                return false;
            });
            if (total > 0) smoothed[i] += pull / total * most;
        }
        for (int i = 0; i < count; ++i) rows[i].starts[k] = smoothed[i];
    }
}

Bands PeriodCurves::take() {
    std::vector<Row> rows;
    for (int i = 0; i < kRows; ++i) {
        rows.push_back(rows_[i]);
        rows.insert(rows.end(), between_[i].begin(), between_[i].end());
    }
    rows_ = {}, between_ = {};
    smooth(rows);
    Bands bands{kPeriods, {}, {}};
    for (Row& row : rows) {
        // Yatsı, ertesi imsakı bir iki dakika geçebilir.
        auto& starts = row.starts;
        starts.front() = std::min(starts.front(), starts[1]);
        starts.back() = std::clamp(starts.back(), starts[kPeriods - 2], std::max(starts[kPeriods - 2], starts.front() + 360));
        bands.latitudes.push_back(row.latitude);
        for (double start : starts) bands.starts.push_back(row.defined ? float(start) : NAN);
    }
    return bands;
}

Bands night_bands(double sun_latitude) {
    Bands bands{2, {}, {}};
    const double sine = std::sin(sun_latitude * kDegree), cosine = std::cos(sun_latitude * kDegree), horizon = std::sin(kStandardHorizon * kDegree);
    auto add = [&](double latitude) {
        const double phi = std::clamp(latitude, -kPole, kPole) * kDegree;
        const double sunset = std::acos(std::clamp((horizon - std::sin(phi) * sine) / (std::cos(phi) * cosine), -1.0, 1.0)) / kDegree;
        bands.latitudes.push_back(latitude);
        bands.starts.push_back(float(sunset)), bands.starts.push_back(float(360 - sunset));
    };
    std::vector<double> latitudes;
    for (int i = 0; i < PeriodCurves::kRows; ++i) latitudes.push_back(90 - i * kSpacing);
    // Kutup gündüzünün ve gecesinin başladığı enlemlerde çizgi yataydır; çevresinde satırlar sıklaşır.
    const double summer = sun_latitude < 0 ? -1 : 1, tilt = std::fabs(sun_latitude);
    for (double tip : {summer * (90 + kStandardHorizon - tilt), -summer * (90 - kStandardHorizon - tilt)}) {
        for (int i = 0; i < 21; ++i) {
            const double away = 0.0005 * std::pow(1.4, i);
            latitudes.push_back(tip - away), latitudes.push_back(tip + away);
        }
    }
    std::sort(latitudes.begin(), latitudes.end(), std::greater<>());
    for (double latitude : latitudes) if (std::fabs(latitude) <= 90) add(latitude);
    return bands;
}
