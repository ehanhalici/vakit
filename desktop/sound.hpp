// Bilgisayarda ses. Sistemde hangi çalıcı varsa o kullanılır (pw-play, paplay, mpv, ffplay, aplay).
#pragma once

#include <string>
#include <vector>

#include <sys/types.h>

// Programı başlatır; bulunamazsa 0. `group`: kendi süreç grubunun başı olur, çocuklarıyla birlikte durdurulabilir.
pid_t start(std::vector<std::string> command, bool group = false);

// Sesi ayrı bir süreçte (`main --cal`) çalar: en çok `seconds`, `endless` ise o süre dolana kadar baştan.
class Speaker {
public:
    enum class State { Silent, Playing, Failed };
    ~Speaker() { stop(); }
    void play(const std::string& file, double seconds, bool endless);
    void stop();
    State state();

private:
    pid_t player_ = 0;
    bool failed_ = false;
};

// O süreç. Onu başlatan kapanırsa susar. Ses çalınabildiyse 0.
int play_file(const std::string& file, double seconds, bool endless);
