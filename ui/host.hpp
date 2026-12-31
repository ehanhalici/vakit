// Arayüzün çalıştığı işletim sisteminden istedikleri. Her giriş noktası (desktop/, android/)
// bunu kendi doldurur; ui/ içinde başka işletim sistemi bilgisi yoktur.
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using GlFunction = void (*)();

enum class SoundState { Silent, Playing, Failed };  // dinletilen ses; Failed: çalınamadı

struct ListedSound {
    std::string title, address;  // adres: Host::pick_sound'a verilir
};

struct PickedSound {
    std::filesystem::path file;  // boşsa kullanıcı vazgeçti veya `error` oldu
    std::string title, error;
    std::optional<std::vector<ListedSound>> list;  // Host::list_sounds: seçilecek sesler
};

struct Host {
    // "data/..." dosyasının belleğe eşlenmiş hâli; program boyunca geçerlidir. Açılamazsa hata fırlatır.
    // Başka iş parçacığından çağrılabilir.
    std::function<std::string_view(const char* name)> file;
    std::string font;                // sistemin yazı tipi dosyası; boşsa ImGui'ninki
    std::filesystem::path settings;  // ayar klasörü
    float density = 1;               // bir arayüz birimindeki (dp) piksel
    bool large_type = false;         // iri yazılar da yüklensin; onlarsız büyük pencerede de yazılar orta boydur
    int map_width = 4320;            // dünya dokusunun genişliği: 4320 veya 2160
    std::function<void()> alarms_changed;  // alarmlar veya onları değiştiren yer ve yöntem kaydedildi (src/settings.hpp)
    std::function<const char*()> alarm_warning;  // alarmın haber vermesine engel, "bildirim izni kapalı"; yoksa nullptr
    std::function<void(const std::string& name)> play_sound;  // sesi dinletir (src/sounds.hpp); ad boşsa susar
    std::function<SoundState()> sound_state;
    std::function<void()> list_sounds;  // telefondaki sesleri ister; izin verilmezse sistemin dosya seçicisi açılır. Yoksa arayüz klasörleri kendi gezer
    std::function<void(const std::string& address)> pick_sound;  // listedeki sesi alır; adres boşsa sistemin dosya seçicisini açar
    std::function<std::optional<PickedSound>()> picked_sound;  // liste gelince veya seçim bitince bir kez döner
    GlFunction (*gl)(const char* name) = nullptr;  // OpenGL işlevinin adresi; bulunamayan olmadan da çalışılır
};
