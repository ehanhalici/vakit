// Diyanet İşleri Başkanlığı yöntemiyle namaz vakitleri.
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

enum class Method {
    // Yayımlanan takvimle aynı: güneşin konumu her gün 00:00 UTC'de bir kez
    // alınır, sonuç en yakın dakikaya yuvarlanır.
    DiyanetCalendar,
    // Aynı açı, temkin ve takdir kuralları, güneşin her vaktin kendi anındaki
    // konumuyla; yuvarlanmaz. Resmî takvimden 1-2 dakika ayrılabilir.
    Astronomical,
};

struct PrayerTimes {  // Unix zamanı
    double imsak, gunes, ogle, ikindi, aksam, yatsi;
    // İmsak veya yatsı güneşin açısıyla değil takdirle (geçiş günleri dahil) bulundu.
    bool estimated;
};

// Bir yerin takvimi. Yüksek enlemlerde bir günün vakti bütün mevsime bağlı
// olduğundan mevsim bir kez hesaplanıp saklanır; bu yüzden aynı nesne
// eşzamanlı iş parçacıklarından kullanılmamalıdır.
class PrayerCalendar {
public:
    // country: ISO 3166 iki harfli ülke kodu. Diyanet, toprağı 44,5° enleminin
    // kuzeyine uzanan ülkelerin tamamında yatsıyı 17° yerine 16° ile hesaplar.
    // Boş bırakılırsa karar yalnızca enleme göre verilir.
    PrayerCalendar(const Location& location, std::string_view country,
                   Method method = Method::DiyanetCalendar);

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
    Method method_;
    double yatsi_altitude_;
    int season_year_ = 0;
    bool season_valid_ = false;
    std::vector<Day> season_;  // gündönümü ortada
};

}  // namespace vakit
