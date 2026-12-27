// Yazı kısaltma ve yazı tipi denetimi. ImGui penceresi istemez; tests/test_text.cpp sınar.
#pragma once

#include <string>

// Sondaki harfi, kaç bayt olursa olsun bütünüyle ve yalnız onu siler. `value` UTF-8'dir.
inline void remove_last_letter(std::string& value) {
    for (bool more = true; more && !value.empty(); value.pop_back()) more = (value.back() & 0xC0) == 0x80;  // devam baytı
}

// Sığmayan yazının, "…" ile birlikte sığan en uzun başı. `width_of` bir yazının genişliğini verir.
template <class Measure>
std::string shorten(std::string value, float width, Measure width_of) {
    if (width_of(value) <= width) return value;
    while (!value.empty() && width_of(value + "…") > width) remove_last_letter(value);
    return value + "…";
}

// Dosya, harfleri çizilebilen ve Türkçe harfleri bulunan bir yazı tipi mi? ImGui okuyamadığı dosyada programı çökertir.
bool usable_font(const std::string& path);
