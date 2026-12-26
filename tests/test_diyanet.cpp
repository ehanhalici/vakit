// Hesaplanan vakitleri Diyanet'in yayımladığı tablolarla karşılaştırır.
//
// Diyanet kullandığı koordinatları yayımlamıyor; testteki koordinatlar
// GeoNames'ten gelir ve birkaç km farklı olabilir. Birkaç km, yuvarlama sınırındaki
// vakitleri 1 dakika oynatır. Bu payı yöntem hatasından ayırmak için ikinci bir
// ölçüm yapılır: koordinat tek günlerin vakitlerine uydurulur, sonuç yalnızca
// uydurmada kullanılmayan çift günlerde ölçülür.
#include <algorithm>
#include <cmath>

#include "../src/prayer.hpp"
#include "check.hpp"

using namespace vakit;

namespace {

constexpr double kEstimation = 44.385;  // takdirin başladığı enlem

// Fada N'Gourma (Burkina Faso) 0,358° doğudadır; Diyanet 0,358° batı için hesaplıyor ve
// bütün vakitler 3 dakika kayıyor. Boylamın işareti çevrilince fark kalmıyor.
constexpr const char* kWrongLongitude = "12262";

constexpr const char* kPrayers[] = {"imsak", "gunes", "ogle", "ikindi", "aksam", "yatsi"};
constexpr double PrayerTimes::*kFields[] = {&PrayerTimes::imsak,  &PrayerTimes::gunes,
                                            &PrayerTimes::ogle,   &PrayerTimes::ikindi,
                                            &PrayerTimes::aksam,  &PrayerTimes::yatsi};

struct Tally {
    long total = 0, exact = 0, within_one = 0;
    int worst = 0;

    void add(int minutes) {
        ++total;
        exact += minutes == 0;
        within_one += std::abs(minutes) <= 1;
        if (std::abs(minutes) > std::abs(worst)) worst = minutes;
    }
    void add(const Tally& other) {
        total += other.total, exact += other.exact, within_one += other.within_one;
        if (std::abs(other.worst) > std::abs(worst)) worst = other.worst;
    }
    double exact_percent() const { return 100.0 * exact / total; }
    double within_percent() const { return 100.0 * within_one / total; }
};

struct Entry {
    Date date;
    double offset;
    int published[6];  // yerel gün dakikası
};

struct PlaceResult {
    std::map<std::string, Tally> by_year;
    Tally by_prayer[6], all, fitted, old_yatsi;
    int unpublished = 0, wrong_zone_days = 0;
    double shift_km = 0;
};

std::vector<Entry> parse(const std::vector<const Row*>& rows) {
    std::vector<Entry> entries;
    for (const Row* row : rows) {
        const std::string& text = row->at("date");
        Entry entry{{std::stoi(text.substr(0, 4)), std::stoi(text.substr(5, 2)),
                     std::stoi(text.substr(8, 2))},
                    number(*row, "utc_offset") * 60, {}};
        for (int p = 0; p < 6; ++p) {
            const std::string& clock = row->at(kPrayers[p]);
            entry.published[p] = std::stoi(clock.substr(0, 2)) * 60 + std::stoi(clock.substr(3, 2));
        }
        entries.push_back(entry);
    }
    return entries;
}

// Bizim vakit eksi Diyanet'in vakti, saniye.
double difference(const PrayerTimes& times, const Entry& entry, int prayer) {
    double seconds = times.*kFields[prayer] + entry.offset - unix_time(entry.date);
    return std::remainder(seconds - entry.published[prayer] * 60, 86400);
}

int minutes(double seconds) { return int(std::lround(seconds / 60)); }

// Güney yarımkürede alamet oluşmayınca tabloya 00:00 yazılıyor.
bool unpublished(const Location& location, const Entry& entry, int prayer) {
    return location.latitude < -kEstimation && entry.published[0] == 0 &&
           (prayer == 0 || (prayer == 5 && entry.published[5] == 0));
}

// Altı vaktin hepsi tam bir saat kaymışsa fark hesapta değil, tablodaki yaz
// saatindedir (ör. 2021 başında yaz saati uygulamayan Brisbane).
bool wrong_zone(const PrayerTimes& times, const Entry& entry) {
    for (int p = 0; p < 6; ++p) {
        double error = difference(times, entry, p), first = difference(times, entry, 0);
        if (std::abs(std::abs(minutes(error)) - 60) > 1 || error * first < 0) return false;
    }
    return true;
}

// Takdir bölgesinin güneyinde de 16° kullanılan ülkelerde bu kural sonradan geldi: Toronto'nun
// Mayıs 2022 tablosunda yatsı hâlâ 17°. 2023 öncesinin yatsısı 17° ile sınanır.
constexpr int kCurrentRuleYear = 2023;

// Tek günlerde yayımlanan vakitlere en iyi uyan koordinat.
Location fit(Location location, const std::string& country, const std::vector<Entry>& entries) {
    const Location start = location;
    auto cost = [&](const Location& candidate) {
        PrayerCalendar calendar(candidate, country);
        long sum = 0;
        for (size_t i = 1; i < entries.size(); i += 4) {
            auto times = calendar.times(entries[i].date, entries[i].offset);
            if (wrong_zone(*times, entries[i])) continue;
            for (int p = 0; p < 6; ++p) {
                if (unpublished(candidate, entries[i], p)) continue;
                if (p == 5 && entries[i].date.year < kCurrentRuleYear) continue;
                sum += std::abs(minutes(difference(*times, entries[i], p)));
            }
        }
        return sum;
    };
    long best = cost(location);
    for (double step : {0.04, 0.02, 0.01, 0.005, 0.0025}) {
        for (bool improved = true; improved;) {
            improved = false;
            for (auto [north, east] : {std::pair{step, 0.0}, {-step, 0.0}, {0.0, step}, {0.0, -step}}) {
                Location next{location.latitude + north, location.longitude + east};
                if (std::fabs(next.latitude - start.latitude) > 0.15 ||
                    std::fabs(next.longitude - start.longitude) > 0.3) continue;
                long value = cost(next);
                if (value < best) best = value, location = next, improved = true;
            }
        }
    }
    return location;
}

PlaceResult compare(const Row& place, const std::vector<const Row*>& rows) {
    Location location{number(place, "latitude"), number(place, "longitude")};
    if (place.at("id") == kWrongLongitude) location.longitude *= -1;
    const std::string& country = place.at("code");
    auto entries = parse(rows);
    PrayerCalendar calendar(location, country);
    PrayerCalendar by_latitude(location, "");  // ülke kuralı olmadan
    PlaceResult result;
    Location best = fit(location, country, entries);
    PrayerCalendar fitted(best, country);
    result.shift_km = std::hypot((best.latitude - location.latitude) * 111.2,
                                 (best.longitude - location.longitude) * 111.2 *
                                     std::cos(location.latitude * M_PI / 180));
    for (size_t i = 0; i < entries.size(); ++i) {
        const Entry& entry = entries[i];
        auto ours = calendar.times(entry.date, entry.offset);
        if (!ours) {
            check(false, "%s: vakit hesaplanamadı", place.at("name").c_str());
            continue;
        }
        if (wrong_zone(*ours, entry)) {
            ++result.wrong_zone_days;
            continue;
        }
        auto other = i % 2 == 0 ? fitted.times(entry.date, entry.offset) : std::nullopt;
        for (int p = 0; p < 6; ++p) {
            if (unpublished(location, entry, p)) {
                ++result.unpublished;
                continue;
            }
            if (p == 5 && entry.date.year < kCurrentRuleYear) {
                auto old = by_latitude.times(entry.date, entry.offset);
                if (old->yatsi != ours->yatsi) {
                    result.old_yatsi.add(minutes(difference(*old, entry, p)));
                    continue;
                }
            }
            int error = minutes(difference(*ours, entry, p));
            result.by_prayer[p].add(error);
            result.by_year[std::to_string(entry.date.year)].add(error);
            result.all.add(error);
            if (other) result.fitted.add(minutes(difference(*other, entry, p)));
        }
    }
    return result;
}

void print(const std::string& name, const Tally& tally) {
    std::printf("  %-34s %7ld vakit  birebir %6.2f%%  ±1 dk %6.2f%%  en büyük %+d dk\n",
                name.c_str(), tally.total, tally.exact_percent(), tally.within_percent(),
                tally.worst);
}

// Bayram namazı saati, güneş doğduktan sonraki kerahatin bittiği andır.
Tally compare_eids(const std::vector<Row>& places, bool verbose) {
    Tally tally;
    std::map<std::string, const Row*> by_id;
    for (const Row& place : places) by_id[place.at("id")] = &place;
    for (const Row& row : read_csv("tests/data/diyanet_bayram.csv")) {
        const Row& place = *by_id.at(row.at("place"));
        const std::string &date = row.at("date"), &clock = row.at("bayram");
        const Date day{std::stoi(date.substr(0, 4)), std::stoi(date.substr(5, 2)), std::stoi(date.substr(8, 2))};
        const double offset = number(row, "utc_offset") * 60;
        PrayerCalendar calendar({number(place, "latitude"), number(place, "longitude")}, place.at("code"));
        const PrayerTimes times = *calendar.times(day, offset);
        auto minute = [&](double time) { return minutes(time + offset - unix_time(day)); };
        const int published = std::stoi(clock.substr(0, 2)) * 60 + std::stoi(clock.substr(3, 2));
        if (published < minute(times.gunes)) {  // Brisbane 2024: sayfa bayramı güneş doğmadan önce yazıyor
            std::printf("  bayram %s %s %s: güneşten önce, karşılaştırılmadı\n", place.at("name").c_str(), date.c_str(), clock.c_str());
            continue;
        }
        const int error = minute(times.israk) - published;
        if (verbose || std::abs(error) > 1) std::printf("  bayram %s %s %s: %+d dk\n", place.at("name").c_str(), date.c_str(), clock.c_str(), error);
        tally.add(error);
    }
    return tally;
}

}  // namespace

int main(int argc, char**) {
    const bool verbose = argc > 1;
    auto places = read_csv("tests/data/diyanet_places.csv");
    auto rows = read_csv("tests/data/diyanet.csv");
    std::map<std::string, std::vector<const Row*>> by_place;
    for (const Row& row : rows) by_place[row.at("place")].push_back(&row);

    std::vector<PlaceResult> results(places.size());
    parallel_for(places.size(), [&](size_t j) {
        results[j] = compare(places[j], by_place.at(places[j].at("id")));
    });

    std::map<std::string, Tally> by_group, by_year, by_prayer;
    std::map<std::string, Tally> summary;
    Tally old_yatsi;
    int unpublished = 0, wrong_zone_days = 0;
    for (size_t j = 0; j < places.size(); ++j) {
        const Row& place = places[j];
        const PlaceResult& result = results[j];
        bool estimated = std::fabs(number(place, "latitude")) > kEstimation;
        std::string group = place.at("group") == "rule"      ? "kuralın çıkarıldığı yerler"
                            : place.at("group") == "edge"    ? "sınır durumları"
                            : place.at("group") == "country" ? "kalan her ülkeden bir yer"
                                                             : "rasgele yerler";
        by_group[group + (estimated ? ", takdir" : ", 44,4° altı")].add(result.all);
        for (auto& [year, tally] : result.by_year) by_year[year].add(tally);
        for (int p = 0; p < 6; ++p) by_prayer[kPrayers[p]].add(result.by_prayer[p]);
        std::string zone = estimated ? "takdir bölgesi" : "44,4° altı";
        summary[zone + ", GeoNames koordinatı"].add(result.all);
        summary[zone + ", uydurulmuş koordinat"].add(result.fitted);
        old_yatsi.add(result.old_yatsi);
        unpublished += result.unpublished;
        wrong_zone_days += result.wrong_zone_days;
        if (result.wrong_zone_days) {
            std::printf("  %s: %d günde Diyanet tablosu tam 1 saat kaymış, karşılaştırılmadı\n",
                        place.at("name").c_str(), result.wrong_zone_days);
        }
        if (verbose) {
            print(place.at("name") + " " + place.at("latitude").substr(0, 5) + " " +
                      place.at("group"), result.all);
            std::printf("      koordinat %.1f km kaydırılınca birebir %.2f%%, ±1 dk %.2f%%\n",
                        result.shift_km, result.fitted.exact_percent(),
                        result.fitted.within_percent());
        }
    }
    std::printf("Diyanet tablosu: %zu yer, %zu gün\n", places.size(), rows.size());
    for (auto* table : {&by_group, &by_year, &by_prayer, &summary}) {
        for (auto& [name, tally] : *table) print(name, tally);
    }
    print("2023 öncesi yatsı, eski 17° kuralı", old_yatsi);
    std::printf("  Diyanet'in 00:00 yazdığı (vakit yok) %d değer karşılaştırılmadı\n", unpublished);

    const Tally eids = compare_eids(places, verbose);
    print("bayram namazı (kerahatin bitişi)", eids);

    // Eşikler ölçülen düzeyin hemen altındadır; amaç gerilemeyi yakalamak.
    const Tally &low = summary["44,4° altı, GeoNames koordinatı"],
                &low_fitted = summary["44,4° altı, uydurulmuş koordinat"],
                &north = summary["takdir bölgesi, GeoNames koordinatı"],
                &north_fitted = summary["takdir bölgesi, uydurulmuş koordinat"];
    check(low.within_one == low.total, "44,4° altında 1 dakikayı aşan fark: %+d dk", low.worst);
    check(low.exact_percent() > 93, "44,4° altı birebir %.2f%%", low.exact_percent());
    check(low_fitted.exact_percent() > 98, "44,4° altı, uydurulmuş %.2f%%", low_fitted.exact_percent());
    check(north.within_percent() > 98.5, "takdir ±1 dk %.2f%%", north.within_percent());
    check(north_fitted.within_percent() > 99.9, "takdir, uydurulmuş ±1 dk %.2f%%",
          north_fitted.within_percent());
    check(old_yatsi.within_one == old_yatsi.total, "2023 öncesi 17° yatsı %+d dk", old_yatsi.worst);
    check(eids.total >= 60 && eids.within_one >= eids.total - 1 && eids.exact_percent() > 90,
          "bayram namazı: %ld saatin %ld'i ±1 dk", eids.total, eids.within_one);
    check(std::abs(eids.worst) <= 5, "bayram namazı %+d dk", eids.worst);
    check(wrong_zone_days < 100, "saat dilimi uyuşmayan gün: %d", wrong_zone_days);
    return report("test_diyanet");
}
