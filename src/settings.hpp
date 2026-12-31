// Programın hatırladığı ayarlar ve işletim sistemine göre saklandığı yer.
// Biçim, elle de düzenlenebilen "ad = değer" satırlarıdır.
#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include "prayer.hpp"
#include "sounds.hpp"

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

// Kullanıcı seçmediyse, dosyada yazmıyorsa veya tanınmıyorsa: Diyanet takvimi gibi, erken ikindi.
constexpr Method kUsualMethod = {Asr::Evvel, HighLatitude::Diyanet};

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
// Android widget'ı ve alarmlar kullanır; uygulama her seçimde yazar.
struct SavedPlace {
    std::string name, country, zone;
    Location location;
    Method method = kUsualMethod;
};
std::optional<SavedPlace> load_place(const std::filesystem::path& directory);
bool save_place(const std::filesystem::path& directory, const SavedPlace& place);

// Alarmın bağlı olduğu an. Güneş vaktinde Kerahat öğle kerahatinin başı, Exit sabah kerahatinin sonudur;
// güneşin girişi imsakın çıkışıdır, ayrıca yoktur.
enum class AlarmEdge { Enter, Kerahat, Exit };
constexpr AlarmEdge kAlarmEdges[] = {AlarmEdge::Enter, AlarmEdge::Kerahat, AlarmEdge::Exit};
constexpr bool alarm_exists(int prayer, AlarmEdge edge) {  // kPrayerTimes sırası
    return edge == AlarmEdge::Enter ? prayer != 1 : edge == AlarmEdge::Exit || prayer == 1 || prayer == 3;
}
// En çok bu kadar dakika kala. İmsakınki uzundur: sahura veya gece namazına saatler önceden kalkılır.
constexpr int alarm_limit(int prayer, AlarmEdge edge) { return edge != AlarmEdge::Enter ? 90 : prayer == 0 ? 300 : 60; }

struct Sound {
    std::string name = kUsualSound;  // src/sounds.hpp
    bool endless = false;            // kapatılana kadar çalar
    bool operator==(const Sound& other) const { return name == other.name && endless == other.endless; }
    bool operator!=(const Sound& other) const { return !(*this == other); }
};

struct Alarms {
    static constexpr int kOff = -1;
    std::array<std::array<int, 3>, 6> minutes;  // o ana kaç dakika kala; 0 tam o an
    std::array<std::array<Sound, 3>, 6> sounds;  // alarm kaldırılsa da durur, yeniden kurulunca aynı sesle çalar
    std::optional<Sound> common;  // varsa bütün alarmların sesi budur
    Alarms() { for (auto& prayer : minutes) prayer.fill(kOff); }
    int& at(int prayer, AlarmEdge edge) { return minutes[std::size_t(prayer)][std::size_t(edge)]; }
    int at(int prayer, AlarmEdge edge) const { return minutes[std::size_t(prayer)][std::size_t(edge)]; }
    Sound& sound(int prayer, AlarmEdge edge) { return common ? *common : sounds[std::size_t(prayer)][std::size_t(edge)]; }
    const Sound& sound(int prayer, AlarmEdge edge) const { return common ? *common : sounds[std::size_t(prayer)][std::size_t(edge)]; }
    bool any() const { return minutes != Alarms().minutes; }
    bool operator!=(const Alarms& other) const { return minutes != other.minutes || sounds != other.sounds || common != other.common; }
};

// Dosya: <directory>/alarm.conf. Yazmayan, tanınmayan veya sınırı aşan alarm kapalıdır, tanınmayan ses kUsualSound olur.
Alarms load_alarms(const std::filesystem::path& directory);
bool save_alarms(const std::filesystem::path& directory, const Alarms& alarms);

}  // namespace vakit
