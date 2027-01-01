// Alarm işaretleri: her genişlikte, her alarm bileşiminde işaretler ve kaldırma düğmesi ne birbirine değer ne satırdan taşar.
#include "../ui/marks.hpp"

#include <cmath>

#include "check.hpp"

namespace {

// En geniş rakamlı yazı tipinde "4:05" yazan işaretin eni (ui/app.cpp mark_look): en küçük yazıyla, kapalı ve açık satırda, seçiliyken
constexpr float kNarrowest = 25.2f, kClosedWidth = 36, kOpenWidth = 43, kChosenWidth = 46;

void check_placed(const std::vector<AlarmMark>& marks, int chosen, float cross, float low, float high, const char* what) {
    const Marks placed = place_marks(marks, chosen, cross, low, high, kMarkGap);
    std::vector<std::pair<float, float>> boxes;
    for (std::size_t i = 0; i < marks.size(); ++i) boxes.push_back({placed.centers[i] - marks[i].width / 2, placed.centers[i] + marks[i].width / 2});
    if (chosen >= 0 && cross > 0) {
        boxes.push_back({placed.tools - cross / 2, placed.tools + cross / 2});
        const float away = std::fabs(placed.tools - placed.centers[std::size_t(chosen)]);
        check(std::fabs(away - (cross / 2 + kMarkGap + marks[std::size_t(chosen)].width / 2)) < 0.02f, "%s: düğme işaretin yanında değil (%.1f)", what, away);
    }
    std::sort(boxes.begin(), boxes.end());
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        check(boxes[i].first > low - 0.02f && boxes[i].second < high + 0.02f, "%s: taştı, genişlik %.0f", what, high - low);
        if (i > 0) check(boxes[i].first - boxes[i - 1].second > kMarkGap - 0.02f, "%s: %.2f dp arayla, genişlik %.0f", what, boxes[i].first - boxes[i - 1].second, high - low);
    }
    // Yer varken hiçbir işaret kaymaz.
    bool free = true;
    for (std::size_t i = 0; i < marks.size(); ++i) {
        free &= marks[i].at - marks[i].width / 2 >= low && marks[i].at + marks[i].width / 2 <= high;
        for (std::size_t j = 0; j < i; ++j) free &= std::fabs(marks[i].at - marks[j].at) >= (marks[i].width + marks[j].width) / 2 + kMarkGap;
    }
    if (free && (chosen < 0 || cross <= 0)) {
        for (std::size_t i = 0; i < marks.size(); ++i) check(std::fabs(placed.centers[i] - marks[i].at) < 0.02f, "%s: boşken kaydı", what);
    }
}

// Açık satır: giriş, kerahat ve çıkış; her biri boş (-1) ya da 5 dakikalık bütün adımlarda, biri seçili veya hiçbiri.
void test_open(float width, int limit) {
    const float lead = lead_width(width, limit);
    for (const float length : {40.0f, 87.0f, 141.0f, 289.0f, 693.0f}) {         // vaktin süresi, dakika
        for (const float kerahat : {-1.0f, 0.0f, 0.5f, 0.688f, 0.965f}) {       // başı, çubuğun payı; -1 yok
            if (limit > 60 && kerahat >= 0) continue;  // imsakın kerahati yoktur
            for (int enter = -5; enter <= limit; enter += 5) {
                const float left = enter < 0 ? 0 : lead, bar = width - left;
                const float enter_at = enter < 0 ? 0 : left - lead * float(enter) / float(limit);
                for (int exit = -5; exit <= 90; exit += 5) {
                    const float exit_at = width - bar * std::min(1.0f, std::max(0.0f, float(exit)) / length);
                    for (int start = -5; start <= (kerahat < 0 ? -5 : 90); start += 5) {
                        const float start_at = left + bar * std::max(0.0f, kerahat - std::max(0.0f, float(start)) / length);
                        for (int chosen = -1; chosen < (kerahat < 0 ? 2 : 3); ++chosen) {
                            if ((chosen == 0 && enter < 0) || (chosen == 1 && exit < 0) || (chosen == 2 && start < 0)) continue;  // boş işaret seçilmez
                            std::vector<AlarmMark> marks = {{enter_at, kOpenWidth}, {exit_at, kOpenWidth}};
                            if (kerahat >= 0) marks.push_back({start_at, kOpenWidth});
                            if (chosen >= 0) marks[std::size_t(chosen)].width = kChosenWidth;
                            for (const float cross : {0.0f, kTools}) check_placed(marks, chosen, cross, -kMarkOverhang, width + kMarkOverhang, "açık satır");
                        }
                    }
                }
            }
        }
    }
}

// Kapalı satır: en çok üç işaret. Dar hücrede ui/app.cpp show_marks yazıyı küçültür; en küçüğü üç süreyle de sığmalı.
void test_closed(float width, float overhang) {
    for (int count = 1; count <= 3; ++count) {
        const float room = (width + 2 * overhang - kMarkGap * float(count - 1)) / float(count);
        check(room >= kNarrowest, "%.0f dp hücrede %d işaret: %.1f dp", width, count, room);
        for (const float wide : {kNarrowest, std::min(room, kClosedWidth)}) {
            for (int a = 0; a <= 20; ++a) for (int b = 0; b <= 20; ++b) for (int c = 0; c <= 20; ++c) {
                const float step = width / 20;
                std::vector<AlarmMark> marks = {{step * float(a), wide}, {step * float(b), 1.4f * kClosedMark}, {step * float(c), wide}};
                marks.resize(std::size_t(count));
                check_placed(marks, -1, 0, -overhang, width + overhang, "kapalı satır");
            }
        }
    }
}

}  // namespace

int main() {
    std::vector<float> widths;  // 320 dp ekrandaki satırdan 4K'nın tamamına
    for (float width = 264; width < 420; width += 7) widths.push_back(width);
    for (float width = 420; width <= 2560; width *= 1.13f) widths.push_back(width);
    parallel_for(widths.size(), [&](std::size_t i) { test_open(widths[i], 60), test_open(widths[i], 300); });
    for (const float width : {76.0f, 90.0f, 98.0f, 150.0f}) test_closed(width, kCellOverhang);
    for (const float width : {264.0f, 332.0f, 724.0f}) test_closed(width, kMarkOverhang);
    return report("test_marks");
}
