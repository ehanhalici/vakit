// Alarm işaretleri: her genişlikte, her alarm bileşiminde laleler ve kaldırma düğmesi ne birbirine değer ne satırdan taşar.
#include "../ui/marks.hpp"

#include <cmath>

#include "check.hpp"

namespace {

// Yazının kapladığı yer, ui/app.cpp label_room gibi: bir saatten kısası açık satırda lalenin içindedir.
float label_of(float at, float width, int minutes, float high) {
    if (minutes < 0 || (minutes < 60 && width >= kClosedMark)) return 0;
    const float room = (minutes % 60 == 0 || minutes < 60 ? 36.0f : 62.0f) * (width >= kChosenMark || width < kClosedMark ? 1.15f : 1.0f);
    return at + width / 2 + room > high ? -room : room;
}

void check_placed(const std::vector<AlarmMark>& marks, int chosen, float cross, float low, float high, const char* what) {
    const Marks placed = place_marks(marks, chosen, cross, low, high, kMarkGap);
    auto box = [](const AlarmMark& mark, float at) {
        return std::pair(at - mark.width / 2 - std::max(0.0f, -mark.label), at + mark.width / 2 + std::max(0.0f, mark.label));
    };
    std::vector<std::pair<float, float>> boxes;
    for (std::size_t i = 0; i < marks.size(); ++i) boxes.push_back(box(marks[i], placed.centers[i]));
    if (chosen >= 0 && cross > 0) {
        boxes.push_back({placed.cross - cross / 2, placed.cross + cross / 2});
        const auto [left, right] = box(marks[std::size_t(chosen)], placed.centers[std::size_t(chosen)]);
        const float away = std::max(left - placed.cross, placed.cross - right);
        check(std::fabs(away - (cross / 2 + kMarkGap)) < 0.02f, "%s: düğme lalenin yanında değil (%.1f)", what, away);
    }
    std::sort(boxes.begin(), boxes.end());
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        check(boxes[i].first > low - 0.02f && boxes[i].second < high + 0.02f, "%s: taştı, genişlik %.0f", what, high - low);
        if (i > 0) check(boxes[i].first - boxes[i - 1].second > kMarkGap - 0.02f, "%s: %.2f dp arayla, genişlik %.0f", what, boxes[i].first - boxes[i - 1].second, high - low);
    }
    // Yer varken hiçbir lale kaymaz.
    bool free = true;
    for (std::size_t i = 0; i < marks.size(); ++i) {
        const auto [left, right] = box(marks[i], marks[i].at);
        free &= left >= low && right <= high;
        for (std::size_t j = 0; j < i; ++j) {
            const auto [from, to] = box(marks[j], marks[j].at);
            free &= left >= to + kMarkGap || from >= right + kMarkGap;
        }
    }
    if (free && (chosen < 0 || cross <= 0)) {
        for (std::size_t i = 0; i < marks.size(); ++i) check(std::fabs(placed.centers[i] - marks[i].at) < 0.02f, "%s: boşken kaydı", what);
    }
}

// Açık satır: giriş, kerahat ve çıkış; her biri boş (-1) ya da 5 dakikalık bütün adımlarda, biri seçili veya hiçbiri.
void test_open(float width, int limit) {
    const float lead = lead_width(width, limit);
    const float high = width + kMarkOverhang;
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
                            if ((chosen == 0 && enter < 0) || (chosen == 1 && exit < 0) || (chosen == 2 && start < 0)) continue;  // boş lale seçilmez
                            std::vector<AlarmMark> marks = {{enter_at, kOpenMark}, {exit_at, kOpenMark}};
                            if (kerahat >= 0) marks.push_back({start_at, kOpenMark});
                            if (chosen >= 0) marks[std::size_t(chosen)].width = kChosenMark;
                            const int minutes[] = {enter, exit, start};
                            for (std::size_t i = 0; i < marks.size(); ++i) marks[i].label = label_of(marks[i].at, marks[i].width, minutes[i], high);
                            for (const float cross : {0.0f, kCross}) check_placed(marks, chosen, cross, -kMarkOverhang, high, "açık satır");
                        }
                    }
                }
            }
        }
    }
}

// Kapalı satır: yalnız kendi alarmları, en çok üç lale; yer bundan fazlasına da yeter.
void test_closed(float width, float mark) {
    for (int a = 0; a <= 20; ++a) for (int b = a; b <= 20; ++b) for (int c = b; c <= 20; ++c) for (int d = c; d <= 20; d += 3) {
        const float step = width / 20;
        for (const std::vector<AlarmMark>& marks : {std::vector<AlarmMark>{{step * float(a), mark}, {step * float(b), mark}},
                                               {{step * float(d), mark}, {step * float(c), mark}, {step * float(b), mark}, {step * float(a), mark}, {0, mark}}}) {
            check_placed(marks, -1, 0, -mark / 2, width + mark / 2, "kapalı satır");
        }
        std::vector<AlarmMark> labelled = {{kClosedLead / 2, mark}, {step * float(c), mark}, {step * float(b), mark}};
        const int minutes[] = {a * 15, d * 5, a * 5};
        for (std::size_t i = 0; i < 3; ++i) labelled[i].label = label_of(labelled[i].at, mark, minutes[i], width);
        float needed = -kMarkGap;
        for (const AlarmMark& one : labelled) needed += one.width + std::fabs(one.label) + kMarkGap;
        if (needed > width + mark) continue;  // ui/app.cpp show_marks: sığmıyorsa süre yazmaz
        check_placed(labelled, -1, 0, -mark / 2, width + mark / 2, "süreli kapalı satır");
    }
}

}  // namespace

int main() {
    std::vector<float> widths;  // 320 dp ekrandaki satırdan 4K'nın tamamına
    for (float width = 264; width < 420; width += 7) widths.push_back(width);
    for (float width = 420; width <= 2560; width *= 1.13f) widths.push_back(width);
    parallel_for(widths.size(), [&](std::size_t i) { test_open(widths[i], 60), test_open(widths[i], 300); });
    for (const float width : {52.0f, 76.0f, 98.0f, 150.0f, 264.0f, 724.0f}) test_closed(width, kSmallMark);
    for (const float width : {350.0f, 410.0f, 724.0f}) test_closed(width, kClosedMark);
    return report("test_marks");
}
