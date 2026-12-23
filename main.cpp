// Deneysel ImGui arayüzü. Bütün hesap src/ içindedir; bu dosya yalnız gösterir.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <optional>
#include <string>

#include "imgui/misc/single_file/imgui_single_file.h"
#include "imgui/backends/imgui_impl_glfw.h"
#include "imgui/backends/imgui_impl_opengl3.h"
#include "ImGuiDatePicker/ImGuiDatePicker.hpp"
#include <GLFW/glfw3.h>
#include "src/hijri.hpp"
#include "src/moon.hpp"
#include "src/prayer.hpp"
#include "src/sun.hpp"

using namespace vakit;

namespace {

const char* const kMonths[] = {"Muharrem", "Safer", "Rebiülevvel", "Rebiülahir",
                               "Cemaziyelevvel", "Cemaziyelahir", "Recep", "Şaban",
                               "Ramazan", "Şevval", "Zilkade", "Zilhicce"};
// PhaseName sırasıyla
const char* const kPhases[] = {"Yeni ay", "Hilal (büyüyen)", "İlk dördün", "Şişkin ay (büyüyen)",
                               "Dolunay", "Şişkin ay (küçülen)", "Son dördün", "Hilal (küçülen)"};
constexpr ImU32 kSunColor = IM_COL32(255, 214, 64, 255), kMoonColor = IM_COL32(220, 226, 240, 255);
constexpr int kPathSteps = 144;

// Girdiler
Location observer{38.72868, 34.38236, 1054};
char time_zone[64] = "Europe/Istanbul";  // IANA adı
char country[3] = "TR";
tm selected_date;
int hour, minute;
bool live = true;

// Seçilen güne bağlı sonuçlar
struct Day {
    double start;  // yerel gece yarısı
    SunEvents sun;
    MoonEvents moon;
    SolarPrayerTimes solar;
    std::optional<PrayerTimes> diyanet;
    HijriDate today, tomorrow;
    HijriMonth month;
    ImVec2 sun_path[kPathSteps + 1], moon_path[kPathSteps + 1];  // azimut, yükseklik
} day;

// Seçilen ana bağlı sonuçlar
struct Now {
    double time;
    SunPosition sun;
    MoonPosition moon;
    MoonPhase phase;
    double last_new_moon, next[4];  // sonraki yeni ay, ilk dördün, dolunay, son dördün
} now;

void use_time_zone() {
    setenv("TZ", time_zone, 1);
    tzset();
}

void select_current_time() {
    time_t time = std::time(nullptr);
    selected_date = *localtime(&time);
    hour = selected_date.tm_hour;
    minute = selected_date.tm_min;
}

tm at_local_hour(int h, int m) {
    tm local = selected_date;
    local.tm_hour = h, local.tm_min = m, local.tm_sec = 0;
    local.tm_isdst = -1;  // yaz saatine mktime karar versin
    return local;
}

void calculate_day() {
    tm noon = at_local_hour(12, 0);
    mktime(&noon);
    double offset = double(noon.tm_gmtoff);
    Date date{selected_date.tm_year + 1900, selected_date.tm_mon + 1, selected_date.tm_mday};
    day.start = unix_time(date) - offset;
    day.sun = sun_events(date, observer, offset);
    day.moon = moon_events(date, observer, offset);
    day.solar = solar_prayer_times(date, observer, country, offset);
    day.diyanet = PrayerCalendar(observer, country).times(date, offset);
    day.today = hijri_date(date);
    day.tomorrow = hijri_date(utc_date(unix_time(date) + 86400));
    day.month = hijri_month(day.today.year, day.today.month);
    for (int i = 0; i <= kPathSteps; ++i) {
        double time = day.start + i * 86400.0 / kPathSteps;
        SunPosition s = sun_position(time, observer);
        MoonPosition m = moon_position(time, observer);
        day.sun_path[i] = ImVec2(float(s.azimuth), float(s.apparent_altitude));
        day.moon_path[i] = ImVec2(float(m.azimuth), float(m.apparent_altitude));
    }
}

void calculate_now() {
    tm local = at_local_hour(hour, minute);
    now.time = live ? double(std::time(nullptr)) : double(mktime(&local));
    Atmosphere atmosphere{standard_pressure(observer.elevation)};
    now.sun = sun_position(now.time, observer, atmosphere);
    now.moon = moon_position(now.time, observer, atmosphere);
    now.phase = moon_phase(now.time);
    now.last_new_moon = previous_moon_phase(now.time, 0);
    for (int i = 0; i < 4; ++i) now.next[i] = next_moon_phase(now.time, i * 90);
}

std::string clock_text(double time) {
    time_t whole = time_t(std::floor(time));
    char text[16];
    strftime(text, sizeof text, "%H:%M:%S", localtime(&whole));
    return text;
}

std::string date_text(double time) {
    time_t whole = time_t(std::floor(time));
    char text[32];
    strftime(text, sizeof text, "%d.%m.%Y %H:%M", localtime(&whole));
    return text;
}

std::string event_text(const SunEvent& event) {
    return event.status == EventStatus::Occurs ? clock_text(event.time) : "oluşmuyor";
}

std::string event_text(const std::optional<double>& time) {
    return time ? clock_text(*time) : "bugün yok";
}

void show_inputs() {
    ImGui::Checkbox("Canlı", &live);
    bool edited = false;
    ImGui::PushItemWidth(260);
    ImGui::InputDouble("Enlem", &observer.latitude, 0.1, 1, "%.5f");
    ImGui::InputDouble("Boylam", &observer.longitude, 0.1, 1, "%.5f");
    ImGui::InputDouble("Rakım (m)", &observer.elevation, 10, 100, "%.0f");
    ImGui::InputText("Saat dilimi", time_zone, sizeof time_zone);
    ImGui::InputText("Ülke kodu", country, sizeof country, ImGuiInputTextFlags_CharsUppercase);
    edited |= ImGui::DatePicker("Tarih", selected_date);
    edited |= ImGui::InputInt("Saat", &hour);
    edited |= ImGui::InputInt("Dakika", &minute, 1, 5);
    ImGui::PopItemWidth();
    if (edited) live = false;
    if (minute < 0 || minute > 59) hour += minute < 0 ? -1 : 1, minute = (minute + 60) % 60;
    hour = (hour + 24) % 24;
    observer.latitude = std::clamp(observer.latitude, -90.0, 90.0);
    observer.longitude = std::clamp(observer.longitude, -180.0, 180.0);
}

void show_hijri() {
    ImGui::SeparatorText("Hicri tarih (Diyanet)");
    // Dinen gün akşamla başlar.
    bool night = day.diyanet && now.time >= day.diyanet->aksam;
    ImGui::Text("%d %s %d", day.today.day, kMonths[day.today.month - 1], day.today.year);
    ImGui::Text("%s: %d %s %d", night ? "Akşam girdi, bu gece" : "Akşamdan sonra",
                day.tomorrow.day, kMonths[day.tomorrow.month - 1], day.tomorrow.year);
    ImGui::Text("Bu ayın içtimaı      %s", date_text(day.month.conjunction).c_str());
    ImGui::Text("Hilalin ilk görünüşü %s", date_text(day.month.first_visibility).c_str());
}

void show_prayers() {
    ImGui::SeparatorText("Namaz vakitleri");
    if (ImGui::BeginTable("vakitler", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
        for (const char* title : {"Vakit", "Diyanet", "Astronomik", "Fark"}) {
            ImGui::TableSetupColumn(title);
        }
        ImGui::TableHeadersRow();
        const SunEvent noon{EventStatus::Occurs, day.solar.ogle};
        const struct {
            const char* name;
            double PrayerTimes::*diyanet;
            const SunEvent& solar;
        } rows[] = {{"İmsak", &PrayerTimes::imsak, day.solar.imsak},
                    {"Güneş", &PrayerTimes::gunes, day.solar.gunes},
                    {"Öğle", &PrayerTimes::ogle, noon},
                    {"İkindi", &PrayerTimes::ikindi, day.solar.ikindi},
                    {"Akşam", &PrayerTimes::aksam, day.solar.aksam},
                    {"Yatsı", &PrayerTimes::yatsi, day.solar.yatsi}};
        for (auto& row : rows) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row.name);
            ImGui::TableNextColumn();
            if (day.diyanet) {
                ImGui::TextUnformatted(clock_text((*day.diyanet).*row.diyanet).substr(0, 5).c_str());
            } else {
                ImGui::TextUnformatted("tanımsız");
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(event_text(row.solar).c_str());
            ImGui::TableNextColumn();
            if (day.diyanet && row.solar.status == EventStatus::Occurs) {
                int seconds = int(std::lround((*day.diyanet).*row.diyanet - row.solar.time));
                ImGui::Text("%c%d:%02d", seconds < 0 ? '-' : '+', std::abs(seconds) / 60,
                            std::abs(seconds) % 60);
            }
        }
        ImGui::EndTable();
    }
    if (day.diyanet && day.diyanet->estimated) ImGui::Text("İmsak ve yatsı takdiridir.");
}

void show_sun_and_moon() {
    if (!ImGui::BeginTable("gok", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) return;
    for (const char* title : {"", "Güneş", "Ay"}) ImGui::TableSetupColumn(title);
    ImGui::TableHeadersRow();
    auto row = [](const char* name, const std::string& sun, const std::string& moon) {
        ImGui::TableNextRow();
        for (const char* text : {name, sun.c_str(), moon.c_str()}) {
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(text);
        }
    };
    auto degrees = [](double value) {
        char text[32];
        std::snprintf(text, sizeof text, "%.3f°", value);
        return std::string(text);
    };
    auto kilometres = [](double value) {
        char text[32];
        std::snprintf(text, sizeof text, "%.0f km", value);
        return std::string(text);
    };
    row("Yükseklik", degrees(now.sun.altitude), degrees(now.moon.altitude));
    row("  kırılmalı", degrees(now.sun.apparent_altitude), degrees(now.moon.apparent_altitude));
    row("Azimut", degrees(now.sun.azimuth), degrees(now.moon.azimuth));
    row("Saat açısı", degrees(now.sun.hour_angle), degrees(now.moon.hour_angle));
    row("Uzaklık", kilometres(sun_ephemeris(now.time).distance_au * 149597870.7),
        kilometres(now.moon.distance_km));
    row("Doğuş", event_text(day.sun.sunrise), event_text(day.moon.rise));
    row("Tepe", clock_text(day.sun.transit), event_text(day.moon.transit));
    row("Batış", event_text(day.sun.sunset), event_text(day.moon.set));
    ImGui::EndTable();
}

// Evre şekli. Terminatör yarım elipstir; güney yarımkürede görüntü ters döner.
void draw_moon(ImDrawList* list, ImVec2 center, float radius) {
    list->AddCircleFilled(center, radius, IM_COL32(45, 48, 60, 255), 48);
    double angle = now.phase.longitude * M_PI / 180;
    bool right = (now.phase.longitude < 180) == (observer.latitude >= 0);
    for (float y = -radius; y <= radius; y += 1) {
        float half = std::sqrt(std::max(0.0f, radius * radius - y * y));
        float terminator = half * float(std::cos(angle));
        float from = terminator, to = half;
        if (!right) from = -from, to = -to;
        list->AddLine(ImVec2(center.x + from, center.y + y), ImVec2(center.x + to, center.y + y),
                      kMoonColor, 1.5f);
    }
}

void show_phase() {
    ImGui::SeparatorText("Ayın hali");
    float radius = 55;
    ImVec2 corner = ImGui::GetCursorScreenPos();
    draw_moon(ImGui::GetWindowDrawList(), ImVec2(corner.x + radius + 4, corner.y + radius + 4), radius);
    ImGui::Dummy(ImVec2(2 * radius + 20, 2 * radius + 8));
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::TextUnformatted(kPhases[int(phase_name(now.phase))]);
    ImGui::Text("Aydınlık  %%%.1f", now.phase.illuminated * 100);
    ImGui::Text("Yaş       %.1f gün", (now.time - now.last_new_moon) / 86400);
    ImGui::Text("Güneşe açısı %.2f°", now.phase.elongation);
    ImGui::EndGroup();
    const char* const names[] = {"Yeni ay   ", "İlk dördün", "Dolunay   ", "Son dördün"};
    int order[] = {0, 1, 2, 3};
    std::sort(order, order + 4, [](int a, int b) { return now.next[a] < now.next[b]; });
    for (int i : order) ImGui::Text("%s %s", names[i], date_text(now.next[i]).c_str());
}

// Azimut-yükseklik haritası: kuzeyden kuzeye, ufuk ortada.
void show_sky() {
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImVec2 origin = ImGui::GetCursorScreenPos(), size = ImGui::GetContentRegionAvail();
    size.y = std::max(size.y, 160.0f);
    ImGui::Dummy(size);
    auto point = [&](double azimuth, double altitude) {
        return ImVec2(origin.x + float(azimuth / 360) * size.x,
                      origin.y + float((90 - altitude) / 180) * size.y);
    };
    list->AddRectFilled(origin, point(360, 0), IM_COL32(24, 38, 66, 255));
    list->AddRectFilled(point(0, 0), point(360, -90), IM_COL32(34, 30, 26, 255));
    const char* const directions[] = {"K", "D", "G", "B", "K"};
    for (int i = 0; i <= 4; ++i) {
        list->AddLine(point(i * 90, 90), point(i * 90, -90), IM_COL32(255, 255, 255, 40));
        ImVec2 label = point(i * 90, 0);
        list->AddText(ImVec2(label.x + (i < 4 ? 4 : -18), label.y + 2), IM_COL32_WHITE, directions[i]);
    }
    list->AddLine(point(0, 0), point(360, 0), IM_COL32(90, 200, 120, 255), 2);
    auto path = [&](const ImVec2* points, ImU32 color) {
        for (int i = 0; i < kPathSteps; ++i) {
            if (std::fabs(points[i].x - points[i + 1].x) > 180) continue;  // kuzeyden geçiş
            list->AddLine(point(points[i].x, points[i].y), point(points[i + 1].x, points[i + 1].y),
                          (color & 0x00FFFFFF) | 0x60000000, 2);
        }
    };
    path(day.sun_path, kSunColor);
    path(day.moon_path, kMoonColor);
    list->AddCircleFilled(point(now.sun.azimuth, now.sun.apparent_altitude), 10, kSunColor);
    draw_moon(list, point(now.moon.azimuth, now.moon.apparent_altitude), 10);
}

void update() {
    use_time_zone();
    if (live) select_current_time();
    char day_key[256], now_key[32];
    std::snprintf(day_key, sizeof day_key, "%.8f %.8f %.1f %s %s %d %d %d", observer.latitude,
                  observer.longitude, observer.elevation, time_zone, country, selected_date.tm_year,
                  selected_date.tm_mon, selected_date.tm_mday);
    std::snprintf(now_key, sizeof now_key, "%d %d %ld", hour, minute,
                  live ? long(std::time(nullptr)) : 0L);
    static std::string last_day, last_now;
    bool new_day = last_day != day_key;
    if (new_day) calculate_day();
    if (new_day || last_now != now_key) calculate_now();
    last_day = day_key, last_now = now_key;
}

void render() {
    ImVec2 size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(size);
    ImGui::Begin("Vakit", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                       ImGuiWindowFlags_NoSavedSettings);
    ImGui::BeginChild("sol", ImVec2(size.x * 0.46f, 0));
    show_inputs();
    update();
    show_hijri();
    show_prayers();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("sag");
    ImGui::Text("%s", date_text(now.time).c_str());
    show_sun_and_moon();
    show_phase();
    show_sky();
    ImGui::EndChild();
    ImGui::End();
}

}  // namespace

int main() {
    if (!glfwInit()) return -1;
    use_time_zone();
    select_current_time();

    GLFWwindow* window = glfwCreateWindow(1180, 860, "Vakit", nullptr, nullptr);
    if (!window) return glfwTerminate(), -1;
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    ImGui::CreateContext();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 130");

    ImGuiIO& io = ImGui::GetIO();
    static const ImWchar ranges[] = {0x20, 0x17F, 0};  // Türkçe harfler dahil
    io.Fonts->AddFontFromFileTTF("monospace.medium.ttf", 21, nullptr, ranges);

    while (!glfwWindowShouldClose(window)) {
        if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) glfwSetWindowShouldClose(window, true);
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        render();
        ImGui::Render();
        int width, height;
        glfwGetFramebufferSize(window, &width, &height);
        glViewport(0, 0, width, height);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
