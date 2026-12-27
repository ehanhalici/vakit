#include "places.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

#include "packed.hpp"

namespace vakit {
namespace {

constexpr double kDegree = 0.017453292519943295;  // radyan
constexpr double kEarthRadiusKm = 6371;

void split(std::string_view line, char separator, std::vector<std::string_view>& fields) {
    fields.clear();
    for (;;) {
        std::size_t end = line.find(separator);
        fields.push_back(line.substr(0, end));
        if (end == std::string_view::npos) return;
        line.remove_prefix(end + 1);
    }
}

template <class T>
T take(std::string_view& data) {  // küçük uçlu; hedef platformların hepsi öyle
    T value;
    if (data.size() < sizeof value) throw std::runtime_error("harita dosyası eksik");
    data.copy(reinterpret_cast<char*>(&value), sizeof value);
    data.remove_prefix(sizeof value);
    return value;
}

void bound(const World::Point* points, std::size_t count, World::Point& low, World::Point& high) {
    low = high = points[0];
    for (std::size_t i = 1; i < count; ++i) {
        const World::Point& p = points[i];
        low = {std::min(low.longitude, p.longitude), std::min(low.latitude, p.latitude)};
        high = {std::max(high.longitude, p.longitude), std::max(high.latitude, p.latitude)};
    }
}

// Dosyadaki bir sonraki dizi (bkz. packed.hpp)
template <class T>
Span<T> take_array(std::string_view& data) {
    const std::size_t count = take<std::uint32_t>(data), bytes = count * sizeof(T);
    if (data.size() < bytes) throw std::runtime_error("veri dosyası eksik");
    if (reinterpret_cast<std::uintptr_t>(data.data()) % alignof(T)) throw std::runtime_error("veri dosyası hizasız");
    const Span<T> out{reinterpret_cast<const T*>(data.data()), count};
    data.remove_prefix(std::min(data.size(), (bytes + 3) / 4 * 4));
    return out;
}

struct Vector {
    double x, y, z;
};
Vector unit_vector(double latitude, double longitude) {
    const double phi = latitude * kDegree, lambda = longitude * kDegree;
    return {std::cos(phi) * std::cos(lambda), std::cos(phi) * std::sin(lambda), std::sin(phi)};
}

// Nokta halkanın içinde mi? Çift-tek kuralı.
bool crosses(const World::Ring& ring, float latitude, float longitude) {
    if (latitude < ring.low.latitude || latitude > ring.high.latitude ||
        longitude > ring.high.longitude) return false;
    bool inside = false;
    const auto& points = ring.points;
    for (std::size_t i = 0, j = points.size() - 1; i < points.size(); j = i++) {
        const auto &a = points[i], &b = points[j];
        if ((a.latitude > latitude) != (b.latitude > latitude) &&
            longitude < a.longitude + (b.longitude - a.longitude) * (latitude - a.latitude) /
                                          (b.latitude - a.latitude)) inside = !inside;
    }
    return inside;
}

}  // namespace

void packed::append_plain(std::string& out, std::string_view text) {
    static constexpr char kLatin[] =
        "aaaaaaaceeeeiiiidnooooo ouuuuytsaaaaaaaceeeeiiiidnooooo ouuuuyty"   // 00C0-00FF
        "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkklllllll"   // 0100-013F
        "lllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";  // 0140-017F
    static_assert(sizeof kLatin == 0x180 - 0xC0 + 1);
    bool word = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        unsigned char c = text[i];
        if (c < 0x80) {
            bool letter = std::isalnum(c);
            if (letter) out += char(std::tolower(c));
            else if (word && c != '\'') out += ' ';
            word = letter || (word && c == '\'');
        } else if (c >= 0xC3 && c <= 0xC5 && i + 1 < text.size()) {
            int code = (c & 0x1F) << 6 | (text[++i] & 0x3F);
            out += kLatin[code - 0xC0];
            word = true;
        } else {
            out += char(c);
            word = true;
        }
    }
    if (word) out += ' ';
}

void packed::find_detail(const World::Point* points, std::size_t count, float* detail) {
    struct Part {
        std::size_t first, last;
        float limit;  // bir nokta, onu ortaya çıkaran bölmeden önemli olamaz
    };
    constexpr float kAlways = std::numeric_limits<float>::max();
    detail[0] = detail[count - 1] = kAlways;
    std::vector<Part> parts = {{0, count - 1, kAlways}};
    while (!parts.empty()) {
        const Part part = parts.back();
        parts.pop_back();
        if (part.last - part.first < 2) continue;
        const World::Point a = points[part.first], b = points[part.last];
        const float dx = b.longitude - a.longitude, dy = b.latitude - a.latitude, length = dx * dx + dy * dy;
        float worst = -1;
        std::size_t index = 0;
        for (std::size_t i = part.first + 1; i < part.last; ++i) {
            float x = points[i].longitude - a.longitude, y = points[i].latitude - a.latitude;
            float t = length > 0 ? std::clamp((x * dx + y * dy) / length, 0.0f, 1.0f) : 0;
            float distance = (x - t * dx) * (x - t * dx) + (y - t * dy) * (y - t * dy);
            if (distance > worst) worst = distance, index = i;
        }
        detail[index] = std::min(part.limit, std::sqrt(worst));
        parts.push_back({part.first, index, detail[index]});
        parts.push_back({index, part.last, detail[index]});
    }
}

double distance_km(double latitude1, double longitude1, double latitude2, double longitude2) {
    double a = std::sin((latitude2 - latitude1) * kDegree / 2);
    double b = std::sin((longitude2 - longitude1) * kDegree / 2);
    double h = a * a + std::cos(latitude1 * kDegree) * std::cos(latitude2 * kDegree) * b * b;
    return 2 * kEarthRadiusKm * std::asin(std::sqrt(std::min(1.0, h)));
}

double land_elevation(const World& world, const Place& near, double latitude, double longitude) {
    return std::max(world.elevation(latitude, longitude), std::min(0.0, near.location.elevation));
}

Places::Places(std::string_view data) {
    const Span<char> head = take_array<char>(data);
    cells_ = take_array<std::int32_t>(data);
    dots_ = take_array<packed::Dot>(data);
    entries_ = take_array<packed::Entry>(data);
    text_ = take_array<char>(data);
    std::vector<std::string_view> lines, fields;
    split({head.data, head.size}, '\n', lines);
    if (lines.size() != 3 || cells_.size != packed::kCellRows * packed::kCellColumns + 1 || dots_.size != entries_.size) throw std::runtime_error("yer dosyası bozuk");
    split(lines[0], '\t', zones_);
    split(lines[1], '\t', fields);
    for (std::string_view region : fields) packed::append_plain(regions_.emplace_back(Region{region, " "}).plain, region);
    split(lines[2], '\t', fields);
    for (std::string_view country : fields) {
        if (country.size() < 3) throw std::runtime_error("yer dosyası bozuk");
        Country& c = countries_.emplace_back(Country{country.substr(0, 2), country.substr(3), " "});
        packed::append_plain(c.plain, c.name);
    }
}

Place Places::at(std::size_t index) const {
    const packed::Entry& e = entries_[index];
    const packed::Dot& dot = dots_[e.dot];
    const std::string_view text(text_.data + e.text, std::size_t(e.name) + e.other);
    return {text.substr(0, e.name), text.substr(e.name), regions_[e.region].name, zones_[e.zone], countries_[dot.country].code,
            {dot.latitude / packed::kDotSteps, dot.longitude / packed::kDotSteps, double(e.elevation)}};
}

void Places::within(double south, double north, double west, double width, std::size_t limit, std::vector<int>& found) const {
    using namespace packed;
    found.clear();
    const int top = cell_row(north), bottom = cell_row(south), first = cell_column(west);
    const int columns = int(std::clamp(width + 2, 1.0, double(kCellColumns)));
    const int most = std::max(4, int(8 * limit / (std::size_t(bottom - top + 1) * columns)));
    for (int row = top; row <= bottom; ++row) {
        for (int i = 0; i < columns; ++i) {
            const int cell = row * kCellColumns + (first + i) % kCellColumns;
            int left = most;
            for (int j = cells_[cell]; j < cells_[cell + 1] && left > 0; ++j) {
                const double latitude = dots_[j].latitude / kDotSteps, east = std::remainder(dots_[j].longitude / kDotSteps - west, 360.0);
                if (latitude < south || latitude > north || (east < 0 ? east + 360 : east) > width) continue;
                found.push_back(int(dots_[j].place)), --left;
            }
        }
    }
    if (found.size() > limit) std::nth_element(found.begin(), found.begin() + limit, found.end()), found.resize(limit);
    std::sort(found.begin(), found.end());
}

std::string_view Places::country_name(std::string_view code) const {
    auto found = std::lower_bound(countries_.begin(), countries_.end(), code,
                                  [](const Country& country, std::string_view c) { return country.code < c; });
    return found != countries_.end() && found->code == code ? found->name : std::string_view{};
}

// Noktanın karesinden başlayıp dışa doğru, en yakın köşesi bulunandan uzak olana dek kareler taranır.
std::optional<Place> Places::nearest(double latitude, double longitude, std::string_view country, double limit_km) const {
    using namespace packed;
    int code = -1;
    if (!country.empty()) {
        const auto found = std::find_if(countries_.begin(), countries_.end(), [&](const Country& c) { return c.code == country; });
        if (found == countries_.end()) return {};
        code = int(found - countries_.begin());
    }
    longitude = std::remainder(longitude, 360.0);
    const Vector target = unit_vector(latitude, longitude);
    double best = std::min(4.0, std::pow(2 * std::sin(std::min(limit_km / kEarthRadiusKm, 3.14159) / 2), 2)) + 1e-15;  // kirişin karesi
    int place = -1;
    // Aralarında `degrees` derece olan iki nokta, bulunandan uzak mı?
    auto beyond = [&](double degrees) { return std::pow(2 * std::sin(std::clamp(degrees, 0.0, 180.0) * kDegree / 2), 2) > best; };
    auto scan = [&](int cell) {
        for (int j = cells_[cell]; j < cells_[cell + 1]; ++j) {
            const Dot& dot = dots_[j];
            if (code >= 0 && int(dot.country) != code) continue;
            const Vector v = unit_vector(dot.latitude / kDotSteps, dot.longitude / kDotSteps);
            const double x = v.x - target.x, y = v.y - target.y, z = v.z - target.z, distance = x * x + y * y + z * z;
            if (distance < best) best = distance, place = int(dot.place);
        }
    };
    const int home_row = cell_row(latitude), home = cell_column(longitude);
    const double shrink = std::cos(latitude * kDegree), across = longitude + 180 - home;  // karenin batı kenarından
    bool open[2] = {true, true};  // kuzeye ve güneye
    for (int step = 0; open[0] || open[1]; ++step) {
        for (int side = 0; side < (step ? 2 : 1); ++side) {
            const int row = side ? home_row + step : home_row - step;
            if (!open[side]) continue;
            if (row < 0 || row >= kCellRows || (step && beyond(side ? latitude - (90 - row) : 89 - row - latitude))) {
                open[side] = false;
                continue;
            }
            scan(row * kCellColumns + home);
            for (int way : {-1, 1}) {
                for (int i = 1; i <= kCellColumns / 2; ++i) {
                    // Aradaki en küçük boylam farkı; o meridyene uzaklık asin(cos(enlem) * sin(fark)), 90 dereceden sonra kutba.
                    const double gap = std::min(90.0, i - 1 + (way < 0 ? across : 1 - across));
                    if (beyond(std::asin(std::clamp(shrink * std::sin(gap * kDegree), 0.0, 1.0)) / kDegree)) break;
                    scan(row * kCellColumns + (home + way * i + kCellColumns) % kCellColumns);
                }
            }
        }
    }
    return place < 0 ? std::optional<Place>{} : at(std::size_t(place));
}

std::vector<Place> Places::search(std::string_view text, std::size_t limit) const {
    std::string plain(1, ' ');
    packed::append_plain(plain, text);
    // Bölge ve ülke adları az, yerler çoktur: sözcüğü içeren bölgeler ve ülkeler bir kez bulunur.
    struct Word {
        std::string text;
        std::vector<char> regions, countries;
    };
    std::vector<Word> words;
    for (std::size_t start = 0, end; (end = plain.find(' ', start + 1)) != std::string::npos; start = end) {
        Word& word = words.emplace_back(Word{plain.substr(start, end - start), {}, {}});  // baştaki boşluk sözcük başını arar
        for (const Region& r : regions_) word.regions.push_back(r.plain.find(word.text) != std::string::npos);
        for (const Country& c : countries_) word.countries.push_back(c.plain.find(word.text) != std::string::npos);
    }
    if (words.empty()) return {};
    std::vector<int> found[3];  // adı tam uyan, adında geçen, yalnız bölgesi uyan
    for (std::size_t i = 0; i < entries_.size && found[0].size() < limit; ++i) {
        const packed::Entry& e = entries_[i];
        const std::string_view name(text_.data + e.text + e.name + e.other, e.plain);
        const auto in_name = [&](const Word& w) { return name.find(w.text) != std::string_view::npos; };
        if (!std::all_of(words.begin(), words.end(), [&](const Word& w) { return in_name(w) || w.regions[e.region] || w.countries[dots_[e.dot].country]; })) continue;
        // Öbür adı olmayan yerde onun yerini bölge tutar: "ankara" Ankara'dan sonra onun ilçelerini getirir.
        const std::string whole = std::string(name) + regions_[e.region].plain.substr(1) + countries_[dots_[e.dot].country].plain.substr(1);
        const int tier = !in_name(words[0]) ? 2 : whole.compare(0, plain.size(), plain) == 0 || whole.compare(e.plain_other, plain.size(), plain) == 0 ? 0 : 1;
        if (found[tier].size() < limit) found[tier].push_back(int(i));
    }
    std::vector<Place> places;
    for (const std::vector<int>& tier : found) {
        for (int i : tier) if (places.size() < limit) places.push_back(at(std::size_t(i)));
    }
    return places;
}

World::World(std::string_view rest, std::string_view elevation) {
    for (int n = take<std::uint16_t>(rest); n > 0; --n) {
        std::string_view code = rest.substr(0, 2);
        rest.remove_prefix(2);
        std::size_t length = take<std::uint8_t>(rest);
        countries_.push_back({code, rest.substr(0, length)});
        rest.remove_prefix(length);
    }
    rings_.resize(take<std::uint32_t>(rest));
    for (Ring& ring : rings_) {
        int country = take<std::uint16_t>(rest);
        ring.country = country == 0xFFFF ? kLake : country;
        ring.points.resize(take<std::uint32_t>(rest));
        std::size_t bytes = ring.points.size() * sizeof(Point);
        if (rest.size() < bytes || ring.points.empty()) throw std::runtime_error("harita dosyası eksik");
        std::memcpy(ring.points.data(), rest.data(), bytes);
        rest.remove_prefix(bytes);
        bound(ring.points.data(), ring.points.size(), ring.low, ring.high);
        ring.detail.resize(ring.points.size());
        packed::find_detail(ring.points.data(), ring.points.size(), ring.detail.data());
    }
    elevation_ = {reinterpret_cast<const std::int16_t*>(elevation.data()), std::size_t(kRows) * kColumns};
    if (elevation.size() != elevation_.size * 2) throw std::runtime_error("rakım dosyası eksik");
}

const World::Country* World::country_at(double latitude, double longitude) const {
    std::vector<float> height(countries_.size());  // içeren halkanın boyu; dışarıdaysa 0
    for (const Ring& ring : rings_) {
        if (ring.country == kLake || !crosses(ring, float(latitude), float(longitude))) continue;
        float& h = height[ring.country];
        h = h > 0 ? 0 : ring.high.latitude - ring.low.latitude;
    }
    // Vatikan gibi, çevresindeki ülkede delik açılmamış yerlerde küçük olan geçerlidir.
    int best = -1;
    for (int i = 0; i < int(height.size()); ++i) {
        if (height[i] > 0 && (best < 0 || height[i] < height[best])) best = i;
    }
    return best < 0 ? nullptr : &countries_[best];
}

double World::elevation(double latitude, double longitude) const {
    double y = (90 - latitude) * 6, x = (longitude + 180) * 6;
    int row = std::clamp(int(y), 0, kRows - 2), column = int(std::floor(x));
    double fy = y - row, fx = x - column;
    auto at = [&](int r, int c) {
        return double(elevation_[std::size_t(r) * kColumns + (c % kColumns + kColumns) % kColumns]);
    };
    return (1 - fy) * ((1 - fx) * at(row, column) + fx * at(row, column + 1)) +
           fy * ((1 - fx) * at(row + 1, column) + fx * at(row + 1, column + 1));
}

void World::elevations(double latitude, double first, double step, std::size_t count, float* out) const {
    const double y = std::clamp((90 - latitude) * 6, 0.0, double(kRows - 1));
    const int row = std::min(int(y), kRows - 2);
    const float part = float(y - row);
    const std::int16_t *north = elevation_.data + std::size_t(row) * kColumns, *south = north + kColumns;
    std::vector<float> line(kColumns + 1);
    for (int i = 0; i < kColumns; ++i) line[i] = float(north[i]) + part * float(south[i] - north[i]);
    line[kColumns] = line[0];
    for (std::size_t i = 0; i < count; ++i) {
        const double x = (first + double(i) * step + 180) * 6, column = std::floor(x);
        const int left = (int(column) % kColumns + kColumns) % kColumns;
        out[i] = line[left] + float(x - column) * (line[left + 1] - line[left]);
    }
}

World::Point Borders::Line::low() const { return {float((x + west) / packed::kBorderSteps), float((y + south) / packed::kBorderSteps)}; }
World::Point Borders::Line::high() const { return {float((x + east) / packed::kBorderSteps), float((y + north) / packed::kBorderSteps)}; }

Borders::Borders(std::string_view data) {
    const Span<std::uint32_t> counts = take_array<std::uint32_t>(data);
    const Span<Line> all = take_array<Line>(data);
    points_ = take_array<std::uint8_t>(data);
    std::size_t first = 0;
    if (counts.size != kKinds) throw std::runtime_error("sınır dosyası bozuk");
    for (int kind = 0; kind < kKinds; first += counts[kind++]) lines_[kind] = {all.data + first, counts[kind]};
    if (first != all.size) throw std::runtime_error("sınır dosyası bozuk");
}

// En ince ayrıntı 1/1600 derecedir (haritanın en yakın ölçeğinde yarım piksel); her 32 basamakta iki katına çıkar.
int Borders::level(float detail) { return std::clamp(int(std::floor(std::log2(detail * 1600) * 32)), 0, packed::kAlways - 1); }

std::size_t Borders::points(const Line& line, int level, World::Point* out) const {
    std::int32_t x = line.x, y = line.y;
    const std::uint8_t* at = points_.data + line.at;
    auto step = [&at] {
        const std::int8_t value = std::int8_t(*at++);
        if (value != packed::kEscape) return std::int32_t(value);
        at += 2;
        return std::int32_t(std::int16_t(at[-2] | at[-1] << 8));
    };
    auto point = [&] { return World::Point{float(x / packed::kBorderSteps), float(y / packed::kBorderSteps)}; };
    std::size_t count = 0;
    out[count++] = point();
    for (unsigned i = 1; i < line.count; ++i) {
        const int importance = *at++;
        x += step(), y += step();
        if (importance >= level) out[count++] = point();
    }
    return count;
}

}  // namespace vakit
