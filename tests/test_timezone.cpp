// Saat dilimi okuyucusunu, işletim sisteminin güncel tz veritabanıyla karşılaştırır.
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <random>

#include "../src/sun.hpp"
#include "../src/timezone.hpp"
#include "check.hpp"

using namespace vakit;

namespace {

std::string read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream content;
    content << file.rdbuf();
    return content.str();
}

double at(int year, int month, int day, double hour) { return unix_time({year, month, day}) + hour * 3600; }

// Yayımlanmış kurallardan bilinen anlar
void test_known(const std::string& zones) {
    const TimeZone istanbul(zones, "Europe/Istanbul"), york(zones, "America/New_York"), apia(zones, "Pacific/Apia"),
        kathmandu(zones, "Asia/Kathmandu"), sydney(zones, "Australia/Sydney");
    check(istanbul.offset(at(2026, 12, 24, 12)) == 3 * 3600, "İstanbul kışın UTC+3");
    check(istanbul.offset(at(2015, 12, 24, 12)) == 2 * 3600, "İstanbul 2015 kışında UTC+2");
    check(kathmandu.offset(at(2026, 1, 1, 0)) == 5.75 * 3600, "Katmandu UTC+5:45");
    check(sydney.offset(at(2090, 1, 1, 0)) == 11 * 3600, "Sidney 2090 yazında UTC+11");
    check(sydney.offset(at(2090, 7, 1, 0)) == 10 * 3600, "Sidney 2090 kışında UTC+10");
    check(apia.offset(at(2011, 12, 31, 12)) - apia.offset(at(2011, 12, 29, 12)) == 24 * 3600, "Samoa 30 Aralık 2011'i atladı");
    // 8 Mart 2026, 02:30 New York'ta yoktur; 1 Kasım 2026, 01:30 iki kez yaşanır.
    check(york.from_local(at(2026, 3, 8, 2.5)) == at(2026, 3, 8, 7.5), "atlanan saat ileri alınır");
    check(york.from_local(at(2026, 11, 1, 1.5)) == at(2026, 11, 1, 5.5), "yinelenen saatin ilki");
    check(TimeZone(zones, "Etc/GMT-3").offset(0) == 3 * 3600 && TimeZone(zones, "Etc/GMT+11").offset(0) == -11 * 3600 &&
          TimeZone(zones, "Etc/GMT+0").offset(0) == 0 && TimeZone().offset(0) == 0, "sabit farklar");
    bool thrown = false;
    try { TimeZone(zones, "Europe/Yok"); } catch (const std::runtime_error&) { thrown = true; }
    check(thrown, "bilinmeyen ad hata verir");
}

// Telefonların kendi verisi eski olabildiğinden yalnız bilgisayarda
void test_system(const std::string& zones, const std::vector<std::string>& names) {
    std::mt19937 random(1);
    std::uniform_real_distribution<double> moments(at(1900, 1, 1, 0), at(2100, 1, 1, 0));
    for (const std::string& name : names) {
        const TimeZone zone(zones, name);
        setenv("TZ", name.c_str(), 1);
        tzset();
        auto compare = [&](double time) {
            const time_t whole = time_t(std::floor(time));
            const long expected = localtime(&whole)->tm_gmtoff;
            check(zone.offset(double(whole)) == expected, "%s, %lld: %.0f yerine %ld", name.c_str(), (long long)whole,
                  zone.offset(double(whole)), expected);
            const double back = zone.from_local(double(whole) + expected);
            check(back == double(whole) || zone.offset(back) != zone.offset(double(whole)), "%s, %lld: geri dönüş", name.c_str(), (long long)whole);
        };
        for (int i = 0; i < 1000; ++i) compare(moments(random));
        // Her saatin değiştiği anlar: gün gün tarayıp değişimi saniyesine kadar daralt
        for (double day = at(1965, 1, 1, 0); day < at(2100, 1, 1, 0); day += 86400) {
            if (zone.offset(day) == zone.offset(day + 86400)) continue;
            double low = day, high = day + 86400;
            while (high - low > 1) {
                const double middle = std::floor((low + high) / 2);
                (zone.offset(middle) == zone.offset(day) ? low : high) = middle;
            }
            for (double time : {low, high}) compare(time);
        }
    }
}

}  // namespace

int main() {
    const std::string zones = read_file("data/zones.tsv"), places = read_file("data/places.tsv");
    test_known(zones);
    std::vector<std::string> names;
    for (const std::string& name : split(places.substr(0, places.find('\n')), '\t')) if (!name.empty()) names.push_back(name);
    check(names.size() > 300, "yer listesindeki saat dilimleri");
    for (const std::string& name : names) TimeZone(zones, name);  // hepsi bulunur ve okunur
#ifndef __ANDROID__
    test_system(zones, names);
#endif
    return report("test_timezone");
}
