// data/places.bin ve data/borders.bin'in biçimi; yazanı tools/pack_data.cpp, okuyanı places.cpp'dir. Dışa açık değildir.
//
// Dosya art arda dizilerdir: u32 öğe sayısı, öğeler, dörde tamamlayan boşluk. Belleğe okunmaz, eşlenir: aşağıdaki
// yapılar dosyanın kendisidir, yalnız bakılan sayfaları bellekte yer tutar. Küçük uçlu; hedeflerin hepsi öyle.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

#include "places.hpp"

namespace vakit::packed {

// places.bin: başlık yazısı (üç satır: dilimler, bölgeler, KOD=ülke adları; sekmeyle ayrılı), kareler, Dot, Entry, yazılar.
constexpr double kDotSteps = 10000;  // derece başına
struct Dot {  // kare kare; karenin içinde kalabalıktan seyreğe
    std::int32_t latitude, longitude;
    std::uint32_t place : 24, country : 8;
};
struct Entry {  // nüfusa göre azalan sırada
    std::uint32_t text;  // yazılar içindeki yeri: ad, öbür ad ve ikisinin sade yazılışı " ad öbür " art arda
    std::uint32_t dot;
    std::int16_t elevation;
    std::uint16_t region, zone;
    std::uint8_t name, other;         // uzunluklar
    std::uint8_t plain, plain_other;  // sade yazılışın uzunluğu; içinde öbür adın başı
    std::uint16_t unused;
};
static_assert(sizeof(Dot) == 12 && sizeof(Entry) == 20);

// Bir derecelik kareler, kuzeybatıdan doğuya satır satır. Dosyada her karenin ilk Dot'unun sırası durur, sonda da sayı.
constexpr int kCellRows = 180, kCellColumns = 360;
inline int cell_row(double latitude) { return std::clamp(int(std::floor(90 - latitude)), 0, kCellRows - 1); }
inline int cell_column(double longitude) { return std::clamp(int(std::floor(std::remainder(longitude, 360.0) + 180)), 0, kCellColumns - 1); }

// borders.bin: türlerin çizgi sayıları, Borders::Line, noktalar. İlkinden sonraki her nokta: önem (bkz. Borders::level),
// sonra boylam ve enlemin öncekinden farkı; fark bir bayta sığmıyorsa kEscape ve iki bayt.
constexpr double kBorderSteps = 5000;
constexpr std::int8_t kEscape = -128;
constexpr int kAlways = Borders::kEndsOnly;  // hiç atlanmayan noktanın önemi

// Küçük harf, aksansız; her sözcüğün sonunda boşluk. U+00C0-U+017F dışındaki harfler olduğu gibi kalır.
void append_plain(std::string& out, std::string_view text);
// Douglas-Peucker: her noktaya, çizgi kaç derecelik sapmayla sadeleştirilirse atılacağını yazar. Uçlarınki sonsuzdur.
void find_detail(const World::Point* points, std::size_t count, float* detail);

}  // namespace vakit::packed
