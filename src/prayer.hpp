// Namaz vakitleri, iki ayrı katmanda:
//  - solar_prayer_times: vakit alametlerinin gökte gerçekten oluştuğu anlar. Yalnız
//    astronomi; temkin, yuvarlama ve takdir yoktur.
//  - PrayerCalendar: Diyanet İşleri Başkanlığı'nın yayımladığı takvim.
//
// Kaynaklar:
//   https://awqatsalah.com/sub/34/tespit-kriterleri   (açılar, temkin, takdir)
//   https://vakithesaplama.diyanet.gov.tr/temkin.php  (temkin)
//   Din İşleri Yüksek Kurulu, Fetvalar (DİB Yayınları 1066), 194 ve 222  (kerahat)
//   https://www.turktakvim.com/pdf/en.1.pdf           (ikindi kerahatinin açısı; istivanın iki yanı)
// Bu belgelerin açık bıraktığı ayrıntılar (güneşin hangi an için hesaplandığı,
// yuvarlama, takdire geçişin başı ve sonu) yayımlanan takvimlerden çıkarılmış ve
// tests/test_diyanet.cpp ile sınanmıştır.
#pragma once

#include <array>
#include <optional>
#include <string_view>
#include <vector>

#include "sun.hpp"

namespace vakit {

// İkindinin başı: gölge, öğle gölgesinden bir boy (Şafii, Maliki, Hanbeli; Diyanet takvimi) veya iki
// boy (Hanefi) uzun.
enum class Asr { Evvel, Sani };

// Takdirin gerektiği enlemlerde (yaklaşık 44,4° ötesi) imsak ve yatsı. Diyanet'in kendi yöntemi dışındakiler
// imsakın güneşten önce, yatsının akşamdan sonra gecenin en çok ne kadarını alabileceğini söyler; alamet
// oluşmuyor veya bu payı aşıyorsa payın ucu geçerlidir. Gece, akşam ile güneş vakitlerinin arasıdır.
enum class HighLatitude {
    Diyanet,
    Middle,   // yarısı
    Seventh,  // yedide biri
    Angle,    // güneşin açısının altmışta biri: imsakta 18/60, yatsıda 16/60
};

// Takdirin başladığı enlem. Yayımlanan tablolardan: 44,382°'de yok (Mali Zvornik), 44,387°'de var (Cuneo).
// Gündönümünde 16°'lik gerçek yatsı da takdirî yatsıyı bu enlemde (44,39°) geçmeye başlar; daha güneyde
// zaten ondan erkendir.
constexpr double kEstimationLatitude = 44.385;

struct Method {
    Asr asr = Asr::Evvel;
    HighLatitude high_latitude = HighLatitude::Diyanet;
    bool operator==(const Method& other) const { return asr == other.asr && high_latitude == other.high_latitude; }
};

// Alametin oluşmadığı günlerde (ör. yazın yüksek enlemde imsak) status Occurs değildir.
struct SolarPrayerTimes {
    SunEvent imsak;   // güneş -18 derecede
    SunEvent gunes;   // üst kenar ufukta (kStandardHorizon)
    double ogle;      // güneş meridyende
    SunEvent ikindi;  // gölge, öğle gölgesinden bir veya iki boy uzun (Asr)
    SunEvent aksam;
    SunEvent yatsi;   // güneş -17 derecede; Diyanet'in kuzey kuralında -16
};

// country için PrayerCalendar'a bakın.
SolarPrayerTimes solar_prayer_times(Date date, const Location& location,
                                    std::string_view country, double utc_offset, Asr asr = Asr::Evvel);

struct PrayerTimes {  // Unix zamanı
    double imsak, gunes, ogle, ikindi, aksam, yatsi;
    // Kerahat vakitleri: [gunes, israk], [istiva, ogle] ve [isfirar, aksam].
    double israk;    // güneş 5 derece (bir mızrak boyu) yükseldi; bayram namazının da vakti
    double istiva;   // güneşin saat açısı -1,25 derece; öğle vakti +1,25 derecede girer
    double isfirar;  // güneş 5 dereceye indi, gözü kamaştırmıyor
    // Güneş 5 dereceye hiç çıkmıyorsa kerahat öğleye kadar ve ikindinin başından beri sürer; altına hiç
    // inmiyorsa sabah ve ikindi kerahati yoktur (israk == gunes, isfirar == aksam).
    // Güneşin açısıyla değil yüksek enlem yöntemiyle (geçiş günleri dahil) bulundu.
    bool imsak_estimated, yatsi_estimated;
};

// O anda içinde bulunulan vakit. Güneş, öğle ve ikindi vakitlerinin kerahat olan kısmı ayrıdır.
enum class Period { Sabah, GunesKerahati, Kusluk, OgleKerahati, Ogle, Ikindi, IkindiKerahati, Aksam, Yatsi };

// `time`, `times` gününün içinde olmalı. Yüksek enlemde akşam ve yatsı gece yarısını aşabilir, imsak ondan önce
// girebilir; gecenin bu günden taşan ucu komşu günün bugünküyle aynı saatte olan vaktidir.
Period period_at(const PrayerTimes& times, double time);

// İmsaktan yatsıya, günün sırasıyla
constexpr double PrayerTimes::*const kPrayerTimes[] = {&PrayerTimes::imsak,  &PrayerTimes::gunes, &PrayerTimes::ogle,
                                                       &PrayerTimes::ikindi, &PrayerTimes::aksam, &PrayerTimes::yatsi};

// O anda süren ve sıradaki vakit; ikisi de dünün veya yarınınki olabilir. Komşu gün tanımsızsa onun saati NaN'dır.
struct Turn {
    int current, next;  // kPrayerTimes sırası
    double current_time, next_time;
};
Turn turn_at(const PrayerTimes& today, const std::optional<PrayerTimes>& yesterday,
             const std::optional<PrayerTimes>& tomorrow, double time);

// Sabah, öğle ve ikindi kerahati. O gün olmayanın sonu başından büyük değildir.
struct Kerahat {
    double from, to;
};
std::array<Kerahat, 3> kerahats_of(const PrayerTimes& times);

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
    // Yöntem seçilmezse Diyanet'in takvimidir.
    PrayerCalendar(const Location& location, std::string_view country, Method method = {});

    // utc_offset (saniye) yalnızca hangi yerel günün istendiğini belirler.
    // Kışın güneşin 16° altından hiç yukarı çıkmadığı kutup çevresinde (yaklaşık
    // 82,5° ötesi) o günler için Diyanet'in kuralı tanımsızdır ve boş değer döner.
    // `rounded` değilse saniyesiyledir: haritada vaktin sınırı enlemle basamak basamak değil, düzgün ilerler.
    std::optional<PrayerTimes> times(Date date, double utc_offset, bool rounded = true);

private:
    // Tarihin 00:00 UTC anına göre saniye; temkin dahildir.
    struct Day {
        double imsak, gunes, ogle, ikindi, aksam, yatsi;
        double israk, isfirar;
        bool imsak_estimated, yatsi_estimated;
    };

    Day solar_day(const SunEphemeris& at_midnight) const;
    bool build_season(int solstice_year);
    void limit_twilight(const std::vector<SunEphemeris>& midnights);

    Location location_;
    double yatsi_altitude_;
    Method method_;
    int season_year_ = 0;
    bool season_valid_ = false;
    std::vector<Day> season_;  // gündönümü ortada
};

}  // namespace vakit
