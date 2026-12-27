// Arayüzün OpenGL'den doğrudan istedikleri: dokular ve bir kez çizilip saklanan katman.
#pragma once

#include <vector>

#include "host.hpp"
#include "imgui.h"

// Bağlam kurulunca, öbürlerinden önce.
void load_gl(GlFunction (*find)(const char* name));

// Yatayda yinelenen, düşeyde kenarı uzayan doku. `mipmaps`: küçültülünce titremez, üçte bir fazla yer tutar.
unsigned make_texture(bool mipmaps);
// Dokuya 2:1 oranında bir resim koyar. Tek baytlık resimde renk yoktur: bayt saydamlıktır, renk çizerken verilir.
void fill_texture(unsigned texture, const std::vector<ImU32>& pixels, bool mipmaps = false);
void fill_texture(unsigned texture, const std::vector<unsigned char>& alphas);
void delete_texture(unsigned& texture);

// ImGui harfleri piksel başına 4 baytla yükler ve bellekte de iki kopya tutar; tek baytı ve ekran kartındaki yeter.
void pack_font_texture();

// Ekranda görünmeyen bir yüzey. İçine çizilen, sonraki karelerde tek dikdörtgen olarak basılır.
class Canvas {
public:
    // `list`i yüzeye çizer; `low` sol üst köşe (dp), `width`, `height` piksel. Olmuyorsa false.
    bool render(ImDrawList* list, ImVec2 low, int width, int height, float density);
    unsigned texture() const { return texture_; }
    void release();  // bağlam geçerliyken
    void forget() { texture_ = framebuffer_ = 0; }  // bağlam kayboldu

private:
    unsigned texture_ = 0, framebuffer_ = 0;
    int width_ = 0, height_ = 0;
};
