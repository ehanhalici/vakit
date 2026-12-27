// Yer adları kısalırken yalnız sığmayan harfler gitmeli; okunamayan yazı tipi programı çökertmeden ayırt edilmeli.
#include "../ui/text.hpp"

#include <algorithm>
#include <fstream>

#include "../src/places.hpp"
#include "check.hpp"

namespace {

int letters(const std::string& text) {
    return int(std::count_if(text.begin(), text.end(), [](char c) { return (c & 0xC0) != 0x80; }));
}

void test_letters() {
    std::string name = "Şanlıurfa";
    for (const char* rest : {"Şanlıurf", "Şanlıur", "Şanlıu", "Şanlı", "Şanl", "Şan", "Şa", "Ş", "", ""}) {
        remove_last_letter(name);
        check(name == rest, "son harf silinince '%s', beklenen '%s'", name.c_str(), rest);
    }
}

// Dünyadaki bütün adlar, her genişlikte: kalan yazı adın başıdır, sığar ve bir harf uzunu sığmaz.
void test_places() {
    std::ifstream file("data/places.bin", std::ios::binary);
    std::stringstream content;
    content << file.rdbuf();
    const std::string data = content.str();
    const vakit::Places places(data);
    auto width_of = [](const std::string& text) { return float(letters(text)); };
    parallel_for(places.size(), [&](size_t i) {
        const std::string name(places.at(i).name);
        const int whole = letters(name);
        for (int room = 1; room <= whole + 1; ++room) {
            const std::string out = shorten(name, float(room), width_of);
            if (room >= whole) {
                check(out == name, "'%s' sığdığı hâlde kısaldı: '%s'", name.c_str(), out.c_str());
                continue;
            }
            const std::string kept = out.substr(0, out.size() - std::string("…").size());
            check(kept + "…" == out && name.compare(0, kept.size(), kept) == 0, "'%s' bozuldu: '%s'", name.c_str(), out.c_str());
            check(letters(out) == room, "'%s' %d harfe sığarken %d harfe indi: '%s'", name.c_str(), room, letters(out), out.c_str());
        }
    });
}

void test_fonts() {
    for (const char* path : {"", "yok.ttf", "data", "data/zones.tsv", "data/places.bin", "README.md"}) check(!usable_font(path), "'%s' yazı tipi sanıldı", path);
}

}  // namespace

int main() {
    test_letters();
    test_places();
    test_fonts();
    return report("test_text");
}
