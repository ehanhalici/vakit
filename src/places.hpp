// Dünyanın şehir, ilçe ve kasabaları (data/places.tsv), ülke sınırları ve rakım
// (data/map.bin, data/elevation.bin), il ve ilçe sınırları (data/borders.bin).
// Dosyaların biçimi ve kaynakları tools/ altındaki build_places.py, build_map.py ve
// build_borders.py'dedir. Arayüzle ilgisi yoktur; dosyayı
// okumak çağırana aittir (Android'de varlıklar dosya sisteminden okunmaz).
#pragma once

#include <cstdint>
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
        std::string text;    // sade yazılış: " ad öbür ad bölge ülke "
        std::size_t other;   // öbür adın başı
        std::size_t names;   // adların sonu
    };

    std::string data_;
    std::vector<Key> keys_;
    std::vector<Place> places_;
    std::vector<std::pair<std::string_view, std::string_view>> countries_;
    std::vector<std::vector<int>> cells_;    // 1 derecelik kareler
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
        Point low, high;  // sınırlayan kutu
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
    struct Line {
        Kind kind;
        std::vector<World::Point> points;  // en az iki
        World::Point low, high;            // sınırlayan kutu
    };

    explicit Borders(std::string_view data);
    const std::vector<Line>& lines() const { return lines_; }

private:
    std::vector<Line> lines_;
};

}  // namespace vakit
