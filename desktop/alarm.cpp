#include "alarm.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/timerfd.h>
#endif

#include "../src/alarm.hpp"

extern char** environ;

namespace {

namespace fs = std::filesystem;
using namespace vakit;

double now() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }

fs::path program() {
    std::error_code error;
    return fs::read_symlink("/proc/self/exe", error);
}

// Programı başlatır; bulunamazsa 0.
pid_t start(std::vector<std::string> command) {
    std::vector<char*> arguments;
    for (std::string& argument : command) arguments.push_back(argument.data());
    arguments.push_back(nullptr);
    pid_t child = 0;
    return posix_spawnp(&child, arguments[0], nullptr, nullptr, arguments.data(), environ) == 0 ? child : 0;
}

bool succeeded(pid_t child) {
    int status = 1;
    return child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

// Bekçi uygulamadan bağımsız yaşar: araya giren süreç hemen biter, onu init üstlenir.
void start_watcher(const std::string& path, bool fresh) {
    const pid_t child = fork();
    if (child == 0) {
        setsid();
        if (fork() != 0) _exit(0);
        const int nothing = open("/dev/null", O_RDWR);
        for (int file = 0; nothing >= 0 && file < 3; ++file) dup2(nothing, file);
        for (int file = 3; file < 256; ++file) close(file);  // pencerenin ve ekran kartının dosyaları açık kalmasın
        execl(path.c_str(), path.c_str(), "--bekci", fresh ? "yeni" : nullptr, nullptr);
        _exit(1);
    }
    if (child > 0) waitpid(child, nullptr, 0);
}

// Exec satırında tırnak içindeki yol (Desktop Entry Specification)
std::string quoted(const std::string& path) {
    std::string text = "\"";
    for (const char letter : path) {
        if (letter == '"' || letter == '`' || letter == '$') text += "\\\\";
        if (letter == '\\') text += "\\\\\\";
        if (letter == '%') text += '%';
        text += letter;
    }
    return text + '"';
}

std::string read(const fs::path& path) {
    std::ifstream file(path);
    return {std::istreambuf_iterator<char>(file), {}};
}

// Kilit dosyası bekçinin tek olmasını sağlar; içinde son çalan alarmın anı yazar.
class Lock {
public:
    explicit Lock(const fs::path& path) : file_(open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600)) {
        struct flock whole {};
        whole.l_type = F_WRLCK, whole.l_whence = SEEK_SET;
        for (int i = 0; file_ >= 0 && i < 250; ++i) {
            struct flock other = whole;
            if (fcntl(file_, F_SETLK, &other) == 0) {
                held_ = true;
                return;
            }
            // Önceki oturumun veya eski sürümün bekçisi olabilir; kilidin sahibini çekirdek söyler.
            if (other = whole; fcntl(file_, F_GETLK, &other) == 0 && other.l_type != F_UNLCK && other.l_pid > 0) kill(other.l_pid, SIGTERM);
            usleep(20000);
        }
    }
    bool held() const { return held_; }
    std::optional<double> last() const {
        char text[32] = "";
        return pread(file_, text, sizeof text - 1, 0) > 0 && std::atof(text) > 0 ? std::optional<double>(std::atof(text)) : std::nullopt;
    }
    void set_last(double time) {
        const std::string text = std::to_string((long long)time) + "\n";
        if (pwrite(file_, text.data(), text.size(), 0) < 0) std::perror("vakit");
    }

private:
    int file_;
    bool held_ = false;
};

void tell(const Ring& ring, const fs::path& path) {
    static pid_t window = 0;
    pid_t sound = 0;
    const std::string file = path.parent_path() / "data/alarm.wav";
    for (const char* const player : {"pw-play", "paplay", "aplay"}) {
        sound = start({player, file});
        if (sound != 0) break;
    }
    if (window != 0) kill(window, SIGTERM), waitpid(window, nullptr, 0), window = 0;  // görülmeyen eski haber
    if (!succeeded(start({"notify-send", "--app-name=Vakit", "--expire-time=0", ring.title, ring.detail}))) {
        window = start({path.string(), "--haber", ring.title, ring.detail});
    }
    if (sound != 0) waitpid(sound, nullptr, 0);
}

// Bekçiyi başlatan oturum kapandıysa çalmanın anlamı yoktur; yeni oturum kendi bekçisini başlatır.
bool session_ended() {
    const char* const session = std::getenv("XDG_SESSION_ID");
    std::error_code error;
    const fs::path sessions = "/run/systemd/sessions";
    return session && *session && fs::exists(sessions, error) && !fs::exists(sessions / session, error);
}

}  // namespace

void keep_watch(const fs::path& settings, bool changed) {
#ifdef __linux__
    if (settings.empty()) return;
    const fs::path entry = settings.parent_path() / "autostart" / "vakit.desktop";
    const std::string path = program();
    std::error_code error;
    if (!load_alarms(settings).any()) {
        if (read(entry).find("--bekci") != std::string::npos) fs::remove(entry, error);
        if (changed) start_watcher(path, true);  // çalışan varsa yerine geçer, alarm olmadığını görüp biter
        return;
    }
    const std::string text = "[Desktop Entry]\nType=Application\nName=Vakit alarmı\nComment=Vakit penceresi kapalıyken de alarm çalsın; bütün alarmlar kaldırılınca silinir\n"
                             "Exec=" + quoted(path) + " --bekci\nNoDisplay=true\n";
    if (read(entry) != text) {
        fs::create_directories(entry.parent_path(), error);
        if (std::ofstream file(entry); !(file << text)) std::fprintf(stderr, "vakit: oturum açılışına eklenemedi: %s\n", entry.c_str());
    }
    start_watcher(path, changed);
#endif
}

int watch_alarms(const fs::path& settings, bool fresh) {
#ifdef __linux__
    const fs::path path = program();
    Lock lock(settings / "bekci.kilit");
    if (!lock.held()) return 1;
    const int timer = timerfd_create(CLOCK_REALTIME, TFD_CLOEXEC);
    if (timer < 0) return std::perror("vakit"), 1;
    const ZoneList zones(read(path.parent_path() / "data/zones.tsv"));
    double after = fresh ? now() : std::max(now() - kLateRing, lock.last().value_or(now()));
    lock.set_last(after);
    for (;;) {
        const Alarms alarms = load_alarms(settings);
        const auto place = load_place(settings);
        if (!alarms.any() || !place) return 0;
        const auto ring = next_ring(*place, zones.find(place->zone), alarms, after);
        if (!ring) return 0;
        if (const double time = now(); time >= ring->time) {
            after = ring->time, lock.set_last(after);
            if (session_ended()) return 0;
            if (time - ring->time <= kLateRing) tell(*ring, path);
            else after = std::max(after, time - kLateRing);
            continue;
        }
        // Saat değişince ve uykudan dönünce de uyanır; o zaman kalan süreye yeniden bakılır.
        itimerspec until{};
        until.it_value.tv_sec = time_t(ring->time);
        if (timerfd_settime(timer, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &until, nullptr) != 0) return std::perror("vakit"), 1;
        uint64_t count;
        if (::read(timer, &count, sizeof count) < 0) after = std::min(after, now());  // saat geri alınmış olabilir
    }
#else
    (void)settings, (void)fresh;
    return 1;
#endif
}
