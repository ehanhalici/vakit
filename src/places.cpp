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

void split(std::string_view line, char separator, std::vector<std::string_view>& fields) {
    fields.clear();
    for (;;) {
        std::size_t end = line.find(separator);
        fields.push_back(line.substr(0, end));
        if (end == std::string_view::npos) return;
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


template <class T>
T take(std::string_view& data) {  // küçük uçlu; hedef platformların hepsi öyle
    T value;
    if (data.size() < sizeof value) throw std::runtime_error("harita dosyası eksik");
    std::memcpy(&value, data.data(), sizeof value);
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

void unit_vector(double latitude, double longitude, float* out) {
    double phi = latitude * kDegree, lambda = longitude * kDegree;
    out[0] = float(std::cos(phi) * std::cos(lambda));
    out[1] = float(std::cos(phi) * std::sin(lambda));
    out[2] = float(std::sin(phi));
}

// Douglas-Peucker: her noktaya, çizgi kaç derecelik sapmayla sadeleştirilirse atılacağını
// yazar. Uçların değeri sonsuzdur.
void find_detail(const World::Point* points, std::size_t count, float* detail) {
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

double distance_km(double latitude1, double longitude1, double latitude2, double longitude2) {
    double a = std::sin((latitude2 - latitude1) * kDegree / 2);
    double b = std::sin((longitude2 - longitude1) * kDegree / 2);
    double h = a * a + std::cos(latitude1 * kDegree) * std::cos(latitude2 * kDegree) * b * b;
    return 2 * kEarthRadiusKm * std::asin(std::sqrt(std::min(1.0, h)));
}

Places::Places(std::string data) : data_(std::move(data)) {
    std::string_view rest = data_;
    auto line = [&rest] {
        std::size_t end = rest.find('\n');
        std::string_view text = rest.substr(0, end);
        rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
        return text;
    };
    std::vector<std::string_view> zones, regions, f;
    split(line(), '\t', zones);
    split(line(), '\t', regions);
    split(line(), '\t', f);
    for (std::string_view country : f) {
        if (country.size() < 3) throw std::runtime_error("yer dosyası bozuk");
        countries_.push_back({country.substr(0, 2), country.substr(3)});
    }
    const std::size_t count = std::count(rest.begin(), rest.end(), '\n') + 1;
    places_.reserve(count), keys_.reserve(count + 1), plain_.reserve(rest.size());
    auto add_key = [&] { keys_.push_back({std::uint32_t(plain_.size()), 0, 0}); };
    while (!rest.empty()) {
        split(line(), '\t', f);
        if (f.size() != 9) throw std::runtime_error("yer dosyası bozuk");
        Place place{f[0], f[1], regions.at(parse_integer(f[3])), zones.at(parse_integer(f[4])), f[2],
                    {parse_decimal(f[5]), parse_decimal(f[6]), parse_decimal(f[7])},
                    parse_integer(f[8])};
        add_key();
        Key& key = keys_.back();
        auto length = [&] { return std::uint16_t(plain_.size() - key.start - 1); };
        plain_ += ' ';
        append_plain(plain_, place.name);
        key.other = length();
        append_plain(plain_, place.other_name);
        key.names = length();
        append_plain(plain_, place.region);
        append_plain(plain_, country_name(place.country));
        places_.push_back(place);
    }
    add_key();
    plain_.shrink_to_fit();

    tree_.reserve(places_.size());
    std::map<std::string_view, std::vector<Node>> countries;
    for (const Place& place : places_) {
        Node node{{}, int(tree_.size())};
        unit_vector(place.location.latitude, place.location.longitude, node.position);
        tree_.push_back(node);
        countries[place.country].push_back(node);
    }
    build(tree_.data(), tree_.data() + tree_.size(), 0);
    country_trees_.reserve(places_.size());
    for (auto& [code, nodes] : countries) {
        build(nodes.data(), nodes.data() + nodes.size(), 0);
        country_ranges_[code] = {int(country_trees_.size()), int(country_trees_.size() + nodes.size())};
        country_trees_.insert(country_trees_.end(), nodes.begin(), nodes.end());
    }
}

void Places::build(Node* first, Node* last, int axis) {
    if (last - first < 2) return;
    Node* middle = first + (last - first) / 2;
    std::nth_element(first, middle, last, [axis](const Node& a, const Node& b) { return a.position[axis] < b.position[axis]; });
    build(first, middle, (axis + 1) % 3);
    build(middle + 1, last, (axis + 1) % 3);
}

// `best`, bulunan en yakın yerin kiriş uzunluğunun karesidir.
void Places::search(const Node* first, const Node* last, int axis, const float* target, float& best, int& place) {
    if (first == last) return;
    const Node* middle = first + (last - first) / 2;
    float distance = 0;
    for (int i = 0; i < 3; ++i) {
        distance += (middle->position[i] - target[i]) * (middle->position[i] - target[i]);
    }
    if (distance < best) best = distance, place = middle->place;
    const float side = target[axis] - middle->position[axis];
    const int next = (axis + 1) % 3;
    if (side < 0) search(first, middle, next, target, best, place);
    else search(middle + 1, last, next, target, best, place);
    if (side * side >= best) return;
    if (side < 0) search(middle + 1, last, next, target, best, place);
    else search(first, middle, next, target, best, place);
}

std::string_view Places::country_name(std::string_view code) const {
    auto found = std::lower_bound(countries_.begin(), countries_.end(), code,
                                  [](const auto& country, std::string_view c) { return country.first < c; });
    return found != countries_.end() && found->first == code ? found->second : std::string_view{};
}

const Place* Places::nearest(double latitude, double longitude, std::string_view country) const {
    const Node *first = tree_.data(), *last = first + tree_.size();
    if (!country.empty()) {
        auto found = country_ranges_.find(country);
        if (found == country_ranges_.end()) return nullptr;
        first = country_trees_.data() + found->second.first;
        last = country_trees_.data() + found->second.second;
    }
    float target[3], best = std::numeric_limits<float>::max();
    unit_vector(latitude, longitude, target);
    int place = -1;
    search(first, last, 0, target, best, place);
    return place < 0 ? nullptr : &places_[place];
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
        const std::string_view name = std::string_view(plain_).substr(key.start, keys_[i + 1].start - key.start);
        if (!std::all_of(words.begin(), words.end(), [&](const std::string& word) {
                return name.find(word) != std::string_view::npos;
            })) continue;
        int tier = name.find(words[0]) >= key.names ? 2
                   : name.compare(0, plain.size(), plain) == 0 ||
                             name.compare(key.other, plain.size(), plain) == 0 ? 0 : 1;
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
        bound(ring.points.data(), ring.points.size(), ring.low, ring.high);
        ring.detail.resize(ring.points.size());
        find_detail(ring.points.data(), ring.points.size(), ring.detail.data());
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
    struct Whole {
        int kind;
        std::size_t first, count;
    };
    std::vector<Whole> wholes(take<std::uint32_t>(data));
    points_.reserve(data.size() / 4);  // nokta başına en az dört bayt
    for (Whole& whole : wholes) {
        whole = {take<std::uint8_t>(data), points_.size(), take<std::uint16_t>(data)};
        if (whole.kind >= kKinds || whole.count < 2) throw std::runtime_error("sınır dosyası bozuk");
        std::int32_t x = take<std::int32_t>(data), y = take<std::int32_t>(data);
        points_.push_back({float(x / kSteps), float(y / kSteps)});
        for (std::size_t i = 1; i < whole.count; ++i) {
            x += take<std::int16_t>(data);
            y += take<std::int16_t>(data);
            points_.push_back({float(x / kSteps), float(y / kSteps)});
        }
    }
    detail_.resize(points_.size());
    for (const Whole& whole : wholes) {
        find_detail(&points_[whole.first], whole.count, &detail_[whole.first]);
        for (std::size_t at = 0; at + 1 < whole.count; at += kLongest - 1) {
            Line line{&points_[whole.first + at], &detail_[whole.first + at], std::min(kLongest, whole.count - at), {}, {}};
            bound(line.points, line.count, line.low, line.high);
            detail_[whole.first + at + line.count - 1] = std::numeric_limits<float>::max();  // sonrakinin de ilk noktası
            lines_[whole.kind].push_back(line);
        }
    }
}

}  // namespace vakit
