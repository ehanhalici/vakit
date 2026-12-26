// Programın hatırladığı ayarlar ve işletim sistemine göre saklandığı yer.
// Biçim, elle de düzenlenebilen "ad = değer" satırlarıdır.
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include "prayer.hpp"

namespace vakit {

enum class Platform { Linux, MacOs, Windows, Android };

// Derlendiği işletim sistemi.
constexpr Platform current_platform() {
#if defined(__ANDROID__)
    return Platform::Android;
#elif defined(_WIN32)
    return Platform::Windows;
#elif defined(__APPLE__)
    return Platform::MacOs;
#else
    return Platform::Linux;
#endif
}

// Ortam değişkenini okur; tanımsızsa boş yol.
using Environment = std::function<std::filesystem::path(const char* name)>;
std::filesystem::path read_environment(const char* name);

// Ayar klasörü; klasörü oluşturmaz. Yeri bulunamazsa boş yol.
//   Linux:    $XDG_CONFIG_HOME/vakit, yoksa ~/.config/vakit
//   macOS:    ~/Library/Application Support/vakit
//   Windows:  %APPDATA%\vakit
//   Android:  boş; orada klasörü uygulama verir (ANativeActivity::internalDataPath)
std::filesystem::path config_directory(Platform platform = current_platform(),
                                       const Environment& environment = read_environment);

// Kullanıcı seçmediyse, dosyada yazmıyorsa veya tanınmıyorsa: Hanefi ikindisi, yüksek enlemde Diyanet.
constexpr Method kUsualMethod = {Asr::Sani, HighLatitude::Diyanet};

struct Settings {
    std::string place;  // yerin adı; koordinatı aynı olan yerleri ayırmaya yarar, boş olabilir
    double latitude, longitude;
    Method method = kUsualMethod;
};

// Dosya: <directory>/vakit.conf. Dosya yoksa veya bozuksa boş döner.
std::optional<Settings> load_settings(const std::filesystem::path& directory);

// Klasörü gerekirse oluşturur. Yarım dosya kalmasın diye önce yanına yazıp yerine
// taşır. Yazılamazsa false.
bool save_settings(const std::filesystem::path& directory, const Settings& settings);

// Seçilen yerin, vakitleri yer listesini okumadan hesaplamaya yeten bilgisi: <directory>/yer.conf.
// Android widget'ı kullanır; uygulama her seçimde yazar.
struct SavedPlace {
    std::string name, country, zone;
    Location location;
    Method method = kUsualMethod;
};
std::optional<SavedPlace> load_place(const std::filesystem::path& directory);
bool save_place(const std::filesystem::path& directory, const SavedPlace& place);

}  // namespace vakit
