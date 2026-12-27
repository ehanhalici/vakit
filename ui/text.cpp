#include "text.hpp"

#include <fstream>
#include <sstream>

// ImGui'nin harfleri okuduğu kütüphane; onun gördüğünü görsün.
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "imstb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

bool usable_font(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream content;
    content << file.rdbuf();
    const std::string data = content.str();
    if (data.size() < 1000) return false;  // en küçük yazı tipi bile bundan büyüktür; başlığı okunurken taşılmasın
    const auto* const bytes = reinterpret_cast<const unsigned char*>(data.data());
    const int start = stbtt_GetFontOffsetForIndex(bytes, 0);
    stbtt_fontinfo font;
    if (start < 0 || !stbtt_InitFont(&font, bytes, start)) return false;
    for (const int letter : {0x61, 0x131, 0x130, 0x11F, 0x15F}) if (!stbtt_FindGlyphIndex(&font, letter)) return false;  // a ı İ ğ ş
    return true;
}
