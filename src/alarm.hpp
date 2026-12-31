// Alarmların ne zaman çalacağı ve ne yazacağı. Arayüz, bilgisayardaki bekçi (desktop/alarm.cpp) ve Android aynı
// hesabı kullanır.
#pragma once

#include <algorithm>
#include <optional>
#include <string>

#include "prayer.hpp"
#include "settings.hpp"
#include "timezone.hpp"

namespace vakit {

// Alarm `to` anına belirlenen süre kala çalar, ama `from`dan önce değil: vakit kısaysa başında.
struct AlarmSpan {
    double from, to;
    double at(int minutes) const { return std::max(from, to - 60 * minutes); }
};
// O an o gün yoksa (kutupta kerahat, tanımsız komşu gün) boş. `tomorrow` yalnız yatsının çıkışı içindir.
std::optional<AlarmSpan> alarm_span(const PrayerTimes& day, const std::optional<PrayerTimes>& tomorrow, int prayer, AlarmEdge edge);

std::string minutes_text(int minutes);  // "25 dk", "4 sa", "1 sa 30 dk"
std::string alarm_text(int prayer, AlarmEdge edge, int minutes);  // "Öğlenin çıkmasına 20 dk", "Akşam vakti girdi"

struct Ring {
    double time;
    std::string title, detail;  // "Öğlenin çıkmasına 20 dk", "İkindi 15:28 · İstanbul"
    Sound sound;                // birleşenlerden biri kapatılana kadar çalıyorsa bu da öyle çalar
};
// `after`dan sonra çalacak ilk alarm. Aynı ana düşenler tek yazıda birleşir. Alarm yoksa veya önümüzdeki bir yılda
// çalmayacaksa boş.
std::optional<Ring> next_ring(const SavedPlace& place, const TimeZone& zone, const Alarms& alarms, double after);

// Bilgisayar uyurken veya telefon kapalıyken geçen alarm en çok bu kadar gecikmeyle çalar, saniye.
constexpr double kLateRing = 600;

}  // namespace vakit
