// Dünyanın şehir, ilçe ve kasabaları (data/places.tsv), ülke sınırları ve rakım
// (data/map.bin, data/elevation.bin), il ve ilçe sınırları (data/borders.bin).
// Dosyaların biçimi ve kaynakları tools/ altındaki build_places.py, build_map.py ve
// build_borders.py'dedir. Arayüzle ilgisi yoktur; dosyayı
// okumak çağırana aittir (Android'de varlıklar dosya sisteminden okunmaz).
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "sun.hpp"

namespace vakit {

struct Place {
    std::string_view name;
    std::string_view other_name;  // yerel veya uluslararası adı; aynıysa boş
    std::string_view region;      // "Çankaya, Ankara" veya eyalet; boş olabilir
    std::string_view zone;        // IANA saat dilimi
    std::string_view country;     // ISO kodu; Kuzey Kıbrıs "XC"
    Location location;
    int population;  // bilinmiyorsa 0
};

class Places {
public:
    explicit Places(std::string data);
    Places(const Places&) = delete;  // string_view'lar data_'yı gösterir
    Places& operator=(const Places&) = delete;

    // Nüfusa göre azalan sırada.
    const std::vector<Place>& all() const { return places_; }
    std::string_view country_name(std::string_view code) const;

    // En yakın yer. country verilirse yalnız o ülkede aranır; yoksa nullptr.
    const Place* nearest(double latitude, double longitude, std::string_view country = {}) const;

    // Boşlukla ayrılan her sözcük, adın veya bölgenin ya da ülkenin bir sözcüğünün
    // başı olmalıdır. Büyük-küçük harf ve aksan fark etmez: "uskudar" Üsküdar'ı bulur.
    std::vector<const Place*> search(std::string_view text, std::size_t limit) const;

private:
    struct Key {
        std::uint32_t start;         // plain_ içindeki yeri; bir sonrakinin başında biter
        std::uint16_t other, names;  // öbür adın başı, adların sonu
    };

    std::string data_;
    std::string plain_;      // yerlerin sade yazılışı art arda: " ad öbür ad bölge ülke "
    std::vector<Key> keys_;  // yer sayısından bir fazla
    std::vector<Place> places_;
    std::vector<std::pair<std::string_view, std::string_view>> countries_;

    // Dengeli k-d ağacı: her aralığın ortası, birim küredeki noktaları `axis` ekseninde böler.
    struct Node {
        float position[3];
        int place;
    };
    static void build(Node* first, Node* last, int axis);
    static void search(const Node* first, const Node* last, int axis, const float* target, float& best, int& place);
    std::vector<Node> tree_;                                        // bütün yerler
    std::vector<Node> country_trees_;                               // ülke ülke art arda
    std::map<std::string_view, std::pair<int, int>> country_ranges_;  // country_trees_ içindeki aralık
};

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
        std::vector<float> detail;  // bkz. Borders::Line::detail
        Point low, high;            // sınırlayan kutu
    };
    static constexpr int kLake = -1;
    static constexpr int kRows = 1081, kColumns = 2160;  // rakım ızgarası, 10'

    World(std::string map, std::string_view elevation);
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    const std::vector<Ring>& rings() const { return rings_; }
    // Noktanın ülkesi; açık denizde nullptr.
    const Country* country_at(double latitude, double longitude) const;
    // Metre; denizde derinlik eksi değerdir. Yaklaşık 18 km'lik ortalamadır.
    double elevation(double latitude, double longitude) const;

private:
    std::string map_;
    std::vector<Country> countries_;
    std::vector<Ring> rings_;
    std::vector<std::int16_t> elevation_;
};

// Yakından bakınca çizilecek ayrıntılı sınırlar. İki alanın ortak sınırı bir kez geçer;
// kıyılar ve göller kapalı halkalar oluşturur.
class Borders {
public:
    enum class Kind { Coast, Country, Province, District, Lake };
    static constexpr int kKinds = 5;
    static constexpr std::size_t kLongest = 128;
    // Uzun sınırlar en çok kLongest noktalı, uç uca parçalardır; görünmeyeni atlamak ucuz olur.
    struct Line {
        const World::Point* points;
        // Noktanın atılabileceği en büyük sapma, derece. Çizerken bir pikselden küçük
        // ayrıntılar bununla atlanır; parçanın ilk ve son noktası hiç atlanmaz.
        const float* detail;
        std::size_t count;       // en az iki
        World::Point low, high;  // sınırlayan kutu
    };

    explicit Borders(std::string_view data);
    Borders(const Borders&) = delete;  // Line'lar points_ ile detail_'i gösterir
    Borders& operator=(const Borders&) = delete;
    const std::vector<Line>& lines(Kind kind) const { return lines_[int(kind)]; }

private:
    std::vector<World::Point> points_;
    std::vector<float> detail_;
    std::vector<Line> lines_[kKinds];
};

}  // namespace vakit
