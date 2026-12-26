// Ana ekran widget'ının göstereceği her şey. Android'e bağlı değildir; android/widget.cpp Java'ya aktarır.
#pragma once

#include <array>
#include <string>

#include "prayer.hpp"
#include "settings.hpp"
#include "timezone.hpp"

namespace vakit {

struct WidgetState {
    std::string hijri, weekday;  // "17 Recep 1448", "Cumartesi"; akşam vaktinde değişirler
    double day_start, day_end;   // yerel gün
    // Vakitler; sonuncusu yarının imsakı. Kutupta tanımsızsa hepsi, yarını tanımsızsa sonuncusu NaN'dır.
    std::array<double, 7> times;
    std::array<std::string, 6> clocks;  // "15:51"; tanımsızsa "--:--". Yatsıdan sonra imsak yarınındır.
    std::array<Kerahat, 3> kerahats;
    std::string kerahat;  // süren veya sıradaki vaktin kerahati, "16:51 – 17:34"; yoksa boş
    bool in_kerahat;
    int current, next;  // kPrayerTimes sırası; tanımsızsa -1
    double next_time;
    std::string next_clock;
    double refresh;  // görünüşün bundan sonra ilk değişeceği an
};

WidgetState widget_state(const SavedPlace& place, const TimeZone& zone, double time);

}  // namespace vakit
