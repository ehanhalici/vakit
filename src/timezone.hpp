// Saat dilimleri. İşletim sisteminin verisine bakmaz: eski telefonlarda o veri yıllarca geride
// kalır, Windows'ta ise IANA adları yoktur. Veri data/zones.tsv'dir (tools/build_zones.py).
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace vakit {

class TimeZone {
public:
    TimeZone() = default;  // UTC

    // `zones`, zones.tsv'nin içeriğidir. "Etc/GMT-3" gibi sabit farklar (işareti ters: UTC+3)
    // dosyada aranmaz. Bilinmeyen adda std::runtime_error.
    TimeZone(std::string_view zones, std::string_view name);

    // O andaki UTC farkı, saniye; doğu artı.
    double offset(double time) const;

    // Yerel saatin UTC anı. `local`, saat dilimi yokmuş gibi yazılmış Unix zamanıdır.
    // Saat geri alınınca iki kez yaşanan anın ilki; ileri alınınca atlanan an, atlama kadar ileri.
    double from_local(double local) const;

private:
    struct Transition {
        double time;
        int offset;
    };
    // Yılın bir günü: Mm.w.d, Jn veya n; saniye olarak o günün yerel saati
    struct Rule {
        char kind = 'M';
        int month = 0, week = 0, day = 0, seconds = 7200;
    };
    static double moment(const Rule& rule, int year);
    int by_rule(double time) const;

    int first_ = 0;
    std::vector<Transition> transitions_;
    int standard_ = 0, summer_ = 0;  // son geçişten sonra
    bool has_summer_ = false;
    Rule start_, end_;
};

}  // namespace vakit
