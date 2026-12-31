#include "../src/settings.hpp"

#include <random>

#include "check.hpp"

using namespace vakit;
namespace fs = std::filesystem;

namespace {

void test_directory() {
    const struct {
        Platform platform;
        std::map<std::string, std::string> environment;
        const char* expected;
    } cases[] = {
        {Platform::Linux, {{"HOME", "/home/a"}}, "/home/a/.config/vakit"},
        {Platform::Linux, {{"HOME", "/home/a"}, {"XDG_CONFIG_HOME", "/ayar"}}, "/ayar/vakit"},
        {Platform::Linux, {{"HOME", "/home/a"}, {"XDG_CONFIG_HOME", "goreli"}}, "/home/a/.config/vakit"},
        {Platform::Linux, {{"HOME", "/home/a"}, {"XDG_CONFIG_HOME", ""}}, "/home/a/.config/vakit"},
        {Platform::Linux, {}, ""},
        {Platform::MacOs, {{"HOME", "/Users/a"}}, "/Users/a/Library/Application Support/vakit"},
        {Platform::MacOs, {}, ""},
        {Platform::Windows, {{"APPDATA", "C:/Users/a/AppData/Roaming"}, {"HOME", "/x"}}, "C:/Users/a/AppData/Roaming/vakit"},
        {Platform::Windows, {}, ""},
        {Platform::Android, {{"HOME", "/"}}, ""},
    };
    for (const auto& c : cases) {
        fs::path got = config_directory(c.platform, [&](const char* name) {
            auto found = c.environment.find(name);
            return found == c.environment.end() ? fs::path() : fs::path(found->second);
        });
        check(got == fs::path(c.expected), "klasör '%s', beklenen '%s'", got.string().c_str(), c.expected);
    }
}

void write(const fs::path& directory, const char* text) { std::ofstream(directory / "vakit.conf") << text; }

void test_file() {
    const fs::path root = fs::temp_directory_path() / ("vakit-test-" + std::to_string(std::random_device{}()));
    const fs::path directory = root / "yok" / "vakit";
    check(!load_settings(directory), "olmayan dosya okundu");
    check(save_settings(directory, {"Çankaya = Ankara", 39.9, -165.406421}), "yazılamadı");
    check(save_settings(directory, {"Kadıköy", 40.978812, -0.0001}), "üstüne yazılamadı");
    auto read = load_settings(directory);
    check(read && read->place == "Kadıköy" && read->latitude == 40.978812 && read->longitude == -0.0001, "okunan farklı");
    check(read && read->method == Method{Asr::Evvel, HighLatitude::Diyanet}, "varsayılan erken ikindi ve Diyanet'in takdiri olmalı");
    for (Asr asr : {Asr::Evvel, Asr::Sani}) {
        for (auto high : {HighLatitude::Diyanet, HighLatitude::Middle, HighLatitude::Seventh, HighLatitude::Angle}) {
            check(save_settings(directory, {"", 1, 2, {asr, high}}), "yöntem yazılamadı");
            read = load_settings(directory);
            check(read && read->method == Method{asr, high}, "okunan yöntem farklı");
        }
    }
    check(std::distance(fs::directory_iterator(directory), {}) == 1, "geçici dosya kaldı");

    write(directory, "\n# not\n  enlem=1.5\r\nboylam =  2 \r\nbilinmeyen = 3\nbozuk satır\nikindi = erken\nyuksek-enlem = yok\n");
    read = load_settings(directory);
    check(read && read->place.empty() && read->latitude == 1.5 && read->longitude == 2 && read->method == Method{Asr::Evvel}, "elle yazılan dosya");
    write(directory, "enlem = 1\nboylam = 2\n");  // yöntem ayarı olmayan eski sürümün dosyası
    read = load_settings(directory);
    check(read && read->method == kUsualMethod, "eski dosyada yöntem varsayılan olmalı");
    const SavedPlace spot{"Gümüşkent (17 km)", "TR", "Europe/Istanbul", {38.72868, 34.38236, 1068}, {Asr::Evvel, HighLatitude::Angle}};
    check(!load_place(directory) && save_place(directory, spot), "widget'ın yeri yazılamadı");
    const auto same = load_place(directory);
    check(same && same->name == spot.name && same->country == "TR" && same->zone == spot.zone && same->method == spot.method &&
              same->location.latitude == 38.72868 && same->location.longitude == 34.38236 && same->location.elevation == 1068,
          "widget'ın yeri okunurken değişti");
    for (const char* bad : {"", "enlem = 1\n", "enlem = 91\nboylam = 0\n", "enlem = 1\nboylam = 181\n",
                            "enlem = nan\nboylam = 0\n", "enlem = 1,5\nboylam = 0\n", "enlem = x\nboylam = 0\n"}) {
        write(directory, bad);
        check(!load_settings(directory), "bozuk ayar kabul edildi: %s", bad);
    }
    check(!save_settings({}, {"", 0, 0}) && !load_settings({}), "boş klasör");
    std::ofstream(root / "dosya") << "x";
    check(!save_settings(root / "dosya", {"", 0, 0}), "klasör yerine dosya varken yazıldı sanıldı");
    fs::remove_all(root);
}

void test_alarms() {
    const fs::path directory = fs::temp_directory_path() / ("vakit-alarm-" + std::to_string(std::random_device{}()));
    check(!load_alarms(directory).any() && !load_alarms({}).any(), "dosya yokken alarm var");
    int points = 0;
    Alarms alarms;
    for (int prayer = 0; prayer < 6; ++prayer) {
        for (const AlarmEdge edge : kAlarmEdges) {
            if (alarm_exists(prayer, edge)) alarms.at(prayer, edge) = 5 * points++;
        }
    }
    check(points == 13, "%d alarm noktası", points);
    check(save_alarms(directory, alarms) && !(load_alarms(directory) != alarms), "okunan alarmlar farklı");
    check(save_alarms(directory, {}) && !load_alarms(directory).any(), "kaldırılan alarm kaldı");
    std::ofstream(directory / "alarm.conf") << "ogle-cikis = 20\ngunes-giris = 5\nogle-kerahat = 5\nimsak-giris = 301\n"
                                               "aksam-giris = -3\nyatsi-giris = x\nyatsi-cikis = nan\nikindi-kerahat = 90\nikindi-giris\n";
    Alarms expected;
    expected.at(2, AlarmEdge::Exit) = 20, expected.at(3, AlarmEdge::Kerahat) = 90;
    check(!(load_alarms(directory) != expected), "bozuk alarm dosyası");
    // Ses: her alarmın kendisininki, ortak seçilince hepsinin
    alarms.sound(0, AlarmEdge::Enter) = {"damla", true}, alarms.sound(5, AlarmEdge::Exit) = {"dosya:sabah = 1.mp3", false};
    check(save_alarms(directory, alarms) && !(load_alarms(directory) != alarms), "okunan sesler farklı");
    alarms.common = Sound{"kus", false};
    const Alarms shared = save_alarms(directory, alarms) ? load_alarms(directory) : Alarms();
    check(!(shared != alarms) && shared.sound(0, AlarmEdge::Enter) == Sound{"kus", false} && shared.sound(2, AlarmEdge::Exit).name == "kus", "ortak ses");
    alarms.common.reset(), alarms.sounds = {}, alarms.sound(0, AlarmEdge::Enter) = {"kus", true};
    Alarms silent = alarms;
    silent.minutes = Alarms().minutes;
    check(!silent.any() && save_alarms(directory, silent) && load_alarms(directory).sound(0, AlarmEdge::Enter).name == "kus", "kaldırılan alarmın sesi unutuldu");
    std::ofstream(directory / "alarm.conf") << "ogle-giris = 5\nogle-giris-ses = dosya:../yer.conf\nogle-cikis = 5\nogle-cikis-ses = yok\nogle-cikis-surekli = 1\n";
    check(load_alarms(directory).sound(2, AlarmEdge::Enter) == Sound() && load_alarms(directory).sound(2, AlarmEdge::Exit) == Sound(), "bozuk ses adı");
    fs::remove_all(directory);
}

void test_sounds() {
    const fs::path directory = fs::temp_directory_path() / ("vakit-ses-" + std::to_string(std::random_device{}()));
    fs::create_directories(directory);
    for (const ReadySound& sound : kReadySounds) check(known_sound(sound.name) && fs::file_size(fs::path("data") / sound_file(directory, sound.name)) > 1000, "%s", sound.name);
    check(own_sounds(directory).empty(), "eklenmeden ses var");
    std::ofstream(directory / "kaynak.mp3") << "ses";
    const std::string first = add_sound(directory, directory / "kaynak.mp3", "sabah ezanı.mp3"), second = add_sound(directory, directory / "kaynak.mp3", "sabah ezanı.mp3");
    check(first == "dosya:sabah ezanı.mp3" && second == "dosya:sabah ezanı 2.mp3" && own_sounds(directory).size() == 2, "'%s' '%s'", first.c_str(), second.c_str());
    check(sound_title(second) == "sabah ezanı 2.mp3" && sound_file(directory, second).is_absolute(), "eklenen sesin yolu");
    const std::string odd = add_sound(directory, directory / "kaynak.mp3", "../\n🔥/yol.mp3");
    check(known_sound(odd) && sound_file(directory, odd).parent_path() == directory / "sesler", "klasörün dışına yazan ad: '%s'", odd.c_str());
    check(add_sound(directory, directory / "yok.mp3", "yok.mp3").empty() && own_sounds(directory).size() == 3, "olmayan dosya eklendi");
    remove_sound(directory, first), remove_sound(directory, "damla"), remove_sound(directory, "dosya:../kaynak.mp3");
    check(own_sounds(directory).size() == 2 && fs::exists(directory / "kaynak.mp3") && sound_file(directory, first) == kReadySounds[0].file, "silinen ses");
    check(sound_like("a.MP3") && !sound_like("a.txt") && !sound_like("mp3"), "ses dosyası uzantısı");
    fs::remove_all(directory);
}

}  // namespace

int main() {
    test_directory();
    test_file();
    test_alarms();
    test_sounds();
    return report("test_settings");
}
