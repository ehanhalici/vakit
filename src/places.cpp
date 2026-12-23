#include "places.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace vakit {
namespace {

constexpr double kDegree = 0.017453292519943295;  // radyan
constexpr double kEarthRadiusKm = 6371;

std::vector<std::string_view> split(std::string_view line, char separator) {
    std::vector<std::string_view> fields;
    for (;;) {
        std::size_t end = line.find(separator);
        fields.push_back(line.substr(0, end));
        if (end == std::string_view::npos) return fields;
        line.remove_prefix(end + 1);
    }
}

// std::from_chars'ın ondalıklı sürümü bazı Android kitaplıklarında yok.
double parse_decimal(std::string_view text) {
    bool negative = !text.empty() && text[0] == '-';
    double value = 0, scale = 0;
    for (char c : text.substr(negative)) {
        if (c == '.') {
            scale = 1;
        } else {
            value = value * 10 + (c - '0');
            scale *= 10;
        }
    }
    if (scale > 0) value /= scale;
    return negative ? -value : value;
}

int parse_integer(std::string_view text) {
    int value = 0;
    std::from_chars(text.data(), text.data() + text.size(), value);
    return value;
}

// Küçük harf, aksansız. U+00C0-U+017F dışındaki harfler olduğu gibi kalır.
void append_plain(std::string& out, std::string_view text) {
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

int cell(int latitude, int longitude) { return (latitude + 90) * 360 + (longitude + 540) % 360; }

template <class T>
T take(std::string_view& data) {  // küçük uçlu; hedef platformların hepsi öyle
    T value;
    if (data.size() < sizeof value) throw std::runtime_error("harita dosyası eksik");
    std::memcpy(&value, data.data(), sizeof value);
    data.remove_prefix(sizeof value);
    return value;
}

// Çift-tek kuralı; ülke delikleri de halka olduğundan kendiliğinden düşer.
void bound(const std::vector<World::Point>& points, World::Point& low, World::Point& high) {
    low = high = points[0];
    for (const World::Point& p : points) {
        low = {std::min(low.longitude, p.longitude), std::min(low.latitude, p.latitude)};
        high = {std::max(high.longitude, p.longitude), std::max(high.latitude, p.latitude)};
    }
}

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

double distance_km(double latitude1, double longitude1, double latitude2, double longitude2) {
    double a = std::sin((latitude2 - latitude1) * kDegree / 2);
    double b = std::sin((longitude2 - longitude1) * kDegree / 2);
    double h = a * a + std::cos(latitude1 * kDegree) * std::cos(latitude2 * kDegree) * b * b;
    return 2 * kEarthRadiusKm * std::asin(std::sqrt(std::min(1.0, h)));
}

Places::Places(std::string data) : data_(std::move(data)), cells_(181 * 360) {
    std::string_view rest = data_;
    auto line = [&rest] {
        std::size_t end = rest.find('\n');
        std::string_view text = rest.substr(0, end);
        rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
        return text;
    };
    std::vector<std::string_view> zones = split(line(), '\t'), regions = split(line(), '\t');
    for (std::string_view country : split(line(), '\t')) {
        if (country.size() < 3) throw std::runtime_error("yer dosyası bozuk");
        countries_.push_back({country.substr(0, 2), country.substr(3)});
    }
    while (!rest.empty()) {
        std::vector<std::string_view> f = split(line(), '\t');
        if (f.size() != 9) throw std::runtime_error("yer dosyası bozuk");
        Place place{f[0], f[1], regions.at(parse_integer(f[3])), zones.at(parse_integer(f[4])), f[2],
                    {parse_decimal(f[5]), parse_decimal(f[6]), parse_decimal(f[7])},
                    parse_integer(f[8])};
        cells_[cell(int(std::floor(place.location.latitude)), int(std::floor(place.location.longitude)))]
            .push_back(int(places_.size()));
        Key key{" ", 0, 0};
        append_plain(key.text, place.name);
        key.other = key.text.size() - 1;
        append_plain(key.text, place.other_name);
        key.names = key.text.size() - 1;
        append_plain(key.text, place.region);
        append_plain(key.text, country_name(place.country));
        places_.push_back(place);
        keys_.push_back(std::move(key));
    }
}

std::string_view Places::country_name(std::string_view code) const {
    auto found = std::lower_bound(countries_.begin(), countries_.end(), code,
                                  [](const auto& country, std::string_view c) { return country.first < c; });
    return found != countries_.end() && found->first == code ? found->second : std::string_view{};
}

const Place* Places::nearest(double latitude, double longitude, std::string_view country) const {
    const int row = int(std::floor(latitude)), column = int(std::floor(longitude));
    const Place* best = nullptr;
    double best_distance = std::numeric_limits<double>::max();
    auto visit = [&](int r, int c) {
        for (int i : cells_[cell(r, c)]) {
            const Place& place = places_[i];
            if (!country.empty() && place.country != country) continue;
            double distance = distance_km(latitude, longitude, place.location.latitude,
                                          place.location.longitude);
            if (distance < best_distance) best = &place, best_distance = distance;
        }
    };
    for (int radius = 0; radius <= 180; ++radius) {
        for (int r = std::max(row - radius, -90); r <= std::min(row + radius, 90); ++r) {
            bool edge = std::abs(r - row) == radius;
            for (int c = -radius; c <= radius; c += edge || radius == 0 ? 1 : 2 * radius) {
                visit(r, column + c);
            }
        }
        // Halkanın dışındaki her yer en az bu kadar uzaktadır. Boylam farkı kutba doğru
        // kısaldığından en kısa yol, halkanın kutba yakın ucundaki enlemden ölçülür.
        double top = std::min(90.0, std::fabs(latitude) + radius + 1);
        double across = radius < 180 ? std::asin(std::cos(top * kDegree) *
                                                 std::sin(std::min(90, radius) * kDegree)) / kDegree : 180;
        if (best && best_distance < std::min<double>(radius, across) * kDegree * kEarthRadiusKm) break;
    }
    return best;
}

std::vector<const Place*> Places::search(std::string_view text, std::size_t limit) const {
    std::string plain(1, ' ');
    append_plain(plain, text);
    std::vector<std::string> words;
    for (std::size_t start = 0, end; (end = plain.find(' ', start + 1)) != std::string::npos; start = end) {
        words.push_back(plain.substr(start, end - start));  // baştaki boşluk sözcük başını arar
    }
    if (words.empty()) return {};
    std::vector<const Place*> found[3];  // adı tam uyan, adında geçen, yalnız bölgesi uyan
    for (std::size_t i = 0; i < places_.size(); ++i) {
        const Key& key = keys_[i];
        if (!std::all_of(words.begin(), words.end(), [&](const std::string& word) {
                return key.text.find(word) != std::string::npos;
            })) continue;
        int tier = key.text.find(words[0]) >= key.names ? 2
                   : key.text.compare(0, plain.size(), plain) == 0 ||
                             key.text.compare(key.other, plain.size(), plain) == 0 ? 0 : 1;
        if (found[tier].size() < limit) found[tier].push_back(&places_[i]);
        if (found[0].size() == limit) break;
    }
    for (int tier : {1, 2}) found[0].insert(found[0].end(), found[tier].begin(), found[tier].end());
    if (found[0].size() > limit) found[0].resize(limit);
    return found[0];
}

World::World(std::string map, std::string_view elevation) : map_(std::move(map)) {
    std::string_view rest = map_;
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
        bound(ring.points, ring.low, ring.high);
    }
    elevation_.resize(std::size_t(kRows) * kColumns);
    if (elevation.size() != elevation_.size() * 2) throw std::runtime_error("rakım dosyası eksik");
    std::memcpy(elevation_.data(), elevation.data(), elevation.size());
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

Borders::Borders(std::string_view data) {
    constexpr double kSteps = 5000;  // derece başına adım
    lines_.resize(take<std::uint32_t>(data));
    for (Line& line : lines_) {
        int kind = take<std::uint8_t>(data);
        std::size_t count = take<std::uint16_t>(data);
        if (kind > int(Kind::Lake) || count < 2) throw std::runtime_error("sınır dosyası bozuk");
        line.kind = Kind(kind);
        line.points.reserve(count);
        std::int32_t x = take<std::int32_t>(data), y = take<std::int32_t>(data);
        line.points.push_back({float(x / kSteps), float(y / kSteps)});
        while (line.points.size() < count) {
            x += take<std::int16_t>(data);
            y += take<std::int16_t>(data);
            line.points.push_back({float(x / kSteps), float(y / kSteps)});
        }
        bound(line.points, line.low, line.high);
    }
}

}  // namespace vakit
