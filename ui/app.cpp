// İki kip vardır. Gökyüzü: dünya haritasında güneş, Ay, yolları ve gece; istenirse bunların
// yerine her yerin o andaki vakti (show_periods). Yer seçimi:
// aynı haritada yakınlaşıp bir noktaya basılır veya ad aranır. Alttaki vakit şeridi
// ikisinde de seçili yere aittir.
//
// Yerleşim pencerenin boyutuna göre seçilir (Layout). Bütün ölçüler yoğunluktan bağımsız
// birimdir (dp); telefonda DisplaySize, piksel / ekran yoğunluğu olarak verilmelidir.
#include "app.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"  // GetInputTextState
#include "../src/hijri.hpp"
#include "../src/moon.hpp"
#include "../src/places.hpp"
#include "../src/prayer.hpp"
#include "../src/settings.hpp"
#include "../src/sun.hpp"
#include "../src/timezone.hpp"
#include "map.hpp"

using namespace vakit;

namespace {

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

// Tek zemin, tek vurgu. Bölümleri kutular değil ince çizgiler ve boşluk ayırır.
constexpr ImU32 kInk = IM_COL32(11, 14, 20, 255), kSurface = IM_COL32(19, 23, 31, 255), kLine = IM_COL32(255, 255, 255, 24);
constexpr ImU32 kText = IM_COL32(236, 234, 228, 255), kDim = IM_COL32(146, 153, 166, 255), kFaint = IM_COL32(122, 130, 144, 255);
constexpr ImU32 kAccent = IM_COL32(214, 181, 122, 255), kHover = IM_COL32(255, 255, 255, 13), kCurrent = IM_COL32(214, 181, 122, 24);
constexpr ImU32 kKerahat = IM_COL32(236, 104, 92, 255), kKerahatCell = IM_COL32(236, 104, 92, 34), kKerahatBar = IM_COL32(240, 66, 54, 255);
constexpr ImU32 kSunColor = IM_COL32(232, 200, 134, 255), kMoonColor = IM_COL32(204, 211, 223, 255);
constexpr float kPlaceWidth = 350;  // geniş yerleşimde yer bilgisinin sütunu
constexpr double kDay = 86400;
constexpr double kNearKm = 3;       // bu kadar yakındaysa yerin kendisi sayılır
constexpr double kOpenSeaKm = 150;  // kıyıdan bundan uzakta yerin saat dilimi kullanılmaz

enum class Mode { Sky, Select } mode = Mode::Sky;
bool show_periods = false;
bool coloring() { return show_periods && mode == Mode::Sky; }  // vakit renkleri görünüyor mu?

struct Fonts {
    ImFont *small, *body, *large, *title, *huge;
} fonts;

// Aynı parçaların pencereye göre üç dizilişi.
struct Layout {
    enum class Shape {
        Wide,   // masaüstü: tarih üstte ortada, altta tek şerit
        Tall,   // dikey telefon ve tablet: üstte dünya, altta alt alta bilgiler
        Short,  // yatay telefon: harita tam ekran, tarih ve yer köşelerde, altta ince şerit
    } shape = Shape::Wide;
    ImVec2 display;
    float header = 0;     // üstte haritayı örten yükseklik
    float panel = 0;      // alt panelin üst kenarı
    float cards = 0;      // Güneş ve Ay kartlarının yüksekliği; sığmıyorsa 0
    int columns = 6;      // vakitlerin sütun sayısı; 1 ise liste
    float cell = 78;      // bir vaktin yüksekliği
    float map_latitude = 0;  // bütün dünya gösterilirken ortadaki enlem

    bool typing = false;  // ekran klavyesi açık: yalnız harita ve arama görünür

    bool wide() const { return shape == Shape::Wide; }
    bool tall() const { return shape == Shape::Tall; }
} layout;
constexpr float kPlaceHeight = 98, kTimelineHeight = 62, kCardHeight = 112, kMargin = 12;

// Son girdi parmaktan mı? Parmak kalkınca imleç yoktur ama ImGui son yeri tutar; açılan bilgi
// böylece bir sonraki dokunuşa kadar okunur.
bool touching() { return ImGui::GetIO().MouseSource == ImGuiMouseSource_TouchScreen; }

void arrange(ImVec2 display) {
    using Shape = Layout::Shape;
    layout = {};
    layout.display = display;
    const float w = display.x, h = display.y;
    layout.shape = w >= 1100 && h >= 560 && h <= 0.7f * w ? Shape::Wide : h > 0.62f * w ? Shape::Tall : Shape::Short;
    const bool sky = mode == Mode::Sky;
    if (!sky && touching() && ImGui::GetIO().WantTextInput) {
        layout.typing = true, layout.panel = h;
    } else if (layout.wide()) {
        layout.header = sky ? 122 : 0;
        layout.panel = h - 156;
    } else if (layout.shape == Shape::Short) {
        // Avrupa ile Asya'nın kuzeyi görünsün; güneyde yalnız okyanus örtülür.
        layout.cell = 66, layout.panel = h - 132;
        // Çok alçak ekranda da kışın Güneş ve altındaki pay görünsün.
        layout.map_latitude = std::min(18.0f, layout.panel / 2 / (w / 360) - 31);
    } else {
        const float row = w >= 600 ? 80 : 150;  // vakitlerin en az yüksekliği: tek sıra veya 3 x 2
        layout.columns = w >= 600 ? 6 : 3;
        float used = kPlaceHeight + kMargin;
        if (!sky) {  // harita büyüsün diye yalnız yer ve vakitler
            layout.panel = h - used - row;
            layout.cell = row * layout.columns / 6;
            return;
        }
        used += kTimelineHeight;
        layout.header = w >= 600 ? 122 : 108;
        layout.panel = std::min(layout.header + w / 2, h - used - row);  // dünya 2:1'dir
        float left = h - layout.panel - used;
        if (left >= kCardHeight + kMargin + row) layout.cards = kCardHeight, left -= kCardHeight + kMargin;
        if (left >= 6 * 40) layout.columns = 1;
        else if (left >= 150) layout.columns = 3;
        layout.cell = left * layout.columns / 6;
    }
}

struct Spot {
    Location location{38.72868, 34.38236, 1054};
    std::string name, detail, zone, country;
    double distance = 0;  // adı verilen yere, km; içindeyse 0
    bool exact_elevation = false;
};

// Hicri tarih ile günün adı gece yarısı değil akşam vaktinde değişir.
struct ReligiousDay {
    double end;  // akşam vakti
    HijriDate hijri;
    int weekday;
    HijriMonth month;
};

// Seçilen yere ve güne bağlı sonuçlar
struct Day {
    Date date;
    double start, offset;  // yerel gece yarısı; UTC farkı, saniye
    SunEvents sun;
    MoonEvents moon;
    SolarPrayerTimes solar;
    std::optional<PrayerTimes> diyanet, tomorrow, yesterday;
    ReligiousDay religious[3];  // önceki, bu ve sonraki gün
    bool starts_light;  // gün başlarken Güneş ufkun üstünde
};
std::filesystem::path settings_folder;

// Yolların üstünde, seçili yerin saatiyle her 3 saatte bir
struct Mark {
    double time;
    Location sun, moon;
};

// Evreler, aralarından biri geçilene dek aynı kalır.
struct Phases {
    double from = 0, to = 0;  // geçerli oldukları aralık
    double last_new_moon, next[4];  // sonraki yeni ay, ilk dördün, dolunay, son dördün
};

// Seçilen ana bağlı sonuçlar
struct Now {
    double time = NAN;  // hesaplandığı an; seçili zamandan biraz geride olabilir
    SunPosition sun;
    MoonPosition moon;
    MoonPhase phase;
    Location subsolar, sublunar;
    std::vector<Location> sun_path, moon_path;  // önümüzdeki 24 saat
    std::vector<Mark> marks;
    ReligiousDay religious;
    Phases phases;
};
constexpr double kKerahatWarning = 3600;  // kerahate bu kadar kala haber verilir, saniye
constexpr double kPathStep = 1800, kMarkStep = 3 * 3600;

// Ekranda görünen: bir yer, bir an ve onlar için hesaplananlar. Hep birlikte değişir; bir yerin vakitleri başka
// bir yerin adıyla hiç görünmez.
struct Scene {
    Spot spot;
    TimeZone zone;
    Method method;
    double time;
    Day day;
    Now now;
} shown;
const Spot& spot = shown.spot;
const TimeZone& zone = shown.zone;
const Method& method = shown.method;
double& selected_time = shown.time;
const Day& day = shown.day;
Now& now = shown.now;

// Kullanıcının istediği. Yeri, yöntemi veya günü görünenden farklıysa hesabı arka planda yapılır.
struct Wanted {
    Spot spot;
    TimeZone zone;
    Method method = kUsualMethod;  // ikindi ve yüksek enlem için
    double time = 0;
    bool changed = true;  // yer veya yöntem
} wanted;
bool live = true;  // şimdiki zaman gösterilir

ZoneList zones;

struct Clock {
    Date date;
    int hour, minute, second;
};
Clock local_time(double time, const TimeZone& place = zone) {
    const double local = std::floor(time) + place.offset(time);
    const Date date = utc_date(local);
    const int seconds = int(local - unix_time(date));
    return {date, seconds / 3600, seconds / 60 % 60, seconds % 60};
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
    const Clock t = local_time(time);
    return seconds ? format("%02d:%02d:%02d", t.hour, t.minute, t.second) : format("%02d:%02d", t.hour, t.minute);
}

std::string date_text(double time) {
    const Clock t = local_time(time);
    return format("%d %s %d %02d:%02d", t.date.day, kMonths[t.date.month - 1], t.date.year, t.hour, t.minute);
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
Spot describe(const Places& places, const World& world, double latitude, double longitude, const std::optional<Place>& chosen) {
    Spot result;
    result.location = {latitude, longitude, 0};
    const World::Country* country = nullptr;
    double distance = 0;
    Place place;
    if (chosen) {
        place = *chosen;
        result.location = place.location;
    } else {
        place = places.nearest(latitude, longitude).value_or(place);  // sınırsız aramada hep vardır
        distance = distance_to(place, latitude, longitude);
        country = world.country_at(latitude, longitude);
        // Sınırın öbür yanındaki daha yakın şehir değil, noktanın kendi ülkesi geçerlidir.
        // Deniz aşırı topraklar listede ayrı ülke olduğundan çok uzaktaki sonuç alınmaz.
        if (country && country->code != place.country) {
            if (const auto same = places.nearest(latitude, longitude, country->code, distance + kOpenSeaKm)) {
                place = *same, distance = distance_to(place, latitude, longitude);
            }
        }
    }
    if (!country && distance > kOpenSeaKm) {
        int hours = int(std::lround(longitude / 15));
        result.name = "Açık deniz";
        result.detail = format("%s: %.0f km", std::string(place.name).c_str(), distance);
        result.zone = format("Etc/GMT%+d", -hours);  // POSIX işareti terstir
        return result;
    }
    result.name = place.name;
    if (distance > kNearKm) result.distance = distance;
    std::string_view country_name = country ? country->name : places.country_name(place.country);
    if (place.region != place.name) result.detail = place.region;
    if (!result.detail.empty()) result.detail += ", ";
    result.detail += country_name;
    result.zone = place.zone;
    result.country = place.country;
    result.exact_elevation = distance <= kNearKm;
    if (result.exact_elevation) result.location.elevation = place.location.elevation;
    else if (country) result.location.elevation = world.elevation(latitude, longitude);
    return result;
}

std::string name_text(const Spot& s) { return s.distance > 0 ? s.name + format(" (%.0f km)", s.distance) : s.name; }

void select_spot(Spot next) {
    wanted.spot = std::move(next);
    wanted.zone = zones.find(wanted.spot.zone);
    wanted.changed = true;
}

// Android'de ana ekrandaki widget uygulama çalışmadan hesaplar; yer listesini okumasın.
void inform_widget() {
    if (current_platform() != Platform::Android) return;
    save_place(settings_folder, {wanted.spot.name, wanted.spot.country, wanted.spot.zone, wanted.spot.location, wanted.method});
}

// Yer ve yöntem, bir sonraki açılış için.
void remember() {
    inform_widget();
    const Spot& s = wanted.spot;
    const std::string place = s.distance > 0 || s.country.empty() ? "" : s.name;
    if (!save_settings(settings_folder, {place, s.location.latitude, s.location.longitude, wanted.method})) {
        std::fprintf(stderr, "vakit: ayarlar kaydedilemedi: %s\n", settings_folder.string().c_str());
    }
}

void choose_spot(Spot next) {
    select_spot(std::move(next));
    remember();
}

void choose_method(Method next) {
    wanted.method = next, wanted.changed = true;
    remember();
}

// Son seçilen yer; kayıt yoksa ilk açılışın yeri.
void restore_spot(const Places& places, const World& world) {
    auto saved = load_settings(settings_folder);
    if (!saved) saved = Settings{"", Spot().location.latitude, Spot().location.longitude, kUsualMethod};
    wanted.method = saved->method;
    std::optional<Place> place;
    std::vector<int> here;
    places.within(saved->latitude - 1e-5, saved->latitude + 1e-5, saved->longitude - 1e-5, 2e-5, 100, here);
    for (int i : here) if (const Place p = places.at(std::size_t(i)); p.name == saved->place && !place) place = p;
    select_spot(describe(places, world, saved->latitude, saved->longitude, place));
    inform_widget();
}

// Tepe noktaları pahalıdır (0,07 ms). Yollar sabit aralıklı anlardan çizilir ki zaman
// ilerleyince yalnız yeni gelen birkaç an hesaplansın.
struct Overhead {
    Location sun, moon;
};
Overhead overhead(double time) {
    static std::mutex mutex;
    static std::map<double, Overhead> known;
    const std::lock_guard<std::mutex> lock(mutex);
    if (const auto found = known.find(time); found != known.end()) return found->second;
    if (known.size() > 5000) known.clear();
    return known[time] = {subsolar_point(time), sublunar_point(time)};
}

void calculate_phases(Phases& phases, double time) {
    if (time >= phases.from && time < phases.to) return;
    phases.last_new_moon = previous_moon_phase(time, 0);
    phases.from = phases.last_new_moon;
    for (int i = 0; i < 4; ++i) {
        if (i > 0) phases.from = std::max(phases.from, previous_moon_phase(time, i * 90));
        phases.next[i] = next_moon_phase(time, i * 90);
        phases.to = i > 0 ? std::min(phases.to, phases.next[i]) : phases.next[i];
    }
}

Atmosphere atmosphere(const Location& location) { return {standard_pressure(location.elevation)}; }

void calculate_now(Now& out, const Location& location, const Day& that_day, double time) {
    out.time = time;
    out.sun = sun_position(time, location, atmosphere(location));
    out.moon = moon_position(time, location, atmosphere(location));
    out.phase = moon_phase(time);
    out.subsolar = subsolar_point(time);
    out.sublunar = sublunar_point(time);
    out.sun_path = {out.subsolar}, out.moon_path = {out.sublunar}, out.marks.clear();
    // `after` anından sonraki, `step`in katı olan i. an
    auto mark = [](double after, double step, int i) { return (std::floor(after / step) + i) * step; };
    for (int i = 1; mark(time, kPathStep, i) < time + kDay; ++i) {
        const Overhead at = overhead(mark(time, kPathStep, i));
        out.sun_path.push_back(at.sun);
        out.moon_path.push_back(at.moon);
    }
    for (int i = 1; mark(time + that_day.offset, kMarkStep, i) - that_day.offset < time + kDay; ++i) {
        const double t = mark(time + that_day.offset, kMarkStep, i) - that_day.offset;
        const Overhead at = overhead(t);
        out.marks.push_back({t, at.sun, at.moon});
    }
    out.religious = *std::find_if(that_day.religious, std::end(that_day.religious) - 1, [&](const ReligiousDay& d) { return time < d.end; });
    calculate_phases(out.phases, time);
}

// Yer, yöntem veya gün değişince gereken bütün hesap; telefonda saniyenin onda birkaçı sürer. Yalnız arka plandaki
// işler kullanır.
class SceneCalculator {
public:
    Scene calculate(const Wanted& w) {
        if (w.changed || !calendar_) calendar_ = std::make_unique<PrayerCalendar>(w.spot.location, w.spot.country, w.method);
        Scene scene{w.spot, w.zone, w.method, w.time, {}, {}};
        calculate_day(scene, local_time(w.time, w.zone).date);
        scene.now.phases = phases_;
        calculate_now(scene.now, w.spot.location, scene.day, w.time);
        phases_ = scene.now.phases;
        return scene;
    }

private:
    void calculate_day(Scene& scene, Date date) {
        const Spot& s = scene.spot;
        Day& out = scene.day;
        const double midnight = unix_time(date);
        out.date = date;
        out.offset = scene.zone.offset(scene.zone.from_local(midnight + kDay / 2));
        out.start = midnight - out.offset;
        out.diyanet = calendar_->times(date, out.offset);
        out.tomorrow = calendar_->times(utc_date(midnight + kDay), out.offset);
        out.yesterday = calendar_->times(utc_date(midnight - kDay), out.offset);
        out.solar = solar_prayer_times(date, s.location, s.country, out.offset, scene.method.asr);
        out.sun = sun_events(date, s.location, out.offset);
        // Saatin değiştiği gün 24 saat değildir; Ay olayları günün gerçek uçları arasında aranır.
        out.moon = moon_events(scene.zone.from_local(midnight), scene.zone.from_local(midnight + kDay), s.location);
        out.starts_light = sun_position(out.start, s.location).altitude > kStandardHorizon;
        for (int i = 0; i < 3; ++i) {
            const Date that = utc_date(midnight + (i - 1) * kDay);
            const HijriDate hijri = hijri_date(that);
            out.religious[i] = {religious_day_end(that, out.offset, *calendar_), hijri, weekday_of(that), hijri_month(hijri.year, hijri.month)};
        }
    }

    std::unique_ptr<PrayerCalendar> calendar_;  // mevsimi saklar; aynı yerin öbür günleri hemen çıkar
    Phases phases_;
};
std::shared_ptr<SceneCalculator> calculator;
std::future<Scene> calculating;

// Gök, Güneş haritada yarım piksel ilerleyince veya dakika değişince yeniden hesaplanır.
void update(Worker& worker, double pixels_per_degree) {
    if (live) wanted.time = double(std::time(nullptr));
    if (arrived(calculating)) shown = calculating.get();
    if (calculating.valid()) return;  // hazır olana dek bir önceki görünür
    const Date date = local_time(wanted.time, wanted.zone).date;
    if (wanted.changed || date.year != day.date.year || date.month != day.date.month || date.day != day.date.day) {
        calculating = worker.start([calculator = calculator, w = wanted] { return calculator->calculate(w); }, true);
        wanted.changed = false;
        return;
    }
    selected_time = wanted.time;
    const double age = selected_time - now.time, step = live ? 0.5 / pixels_per_degree * 240 : 0;  // derecesi 240 saniye
    const bool same_minute = std::floor(selected_time / 60) == std::floor(now.time / 60);
    if (!(age == 0 || (age > 0 && age < step && same_minute))) calculate_now(now, spot.location, day, selected_time);
}

void move_days(int days) {
    wanted.time = wanted.zone.from_local(wanted.time + wanted.zone.offset(wanted.time) + days * kDay);
    live = false;
}

// --- Çizim ---

float text_width(ImFont* font, const std::string& value) { return font->CalcTextSizeA(font->FontSize, 1e6f, 0, value.c_str()).x; }

// Sığan ilk yazı tipi; büyükten küçüğe verilir.
ImFont* fitting(std::initializer_list<ImFont*> choices, const std::string& value, float width) {
    for (ImFont* font : choices) if (text_width(font, value) <= width) return font;
    return *(choices.end() - 1);
}

void text(ImDrawList* list, ImFont* font, ImVec2 position, ImU32 color, const std::string& value, float align = 0) {
    float width = text_width(font, value);
    list->AddText(font, font->FontSize, ImVec2(std::floor(position.x - width * align), std::floor(position.y)), color, value.c_str());
}

// Yön oku: iki kısa çizgi. (x, y) okun baktığı yön.
void chevron(ImDrawList* list, ImVec2 center, float x, float y, ImU32 color, float size = 5) {
    const ImVec2 tip(center.x + x * size / 2, center.y + y * size / 2);
    list->PathLineTo(ImVec2(tip.x - x * size - y * size, tip.y - y * size - x * size));
    list->PathLineTo(tip);
    list->PathLineTo(ImVec2(tip.x - x * size + y * size, tip.y - y * size + x * size));
    list->PathStroke(color, 0, 1.6f);
}

// Basılabilen alan; imleç el olur. Üzerindeyse `hovered`.
bool tap_area(const char* name, ImVec2 low, ImVec2 size, bool& hovered) {
    ImGui::SetCursorScreenPos(low);
    const bool pressed = ImGui::InvisibleButton(name, size);
    hovered = ImGui::IsItemHovered() && (!touching() || ImGui::IsMouseDown(ImGuiMouseButton_Left));  // parmak kalkınca sönsün
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return pressed;
}

void hairline(ImDrawList* list, ImVec2 from, ImVec2 to) { list->AddRectFilled(from, ImVec2(std::max(to.x, from.x + 1), std::max(to.y, from.y + 1)), kLine); }

// Haritanın üstüne, okunması için gölgeli.
void map_text(ImDrawList* list, ImFont* font, ImVec2 position, ImU32 color, const std::string& value, float align = 0) {
    for (ImVec2 d : {ImVec2(-1, 0), ImVec2(1, 0), ImVec2(0, -1), ImVec2(0, 1), ImVec2(1, 2)}) {
        text(list, font, ImVec2(position.x + d.x, position.y + d.y), IM_COL32(6, 9, 14, 130), value, align);
    }
    text(list, font, position, color, value, align);
}

// Evre şekli. Terminatör yarım elipstir; güney yarımkürede görüntü ters döner.
void draw_moon(ImDrawList* list, ImVec2 center, float radius) {
    list->AddCircleFilled(center, radius + 3, IM_COL32(11, 14, 20, 150), 48);
    list->AddCircleFilled(center, radius + 0.8f, IM_COL32(120, 128, 142, 255), 48);
    list->AddCircleFilled(center, radius, IM_COL32(30, 35, 45, 255), 48);
    double angle = now.phase.longitude * M_PI / 180;
    bool right = (now.phase.longitude < 180) == (spot.location.latitude >= 0);
    for (int i = 0; i <= int(4 * radius); ++i) {
        const float y = 0.5f * float(i) - radius;
        float half = std::sqrt(std::max(0.0f, radius * radius - y * y));
        float from = half * float(std::cos(angle)), to = half;
        if (!right) from = -from, to = -to;
        list->AddLine(ImVec2(center.x + from, center.y + y), ImVec2(center.x + to, center.y + y), kMoonColor, 1);
    }
}

void draw_sun(ImDrawList* list, ImVec2 center, float radius) {
    for (int i = 6; i > 0; --i) list->AddCircleFilled(center, radius * (1 + i * 0.3f), IM_COL32(232, 200, 134, 11), 48);
    list->AddCircleFilled(center, radius, IM_COL32(244, 220, 166, 255), 48);
}

// Dokunulan yere hemen konur; vakitleri hesaplanınca gelir.
void draw_pin(ImDrawList* list, const MapView& map, bool with_name) {
    const Spot& s = wanted.spot;
    ImVec2 p = map.screen(s.location.latitude, s.location.longitude);
    list->AddCircle(p, 7.5f, IM_COL32(11, 14, 20, 190), 32, 5);
    list->AddCircle(p, 7.5f, kText, 32, 1.6f);
    list->AddCircleFilled(p, 2.8f, kText, 16);
    if (!with_name) return;
    // Sağda yer yoksa ad noktanın soluna yazılır.
    const float width = text_width(fonts.body, s.name) + 20;
    const bool left = p.x + width > layout.display.x && p.x - width > 0;
    map_text(list, fonts.body, ImVec2(p.x + (left ? -16 : 16), p.y - 11), kText, s.name, left ? 1 : 0);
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
bool tooltip_open = false;  // bu karede
void tooltip(const char* title, const std::vector<Row>& rows) {
    tooltip_open = true;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 12));
    ImGui::BeginTooltip();
    ImGui::PushFont(layout.display.x < 600 ? fonts.small : fonts.body);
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

// Bilgi kutuları saniyesi saniyesine doğrudur ama kutu açıkken her karede değil, saniyede bir hesaplanır.
struct Moment {
    double time = NAN;
    Location location;
    SunPosition sun;
    MoonPosition moon;
    double sun_distance = 0;  // km
};
const Moment& moment() {
    static Moment m;
    const Location& l = spot.location;
    if (m.time != selected_time || m.location.latitude != l.latitude || m.location.longitude != l.longitude || m.location.elevation != l.elevation) {
        m = {selected_time, l, sun_position(selected_time, l, atmosphere(l)), moon_position(selected_time, l, atmosphere(l)),
             sun_ephemeris(selected_time).distance_au * 149597870.7};
    }
    return m;
}

void sun_tooltip() {
    const SunPosition& sun = moment().sun;
    tooltip("Güneş", {{"Yükseklik", format("%.2f°", sun.apparent_altitude)},
                      {"Yön", format("%.2f°", sun.azimuth)},
                      {"Doğuş", event_text(day.sun.sunrise)},
                      {"Tepe", clock_text(day.sun.transit)},
                      {"Batış", event_text(day.sun.sunset)},
                      {"Uzaklık", format("%.0f km", moment().sun_distance)}});
}

void moon_tooltip() {
    const MoonPosition& moon = moment().moon;
    std::vector<Row> rows = {{"Aydınlık", format("%%%.1f", now.phase.illuminated * 100)},
                             {"Yaş", format("%.1f gün", (selected_time - now.phases.last_new_moon) / kDay)},
                             {"Yükseklik", format("%.2f°", moon.apparent_altitude)},
                             {"Yön", format("%.2f°", moon.azimuth)},
                             {"Doğuş", event_text(day.moon.rises)},
                             {"Tepe", event_text(day.moon.transit)},
                             {"Batış", event_text(day.moon.sets)},
                             {"Uzaklık", format("%.0f km", moon.distance_km)}};
    const char* const names[] = {"Yeni ay", "İlk dördün", "Dolunay", "Son dördün"};
    int order[] = {0, 1, 2, 3};
    std::sort(order, order + 4, [](int a, int b) { return now.phases.next[a] < now.phases.next[b]; });
    for (int i : order) rows.push_back({names[i], date_text(now.phases.next[i])});
    tooltip(kPhases[int(phase_name(now.phase))], rows);
}

void draw_sky(ImDrawList* list, MapView& map) {
    if (show_periods && map.draw_periods(list, selected_time, method)) {  // renkler okunsun; Ay, yollar ve saatler çekilir
        const ImVec2 sun = map.screen(now.subsolar.latitude, now.subsolar.longitude);
        draw_pin(list, map, true);
        draw_sun(list, sun, 11 * std::clamp(layout.display.x / 900, 0.65f, 1.0f));
        if (map.hovered() && near_mouse(sun, 22)) sun_tooltip();
        return;
    }
    map.draw_night(list, now.subsolar);
    map.draw_path(list, now.sun_path, kSunColor);
    map.draw_path(list, now.moon_path, kMoonColor);
    ImVec2 sun = map.screen(now.subsolar.latitude, now.subsolar.longitude);
    ImVec2 moon = map.screen(now.sublunar.latitude, now.sublunar.longitude);
    const float size = std::clamp(layout.display.x / 900, 0.65f, 1.0f);  // küçük haritada küçük cisimler
    const bool sparse = layout.display.x < 520;  // saatler üst üste binmesin
    const ImVec2 pin = map.screen(wanted.spot.location.latitude, wanted.spot.location.longitude);
    const float pin_width = text_width(fonts.body, wanted.spot.name) + 38;
    auto marks = [&](Location Mark::*point, ImVec2 body, ImU32 color, float side) {
        for (const Mark& mark : now.marks) {
            if (sparse && std::llround((mark.time + day.offset) / kMarkStep) % 2) continue;
            ImVec2 p = map.screen((mark.*point).latitude, (mark.*point).longitude);
            if (std::hypot(p.x - body.x, p.y - body.y) < 40 * size) continue;  // cismin altında kalır
            list->AddCircleFilled(p, 2.2f, color, 16);
            // Seçili yerin adıyla çakışan saat yazılmaz, noktası kalır.
            const float gap = p.x - pin.x, down = p.y + side + 8 - pin.y;
            if (std::fabs(down) < 18 && gap > -34 && gap < pin_width) continue;
            map_text(list, fonts.small, ImVec2(p.x, p.y + side), (color & 0x00FFFFFF) | 190u << IM_COL32_A_SHIFT, clock_text(mark.time), 0.5f);
        }
    };
    // Yollar yakınsa yazılar karşılıklı taraflara; üstteki tarihe ve alttaki panele binecekse öbür tarafa
    const float ceiling = layout.shape == Layout::Shape::Short ? 96 : layout.header;
    auto side = [&](float y, bool above, float height) { return above ? y - height > ceiling : y + height > layout.panel; };
    const bool sun_above = now.subsolar.latitude >= now.sublunar.latitude;
    marks(&Mark::sun, sun, kSunColor, side(sun.y, sun_above, 24) ? -24.0f : 6.0f);
    const bool moon_marks = side(moon.y, !sun_above, 24), covered = (moon.x < 270 || (!layout.wide() && moon.x > layout.display.x - 130)) && moon.y + 110 > layout.panel,  // alttaki düğmeler
               phase_above = side(moon.y, !sun_above, 60) || (covered && moon.y - 60 > ceiling);
    marks(&Mark::moon, moon, kMoonColor, moon_marks ? -24.0f : 6.0f);
    draw_pin(list, map, true);
    draw_sun(list, sun, 11 * size);
    draw_moon(list, moon, 13 * size);
    if (map.hovered() && near_mouse(moon, 22)) moon_tooltip();
    else if (map.hovered() && near_mouse(sun, 22)) sun_tooltip();
    if (layout.cards > 0) return;  // evre kartta yazılı
    const float below = phase_above ? -58.0f : 20.0f;
    const char* phase = kPhases[int(phase_name(now.phase))];
    const std::string bright = format("%%%.0f aydınlık", now.phase.illuminated * 100);
    float half = std::max(text_width(fonts.body, phase), text_width(fonts.small, bright)) / 2 + 8;
    float x = std::clamp(moon.x, half, std::max(half, ImGui::GetIO().DisplaySize.x - half));  // kenarda kesilmesin
    map_text(list, fonts.body, ImVec2(x, moon.y + below), kText, phase, 0.5f);
    map_text(list, fonts.small, ImVec2(x, moon.y + below + 20), kDim, bright, 0.5f);
}

constexpr ImGuiWindowFlags kPlain = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;

void begin_panel(const char* name, ImVec2 position, ImVec2 size, ImGuiWindowFlags extra = ImGuiWindowFlags_NoBackground) {
    ImGui::SetNextWindowPos(position);
    // ImGui boyutu tam sayıya indirir; ekran kesirli dp ise kenarda bir iki piksel açık kalmasın.
    ImGui::SetNextWindowSize(ImVec2(std::ceil(size.x), std::ceil(size.y)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin(name, nullptr, kPlain | extra);
    ImGui::PopStyleVar(2);
}

// Dokunulan yer artık başka bir şeyin üstünde; onun bilgisi kendiliğinden açılmasın.
void forget_touch() {
    if (touching()) ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
}

bool calendar_open = false, settings_open = false, close_popup = false;

// Takvim: ayın günleri. Bir güne basılınca saat korunarak o güne gidilir.
void show_calendar() {
    static int year = 1900, month = 1;
    if (ImGui::IsWindowAppearing()) year = day.date.year, month = day.date.month;
    ImGui::PushFont(fonts.body);
    auto turn = [&](int months) {
        int index = std::clamp(year * 12 + month - 1 + months, 1900 * 12, 2101 * 12 - 1);
        year = index / 12, month = index % 12 + 1;
    };
    // Dar ekrana sığar; telefonda satırlar parmağa göre yüksektir.
    const float cell = std::min(40.0f, (layout.display.x - 100) / 7), row = layout.tall() ? 38 : 28;
    ImGui::PushStyleColor(ImGuiCol_Button, 0);
    ImGui::PushStyleColor(ImGuiCol_Text, ImU32(kDim));
    if (ImGui::Button("«", ImVec2(cell, 0))) turn(-12);
    ImGui::SameLine();
    if (ImGui::Button("‹", ImVec2(cell, 0))) turn(-1);
    ImGui::SameLine();
    std::string title = format("%s %d", kMonths[month - 1], year);
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(title.c_str()).x) / 2);
    ImGui::TextColored(ImColor(kText), "%s", title.c_str());
    ImGui::SameLine(ImGui::GetWindowWidth() - 2 * cell - ImGui::GetStyle().WindowPadding.x - ImGui::GetStyle().ItemSpacing.x);
    if (ImGui::Button("›", ImVec2(cell, 0))) turn(1);
    ImGui::SameLine();
    if (ImGui::Button("»", ImVec2(cell, 0))) turn(12);
    ImGui::PopStyleColor(2);
    ImGui::Spacing();
    double first = unix_time({year, month, 1});
    const int weekday = weekday_of({year, month, 1});
    int days = int((unix_time(month == 12 ? Date{year + 1, 1, 1} : Date{year, month + 1, 1}) - first) / kDay);
    if (ImGui::BeginTable("gunler", 7)) {
        ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.5f, 0.5f));
        for (const char* name : {"Pt", "Sa", "Ça", "Pe", "Cu", "Ct", "Pz"}) {
            ImGui::TableNextColumn();
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (cell - ImGui::CalcTextSize(name).x) / 2);
            ImGui::TextColored(ImColor(kFaint), "%s", name);
        }
        for (int i = 0; i < weekday; ++i) ImGui::TableNextColumn();
        for (int d = 1; d <= days; ++d) {
            ImGui::TableNextColumn();
            bool selected = d == day.date.day && month == day.date.month && year == day.date.year;
            if (ImGui::Selectable(format("%d", d).c_str(), selected, 0, ImVec2(cell, row))) {
                move_days(int((first - unix_time(local_time(wanted.time, wanted.zone).date)) / kDay) + d - 1);
                forget_touch();
            }
        }
        ImGui::PopStyleVar();
        ImGui::EndTable();
    }
    ImGui::PopFont();
}

// Üstte hicri tarih, miladi tarih ve gün. Gün ile hicri tarih akşam vaktinde, miladi tarih gece yarısı değişir.
void show_header() {
    const bool corner = layout.shape == Layout::Shape::Short;  // solda; ortada Avrupa görünsün
    const HijriDate& religious = now.religious.hijri;
    const std::string hijri = format("%d %s %d", religious.day, kHijriMonths[religious.month - 1], religious.year);
    const std::string date = format("%d %s %d", day.date.day, kMonths[day.date.month - 1], day.date.year);
    ImFont* const large = corner ? fonts.large : layout.header >= 122 ? fonts.huge : fonts.title;
    ImFont* const font = corner ? fitting({fonts.large, fonts.body}, hijri, layout.display.x * 0.45f)
                                : fitting({large, fonts.title, fonts.large, fonts.body}, hijri, layout.display.x - 24);
    const float hijri_width = text_width(font, hijri), date_width = text_width(fonts.body, date);
    const float panel = std::max(hijri_width + 2 * kMargin, date_width + 120);
    const float x = corner ? 0 : (layout.display.x - panel) / 2;
    const float top = large == fonts.huge ? 12 : 8, date_top = top + large->FontSize + 7;
    const float day_top = date_top + fonts.body->FontSize + 6, height = day_top + fonts.body->FontSize + 8;
    // Yazılar haritaya kutuyla değil, yukarıdan inen karartıyla oturur.
    begin_panel("tarih", ImVec2(x, 0), ImVec2(panel, height));
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float middle = corner ? kMargin + 6 + hijri_width / 2 : x + panel / 2;
    const float date_middle = corner ? kMargin + 6 + 22 + date_width / 2 : middle;
    text(list, font, ImVec2(middle, top + (large->FontSize - font->FontSize) / 2), kText, hijri, 0.5f);

    text(list, fonts.body, ImVec2(date_middle, day_top), kAccent, kDays[now.religious.weekday], 0.5f);

    ImGui::SetCursorPos(ImVec2(0, top));
    ImGui::InvisibleButton("hicri", ImVec2(panel, date_top - 10 - top));
    if (ImGui::IsItemHovered()) {
        tooltip(kHijriMonths[religious.month - 1], {{"İçtima", date_text(now.religious.month.conjunction)},
                                                    {"Hilalin ilk görünüşü", date_text(now.religious.month.first_visibility)}});
    }
    const float hit = fonts.body->FontSize + 20, arrow = date_width / 2 + (corner ? 16 : 28);
    bool hovered;
    if (tap_area("miladi", ImVec2(date_middle - date_width / 2 - 4, date_top - 10), ImVec2(date_width + 8, hit), hovered)) ImGui::OpenPopup("takvim");
    text(list, fonts.body, ImVec2(date_middle, date_top), hovered ? kAccent : kDim, date, 0.5f);
    for (int side : {-1, 1}) {
        const float left = side < 0 ? date_middle - arrow - 32 : date_middle + arrow - 12;
        if (tap_area(side < 0 ? "onceki" : "sonraki", ImVec2(left, date_top - 10), ImVec2(44, hit), hovered)) move_days(side);
        chevron(list, ImVec2(date_middle + side * arrow, date_top + fonts.body->FontSize / 2 + 1), float(side), 0, hovered ? kAccent : kFaint);
    }
    ImGui::SetNextWindowPos(corner ? ImVec2(8, height + 4) : ImVec2(middle, height + 4), 0, ImVec2(corner ? 0 : 0.5f, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 14));
    calendar_open = ImGui::BeginPopup("takvim");
    if (calendar_open) {
        show_calendar();
        if (close_popup) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    ImGui::End();
}

// Üstteki yazıların arkasındaki karartı; haritanın çizim listesine
void draw_shade(ImDrawList* list) {
    const float solid = layout.shape == Layout::Shape::Short ? 50 : layout.header * 0.7f;
    const float end = layout.shape == Layout::Shape::Short ? 112 : layout.header + 22, w = layout.display.x;
    const ImU32 dark = (kInk & 0x00FFFFFF) | 226u << IM_COL32_A_SHIFT, clear = kInk & 0x00FFFFFF;
    list->AddRectFilled(ImVec2(0, 0), ImVec2(w, solid), dark);
    list->AddRectFilledMultiColor(ImVec2(0, solid), ImVec2(w, end), dark, dark, clear, clear);
}

// Günün 24 saati; renk göğün o saatteki hâli. Sürüklenince zaman değişir.
void show_timeline(ImDrawList* list, ImVec2 corner, float width) {
    const float height = 6;
    std::vector<std::pair<float, ImU32>> stops;
    const ImU32 night = IM_COL32(35, 42, 56, 255), glow = IM_COL32(172, 124, 88, 255), light = IM_COL32(124, 146, 166, 255);
    auto add = [&](const SunEvent& event, double shift, ImU32 color) {
        if (event.status == EventStatus::Occurs) {
            float previous = stops.empty() ? 0 : stops.back().first;
            stops.push_back({std::clamp(float((event.time + shift - day.start) / kDay), previous, 1.0f), color});
        }
    };
    stops.push_back({0, day.starts_light ? light : night});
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
    if (day.diyanet) {
        // Vakitler görünümünde çubuk haritanın renklerini alır; öbür zaman yalnız kerahatler kırmızıdır.
        const PrayerTimes& t = *day.diyanet;
        // Yazın kuzeyde yatsı gece yarısını aşar; o zaman günün başı hâlâ akşamdır.
        const double starts[] = {day.start, std::max(day.start, t.yatsi - kDay), t.imsak, t.gunes, t.israk, t.istiva, t.ogle, t.ikindi, t.isfirar, t.aksam, t.yatsi, day.start + kDay};
        auto position = [&](double time) { return corner.x + width * float(std::clamp((time - day.start) / kDay, 0.0, 1.0)); };
        for (std::size_t i = 0; i + 1 < std::size(starts); ++i) {
            const Period period = period_at(t, starts[i]);
            const bool kerahat = period == Period::GunesKerahati || period == Period::OgleKerahati || period == Period::IkindiKerahati;
            const float from = position(starts[i]), to = position(starts[i + 1]);
            if (from < to && (kerahat || coloring())) {
                list->AddRectFilled(ImVec2(from, corner.y), ImVec2(to, corner.y + height), coloring() ? MapView::period_color(period) : kKerahat);
            }
        }
        if (coloring()) list->AddRect(corner, ImVec2(corner.x + width, corner.y + height), kLine);  // siyah yatsı da seçilsin
        for (const auto& prayer : kPrayers) {
            float x = float(((*day.diyanet).*prayer.time - day.start) / kDay);
            if (x >= 0 && x <= 1) {  // vakitler çubuğu böler
                const float cut = std::round(corner.x + x * width);
                list->AddRectFilled(ImVec2(cut - 1, corner.y), ImVec2(cut + 1, corner.y + height), kInk);
            }
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(corner.x, corner.y - 14));
    ImGui::InvisibleButton("zaman", ImVec2(width, height + 28));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (ImGui::IsItemActive()) {
        double fraction = std::clamp((ImGui::GetIO().MousePos.x - corner.x) / width, 0.0f, 1.0f);
        wanted.time = day.start + std::min(std::floor(fraction * 1440) * 60, kDay - 60);
        live = false;
    }
    float x = corner.x + float((selected_time - day.start) / kDay) * width;
    list->AddCircleFilled(ImVec2(x, corner.y + height / 2), 10, kInk, 32);
    list->AddCircleFilled(ImVec2(x, corner.y + height / 2), 6.5f, live ? kAccent : kText, 32);

    std::string clock = clock_text(selected_time, live);
    float center = std::clamp(x, corner.x + 44, corner.x + width - 44);
    text(list, fonts.body, ImVec2(center, corner.y - 32), kText, clock, 0.5f);
    if (!live) {  // yalnız başka bir ana bakılırken
        float left = center > corner.x + width - 130 ? center - 110 : center + 34;
        bool hovered;
        if (tap_area("simdi", ImVec2(left, corner.y - 42), ImVec2(76, 28), hovered)) live = true;
        text(list, fonts.body, ImVec2(left + 38, corner.y - 32), hovered ? kText : kAccent, "Şimdi", 0.5f);
    }
}

void show_prayers(ImDrawList* list, ImVec2 corner, float width) {
    if (!day.diyanet) {
        const char* const message = "Diyanet kuralı bu enlemde bugün için vakit tanımlamıyor.";
        const float line = std::min(width - 24, text_width(fonts.body, message) + 1);
        list->AddText(fonts.body, fonts.body->FontSize, ImVec2(corner.x + (width - line) / 2, corner.y + 18), kDim,
                      message, nullptr, line);
        return;
    }
    const PrayerTimes& times = *day.diyanet;
    // Yatsıdan sonraki imsak yarınındır, ama bugünün sütununda gösterilir.
    const Turn turn = turn_at(times, day.yesterday, day.tomorrow, selected_time);
    const int current = turn.current, next = turn.next;
    const double current_time = turn.current_time, next_time = turn.next_time;
    // Kerahatte kalan süre; öğle ve ikindi kerahati yaklaşınca da ona kalan. Sabahınki güneşle başlar, ayrıca haber verilmez.
    std::string kerahat;
    bool in_kerahat = false;
    const std::array<Kerahat, 3> kerahats = kerahats_of(times);
    for (const Kerahat& k : kerahats) {
        if (k.to <= k.from) continue;  // kutup yazında güneş hep yüksektir
        if (selected_time >= k.from && selected_time < k.to) in_kerahat = true, kerahat = "Kerahat " + duration_text(k.to - selected_time);
        else if (k.from != times.gunes && selected_time < k.from && k.from - selected_time <= kKerahatWarning) kerahat = "kerahate " + duration_text(k.from - selected_time);
    }
    if (text_width(fonts.small, kerahat) > width / layout.columns - 8) kerahat.erase(0, kerahat.find(' ') + 1);  // dar hücrede yalnız süre
    // Vaktin çubuğu: başından bir sonraki vakte kadar. Kerahatin yeri baştan soluk kırmızıdır, çubuk oraya
    // gelince parlak kırmızı dolar. Vakitler görünümünde çubuk haritadaki rengi alır, onun anahtarı olur.
    auto bar = [&](int i, ImVec2 low, float length) {
        const bool is_current = i == current;
        const double start = is_current ? current_time : times.*kPrayers[i].time;
        const double end = is_current ? next_time : i < 5 ? times.*kPrayers[i + 1].time : day.tomorrow ? day.tomorrow->imsak : NAN;
        if (!(end > start)) return;
        const bool past = selected_time >= end;
        const float height = 4;
        low = ImVec2(std::round(low.x), std::round(low.y));
        auto part = [&](double time) { return float(std::clamp((time - start) / (end - start), 0.0, 1.0)); };
        auto segment = [&](float from, float to, ImU32 color) {
            if (to > from) list->AddRectFilled(ImVec2(low.x + from, low.y), ImVec2(low.x + to, low.y + height), color);
        };
        auto faint = [](ImU32 color, int alpha) { return (color & 0x00FFFFFF) | ImU32(alpha) << IM_COL32_A_SHIFT; };
        const Period periods[] = {Period::Sabah, Period::Kusluk, Period::Ogle, Period::Ikindi, Period::Aksam, Period::Yatsi};
        // Yatsının siyahı zeminde kaybolur; dolan kısmı gridir, çubuğu çerçevelidir.
        const bool night = coloring() && i == 5;
        const ImU32 color = night ? IM_COL32(110, 118, 136, 255) : coloring() ? MapView::period_color(periods[i]) : kAccent;
        segment(0, length, faint(color, !coloring() ? 60 : night ? 26 : 96));
        segment(0, length * part(selected_time), past ? faint(color, coloring() ? 190 : 140) : color);
        if (night) list->AddRect(low, ImVec2(low.x + length, low.y + height), IM_COL32(255, 255, 255, 60));
        for (const auto& k : kerahats) {
            if (k.from < start || k.to > end || k.to <= k.from) continue;
            // Öğleden önceki on dakika uzun kuşlukta birkaç piksele iner; seçilecek kadar geniş tutulur.
            const float wide = std::max(length * (part(k.to) - part(k.from)), 5.0f);
            const float from = k.from > start ? length * part(k.to) - wide : 0;
            const float done = float(std::clamp((selected_time - k.from) / (k.to - k.from), 0.0, 1.0));
            segment(from, from + wide, kInk);
            segment(from, from + wide, faint(kKerahatBar, 96));
            segment(from, from + wide * done, past ? faint(kKerahatBar, 160) : kKerahatBar);
        }
    };
    const SunEvent noon{EventStatus::Occurs, day.solar.ogle};
    const SunEvent* solar[] = {&day.solar.imsak, &day.solar.gunes, &noon, &day.solar.ikindi, &day.solar.aksam, &day.solar.yatsi};
    const float column = width / layout.columns, gap = layout.wide() ? 4 : 3;
    const bool rows_only = layout.columns == 1;  // liste: ad solda, saat sağda
    for (int i = 0; i < 6; ++i) {
        const int x_index = i % layout.columns, y_index = i / layout.columns;
        // Tek sırada hücreler şeride tam oturur; alt alta dizilince aralarında boşluk kalır.
        const float space = layout.columns == 6 ? 0 : rows_only ? 2 : 6;
        ImVec2 low(corner.x + x_index * column + gap, corner.y + y_index * layout.cell);
        ImVec2 high(corner.x + (x_index + 1) * column - gap, low.y + layout.cell - space);
        bool is_current = i == current, is_next = i == next % 6;
        ImGui::SetCursorScreenPos(low);
        ImGui::InvisibleButton(kPrayers[i].name, ImVec2(high.x - low.x, high.y - low.y));
        bool hovered = ImGui::IsItemHovered();
        if (is_current || hovered) list->AddRectFilled(low, high, !is_current ? kHover : in_kerahat ? kKerahatCell : kCurrent, 8);
        float x = (low.x + high.x) / 2;
        double time = times.*kPrayers[i].time;
        const ImU32 name_color = !is_current ? kDim : in_kerahat ? kKerahat : kAccent;
        const ImU32 time_color = !is_current && !is_next && time <= selected_time ? kDim : kText;  // geçenler sönük
        std::string status = is_current ? kerahat : "";
        const ImU32 status_color = is_current ? kKerahat : kAccent;
        if (is_next && std::isfinite(next_time)) {
            status = duration_text(next_time - selected_time);
            if (text_width(fonts.small, status + " kaldı") < high.x - low.x) status += " kaldı";
        }
        if (rows_only) {
            const float y = (low.y + high.y) / 2 - 3;  // altında çubuk var
            text(list, fonts.body, ImVec2(low.x + 14, y - fonts.body->FontSize / 2), name_color, kPrayers[i].name);
            text(list, fonts.small, ImVec2(x, y - fonts.small->FontSize / 2), status_color, status, 0.5f);
            bar(i, ImVec2(low.x + 14, high.y - 5), high.x - low.x - 28);
            text(list, fonts.large, ImVec2(high.x - 14, y - fonts.large->FontSize / 2), time_color, clock_text(time), 1);
        } else {
            // Ad, saat, çubuk ve kalan süre 78 birime göre aralıklıdır; basık şeritte sıkışır, uzun hücrede ortalanır.
            const float height = high.y - low.y, tight = std::min(1.0f, height / 78), y = low.y + std::max(0.0f, (height - 78) / 2);
            ImFont* font = fitting({fonts.large, fonts.body}, clock_text(time), high.x - low.x);
            text(list, fonts.small, ImVec2(x, y + 2 * tight), name_color, kPrayers[i].name, 0.5f);
            text(list, font, ImVec2(x, y + 19 * tight + (fonts.large->FontSize - font->FontSize) / 2), time_color, clock_text(time), 0.5f);
            const float length = std::min(high.x - low.x - 16, 150.0f);
            bar(i, ImVec2(x - length / 2, y + 51 * tight), length);
            text(list, fonts.small, ImVec2(x, y + 59 * tight), status_color, status, 0.5f);
        }
        if (hovered) {
            const bool chosen = i == 3 ? method.asr != Asr::Evvel  // Diyanet takvimindeki saat değil
                                       : (i == 0 || i == 5) && times.estimated && method.high_latitude != HighLatitude::Diyanet;
            std::vector<Row> rows = {{chosen ? "Vakit" : "Diyanet", clock_text(time)}};
            if (solar[i]->status == EventStatus::Occurs) {
                int seconds = int(std::lround(time - solar[i]->time));
                rows.push_back({"Gökte", clock_text(solar[i]->time, true)});
                rows.push_back({"Fark", format("%c%d:%02d", seconds < 0 ? '-' : '+', std::abs(seconds) / 60, std::abs(seconds) % 60)});
            } else {
                rows.push_back({"Gökte", "bugün oluşmuyor"});
            }
            if (i >= 1 && i <= 3 && kerahats[i - 1].from < kerahats[i - 1].to) rows.push_back({"Kerahat", clock_text(kerahats[i - 1].from) + " – " + clock_text(kerahats[i - 1].to)});
            if (times.estimated && (i == 0 || i == 5)) rows.push_back({"", method.high_latitude == HighLatitude::Diyanet ? "takdir ile bulundu" : "yüksek enlem yöntemiyle"});
            // Öbür vakitleri örtmesin diye şeridin üstünde; dar ekranda kenardan taşmaz.
            const float half = std::min(140.0f, layout.display.x / 2);
            ImGui::SetNextWindowPos(ImVec2(std::clamp(x, half, layout.display.x - half), layout.tall() ? low.y - 6 : corner.y - 72),
                                    0, ImVec2(0.5f, 1));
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

std::string elevation_text() { return format("%s%.0f m", spot.exact_elevation ? "" : "≈", spot.location.elevation); }

void toggle_mode(MapView& map) {
    forget_touch();
    if (mode == Mode::Sky) {
        mode = Mode::Select;
        map.fly_to(wanted.spot.location.latitude, wanted.spot.location.longitude, 28);
    } else {
        mode = Mode::Sky;
        map.show_world();
    }
}

// Seçili yer. Basılınca yer seçimi açılır, yeniden basılınca kapanır. `align` 1 ise sağa yaslı.
void show_place(ImDrawList* list, MapView& map, ImVec2 low, ImVec2 size, float align = 0) {
    bool hovered;
    if (tap_area("yer", low, size, hovered)) toggle_mode(map);
    if (hovered) list->AddRectFilled(low, ImVec2(low.x + size.x, low.y + size.y), kHover, 8);
    const float pad = 10, arrow = 24, room = size.x - 2 * pad;
    const bool small = size.y < 80;
    ImFont* const font = small ? fonts.body : fonts.large;
    const std::string name = fit(font, name_text(spot), room - arrow), more = offset_text() + "  ·  Rakım " + elevation_text();
    const std::string all = more + "  ·  " + coordinate_text();
    // Yer seçilirken koordinat, öbür zaman saat farkı ve rakım öne çıkar; sığarsa hepsi yazılır.
    const std::string last = text_width(fonts.small, all) <= room ? all : mode == Mode::Select ? coordinate_text() : more;
    ImFont* const detail = small ? fonts.small : fitting({fonts.body, fonts.small}, spot.detail, room);
    const float height = font->FontSize + 5 + detail->FontSize + 5 + fonts.small->FontSize;
    const float x = align > 0 ? low.x + size.x - pad : low.x + pad;
    float y = low.y + (size.y - height) / 2;
    text(list, font, ImVec2(align > 0 ? x - arrow : x, y), hovered ? kAccent : kText, name, align);
    chevron(list, ImVec2(align > 0 ? x - 7 : x + text_width(font, name) + 15, y + font->FontSize / 2 + 2), 0, mode == Mode::Sky ? 1 : -1,
            hovered ? kAccent : kDim);
    y += font->FontSize + 5;
    text(list, detail, ImVec2(x, y), kDim, fit(detail, spot.detail, room), align);
    y += detail->FontSize + 5;
    text(list, fonts.small, ImVec2(x, y), kFaint, fit(fonts.small, last, room), align);
}

// Yatay telefonda sağ üst köşe
void show_place_corner(MapView& map) {
    const bool sky = mode == Mode::Sky;
    const float limit = layout.display.x * 0.4f - 20;
    const float wanted = std::max({text_width(fonts.body, name_text(spot)) + 24, text_width(fonts.small, spot.detail),
                                   text_width(fonts.small, coordinate_text()), text_width(fonts.small, offset_text() + "  ·  Rakım " + elevation_text())});
    const ImVec2 size(std::min(limit, wanted + 21), 74);
    const ImVec2 low(layout.display.x - size.x - (sky ? 6 : kMargin), sky ? 4 : kMargin);
    begin_panel("yer", low, size);
    ImDrawList* list = ImGui::GetWindowDrawList();
    if (!sky) list->AddRectFilled(low, ImVec2(low.x + size.x, low.y + size.y), kSurface, 10);  // yer adları karışmasın
    show_place(list, map, low, size, 1);
    ImGui::End();
}

// Dikey ekranda haritadaki cisimlerin ayrıntısı
void show_cards(ImDrawList* list, ImVec2 corner, float width) {
    const float card = width / 2;
    hairline(list, ImVec2(corner.x, corner.y), ImVec2(corner.x + width, corner.y));
    hairline(list, ImVec2(corner.x + card, corner.y + 14), ImVec2(corner.x + card, corner.y + layout.cards - 6));
    for (int i = 0; i < 2; ++i) {
        const ImVec2 low(corner.x + i * card + 2, corner.y + 4), high(low.x + card - 4, corner.y + layout.cards);
        ImGui::SetCursorScreenPos(low);
        ImGui::InvisibleButton(i ? "ay" : "gunes", ImVec2(high.x - low.x, high.y - low.y));
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) list->AddRectFilled(low, high, kHover, 8);
        const float left = low.x + 12, right = high.x - 12, y = low.y + 9;
        const ImVec2 icon(left + 9, y + 10);
        if (i) draw_moon(list, icon, 8.5f);
        else draw_sun(list, icon, 6.5f);
        text(list, fonts.body, ImVec2(left + 28, y), kText, i ? "Ay" : "Güneş");
        text(list, fonts.body, ImVec2(right, y), kText,
             i ? format("%%%.0f", now.phase.illuminated * 100) : format("%.0f°", now.sun.apparent_altitude), 1);
        const std::pair<const char*, std::string> rows[] = {
            {i ? kPhases[int(phase_name(now.phase))] : "Tepe", i ? "" : clock_text(day.sun.transit)},
            {"Doğuş", i ? event_text(day.moon.rises) : event_text(day.sun.sunrise)},
            {"Batış", i ? event_text(day.moon.sets) : event_text(day.sun.sunset)}};
        for (int row = 0; row < 3; ++row) {
            text(list, fonts.small, ImVec2(left, y + 29 + row * 21), kDim, rows[row].first);
            text(list, fonts.small, ImVec2(right, y + 29 + row * 21), kText, rows[row].second, 1);
        }
        if (hovered) i ? moon_tooltip() : sun_tooltip();
    }
}

// Haritanın üstünde duran düğmenin zemini
void draw_button(ImDrawList* list, ImVec2 low, ImVec2 high, bool on) {
    list->AddRectFilled(low, high, (kSurface & 0x00FFFFFF) | 245u << IM_COL32_A_SHIFT, 10);
    list->AddRect(low, high, on ? kAccent : kLine, 10);
}

// Hesap ayarları: ikindinin başı ve yüksek enlemlerde imsak ile yatsının yöntemi.
void show_settings() {
    struct Option {
        const char *name, *detail;
    };
    const Option asr[] = {{"Erken (Şafii, Maliki, Hanbeli)", "Gölge bir boy uzayınca; Diyanet"},
                          {"Sonraki (Hanefi)", "Gölge iki boy uzayınca"}};
    const Option high[] = {{"Diyanet'in takdiri", "Diyanet takvimiyle aynı"},
                           {"Gece yarısı", "Yatsı ve imsak gece yarısını aşmaz"},
                           {"Gecenin yedide biri", "Yatsı ilk, imsak son yedide birde"},
                           {"Açı tabanlı", "Gecenin güneş açısı ÷ 60 kadarı"}};
    const bool beside = layout.shape == Layout::Shape::Short;  // alçak ekranda iki sütun
    const float width = std::min(326.0f, (layout.display.x - 2 * kMargin - 28 - (beside ? 20 : 0)) / (beside ? 2 : 1)), row = 46;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList* list = ImGui::GetWindowDrawList();
    // Seçilenin sırasını döner; `y` grubun altına iner.
    auto group = [&](float x, float& y, const char* title, const char* note, const Option* options, int count, int chosen) {
        text(list, fonts.small, ImVec2(x, y), kAccent, title);
        if (*note) text(list, fonts.small, ImVec2(x, y + 20), kFaint, fit(fonts.small, note, width));
        y += *note ? 46 : 26;
        for (int i = 0; i < count; ++i, y += row) {
            bool hovered;
            const ImVec2 low(x - 6, y);
            if (tap_area(options[i].name, low, ImVec2(width + 12, row - 2), hovered)) chosen = i, forget_touch();
            if (hovered) list->AddRectFilled(low, ImVec2(low.x + width + 12, low.y + row - 2), kHover, 8);
            const ImVec2 dot(x + 9, y + row / 2 - 1);
            list->AddCircle(dot, 7, i == chosen ? kAccent : kFaint, 24, 1.6f);
            if (i == chosen) list->AddCircleFilled(dot, 3.6f, kAccent, 16);
            text(list, fonts.body, ImVec2(x + 28, y + 1), i == chosen ? kText : kDim, fit(fonts.body, options[i].name, width - 28));
            text(list, fonts.small, ImVec2(x + 28, y + 23), kFaint, fit(fonts.small, options[i].detail, width - 28));
        }
        return chosen;
    };
    Method next;
    float y = origin.y, right = origin.y;
    next.asr = Asr(group(origin.x, y, "İkindi vakti", "", asr, 2, int(wanted.method.asr)));
    if (!beside) right = y + 12;
    next.high_latitude = HighLatitude(group(origin.x + (beside ? width + 20 : 0), right, "Yüksek enlemler", "44,4° enleminin ötesinde geçerlidir",
                                            high, 4, int(wanted.method.high_latitude)));
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(beside ? 2 * width + 20 : width, std::max(y, right) - origin.y));
    if (!(next == wanted.method)) choose_method(next);
}

// Ayar simgesi: üç kaydırma çubuğu
void draw_sliders(ImDrawList* list, ImVec2 middle, ImU32 color) {
    for (int i = 0; i < 3; ++i) {
        const float y = middle.y + (i - 1) * 7, knob = middle.x + (i == 1 ? 4 : -4);
        list->AddRectFilled(ImVec2(middle.x - 9, y - 0.75f), ImVec2(middle.x + 9, y + 0.75f), color);
        list->AddCircleFilled(ImVec2(knob, y), 2.8f, color, 12);
    }
}

// Ayar düğmesi. `label` varsa çerçevesiz satırdır, yoksa haritanın üstünde duran çerçeveli simge.
void settings_button(ImDrawList* list, ImVec2 low, ImVec2 size, const std::string& label = "") {
    const ImVec2 high(low.x + size.x, low.y + size.y);
    const float middle = (low.y + high.y) / 2;
    bool hovered;
    if (tap_area("hesap ayarlari", low, size, hovered)) ImGui::OpenPopup("ayarlar"), forget_touch();
    const bool lit = settings_open || hovered;
    if (label.empty()) {
        draw_button(list, low, high, settings_open);
        draw_sliders(list, ImVec2((low.x + high.x) / 2, middle), lit ? kAccent : kText);
    } else {
        if (hovered) list->AddRectFilled(low, high, kHover, 8);
        draw_sliders(list, ImVec2(low.x + 19, middle), lit ? kAccent : kDim);
        text(list, fonts.small, ImVec2(low.x + 37, middle - fonts.small->FontSize / 2), lit ? kAccent : kDim, label);
    }
    // Geniş ekranda panelin üstünde solda, küçük ekranda ortada.
    const bool wide = layout.wide();
    ImGui::SetNextWindowPos(wide ? ImVec2(kMargin, layout.panel - 8) : ImVec2(layout.display.x / 2, layout.display.y / 2), 0, wide ? ImVec2(0, 1) : ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 12));
    settings_open = ImGui::BeginPopup("ayarlar");
    if (settings_open) {
        show_settings();
        if (close_popup) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

// Geniş ekranda yerin altındaki satır; seçili yöntemi de yazar.
void show_method(ImDrawList* list, ImVec2 low) {
    const char* const high[] = {"Diyanet", "Gece yarısı", "Yedide bir", "Açı tabanlı"};
    const std::string label = std::string(high[int(method.high_latitude)]) + "  ·  " + (method.asr == Asr::Evvel ? "Erken ikindi" : "Hanefi ikindi");
    settings_button(list, low, ImVec2(text_width(fonts.small, label) + 47, 28), label);
}

// Küçük ekranda haritanın sağ alt köşesi
void show_settings_corner() {
    const ImVec2 size(34, 34), low(layout.display.x - kMargin - size.x, layout.panel - size.y - 10);
    begin_panel("ayar", low, size);
    settings_button(ImGui::GetWindowDrawList(), low, size);
    ImGui::End();
}

void show_strip(MapView& map) {
    const ImVec2 display = layout.display;
    const float top = layout.panel;
    begin_panel("vakitler", ImVec2(0, top), ImVec2(display.x, display.y - top));
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(ImVec2(0, top), display, kInk);
    hairline(list, ImVec2(0, top), ImVec2(display.x, top));

    if (layout.shape == Layout::Shape::Short) {
        show_timeline(list, ImVec2(kMargin + 4, top + 40), display.x - 2 * kMargin - 8);
        show_prayers(list, ImVec2(kMargin, top + 60), display.x - 2 * kMargin);
    } else if (layout.wide()) {
        show_place(list, map, ImVec2(14, top + 12), ImVec2(kPlaceWidth - 30, 86));
        show_method(list, ImVec2(14, top + 104));
        hairline(list, ImVec2(kPlaceWidth, top + 28), ImVec2(kPlaceWidth, display.y - 28));
        const float left = kPlaceWidth + 28, width = display.x - left - 28;
        show_timeline(list, ImVec2(left, top + 44), width);
        show_prayers(list, ImVec2(left, top + 68), width);
    } else {
        const float width = display.x - 2 * kMargin;
        show_place(list, map, ImVec2(kMargin - 6, top + 6), ImVec2(width + 12, kPlaceHeight - 14));
        float next = top + kPlaceHeight;
        if (mode == Mode::Sky) {
            show_timeline(list, ImVec2(kMargin + 4, next + 34), width - 8);
            next += kTimelineHeight;
        }
        show_prayers(list, ImVec2(kMargin, next), width);
        next += layout.cell * 6 / layout.columns;
        if (layout.cards > 0) show_cards(list, ImVec2(kMargin, next + 4), width);
    }
    ImGui::End();
}

// Ufuktan doğan güneş
void draw_sunrise(ImDrawList* list, ImVec2 center) {
    const float horizon = center.y + 4, pi = 3.14159265f;
    const ImU32 disc = MapView::period_color(Period::Ogle), ray = MapView::period_color(Period::Ikindi), line = IM_COL32(74, 112, 214, 255);
    list->PathArcTo(ImVec2(center.x, horizon), 5, pi, 2 * pi, 20);
    list->PathFillConvex(disc);
    for (float angle : {1.25f * pi, 1.5f * pi, 1.75f * pi}) {
        const ImVec2 way(std::cos(angle), std::sin(angle));
        list->AddLine(ImVec2(center.x + 7.2f * way.x, horizon + 7.2f * way.y), ImVec2(center.x + 10.2f * way.x, horizon + 10.2f * way.y), ray, 1.7f);
    }
    list->AddLine(ImVec2(center.x - 10, horizon + 2), ImVec2(center.x + 10, horizon + 2), line, 1.8f);
}

// Haritanın köşesindeki küçük düğme: gündüz ve gece yerine vakitlerin rengi
void show_periods_button() {
    const char* const label = "Vakitler görünümü";
    const ImVec2 size(text_width(fonts.small, label) + 52, 34), low(kMargin, layout.panel - size.y - 10);
    begin_panel("renkler", low, size);
    ImDrawList* list = ImGui::GetWindowDrawList();
    bool hovered;
    if (tap_area("vakit renkleri", low, size, hovered)) show_periods = !show_periods, forget_touch();
    draw_button(list, low, ImVec2(low.x + size.x, low.y + size.y), show_periods);
    draw_sunrise(list, ImVec2(low.x + 21, low.y + size.y / 2));
    text(list, fonts.small, ImVec2(low.x + 40, low.y + (size.y - fonts.small->FontSize) / 2), show_periods || hovered ? kAccent : kText, label);
    ImGui::End();
}

// Tekerleği olmayan ekranda yakınlaştırma
void show_zoom(MapView& map) {
    const float size = 46, x = layout.display.x - size - kMargin, y = layout.panel - 2 * size - 14;
    begin_panel("olcek", ImVec2(x, y), ImVec2(size, 2 * size));
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(ImVec2(x, y), ImVec2(x + size, y + 2 * size), kSurface, 10);
    hairline(list, ImVec2(x + 10, y + size), ImVec2(x + size - 10, y + size));
    for (int i = 0; i < 2; ++i) {
        const ImVec2 low(x, y + i * size), middle(low.x + size / 2, low.y + size / 2);
        bool hovered;
        if (tap_area(i ? "uzaklas" : "yakinlas", low, ImVec2(size, size), hovered)) map.zoom(i ? 0.5 : 2);
        const ImU32 color = hovered ? kAccent : kText;
        list->AddRectFilled(ImVec2(middle.x - 7, middle.y - 1), ImVec2(middle.x + 7, middle.y + 1), color);
        if (!i) list->AddRectFilled(ImVec2(middle.x - 1, middle.y - 7), ImVec2(middle.x + 1, middle.y + 7), color);
    }
    ImGui::End();
}

char query[96] = "";
std::string last_query;
std::vector<Place> found;
bool query_replaced = false;  // yazıyı ekran klavyesi değiştirdi

void show_search(const Places& places, const World& world, MapView& map) {
    const float margin = layout.wide() ? 18 : kMargin, width = layout.tall() ? layout.display.x - 2 * margin : layout.display.x * 0.56f - 2 * margin;
    const std::size_t limit = std::size_t(std::clamp((layout.panel - margin - 70) / 50, 1.0f, 7.0f));
    if (found.size() > limit) found.resize(limit);
    begin_panel("arama", ImVec2(margin, margin), ImVec2(std::min(430.0f, width), found.empty() ? 52 : 60 + found.size() * 50.0f));
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImVec2 low = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    list->AddRectFilled(low, ImVec2(low.x + size.x, low.y + size.y), kSurface, 10);
    list->AddRect(low, ImVec2(low.x + size.x, low.y + size.y), kLine, 10);
    list->AddCircle(ImVec2(low.x + 23, low.y + 24), 6, kDim, 24, 1.6f);  // büyüteç
    list->AddLine(ImVec2(low.x + 27.5f, low.y + 28.5f), ImVec2(low.x + 32, low.y + 33), kDim, 1.6f);
    bool hovered;
    const bool close = tap_area("kapat", ImVec2(low.x + size.x - 48, low.y), ImVec2(48, 50), hovered);
    const ImVec2 cross(low.x + size.x - 24, low.y + 25);
    for (int side : {-1, 1}) list->AddLine(ImVec2(cross.x - 5.5f, cross.y - 5.5f * side), ImVec2(cross.x + 5.5f, cross.y + 5.5f * side), hovered ? kAccent : kDim, 1.6f);
    if (found.size() > 0) hairline(list, ImVec2(low.x + 14, low.y + 51), ImVec2(low.x + size.x - 14, low.y + 51));
    ImGui::PushFont(fonts.body);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, 15));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
    ImGui::SetCursorPos(ImVec2(40, 0));
    ImGui::SetNextItemWidth(size.x - 92);
    static Mode last_mode = Mode::Sky;
    if (last_mode != mode) {
        query[0] = 0;
        if (layout.wide()) ImGui::SetKeyboardFocusHere();  // telefonda klavye haritayı kapatmasın
    }
    last_mode = mode;
    if (query_replaced) {  // kutu etkinken kendi kopyasını tutar
        if (ImGuiInputTextState* state = ImGui::GetInputTextState(ImGui::GetID("##ara"))) state->ReloadUserBufAndMoveToEnd();
        query_replaced = false;
    }
    bool enter = ImGui::InputTextWithHint("##ara", "Şehir veya ilçe ara", query, sizeof query, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if (last_query != query) found = places.search(query, limit), last_query = query;
    std::optional<Place> chosen;
    if (enter && !found.empty()) chosen = found[0];
    for (std::size_t i = 0; i < found.size(); ++i) {
        const Place& place = found[i];
        ImVec2 row(low.x + 8, low.y + 54 + i * 50.0f);
        ImGui::SetCursorScreenPos(row);
        ImGui::PushID(int(i));
        if (tap_area("sonuc", row, ImVec2(size.x - 16, 48), hovered)) chosen = place;
        if (hovered) list->AddRectFilled(row, ImVec2(row.x + size.x - 16, row.y + 48), kHover, 8);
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
        query[0] = 0;
    }
    if (chosen || close) toggle_mode(map);  // adıyla seçildiyse iş bitmiştir; haritadan seçerken açık kalır
    if (query[0] == 0) found.clear(), last_query.clear();
}

void render(const Places& places, const World& world, MapView& map, Worker& worker) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    arrange(display);
    // Tıklanınca panellerin önüne geçmemeli.
    begin_panel("dunya", ImVec2(0, 0), display, ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(ImVec2(0, 0), display, kInk);
    auto click = map.update(ImVec2(0, layout.header), ImVec2(display.x, layout.panel), layout.map_latitude, mode == Mode::Select);
    // Kaydırılmış haritayı çift tıklama ya da dokunuş bütün dünyaya döndürür.
    if (mode == Mode::Sky && map.hovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) map.show_world();
    if (click && mode == Mode::Select) {
        choose_spot(describe(places, world, click->latitude, click->longitude, click->place));
    }
    update(worker, map.pixels_per_degree());
    map.draw_land(list);
    if (mode == Mode::Sky) {
        draw_sky(list, map);
        draw_shade(list);
    } else {
        map.draw_labels(list, fonts.small);
        draw_pin(list, map, false);
        if (map.hovered() && !touching() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const double latitude = map.mouse_latitude(), longitude = map.mouse_longitude();
            Spot here = describe(places, world, latitude, longitude, {});
            ImGui::PushFont(fonts.small);
            ImGui::SetTooltip("%s\n%s", name_text(here).c_str(), here.detail.c_str());
            ImGui::PopFont();
        }
    }
    ImGui::End();
    const Mode shown = mode;  // düğme kipi değiştirirse yerleşim bir sonraki karede değişir
    if (shown == Mode::Sky) show_header(), show_periods_button();
    if (shown == Mode::Sky && !layout.wide()) show_settings_corner();
    if (!layout.typing) show_strip(map);
    if (!layout.typing && layout.shape == Layout::Shape::Short) show_place_corner(map);
    if (shown == Mode::Select) {
        show_search(places, world, map);
        if (!layout.typing && !layout.wide() && found.empty()) show_zoom(map);  // sonuç listesini örtmesin
    }
    close_popup = false;
}

void load_fonts(const std::string& path, float density) {
    static const ImWchar all[] = {0x20, 0x24F, 0x2B0, 0x36F, 0x400, 0x45F, 0x1E00, 0x1EFF, 0x2010, 0x2044, 0x2248, 0x2248, 0};
    static const ImWchar turkish[] = {0x20, 0x17F, 0x2010, 0x203A, 0x2248, 0x2248, 0};
    const bool found = std::ifstream(path).good();
    if (!found) std::fprintf(stderr, "vakit: sistemin yazı tipi bulunamadı, ImGui'ninki kullanılıyor\n");
    auto load = [&](float size, const ImWchar* ranges) {
        ImFontAtlas* atlas = ImGui::GetIO().Fonts;
        ImFontConfig config;
        config.RasterizerDensity = density;  // ölçüler dp kalır, harfler ekranın pikseliyle çizilir
        if (found) return atlas->AddFontFromFileTTF(path.c_str(), size, &config, ranges);
        config.SizePixels = size;
        return atlas->AddFontDefault(&config);
    };
    fonts.body = load(19, all);
    fonts.small = load(16, all);
    fonts.large = load(27, all);
    fonts.title = load(34, turkish);
    fonts.huge = load(40, turkish);
}

void set_style() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = style.PopupRounding = 10;
    style.FrameRounding = 6;
    style.Colors[ImGuiCol_Text] = ImColor(kText);
    style.Colors[ImGuiCol_TextDisabled] = ImColor(kFaint);
    style.Colors[ImGuiCol_PopupBg] = ImColor(kSurface);
    style.Colors[ImGuiCol_Border] = ImColor(kLine);
    style.Colors[ImGuiCol_Button] = ImColor(kHover);
    style.Colors[ImGuiCol_ButtonHovered] = style.Colors[ImGuiCol_HeaderHovered] = ImColor(IM_COL32(214, 181, 122, 40));
    style.Colors[ImGuiCol_ButtonActive] = style.Colors[ImGuiCol_HeaderActive] = ImColor(IM_COL32(214, 181, 122, 80));
    style.Colors[ImGuiCol_Header] = ImColor(IM_COL32(214, 181, 122, 56));
}

}  // namespace

struct App::Data {
    Data(const Host& host, Worker& worker)
        : places(host.file("data/places.bin")), world(host.file("data/map.bin"), host.file("data/elevation.bin")),
          borders(host.file("data/borders.bin")), map(places, world, borders, worker) {}
    const Places places;
    const World world;
    const Borders borders;
    MapView map;
};

App::App(Host host) : host_(std::move(host)) {
    settings_folder = host_.settings;
    set_style();
    load_fonts(host_.font, host_.density);
    loading_ = worker_.start([this] {
        zones = ZoneList(std::string(host_.file("data/zones.tsv")));
        data_ = std::make_unique<Data>(host_, worker_);
        calculator = std::make_shared<SceneCalculator>();
        restore_spot(data_->places, data_->world);
        wanted.time = double(std::time(nullptr));
        shown = calculator->calculate(wanted);
        wanted.changed = false;
        return MapView::paint(data_->world, host_.map_width);
    });
}

App::~App() {  // Android aynı süreçte yeniden başlatabilir
    mode = Mode::Sky, live = true, show_periods = false, calendar_open = settings_open = close_popup = false;
    query[0] = 0, last_query.clear(), found.clear();
    calculating = {};
}

bool App::prepare() {
    if (!arrived(loading_)) return false;
    const std::vector<ImU32> pixels = loading_.get();
    load_gl(host_.gl);
    pack_font_texture();
    data_->map.upload(pixels);
    return ready_ = true;
}

void App::lose_graphics() {
    if (!ready_) return;  // daha hiçbir şey yüklenmedi
    ready_ = false;
    loading_ = worker_.start([this] { return MapView::paint(data_->world, host_.map_width); });
}

void App::hide() {
    if (ready_) data_->map.release();
}

void App::frame() {
    // Kenar yumuşatması bir dp değil, ekranın bir pikseli olsun.
    ImGui::GetDrawListSharedData()->InitialFringeScale = 1 / std::max(1.0f, ImGui::GetIO().DisplayFramebufferScale.y);
    if (!ready_) {
        const ImVec2 size = ImGui::GetIO().DisplaySize;
        text(ImGui::GetBackgroundDrawList(), fonts.large, ImVec2(size.x / 2, size.y / 2 - 20), kDim, "Vakit", 0.5f);
        return;
    }
    // Beklemeden, art arda çizilirken gelen girdi de birkaç kare ister; yoksa sonucu bir sonraki saniyeye kalır.
    if (ImGuiContext& g = *ImGui::GetCurrentContext(); g.InputEventsTrail.Size > 0 || g.InputEventsQueue.Size > 0) busy_ = 5;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) back();
    tooltip_open = false;
    render(data_->places, data_->world, data_->map, worker_);
}

void App::pinch(float x, float y, float ratio, float dx, float dy) {
    if (ready_ && y - dy < layout.panel) data_->map.pinch(ImVec2(x, y), ratio, ImVec2(dx, dy));
}

const char* App::search_text() const { return query; }

void App::set_search_text(const std::string& text) {
    std::size_t length = std::min(text.size(), sizeof query - 1);
    while (length < text.size() && length > 0 && (text[length] & 0xC0) == 0x80) --length;  // UTF-8 harfi bölünmesin
    text.copy(query, length);
    query[length] = 0;
    query_replaced = true;
}

void App::stop_typing() { ImGui::ClearActiveID(); }

bool App::back() {
    if (calendar_open || settings_open) return close_popup = true;
    if (!ready_ || mode != Mode::Select) return false;
    toggle_mode(data_->map);
    return true;
}

double App::wait() {
    if (!ready_) return 0.05;
    // Boştayken yalnız saniye değişince çizilir.
    if (busy_ <= 0 && !data_->map.moving() && !data_->map.painting() && !calculating.valid()) {
        if (ImGui::GetIO().WantTextInput) return 0.25;  // yazı imleci yanıp söner
        if (!live) return 60;  // seçilen an durur, hiçbir şey değişmez
        const double time = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
        return std::floor(time) + 1.005 - time;
    }
    --busy_;
    return 0;
}

// Süre dolduysa tek kare yeter; açık bilgi kutusunun boyu ise bir kare geriden gelir.
void App::woke(bool event) { busy_ = event ? 5 : tooltip_open; }
