#include "../src/hijri.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include "check.hpp"

using namespace vakit;

namespace {

// "YYYY-AA-GG" veya "YYYY-AA-GG SS:DD" (UTC)
double parse_time(const std::string& text) {
    double time = unix_time({std::stoi(text.substr(0, 4)), std::stoi(text.substr(5, 2)),
                             std::stoi(text.substr(8, 2))});
    if (text.size() > 10) {
        time += std::stoi(text.substr(11, 2)) * 3600 + std::stoi(text.substr(14, 2)) * 60;
    }
    return time;
}

std::string date_text(Date date) {
    char text[40];
    std::snprintf(text, sizeof text, "%04d-%02d-%02d", date.year, date.month, date.day);
    return text;
}

// Resmî dini gün listelerindeki bütün ay başları, 2022-2035.
void test_official_months() {
    auto rows = read_csv("tests/data/hijri_months.csv");
    std::atomic<int> exceptions = 0;
    parallel_for(rows.size(), [&](size_t i) {
        const Row& row = rows[i];
        HijriMonth month = hijri_month(int(number(row, "year")), int(number(row, "month")));
        exceptions += month.exception;
        check(date_text(month.first_day) == row.at("first_day"), "%s/%s: %s, resmî %s",
              row.at("year").c_str(), row.at("month").c_str(),
              date_text(month.first_day).c_str(), row.at("first_day").c_str());
    });
    std::printf("  Resmî liste 2022-2035: %zu ay başı; %d tanesi istisna tablosundan\n",
                rows.size(), exceptions.load());
}

// Diyanet'in kamerî ay haritalarından elle okunan saatler. 2016 öncesinde ay başı kuralı
// her zaman bugünkü gibi uygulanmamış; o yıllarda yalnız saatler sınanır.
void test_maps() {
    auto rows = read_csv("tests/data/hilal_maps.csv");
    std::vector<double> conjunction(rows.size()), visibility(rows.size());
    std::atomic<int> old_months = 0, old_different = 0;
    parallel_for(rows.size(), [&](size_t i) {
        const Row& row = rows[i];
        HijriMonth month = hijri_month(int(number(row, "year")), int(number(row, "month")));
        conjunction[i] = (month.conjunction - parse_time(row.at("conjunction"))) / 60;
        visibility[i] = (month.first_visibility - parse_time(row.at("first_visibility"))) / 60;
        const char *year = row.at("year").c_str(), *name = row.at("month").c_str();
        check(std::fabs(conjunction[i]) < 2, "%s/%s içtima %+.1f dk", year, name, conjunction[i]);
        check(std::fabs(visibility[i]) < 3, "%s/%s ilk görünüş %+.1f dk", year, name, visibility[i]);
        bool same = date_text(month.first_day) == row.at("first_day");
        if (row.at("first_day") < "2016") {
            ++old_months;
            old_different += !same;
        } else {
            check(same, "%s/%s ilk gün %s", year, name, date_text(month.first_day).c_str());
        }
    });
    auto [c0, c1] = std::minmax_element(conjunction.begin(), conjunction.end());
    auto [v0, v1] = std::minmax_element(visibility.begin(), visibility.end());
    std::printf("  Hilal haritaları, %zu ay: içtima farkı %+.1f..%+.1f dk, ilk görünüş "
                "%+.1f..%+.1f dk\n", rows.size(), *c0, *c1, *v0, *v1);
    std::printf("  2016 öncesi %d haritadan %d tanesinde ay başı bugünkü kuraldan farklı\n",
                old_months.load(), old_different.load());
}

// Namaz vakti tablolarındaki günlük hicri tarihler. Aynı güne iki farklı tarih
// verilmişse (arşivdeki hatalı bir kopya) daha çok sayfada geçeni esas alınır.
void test_daily() {
    std::map<std::string, const Row*> days;
    auto rows = read_csv("tests/data/hijri_days.csv");
    for (const Row& row : rows) {
        const Row*& best = days[row.at("date")];
        if (!best || number(row, "pages") > number(*best, "pages")) best = &row;
    }
    std::vector<const Row*> list;
    for (auto& [date, row] : days) list.push_back(row);
    parallel_for(list.size(), [&](size_t i) {
        const Row& row = *list[i];
        HijriDate ours = hijri_date(utc_date(parse_time(row.at("date"))));
        check(ours.year == number(row, "year") && ours.month == number(row, "month") &&
                  ours.day == number(row, "day"),
              "%s: %d/%d/%d, tabloda %s/%s/%s", row.at("date").c_str(), ours.day, ours.month,
              ours.year, row.at("day").c_str(), row.at("month").c_str(), row.at("year").c_str());
    });
    std::printf("  Vakit tabloları: %zu gün; çelişen ikinci tarih %zu günde\n", list.size(),
                rows.size() - list.size());
}

// Aylar 29 veya 30 gün, ardışık ve kesintisiz olmalı.
void test_continuity() {
    constexpr int kFirst = 1318, kYears = 160;  // 1900-2055
    std::vector<double> starts(kYears * 12);
    parallel_for(starts.size(), [&](size_t i) {
        HijriMonth month = hijri_month(kFirst + int(i) / 12, int(i) % 12 + 1);
        starts[i] = unix_time(month.first_day);
        double hours = (month.first_visibility - month.conjunction) / 3600;
        check(hours > 9 && hours < 20, "içtima-görünüş %.1f saat", hours);
    });
    for (size_t i = 1; i < starts.size(); ++i) {
        double days = (starts[i] - starts[i - 1]) / 86400;
        check(days == 29 || days == 30, "%zu/%zu: %.0f gün", kFirst + (i - 1) / 12,
              (i - 1) % 12 + 1, days);
    }
}

}  // namespace

int main() {
    test_official_months();
    test_maps();
    test_daily();
    test_continuity();
    return report("test_hijri");
}
