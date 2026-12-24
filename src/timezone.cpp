#include "timezone.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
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

}  // namespace vakit
