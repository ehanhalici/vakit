#include "gl.hpp"

#include <cmath>
#include <cstdlib>

#ifdef __ANDROID__
#include <GLES3/gl3.h>
#else
#include <GLFW/glfw3.h>  // işletim sisteminin GL başlığı
#endif

#include "imgui_impl_opengl3.h"

namespace {

// Windows'un GL başlığı 1.1'de kalmıştır; sonrakiler çalışırken bulunur.
struct {
    void (*generate_mipmap)(GLenum);
    void (*gen_framebuffers)(GLsizei, GLuint*);
    void (*delete_framebuffers)(GLsizei, const GLuint*);
    void (*bind_framebuffer)(GLenum, GLuint);
    void (*framebuffer_texture)(GLenum, GLenum, GLenum, GLuint, GLint);
    GLenum (*framebuffer_status)(GLenum);
} gl;

constexpr GLenum kFramebuffer = 0x8D40, kColorAttachment = 0x8CE0, kComplete = 0x8CD5;
constexpr GLenum kClampToEdge = 0x812F, kR8 = 0x8229, kSwizzleRed = 0x8E42;

template <class Function>
void find_function(Function& function, GlFunction (*find)(const char*), const char* name) {
    function = find ? reinterpret_cast<Function>(find(name)) : nullptr;
}

// Bağlı dokuya yalnız saydamlık yükler; rengi beyaz okunur. Eski sürücüde bu yoktur, false döner.
bool load_alpha(const unsigned char* pixels, int width, int height) {
#ifndef __ANDROID__
    const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    if (!version || std::atof(version) < 3.3) return false;  // OpenGL ES 3.0'da hep vardır
#endif
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, kR8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, pixels);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    const GLint channels[] = {GL_ONE, GL_ONE, GL_ONE, GL_RED};
    for (int i = 0; i < 4; ++i) glTexParameteri(GL_TEXTURE_2D, kSwizzleRed + i, channels[i]);
    return true;
}

}  // namespace

void load_gl(GlFunction (*find)(const char* name)) {
    find_function(gl.generate_mipmap, find, "glGenerateMipmap");
    find_function(gl.gen_framebuffers, find, "glGenFramebuffers");
    find_function(gl.delete_framebuffers, find, "glDeleteFramebuffers");
    find_function(gl.bind_framebuffer, find, "glBindFramebuffer");
    find_function(gl.framebuffer_texture, find, "glFramebufferTexture2D");
    find_function(gl.framebuffer_status, find, "glCheckFramebufferStatus");
}

unsigned make_texture(bool mipmaps) {
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmaps && gl.generate_mipmap ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, kClampToEdge);
    return texture;
}

void fill_texture(unsigned texture, const std::vector<ImU32>& pixels, bool mipmaps) {
    const int height = int(std::lround(std::sqrt(pixels.size() / 2.0)));
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2 * height, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    if (mipmaps && gl.generate_mipmap) gl.generate_mipmap(GL_TEXTURE_2D);
}

void fill_texture(unsigned texture, const std::vector<unsigned char>& alphas) {
    const int height = int(std::lround(std::sqrt(alphas.size() / 2.0)));
    glBindTexture(GL_TEXTURE_2D, texture);
    if (load_alpha(alphas.data(), 2 * height, height)) return;
    std::vector<ImU32> pixels;
    for (unsigned char alpha : alphas) pixels.push_back(IM_COL32(255, 255, 255, alpha));
    fill_texture(texture, pixels);
}

void delete_texture(unsigned& texture) {
    if (texture) glDeleteTextures(1, &texture);
    texture = 0;
}

void pack_font_texture() {
    ImGui_ImplOpenGL3_NewFrame();  // harflerin dokusu henüz yoksa kurar
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    if (atlas->TexID) {
        unsigned char* pixels;
        int width, height;
        atlas->GetTexDataAsAlpha8(&pixels, &width, &height);
        glBindTexture(GL_TEXTURE_2D, GLuint(atlas->TexID));
        load_alpha(pixels, width, height);
    }
    atlas->ClearTexData();  // bağlam kaybolursa ImGui yeniden üretir
}

bool Canvas::render(ImDrawList* list, ImVec2 low, int width, int height, float density) {
    if (!gl.gen_framebuffers || !gl.delete_framebuffers || !gl.bind_framebuffer || !gl.framebuffer_texture || !gl.framebuffer_status) return false;
    GLint largest = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &largest);
    if (width > largest || height > largest) return false;
    if (!framebuffer_) gl.gen_framebuffers(1, &framebuffer_);
    gl.bind_framebuffer(kFramebuffer, framebuffer_);
    if (!texture_ || width != width_ || height != height_) {
        delete_texture(texture_);
        texture_ = make_texture(false), width_ = width, height_ = height;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, kClampToEdge);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        gl.framebuffer_texture(kFramebuffer, kColorAttachment, GL_TEXTURE_2D, texture_, 0);
    }
    const bool complete = gl.framebuffer_status(kFramebuffer) == kComplete;
    if (complete) {
        // ImGui pikseli bu çarpımın tam kısmından bulur; yuvarlama bir piksel eksiltmesin.
        auto points = [density](int pixels) {
            float size = pixels / density;
            while (int(size * density) < pixels) size = std::nextafter(size, 1e9f);
            return size;
        };
        ImDrawData data;
        data.Valid = true;
        data.CmdLists.push_back(list);
        data.CmdListsCount = 1;
        data.TotalVtxCount = list->VtxBuffer.Size, data.TotalIdxCount = list->IdxBuffer.Size;
        data.DisplayPos = low, data.DisplaySize = ImVec2(points(width), points(height));
        data.FramebufferScale = ImVec2(density, density);
        ImGui_ImplOpenGL3_RenderDrawData(&data);
    }
    gl.bind_framebuffer(kFramebuffer, 0);
    if (!complete) release();
    return complete;
}

void Canvas::release() {
    delete_texture(texture_);
    if (framebuffer_) gl.delete_framebuffers(1, &framebuffer_);
    framebuffer_ = 0;
}
