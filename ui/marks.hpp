// Vaktin çubuğunun altındaki alarm işaretlerinin yeri. ImGui kullanmaz; tests/test_marks.cpp sınar.
#pragma once

#include <algorithm>
#include <vector>

// İşaretlerin ve düğmenin boyu, dp; işaretin eni içindeki süreye göredir. Kapalı satırda yer darsa boyu küçülür.
constexpr float kClosedMark = 18, kOpenMark = 23, kChosenMark = 27, kCross = 22;
constexpr float kTools = 2 * kCross + 6;  // seçili işaretin yanındaki iki düğme: sesi seçme ve kaldırma
constexpr float kClosedLead = 24;  // kapalı satırda, girişin alarmı için çubuğun solundaki noktalı yer; süresi ne olursa olsun
constexpr float kMarkGap = 4, kMarkOverhang = 14, kCellOverhang = 9;  // aralarındaki en az boşluk; çubuğun ucundan taşabilecekleri pay, listede ve yan yana hücrelerde

// Açık satırda girişine alarm kurulan vaktin çubuğunun solunda, vakitten önceki `limit` dakikaya ayrılan yer; uzun süreninki iki kat geniştir
inline float lead_width(float width, int limit) { return std::min(width / 4, 180.0f) * (limit > 60 ? 2.0f : 1.0f); }

struct AlarmMark {
    float at;     // alarmın çubuktaki yeri; ince çizgi hep burada kalır
    float width;  // işaretin genişliği
};

struct Marks {
    std::vector<float> centers;  // işaretlerin ortası, verilen sırayla
    float tools = 0;             // düğmelerin yerinin ortası; yalnız istendiyse
};

// İşaretler ve düğmeler birbirine `gap`tan fazla yaklaşmaz, [low, high] dışına taşmaz. Alarmlar yakınsa işaretler yana kayar;
// seçili olan (`chosen`, yoksa -1) en az kayar, çünkü parmak onun üstündedir. `tools` genişliği sıfır değilse
// düğmeler seçili işaretin sağına, orada yer yoksa soluna konur.
Marks place_marks(const std::vector<AlarmMark>& marks, int chosen, float tools, float low, float high, float gap);
