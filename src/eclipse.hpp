// Güneş ve Ay tutulmaları (IAU SOFA + JPL DE441). Anlar Unix zamanı (UTC, saniye), açılar derecedir.
//
// Güneş tutulmasında Güneş'i Ay, Ay tutulmasında Ay'ı yerin gölgesi örter. Ay'ın yalnız yarı gölgeden geçtiği
// tutulmalar gözle seçilmediğinden sayılmaz.
#pragma once

#include <optional>
#include <vector>

#include "sun.hpp"

namespace vakit {

// Örtülen diskin (Güneş veya Ay) yarıçapı 1'dir; örten, `ratio` yarıçapında ve ondan (x, y) ötededir.
struct EclipseView {
    double x, y;     // sağa ve yukarı
    double ratio;
    double covered;  // örtülen diskin örtülü alanı, 0-1
};

struct Eclipse {
    bool solar;
    double start, greatest, end;  // yeryüzünün herhangi bir yerinde
    // Verilen yerden, cisim ufkun üstündeyken:
    bool visible;
    double from = 0, to = 0;
    bool rises = false, sets = false;  // from doğuş, to batış anıdır; tutulma o sırada sürüyor
    double peak = 0, covered = 0;      // en çok örtüldüğü an ve o andaki örtülü alan
    double full_from = 0, full_to = 0;  // tam veya halkalı tutulma; yoksa ikisi de 0
    bool annular = false;               // halkalı: Ay, Güneş'ten küçük görünür
    bool full() const { return full_from < full_to; }
};

// [from, to) aralığına değen tutulma. Bir günde en çok bir tutulma olur.
std::optional<Eclipse> find_eclipse(double from, double to, const Location& location);

// O an yerin göğündeki hâli; yukarısı başucudur. Cisim ufkun altındaysa da hesaplanır.
EclipseView eclipse_view(bool solar, double time, const Location& location);
// Yer merkezinden; yukarısı kuzeydir.
EclipseView eclipse_view(bool solar, double time);

// Güneş'in o an yeryüzünün neresinde ne kadar örtülü olduğu: 255 tam örtülü. İlk satır kuzey kutbunda, ilk sütun
// 180 derece batıdadır. Gece olan yerde 0'dır.
std::vector<unsigned char> eclipse_shadow(double time, int width, int height);

}  // namespace vakit
