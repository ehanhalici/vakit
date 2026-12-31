// Vaktin çubuğunun altındaki alarm işaretlerinin yeri. ImGui kullanmaz; tests/test_marks.cpp sınar.
#pragma once

#include <algorithm>
#include <vector>

// Lalelerin ve düğmenin genişliği, dp. Lalenin boyu genişliğinin kLaleRatio katıdır; içine "4:05" sığsın diye yayvandır.
constexpr float kClosedMark = 32, kOpenMark = 32, kChosenMark = 36, kCross = 22;
constexpr float kLaleRatio = 1.0f;
constexpr float kClosedLead = 24;  // kapalı satırda, girişin alarmı için çubuğun solundaki noktalı yer; süresi ne olursa olsun
constexpr float kMarkGap = 4, kMarkOverhang = 14, kCellOverhang = 9;  // aralarındaki en az boşluk; çubuğun ucundan taşabilecekleri pay, listede ve yan yana hücrelerde

// Açık satırda girişine alarm kurulan vaktin çubuğunun solunda, vakitten önceki `limit` dakikaya ayrılan yer; uzun süreninki iki kat geniştir
inline float lead_width(float width, int limit) { return std::min(width / 4, 180.0f) * (limit > 60 ? 2.0f : 1.0f); }

struct AlarmMark {
    float at;     // alarmın çubuktaki yeri; ince çizgi hep burada kalır
    float width;  // lalenin genişliği
};

struct Marks {
    std::vector<float> centers;  // lalelerin ortası, verilen sırayla
    float cross = 0;             // kaldırma düğmesinin ortası; yalnız istendiyse
};

// Laleler ve düğme birbirine `gap`tan fazla yaklaşmaz, [low, high] dışına taşmaz. Alarmlar yakınsa laleler yana kayar;
// seçili olan (`chosen`, yoksa -1) en az kayar, çünkü parmak onun üstündedir. `cross` genişliği sıfır değilse
// düğme seçili lalenin sağına, orada yer yoksa soluna konur.
Marks place_marks(const std::vector<AlarmMark>& marks, int chosen, float cross, float low, float high, float gap);
