// Vaktin çubuğunun altındaki alarm işaretlerinin yeri. ImGui kullanmaz; tests/test_marks.cpp sınar.
#pragma once

#include <algorithm>
#include <vector>

// Lalelerin ve düğmenin genişliği, dp. Lalenin boyu genişliğinin kLaleRatio katıdır.
constexpr float kSmallMark = 8, kClosedMark = 21, kOpenMark = 24, kChosenMark = 28, kCross = 22;
constexpr float kLaleRatio = 1.256f;
constexpr float kClosedLead = 24;  // kapalı satırda, girişin alarmı için çubuğun solundaki noktalı yer; süresi ne olursa olsun
constexpr float kMarkGap = 4, kMarkOverhang = 14;  // aralarındaki en az boşluk; çubuğun ucundan taşabilecekleri pay

// Açık satırda girişine alarm kurulan vaktin çubuğunun solunda, vakitten önceki `limit` dakikaya ayrılan yer; uzun süreninki iki kat geniştir
inline float lead_width(float width, int limit) { return std::min(width / 4, 180.0f) * (limit > 60 ? 2.0f : 1.0f); }

struct AlarmMark {
    float at;     // alarmın çubuktaki yeri; ince çizgi hep burada kalır
    float width;  // lalenin genişliği
    float label = 0;  // yanındaki yazıya ayrılan yer; eksiyse solunda, artıysa sağında
};

struct Marks {
    std::vector<float> centers;  // lalelerin ortası, verilen sırayla
    float cross = 0;             // kaldırma düğmesinin ortası; yalnız istendiyse
};

// Laleler ve düğme birbirine `gap`tan fazla yaklaşmaz, [low, high] dışına taşmaz. Alarmlar yakınsa laleler yana kayar;
// seçili olan (`chosen`, yoksa -1) en az kayar, çünkü parmak onun üstündedir. `cross` genişliği sıfır değilse
// düğme seçili lalenin sağına, orada yer yoksa soluna konur.
Marks place_marks(const std::vector<AlarmMark>& marks, int chosen, float cross, float low, float high, float gap);
