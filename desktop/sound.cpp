#include "sound.hpp"

#include <chrono>
#include <csignal>
#include <filesystem>
#include <system_error>

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

pid_t start(std::vector<std::string> command, bool group) {
    std::vector<char*> arguments;
    for (std::string& argument : command) arguments.push_back(argument.data());
    arguments.push_back(nullptr);
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    if (group) posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP), posix_spawnattr_setpgroup(&attributes, 0);
    pid_t child = 0;
    const int failed = posix_spawnp(&child, arguments[0], nullptr, &attributes, arguments.data(), environ);
    posix_spawnattr_destroy(&attributes);
    return failed ? 0 : child;
}

void Speaker::play(const std::string& file, double seconds, bool endless) {
    stop();
    std::error_code error;
    const std::string program = std::filesystem::read_symlink("/proc/self/exe", error);
    player_ = start({program, "--cal", file, std::to_string(int(seconds)), endless ? "surekli" : "bir"}, true);
    failed_ = player_ == 0;
}

void Speaker::stop() {
    if (player_ > 0) kill(-player_, SIGTERM), waitpid(player_, nullptr, 0);
    player_ = 0, failed_ = false;
}

Speaker::State Speaker::state() {
    int status = 0;
    if (player_ > 0 && waitpid(player_, &status, WNOHANG) == player_) player_ = 0, failed_ = !WIFEXITED(status) || WEXITSTATUS(status) != 0;
    return player_ > 0 ? State::Playing : failed_ ? State::Failed : State::Silent;
}

int play_file(const std::string& file, double seconds, bool endless) {
    using Clock = std::chrono::steady_clock;
    const Clock::time_point end = Clock::now() + std::chrono::milliseconds(long(1000 * seconds));
    const pid_t parent = getppid();
    std::vector<std::vector<std::string>> players = {{"pw-play"}, {"paplay"}, {"mpv", "--no-video", "--really-quiet"}, {"ffplay", "-nodisp", "-autoexit", "-loglevel", "quiet"}};
    const std::string kind = std::filesystem::path(file).extension();
    if (kind == ".wav" || kind == ".WAV") players.push_back({"aplay", "-q"});  // tanımadığı dosyayı gürültü olarak çalar
    for (std::vector<std::string>& player : players) {
        player.push_back(file);
        for (bool played = false;; played = true) {
            const pid_t child = start(player);
            if (child == 0) break;
            int status = 0;
            while (waitpid(child, &status, WNOHANG) == 0) {
                if (Clock::now() >= end || getppid() != parent) {
                    kill(child, SIGTERM), waitpid(child, nullptr, 0);
                    return 0;
                }
                usleep(50000);
            }
            if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
                if (played) return 0;
                break;  // bu dosyayı veya ses sunucusunu tanımıyor: sıradaki
            }
            if (!endless) return 0;
        }
    }
    return 1;
}
