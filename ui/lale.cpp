#include "lale.hpp"

void draw_lale(ImDrawList* list, ImVec2 top, float width, ImU32 color, bool filled, float ratio) {
    const float k = width / 8.6f, tall = width * ratio / 10.8f;
    auto at = [&](float across, float down) { return ImVec2(top.x + across * k, top.y + (down + 5.4f) * tall); };
    // Alt uçtan sola, üç yaprağın üstünden sağa ve geri
    list->PathLineTo(at(0, 5.4f));
    list->PathBezierCubicCurveTo(at(-4, 4.4f), at(-4.6f, 0.2f), at(-3.8f, -4.8f));
    list->PathBezierCubicCurveTo(at(-2.4f, -3.6f), at(-1.4f, -2.4f), at(-0.9f, -1.2f));
    list->PathBezierCubicCurveTo(at(-0.8f, -2.8f), at(-0.4f, -4.4f), at(0, -5.4f));
    list->PathBezierCubicCurveTo(at(0.4f, -4.4f), at(0.8f, -2.8f), at(0.9f, -1.2f));
    list->PathBezierCubicCurveTo(at(1.4f, -2.4f), at(2.4f, -3.6f), at(3.8f, -4.8f));
    list->PathBezierCubicCurveTo(at(4.6f, 0.2f), at(4, 4.4f), at(0, 5.4f));
    list->_Path.pop_back();  // kapanan yolun son noktası ilkiyle aynıdır
    if (filled) list->PathFillConcave(color);
    else list->PathStroke(color, ImDrawFlags_Closed, 1.4f);
}
