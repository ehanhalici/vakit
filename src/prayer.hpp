// Namaz vakitleri, iki ayrı katmanda:
//  - solar_prayer_times: vakit alametlerinin gökte gerçekten oluştuğu anlar. Yalnız
//    astronomi; temkin, yuvarlama ve takdir yoktur.
//  - PrayerCalendar: Diyanet İşleri Başkanlığı'nın yayımladığı takvim.
//
// Kaynaklar:
//   https://awqatsalah.com/sub/34/tespit-kriterleri   (açılar, temkin, takdir)
//   https://vakithesaplama.diyanet.gov.tr/temkin.php  (temkin)
// Bu belgelerin açık bıraktığı ayrıntılar (güneşin hangi an için hesaplandığı,
// yuvarlama, takdire geçişin başı ve sonu) yayımlanan takvimlerden çıkarılmış ve
// tests/test_diyanet.cpp ile sınanmıştır.
#pragma once

#include <optional>
#include <string_view>
#include <vector>

#include "sun.hpp"

namespace vakit {

// Alametin oluşmadığı günlerde (ör. yazın yüksek enlemde imsak) status Occurs değildir.
struct SolarPrayerTimes {
    SunEvent imsak;   // güneş -18 derecede
    SunEvent gunes;   // üst kenar ufukta (kStandardHorizon)
    double ogle;      // güneş meridyende
    SunEvent ikindi;  // gölge, öğle gölgesinden bir boy uzun (asr-ı evvel)
    SunEvent aksam;
    SunEvent yatsi;   // güneş -17 derecede; Diyanet'in kuzey kuralında -16
};

// country için PrayerCalendar'a bakın.
SolarPrayerTimes solar_prayer_times(Date date, const Location& location,
                                    std::string_view country, double utc_offset);

struct PrayerTimes {  // Unix zamanı
    double imsak, gunes, ogle, ikindi, aksam, yatsi;
    // İmsak veya yatsı güneşin açısıyla değil takdirle (geçiş günleri dahil) bulundu.
    bool estimated;
};

// Bir yerin Diyanet takvimi: temkin ve takdir dahil, güneşin konumu her gün 00:00
// UTC'de bir kez alınır ve sonuç en yakın dakikaya yuvarlanır. Yüksek enlemlerde bir
// günün vakti bütün mevsime bağlı olduğundan mevsim bir kez hesaplanıp saklanır; bu
// yüzden aynı nesne eşzamanlı iş parçacıklarından kullanılmamalıdır.
class PrayerCalendar {
public:
    // country: ISO 3166 iki harfli ülke kodu. Diyanet, takdir yöntemini
    // uyguladığı yaklaşık 44,4° enleminin kuzeyinde ve oraya uzanan ülkelerin çoğunun
    // tamamında yatsıyı 17° yerine 16° ile hesaplar.
    // Boş bırakılırsa karar yalnızca enleme göre verilir.
    PrayerCalendar(const Location& location, std::string_view country);

    // utc_offset (saniye) yalnızca hangi yerel günün istendiğini belirler.
    // Kışın güneşin 16° altından hiç yukarı çıkmadığı kutup çevresinde (yaklaşık
    // 82,5° ötesi) o günler için kural tanımsızdır ve boş değer döner.
    std::optional<PrayerTimes> times(Date date, double utc_offset);

private:
    // Tarihin 00:00 UTC anına göre saniye; temkin dahildir.
    struct Day {
        double imsak, gunes, ogle, ikindi, aksam, yatsi;
        bool estimated;
    };

    Day solar_day(double midnight) const;
    bool build_season(int solstice_year);

    Location location_;
    double yatsi_altitude_;
    int season_year_ = 0;
    bool season_valid_ = false;
    std::vector<Day> season_;  // gündönümü ortada
};

}  // namespace vakit
