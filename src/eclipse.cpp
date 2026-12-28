#include "eclipse.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "internal.hpp"
#include "moon.hpp"
#include "sofam.h"

namespace vakit {

using namespace internal;

namespace {

constexpr double kSunRadiusKm = 695700;
constexpr double kEquatorKm = 6378.137, kPoleKm = 6356.752;
constexpr double kAirShadow = 1.01;  // hava, yerin gölgesini Ay'ın uzaklığında bu kadar büyütür (Danjon)
constexpr double kHorizonRefraction = 34.0 / 60;
constexpr double kNearSyzygy = 12;   // Ay ile Güneş'in boylam farkı günün ortasında bundan çoksa o gün tutulma olmaz
constexpr double kStep = 240;        // bir yerden görünüşte ilk arama aralığı; daha kısa süren tutulma seçilmez

struct Vector {
    double x, y, z;
};
Vector operator-(Vector a, Vector b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vector operator*(Vector a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double dot(Vector a, Vector b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vector cross(Vector a, Vector b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double length(Vector a) { return std::sqrt(dot(a, a)); }
Vector unit(Vector a) { return a * (1 / length(a)); }

// Yer merkezinden görünen konumlar, km. Eksenler yerle döner: x başlangıç boylamına, z kuzeye bakar.
struct Bodies {
    Vector sun, moon;
};
Bodies bodies_at(double time) {
    const Jd utc = to_jd(time), tt = utc_to_tt(utc), ut1 = utc_to_ut1(utc, 0);
    iauASTROM astrom;
    double equation_of_origins;
    iauApci13(tt.day, tt.fraction, &astrom, &equation_of_origins);
    const double angle = iauEra00(ut1.day, ut1.fraction), c = std::cos(angle), s = std::sin(angle);
    auto fixed = [&](const Direction& direction) {
        double cirs[3];
        iauRxp(astrom.bpn, const_cast<double*>(direction.unit), cirs);
        return Vector{c * cirs[0] + s * cirs[1], c * cirs[1] - s * cirs[0], cirs[2]} * (direction.distance_au * kAuKm);
    };
    return {fixed(sun_direction(tt, astrom)), fixed(moon_direction(tt, astrom))};
}

struct Observer {
    Vector position, up;
};
Observer observer_at(const Location& location) {
    const double longitude = location.longitude * DD2R, latitude = location.latitude * DD2R;
    double xyz[3];
    iauGd2gc(WGS84, longitude, latitude, location.elevation, xyz);
    return {Vector{xyz[0], xyz[1], xyz[2]} * 1e-3, {std::cos(latitude) * std::cos(longitude), std::cos(latitude) * std::sin(longitude), std::sin(latitude)}};
}

// Yarıçapı 1 olan diskin, merkezi `distance` ötede ve yarıçapı `ratio` olanla örtülen kısmı
double covered_part(double distance, double ratio) {
    if (distance >= 1 + ratio) return 0;
    if (distance <= std::fabs(ratio - 1)) return std::min(1.0, ratio * ratio);
    const double a = std::acos(std::clamp((distance * distance + 1 - ratio * ratio) / (2 * distance), -1.0, 1.0));
    const double b = std::acos(std::clamp((distance * distance + ratio * ratio - 1) / (2 * distance * ratio), -1.0, 1.0));
    return (a - std::sin(2 * a) / 2 + ratio * ratio * (b - std::sin(2 * b) / 2)) / DPI;
}

struct Look {
    EclipseView view;
    double distance;  // disklerin merkezleri arası, örtülenin yarıçapıyla
    double altitude;  // örtülen cismin, derece; üst kenar ufka değince 0
};
Look look(bool solar, const Bodies& bodies, const Observer& from) {
    // Yerin gölgesi Ay'ın üstüne düşer; nereden bakılırsa bakılsın aynı yerindedir.
    const Vector target = solar ? bodies.sun - from.position : bodies.moon, cover = solar ? bodies.moon - from.position : bodies.sun * -1;
    const double far = length(target), cover_far = length(cover);
    const double radius = std::asin((solar ? kSunRadiusKm : kMoonRadiusKm) / far);
    const double cover_radius = solar ? std::asin(kMoonRadiusKm / cover_far)
                                      : kAirShadow * std::asin(kEquatorKm / far) + std::asin(kEquatorKm / cover_far) - std::asin(kSunRadiusKm / cover_far);
    const Vector at = target * (1 / far), shift = cover * (1 / cover_far) - at;
    const Vector right = unit(cross(at, from.up)), up = cross(right, at);
    const double ratio = cover_radius / radius, x = dot(shift, right) / radius, y = dot(shift, up) / radius, distance = std::hypot(x, y);
    const Vector seen = solar ? target : bodies.moon - from.position;
    const double height = std::asin(dot(seen, from.up) / length(seen)) * DR2D;
    return {{x, y, ratio, covered_part(distance, ratio)}, distance, height - (solar ? kStandardHorizon : -radius * DR2D - kHorizonRefraction)};
}

// Ay'ın gölge konisi. Yer merkezinden geçip eksene dik düzlemde ölçülür (Bessel).
struct Shadow {
    Vector axis;    // Güneş'e doğru
    Vector center;  // eksenin düzlemi deldiği nokta
    double outer, inner, outer_slope, inner_slope;  // düzlemdeki yarı gölge ve tam gölge; Güneş'e yaklaştıkça küçülmeleri
};
Shadow shadow_of(const Bodies& bodies) {
    const Vector apart = bodies.sun - bodies.moon;
    const double far = length(apart), moon_height = dot(bodies.moon, apart) / far;
    Shadow s;
    s.axis = apart * (1 / far);
    s.center = bodies.moon - s.axis * moon_height;
    const double outer = std::asin((kSunRadiusKm + kMoonRadiusKm) / far), inner = std::asin((kSunRadiusKm - kMoonRadiusKm) / far);
    s.outer_slope = std::tan(outer), s.inner_slope = std::tan(inner);
    s.outer = moon_height * s.outer_slope + kMoonRadiusKm / std::cos(outer);
    s.inner = moon_height * s.inner_slope - kMoonRadiusKm / std::cos(inner);  // eksiyse tam tutulma
    return s;
}

// Gölgenin merkezinin uzaklığı: Güneş tutulmasında yer merkezinden km, Ay tutulmasında Ay'ın yarıçapıyla. En yakın
// geçtiği an tutulmanın en büyük anıdır. `inside` artıysa tutulma dünyanın bir yerinde sürüyor.
struct Pass {
    double away, inside;
};
Pass pass_at(bool solar, double time) {
    const Bodies bodies = bodies_at(time);
    if (!solar) {
        const Look moon = look(false, bodies, {{0, 0, 0}, {0, 0, 1}});
        return {moon.distance, 1 + moon.view.ratio - moon.distance};
    }
    const Shadow shadow = shadow_of(bodies);
    const double away = length(shadow.center), north = shadow.center.z / std::max(away, 1.0);
    const double edge = std::hypot(kEquatorKm * std::sqrt(1 - north * north), kPoleKm * north);  // yerin o yandaki yarıçapı
    return {away, edge + shadow.outer - away};
}

// İşaret değiştiren işlevin kökü, `tolerance` saniye
template <class Function>
double root(Function function, double inside, double outside, double tolerance = 0.5) {
    while (std::fabs(outside - inside) > tolerance) {
        const double middle = (inside + outside) / 2;
        (function(middle) > 0 ? inside : outside) = middle;
    }
    return (inside + outside) / 2;
}

// Tek tepeli işlevin en büyük olduğu yer
template <class Function>
double highest(Function function, double low, double high, double tolerance = 0.5) {
    const double golden = 0.6180339887498949;
    double a = high - golden * (high - low), b = low + golden * (high - low), at_a = function(a), at_b = function(b);
    while (high - low > tolerance) {
        if (at_a > at_b) {
            high = b, b = a, at_b = at_a;
            a = high - golden * (high - low), at_a = function(a);
        } else {
            low = a, a = b, at_a = at_b;
            b = low + golden * (high - low), at_b = function(b);
        }
    }
    return (low + high) / 2;
}

void look_from(Eclipse& e, const Location& location) {
    const Observer observer = observer_at(location);
    auto at = [&](double time) { return look(e.solar, bodies_at(time), observer); };
    auto touch = [](const Look& l) { return 1 + l.view.ratio - l.distance; };
    auto seen = [&](const Look& l) { return std::min(touch(l), l.altitude); };
    auto seen_at = [&](double time) { return seen(at(time)); };
    // Uçlar da örnektir; Güneş tutulması yerin iki ucuna aynı anda değmez, Ay'ınki orada başlar.
    const int steps = int(std::ceil((e.end - e.start) / kStep)) + 2;
    auto sample = [&](int i) { return e.start + (i - 1) * (e.end - e.start) / (steps - 2); };
    int first = -1, last = -1, best = -1;
    double nearest = 1e9;
    for (int i = 0; i <= steps; ++i) {
        const Look l = at(sample(i));
        if (seen(l) <= 0) continue;
        if (first < 0) first = i;
        last = i;
        if (l.distance < nearest) nearest = l.distance, best = i;
    }
    e.visible = first >= 0;
    if (!e.visible) return;
    auto edge = [&](int inside, int outside, bool& horizon) {
        const double time = root(seen_at, sample(inside), sample(outside));
        const Look l = at(time);
        horizon = l.altitude < touch(l) && touch(l) > 0.01;
        return time;
    };
    e.from = edge(first, first - 1, e.rises), e.to = edge(last, last + 1, e.sets);
    e.peak = highest([&](double time) { return -at(time).distance; }, std::max(e.from, sample(best - 1)), std::min(e.to, sample(best + 1)));
    const Look top = at(e.peak);
    e.covered = top.view.covered, e.annular = e.solar && top.view.ratio < 1;
    auto inner = [&](double time) {
        const Look l = at(time);
        return std::fabs(l.view.ratio - 1) - l.distance;
    };
    if (inner(e.peak) <= 0) return;
    // Güneş'inki birkaç dakika, Ay'ınki en çok bir saat 48 dakika sürer.
    const double reach = e.solar ? 1200 : 7200;
    e.full_from = std::max(e.from, root(inner, e.peak, e.peak - reach)), e.full_to = std::min(e.to, root(inner, e.peak, e.peak + reach));
}

}  // namespace

std::optional<Eclipse> find_eclipse(double from, double to, const Location& location) {
    const double middle = (from + to) / 2, longitude = moon_phase(middle).longitude;
    for (const bool solar : {true, false}) {
        const double target = solar ? 0 : 180;
        if (std::fabs(wrap_degrees(longitude - target)) > kNearSyzygy) continue;
        const double syzygy = moon_phase_time(middle, target);
        // Yakından geçiş boylamların eşitlendiği andan en çok yarım saat ötededir ve uzaklık o arada pek değişmez.
        const Pass near = pass_at(solar, syzygy);
        if (near.inside < -0.02 * near.away) return {};
        auto deep = [solar](double time) { return pass_at(solar, time).inside; };
        const double greatest = highest([solar](double time) { return -pass_at(solar, time).away; }, syzygy - 3600, syzygy + 3600);
        if (deep(greatest) <= 0) return {};
        Eclipse e{solar, root(deep, greatest, greatest - 4 * 3600), greatest, root(deep, greatest, greatest + 4 * 3600), false};
        if (e.end <= from || e.start >= to) return {};
        look_from(e, location);
        return e;
    }
    return {};
}

EclipseView eclipse_view(bool solar, double time, const Location& location) { return look(solar, bodies_at(time), observer_at(location)).view; }
EclipseView eclipse_view(bool solar, double time) { return look(solar, bodies_at(time), {{0, 0, 0}, {0, 0, 1}}).view; }

std::vector<unsigned char> eclipse_shadow(double time, int width, int height) {
    const Bodies bodies = bodies_at(time);
    const Shadow shadow = shadow_of(bodies);
    std::vector<unsigned char> result(std::size_t(width) * height);
    std::vector<float> east(width), north(width);
    for (int x = 0; x < width; ++x) {
        const double longitude = ((x + 0.5) / width * 2 - 1) * DPI;
        east[x] = float(std::cos(longitude)), north[x] = float(std::sin(longitude));
    }
    const float ax = float(shadow.axis.x), ay = float(shadow.axis.y), az = float(shadow.axis.z);
    const float cx = float(shadow.center.x), cy = float(shadow.center.y), cz = float(shadow.center.z);
    const float widest = float(shadow.outer);
    const float horizon = float(std::sin(kStandardHorizon * DD2R));
    const double flat = kPoleKm * kPoleKm / (kEquatorKm * kEquatorKm);
    // Güneş'in örtülü alanı, yarı gölgenin kenarına göre uzaklıktan. Ay'ın görünen boyu yerin yüksek noktasında biraz
    // büyüktür; çizelge iki uçta hesaplanır, arası orantılıdır.
    constexpr int kSamples = 1024, kSpan = 16;
    std::vector<std::array<float, 2>> covered(kSamples + 2);
    for (int end = 0; end < 2; ++end) {
        const double outer = shadow.outer - end * kEquatorKm * shadow.outer_slope, inner = shadow.inner - end * kEquatorKm * shadow.inner_slope;
        const double sun = (outer + inner) / 2, moon = (outer - inner) / 2;  // görünen yarıçaplarla orantılı
        for (int i = 0; i < kSamples; ++i) covered[i][end] = float(255 * covered_part(outer * i / kSamples / sun, moon / sun));
    }
    const float outer = float(shadow.outer), slope = float(shadow.outer_slope), radius = float(kEquatorKm);
    for (int y = 0; y < height; ++y) {
        const double latitude = (0.5 - (y + 0.5) / height) * DPI, c = std::cos(latitude), s = std::sin(latitude);
        const double normal = kEquatorKm / std::sqrt(c * c + flat * s * s);
        const float r = float(normal * c), z = float(normal * flat * s), up = float(c), up_z = float(s);
        const float half = kSpan * float(DPI) / float(width);  // dilimin yarısı, radyan
        for (int from = 0; from < width; from += kSpan) {
            const int to = std::min(from + kSpan, width), middle = std::min(from + kSpan / 2, width - 1);
            // Noktanın gölge eksenine uzaklığının karesi ve Güneş'in yüksekliğinin sinüsü
            auto away_at = [&](int x, float& along) {
                const float px = r * east[x], py = r * north[x];
                along = px * ax + py * ay + z * az;
                const float dx = px - along * ax - cx, dy = py - along * ay - cy, dz = z - along * az - cz;
                return dx * dx + dy * dy + dz * dz;
            };
            auto sine_at = [&](int x) { return up * (east[x] * ax + north[x] * ay) + up_z * az; };
            // Haritanın çoğu gölgenin dışında veya gecededir; ortası uzaksa dilim bütünüyle geçilir.
            float along;
            const float far = widest + r * half;
            if (away_at(middle, along) >= far * far || sine_at(middle) + up * half <= horizon) continue;
            for (int x = from; x < to; ++x) {
                const float away = away_at(x, along);
                if (away >= widest * widest) continue;
                // Güneş ufka inerken gölge silikleşerek biter; ötesi zaten gecedir.
                const float day = std::clamp((sine_at(x) - horizon) / 0.03f, 0.0f, 1.0f);
                if (day <= 0) continue;
                const float place = std::min(std::sqrt(away) / (outer - along * slope), 1.0f) * kSamples, rise = std::clamp(along / radius, 0.0f, 1.0f);
                const int i = int(place);
                const float low = covered[i][0] + rise * (covered[i][1] - covered[i][0]), high = covered[i + 1][0] + rise * (covered[i + 1][1] - covered[i + 1][0]);
                result[std::size_t(y) * width + x] = static_cast<unsigned char>(std::lround(day * (low + (place - float(i)) * (high - low))));
            }
        }
    }
    return result;
}

}  // namespace vakit
