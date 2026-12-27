#include "timezone.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <memory>
#include <stdexcept>

#include "sun.hpp"

namespace vakit {
namespace {

constexpr double kDay = 86400;

// Metni baştan tüketen küçük okuyucu; biçim bozuksa hata fırlatır.
struct Reader {
    std::string_view text;

    bool take(char c) {
        if (text.empty() || text[0] != c) return false;
        text.remove_prefix(1);
        return true;
    }
    void expect(char c) {
        if (!take(c)) throw std::runtime_error("saat dilimi verisi bozuk");
    }
    template <class Integer = int>
    Integer number() {
        take('+');
        Integer value{};
        auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc()) throw std::runtime_error("saat dilimi verisi bozuk");
        text.remove_prefix(end - text.data());
        return value;
    }
    std::string_view until(char c) {
        const std::size_t end = std::min(text.find(c), text.size());
        std::string_view field = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        return field;
    }
    // [+-]ss[:dd[:ss]]
    int clock() {
        const bool negative = !text.empty() && text[0] == '-';
        int seconds = std::abs(number()) * 3600;
        if (take(':')) seconds += number() * 60;
        if (take(':')) seconds += number();
        return negative ? -seconds : seconds;
    }
    // "EST" veya "<+03>"
    void name() {
        if (take('<')) {
            until('>');
        } else {
            while (!text.empty() && std::isalpha(static_cast<unsigned char>(text[0]))) text.remove_prefix(1);
        }
    }
};

// 4 veya 8 baytlık işaretli sayı
std::int64_t big_endian(std::string_view bytes) {
    std::uint64_t value = 0;
    for (char byte : bytes) value = value << 8 | static_cast<unsigned char>(byte);
    return bytes.size() == 4 ? std::int32_t(std::uint32_t(value)) : std::int64_t(value);
}

// "tzdata2017b" veya "# version 2026e" içindeki sürüm; yoksa boş. Sürümler harf sırasıyla karşılaştırılır.
std::string find_version(std::string_view text) {
    auto digit = [&](std::size_t i) { return i < text.size() && text[i] >= '0' && text[i] <= '9'; };
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (!digit(at)) continue;
        std::size_t end = at;
        while (digit(end)) ++end;
        if (end - at != 4) return {};
        while (end < text.size() && text[end] >= 'a' && text[end] <= 'z') ++end;
        return end - at > 4 ? std::string(text.substr(at, end - at)) : std::string();
    }
    return {};
}

// Dosyanın içeriği, en çok `limit` bayt; okunamazsa boş.
std::string read_file(const std::string& path, std::size_t limit = 1 << 22) {
    std::ifstream file(path, std::ios::binary);
    std::string content;
    char part[4096];
    while (content.size() < limit && file) {
        file.read(part, std::streamsize(std::min(sizeof part, limit - content.size())));
        content.append(part, std::size_t(file.gcount()));
    }
    return content;
}

// Android bütün dilimleri tek dosyada tutar: "tzdata2017b", dizinin ve verinin yeri, sonra
// 52 baytlık satırlar (40 bayt ad, verideki yeri, uzunluğu, boş).
std::string read_bundle(std::string_view bundle, std::string_view name) {
    if (bundle.size() < 24) return {};
    auto number = [&](std::size_t at) { return std::size_t(std::uint32_t(big_endian(bundle.substr(at, 4)))); };
    const std::size_t index = number(12), data = number(16);
    if (index > data || data > bundle.size()) return {};
    for (std::size_t at = index; at + 52 <= data; at += 52) {
        const std::string_view field = bundle.substr(at, 40);
        if (field.substr(0, field.find('\0')) != name) continue;
        const std::size_t start = data + number(at + 40), length = number(at + 44);
        return start <= bundle.size() && length <= bundle.size() - start ? std::string(bundle.substr(start, length)) : std::string();
    }
    return {};
}

}  // namespace

TimeZone::TimeZone(std::string_view zones, std::string_view name) {
    if (constexpr std::string_view fixed = "Etc/GMT"; name.substr(0, fixed.size()) == fixed) {
        if (name.size() > fixed.size()) first_ = -3600 * Reader{name.substr(fixed.size())}.number();
        standard_ = first_;
        return;
    }
    const std::string key = "\n" + std::string(name) + "\t";
    const std::size_t found = zones.find(key);
    if (found == std::string_view::npos) throw std::runtime_error("bilinmeyen saat dilimi: " + std::string(name));
    Reader line{zones.substr(found + key.size())};
    line.text = line.text.substr(0, line.text.find('\n'));

    Reader rule{line.until('\t')};
    first_ = line.number();
    line.expect('\t');
    while (!line.text.empty()) {
        const auto time = line.number<long long>();
        line.expect(':');
        transitions_.push_back({double(time), line.number()});
        line.take(' ');
    }

    read_rule(rule.text);
}

TimeZone TimeZone::from_tzif(std::string_view data) {
    auto broken = [] { return std::runtime_error("saat dilimi dosyası bozuk"); };
    auto take = [&](std::size_t bytes) {
        if (bytes > data.size()) throw broken();
        const std::string_view part = data.substr(0, bytes);
        data.remove_prefix(bytes);
        return part;
    };
    struct Header {
        char version;
        std::size_t universal, standard, leaps, times, types, letters;
    };
    auto header = [&] {
        const std::string_view text = take(44);
        if (text.substr(0, 4) != "TZif") throw broken();
        auto count = [&](int i) { return std::size_t(std::uint32_t(big_endian(text.substr(20 + 4 * i, 4)))); };
        return Header{text[4], count(0), count(1), count(2), count(3), count(4), count(5)};
    };
    const Header old = header();  // 32 bitlik bölüm atlanır
    if (old.version < '2') throw broken();
    take(old.times * 5 + old.types * 6 + old.letters + old.leaps * 8 + old.standard + old.universal);
    const Header h = header();
    const std::string_view times = take(h.times * 8), indices = take(h.times), types = take(h.types * 6);
    take(h.letters + h.leaps * 12 + h.standard + h.universal);
    if (h.types == 0 || data.size() < 2 || data.front() != '\n' || data.find('\n', 1) == std::string_view::npos) throw broken();

    auto type = [&](std::size_t i) {
        if (i >= h.types) throw broken();
        return int(big_endian(types.substr(i * 6, 4)));
    };
    TimeZone zone;
    zone.first_ = type(0);
    for (std::size_t i = 0; i < h.times; ++i) {
        zone.transitions_.push_back({double(big_endian(times.substr(i * 8, 8))), type(static_cast<unsigned char>(indices[i]))});
        if (i > 0 && zone.transitions_[i].time <= zone.transitions_[i - 1].time) throw broken();
    }
    const std::string_view rule = data.substr(1, data.find('\n', 1) - 1);
    if (rule.empty()) zone.standard_ = h.times ? zone.transitions_.back().offset : zone.first_;
    else zone.read_rule(rule);
    return zone;
}

void TimeZone::read_rule(std::string_view text) {
    Reader rule{text};
    // POSIX TZ: farkların işareti terstir, yaz saati belirtilmezse bir saattir.
    rule.name();
    standard_ = -rule.clock();
    if (rule.text.empty()) return;
    has_summer_ = true;
    rule.name();
    summer_ = !rule.text.empty() && rule.text[0] != ',' ? -rule.clock() : standard_ + 3600;
    for (Rule* side : {&start_, &end_}) {
        rule.expect(',');
        if (rule.take('M')) {
            side->month = rule.number();
            rule.expect('.');
            side->week = rule.number();
            rule.expect('.');
            side->day = rule.number();
        } else {
            side->kind = rule.take('J') ? 'J' : 'n';
            side->day = rule.number();
        }
        if (rule.take('/')) side->seconds = rule.clock();
    }
}

double TimeZone::moment(const Rule& rule, int year) {
    const double january = unix_time({year, 1, 1});
    if (rule.kind == 'n') return january + rule.day * kDay + rule.seconds;
    if (rule.kind == 'J') {  // 29 Şubat sayılmaz
        const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
        return january + (rule.day - 1 + (leap && rule.day > 59)) * kDay + rule.seconds;
    }
    const double first = unix_time({year, rule.month, 1});
    const double next = rule.month == 12 ? unix_time({year + 1, 1, 1}) : unix_time({year, rule.month + 1, 1});
    const int weekday = ((int(std::floor(first / kDay)) + 4) % 7 + 7) % 7;  // pazar 0; 1.1.1970 perşembe
    double day = first + ((rule.day - weekday + 7) % 7 + (rule.week - 1) * 7) * kDay;
    while (day >= next) day -= 7 * kDay;  // 5. hafta, ayın sonuncusudur
    return day + rule.seconds;
}

int TimeZone::by_rule(double time) const {
    if (!has_summer_) return standard_;
    const int year = utc_date(time + standard_).year;
    const double start = moment(start_, year) - standard_, end = moment(end_, year) - summer_;
    // Güney yarımkürede yaz, yılbaşını aşar.
    const bool summer = start < end ? time >= start && time < end : time >= start || time < end;
    return summer ? summer_ : standard_;
}

double TimeZone::offset(double time) const {
    auto next = std::upper_bound(transitions_.begin(), transitions_.end(), time,
                                 [](double t, const Transition& transition) { return t < transition.time; });
    if (next == transitions_.end()) return by_rule(time);
    return next == transitions_.begin() ? first_ : std::prev(next)->offset;
}

double TimeZone::from_local(double local) const {
    const double before = offset(local - kDay), after = offset(local + kDay);
    if (offset(local - before) == before) return local - before;
    if (offset(local - after) == after) return local - after;
    return local - before;
}

SystemZones system_zones() {
    SystemZones best;
    // Android: güncellenen modül, sonra sistemle gelen
    for (const char* path : {"/apex/com.android.tzdata/etc/tz/tzdata", "/system/usr/share/zoneinfo/tzdata"}) {
        const std::string version = find_version(read_file(path, 12));
        if (version <= best.version) continue;
        best = {version, [bundle = std::make_shared<const std::string>(read_file(path))](const std::string& name) {
                    return read_bundle(*bundle, name);
                }};
    }
    // Linux ve macOS: her dilim ayrı dosya; sürüm tzdata.zi'nin ilk satırında veya +VERSION'da
    for (const std::string folder : {"/usr/share/zoneinfo/", "/etc/zoneinfo/"}) {
        for (const char* file : {"tzdata.zi", "+VERSION"}) {
            const std::string version = find_version(read_file(folder + file, 32));
            if (version <= best.version) continue;
            best = {version, [folder](const std::string& name) { return read_file(folder + name); }};
        }
    }
    return best;
}

ZoneList::ZoneList(std::string zones, SystemZones system)
    : zones_(std::move(zones)), version_(find_version(std::string_view(zones_).substr(0, zones_.find('\n')))) {
    if (system.version > version_) version_ = std::move(system.version), system_ = std::move(system.read);
}

TimeZone ZoneList::find(const std::string& name) const {
    if (system_ && name.rfind("Etc/GMT", 0) != 0) {
        try {
            return TimeZone::from_tzif(system_(name));
        } catch (const std::runtime_error&) {  // NOLINT(bugprone-empty-catch): sistemdeki bozuksa pakettekine düşülür
        }
    }
    return TimeZone(zones_, name);
}

}  // namespace vakit
