#include "sounds.hpp"

#include <algorithm>
#include <cctype>
#include <system_error>

namespace vakit {
namespace {

namespace fs = std::filesystem;

const std::string kOwn = "dosya:";

fs::path folder(const fs::path& settings) { return settings / "sesler"; }

bool is_own(const std::string& name) {
    return name.size() > kOwn.size() && name.compare(0, kOwn.size(), kOwn) == 0 && name.find_first_of("/\\") == std::string::npos && name[kOwn.size()] != '.';
}

const ReadySound* ready(const std::string& name) {
    for (const ReadySound& sound : kReadySounds) if (name == sound.name) return &sound;
    return nullptr;
}

// Ayar dosyasının satırına ve dosya sistemine uyan ad. Dört baytlık harfler (emoji) Java ile C++ arasında farklı yazılır.
std::string plain(const std::string& title) {
    std::string text;
    for (std::size_t i = 0; i < title.size(); ++i) {
        const unsigned char letter = static_cast<unsigned char>(title[i]), next = i + 1 < title.size() ? static_cast<unsigned char>(title[i + 1]) : 0;
        if (letter >= 0xF0) i += 3;
        else if (letter == 0xED && next >= 0xA0) i += 2;
        else if (letter >= 0x20 && letter != 0x7F && letter != '/' && letter != '\\') text += title[i];
    }
    const std::size_t first = text.find_first_not_of(" .");
    if (first == std::string::npos) return "ses";
    return text.substr(first, text.find_last_not_of(' ') - first + 1);
}

}  // namespace

bool known_sound(const std::string& name) { return ready(name) || is_own(name); }

std::string sound_title(const std::string& name) {
    if (const ReadySound* const sound = ready(name)) return sound->title;
    return is_own(name) ? name.substr(kOwn.size()) : "";
}

fs::path sound_file(const fs::path& settings, const std::string& name) {
    if (const ReadySound* const sound = ready(name)) return sound->file;
    std::error_code error;
    const fs::path own = is_own(name) ? folder(settings) / name.substr(kOwn.size()) : fs::path();
    return !own.empty() && fs::is_regular_file(own, error) ? own : fs::path(kReadySounds[0].file);
}

std::vector<std::string> own_sounds(const fs::path& settings) {
    std::vector<std::string> names;
    std::error_code error;
    for (fs::directory_iterator file(folder(settings), error), end; !error && file != end; file.increment(error)) {
        const std::string name = kOwn + file->path().filename().string();
        std::error_code unreadable;
        if (is_own(name) && file->is_regular_file(unreadable)) names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

bool sound_like(const fs::path& file) {
    std::string kind = file.extension().string();
    std::transform(kind.begin(), kind.end(), kind.begin(), [](unsigned char letter) { return char(std::tolower(letter)); });
    for (const char* const known : {".wav", ".mp3", ".ogg", ".oga", ".opus", ".flac", ".m4a", ".aac"}) if (kind == known) return true;
    return false;
}

std::string add_sound(const fs::path& settings, const fs::path& file, std::string title) {
    title = plain(title);
    std::error_code error;
    fs::create_directories(folder(settings), error);
    const fs::path given = title;
    for (int i = 2; fs::exists(folder(settings) / title, error); ++i) title = given.stem().string() + " " + std::to_string(i) + given.extension().string();
    const fs::path target = folder(settings) / title;
    if (fs::copy_file(file, target, error) && !error) return kOwn + title;
    fs::remove(target, error);  // disk dolduysa yarım kalmıştır
    return "";
}

void remove_sound(const fs::path& settings, const std::string& name) {
    std::error_code error;
    if (is_own(name)) fs::remove(folder(settings) / name.substr(kOwn.size()), error);
}

}  // namespace vakit
