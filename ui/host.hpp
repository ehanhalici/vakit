// Arayüzün çalıştığı işletim sisteminden istedikleri. Her giriş noktası (desktop/, android/)
// bunu kendi doldurur; ui/ içinde başka işletim sistemi bilgisi yoktur.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

using GlFunction = void (*)();

struct Host {
    // "data/..." dosyasının belleğe eşlenmiş hâli; program boyunca geçerlidir. Açılamazsa hata fırlatır.
    // Başka iş parçacığından çağrılabilir.
    std::function<std::string_view(const char* name)> file;
    std::string font;                // sistemin yazı tipi dosyası; boşsa ImGui'ninki
    std::filesystem::path settings;  // ayar klasörü
    float density = 1;               // bir arayüz birimindeki (dp) piksel
    bool large_type = false;         // iri yazılar da yüklensin; büyük pencerenin yerleşimi onlarsız kurulmaz
    int map_width = 4320;            // dünya dokusunun genişliği: 4320 veya 2160
    GlFunction (*gl)(const char* name) = nullptr;  // OpenGL işlevinin adresi; bulunamayan olmadan da çalışılır
};
