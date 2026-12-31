// Alarmın işareti
#pragma once

#include "imgui.h"

// `top` üst ucunun ortası; boyu genişliğinin `ratio` katıdır. Dolu değilse yalnız kenarı çizilir.
void draw_lale(ImDrawList* list, ImVec2 top, float width, ImU32 color, bool filled, float ratio = 1.256f);
