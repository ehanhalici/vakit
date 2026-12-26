#include "settings.hpp"

#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <system_error>

namespace vakit {
namespace {

namespace fs = std::filesystem;

constexpr char kFolder[] = "vakit", kFile[] = "vakit.conf";

// Asr ve HighLatitude sırasıyla
constexpr const char* kAsr[] = {"erken", "sonraki"};
constexpr const char* kHighLatitude[] = {"diyanet", "gece-yarisi", "yedide-bir", "aci"};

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
    std::ifstream file(directory / kFile);
    std::string place;
    std::optional<double> latitude, longitude;
    Method method = kUsualMethod;
    for (std::string line; std::getline(file, line);) {
        std::size_t equals = line.find('=');
        if (line[0] == '#' || equals == std::string::npos) continue;
        std::string name = trim(line.substr(0, equals)), value = trim(line.substr(equals + 1));
        if (name == "yer") place = value;
        else if (name == "enlem") latitude = parse_number(value);
        else if (name == "boylam") longitude = parse_number(value);
        else if (name == "ikindi") parse_choice(value, kAsr, method.asr);
        else if (name == "yuksek-enlem") parse_choice(value, kHighLatitude, method.high_latitude);
    }
    if (!latitude || !longitude || !(*latitude >= -90 && *latitude <= 90) ||
        !(*longitude >= -180 && *longitude <= 180)) return {};
    return Settings{place, *latitude, *longitude, method};
}

bool save_settings(const fs::path& directory, const Settings& settings) {
    if (directory.empty()) return false;
    std::error_code error;
    fs::create_directories(directory, error);
    fs::path target = directory / kFile, draft = target;
    draft += ".yeni";
    {
        std::ofstream file(draft);
        file.imbue(std::locale::classic());
        file << "# Vakit: son seçilen yer ve hesap yöntemi\n"
             << "yer = " << settings.place << '\n'
             << std::fixed << std::setprecision(6) << "enlem = " << settings.latitude << '\n'
             << "boylam = " << settings.longitude << '\n'
             << "ikindi = " << kAsr[int(settings.method.asr)] << '\n'
             << "yuksek-enlem = " << kHighLatitude[int(settings.method.high_latitude)] << '\n';
        if (!file.flush()) return false;
    }
    fs::rename(draft, target, error);
    return !error;
}

}  // namespace vakit
