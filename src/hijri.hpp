// Diyanet İşleri Başkanlığı'nın hicri takvimi.
//
// Ölçüt (1978 İstanbul Rü'yet-i Hilal Konferansı,
// https://vakithesaplama.diyanet.gov.tr/haritalar.php): içtimadan sonra Ay ile güneş
// arası en az 8 derece, güneş batarken Ay'ın yüksekliği en az 5 derece; hilalin
// dünyanın herhangi bir yerinde görülebilmesi bütün dünya için yeter. Görülme güneş
// battıktan sonradır; gündüz görülmesi hesaba katılmaz.
//
// Belgenin açık bıraktığı, yayımlanan 2022-2035 takvimlerinden çıkarılan ayrıntılar:
//  - İlk görünüş, yer merkezinden açının 8 dereceye ulaştığı andır. Ay, bu anın UTC
//    tarihinden sonraki gün başlar.
//  - İlk görünüş UTC gece yarısını geçtiği hâlde Amerika ana karasında hâlâ önceki
//    günün akşamıysa ve hilal orada (kırılma dahil 5 derece) görülebiliyorsa, ay bir gün
//    erken başlar; yeter ki içtima Yeni Zelanda'da imsaktan önce olsun.
#pragma once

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

// Diyanet tablolarındaki gibi, miladi günün tamamına verilen tarih. Dinen gün
// akşamla başlar: o günün akşam vaktinden sonra ertesi günün hicri tarihi geçerlidir.
HijriDate hijri_date(Date date);

}  // namespace vakit
