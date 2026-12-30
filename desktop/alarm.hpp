// Bilgisayarda alarm (Linux). Pencere kapalıyken de çalsın diye penceresiz bir bekçi (`main --bekci`) sıradaki alarma
// kadar uyur; oturum açılışında ~/.config/autostart/vakit.desktop ile başlar. Pencere açıkken de yalnız o çalar.
#pragma once

#include <filesystem>

// Uygulama açılınca ve alarmlar değişince (`changed`): bekçiyi başlatır, oturum açılışına ekler. Alarm yoksa ikisini de
// kaldırır.
void keep_watch(const std::filesystem::path& settings, bool changed);

// Bekçinin kendisi; alarm kalmayınca döner. Çalışan başka bir bekçi varsa onun yerine geçer. `fresh`: alarmlar az önce
// değişti, geçmiş alarm çalmaz.
int watch_alarms(const std::filesystem::path& settings, bool fresh);
