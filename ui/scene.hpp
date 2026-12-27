// Ekranda görünen yer, an ve onlar için hesaplananlar. ImGui kullanmaz; tests/test_scene.cpp sınar.
//
// Hesap iki adımdır ve ikisi de arka plandaki tek işçide yapılır:
//  1. Sahne: ilk karede görünen her şey (vakitler, tarih, Güneş, Ay, yollar). Yer, yöntem veya gün değişince
//     hazır olana dek bir önceki sahne görünür.
//  2. Ayrıntılar: yalnız dokununca açılan kutularda ve kartlarda görünenler. Sahne göründükten sonra hesaplanır.
// Bir iş yalnız kendisine verilen kopyayı okur. Ayrıntılar, hesaplandıkları sahneyle birlikte bırakıldığından
// bir yerin veya günün ayrıntısı başkasınınkiyle hiç görünmez.
#pragma once

#include <cmath>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../src/hijri.hpp"
#include "../src/moon.hpp"
#include "../src/prayer.hpp"
#include "../src/sun.hpp"
#include "../src/timezone.hpp"
#include "worker.hpp"

constexpr double kDay = 86400;
constexpr double kMarkStep = 3 * 3600;  // yolların üstündeki saatlerin arası

struct Spot {
    vakit::Location location{41.0138, 28.9497, 39};  // ilk açılışta İstanbul
    std::string name, detail, zone, country;
    double distance = 0;  // adı verilen yere, km; içindeyse 0
    bool exact_elevation = false;
};

// Hicri tarih ile günün adı gece yarısı değil akşam vaktinde değişir.
struct ReligiousDay {
    double end;  // akşam vakti
    vakit::HijriDate hijri;
    int weekday;
    vakit::HijriMonth month;
};

// Seçilen yere ve güne bağlı sonuçlar
struct Day {
    vakit::Date date;
    double start, end;  // yerel gece yarıları; saatin değiştiği gün 23 veya 25 saattir
    double offset;      // öğledeki UTC farkı, saniye
    vakit::SunEvents sun;
    std::optional<vakit::PrayerTimes> diyanet, tomorrow, yesterday;
    ReligiousDay religious[3];  // önceki, bu ve sonraki gün
    bool starts_light;  // gün başlarken Güneş ufkun üstünde
};

// Yolların üstünde, seçili yerin saatiyle her kMarkStep'te bir
struct Mark {
    double time;
    vakit::Location sun, moon;
};

// Seçilen ana bağlı sonuçlar
struct Now {
    double time = NAN;  // hesaplandığı an; seçili zamandan biraz geride olabilir
    vakit::SunPosition sun;
    vakit::MoonPosition moon;
    vakit::MoonPhase phase;
    vakit::Location subsolar, sublunar;
    std::vector<vakit::Location> sun_path, moon_path;  // önümüzdeki 24 saat
    std::vector<Mark> marks;
    ReligiousDay religious;
};

// Evreler, aralarından biri geçilene dek aynı kalır.
struct Phases {
    double from = 0, to = 0;  // geçerli oldukları aralık; hesaplandıkları an hep içindedir
    double last_new_moon, next[4];  // sonraki yeni ay, ilk dördün, dolunay, son dördün
};

struct Details {
    vakit::SolarPrayerTimes solar;
    vakit::MoonEvents moon;
    Phases phases;
};

// Bir yer, bir an ve onlar için hesaplananlar. Hep birlikte değişir; bir yerin vakitleri başka bir yerin adıyla
// hiç görünmez.
struct Scene {
    Spot spot;
    vakit::TimeZone zone;
    vakit::Method method;
    double time;
    Day day;
    Now now;
    std::optional<Details> details;  // sonradan gelir
};

// Kullanıcının istediği. Yeri, yöntemi veya günü görünenden farklıysa hesabı arka planda yapılır.
struct Wanted {
    Spot spot;
    vakit::TimeZone zone;
    vakit::Method method;
    double time = 0;
    bool changed = true;  // yer veya yöntem
};

vakit::Atmosphere atmosphere(const vakit::Location& location);

// Yalnız arka plandaki işler kullanır.
class SceneCalculator {
public:
    Scene scene(const Wanted& wanted);
    Details details(const Scene& scene);

private:
    std::unique_ptr<vakit::PrayerCalendar> calendar_;  // mevsimi saklar; aynı yerin öbür günleri hemen çıkar
    Phases phases_;
};

class Stage {
public:
    Scene shown;
    Wanted wanted;
    bool live = true;  // şimdiki zaman gösterilir

    // İlk sahne; hesap bitene dek bekler. Açılıştaki iş çağırır, o sırada başka kimse bu nesneye dokunmaz.
    void open(double clock);
    // Her karede: gelen sonuçları alır, gerekeni başlatır, Güneş ile Ay'ı ilerletir. `clock`: şimdiki zaman.
    void update(Worker& worker, double clock, double pixels_per_degree);
    // Hesabı bekleyenleri bırakır; süren iş kendi kopyasıyla biter.
    void forget() { calculating_ = {}, detailing_ = {}; }

    // Görünen sahnenin ve seçili anın ayrıntıları; henüz gelmediyse nullptr.
    const Details* details() const;
    bool calculating() const { return calculating_.valid(); }
    bool detailing() const { return detailing_.valid(); }

private:
    std::shared_ptr<SceneCalculator> calculator_ = std::make_shared<SceneCalculator>();
    std::future<Scene> calculating_;
    std::future<Details> detailing_;  // hep `shown` için
};
