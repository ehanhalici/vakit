// Arayüzün OpenGL'den doğrudan istedikleri: dokular ve bir kez çizilip saklanan katman.
#pragma once

#include <vector>

#include "host.hpp"
#include "imgui.h"

// Bağlam kurulunca, öbürlerinden önce.
void load_gl(GlFunction (*find)(const char* name));

unsigned make_texture(bool mipmaps);
// 2:1 oranında, küçültülünce titremeyen doku.
unsigned upload_texture(const std::vector<ImU32>& pixels);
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
