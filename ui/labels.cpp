#include "labels.hpp"

namespace {

constexpr float kPinRadius = 9, kNameGap = 16;                    // yerin halkası ve adının ona uzaklığı
constexpr float kPhaseAbove = 22, kPhaseBelow = 20, kPhaseSide = 8;  // yazının Ay'ın ortasına, yanda kenarına uzaklığı
constexpr float kUnreadable = 100;                                // iki yazının üst üste binmesi öbür çakışmalardan bu kadar kötüdür
constexpr float kLeading = 2;                                     // satırın üstünde ve altında harflerin değmediği pay
constexpr float kMargin = 8;                                      // yazının ekranın kenarına uzaklığı

float size(const LabelBox& box) { return (box.right - box.left) * (box.bottom - box.top); }

}  // namespace

Labels place_labels(const LabelScene& s) {
    auto hidden = [&](const LabelBox& box, const LabelBox& area) {
        float sum = size(box) - overlap(box, area);
        for (const LabelBox& button : s.buttons) sum += overlap(box, button);
        for (const LabelBox& body : s.bodies) sum += overlap(box, body);
        return sum;
    };
    auto centred = [&](float middle, float width) {  // kenarda kesilmesin
        const float low = s.area.left + kMargin + width / 2, high = s.area.right - kMargin - width / 2;
        return std::clamp(middle, low, std::max(low, high)) - width / 2;
    };
    auto name_at = [&](int place) {  // sağı, solu, üstü, altı
        const float x = place == 0 ? s.pin_x + kNameGap : place == 1 ? s.pin_x - kNameGap - s.name_width : centred(s.pin_x, s.name_width);
        const float y = place < 2 ? s.pin_y - 11 : place == 2 ? s.pin_y - kPinRadius - 3 - s.name_height : s.pin_y + kPinRadius + 1;
        return LabelBox{x, y, x + s.name_width, y + s.name_height};
    };
    auto phase_at = [&](int place) {  // istenen tarafı, sonra karşısı: ortalı, sola ve sağa kaymış; en son sağı ve solu
        const float slide = s.phase_width / 2 - s.moon_radius, away = s.moon_radius + kPhaseSide;
        if (place >= 6) {
            const float x = place == 6 ? s.moon_x + away : s.moon_x - away - s.phase_width, y = s.moon_y - s.phase_height / 2;
            return LabelBox{x, y, x + s.phase_width, y + s.phase_height};
        }
        const float x = centred(s.moon_x + (place % 3 == 1 ? -slide : place % 3 == 2 ? slide : 0), s.phase_width);
        const float y = s.phase_above == (place < 3) ? s.moon_y - kPhaseAbove - s.phase_height : s.moon_y + kPhaseBelow;
        return LabelBox{x, y, x + s.phase_width, y + s.phase_height};
    };
    const LabelBox pin{s.pin_x - kPinRadius, s.pin_y - kPinRadius, s.pin_x + kPinRadius, s.pin_y + kPinRadius};

    // Yerin kendisi tarihin veya panelin altındaysa adı da öyledir.
    const LabelBox name_area{s.area.left, std::min(s.area.top, name_at(0).top), s.area.right, std::max(s.area.bottom, name_at(0).bottom)};

    Labels best;
    float least = 1e30f;
    for (int phase = 0; phase < (s.moon ? 8 : 1); ++phase) {
        for (int name = 0; name < 4; ++name) {  // önce ad yer değiştirir, sonra Ay yazısı
            Labels labels{name_at(name), {}, {}};
            const LabelBox letters{labels.name.left, labels.name.top + kLeading, labels.name.right, labels.name.bottom - kLeading};
            float cost = hidden(labels.name, name_area);
            if (s.moon) {
                const LabelBox both = phase_at(phase);
                const float middle = (both.left + both.right) / 2;
                labels.phase = {both.left, both.top, both.right, both.top + s.light_top};
                labels.light = {middle - s.light_width / 2, labels.phase.bottom, middle + s.light_width / 2, both.bottom};
                for (const LabelBox& line : {labels.phase, labels.light}) cost += hidden(line, s.area) + kUnreadable * overlap(line, letters) + overlap(line, pin);
            }
            if (cost < least) least = cost, best = labels;
        }
    }
    return best;
}
