// Diyanet İşleri Başkanlığı'nın hicri takvimi.
//
// Ölçüt (1978 İstanbul Rü'yet-i Hilal Konferansı,
// https://vakithesaplama.diyanet.gov.tr/haritalar.php): içtimadan sonra Ay ile güneş
// arası en az 8 derece, güneş batarken Ay'ın yüksekliği en az 5 derece; hilalin
// dünyanın herhangi bir yerinde görülebilmesi bütün dünya için yeter. Görülme güneş
// battıktan sonradır; gündüz görülmesi hesaba katılmaz.
//
// Uygulanan içtihat Ebû Hanîfe ile İmam Muhammed'inkidir: gündüz görülen hilal, öğleden önce
// de olsa gelecek geceye aittir. Ebû Yûsuf'a göre öğleden önce görülen önceki geceye aittir;
// bu uygulanmaz. Diyanet imam adı vermez, eşleştirme ölçütün akşam görülmesinden çıkarıldı.
//
// 2016 İstanbul Hicri Takvim Birliği Kongresi'nin tekli takvim kuralı
// (https://tarjih.or.id/wp-content/uploads/2025/06/Pocket-Book-of-KHGT.pdf, s. 44-45):
//  - Ay, hilalin ilk görünüşünün UTC tarihinden sonraki gün başlar. İlk görünüş, yer
//    merkezinden açının 8 dereceye ulaştığı andır (Diyanet haritalarından ölçüldü).
//  - İlk görünüş UTC gece yarısını geçtiği hâlde Amerika ana karasında hâlâ önceki
//    günün akşamıysa ve hilal orada görülebiliyorsa, ay bir gün erken başlar; yeter ki
//    içtima Yeni Zelanda'da imsaktan önce olsun.
// 5 derecenin kırılma dahil yükseklik olduğu, yayımlanan takvimden çıkarıldı.
#pragma once

#include "prayer.hpp"
#include "sun.hpp"

namespace vakit {

struct HijriDate {
    int year, month, day;
};

struct HijriMonth {
    int year, month;
    double conjunction;       // içtima
    double first_visibility;  // hilalin yeryüzünde ilk görülebileceği an
    Date first_day;
    // Resmî takvim bu ayda yukarıdaki kuraldan ayrılıyor; ilk gün resmî takvimdendir.
    bool exception;
};

HijriMonth hijri_month(int year, int month);

constexpr const char* kHijriMonths[] = {"Muharrem", "Safer", "Rebiülevvel", "Rebiülahir",
                                        "Cemaziyelevvel", "Cemaziyelahir", "Recep", "Şaban",
                                        "Ramazan", "Şevval", "Zilkade", "Zilhicce"};
constexpr const char* kDays[] = {"Pazartesi", "Salı", "Çarşamba", "Perşembe", "Cuma", "Cumartesi", "Pazar"};
int weekday_of(Date date);  // kDays sırası

// Diyanet tablolarındaki gibi, miladi günün tamamına verilen tarih.
HijriDate hijri_date(Date date);

// Dinen gün akşamla başlar. Verilen anda hicri tarihi geçerli olan miladi gün:
// Diyanet'in akşam vaktinden itibaren ertesi gündür, hicri tarih hijri_date ile bulunur.
// Akşam vaktinin tanımsız olduğu kutup günlerinde gün, yerel saatle 18:00'de değişir.
Date religious_date(double time, double utc_offset, PrayerCalendar& calendar);
// Miladi `date` gününün dinen bittiği an
double religious_day_end(Date date, double utc_offset, PrayerCalendar& calendar);

}  // namespace vakit
