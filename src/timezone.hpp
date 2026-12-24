// Saat dilimleri. İki liste vardır: programla gelen data/zones.tsv (tools/build_zones.py) ve
// işletim sistemininki. Hangisi yeniyse o kullanılır; eski telefonlarda sisteminki yıllarca geride
// kalır, güncellenen bir telefonda ise programınkini geçer.
#pragma once

#include <functional>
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

    // Derlenmiş saat dilimi dosyasından (TZif, RFC 9636). Bozuksa veya 64 bitlik bölümü yoksa std::runtime_error.
    static TimeZone from_tzif(std::string_view data);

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
    void read_rule(std::string_view text);  // POSIX TZ
    static double moment(const Rule& rule, int year);
    int by_rule(double time) const;

    int first_ = 0;
    std::vector<Transition> transitions_;
    int standard_ = 0, summer_ = 0;  // son geçişten sonra
    bool has_summer_ = false;
    Rule start_, end_;
};

// İşletim sisteminin saat dilimi listesi
struct SystemZones {
    std::string version;                                       // "2026e"; liste yoksa boş
    std::function<std::string(const std::string& name)> read;  // TZif içeriği; o ad yoksa boş
};
// Bilinen yerlere bakar (Android, Linux, macOS); birden çok liste varsa en yenisi.
SystemZones system_zones();

// Programın ve sistemin listelerinden yeni olanı
class ZoneList {
public:
    ZoneList() = default;
    explicit ZoneList(std::string zones, SystemZones system = system_zones());

    // Sistemin listesinde bulunmayan veya okunamayan yer için programınkine bakılır.
    TimeZone find(const std::string& name) const;
    const std::string& version() const { return version_; }  // kullanılan listenin
    bool from_system() const { return bool(system_); }

private:
    std::string zones_, version_;
    std::function<std::string(const std::string&)> system_;  // programınki yeniyse boş
};

}  // namespace vakit
