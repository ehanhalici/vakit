// Saat dilimi okuyucusunu, işletim sisteminin güncel tz veritabanıyla karşılaştırır.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <random>

#include "../src/places.hpp"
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

// 64 bitlik bölümünde tek fark bulunan en küçük TZif dosyası
std::string tiny_tzif(int hours, const std::string& rule) {
    const std::string header = std::string("TZif2") + std::string(15, '\0'), counts(16, '\0'), one("\0\0\0\1", 4);
    const int seconds = hours * 3600;
    std::string type;
    for (int shift : {24, 16, 8, 0}) type += char(seconds >> shift & 0xFF);
    type += std::string(2, '\0');
    const std::string part = header + counts + one + one + type + std::string(1, '\0');
    return part + part + "\n" + rule + "\n";
}

// Hangi listenin seçildiği; sisteminki uydurmadır, İstanbul'u UTC+9 gösterir.
void test_choice(const std::string& zones) {
    const double now = at(2026, 12, 24, 12);
    auto offset = [&](const std::string& version, const std::string& content, const char* name = "Europe/Istanbul") {
        const ZoneList list(zones, {version, [content](const std::string& asked) { return asked == "Europe/Istanbul" ? content : std::string(); }});
        return list.find(name).offset(now) / 3600;
    };
    const std::string nine = tiny_tzif(9, "<+09>-9");
    const ZoneList alone(zones, SystemZones{});
    const std::string own = alone.version();
    check(own.size() == 5 && !alone.from_system(), "programın sürümü okunur: '%s'", own.c_str());
    check(offset("2099a", nine) == 9, "sisteminki yeniyse o kullanılır");
    check(offset(own + "a", nine) == 9 && offset(own.substr(0, 4) + "z", nine) == 9, "aynı yılın sonraki sürümü yenidir");
    check(offset("2017b", nine) == 3, "sisteminki eskiyse programınki kullanılır");
    check(offset(own, nine) == 3 && offset("", nine) == 3, "eşitse veya sistemde yoksa programınki kullanılır");
    check(offset("2099a", tiny_tzif(9, "")) == 9, "kuralsız dosyada son fark sürer");
    check(offset("2099a", nine, "America/New_York") == -5, "sistemde bulunmayan yer programdan okunur");
    check(offset("2099a", nine, "Etc/GMT-3") == 3, "sabit farklar aranmaz");
    for (std::size_t size = 0; size < nine.size(); ++size) {
        check(offset("2099a", nine.substr(0, size)) == 3, "yarım dosyada (%zu bayt) programınki kullanılır", size);
    }
    // Rastgele bozulan dosya hata verebilir ama çökmemeli.
    std::mt19937 random(2);
    for (int i = 0; i < 20000; ++i) {
        std::string broken = nine;
        for (int j = 0; j < 3; ++j) broken[random() % broken.size()] = char(random());
        try { TimeZone::from_tzif(broken).offset(now); } catch (const std::runtime_error&) {}
    }
}

// Cihazın gerçek listesindeki her dilim okunabilmeli.
void test_device(const std::string& zones, const std::vector<std::string>& names) {
    const SystemZones system = system_zones();
    const ZoneList chosen(zones);
    std::printf("  Sistemin listesi: %s; kullanılan: %s (%s)\n", system.version.empty() ? "yok" : system.version.c_str(),
                chosen.version().c_str(), chosen.from_system() ? "sistemin" : "programın");
    if (system.version.empty()) return;
    int read = 0, different = 0;
    for (const std::string& name : names) {
        const std::string content = system.read(name);
        if (content.empty() || name.rfind("Etc/GMT", 0) == 0) continue;
        const TimeZone theirs = TimeZone::from_tzif(content), ours(zones, name);
        ++read;
        bool same = true;
        for (double time = at(1970, 1, 1, 0); time < at(2100, 1, 1, 0); time += 5 * 86400) same &= theirs.offset(time) == ours.offset(time);
        different += !same;
    }
    std::printf("  %d dilim okundu, %d tanesi programınkinden farklı\n", read, different);
    check(read > 300, "sistemin listesi okunur");
    if (system.version == ZoneList(zones, {}).version()) check(different == 0, "aynı sürümde fark olmaz");
}

// Yalnız bilgisayarda ve sistemin listesi aynı sürümdeyse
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
    const std::string zones = read_file("data/zones.tsv"), places = read_file("data/places.bin");
    test_known(zones);
    std::vector<std::string> names;
    const Places list(places);
    for (std::string_view name : list.zones()) if (!name.empty()) names.emplace_back(name);
    check(names.size() > 300, "yer listesindeki saat dilimleri");
    for (const std::string& name : names) TimeZone(zones, name);  // hepsi bulunur ve okunur
    test_choice(zones);
    test_device(zones, names);
#ifndef __ANDROID__
    // Sürümler ayrıysa kurallar da ayrı olabilir; o zaman kıyas bir şey söylemez.
    if (system_zones().version == ZoneList(zones, {}).version()) test_system(zones, names);
    else std::printf("  Sistemin sürümü başka; karşılaştırma atlandı\n");
#endif
    return report("test_timezone");
}
