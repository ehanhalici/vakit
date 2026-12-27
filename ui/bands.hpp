// Haritanın üstündeki renk kuşakları: vakitler ve gece. Bir kuşak her enlemde güneşin belli bir saat açısında başlar;
// bu yüzden enleme göre bir kez çıkarılan eğrilerdir, yer döndükçe haritanın üstünde kayarlar. Resim olmadıklarından
// ne kadar yakınlaşılsa da kenarları keskin kalır. Çizim MapView'dadır; burası salt hesaptır.
#pragma once

#include <array>
#include <optional>
#include <vector>

#include "../src/prayer.hpp"

// Kuzeyden güneye satırlar; iki satırın arası düzdür. Sıçrama, araları binde bir derece olan iki satırdır.
struct Bands {
    int count = 0;                  // bir satırdaki kuşak
    std::vector<double> latitudes;  // satır başına
    std::vector<float> starts;      // satır başına `count` boylam, azalmaz; kuşaklar 360 derecede bir yinelenir. Tanımsız satırda NaN
};

// Bir günün vakitleri. Kuşaklar Period sırasında; başlangıçları, boylamı 0 olan yerde günün 00:00 UTC'sinden derece
// olarak uzaklıktır (15 derece bir saat). Uzun sürer: işler sırayla start, bütün satırlar için measure, sonra bütün
// satırlar için refine, take. measure ve refine'ın satırları iş parçacıklarına bölünebilir.
class PeriodCurves {
public:
    static constexpr int kRows = 721;  // çeyrek derecede bir
    static constexpr int kPeriods = 9;

    void start(double midnight, const vakit::Method& method);
    void measure(int first, int last);
    void refine(int first, int last);
    Bands take();

private:
    struct Row {
        double latitude;
        bool defined;       // kutupta bazı günler vakit tanımsızdır
        bool estimated[2];  // imsak ve yatsı
        std::array<double, kPeriods> starts;
    };
    Row row(vakit::PrayerCalendar& calendar, double latitude) const;
    void split(const Row& above, const Row& below, std::vector<Row>& out) const;
    void smooth(std::vector<Row>& rows) const;

    vakit::Method method_;
    double midnight_ = 0;
    std::vector<vakit::PrayerCalendar> calendars_;  // satırların; mevsimleri saklarlar
    std::vector<Row> rows_;
    std::vector<std::vector<Row>> between_;  // satırla sonraki arasına eklenenler
};

// Güneş'in ufkun altında olduğu yerler: iki kuşak, gece ve gündüz. Başlangıçlar, Güneş'in tepede olduğu boylamdan uzaklıktır.
Bands night_bands(double sun_latitude);
