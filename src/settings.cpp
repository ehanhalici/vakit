#include "settings.hpp"

#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <locale>
#include <map>
#include <sstream>
#include <system_error>

namespace vakit {
namespace {

namespace fs = std::filesystem;

constexpr char kFolder[] = "vakit", kFile[] = "vakit.conf", kPlaceFile[] = "yer.conf", kAlarmFile[] = "alarm.conf";

// Asr ve HighLatitude sırasıyla
constexpr const char* kAsr[] = {"erken", "sonraki"};
constexpr const char* kHighLatitude[] = {"diyanet", "gece-yarisi", "yedide-bir", "aci"};

// Alarmın dosyadaki adı: "ogle-cikis"
std::string alarm_name(int prayer, AlarmEdge edge) {
    constexpr const char* kPrayer[] = {"imsak", "gunes", "ogle", "ikindi", "aksam", "yatsi"};
    constexpr const char* kEdge[] = {"giris", "kerahat", "cikis"};
    return std::string(kPrayer[prayer]) + "-" + kEdge[int(edge)];
}

// `value` listedeyse karşılığı olan seçenek, değilse `choice` olduğu gibi kalır.
template <class Choice, std::size_t N>
void parse_choice(const std::string& value, const char* const (&names)[N], Choice& choice) {
    for (std::size_t i = 0; i < N; ++i) if (value == names[i]) choice = Choice(i);
}

std::string trim(const std::string& text) {
    const char* const blank = " \t\r";
    std::size_t first = text.find_first_not_of(blank);
    return first == std::string::npos ? "" : text.substr(first, text.find_last_not_of(blank) - first + 1);
}

// Ondalık ayracı, sistemin dili ne olursa olsun noktadır.
std::optional<double> parse_number(const std::string& text) {
    std::istringstream stream(text);
    stream.imbue(std::locale::classic());
    double value;
    if (!(stream >> value) || !(stream >> std::ws).eof()) return {};
    return value;
}

// "ad = değer" satırları; okunamazsa boş.
using Values = std::map<std::string, std::string>;
Values read_values(const fs::path& path) {
    Values values;
    std::ifstream file(path);
    for (std::string line; std::getline(file, line);) {
        const std::size_t equals = line.find('=');
        if (line[0] != '#' && equals != std::string::npos) values[trim(line.substr(0, equals))] = trim(line.substr(equals + 1));
    }
    return values;
}

constexpr char kCommon[] = "ortak", kYes[] = "evet";

// "ogle-cikis-ses = damla", "ogle-cikis-surekli = evet"
Sound read_sound(Values& values, const std::string& alarm) {
    Sound sound;
    if (const std::string& name = values[alarm + "-ses"]; known_sound(name)) sound.name = name;
    sound.endless = values[alarm + "-surekli"] == kYes;
    return sound;
}

void write_sound(std::ostream& file, const std::string& alarm, const Sound& sound) {
    file << alarm << "-ses = " << sound.name << '\n';
    if (sound.endless) file << alarm << "-surekli = " << kYes << '\n';
}

// Yer ve yöntem, iki dosyada da aynı adlarla yazılıdır.
Method read_method(Values& values) {
    Method method = kUsualMethod;
    parse_choice(values["ikindi"], kAsr, method.asr);
    parse_choice(values["yuksek-enlem"], kHighLatitude, method.high_latitude);
    return method;
}

std::optional<Location> read_location(Values& values) {
    const std::optional<double> latitude = parse_number(values["enlem"]), longitude = parse_number(values["boylam"]);
    if (!latitude || !longitude || !(*latitude >= -90 && *latitude <= 90) ||
        !(*longitude >= -180 && *longitude <= 180)) return {};
    return Location{*latitude, *longitude, parse_number(values["rakim"]).value_or(0)};
}

void write_common(std::ostream& file, double latitude, double longitude, Method method) {
    file << std::fixed << std::setprecision(6) << "enlem = " << latitude << '\n'
         << "boylam = " << longitude << '\n'
         << "ikindi = " << kAsr[int(method.asr)] << '\n'
         << "yuksek-enlem = " << kHighLatitude[int(method.high_latitude)] << '\n';
}

// Yarım dosya kalmasın diye önce yanına yazıp yerine taşır.
bool write_file(const fs::path& directory, const char* name, const std::function<void(std::ostream&)>& write) {
    if (directory.empty()) return false;
    std::error_code error;
    fs::create_directories(directory, error);
    fs::path target = directory / name, draft = target;
    draft += ".yeni";
    {
        std::ofstream file(draft);
        file.imbue(std::locale::classic());
        write(file);
        if (!file.flush()) return false;
    }
    fs::rename(draft, target, error);
    return !error;
}

}  // namespace

fs::path read_environment(const char* name) {
#ifdef _WIN32
    // Kullanıcı adında Türkçe harf olabilir; dar karakterli getenv onu bozar.
    const wchar_t* value = _wgetenv(std::wstring(name, name + std::char_traits<char>::length(name)).c_str());
#else
    const char* value = std::getenv(name);
#endif
    return value ? fs::path(value) : fs::path();
}

fs::path config_directory(Platform platform, const Environment& environment) {
    fs::path base;
    switch (platform) {
        case Platform::Linux:
            base = environment("XDG_CONFIG_HOME");
            // XDG kuralı: tam yol değilse yok sayılır.
            if (!base.is_absolute()) {
                base = environment("HOME");
                if (!base.empty()) base /= ".config";
            }
            break;
        case Platform::MacOs:
            base = environment("HOME");
            if (!base.empty()) base = base / "Library" / "Application Support";
            break;
        case Platform::Windows:
            base = environment("APPDATA");
            break;
        case Platform::Android:
            break;
    }
    return base.empty() ? base : base / kFolder;
}

std::optional<Settings> load_settings(const fs::path& directory) {
    if (directory.empty()) return {};
    Values values = read_values(directory / kFile);
    const std::optional<Location> location = read_location(values);
    if (!location) return {};
    return Settings{values["yer"], location->latitude, location->longitude, read_method(values)};
}

bool save_settings(const fs::path& directory, const Settings& settings) {
    return write_file(directory, kFile, [&](std::ostream& file) {
        file << "# Vakit: son seçilen yer ve hesap yöntemi\n"
             << "yer = " << settings.place << '\n';
        write_common(file, settings.latitude, settings.longitude, settings.method);
    });
}

std::optional<SavedPlace> load_place(const fs::path& directory) {
    if (directory.empty()) return {};
    Values values = read_values(directory / kPlaceFile);
    const std::optional<Location> location = read_location(values);
    if (!location || values["dilim"].empty()) return {};
    return SavedPlace{values["yer"], values["ulke"], values["dilim"], *location, read_method(values)};
}

bool save_place(const fs::path& directory, const SavedPlace& place) {
    return write_file(directory, kPlaceFile, [&](std::ostream& file) {
        file << "# Vakit: widget'ın yeri; uygulama yazar\n"
             << "yer = " << place.name << '\n'
             << "ulke = " << place.country << '\n'
             << "dilim = " << place.zone << '\n'
             << "rakim = " << place.location.elevation << '\n';
        write_common(file, place.location.latitude, place.location.longitude, place.method);
    });
}

Alarms load_alarms(const fs::path& directory) {
    Alarms alarms;
    if (directory.empty()) return alarms;
    Values values = read_values(directory / kAlarmFile);
    if (values.count(std::string(kCommon) + "-ses")) alarms.common = read_sound(values, kCommon);
    for (int prayer = 0; prayer < 6; ++prayer) {
        for (const AlarmEdge edge : kAlarmEdges) {
            if (!alarm_exists(prayer, edge)) continue;
            alarms.sounds[std::size_t(prayer)][std::size_t(edge)] = read_sound(values, alarm_name(prayer, edge));
            const auto found = values.find(alarm_name(prayer, edge));
            if (found == values.end()) continue;
            const double minutes = parse_number(found->second).value_or(Alarms::kOff);
            if (minutes >= 0 && minutes <= alarm_limit(prayer, edge)) alarms.at(prayer, edge) = int(minutes);
        }
    }
    return alarms;
}

bool save_alarms(const fs::path& directory, const Alarms& alarms) {
    return write_file(directory, kAlarmFile, [&](std::ostream& file) {
        file << "# Vakit: alarmlar, o ana kaç dakika kala; yazmayan kapalıdır\n";
        if (alarms.common) write_sound(file, kCommon, *alarms.common);
        for (int prayer = 0; prayer < 6; ++prayer) {
            for (const AlarmEdge edge : kAlarmEdges) {
                if (const int minutes = alarms.at(prayer, edge); minutes >= 0) file << alarm_name(prayer, edge) << " = " << minutes << '\n';
                if (const Sound& sound = alarms.sounds[std::size_t(prayer)][std::size_t(edge)]; !(sound == Sound())) write_sound(file, alarm_name(prayer, edge), sound);
            }
        }
    });
}

}  // namespace vakit
