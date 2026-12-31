// Alarm sesleri: programla gelen hazır sesler ve kullanıcının eklediği dosyalar. Eklenen dosya ayar klasörüne
// kopyalanır (<ayarlar>/sesler), aslı silinse de çalar.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace vakit {

struct ReadySound {
    const char *name, *title, *file;  // ayar dosyasındaki adı, ekrandaki adı, data/ içindeki dosyası
};
constexpr ReadySound kReadySounds[] = {{"iki-ton", "İki ton", "alarm.wav"},
                                       {"damla", "Su damlası", "ses-damla.wav"},
                                       {"kus", "Kuş sesi", "ses-kus.wav"},
                                       {"yukselen", "Yavaş yükselen", "ses-yukselen.wav"}};
constexpr const char* kUsualSound = kReadySounds[0].name;

// Eklenen sesin adı "dosya:sabah.mp3" biçimindedir. Ayar dosyasından okunan ad klasörün dışını gösteremez.
bool known_sound(const std::string& name);
std::string sound_title(const std::string& name);

// Çalınacak dosya: eklenen sesin tam yolu, hazır sesin data/ içindeki adı. Eklenen dosya silinmişse ilk hazır ses.
std::filesystem::path sound_file(const std::filesystem::path& settings, const std::string& name);

std::vector<std::string> own_sounds(const std::filesystem::path& settings);  // adları, sıralı
bool sound_like(const std::filesystem::path& file);                          // uzantısı bir ses dosyasınınki mi?

// Dosyayı `title` adıyla ekler; aynı adda başkası varsa sonuna sayı koyar. Eklenenin adı; kopyalanamazsa boş.
std::string add_sound(const std::filesystem::path& settings, const std::filesystem::path& file, std::string title);
void remove_sound(const std::filesystem::path& settings, const std::string& name);  // yalnız ekleneni ve kopyasını

// Alarm bir kez çalıyorsa en çok, kapatana kadar çalıyorsa da en çok bu kadar sürer, saniye.
constexpr double kOnceSeconds = 30, kEndlessSeconds = 600;

}  // namespace vakit
