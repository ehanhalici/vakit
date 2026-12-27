// Gökyüzü haritasında yer adının ve Ay yazısının yeri. ImGui kullanmaz; tests/test_labels.cpp sınar.
#pragma once

#include <algorithm>
#include <vector>

struct LabelBox {
    float left, top, right, bottom;
};

inline float overlap(const LabelBox& a, const LabelBox& b) {
    return std::max(0.0f, std::min(a.right, b.right) - std::max(a.left, b.left)) * std::max(0.0f, std::min(a.bottom, b.bottom) - std::max(a.top, b.top));
}

struct LabelScene {
    LabelBox area;  // haritanın üstteki tarih ile alttaki panel arasında kalan yeri
    std::vector<LabelBox> buttons;
    std::vector<LabelBox> bodies;  // Güneş ve Ay
    float pin_x, pin_y, name_width, name_height;
    bool moon = false;  // Ay yazısı var; aşağıdakiler onun için
    float moon_x = 0, moon_y = 0, moon_radius = 0, phase_width = 0, phase_height = 0;
    float light_width = 0, light_top = 0;  // yazının dar olan ikinci satırı; `light_top` ilk satırın yüksekliği
    bool phase_above = false;  // Güneş'in yolundan uzak taraf
};

struct Labels {
    LabelBox name{}, phase{}, light{};  // light, evrenin altındaki aydınlık satırı
};

// Ad noktanın sağında, Ay yazısı Ay'ın `phase_above` tarafındadır. Birbirlerine, bir düğmeye, Güneş'e veya Ay'a
// binecek ya da haritadan taşacaklarsa öbür yanlar denenir; hiçbiri boş değilse en az örten seçilir.
Labels place_labels(const LabelScene& scene);
