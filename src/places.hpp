// Dünyanın şehir, ilçe ve kasabaları (data/places.bin), ülke sınırları ve rakım
// (data/map.bin, data/elevation.bin), il ve ilçe sınırları (data/borders.bin).
// Kaynakları tools/ altındaki build_places.py, build_map.py ve build_borders.py'dedir; ilkinin
// ve sonuncunun biçimi packed.hpp'de. Arayüzle ilgisi yoktur; dosyayı açmak çağırana aittir
// (Android'de varlıklar dosya sisteminden okunmaz). Dosyalar kopyalanmaz: verilen bellek,
// sınıflardan ve onların döndürdüğü yazılardan uzun yaşamalıdır.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "sun.hpp"

namespace vakit {

namespace packed {
struct Dot;
struct Entry;
}  // namespace packed

// Başkasının belleğindeki dizi
template <class T>
struct Span {
    const T* data = nullptr;
    std::size_t size = 0;
    const T* begin() const { return data; }
    const T* end() const { return data + size; }
    const T& operator[](std::size_t i) const { return data[i]; }
};

struct Place {
    std::string_view name;
    std::string_view other_name;  // yerel veya uluslararası adı; aynıysa boş
    std::string_view region;      // "Çankaya, Ankara" veya eyalet; boş olabilir
    std::string_view zone;        // IANA saat dilimi
    std::string_view country;     // ISO kodu; Kuzey Kıbrıs "XC"
    Location location;
};

class Places {
public:
    explicit Places(std::string_view data);

    // Yerler nüfusa göre azalan sıradadır; 0 en kalabalıktır.
    std::size_t size() const { return entries_.size; }
    Place at(std::size_t index) const;
    const std::vector<std::string_view>& zones() const { return zones_; }
    std::string_view country_name(std::string_view code) const;

    // Kutudaki en kalabalık `limit` yer, kalabalıktan seyreğe. Kutu, `west` boylamından doğuya
    // `width` derecedir. Çok geniş kutuda her derecenin yalnız ilk yerlerine bakılır; öbürleri nasılsa sığmaz.
    void within(double south, double north, double west, double width, std::size_t limit, std::vector<int>& found) const;

    // En yakın yer. country verilirse yalnız o ülkede aranır. `limit_km` içinde yoksa boş.
    std::optional<Place> nearest(double latitude, double longitude, std::string_view country = {}, double limit_km = 1e9) const;

    // Boşlukla ayrılan her sözcük, adın veya bölgenin ya da ülkenin bir sözcüğünün
    // başı olmalıdır. Büyük-küçük harf ve aksan fark etmez: "uskudar" Üsküdar'ı bulur.
    std::vector<Place> search(std::string_view text, std::size_t limit) const;

private:
    struct Country {
        std::string_view code, name;
        std::string plain;  // adın sade yazılışı
    };
    struct Region {
        std::string_view name;
        std::string plain;
    };
    std::vector<std::string_view> zones_;
    std::vector<Region> regions_;
    std::vector<Country> countries_;  // koda göre sıralı
    Span<std::int32_t> cells_;
    Span<packed::Dot> dots_;
    Span<packed::Entry> entries_;
    Span<char> text_;
};

class World;
// Karadaki bir noktanın yaklaşık rakımı. Kıyıda ızgaranın ortalamasına deniz dibi karışır; sıfırın altına ancak
// `near` yeri de altındaysa (Lut Gölü, Hollanda), onunki kadar iner.
double land_elevation(const World& world, const Place& near, double latitude, double longitude);

// Yer yüzeyinde iki nokta arası, km (küre).
double distance_km(double latitude1, double longitude1, double latitude2, double longitude2);

class World {
public:
    struct Country {
        std::string_view code, name;
    };
    struct Point {
        float longitude, latitude;
    };
    struct Ring {
        int country;  // kLake: göl
        std::vector<Point> points;
        std::vector<float> detail;  // noktanın atılabileceği en büyük sapma, derece; ilki ve sonuncusu hiç atılmaz
        Point low, high;            // sınırlayan kutu
    };
    static constexpr int kLake = -1;
    static constexpr int kRows = 1081, kColumns = 2160;  // rakım ızgarası, 10'

    World(std::string_view map, std::string_view elevation);

    const std::vector<Ring>& rings() const { return rings_; }
    // Noktanın ülkesi; açık denizde nullptr.
    const Country* country_at(double latitude, double longitude) const;
    // Metre; denizde derinlik eksi değerdir. Yaklaşık 18 km'lik ortalamadır.
    double elevation(double latitude, double longitude) const;
    // Bir enlem boyunca, `first` boylamından başlayıp `step` derece arayla `count` rakım; tek tek sormaktan çok ucuzdur.
    void elevations(double latitude, double first, double step, std::size_t count, float* out) const;

private:
    std::vector<Country> countries_;
    std::vector<Ring> rings_;
    Span<std::int16_t> elevation_;
};

// Yakından bakınca çizilecek ayrıntılı sınırlar. İki alanın ortak sınırı bir kez geçer;
// kıyılar ve göller kapalı halkalar oluşturur.
class Borders {
public:
    enum class Kind { Coast, Country, Province, District, Lake };
    static constexpr int kKinds = 5;
    static constexpr std::size_t kLongest = 128;
    static constexpr int kEndsOnly = 255;  // points()'e: yalnız ilk ve son nokta
    // Dosyadaki hâliyle bir çizgi, birim 1/5000 derece. Uzun sınırlar en çok kLongest noktalı, uç uca
    // parçalardır; görünmeyeni atlamak ucuz olur.
    struct Line {
        std::int32_t x, y;                      // ilk noktanın boylamı ve enlemi
        std::int16_t west, south, east, north;  // sınırlayan kutu, ilk noktadan uzaklıkları
        std::uint32_t at : 24, count : 8;       // noktaların başladığı bayt; nokta sayısı, en az iki
        World::Point low() const;
        World::Point high() const;
    };

    explicit Borders(std::string_view data);
    const Span<Line>& lines(Kind kind) const { return lines_[int(kind)]; }

    // Çizginin noktaları; önemi `level`den az olanlar atlanır, ilki ve sonuncusu hiç atlanmaz. `out` kLongest noktalıktır.
    std::size_t points(const Line& line, int level, World::Point* out) const;
    // Çizerken `detail` dereceden küçük girinti çıkıntıları atlatan önem.
    static int level(float detail);

private:
    Span<Line> lines_[kKinds];
    Span<std::uint8_t> points_;
};

}  // namespace vakit
