// Deneysel ImGui arayüzü. Bütün hesap src/ içindedir; bu dosya yalnız gösterir.
//
// İki kip vardır. Gökyüzü: dünya haritasında güneş, Ay, yolları ve gece. Yer seçimi:
// aynı haritada yakınlaşıp bir noktaya basılır veya ad aranır. Alttaki vakit şeridi
// ikisinde de seçili yere aittir.
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <GLFW/glfw3.h>
#include "src/hijri.hpp"
#include "src/moon.hpp"
#include "src/places.hpp"
#include "src/prayer.hpp"
#include "src/settings.hpp"
#include "src/sun.hpp"
#include "ui/map.hpp"

using namespace vakit;

namespace {

const char* const kHijriMonths[] = {"Muharrem", "Safer", "Rebiülevvel", "Rebiülahir",
                                    "Cemaziyelevvel", "Cemaziyelahir", "Recep", "Şaban",
                                    "Ramazan", "Şevval", "Zilkade", "Zilhicce"};
const char* const kMonths[] = {"Ocak", "Şubat", "Mart", "Nisan", "Mayıs", "Haziran",
                               "Temmuz", "Ağustos", "Eylül", "Ekim", "Kasım", "Aralık"};
// PhaseName sırasıyla
const char* const kPhases[] = {"Yeni ay", "Hilal (büyüyen)", "İlk dördün", "Şişkin ay (büyüyen)",
                               "Dolunay", "Şişkin ay (küçülen)", "Son dördün", "Hilal (küçülen)"};
constexpr struct {
    const char* name;
    double PrayerTimes::*time;
} kPrayers[] = {{"İmsak", &PrayerTimes::imsak},   {"Güneş", &PrayerTimes::gunes},
                {"Öğle", &PrayerTimes::ogle},     {"İkindi", &PrayerTimes::ikindi},
                {"Akşam", &PrayerTimes::aksam},   {"Yatsı", &PrayerTimes::yatsi}};

constexpr ImU32 kSunColor = IM_COL32(255, 210, 70, 255), kMoonColor = IM_COL32(226, 232, 246, 255);
constexpr ImU32 kText = IM_COL32(240, 242, 246, 255), kDim = IM_COL32(170, 180, 196, 255);
constexpr ImU32 kAccent = IM_COL32(255, 196, 92, 255), kPanel = IM_COL32(12, 18, 30, 222);
constexpr float kStripHeight = 156, kHeaderHeight = 108, kPlaceWidth = 330, kButtonWidth = 150;
constexpr double kDay = 86400;
constexpr double kNearKm = 3;       // bu kadar yakındaysa yerin kendisi sayılır
constexpr double kOpenSeaKm = 150;  // kıyıdan bundan uzakta yerin saat dilimi kullanılmaz

enum class Mode { Sky, Select } mode = Mode::Sky;

struct Fonts {
    ImFont *small, *body, *large, *huge;
} fonts;

struct Spot {  // seçili yer
    Location location{38.72868, 34.38236, 1054};
    std::string name, detail, zone, country;
    double distance = 0;  // adı verilen yere, km; içindeyse 0
    bool exact_elevation = false;
} spot;

double selected_time;
bool live = true;

// Seçilen yere ve güne bağlı sonuçlar
struct Day {
    Date date;
    double start, offset;  // yerel gece yarısı; UTC farkı, saniye
    SunEvents sun;
    MoonEvents moon;
    SolarPrayerTimes solar;
    std::optional<PrayerTimes> diyanet, tomorrow, yesterday;
} day;
std::unique_ptr<PrayerCalendar> calendar;

// Yolların üstünde, seçili yerin saatiyle her 3 saatte bir
struct Mark {
    double time;
    Location sun, moon;
};

// Seçilen ana bağlı sonuçlar
struct Now {
    SunPosition sun;
    MoonPosition moon;
    MoonPhase phase;
    Location subsolar, sublunar;
    std::vector<Location> sun_path, moon_path;  // önümüzdeki 24 saat
    std::vector<Mark> marks;
    HijriDate hijri;
    HijriMonth month;
    double last_new_moon, next[4];  // sonraki yeni ay, ilk dördün, dolunay, son dördün
} now;
constexpr double kPathStep = 1800, kMarkStep = 3 * 3600;

void use_time_zone() {
    setenv("TZ", spot.zone.c_str(), 1);
    tzset();
}

tm local_time(double time) {
    time_t whole = time_t(std::floor(time));
    return *localtime(&whole);
}

std::string format(const char* pattern, ...) {
    char text[256];
    va_list args;
    va_start(args, pattern);
    std::vsnprintf(text, sizeof text, pattern, args);
    va_end(args);
    return text;
}

std::string clock_text(double time, bool seconds = false) {
    tm t = local_time(time);
    return seconds ? format("%02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec) : format("%02d:%02d", t.tm_hour, t.tm_min);
}

std::string date_text(double time) {
    tm t = local_time(time);
    return format("%d %s %d %02d:%02d", t.tm_mday, kMonths[t.tm_mon], t.tm_year + 1900, t.tm_hour, t.tm_min);
}

std::string event_text(const std::optional<double>& time) { return time ? clock_text(*time) : "yok"; }

std::string event_text(const std::vector<double>& times) {
    std::string text;
    for (double time : times) text += (text.empty() ? "" : ", ") + clock_text(time);
    return text.empty() ? "yok" : text;
}

std::string event_text(const SunEvent& event) {
    return event.status == EventStatus::Occurs ? clock_text(event.time) : "yok";
}

std::string duration_text(double seconds) {
    int minutes = int(std::ceil(seconds / 60));
    return minutes >= 60 ? format("%d sa %d dk", minutes / 60, minutes % 60) : format("%d dk", minutes);
}

std::string offset_text() {
    int minutes = int(std::lround(std::fabs(day.offset) / 60));
    std::string text = format("UTC%c%d", day.offset < 0 ? '-' : '+', minutes / 60);
    return minutes % 60 ? text + format(":%02d", minutes % 60) : text;
}

double distance_to(const Place& place, double latitude, double longitude) {
    return distance_km(latitude, longitude, place.location.latitude, place.location.longitude);
}

// Tıklanan nokta için ad, ülke, saat dilimi ve rakım. `place` verilirse yerin kendisi seçilir.
Spot describe(const Places& places, const World& world, double latitude, double longitude, const Place* place) {
    Spot result;
    result.location = {latitude, longitude, 0};
    const World::Country* country = nullptr;
    double distance = 0;
    if (place) {
        result.location = place->location;
    } else {
        place = places.nearest(latitude, longitude);
        distance = distance_to(*place, latitude, longitude);
        country = world.country_at(latitude, longitude);
        // Sınırın öbür yanındaki daha yakın şehir değil, noktanın kendi ülkesi geçerlidir.
        // Deniz aşırı topraklar listede ayrı ülke olduğundan çok uzaktaki sonuç alınmaz.
        if (country && country->code != place->country) {
            const Place* same = places.nearest(latitude, longitude, country->code);
            if (same && distance_to(*same, latitude, longitude) < distance + kOpenSeaKm) {
                place = same, distance = distance_to(*same, latitude, longitude);
            }
        }
    }
    if (!country && distance > kOpenSeaKm) {
        int hours = int(std::lround(longitude / 15));
        result.name = "Açık deniz";
        result.detail = format("%s: %.0f km", std::string(place->name).c_str(), distance);
        result.zone = format("Etc/GMT%+d", -hours);  // POSIX işareti terstir
        return result;
    }
    result.name = place->name;
    if (distance > kNearKm) result.distance = distance;
    std::string_view country_name = country ? country->name : places.country_name(place->country);
    result.detail = place->region;
    if (place->region.empty() || place->region == place->name) result.detail = "";
    if (!result.detail.empty()) result.detail += ", ";
    result.detail += country_name;
    result.zone = place->zone;
    result.country = place->country;
    result.exact_elevation = distance <= kNearKm;
    if (result.exact_elevation) result.location.elevation = place->location.elevation;
    else if (country) result.location.elevation = world.elevation(latitude, longitude);
    return result;
}

std::string name_text(const Spot& s) { return s.distance > 0 ? s.name + format(" (%.0f km)", s.distance) : s.name; }

void select_spot(Spot next) {
    spot = std::move(next);
    use_time_zone();
    calendar = std::make_unique<PrayerCalendar>(spot.location, spot.country);
    day.date = {};  // günü yeniden hesaplat
}

// Kullanıcının seçtiği yer; bir sonraki açılış için saklanır.
void choose_spot(Spot next) {
    select_spot(std::move(next));
    const std::string place = spot.distance > 0 || spot.country.empty() ? "" : spot.name;
    if (!save_settings(config_directory(), {place, spot.location.latitude, spot.location.longitude})) {
        std::fprintf(stderr, "vakit: ayarlar kaydedilemedi: %s\n", config_directory().string().c_str());
    }
}

// Son seçilen yer; kayıt yoksa ilk açılışın yeri.
void restore_spot(const Places& places, const World& world) {
    auto saved = load_settings(config_directory());
    if (!saved) saved = Settings{"", spot.location.latitude, spot.location.longitude};
    const Place* place = nullptr;
    for (const Place& p : places.all()) {
        if (p.name == saved->place && std::fabs(p.location.latitude - saved->latitude) < 1e-5 &&
            std::fabs(p.location.longitude - saved->longitude) < 1e-5) {
            place = &p;
            break;
        }
    }
    select_spot(describe(places, world, saved->latitude, saved->longitude, place));
}

void calculate_day(Date date) {
    tm noon{};
    noon.tm_year = date.year - 1900, noon.tm_mon = date.month - 1, noon.tm_mday = date.day;
    noon.tm_hour = 12, noon.tm_isdst = -1;  // yaz saatine mktime karar versin
    mktime(&noon);
    day.date = date;
    day.offset = double(noon.tm_gmtoff);
    day.start = unix_time(date) - day.offset;
    // Saatin değiştiği gün 24 saat değildir; Ay olayları günün gerçek uçları arasında aranır.
    tm midnight = noon, next = noon;
    midnight.tm_hour = next.tm_hour = 0, midnight.tm_isdst = next.tm_isdst = -1, ++next.tm_mday;
    const double first = double(mktime(&midnight)), last = double(mktime(&next));
    // Birbirinden bağımsız ve onar milisaniyelik hesaplar; tıklama beklemesin.
    auto sun = std::async(std::launch::async, [&] { return sun_events(date, spot.location, day.offset); });
    auto moon = std::async(std::launch::async, [&] { return moon_events(first, last, spot.location); });
    auto solar = std::async(std::launch::async, [&] { return solar_prayer_times(date, spot.location, spot.country, day.offset); });
    day.diyanet = calendar->times(date, day.offset);
    day.tomorrow = calendar->times(utc_date(unix_time(date) + kDay), day.offset);
    day.yesterday = calendar->times(utc_date(unix_time(date) - kDay), day.offset);
    day.sun = sun.get(), day.moon = moon.get(), day.solar = solar.get();
}

// Tepe noktaları pahalıdır (0,07 ms). Yollar sabit aralıklı anlardan çizilir ki zaman
// ilerleyince yalnız yeni gelen birkaç an hesaplansın.
struct Overhead {
    Location sun, moon;
};
Overhead overhead(double time) {
    static std::map<double, Overhead> known;
    auto found = known.find(time);
    if (found != known.end()) return found->second;
    if (known.size() > 5000) known.clear();
    return known[time] = {subsolar_point(time), sublunar_point(time)};
}

// Evreler, aralarından biri geçilene dek aynı kalır.
void calculate_phases(double time) {
    static double from = 0, to = 0;
    if (time >= from && time < to) return;
    now.last_new_moon = previous_moon_phase(time, 0);
    from = now.last_new_moon;
    for (int i = 0; i < 4; ++i) {
        if (i > 0) from = std::max(from, previous_moon_phase(time, i * 90));
        now.next[i] = next_moon_phase(time, i * 90);
        to = i > 0 ? std::min(to, now.next[i]) : now.next[i];
    }
}

void calculate_now() {
    const double time = selected_time;
    Atmosphere atmosphere{standard_pressure(spot.location.elevation)};
    now.sun = sun_position(time, spot.location, atmosphere);
    now.moon = moon_position(time, spot.location, atmosphere);
    now.phase = moon_phase(time);
    now.subsolar = subsolar_point(time);
    now.sublunar = sublunar_point(time);
    now.sun_path = {now.subsolar}, now.moon_path = {now.sublunar}, now.marks.clear();
    for (double t = (std::floor(time / kPathStep) + 1) * kPathStep; t < time + kDay; t += kPathStep) {
        now.sun_path.push_back(overhead(t).sun);
        now.moon_path.push_back(overhead(t).moon);
    }
    for (double t = (std::floor((time + day.offset) / kMarkStep) + 1) * kMarkStep - day.offset; t < time + kDay; t += kMarkStep) {
        now.marks.push_back({t, overhead(t).sun, overhead(t).moon});
    }
    // Ay başı hesabı pahalıdır; yalnız gün değişince yapılır.
    static std::optional<double> last;
    Date date = religious_date(time, day.offset, *calendar);
    if (last != unix_time(date)) {
        last = unix_time(date);
        now.hijri = hijri_date(date);
        now.month = hijri_month(now.hijri.year, now.hijri.month);
    }
    calculate_phases(time);
}

void update() {
    if (live) selected_time = double(std::time(nullptr));
    static double last_time = NAN;
    tm t = local_time(selected_time);
    Date date{t.tm_year + 1900, t.tm_mon + 1, t.tm_mday};
    bool new_day = date.year != day.date.year || date.month != day.date.month || date.day != day.date.day;
    if (new_day) calculate_day(date);
    if (new_day || selected_time != last_time) calculate_now();
    last_time = selected_time;
}

void move_days(int days) {
    tm t = local_time(selected_time);
    t.tm_mday += days, t.tm_isdst = -1;
    selected_time = double(mktime(&t));
    live = false;
}

// --- Çizim ---

void text(ImDrawList* list, ImFont* font, ImVec2 position, ImU32 color, const std::string& value, float align = 0) {
    float width = font->CalcTextSizeA(font->FontSize, 1e6f, 0, value.c_str()).x;
    list->AddText(font, font->FontSize, ImVec2(std::floor(position.x - width * align), std::floor(position.y)), color, value.c_str());
}

// Haritanın üstüne, okunması için gölgeli.
void map_text(ImDrawList* list, ImFont* font, ImVec2 position, ImU32 color, const std::string& value, float align = 0) {
    for (ImVec2 d : {ImVec2(-1, 0), ImVec2(1, 0), ImVec2(0, -1), ImVec2(0, 1), ImVec2(1, 2)}) {
        text(list, font, ImVec2(position.x + d.x, position.y + d.y), IM_COL32(4, 8, 18, 150), value, align);
    }
    text(list, font, position, color, value, align);
}

// Evre şekli. Terminatör yarım elipstir; güney yarımkürede görüntü ters döner.
void draw_moon(ImDrawList* list, ImVec2 center, float radius) {
    list->AddCircleFilled(center, radius + 1.5f, IM_COL32(200, 210, 230, 110), 48);
    list->AddCircleFilled(center, radius, IM_COL32(38, 42, 56, 255), 48);
    double angle = now.phase.longitude * M_PI / 180;
    bool right = (now.phase.longitude < 180) == (spot.location.latitude >= 0);
    for (float y = -radius; y <= radius; y += 0.5f) {
        float half = std::sqrt(std::max(0.0f, radius * radius - y * y));
        float from = half * float(std::cos(angle)), to = half;
        if (!right) from = -from, to = -to;
        list->AddLine(ImVec2(center.x + from, center.y + y), ImVec2(center.x + to, center.y + y), kMoonColor, 1);
    }
}

void draw_sun(ImDrawList* list, ImVec2 center) {
    for (int i = 5; i > 0; --i) list->AddCircleFilled(center, 13 + i * 5.0f, IM_COL32(255, 200, 80, 22), 48);
    list->AddCircleFilled(center, 14, kSunColor, 48);
    list->AddCircleFilled(center, 9, IM_COL32(255, 236, 160, 255), 48);
}

void draw_pin(ImDrawList* list, const MapView& map, bool with_name) {
    ImVec2 p = map.screen(spot.location.latitude, spot.location.longitude);
    list->AddCircle(p, 9, IM_COL32(10, 14, 24, 200), 32, 5);
    list->AddCircle(p, 9, kAccent, 32, 2.5f);
    list->AddCircleFilled(p, 3.5f, kAccent, 16);
    if (with_name) map_text(list, fonts.body, ImVec2(p.x + 16, p.y - 11), kText, spot.name);
}

bool near_mouse(ImVec2 point, float radius) {
    ImVec2 mouse = ImGui::GetIO().MousePos;
    return std::hypot(mouse.x - point.x, mouse.y - point.y) < radius;
}

// "ad   değer" satırları
struct Row {
    const char* name;
    std::string value;
};
void tooltip(const char* title, const std::vector<Row>& rows) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 12));
    ImGui::BeginTooltip();
    ImGui::PushFont(fonts.body);
    ImGui::TextColored(ImColor(kAccent), "%s", title);
    if (ImGui::BeginTable("bilgi", 2, ImGuiTableFlags_SizingFixedFit)) {
        for (const Row& row : rows) {
            ImGui::TableNextColumn();
            ImGui::TextColored(ImColor(kDim), "%s ", row.name);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row.value.c_str());
        }
        ImGui::EndTable();
    }
    ImGui::PopFont();
    ImGui::EndTooltip();
    ImGui::PopStyleVar();
}

void sun_tooltip() {
    tooltip("Güneş", {{"Yükseklik", format("%.2f°", now.sun.apparent_altitude)},
                      {"Yön", format("%.2f°", now.sun.azimuth)},
                      {"Doğuş", event_text(day.sun.sunrise)},
                      {"Tepe", clock_text(day.sun.transit)},
                      {"Batış", event_text(day.sun.sunset)},
                      {"Uzaklık", format("%.0f km", sun_ephemeris(selected_time).distance_au * 149597870.7)}});
}

void moon_tooltip() {
    std::vector<Row> rows = {{"Aydınlık", format("%%%.1f", now.phase.illuminated * 100)},
                             {"Yaş", format("%.1f gün", (selected_time - now.last_new_moon) / kDay)},
                             {"Yükseklik", format("%.2f°", now.moon.apparent_altitude)},
                             {"Yön", format("%.2f°", now.moon.azimuth)},
                             {"Doğuş", event_text(day.moon.rises)},
                             {"Tepe", event_text(day.moon.transit)},
                             {"Batış", event_text(day.moon.sets)},
                             {"Uzaklık", format("%.0f km", now.moon.distance_km)}};
    const char* const names[] = {"Yeni ay", "İlk dördün", "Dolunay", "Son dördün"};
    int order[] = {0, 1, 2, 3};
    std::sort(order, order + 4, [](int a, int b) { return now.next[a] < now.next[b]; });
    for (int i : order) rows.push_back({names[i], date_text(now.next[i])});
    tooltip(kPhases[int(phase_name(now.phase))], rows);
}

void draw_sky(ImDrawList* list, MapView& map) {
    map.draw_night(list, now.subsolar);
    map.draw_path(list, now.sun_path, kSunColor);
    map.draw_path(list, now.moon_path, kMoonColor);
    ImVec2 sun = map.screen(now.subsolar.latitude, now.subsolar.longitude);
    ImVec2 moon = map.screen(now.sublunar.latitude, now.sublunar.longitude);
    auto marks = [&](Location Mark::*point, ImVec2 body, ImU32 color, float side) {
        for (const Mark& mark : now.marks) {
            ImVec2 p = map.screen((mark.*point).latitude, (mark.*point).longitude);
            if (std::hypot(p.x - body.x, p.y - body.y) < 40) continue;  // cismin altında kalır
            list->AddCircleFilled(p, 3.5f, color, 16);
            map_text(list, fonts.small, ImVec2(p.x, p.y + side), color, clock_text(mark.time), 0.5f);
        }
    };
    // Yollar yakınsa yazılar karşılıklı taraflara
    float side = now.subsolar.latitude >= now.sublunar.latitude ? -1.0f : 1.0f;
    marks(&Mark::sun, sun, kSunColor, side < 0 ? -24.0f : 6.0f);
    marks(&Mark::moon, moon, kMoonColor, side < 0 ? 6.0f : -24.0f);
    draw_pin(list, map, true);
    draw_sun(list, sun);
    draw_moon(list, moon, 17);
    float below = side < 0 ? 24.0f : -62.0f;
    const char* phase = kPhases[int(phase_name(now.phase))];
    float half = fonts.body->CalcTextSizeA(fonts.body->FontSize, 1e6f, 0, phase).x / 2 + 8;
    float x = std::clamp(moon.x, half, std::max(half, ImGui::GetIO().DisplaySize.x - half));  // kenarda kesilmesin
    map_text(list, fonts.body, ImVec2(x, moon.y + below), kText, phase, 0.5f);
    map_text(list, fonts.small, ImVec2(x, moon.y + below + 20), kDim, format("%%%.0f aydınlık", now.phase.illuminated * 100), 0.5f);
    if (map.hovered() && near_mouse(moon, 22)) moon_tooltip();
    else if (map.hovered() && near_mouse(sun, 22)) sun_tooltip();
}

constexpr ImGuiWindowFlags kPlain = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;

void begin_panel(const char* name, ImVec2 position, ImVec2 size, ImGuiWindowFlags extra = ImGuiWindowFlags_NoBackground) {
    ImGui::SetNextWindowPos(position);
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin(name, nullptr, kPlain | extra);
    ImGui::PopStyleVar(2);
}

// Takvim: ayın günleri. Bir güne basılınca saat korunarak o güne gidilir.
void show_calendar() {
    static int year, month;
    if (ImGui::IsWindowAppearing()) year = day.date.year, month = day.date.month;
    ImGui::PushFont(fonts.body);
    auto turn = [&](int months) {
        int index = std::clamp(year * 12 + month - 1 + months, 1900 * 12, 2101 * 12 - 1);
        year = index / 12, month = index % 12 + 1;
    };
    const float cell = 40;
    if (ImGui::Button("«", ImVec2(cell, 0))) turn(-12);
    ImGui::SameLine();
    if (ImGui::Button("‹", ImVec2(cell, 0))) turn(-1);
    ImGui::SameLine();
    std::string title = format("%s %d", kMonths[month - 1], year);
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(title.c_str()).x) / 2);
    ImGui::TextUnformatted(title.c_str());
    ImGui::SameLine(ImGui::GetWindowWidth() - 2 * cell - ImGui::GetStyle().WindowPadding.x - ImGui::GetStyle().ItemSpacing.x);
    if (ImGui::Button("›", ImVec2(cell, 0))) turn(1);
    ImGui::SameLine();
    if (ImGui::Button("»", ImVec2(cell, 0))) turn(12);
    double first = unix_time({year, month, 1});
    int weekday = (int(std::floor(first / kDay)) % 7 + 7 + 3) % 7;  // 1.1.1970 perşembe; pazartesi 0
    int days = int((unix_time(month == 12 ? Date{year + 1, 1, 1} : Date{year, month + 1, 1}) - first) / kDay);
    if (ImGui::BeginTable("gunler", 7)) {
        for (const char* name : {"Pt", "Sa", "Ça", "Pe", "Cu", "Ct", "Pz"}) {
            ImGui::TableNextColumn();
            ImGui::TextColored(ImColor(kDim), " %s", name);
        }
        for (int i = 0; i < weekday; ++i) ImGui::TableNextColumn();
        for (int d = 1; d <= days; ++d) {
            ImGui::TableNextColumn();
            bool selected = d == day.date.day && month == day.date.month && year == day.date.year;
            if (ImGui::Selectable(format("%3d", d).c_str(), selected, 0, ImVec2(cell, 26))) {
                move_days(int((first - unix_time(day.date)) / kDay) + d - 1);
            }
        }
        ImGui::EndTable();
    }
    ImGui::PopFont();
}

// Üstte yalnız hicri ve miladi tarih. Hicri tarih akşam vaktinde değişir.
void show_header(float width) {
    const float panel = 560, x = (width - panel) / 2;
    begin_panel("tarih", ImVec2(x, 0), ImVec2(panel, kHeaderHeight));
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(ImVec2(x, 0), ImVec2(x + panel, kHeaderHeight - 6), kPanel, 18, ImDrawFlags_RoundCornersBottom);
    text(list, fonts.huge, ImVec2(width / 2, 6), kText,
         format("%d %s %d", now.hijri.day, kHijriMonths[now.hijri.month - 1], now.hijri.year), 0.5f);
    std::string date = format("%d %s %d", day.date.day, kMonths[day.date.month - 1], day.date.year);
    ImVec2 size = fonts.large->CalcTextSizeA(fonts.large->FontSize, 1e6f, 0, date.c_str());

    ImGui::SetCursorPos(ImVec2(60, 6));
    ImGui::InvisibleButton("hicri", ImVec2(panel - 120, 50));
    if (ImGui::IsItemHovered()) {
        tooltip(kHijriMonths[now.hijri.month - 1], {{"İçtima", date_text(now.month.conjunction)},
                                                    {"Hilalin ilk görünüşü", date_text(now.month.first_visibility)}});
    }
    ImGui::SetCursorPos(ImVec2((panel - size.x) / 2 - 8, 60));
    if (ImGui::InvisibleButton("miladi", ImVec2(size.x + 16, 34))) ImGui::OpenPopup("takvim");
    text(list, fonts.large, ImVec2(width / 2, 62), ImGui::IsItemHovered() ? kAccent : kDim, date, 0.5f);
    for (int side : {-1, 1}) {
        ImGui::SetCursorPos(ImVec2(panel / 2 + side * (size.x / 2 + 34) - 17, 60));
        if (ImGui::InvisibleButton(side < 0 ? "onceki" : "sonraki", ImVec2(34, 34))) move_days(side);
        text(list, fonts.large, ImVec2(width / 2 + side * (size.x / 2 + 34), 62),
             ImGui::IsItemHovered() ? kAccent : IM_COL32(120, 130, 148, 255), side < 0 ? "‹" : "›", 0.5f);
    }
    ImGui::SetNextWindowPos(ImVec2(width / 2, kHeaderHeight), 0, ImVec2(0.5f, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 14));
    if (ImGui::BeginPopup("takvim")) {
        show_calendar();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    ImGui::End();
}

// Günün 24 saati; renk göğün o saatteki hâli. Sürüklenince zaman değişir.
void show_timeline(ImDrawList* list, ImVec2 corner, float width) {
    const float height = 16;
    std::vector<std::pair<float, ImU32>> stops;
    const ImU32 night = IM_COL32(22, 30, 62, 255), glow = IM_COL32(236, 146, 84, 255), light = IM_COL32(120, 184, 232, 255);
    auto add = [&](const SunEvent& event, double shift, ImU32 color) {
        if (event.status == EventStatus::Occurs) {
            float previous = stops.empty() ? 0 : stops.back().first;
            stops.push_back({std::clamp(float((event.time + shift - day.start) / kDay), previous, 1.0f), color});
        }
    };
    bool up = sun_position(day.start, spot.location).altitude > kStandardHorizon;
    stops.push_back({0, up ? light : night});
    add(day.sun.astronomical_dawn, 0, night);
    add(day.sun.sunrise, 0, glow);
    add(day.sun.sunrise, 3000, light);
    add(day.sun.sunset, -3000, light);
    add(day.sun.sunset, 0, glow);
    add(day.sun.astronomical_dusk, 0, night);
    stops.push_back({1, stops.size() == 1 ? stops[0].second : day.sun.astronomical_dusk.status == EventStatus::Occurs ? night : stops.back().second});
    for (std::size_t i = 1; i < stops.size(); ++i) {
        list->AddRectFilledMultiColor(ImVec2(corner.x + stops[i - 1].first * width, corner.y),
                                      ImVec2(corner.x + stops[i].first * width, corner.y + height), stops[i - 1].second,
                                      stops[i].second, stops[i].second, stops[i - 1].second);
    }
    list->AddRect(corner, ImVec2(corner.x + width, corner.y + height), IM_COL32(255, 255, 255, 60));
    if (day.diyanet) {
        for (const auto& prayer : kPrayers) {
            float x = float(((*day.diyanet).*prayer.time - day.start) / kDay);
            if (x >= 0 && x <= 1) list->AddLine(ImVec2(corner.x + x * width, corner.y), ImVec2(corner.x + x * width, corner.y + height), IM_COL32(255, 255, 255, 170), 1.5f);
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(corner.x, corner.y - 8));
    ImGui::InvisibleButton("zaman", ImVec2(width, height + 16));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (ImGui::IsItemActive()) {
        double fraction = std::clamp((ImGui::GetIO().MousePos.x - corner.x) / width, 0.0f, 1.0f);
        selected_time = day.start + std::min(std::floor(fraction * 1440) * 60, kDay - 60);
        live = false;
    }
    float x = corner.x + float((selected_time - day.start) / kDay) * width;
    list->AddCircleFilled(ImVec2(x, corner.y + height / 2), 11, IM_COL32(12, 18, 30, 255), 32);
    list->AddCircleFilled(ImVec2(x, corner.y + height / 2), 8.5f, live ? kAccent : kText, 32);

    std::string clock = clock_text(selected_time, live);
    float center = std::clamp(x, corner.x + 44, corner.x + width - 44);
    text(list, fonts.body, ImVec2(center, corner.y - 28), kText, clock, 0.5f);
    if (!live) {  // yalnız başka bir ana bakılırken
        float left = center > corner.x + width - 130 ? center - 110 : center + 34;
        ImGui::SetCursorScreenPos(ImVec2(left, corner.y - 31));
        if (ImGui::InvisibleButton("simdi", ImVec2(76, 26))) live = true;
        text(list, fonts.body, ImVec2(left + 38, corner.y - 28), ImGui::IsItemHovered() ? kText : kAccent, "Şimdi", 0.5f);
    }
}

void show_prayers(ImDrawList* list, ImVec2 corner, float width) {
    if (!day.diyanet) {
        text(list, fonts.body, ImVec2(corner.x + width / 2, corner.y + 18), kDim,
             "Diyanet kuralı bu enlemde bugün için vakit tanımlamıyor.", 0.5f);
        return;
    }
    const PrayerTimes& times = *day.diyanet;
    int next = 0;
    while (next < 6 && times.*kPrayers[next].time <= selected_time) ++next;
    // Yatsıdan sonra sıradaki vakit yarının imsakı, ama bugünün sütununda gösterilir.
    double next_time = next < 6 ? times.*kPrayers[next].time : day.tomorrow ? day.tomorrow->imsak : NAN;
    // Yüksek enlemde yatsı gece yarısını aşar: dünün yatsısı bugün girebilir.
    int current = (next + 5) % 6;
    if (next == 0 && day.yesterday && day.yesterday->yatsi > selected_time) current = 4, next = 5, next_time = day.yesterday->yatsi;
    const SunEvent noon{EventStatus::Occurs, day.solar.ogle};
    const SunEvent* solar[] = {&day.solar.imsak, &day.solar.gunes, &noon, &day.solar.ikindi, &day.solar.aksam, &day.solar.yatsi};
    const float column = width / 6;
    for (int i = 0; i < 6; ++i) {
        ImVec2 low(corner.x + i * column + 4, corner.y), high(corner.x + (i + 1) * column - 4, corner.y + 78);
        bool is_current = i == current, is_next = i == next % 6;
        ImGui::SetCursorScreenPos(low);
        ImGui::InvisibleButton(kPrayers[i].name, ImVec2(high.x - low.x, high.y - low.y));
        bool hovered = ImGui::IsItemHovered();
        if (is_current) list->AddRectFilled(low, high, IM_COL32(255, 196, 92, 40), 10);
        if (is_current || hovered) list->AddRect(low, high, is_current ? IM_COL32(255, 196, 92, 150) : IM_COL32(255, 255, 255, 50), 10);
        float x = (low.x + high.x) / 2;
        double time = times.*kPrayers[i].time;
        text(list, fonts.small, ImVec2(x, low.y + 4), is_current ? kAccent : kDim, kPrayers[i].name, 0.5f);
        text(list, fonts.large, ImVec2(x, low.y + 24), kText, clock_text(time), 0.5f);
        if (is_next && std::isfinite(next_time)) {
            std::string left = duration_text(next_time - selected_time);
            bool wide = fonts.small->CalcTextSizeA(fonts.small->FontSize, 1e6f, 0, (left + " kaldı").c_str()).x < high.x - low.x;
            text(list, fonts.small, ImVec2(x, low.y + 57), kDim, wide ? left + " kaldı" : left, 0.5f);
        }
        if (hovered) {
            std::vector<Row> rows = {{"Diyanet", clock_text(time)}};
            if (solar[i]->status == EventStatus::Occurs) {
                int seconds = int(std::lround(time - solar[i]->time));
                rows.push_back({"Gökte", clock_text(solar[i]->time, true)});
                rows.push_back({"Fark", format("%c%d:%02d", seconds < 0 ? '-' : '+', std::abs(seconds) / 60, std::abs(seconds) % 60)});
            } else {
                rows.push_back({"Gökte", "bugün oluşmuyor"});
            }
            if (times.estimated && (i == 0 || i == 5)) rows.push_back({"", "takdir ile bulundu"});
            // Öbür vakitleri örtmesin diye şeridin üstünde
            ImGui::SetNextWindowPos(ImVec2(x, corner.y - 72), 0, ImVec2(0.5f, 1));
            tooltip(kPrayers[i].name, rows);
        }
    }
}

std::string coordinate_text() {
    return format("%.4f° %c  %.4f° %c", std::fabs(spot.location.latitude), spot.location.latitude < 0 ? 'G' : 'K',
                  std::fabs(spot.location.longitude), spot.location.longitude < 0 ? 'B' : 'D');
}

// Uzun metni panele sığdırır.
std::string fit(ImFont* font, std::string value, float width) {
    if (font->CalcTextSizeA(font->FontSize, 1e6f, 0, value.c_str()).x <= width) return value;
    while (!value.empty() && font->CalcTextSizeA(font->FontSize, 1e6f, 0, (value + "…").c_str()).x > width) {
        do value.pop_back(); while (!value.empty() && (value.back() & 0xC0) == 0x80);  // UTF-8 devam baytı
        if (!value.empty() && (value.back() & 0x80)) value.pop_back();
    }
    return value + "…";
}

void show_strip(ImVec2 display, MapView& map) {
    const float top = display.y - kStripHeight;
    begin_panel("vakitler", ImVec2(0, top), ImVec2(display.x, kStripHeight));
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(ImVec2(0, top), display, kPanel);
    text(list, fonts.large, ImVec2(22, top + 16), kText, fit(fonts.large, name_text(spot), kPlaceWidth - 40));
    // Uzun bölge adları küçük yazıyla sığar.
    ImFont* font = fonts.body->CalcTextSizeA(fonts.body->FontSize, 1e6f, 0, spot.detail.c_str()).x > kPlaceWidth - 40 ? fonts.small : fonts.body;
    text(list, font, ImVec2(22, top + 50), kDim, fit(font, spot.detail, kPlaceWidth - 40));
    text(list, fonts.body, ImVec2(22, top + 82), kText,
         offset_text() + format("   Rakım %s%.0f m", spot.exact_elevation ? "" : "≈", spot.location.elevation));
    text(list, fonts.small, ImVec2(22, top + 112), kDim, coordinate_text());

    const float left = kPlaceWidth, right = display.x - kButtonWidth - 30;
    show_timeline(list, ImVec2(left, top + 38), right - left);
    show_prayers(list, ImVec2(left, top + 68), right - left);

    ImVec2 low(display.x - kButtonWidth - 14, top + 38), high(display.x - 14, top + 38 + 62);
    ImGui::SetCursorScreenPos(low);
    if (ImGui::InvisibleButton("kip", ImVec2(high.x - low.x, high.y - low.y))) {
        if (mode == Mode::Sky) {
            mode = Mode::Select;
            map.fly_to(spot.location.latitude, spot.location.longitude, 28);
        } else {
            mode = Mode::Sky;
            map.show_world();
        }
    }
    bool hovered = ImGui::IsItemHovered();
    list->AddRectFilled(low, high, hovered ? IM_COL32(255, 210, 120, 255) : kAccent, 12);
    text(list, fonts.body, ImVec2((low.x + high.x) / 2, low.y + 20), IM_COL32(24, 20, 10, 255), mode == Mode::Sky ? "Yer seç" : "Tamam", 0.5f);
    ImGui::End();
}

void show_search(const Places& places, const World& world, MapView& map) {
    static char query[96] = "";
    static std::string last_query;
    static std::vector<const Place*> found;
    begin_panel("arama", ImVec2(18, 18), ImVec2(430, found.empty() ? 52 : 60 + found.size() * 50.0f));
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImVec2 low = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    list->AddRectFilled(low, ImVec2(low.x + size.x, low.y + size.y), IM_COL32(12, 18, 30, 240), 14);
    ImGui::PushFont(fonts.body);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(16, 14));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
    ImGui::SetNextItemWidth(size.x);
    static Mode last_mode = Mode::Sky;
    if (last_mode != mode) ImGui::SetKeyboardFocusHere(), query[0] = 0;
    last_mode = mode;
    bool enter = ImGui::InputTextWithHint("##ara", "Şehir veya ilçe ara", query, sizeof query, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if (last_query != query) found = places.search(query, 7), last_query = query;
    const Place* chosen = enter && !found.empty() ? found[0] : nullptr;
    for (std::size_t i = 0; i < found.size(); ++i) {
        const Place& place = *found[i];
        ImVec2 row(low.x + 8, low.y + 54 + i * 50.0f);
        ImGui::SetCursorScreenPos(row);
        ImGui::PushID(int(i));
        if (ImGui::InvisibleButton("sonuc", ImVec2(size.x - 16, 48))) chosen = &place;
        if (ImGui::IsItemHovered()) list->AddRectFilled(row, ImVec2(row.x + size.x - 16, row.y + 48), IM_COL32(255, 255, 255, 26), 8);
        ImGui::PopID();
        std::string name(place.name), detail(place.region);
        if (!place.other_name.empty()) name += " (" + std::string(place.other_name) + ")";
        if (!detail.empty()) detail += ", ";
        text(list, fonts.body, ImVec2(row.x + 10, row.y + 3), kText, fit(fonts.body, name, size.x - 40));
        text(list, fonts.small, ImVec2(row.x + 10, row.y + 26), kDim,
             fit(fonts.small, detail + std::string(places.country_name(place.country)), size.x - 40));
    }
    ImGui::PopFont();
    ImGui::End();
    if (chosen) {
        choose_spot(describe(places, world, 0, 0, chosen));
        map.fly_to(chosen->location.latitude, chosen->location.longitude, 60);
        query[0] = 0;
    }
    if (last_query.empty() && query[0] == 0) found.clear();
}

void render(const Places& places, const World& world, MapView& map) {
    ImVec2 display = ImGui::GetIO().DisplaySize;
    // Tıklanınca panellerin önüne geçmemeli.
    begin_panel("dunya", ImVec2(0, 0), display, ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(ImVec2(0, 0), display, IM_COL32(24, 58, 94, 255));
    float header = mode == Mode::Sky ? kHeaderHeight : 0;
    auto click = map.update(ImVec2(0, header), ImVec2(display.x, display.y - kStripHeight));
    if (click && mode == Mode::Select) {
        choose_spot(describe(places, world, click->latitude, click->longitude, click->place));
    }
    update();
    map.draw_land(list);
    if (mode == Mode::Sky) {
        draw_sky(list, map);
    } else {
        map.draw_labels(list, fonts.small);
        draw_pin(list, map, false);
        if (map.hovered() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const double latitude = map.mouse_latitude(), longitude = map.mouse_longitude();
            Spot here = describe(places, world, latitude, longitude, nullptr);
            ImGui::PushFont(fonts.small);
            ImGui::SetTooltip("%s\n%s", name_text(here).c_str(), here.detail.c_str());
            ImGui::PopFont();
        }
    }
    ImGui::End();
    if (mode == Mode::Sky) show_header(display.x);
    show_strip(display, map);
    if (mode == Mode::Select) show_search(places, world, map);
}

// data/ programın yanındadır; program hangi klasörden açılırsa açılsın bulunmalı.
std::string read_file(const char* name) {
    std::error_code error;  // /proc yoksa çalışılan klasöre bakılır
    const std::filesystem::path path = std::filesystem::read_symlink("/proc/self/exe", error).parent_path() / name;
    std::ifstream file(path, std::ios::binary);
    std::stringstream content;
    if (!file || !(content << file.rdbuf())) throw std::runtime_error(path.string() + " okunamadı");
    return content.str();
}

// İşletim sisteminin varsayılan yazı tipi; bulunamazsa boş.
std::string system_font() {
#ifdef __APPLE__
    return "/System/Library/Fonts/Helvetica.ttc";
#else
    std::string path;
    if (std::FILE* pipe = popen("fc-match -f '%{file}'", "r")) {
        char part[512];
        while (std::fgets(part, sizeof part, pipe)) path += part;
        pclose(pipe);
    }
    return path;
#endif
}

void load_fonts() {
    static const ImWchar all[] = {0x20, 0x24F, 0x2B0, 0x36F, 0x400, 0x45F, 0x1E00, 0x1EFF, 0x2010, 0x2044, 0x2248, 0x2248, 0};
    static const ImWchar turkish[] = {0x20, 0x17F, 0x2010, 0x203A, 0x2248, 0x2248, 0};
    const std::string path = system_font();
    const bool found = std::ifstream(path).good();
    if (!found) std::fprintf(stderr, "vakit: sistemin yazı tipi bulunamadı, ImGui'ninki kullanılıyor\n");
    auto load = [&](float size, const ImWchar* ranges) {
        ImFontAtlas* atlas = ImGui::GetIO().Fonts;
        if (found) return atlas->AddFontFromFileTTF(path.c_str(), size, nullptr, ranges);
        ImFontConfig config;
        config.SizePixels = size;
        return atlas->AddFontDefault(&config);
    };
    fonts.body = load(19, all);
    fonts.small = load(16, all);
    fonts.large = load(27, all);
    fonts.huge = load(46, turkish);
}

void set_style() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = style.PopupRounding = 12;
    style.FrameRounding = 8;
    style.Colors[ImGuiCol_PopupBg] = ImColor(IM_COL32(12, 18, 30, 246));
    style.Colors[ImGuiCol_Border] = ImColor(IM_COL32(255, 255, 255, 40));
    style.Colors[ImGuiCol_Button] = ImColor(IM_COL32(255, 255, 255, 16));
    style.Colors[ImGuiCol_ButtonHovered] = style.Colors[ImGuiCol_HeaderHovered] = ImColor(IM_COL32(255, 196, 92, 90));
    style.Colors[ImGuiCol_ButtonActive] = style.Colors[ImGuiCol_HeaderActive] = ImColor(IM_COL32(255, 196, 92, 140));
    style.Colors[ImGuiCol_Header] = ImColor(IM_COL32(255, 196, 92, 70));
}

void run(GLFWwindow* window) {
    const Places places(read_file("data/places.tsv"));
    const World world(read_file("data/map.bin"), read_file("data/elevation.bin"));
    const Borders borders(read_file("data/borders.bin"));
    MapView map(places, world, borders);
    restore_spot(places, world);

    int busy = 0;  // olaydan sonra art arda çizilecek kare; ImGui'nin yerleşmesi birkaç kare alır
    while (!glfwWindowShouldClose(window)) {
        // Boştayken saniyede birkaç kez çizmek saate yeter.
        constexpr double kIdle = 0.25;
        if (busy > 0 || map.moving()) {
            glfwPollEvents();
            --busy;
        } else {
            double before = glfwGetTime();
            glfwWaitEventsTimeout(kIdle);
            // Olay, sürenin tam sonunda da gelmiş olabilir; o zaman da birkaç kare çizilir.
            busy = glfwGetTime() - before < 0.9 * kIdle ? 5 : 2;
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape) && mode == Mode::Select) mode = Mode::Sky, map.show_world();
        render(places, world, map);
        ImGui::Render();
        int width, height;
        glfwGetFramebufferSize(window, &width, &height);
        glViewport(0, 0, width, height);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }
}

}  // namespace

int main() {
    if (!glfwInit()) return 1;
    GLFWwindow* window = glfwCreateWindow(1360, 860, "Vakit", nullptr, nullptr);
    if (!window) return glfwTerminate(), 1;
    glfwSetWindowSizeLimits(window, 1120, 640, GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    ImGui::CreateContext();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 130");
    ImGui::GetIO().IniFilename = nullptr;
    set_style();
    load_fonts();

    int status = 0;
    try {
        run(window);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "vakit: %s\n", error.what());
        status = 1;
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return status;
}
