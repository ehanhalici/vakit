// İki kip vardır. Gökyüzü: dünya haritasında güneş, Ay, yolları ve gece; istenirse bunların
// yerine her yerin o andaki vakti (show_periods). Yer seçimi:
// aynı haritada yakınlaşıp bir noktaya basılır veya ad aranır. Alttaki vakit şeridi
// ikisinde de seçili yere aittir.
//
// Yerleşim pencerenin boyutuna göre seçilir (Layout). Bütün ölçüler yoğunluktan bağımsız
// birimdir (dp); telefonda DisplaySize, piksel / ekran yoğunluğu olarak verilmelidir.
#include "app.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"  // GetInputTextState
#include "../src/alarm.hpp"
#include "../src/eclipse.hpp"
#include "../src/places.hpp"
#include "../src/prayer.hpp"
#include "../src/settings.hpp"
#include "../src/sun.hpp"
#include "../src/timezone.hpp"
#include "labels.hpp"
#include "map.hpp"
#include "marks.hpp"
#include "scene.hpp"
#include "text.hpp"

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
constexpr ImU32 kCopper = IM_COL32(222, 124, 82, 255), kCopperDeep = IM_COL32(126, 56, 40, 255);  // tutulan Ay
constexpr double kNearKm = 3;       // bu kadar yakındaysa yerin kendisi sayılır
constexpr double kOpenSeaKm = 150;  // kıyıdan bundan uzakta yerin saat dilimi kullanılmaz

enum class Mode { Sky, Select } mode = Mode::Sky;
bool show_periods = false;
bool coloring() { return show_periods && mode == Mode::Sky; }  // vakit renkleri görünüyor mu?

struct Fonts {
    ImFont *small, *body, *large, *title, *huge;
    ImFont *chosen_mark, *mark, *long_mark, *least_mark, *tiny_mark;  // alarm işaretlerinin içindeki süreler, büyükten küçüğe
    ImFont *note, *medium, *name, *headline, *clock, *number;  // yalnız Host::large_type ise; son ikisinde yalnız rakamlar vardır
} fonts;

// Aynı parçaların pencereye göre dört dizilişi.
struct Layout {
    enum class Shape {
        Broad,  // bilgisayar penceresi: solda imsakiye, sağda çerçeve içinde dünya ve altında bilgiler
        Tall,   // dikey telefon ve tablet: üstte dünya, altta alt alta bilgiler
        Short,  // yatay telefon: harita tam ekran, tarih ve yer köşelerde, altta ince şerit
    } shape = Shape::Broad;
    ImVec2 display;
    ImVec2 map_low, map_high;  // haritanın penceresi; paneller üstünü örtebilir
    float header = 0;     // haritanın örtülmeyen kısmının üstü
    float panel = 0;      // ve altı; alt panel buradan başlar
    float cards = 0;      // Güneş ve Ay kartlarının yüksekliği; sığmıyorsa 0
    int columns = 6;      // vakitlerin sütun sayısı; 1 ise liste
    float cell = 88;      // bir vaktin yüksekliği
    float map_latitude = 0;  // bütün dünya gösterilirken ortadaki enlem

    bool typing = false;  // ekran klavyesi açık: yalnız harita ve arama görünür

    // Yalnız Broad: soldaki sütun
    bool roomy = false;   // yazılar bir boy büyük
    bool roomy_cards = false;  // kartların yazıları da
    float edge = 0;       // yazıların sol kenarı
    float inset = 0;      // vakit satırının zemini yazılardan bu kadar taşar
    float column = 0;     // yazıların genişliği
    ImFont* number = nullptr;  // kalan sürenin rakamları
    float divider = 0;    // sütunu haritadan ayıran çizgi
    float top = 0, remaining = 0, rows = 0, place = 0;  // tarihin, kalan sürenin, vakitlerin ve yerin üstü
    float timeline = 0, cards_top = 0;  // haritanın altındaki gün çubuğu ve kartlar
    float spare = 0;      // vakitlerin çevresinde, açılan satırın kullanabileceği toplam boşluk

    bool broad() const { return shape == Shape::Broad; }
    float map_width() const { return map_high.x - map_low.x; }
    bool tall() const { return shape == Shape::Tall; }
} layout;
std::array<bool, 6> alarm_rows{};  // alarm kurulu vakitler; satırları uzundur. Bir satır açıkken değişmez, ekran oynamasın.
constexpr float kPlaceHeight = 98, kTimelineHeight = 62, kCardHeight = 112, kMargin = 12, kButton = 34;
constexpr float kLeastRow = 46;   // listede bir vaktin yüksekliği
constexpr float kLowCell = 60;    // geniş pencerede satır bundan alçaksa adlar küçülür, açık satır sıkışır
constexpr float kLeastMap = 130;  // vakitler liste olsun diye telefonda harita en çok bu kadar alçalır
constexpr float kPlainRow = 44, kAlarmRow = 51;  // telefonda listenin alarmsız ve alarmlı satırı
constexpr float kAlarmCell = 92;  // alarm varken şeridin hücresi; işaretin altına kalan süre sığar
constexpr float kLowestMap = 88;  // alarmlı satırlar uzasın diye harita en çok bu kadar alçalır
constexpr float kLongestList = kLeastMap + 6 * kLeastRow - kLowestMap;  // alarmlar listeyi bundan uzun yapmaz: yerleşim alarmsızken neyse odur
constexpr float kPhaseLine = 20;  // Ay yazısının satır aralığı
constexpr const char* kPeriodsLabel = "Vakitler görünümü";

// Son girdi parmaktan mı? Parmak kalkınca imleç yoktur ama ImGui son yeri tutar; açılan bilgi
// böylece bir sonraki dokunuşa kadar okunur.
bool touching() { return ImGui::GetIO().MouseSource == ImGuiMouseSource_TouchScreen; }

// Ekranın pikseline tam oturan, en yakın tam dp. Kesirli ölçekte çerçevenin kenarı bulanmasın.
float whole_pixel(float value) {
    const float density = ImGui::GetIO().DisplayFramebufferScale.x, start = std::round(value);
    for (int i = 0; i < 8; ++i) if (std::fabs((start + i) * density - std::round((start + i) * density)) < 0.01f) return start + i;
    return start;
}

// Ölçüler 2560 x 1440 dp içindir (yüzde 150 ölçekli 4K); küçük pencerede boşluklar orantılı daralır, yazılar küçülür,
// sütun yazıların sığdığından dar olmaz.
void arrange_broad(bool sky) {
    const float w = layout.display.x, h = layout.display.y, k = std::min({w / 2560, h / 1440, 1.0f}), margin = 60 * k, side = std::max(35 * k, 14.0f);
    layout.shape = Layout::Shape::Broad;
    layout.roomy = fonts.number && k > 0.8f;
    layout.columns = 1;
    layout.inset = std::max(28 * k, 12.0f), layout.edge = std::max(50 * k, 12.0f) + layout.inset;
    layout.column = std::max(724 * k, std::clamp(0.36f * w, 264.0f, 350.0f));
    layout.divider = std::round(layout.edge + layout.column + std::max(68 * k, 20.0f));
    layout.number = layout.roomy ? fonts.number : fonts.clock && layout.column >= 350 && h >= 760 ? fonts.clock : fonts.huge;
    const float line = layout.roomy ? fonts.medium->FontSize : fonts.body->FontSize;
    layout.top = margin;
    layout.remaining = layout.top + (layout.roomy ? fonts.headline : fonts.huge)->FontSize + 2 * line + 18 + 40 * k;
    const float above = layout.remaining + line + 6 + layout.number->FontSize;
    layout.place = h - margin - (layout.roomy ? 130 : 120);
    layout.cell = std::clamp((layout.place - above - std::max(40 * k, 24.0f)) / 6, kLeastRow, 136.0f);
    const bool low = layout.cell < kLowCell;
    layout.rows = (above + layout.place - 6 * layout.cell) / 2;
    layout.spare = std::max(0.0f, layout.place - above - 6 * layout.cell - (low ? 0 : 16));

    layout.map_low = ImVec2(whole_pixel(layout.divider + side), whole_pixel(margin));
    layout.map_high = ImVec2(whole_pixel(w - side - 1), whole_pixel(h - margin));
    if (sky) {  // yer seçilirken harita aşağıya kadar uzar
        float bar = layout.roomy ? 76 : 56, after = layout.roomy ? 64 : 36;  // çubuğun haritaya ve kartlara uzaklığı
        const float whole = layout.map_high.y - layout.map_low.y - bar - after, world = layout.map_width() / 2;  // dünya 2:1'dir
        layout.roomy_cards = layout.roomy || (fonts.note && world >= 380 && whole >= world + 190);
        layout.cards = layout.roomy_cards ? 190 : kCardHeight;
        const float room = whole - layout.cards, map = std::min(room, world), spare = std::min((room - map) / 3, 40.0f);
        bar += spare, after += spare;
        // Uzun pencerede artan yer üste ve alta bölünür.
        layout.map_low.y = whole_pixel(layout.map_low.y + std::max(0.0f, room - map - 3 * spare - 80) / 2);
        layout.map_high.y = whole_pixel(layout.map_low.y + map);
        layout.timeline = layout.map_high.y + bar;
        layout.cards_top = layout.timeline + after;
    }
    layout.header = layout.map_low.y, layout.panel = layout.map_high.y;
}

void arrange(ImVec2 display) {
    using Shape = Layout::Shape;
    layout = {};
    layout.display = layout.map_high = display;
    const float w = display.x, h = display.y;
    const bool sky = mode == Mode::Sky, typing = !sky && touching() && ImGui::GetIO().WantTextInput;
    // Vakitler haritanın yanına ancak ikisi de sıkışmayacaksa geçer; uzun pencerede her şey alt alta sığar.
    const bool phone = w < 480 || typing, column = w < 1200 || (h >= w && h >= 694 + 0.4f * w);
    if (!phone && !column && h >= 660) return arrange_broad(sky);
    const bool tall = h > (phone ? 0.62f : 0.72f) * w;
    layout.shape = tall ? Shape::Tall : Shape::Short;
    const int alarmed = int(std::count(alarm_rows.begin(), alarm_rows.end(), true));
    if (typing) {
        layout.typing = true, layout.panel = h;
    } else if (layout.shape == Shape::Short) {
        // Avrupa ile Asya'nın kuzeyi görünsün; güneyde yalnız okyanus örtülür.
        layout.cell = alarmed ? kAlarmCell : 76, layout.panel = h - 66 - layout.cell;
        // Çok alçak ekranda da kışın Güneş ve altındaki pay görünsün.
        layout.map_latitude = std::min(18.0f, layout.panel / 2 / (w / 360) - 31);
    } else {
        const int grid = w >= 480 ? 6 : 3;  // liste sığmazsa: tek sıra, telefonda 3 x 2
        const float row = alarmed ? (kAlarmCell + (grid == 3 ? 6 : 2)) * float(6 / grid) : grid == 6 ? 90 : 170;  // en az yükseklikleri
        const float list = std::clamp(float(alarmed) * kAlarmRow + float(6 - alarmed) * kPlainRow, 6 * kLeastRow, kLongestList);
        layout.columns = grid;
        float used = kPlaceHeight + kMargin;
        if (!sky) {  // harita büyüsün diye yalnız yer ve vakitler
            layout.panel = h - used - row;
            layout.cell = row * layout.columns / 6;
            return;
        }
        used += kTimelineHeight;
        layout.header = w >= 600 ? 122 : 108;
        const float world = w / 2, cards = kCardHeight + kMargin, room = h - layout.header - used;  // dünya 2:1'dir
        const float least = std::min(world, std::max(kLeastMap, 0.28f * w));
        // Önce liste ile kartlar, sonra yalnız liste.
        layout.columns = room >= least + 6 * kLeastRow ? 1 : grid;
        const float times = layout.columns == 1 ? list : row;
        if (room >= (layout.columns == 3 ? world : alarmed ? kLowestMap : least) + times + cards) layout.cards = kCardHeight;
        const float below = times + (layout.cards > 0 ? cards : 0), map = std::min(world, room - below);
        layout.panel = layout.header + map;
        // Alçalan haritada kuzey görünsün; güneyde yalnız okyanus kesilir.
        const float half = map / 2 / (w / 360);
        layout.map_latitude = std::max(0.0f, std::min({18.0f, 90 - half, half - 31}));
        if (layout.columns == 1) layout.spare = layout.cards > 0 ? 18 : 8;
        layout.cell = (room - map - (layout.cards > 0 ? cards : 0)) * layout.columns / 6;
    }
}

std::filesystem::path settings_folder;

constexpr double kKerahatWarning = 3600;  // kerahate bu kadar kala haber verilir, saniye

Stage stage;
const Spot& spot = stage.shown.spot;
const TimeZone& zone = stage.shown.zone;
const Method& method = stage.shown.method;
const double& selected_time = stage.shown.time;
const Day& day = stage.shown.day;
const Now& now = stage.shown.now;
Wanted& wanted = stage.wanted;
bool& live = stage.live;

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

// O günün tutulması. Seçili yerden bu yerel günde görülmüyorsa başka bir gün görülüyordur, bugün sayılmaz.
const Eclipse* todays_eclipse() {
    const auto& e = day.eclipse;
    return e && (!e->visible || (e->from < day.end && e->to > day.start)) ? &*e : nullptr;
}
// Seçili anda dünyanın bir yerinde süren tutulma
const Eclipse* ongoing_eclipse() { return now.eclipse && day.eclipse ? &*day.eclipse : nullptr; }
// Seçili anda buradan görünüşü; görünmüyorsa yok
const EclipseView* view_from_here(const Eclipse& e) { return now.eclipse && e.visible && now.time >= e.from && now.time < e.to ? &now.eclipse->here : nullptr; }

const char* eclipse_title(const Eclipse& e) { return e.solar ? "Güneş tutulması" : "Ay tutulması"; }
ImU32 eclipse_color(const Eclipse& e) { return e.solar ? kSunColor : kCopper; }

// "%41"; tam örtülmeden %100 yazılmaz.
std::string covered_text(double covered) { return format("%%%d", covered >= 1 ? 100 : std::min(99, int(std::lround(covered * 100)))); }

// Tutulmanın seçili andaki durumu
std::string eclipse_status(const Eclipse& e) {
    if (!e.visible) return "buradan görünmez";
    if (now.time < e.from) return "başlangıç " + clock_text(e.from);
    if (now.time >= e.to) return "bitiş " + clock_text(e.to);
    if (e.full() && now.time >= e.full_from && now.time < e.full_to) return e.annular ? "halkalı tutulma" : "tam tutulma";
    return covered_text(now.eclipse ? now.eclipse->here.covered : 0) + (e.solar ? " örtülü" : " gölgede");
}

constexpr const char* kPending = "…";  // ayrıntılar henüz hesaplanıyor

int whole_minutes(double seconds) { return int(std::ceil(seconds / 60)); }

std::string duration_text(double seconds) {
    const int minutes = whole_minutes(seconds);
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
    else if (country) result.location.elevation = land_elevation(world, place, latitude, longitude);
    return result;
}

std::string name_text(const Spot& s) { return s.distance > 0 ? s.name + format(" (%.0f km)", s.distance) : s.name; }

void select_spot(Spot next) {
    wanted.spot = std::move(next);
    wanted.zone = zones.find(wanted.spot.zone);
    wanted.changed = true;
}

// Android'de ana ekrandaki widget, her yerde de alarmlar uygulama çalışmadan hesaplanır; yer listesini okumasınlar.
void inform_widget() {
    save_place(settings_folder, {wanted.spot.name, wanted.spot.country, wanted.spot.zone, wanted.spot.location, wanted.method});
}

Alarms alarms;
std::function<void()> alarms_changed;       // Host::alarms_changed
std::function<const char*()> alarm_warning;  // Host::alarm_warning

void save_alarm_settings() {
    inform_widget();
    if (!save_alarms(settings_folder, alarms)) std::fprintf(stderr, "vakit: alarmlar kaydedilemedi: %s\n", settings_folder.string().c_str());
    if (alarms_changed) alarms_changed();
}

bool first_run = false;  // kayıtlı ayar yok: program yer seçimiyle açılır

// Yer ve yöntem, bir sonraki açılış için.
void remember() {
    first_run = false;
    inform_widget();
    if (alarms.any() && alarms_changed) alarms_changed();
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

// Son seçilen yer; kayıt yoksa İstanbul.
void restore_spot(const Places& places, const World& world) {
    auto saved = load_settings(settings_folder);
    first_run = !saved;
    if (!saved) saved = Settings{"İstanbul", Spot().location.latitude, Spot().location.longitude, kUsualMethod};
    wanted.method = saved->method;
    std::optional<Place> place;
    std::vector<int> here;
    places.within(saved->latitude - 1e-5, saved->latitude + 1e-5, saved->longitude - 1e-5, 2e-5, 100, here);
    for (int i : here) if (const Place p = places.at(std::size_t(i)); p.name == saved->place && !place) place = p;
    select_spot(describe(places, world, saved->latitude, saved->longitude, place));
    inform_widget();
}

void move_days(int days) {
    wanted.time = wanted.zone.from_local(wanted.time + wanted.zone.offset(wanted.time) + days * kDay);
    live = false;
}

// --- Çizim ---

float text_width(ImFont* font, const std::string& value) { return font->CalcTextSizeA(font->FontSize, 1e6f, 0, value.c_str()).x; }

// Uzun metni panele sığdırır.
std::string fit(ImFont* font, const std::string& value, float width) {
    return shorten(value, width, [font](const std::string& text) { return text_width(font, text); });
}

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

// Kenara doğru yumuşakça sönen hâle, diskin `reach` katına kadar
void draw_glow(ImDrawList* list, ImVec2 center, float radius, ImU32 color, float strength, float reach) {
    constexpr int kLayers = 16;
    const ImU32 layer = (color & 0x00FFFFFF) | ImU32(std::lround(12 * strength)) << IM_COL32_A_SHIFT;
    for (int i = kLayers; i > 0; --i) list->AddCircleFilled(center, radius * (1 + (reach - 1) * std::pow(float(i) / kLayers, 1.8f)), layer, 48);
}

void draw_sun(ImDrawList* list, ImVec2 center, float radius) {
    for (int i = 6; i > 0; --i) list->AddCircleFilled(center, radius * (1 + i * 0.3f), IM_COL32(232, 200, 134, 11), 48);
    list->AddCircleFilled(center, radius, IM_COL32(244, 220, 166, 255), 48);
}

// İki dairenin ortak alanını yola ekler; yoksa false.
bool path_overlap(ImDrawList* list, ImVec2 a, float a_radius, ImVec2 b, float b_radius) {
    constexpr float pi = 3.14159265f;
    const float distance = std::hypot(b.x - a.x, b.y - a.y);
    if (distance >= a_radius + b_radius) return false;
    if (distance <= std::fabs(a_radius - b_radius)) {
        list->PathArcTo(a_radius < b_radius ? a : b, std::min(a_radius, b_radius), 0, 2 * pi * 63 / 64, 63);
        return true;
    }
    const float toward = std::atan2(b.y - a.y, b.x - a.x);
    auto half = [&](float near, float far) { return std::acos(std::clamp((distance * distance + near * near - far * far) / (2 * distance * near), -1.0f, 1.0f)); };
    const float at_a = half(a_radius, b_radius), at_b = half(b_radius, a_radius);
    list->PathArcTo(a, a_radius, toward - at_a, toward + at_a, 40);
    list->_Path.pop_back();  // iki yayın uçları aynı noktadır
    list->PathArcTo(b, b_radius, toward + pi - at_b, toward + pi + at_b, 40);
    list->_Path.pop_back();
    return true;
}

// Yoldaki alanı `from` ile `to` arasında renk değiştirerek doldurur.
void fill_shaded(ImDrawList* list, ImVec2 from, ImU32 from_color, ImVec2 to, ImU32 to_color) {
    const int start = list->VtxBuffer.Size;
    list->PathFillConvex(IM_COL32_WHITE);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(list, start, list->VtxBuffer.Size, from, to, from_color, to_color);
}

ImVec2 cover_center(ImVec2 center, float radius, const EclipseView& view) { return ImVec2(center.x + float(view.x) * radius, center.y - float(view.y) * radius); }

// Ay'ın örttüğü Güneş. Ay'ın karanlık yüzü `frame` dairesinin içinde görünür.
void draw_eclipsed_sun(ImDrawList* list, ImVec2 center, float radius, const EclipseView& view, ImVec2 frame, float frame_radius) {
    list->AddCircleFilled(center, radius, IM_COL32(250, 228, 176, 255), 64);
    if (path_overlap(list, cover_center(center, radius, view), float(view.ratio) * radius, frame, frame_radius)) list->PathFillConvex(IM_COL32(15, 18, 25, 255));
}

// Yerin gölgesine giren Ay: gölgenin dışı ona yaklaştıkça söner, içi bakır rengine döner.
void draw_eclipsed_moon(ImDrawList* list, ImVec2 center, float radius, const EclipseView& view) {
    const ImVec2 shadow = cover_center(center, radius, view);
    const float size = float(view.ratio) * radius, distance = std::max(std::hypot(center.x - shadow.x, center.y - shadow.y), 0.001f);
    const ImVec2 out((center.x - shadow.x) / distance, (center.y - shadow.y) / distance);
    auto along = [&](float far) { return ImVec2(shadow.x + out.x * far, shadow.y + out.y * far); };
    path_overlap(list, center, radius, center, radius);
    fill_shaded(list, along(size), IM_COL32(98, 102, 110, 255), along(size + 1.3f * radius), kMoonColor);
    if (path_overlap(list, center, radius, shadow, size)) fill_shaded(list, along(size), kCopper, shadow, kCopperDeep);
}

// Kartlardaki ve düğmedeki küçük simge, hâlesiz
void draw_eclipse_icon(ImDrawList* list, ImVec2 center, float radius, bool solar, const EclipseView& view) {
    if (!solar) return draw_eclipsed_moon(list, center, radius, view);
    draw_eclipsed_sun(list, center, radius, view, center, radius);
    list->AddCircle(center, radius, IM_COL32(232, 200, 134, 90), 48, 1);
}

// Haritadaki simge; tutulma sürmüyorsa cismin kendisi.
void draw_body(ImDrawList* list, ImVec2 center, float radius, bool solar) {
    const Eclipse* const eclipse = ongoing_eclipse();
    if (!now.eclipse || !eclipse || eclipse->solar != solar) return solar ? draw_sun(list, center, radius) : draw_moon(list, center, radius);
    EclipseView view = now.eclipse->center;
    if (solar) {
        // Yer merkezinden Ay, Güneş'e hiç değmeyebilir veya onu bütün örtebilir; simge ikisinde de hilal kalır.
        const double distance = std::hypot(view.x, view.y), shown = std::clamp(distance, 0.5, 1.0);
        const double x = distance > 0.01 ? view.x / distance : 0, y = distance > 0.01 ? view.y / distance : 1;
        view = {x * shown, y * shown, 1.06, 0};
        draw_glow(list, center, radius, kSunColor, 1, 2.5f);
        draw_eclipsed_sun(list, center, radius, view, center, 3 * radius);
    } else {
        draw_glow(list, center, radius, kCopper, float(view.covered), 2.5f);
        list->AddCircleFilled(center, radius + 2, IM_COL32(11, 14, 20, 150), 48);
        draw_eclipsed_moon(list, center, radius, view);
    }
}

// Dokunulan yere hemen konur; vakitleri hesaplanınca gelir.
void draw_pin(ImDrawList* list, const MapView& map, const Labels* labels) {  // `labels` yoksa adsız
    const Spot& s = wanted.spot;
    ImVec2 p = map.screen(s.location.latitude, s.location.longitude);
    list->AddCircle(p, 7.5f, IM_COL32(11, 14, 20, 190), 32, 5);
    list->AddCircle(p, 7.5f, kText, 32, 1.6f);
    list->AddCircleFilled(p, 2.8f, kText, 16);
    if (labels) map_text(list, fonts.body, ImVec2(labels->name.left, labels->name.top), kText, s.name);
}

LabelBox around(ImVec2 center, float radius) { return {center.x - radius, center.y - radius, center.x + radius, center.y + radius}; }

// Haritanın köşesindeki düğmeler
LabelBox periods_button() {
    const float width = text_width(fonts.small, kPeriodsLabel) + 52, bottom = layout.panel - 10;
    return {layout.map_low.x + kMargin, bottom - kButton, layout.map_low.x + kMargin + width, bottom};
}
LabelBox settings_button() {
    const float right = layout.map_high.x - kMargin, bottom = layout.panel - 10;
    return {right - kButton, bottom - kButton, right, bottom};
}

bool eclipse_open = false;  // tutulmanın merceği

// Güneş ve Ay kartları sığmayan ekranda tutulmayı haber veren düğme; dar ekranda adı kısalır.
struct EclipseButton {
    LabelBox box;
    std::string text;
    bool icon;
};
std::optional<EclipseButton> eclipse_button() {
    const Eclipse* e = mode == Mode::Sky && layout.cards == 0 ? todays_eclipse() : nullptr;
    if (!e || !e->visible) return {};
    const LabelBox before = periods_button();
    const float left = before.right + 6, limit = (layout.broad() ? layout.map_high.x - kMargin : settings_button().left) - 6;
    EclipseButton button{{left, before.top, 0, before.bottom}, {}, true};
    for (const std::string& text : {std::string(eclipse_title(*e)) + "  " + clock_text(e->from) + " – " + clock_text(e->to), std::string(eclipse_title(*e)), std::string("Tutulma")}) {
        button.text = text, button.box.right = left + text_width(fonts.small, text) + 60;
        if (button.box.right <= limit) return button;
    }
    button.icon = false, button.box.right -= 19;
    return button;
}

constexpr float kViewWidth = 336, kViewHeight = 112;  // tutulma merceğinin sığdığı en dar yer

// Kartları olmayan ekranda açılan merceğin kutusu, düğmenin üstünde
constexpr float kLensEdge = 4;
LabelBox lens_box(const LabelBox& button) {
    const float unit = layout.display.y >= 600 && layout.display.x >= 600 ? 1.3f : 1, left = layout.map_low.x + kMargin, bottom = button.top - 5;
    return {left, bottom - kViewHeight * unit - 2 * kLensEdge, left + std::min(kViewWidth * unit + 2 * kLensEdge, layout.map_width() - 2 * kMargin), bottom};
}

// Yazıların etrafındakiler; Güneş ve Ay sonradan eklenir.
LabelScene label_scene(const MapView& map, float ceiling) {
    LabelScene scene;
    scene.area = {layout.map_low.x, ceiling, layout.map_high.x, layout.panel};
    scene.buttons = {periods_button()};
    if (!layout.broad()) scene.buttons.push_back(settings_button());
    if (const auto button = eclipse_button()) {
        scene.buttons.push_back(button->box);
        if (eclipse_open) scene.buttons.push_back(lens_box(button->box));
    }
    const Location& place = wanted.spot.location;
    const ImVec2 pin = map.screen(place.latitude, place.longitude);
    scene.pin_x = pin.x, scene.pin_y = pin.y;
    scene.name_width = text_width(fonts.body, wanted.spot.name), scene.name_height = fonts.body->FontSize;
    return scene;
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
    const Details* details = stage.details();
    std::vector<Row> rows = {{"Aydınlık", format("%%%.1f", now.phase.illuminated * 100)},
                             {"Yaş", details ? format("%.1f gün", (selected_time - details->phases.last_new_moon) / kDay) : kPending},
                             {"Yükseklik", format("%.2f°", moon.apparent_altitude)},
                             {"Yön", format("%.2f°", moon.azimuth)},
                             {"Doğuş", details ? event_text(details->moon.rises) : kPending},
                             {"Tepe", details ? event_text(details->moon.transit) : kPending},
                             {"Batış", details ? event_text(details->moon.sets) : kPending},
                             {"Uzaklık", format("%.0f km", moon.distance_km)}};
    const char* const names[] = {"Yeni ay", "İlk dördün", "Dolunay", "Son dördün"};
    int order[] = {0, 1, 2, 3};
    if (details) std::sort(order, order + 4, [&](int a, int b) { return details->phases.next[a] < details->phases.next[b]; });
    for (int i : order) rows.push_back({names[i], details ? date_text(details->phases.next[i]) : kPending});
    tooltip(kPhases[int(phase_name(now.phase))], rows);
}

void draw_sky(ImDrawList* list, MapView& map) {
    if (show_periods && map.draw_periods(list, selected_time, method)) {  // renkler okunsun; Ay, yollar ve saatler çekilir
        const ImVec2 sun = map.screen(now.subsolar.latitude, now.subsolar.longitude);
        const float radius = 11 * std::clamp(layout.map_width() / 900, 0.65f, 1.0f);
        LabelScene scene = label_scene(map, layout.header);
        scene.bodies = {around(sun, radius)};
        const Labels labels = place_labels(scene);
        draw_pin(list, map, &labels);
        draw_body(list, sun, radius, true);
        if (map.hovered() && near_mouse(sun, 22)) sun_tooltip();
        return;
    }
    const Eclipse* const eclipse = ongoing_eclipse();
    map.draw_night(list, now.subsolar);
    if (eclipse && eclipse->solar) map.draw_shadow(list, now.time);
    map.draw_path(list, now.sun_path, kSunColor);
    map.draw_path(list, now.moon_path, kMoonColor);
    ImVec2 sun = map.screen(now.subsolar.latitude, now.subsolar.longitude);
    ImVec2 moon = map.screen(now.sublunar.latitude, now.sublunar.longitude);
    const float size = std::clamp(layout.map_width() / 900, 0.65f, 1.0f);  // küçük haritada küçük cisimler
    const bool sparse = layout.map_width() < 520;  // saatler üst üste binmesin

    // Yollar yakınsa yazılar karşılıklı taraflara; üstteki tarihe ve alttaki panele binecekse öbür tarafa
    const float ceiling = layout.shape == Layout::Shape::Short ? 96 : layout.header;
    auto side = [&](float y, bool above, float height) { return above ? y - height > ceiling : y + height > layout.panel; };
    const bool sun_above = now.subsolar.latitude >= now.sublunar.latitude;

    const char* phase = eclipse ? eclipse_title(*eclipse) : kPhases[int(phase_name(now.phase))];
    const std::string bright = eclipse ? eclipse_status(*eclipse) : format("%%%.0f aydınlık", now.phase.illuminated * 100);
    const float sun_radius = (eclipse && eclipse->solar ? 15 : 11) * size, moon_radius = (eclipse ? 16 : 13) * size;
    LabelScene scene = label_scene(map, ceiling);
    scene.bodies = {around(sun, sun_radius), around(moon, moon_radius + 3)};
    scene.moon = layout.cards == 0 && overlap(around(moon, moon_radius), {layout.map_low.x, layout.map_low.y, layout.map_high.x, layout.panel}) > 0;  // kart varsa evre orada yazılı
    scene.moon_x = moon.x, scene.moon_y = moon.y, scene.moon_radius = moon_radius + 3, scene.phase_above = !sun_above;
    scene.light_width = text_width(fonts.small, bright), scene.light_top = kPhaseLine;
    scene.phase_width = std::max(text_width(fonts.body, phase), scene.light_width), scene.phase_height = kPhaseLine + fonts.small->FontSize;
    const Labels labels = place_labels(scene);
    std::vector<LabelBox> hours;  // yazılan saatler; yollar üst üsteyken biri okunsun
    auto marks = [&](Location Mark::*point, ImVec2 body, ImU32 color, float down) {
        for (const Mark& mark : now.marks) {
            if (sparse && std::llround((mark.time + day.offset) / kMarkStep) % 2) continue;
            ImVec2 p = map.screen((mark.*point).latitude, (mark.*point).longitude);
            if (std::hypot(p.x - body.x, p.y - body.y) < 40 * size) continue;  // cismin altında kalır
            list->AddCircleFilled(p, 2.2f, color, 16);
            // Yer adıyla veya Ay yazısıyla çakışan saat yazılmaz, noktası kalır.
            const float half = text_width(fonts.small, clock_text(mark.time)) / 2;
            const LabelBox box{p.x - half, p.y + down + 3, p.x + half, p.y + down + fonts.small->FontSize - 3};
            if (overlap(box, labels.name) + overlap(box, labels.phase) + overlap(box, labels.light) + overlap(box, around(ImVec2(scene.pin_x, scene.pin_y), 9)) > 0) continue;
            if (std::any_of(hours.begin(), hours.end(), [&](const LabelBox& other) { return overlap(box, other) > 0; })) continue;
            hours.push_back(box);
            map_text(list, fonts.small, ImVec2(p.x, p.y + down), (color & 0x00FFFFFF) | 190u << IM_COL32_A_SHIFT, clock_text(mark.time), 0.5f);
        }
    };
    marks(&Mark::sun, sun, kSunColor, side(sun.y, sun_above, 24) ? -24.0f : 6.0f);
    marks(&Mark::moon, moon, kMoonColor, side(moon.y, !sun_above, 24) ? -24.0f : 6.0f);
    draw_pin(list, map, &labels);
    draw_body(list, sun, sun_radius, true);
    if (!eclipse || !eclipse->solar) draw_body(list, moon, moon_radius, false);  // Güneş'i örterken onun simgesindedir
    if (map.hovered() && near_mouse(moon, 22) && !(eclipse && eclipse->solar)) moon_tooltip();
    else if (map.hovered() && near_mouse(sun, 22)) sun_tooltip();
    if (!scene.moon) return;
    // Mercek haritayı kaplıyorsa yazı kenarından taşmasın; aynı bilgi mercekte de var.
    if (const auto button = eclipse_open ? eclipse_button() : std::nullopt; button && overlap(labels.phase, lens_box(button->box)) > 0) return;
    const float middle = (labels.phase.left + labels.phase.right) / 2;
    map_text(list, fonts.body, ImVec2(middle, labels.phase.top), kText, phase, 0.5f);
    map_text(list, fonts.small, ImVec2(middle, labels.light.top), eclipse ? eclipse_color(*eclipse) : kDim, bright, 0.5f);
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
    const bool broad = layout.broad(), corner = layout.shape == Layout::Shape::Short || broad;  // solda; yatay telefonda ortada Avrupa görünsün
    const HijriDate& religious = now.religious.hijri;
    const std::string hijri = format("%d %s %d", religious.day, kHijriMonths[religious.month - 1], religious.year);
    const std::string date = format("%d %s %d", day.date.day, kMonths[day.date.month - 1], day.date.year);
    ImFont* const large = layout.roomy ? fonts.headline : broad ? fonts.huge : corner ? fonts.large : layout.header >= 122 ? fonts.huge : fonts.title;
    ImFont* const line = layout.roomy ? fonts.medium : fonts.body;
    ImFont* const font = broad ? fitting({large, fonts.title, fonts.large, fonts.body}, hijri, layout.column) : corner ? fitting({fonts.large, fonts.body}, hijri, layout.display.x * 0.45f)
                                : fitting({large, fonts.title, fonts.large, fonts.body}, hijri, layout.display.x - 24);
    const float hijri_width = text_width(font, hijri), date_width = text_width(line, date);
    const float panel = std::max(hijri_width + 2 * kMargin, date_width + 120);
    const float edge = broad ? layout.edge : kMargin + 6;  // köşedeyse yazıların sol kenarı
    const float x = corner ? edge - kMargin - 6 : (layout.display.x - panel) / 2;
    const float top = broad ? layout.top : large == fonts.huge ? 12 : 8, date_top = top + large->FontSize + (broad ? 10 : 7);
    const float day_top = date_top + line->FontSize + (broad ? 8 : 6), height = day_top + line->FontSize + 8;
    // Yazılar haritaya kutuyla değil, yukarıdan inen karartıyla oturur.
    begin_panel("tarih", ImVec2(x, 0), ImVec2(panel, height));
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float middle = corner ? edge + hijri_width / 2 : x + panel / 2;
    const float date_middle = corner ? edge + 22 + date_width / 2 : middle;
    text(list, font, ImVec2(middle, top + (large->FontSize - font->FontSize) / 2), kText, hijri, 0.5f);

    if (broad) text(list, line, ImVec2(edge, day_top), kAccent, kDays[now.religious.weekday]);
    else text(list, line, ImVec2(date_middle, day_top), kAccent, kDays[now.religious.weekday], 0.5f);

    ImGui::SetCursorPos(ImVec2(0, top));
    ImGui::InvisibleButton("hicri", ImVec2(panel, date_top - 10 - top));
    if (ImGui::IsItemHovered()) {
        tooltip(kHijriMonths[religious.month - 1], {{"İçtima", date_text(now.religious.month.conjunction)},
                                                    {"Hilalin ilk görünüşü", date_text(now.religious.month.first_visibility)}});
    }
    const float hit = line->FontSize + 20, arrow = date_width / 2 + (corner ? 16 : 28);
    bool hovered;
    if (tap_area("miladi", ImVec2(date_middle - date_width / 2 - 4, date_top - 10), ImVec2(date_width + 8, hit), hovered)) ImGui::OpenPopup("takvim");
    text(list, line, ImVec2(date_middle, date_top), hovered ? kAccent : kDim, date, 0.5f);
    for (int side : {-1, 1}) {
        const float left = side < 0 ? date_middle - arrow - 32 : date_middle + arrow - 12;
        if (tap_area(side < 0 ? "onceki" : "sonraki", ImVec2(left, date_top - 10), ImVec2(44, hit), hovered)) move_days(side);
        chevron(list, ImVec2(date_middle + side * arrow, date_top + line->FontSize / 2 + 1), float(side), 0, hovered ? kAccent : kFaint);
    }
    ImGui::SetNextWindowPos(corner ? ImVec2(broad ? edge : 8, height + 4) : ImVec2(middle, height + 4), 0, ImVec2(corner ? 0 : 0.5f, 0));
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
    const double length = day.end - day.start;
    std::vector<std::pair<float, ImU32>> stops;
    const ImU32 night = IM_COL32(35, 42, 56, 255), glow = IM_COL32(172, 124, 88, 255), light = IM_COL32(124, 146, 166, 255);
    auto add = [&](const SunEvent& event, double shift, ImU32 color) {
        if (event.status == EventStatus::Occurs) {
            float previous = stops.empty() ? 0 : stops.back().first;
            stops.push_back({std::clamp(float((event.time + shift - day.start) / length), previous, 1.0f), color});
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
        // Yazın kuzeyde akşam ve yatsı gece yarısını aşar, günün başı hâlâ dünün vaktidir; imsak da ondan önce girebilir.
        auto late = [&](double time) { return std::max(day.start, time - kDay); };
        const double starts[] = {day.start, late(t.isfirar), late(t.aksam), late(t.yatsi), t.imsak, t.gunes, t.israk, t.istiva, t.ogle, t.ikindi, t.isfirar, t.aksam, t.yatsi, t.imsak + kDay, day.end};
        auto position = [&](double time) { return corner.x + width * float(std::clamp((time - day.start) / length, 0.0, 1.0)); };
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
            float x = float(((*day.diyanet).*prayer.time - day.start) / length);
            if (x >= 0 && x <= 1) {  // vakitler çubuğu böler
                const float cut = std::round(corner.x + x * width);
                list->AddRectFilled(ImVec2(cut - 1, corner.y), ImVec2(cut + 1, corner.y + height), kInk);
            }
        }
    }
    if (const Eclipse* e = todays_eclipse(); e && e->visible) {  // altında tutulmanın süresi ve en büyük anı
        auto position = [&](double time) { return corner.x + width * float(std::clamp((time - day.start) / length, 0.0, 1.0)); };
        const float top = corner.y + height + 4, from = position(e->from), to = std::max(position(e->to), from + 3);
        list->AddRectFilled(ImVec2(from, top), ImVec2(to, top + 3), eclipse_color(*e), 1.5f);
        if (e->peak >= day.start && e->peak < day.end) {
            const ImVec2 peak(position(e->peak), top + 1.5f);
            list->AddCircleFilled(peak, 4, kInk, 16), list->AddCircleFilled(peak, 2.6f, kText, 16);
        }
        if (layout.roomy) {
            const std::string name = std::string(eclipse_title(*e)) + "  " + clock_text(e->from) + " – " + clock_text(e->to);
            const float half = text_width(fonts.small, name) / 2;
            text(list, fonts.small, ImVec2(std::clamp((from + to) / 2, corner.x + half, corner.x + width - half), top + 9), eclipse_color(*e), name, 0.5f);
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(corner.x, corner.y - 14));
    ImGui::InvisibleButton("zaman", ImVec2(width, height + 28));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (ImGui::IsItemActive()) {
        double fraction = std::clamp((ImGui::GetIO().MousePos.x - corner.x) / width, 0.0f, 1.0f);
        wanted.time = day.start + std::min(std::floor(fraction * length / 60) * 60, length - 60);
        live = false;
    }
    float x = corner.x + float((selected_time - day.start) / length) * width;
    list->AddCircleFilled(ImVec2(x, corner.y + height / 2), 10, kInk, 32);
    list->AddCircleFilled(ImVec2(x, corner.y + height / 2), 6.5f, live ? kAccent : kText, 32);

    std::string clock = clock_text(selected_time, live);
    float center = std::clamp(x, corner.x + 44, corner.x + width - 44);
    ImFont* const font = layout.roomy ? fonts.medium : fonts.body;
    text(list, font, ImVec2(center, corner.y - 13 - font->FontSize), kText, clock, 0.5f);
    if (!live) {  // yalnız başka bir ana bakılırken
        float left = center > corner.x + width - 130 ? center - 110 - (font->FontSize - 19) * 2 : center + 34 + (font->FontSize - 19);
        bool hovered;
        if (tap_area("simdi", ImVec2(left, corner.y - 42), ImVec2(76, 28), hovered)) live = true;
        text(list, fonts.body, ImVec2(left + 38, corner.y - 32), hovered ? kText : kAccent, "Şimdi", 0.5f);
    }
}

// --- Alarmlar ---

constexpr double kChosenTime = 5;   // dokunulmayan seçim bu kadar saniye sonra kalkar
constexpr int kUsualAlarm = 15;     // yeni alarm bu kadar dakika kala
constexpr float kReach = 22;        // işarete bu kadar yakın basılabilir
constexpr float kLeastStep = 4;     // sürüklerken 5 dakikanın en az genişliği; uzun vakitte işaret parmaktan yavaş gider

// Alarmların kurulduğu açık satır
struct Editor {
    int prayer = -1;       // açık vakit; -1 hiçbiri
    int chosen = -1;       // seçili alarm (AlarmEdge); sürüklenebilir, yanında kaldırma düğmesi vardır
    int pressed = -1;      // parmağın altındaki: AlarmEdge, kCrossPressed veya -1
    bool dragging = false;
    float press_x = 0;
    int press_minutes = 0;
    double touched = 0;    // son dokunma, ImGui saati
    std::array<std::array<int, 3>, 6> removed{};  // kaldırılan alarmın süresi, yeniden eklenirse; 0 ise kUsualAlarm
} editor;
constexpr int kCrossPressed = 100, kSoundPressed = 101;

// Alarmın sesinin seçildiği panel
struct SoundPanel {
    bool open = false, shown = false;  // istendi; ekranda duruyor
    int prayer = 0;
    AlarmEdge edge = AlarmEdge::Enter;
    float beside = 0, level = 0;  // geniş pencerede satırın sağı ve üstü
    std::string playing, error;   // dinlenen ses; son hata
    bool picking = false;         // sistemin dosya seçicisi açık
    std::vector<std::string> own; // eklenmiş sesler
    float scroll = 0, press_y = 0, press_scroll = 0;
    float speed = 0;              // parmak kalkınca liste bu hızla kayar, saniyede dp
    bool pressed = false, moved = false;  // parmak listede; liste onunla kaydı
    // Eklenecek sesin listesi: telefonda bütün sesler (`folder` boş), bilgisayarda gezilen klasör
    bool browsing = false;
    std::vector<ListedSound> listed;
    std::filesystem::path folder;
    std::vector<std::filesystem::path> folders, files;
} sound_panel;
Host sound_host;  // yalnız ses işlevleri kullanılır

// Satırdaki vaktin günü ve süresi; geceleyin süren veya sıradaki vakit komşu günün olabilir.
struct RowTimes {
    double start, end;
    const PrayerTimes* day;
    const std::optional<PrayerTimes>* tomorrow;
};

bool warns(int prayer, AlarmEdge edge) { return prayer == 1 || edge == AlarmEdge::Kerahat; }  // kerahatin alarmı kırmızıdır

// Alarmın işareti: kurulu alarmda içi dolu bir haptır ve ne kadar kala çalacağını yazar, "25" dakika, "4:05" saat.
// Alarm eklenecek yerde `minutes` eksidir; hap boştur, ortasında artı durur.
struct MarkLook {
    ImFont* font;
    std::string label;
    float width, height;
};
// `tight` büyüdükçe yazı küçülür, hap daralır.
MarkLook mark_look(float height, int minutes, int tight = 0) {
    ImFont* const sizes[] = {fonts.chosen_mark, fonts.mark, fonts.long_mark, fonts.least_mark, fonts.tiny_mark};
    const int first = height >= 21 ? 0 : height >= 17 ? 1 : height >= 14.5f ? 2 : height >= 13 ? 3 : 4;
    MarkLook look{sizes[std::min(4, first + tight)], minutes < 0 ? "" : minutes < 60 ? std::to_string(minutes) : format("%d:%02d", minutes / 60, minutes % 60), 1.4f * height, height};
    if (minutes >= 0) look.width = std::max(look.width, text_width(look.font, look.label) + 2 * (tight > 0 ? 3.5f : 0.3f * height));
    return look;
}

// `top` üst ucunun ortası
void draw_mark(ImDrawList* list, float x, float top, const MarkLook& look, ImU32 color) {
    const float radius = look.height / 2, straight = look.width / 2 - radius, middle = top + radius, quarter = 1.57079633f;
    list->PathArcTo(ImVec2(x + straight, middle), radius, -quarter, quarter, 20);
    list->PathArcTo(ImVec2(x - straight, middle), radius, quarter, 3 * quarter, 20);
    if (look.label.empty()) {
        list->PathStroke(color, ImDrawFlags_Closed, 1.4f);
        list->AddRectFilled(ImVec2(x - 4.5f, middle - 0.7f), ImVec2(x + 4.5f, middle + 0.7f), color);
        list->AddRectFilled(ImVec2(x - 0.7f, middle - 4.5f), ImVec2(x + 0.7f, middle + 4.5f), color);
        return;
    }
    list->PathFillConvex(color);
    if (look.height < 9) return;  // çok alçak pencerede başka satır açıkken yazı sığmaz
    const ImFontGlyph* const digit = look.font->FindGlyph('0');
    const ImVec2 at(std::round(x - text_width(look.font, look.label) / 2), std::round(middle - (digit->Y0 + digit->Y1) / 2));
    list->AddText(look.font, look.font->FontSize, at, IM_COL32_BLACK, look.label.c_str());
}

ImU32 mark_color(int prayer, AlarmEdge edge, bool chosen) {
    if (warns(prayer, edge)) return chosen ? IM_COL32(255, 160, 146, 255) : IM_COL32(244, 122, 108, 255);
    return chosen ? IM_COL32(252, 226, 172, 255) : kAccent;
}

// Alarmın çubuktaki yerini gösteren ince çizgi; işarete uzanır.
void draw_tick(ImDrawList* list, float x, float top, float height, ImU32 color) {
    list->AddRectFilled(ImVec2(std::round(x) - 0.75f, top), ImVec2(std::round(x) + 0.75f, top + height), color);
}

// Satırda alarm kurulabilen anlar; o gün olmayan (kutupta kerahat) yoktur.
struct AlarmPoint {
    AlarmEdge edge;
    AlarmSpan span;
};
std::vector<AlarmPoint> alarm_points(const RowTimes& row, int prayer) {
    std::vector<AlarmPoint> points;
    for (const AlarmEdge edge : kAlarmEdges) {
        if (const auto span = alarm_span(*row.day, *row.tomorrow, prayer, edge)) points.push_back({edge, *span});
    }
    return points;
}

// Satırın çubuğu. Girişin alarmı vakitten önceye düşer: çubuğun soluna `limit` dakika noktalı olarak eklenir, böylece
// alarm önceki vaktin satırına karışmaz. Vaktin girdiği yerdeki çizgi çubuğun `below` altına iner.
struct Track {
    double start, end;
    float bar, right, lead;  // çubuğun iki ucu ve solundaki noktalı yerin genişliği
    int limit;               // noktalı yerin süresi, dakika
    float at(double when) const {
        if (when < start) return bar - lead * float((start - when) / (60 * limit));
        return bar + (right - bar) * float(std::min(1.0, (when - start) / (end - start)));
    }
};
template <class Bar>
Track draw_track(ImDrawList* list, const RowTimes& row, float left, float right, float top, float thick, float lead, int limit, float below, Bar draw_bar) {
    const float start = std::round(left + lead);
    draw_bar(start);
    if (lead > 0) {
        for (int i = 0; 6 + 7 * i < int(lead); ++i) {
            const float x = start - 6 - 7 * float(i);
            list->AddRectFilled(ImVec2(std::max(left, x - 3.5f), top), ImVec2(x, top + thick), (kAccent & 0x00FFFFFF) | 110u << IM_COL32_A_SHIFT);
        }
        list->AddRectFilled(ImVec2(start - 2, top - 4), ImVec2(start, top + thick + below), kText);
    }
    return {row.start, row.end, start, right, lead, limit};
}

constexpr float kRowPad = 3;      // alarmlı satırda saatin rakamlarının üstündeki boşluk
constexpr float kClosedTick = 1;  // kapalı satırda işaretin çubuğa uzaklığı
// Kapalı satırın çubuğu ve kurulu alarmları; `height` işaretlerin boyudur, yan yana sığmazlarsa daralırlar. Farenin
// altındaki işaretin alarmını döner.
template <class Bar>
std::optional<AlarmEdge> show_marks(ImDrawList* list, const RowTimes& row, int prayer, float left, float right, float top, float thick, float height, float overhang, Bar draw_bar) {
    // Noktalı yer burada ölçekli değildir: kısa bir parçadır, girişin alarmı hep ortasında durur.
    const int before = alarms.at(prayer, AlarmEdge::Enter);
    const Track track = draw_track(list, row, left, right, top, thick, before > 0 ? std::min(kClosedLead, (right - left) / 4) : 0, 2 * before, 0, draw_bar);
    std::vector<AlarmPoint> points = alarm_points(row, prayer);
    points.erase(std::remove_if(points.begin(), points.end(), [&](const AlarmPoint& point) { return alarms.at(prayer, point.edge) < 0; }), points.end());
    std::vector<MarkLook> looks;
    for (int tight = 0; tight < 5; ++tight) {
        looks.clear();
        float wide = -kMarkGap;
        for (const AlarmPoint& point : points) looks.push_back(mark_look(height, alarms.at(prayer, point.edge), tight)), wide += looks.back().width + kMarkGap;
        if (wide <= right - left + 2 * overhang) break;
    }
    std::vector<AlarmMark> marks;
    for (std::size_t i = 0; i < points.size(); ++i) marks.push_back({track.at(points[i].span.at(alarms.at(prayer, points[i].edge))), looks[i].width});
    const Marks placed = place_marks(marks, -1, 0, left - overhang, right + overhang, kMarkGap);
    const float under = top + thick;
    std::optional<AlarmEdge> touched;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const ImU32 color = mark_color(prayer, points[i].edge, false);
        draw_tick(list, marks[i].at, under, kClosedTick, color);
        draw_mark(list, placed.centers[i], under + kClosedTick, looks[i], color);
        if (near_mouse(ImVec2(placed.centers[i], under + kClosedTick + height / 2), looks[i].width * 0.6f)) touched = points[i].edge;
    }
    return touched;
}

const char* alarm_name(int prayer, AlarmEdge edge) {
    if (edge == AlarmEdge::Enter) return "Girişine alarm";
    if (edge == AlarmEdge::Kerahat) return prayer == 1 ? "Öğle kerahatine alarm" : "Kerahatine alarm";
    return prayer == 1 ? "Kerahatin bitişine alarm" : "Çıkışına alarm";
}

void open_sound_panel(int prayer, AlarmEdge edge, float beside, float level) {
    sound_panel = {};
    sound_panel.open = true, sound_panel.prayer = prayer, sound_panel.edge = edge, sound_panel.beside = beside, sound_panel.level = level;
    sound_panel.own = own_sounds(settings_folder);
}

void draw_note(ImDrawList* list, ImVec2 center, ImU32 color) {
    list->AddEllipseFilled(ImVec2(center.x - 2.2f, center.y + 3.8f), ImVec2(3.1f, 2.4f), color, -0.35f, 20);
    list->AddRectFilled(ImVec2(center.x - 0.1f, center.y - 6), ImVec2(center.x + 1.3f, center.y + 3.6f), color);
    list->AddBezierCubic(ImVec2(center.x + 0.6f, center.y - 5.6f), ImVec2(center.x + 1.5f, center.y - 2.8f), ImVec2(center.x + 5.4f, center.y - 2.6f),
                         ImVec2(center.x + 4, center.y + 1.2f), color, 1.6f);
}

constexpr float kOpenTick = 3, kOpenBelow = kOpenTick + kChosenMark + 2;  // açık satırda çubuğun altı

// Açık satırın çubuğu, işaretleri ve dokunmaları. Satırın kendi düğmesi az önce konmuş olmalıdır. `top` çubuğun üstü,
// `draw_bar(sol)` çubuğu oradan sağ uca çizer.
template <class Bar>
void show_open_marks(ImDrawList* list, const RowTimes& row, float left, float right, float top, float thick, Bar draw_bar) {
    const int prayer = editor.prayer;
    const bool active = ImGui::IsItemActive(), pressed = ImGui::IsItemActivated(), released = ImGui::IsItemDeactivated(), hovered = ImGui::IsItemHovered();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const double time = ImGui::GetTime();

    const int before = alarm_limit(prayer, AlarmEdge::Enter);
    const Track track = draw_track(list, row, left, right, top, thick, alarms.at(prayer, AlarmEdge::Enter) >= 0 ? lead_width(right - left, before) : 0, before, 4, draw_bar);
    const std::vector<AlarmPoint> points = alarm_points(row, prayer);
    std::vector<AlarmMark> marks;
    std::vector<MarkLook> looks;
    int chosen = -1;
    if (sound_panel.open) editor.touched = time;
    if (editor.chosen >= 0 && !active && time - editor.touched > kChosenTime) editor.chosen = -1;
    for (const auto& [edge, span] : points) {
        const int minutes = alarms.at(prayer, edge);
        if (int(edge) == editor.chosen) chosen = int(marks.size());
        looks.push_back(mark_look(int(edge) == editor.chosen ? kChosenMark : kOpenMark, minutes));
        marks.push_back({track.at(minutes < 0 ? span.to : span.at(minutes)), looks.back().width});
    }
    if (chosen < 0) editor.chosen = -1;  // o gün böyle bir an yok
    const Marks placed = place_marks(marks, chosen, editor.dragging ? 0 : kTools, left - kMarkOverhang, right + kMarkOverhang, kMarkGap);

    const float under = top + thick, middle = under + kOpenTick + kChosenMark / 2;
    const float note_x = placed.tools - (kTools - kCross) / 2, cross_x = placed.tools + (kTools - kCross) / 2;
    int near = -1;  // farenin altındaki: AlarmEdge, kCrossPressed, kSoundPressed veya -1
    if (!sound_panel.open && mouse.y > top - 4 && mouse.y < under + kOpenBelow + 10) {
        float least = kReach;
        auto closer = [&](float x, int which) {
            if (const float away = std::fabs(mouse.x - x); away < least) least = away, near = which;
        };
        for (std::size_t i = 0; i < points.size(); ++i) closer(placed.centers[i], int(points[i].edge));
        if (chosen >= 0 && !editor.dragging) closer(note_x, kSoundPressed), closer(cross_x, kCrossPressed);
    }

    if (active || (hovered && (ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0))) editor.touched = time;
    if (pressed) editor.pressed = near, editor.press_x = mouse.x, editor.touched = time;
    if (pressed && near >= 0 && near == editor.chosen) editor.press_minutes = alarms.at(prayer, AlarmEdge(near));
    if (active && chosen >= 0 && editor.pressed == editor.chosen) {  // yalnız seçili işaret sürüklenir
        if (std::fabs(mouse.x - editor.press_x) > 4) editor.dragging = true;
        if (editor.dragging) {
            const AlarmPoint& point = points[std::size_t(chosen)];
            const float minute = point.edge == AlarmEdge::Enter ? track.lead / float(track.limit) : (right - track.bar) / float((row.end - row.start) / 60);
            const int limit = std::min(alarm_limit(prayer, point.edge), int((point.span.to - point.span.from) / 60)) / 5 * 5;
            const int moved = int(std::lround((editor.press_x - mouse.x) / std::max(kLeastStep, 5 * minute))) * 5;
            alarms.at(prayer, point.edge) = std::clamp(editor.press_minutes + moved, 0, limit);
            editor.touched = time;
        }
    }
    if (released) {
        editor.touched = time;
        if (editor.dragging) {
            if (alarms.at(prayer, AlarmEdge(editor.chosen)) != editor.press_minutes) save_alarm_settings();
        } else if (near != editor.pressed || !hovered) {
            // başka yerde bırakıldı: vazgeçti
        } else if (near == kCrossPressed && chosen >= 0) {
            const AlarmEdge edge = points[std::size_t(chosen)].edge;
            int& minutes = alarms.at(prayer, edge);
            editor.removed[std::size_t(prayer)][std::size_t(edge)] = minutes, minutes = Alarms::kOff;
            editor.chosen = -1, forget_touch(), save_alarm_settings();
        } else if (near == kSoundPressed && chosen >= 0) {
            open_sound_panel(prayer, AlarmEdge(editor.chosen), right + layout.inset + 14, top);
            forget_touch();
        } else if (near >= 0 && near <= int(AlarmEdge::Exit)) {
            if (int& minutes = alarms.at(prayer, AlarmEdge(near)); minutes < 0) {
                const int before = editor.removed[std::size_t(prayer)][std::size_t(near)];
                minutes = before > 0 ? before : kUsualAlarm;
                save_alarm_settings();
            }
            editor.chosen = near;
        } else if (editor.chosen >= 0) {
            editor.chosen = -1;
        } else {
            editor.prayer = -1, forget_touch();
        }
        editor.dragging = false, editor.pressed = -1;
    }

    for (std::size_t i = 0; i < points.size(); ++i) {
        const AlarmEdge edge = points[i].edge;
        const int minutes = alarms.at(prayer, edge);
        const bool bright = int(i) == chosen || (near == int(edge) && !touching());
        const ImU32 color = mark_color(prayer, edge, bright);
        if (minutes >= 0) draw_tick(list, marks[i].at, under, kOpenTick, color);
        draw_mark(list, placed.centers[i], under + kOpenTick, looks[i], minutes < 0 && !bright ? kFaint : color);
    }
    if (chosen >= 0 && !editor.dragging) {
        const ImVec2 note(std::round(note_x), std::round(middle)), center(std::round(cross_x), note.y);
        const bool on = sound_panel.open || (near == kSoundPressed && !touching()), lit = near == kCrossPressed && !touching();
        list->AddCircleFilled(note, kCross / 2 + 1, on ? kAccent : kSurface, 32);
        list->AddCircle(note, kCross / 2 + 1, kAccent, 32);
        draw_note(list, note, on ? kInk : kAccent);
        list->AddCircleFilled(center, kCross / 2 - 1, kSurface, 24);
        list->AddCircle(center, kCross / 2 - 1, lit ? kText : kFaint, 24);
        for (const float side : {-1.0f, 1.0f}) list->AddLine(ImVec2(center.x - 3.5f, center.y - 3.5f * side), ImVec2(center.x + 3.5f, center.y + 3.5f * side), kText, 1.5f);
    }
    if (!hovered || touching() || near < 0) return;
    ImGui::SetMouseCursor(near == editor.chosen ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
    if (active) return;
    if (near == kCrossPressed) return tooltip("Alarmı kaldır", {});
    if (near == kSoundPressed) return tooltip("Alarm sesi", {{"Seçili", sound_title(alarms.sound(prayer, AlarmEdge(editor.chosen)).name)}});
    if (const int minutes = alarms.at(prayer, AlarmEdge(near)); near != editor.chosen) {
        for (const AlarmPoint& point : points) {
            if (int(point.edge) == near) tooltip(alarm_name(prayer, point.edge), minutes < 0 ? std::vector<Row>{} : std::vector<Row>{{"Çalar", clock_text(point.span.at(minutes))}});
        }
    }
}

float list_growth = 0;  // açık satır yüzünden vakit listesinin aşağı uzaması

void show_prayers(ImDrawList* list, ImVec2 corner, float width) {
    list_growth = 0;
    if (!day.diyanet) {
        editor.prayer = editor.chosen = -1;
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
    // Yüksek enlemde gece yarısından sonra da dünün ikindisi sürebilir.
    const bool still_yesterday = day.yesterday && selected_time < day.yesterday->aksam;
    for (const Kerahat& k : still_yesterday ? kerahats_of(*day.yesterday) : kerahats) {
        if (k.to <= k.from) continue;  // kutup yazında güneş hep yüksektir
        if (selected_time >= k.from && selected_time < k.to) in_kerahat = true, kerahat = "Kerahat " + duration_text(k.to - selected_time);
        else if (k.from != times.gunes && selected_time < k.from && k.from - selected_time <= kKerahatWarning) kerahat = "kerahate " + duration_text(k.from - selected_time);
    }
    if (text_width(fonts.small, kerahat) > width / layout.columns - 8) kerahat.erase(0, kerahat.find(' ') + 1);  // dar hücrede yalnız süre
    // Vaktin çubuğu: başından bir sonraki vakte kadar. Kerahatin yeri baştan soluk kırmızıdır, çubuk oraya
    // gelince parlak kırmızı dolar. Vakitler görünümünde çubuk haritadaki rengi alır, onun anahtarı olur.
    auto row_times = [&](int i) {
        const std::optional<PrayerTimes> *of = &day.diyanet, *after = &day.tomorrow;
        static const std::optional<PrayerTimes> unknown;
        if (i != current) return RowTimes{times.*kPrayers[i].time, i < 5 ? times.*kPrayers[i + 1].time : day.tomorrow ? day.tomorrow->imsak : NAN, &**of, after};
        if (day.yesterday && (*day.yesterday).*kPrayers[i].time == current_time) of = &day.yesterday, after = &day.diyanet;
        else if (day.tomorrow && (*day.tomorrow).*kPrayers[i].time == current_time) of = &day.tomorrow, after = &unknown;
        return RowTimes{current_time, next_time, &**of, after};
    };
    auto bar = [&](int i, ImVec2 low, float length, float height = 4) {
        const RowTimes row = row_times(i);
        const double start = row.start, end = row.end;
        if (!(end > start)) return;
        const bool past = selected_time >= end;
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
    const float column = width / layout.columns, gap = layout.broad() ? 0 : 3;
    const bool rows_only = layout.columns == 1;  // liste: ad solda, saat sağda
    // Alarm kurulan vakit listede yerinde uzar, öbürleri biraz kısalır; şeritte bütün hücrelerin yerini alır.
    const float whole = layout.cell * 6 / layout.columns;
    if (editor.prayer >= 0 && !sound_panel.open && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        if (mouse.x < corner.x || mouse.x > corner.x + width || mouse.y < corner.y - 8 || mouse.y > corner.y + whole + 8) editor.prayer = -1;
    }
    if (editor.prayer < 0) editor.chosen = -1, editor.dragging = false;
    const int open = editor.prayer;
    const bool alone = open >= 0 && !rows_only;
    const bool big = fonts.clock && layout.broad() && layout.cell >= 100 && layout.column >= 350;
    ImFont* const row_clock = !layout.broad() ? fonts.large : big ? fonts.clock : layout.cell >= 66 && layout.column >= 300 ? fonts.huge : layout.cell >= kLowCell ? fonts.title : fonts.large;
    const float thick = big ? 6 : 4, under_clock = layout.broad() ? 8 : 1;  // çubuğun kalınlığı ve saate uzaklığı
    const bool roomy = layout.broad() && layout.cell >= kLowCell;
    const float under_open = roomy ? under_clock : 1, needed = row_clock->FontSize + under_open + thick + kOpenBelow + (big ? 20 : roomy ? 4 : 0);
    const float content = row_clock->FontSize + thick, mark_most = big ? 25 : kClosedMark;
    ImFont* const row_name = !roomy ? fonts.body : big ? fonts.name : fonts.large;
    // Alarmlı satırda çubuk, rakamların ve adın altına olabildiğince yaklaşır; işaret kalan yere sığar.
    const ImFontGlyph* const digit = row_clock->FindGlyph('0');
    const float close = std::max(digit->Y1 + 3, (row_clock->FontSize + row_name->FontSize) / 2 - 0.5f);  // çubuğun saatin üstüne uzaklığı
    const float beside = kRowPad - digit->Y0 + close + thick + kClosedTick + 1;  // satırda işaret dışındakiler
    // Listede açık satır ile alarmlı satırlar gereken yeri alır, kalanı öbürleri paylaşır; yetmezse işaretler küçülür.
    std::array<float, 6> heights;
    heights.fill(layout.cell);
    float borrowed = 0;
    if (rows_only) {
        const float least = content + under_clock + 6, most = beside + mark_most + 2;
        std::array<float, 6> wanted{};
        float fixed = 0, plain = 0, marked = 0;
        for (int i = 0; i < 6; ++i) {
            wanted[std::size_t(i)] = i == open ? needed + 2 : alarm_rows[std::size_t(i)] ? most : 0;
            if (i == open) fixed = wanted[std::size_t(i)];
            else (wanted[std::size_t(i)] > 0 ? marked : plain) += 1;
        }
        if (open >= 0 || layout.broad()) borrowed = std::clamp(fixed + marked * most + plain * least - 6 * layout.cell, 0.0f, layout.spare);
        const float total = 6 * layout.cell + borrowed, equal = (total - fixed) / std::max(1.0f, marked + plain);
        const float tall = std::max(equal, std::min(most, (total - fixed - plain * least) / std::max(1.0f, marked)));
        for (int i = 0; i < 6; ++i) heights[std::size_t(i)] = i == open ? fixed : wanted[std::size_t(i)] > 0 ? tall : (total - fixed - marked * tall) / plain;
    }
    if (!layout.broad()) list_growth = borrowed;
    float next_top = corner.y - (layout.broad() ? borrowed / 2 : 0);  // dikey ekranda liste aşağı uzar
    for (int i = 0; i < 6; ++i) {
        const int x_index = i % layout.columns, y_index = i / layout.columns;
        // Tek sırada hücreler şeride tam oturur; alt alta dizilince aralarında boşluk kalır.
        const float space = layout.columns == 6 ? 0 : rows_only ? 2 : 6;
        ImVec2 low(corner.x + x_index * column + gap, corner.y + y_index * layout.cell);
        ImVec2 high(corner.x + (x_index + 1) * column - gap, low.y + layout.cell - space);
        if (rows_only) {
            low.y = next_top, high.y = low.y + heights[std::size_t(i)] - space;
            next_top = high.y + space;
        } else if (alone) {
            if (i != open) continue;
            low = ImVec2(corner.x + gap, corner.y), high = ImVec2(corner.x + width - gap, corner.y + whole - space);
            const float excess = std::max(0.0f, high.y - low.y - 110) / 2;  // iki sıralık yerde ortada dursun
            low.y += excess, high.y -= excess;
        }
        bool is_current = i == current, is_next = i == next % 6;
        ImGui::SetCursorScreenPos(low);
        const bool tapped = ImGui::InvisibleButton(kPrayers[i].name, ImVec2(high.x - low.x, high.y - low.y));
        bool hovered = ImGui::IsItemHovered();
        if (is_current || hovered || i == open) list->AddRectFilled(low, high, !is_current ? kHover : in_kerahat ? kKerahatCell : kCurrent, 8);
        float x = (low.x + high.x) / 2;
        double time = times.*kPrayers[i].time;
        const ImU32 name_color = !is_current ? kDim : in_kerahat ? kKerahat : kAccent;
        const ImU32 time_color = !is_current && !is_next && time <= selected_time ? kDim : kText;  // geçenler sönük
        std::string status = is_current ? kerahat : "";
        ImU32 status_color = is_current ? kKerahat : kAccent;
        if (is_next && std::isfinite(next_time)) {
            status = duration_text(next_time - selected_time);
            if (text_width(fonts.small, status + " kaldı") < high.x - low.x) status += " kaldı";
        }
        const char* const warning = i == open && alarms.any() && alarm_warning ? alarm_warning() : nullptr;
        if (warning) status = warning, status_color = kKerahat;
        const RowTimes row = row_times(i);
        const bool known = row.end > row.start;
        std::optional<AlarmEdge> under;  // farenin altındaki işaret
        if (layout.broad() || rows_only || alone) {
            const float inset = layout.broad() ? layout.inset : 14, left = low.x + inset, right = high.x - inset, height = high.y - low.y;
            // İşaretin yeri yalnız alarm kuruluysa ayrılır; artan yerin önce çubuğu saatten uzaklaştırmasına bakılır.
            const bool marked = i != open && alarm_rows[std::size_t(i)];
            const float mark = std::clamp(height - beside, 0.0f, mark_most);
            const float excess = std::max(0.0f, height - beside - mark), drop = marked ? std::min(excess, row_clock->FontSize + under_clock - close) : 0;
            const float to_bar = marked ? close + drop : row_clock->FontSize + (i == open ? under_open : under_clock);
            const float y = low.y + (marked ? kRowPad - digit->Y0 + (excess - drop) / 2 : std::max(0.0f, (height - to_bar - thick - (i == open ? kOpenBelow : 0)) / 2));
            const float middle = y + row_clock->FontSize / 2;
            ImFont *const name = row_name, *const note = big ? fonts.note : layout.broad() ? fonts.body : fonts.small;
            text(list, name, ImVec2(left, middle - name->FontSize / 2), name_color, kPrayers[i].name);
            // Geniş pencerede sıradakine kalan süre üstte iri yazılıdır.
            if (!layout.broad() || is_current || warning) {  // ortada; dar sütunda ad ile saatin arasına sığdığı kadar
                const float from = left + text_width(name, kPrayers[i].name) + 8, to = right - text_width(row_clock, clock_text(time)) - 8;
                ImFont* const font = fitting({note, fonts.small}, status, to - from);
                if (!warning && text_width(font, status) > to - from) status.erase(0, status.find(' ') + 1);
                status = fit(font, status, to - from);
                const float half = text_width(font, status) / 2;
                text(list, font, ImVec2(std::clamp(x, from + half, std::max(from + half, to - half)), middle - font->FontSize / 2), status_color, status, 0.5f);
            }
            text(list, row_clock, ImVec2(right, y), time_color, clock_text(time), 1);
            const float line = y + to_bar;
            auto draw_bar = [&](float from) { bar(i, ImVec2(from, line), right - from, thick); };
            if (i == open && known) show_open_marks(list, row, left, right, line, thick, draw_bar);
            else if (known) under = show_marks(list, row, i, left, right, line, thick, mark, kMarkOverhang, draw_bar);
        } else {
            // Ad, saat, çubuk ve kalan süre 88 birime göre aralıklıdır; basık şeritte sıkışır, uzun hücrede ortalanır.
            // Alarm varsa hücre uzundur (kAlarmCell), kalan süre işaretlerin altına iner.
            const bool marks = std::find(alarm_rows.begin(), alarm_rows.end(), true) != alarm_rows.end();
            const float height = high.y - low.y, whole = marks ? 91 : 88, tight = std::min(1.0f, height / whole), y = low.y + std::max(0.0f, (height - whole) / 2);
            ImFont* font = fitting({fonts.large, fonts.body}, clock_text(time), high.x - low.x);
            text(list, fonts.small, ImVec2(x, y + 2 * tight), name_color, kPrayers[i].name, 0.5f);
            text(list, font, ImVec2(x, y + 19 * tight + (fonts.large->FontSize - font->FontSize) / 2), time_color, clock_text(time), 0.5f);
            const float length = std::min(high.x - low.x - 16, 150.0f), right = x + length / 2, line = y + (marks ? 48 : 51) * tight;
            if (known) show_marks(list, row, i, x - length / 2, right, line, 4, kClosedMark * tight, kCellOverhang, [&](float from) { bar(i, ImVec2(from, line), right - from); });
            text(list, fonts.small, ImVec2(x, y + (marks ? 74 : 69) * tight), status_color, status, 0.5f);
        }
        if (tapped && i != open && known && (mode == Mode::Sky || layout.broad())) {
            editor.prayer = i, editor.chosen = under ? int(*under) : -1;
            editor.touched = ImGui::GetTime(), editor.pressed = -1, editor.dragging = false;
        }
        if (under) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        // İşaretlerle uğraşırken bilgi kutusu çıkmaz.
        if (hovered && !(i == open && (editor.chosen >= 0 || tooltip_open))) {
            const bool estimated = (i == 0 && times.imsak_estimated) || (i == 5 && times.yatsi_estimated);
            const bool chosen = i == 3 ? method.asr != Asr::Evvel  // Diyanet takvimindeki saat değil
                                       : estimated && method.high_latitude != HighLatitude::Diyanet;
            std::vector<Row> rows = {{chosen ? "Vakit" : "Diyanet", clock_text(time)}};
            const Details* details = stage.details();
            const SolarPrayerTimes sky = details ? details->solar : SolarPrayerTimes{};
            const SunEvent event = std::array{sky.imsak, sky.gunes, SunEvent{EventStatus::Occurs, sky.ogle}, sky.ikindi, sky.aksam, sky.yatsi}[i];
            if (!details) {
                rows.push_back({"Gökte", kPending});
                rows.push_back({"Fark", kPending});
            } else if (event.status == EventStatus::Occurs) {
                int seconds = int(std::lround(time - event.time));
                rows.push_back({"Gökte", clock_text(event.time, true)});
                rows.push_back({"Fark", format("%c%d:%02d", seconds < 0 ? '-' : '+', std::abs(seconds) / 60, std::abs(seconds) % 60)});
            } else {
                rows.push_back({"Gökte", "bugün oluşmuyor"});
            }
            if (i >= 1 && i <= 3 && kerahats[i - 1].from < kerahats[i - 1].to) rows.push_back({"Kerahat", clock_text(kerahats[i - 1].from) + " – " + clock_text(kerahats[i - 1].to)});
            if (estimated) rows.push_back({"", method.high_latitude == HighLatitude::Diyanet ? "takdir ile bulundu" : "yüksek enlem yöntemiyle"});
            // Öbür vakitleri örtmez; dar ekranda kenardan taşmaz.
            const float half = std::min(140.0f, layout.display.x / 2);
            const ImVec2 above(std::clamp(x, half, layout.display.x - half), layout.tall() ? low.y - 6 : corner.y - 72);
            if (layout.broad()) ImGui::SetNextWindowPos(ImVec2(high.x + 10, (low.y + high.y) / 2), 0, ImVec2(0, 0.5f));  // sütunun yanında
            else ImGui::SetNextWindowPos(above, 0, ImVec2(0.5f, 1));
            tooltip(kPrayers[i].name, rows);
        }
    }
}

// Büyük pencerede sıradaki vakte kalan süre: rakamlar iri, birimler sönük
void show_remaining(ImDrawList* list, ImVec2 corner) {
    if (!day.diyanet) return;
    const Turn turn = turn_at(*day.diyanet, day.yesterday, day.tomorrow, selected_time);
    if (!std::isfinite(turn.next_time)) return;
    const char* const names[] = {"İmsaka", "Güneşe", "Öğleye", "İkindiye", "Akşama", "Yatsıya"};
    ImFont *const line = layout.roomy ? fonts.medium : fonts.body, *const number = layout.number;
    ImFont* const unit = layout.roomy ? fonts.headline : fonts.large;
    text(list, line, corner, kDim, std::string(names[turn.next % 6]) + " kalan");
    const int minutes = whole_minutes(turn.next_time - selected_time);
    ImVec2 at(corner.x, corner.y + line->FontSize + 6);
    for (const auto& [count, name] : {std::pair{minutes / 60, "saat"}, {minutes % 60, "dakika"}}) {
        if (count == 0 && (minutes >= 60 || name[0] == 's')) continue;  // tam saatte dakika, bir saatten azken saat yazılmaz
        const std::string digits = std::to_string(count);
        text(list, number, at, kText, digits);
        at.x += text_width(number, digits) + 0.18f * number->FontSize;
        text(list, unit, ImVec2(at.x, at.y + number->Ascent - unit->Ascent), kDim, name);
        at.x += text_width(unit, name) + 0.3f * number->FontSize;
    }
}

std::string coordinate_text() {
    return format("%.4f° %c  %.4f° %c", std::fabs(spot.location.latitude), spot.location.latitude < 0 ? 'G' : 'K',
                  std::fabs(spot.location.longitude), spot.location.longitude < 0 ? 'B' : 'D');
}

std::string elevation_text() { return format("%s%ld m", spot.exact_elevation ? "" : "≈", std::lround(spot.location.elevation)); }

// Yer araması
char query[96] = "";
std::string last_query;
std::vector<Place> found;
bool query_replaced = false;  // yazıyı ekran klavyesi değiştirdi
bool search_opened = false;   // bu karede açılıyor

void clear_search() { query[0] = 0, last_query.clear(), found.clear(); }

void open_selection(MapView& map) {
    mode = Mode::Select;
    clear_search(), search_opened = true;
    map.fly_to(wanted.spot.location.latitude, wanted.spot.location.longitude, 28);
}

void toggle_mode(MapView& map) {
    forget_touch();
    if (mode == Mode::Sky) {
        open_selection(map);
    } else {
        if (first_run) remember();  // başka yer seçmeden çıktı: gösterilen kabul edildi, bir daha sorulmaz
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
    ImFont* const font = small ? fonts.body : layout.roomy ? fonts.name : fonts.large;
    const std::string name = fit(font, name_text(spot), room - arrow), more = offset_text() + "  ·  Rakım " + elevation_text();
    const std::string all = more + "  ·  " + coordinate_text();
    // Yer seçilirken koordinat, öbür zaman saat farkı ve rakım öne çıkar; sığarsa hepsi yazılır.
    const std::string last = text_width(fonts.small, all) <= room ? all : mode == Mode::Select ? coordinate_text() : more;
    ImFont* const detail = small ? fonts.small : layout.roomy ? fonts.note : fitting({fonts.body, fonts.small}, spot.detail, room);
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

void draw_info(ImDrawList* list, ImVec2 center, ImU32 color, bool on) {
    if (on) list->AddCircleFilled(center, 8, color, 32);
    else list->AddCircle(center, 7.5f, color, 32, 1.4f);
    const ImU32 letter = on ? kInk : color;
    list->AddCircleFilled(ImVec2(center.x, center.y - 3.4f), 1.2f, letter, 12);
    list->AddRectFilled(ImVec2(center.x - 0.9f, center.y - 1), ImVec2(center.x + 0.9f, center.y + 4.4f), letter);
}

// Mercek: tutulmanın seçili yerden görünüşü ve beş aşaması. Tutulma sürerken seçili anı, öbür zaman en büyük anı gösterir.
void show_eclipse_view(ImDrawList* list, const Eclipse& e, ImVec2 low, ImVec2 size) {
    const float unit = std::min(size.y / kViewHeight, size.x / kViewWidth), radius = 47 * unit, height = kViewHeight * unit;
    ImFont *const head = layout.roomy_cards ? fonts.medium : fonts.body, *const line = layout.roomy_cards ? fonts.note : unit > 1.2f ? fonts.body : fonts.small;
    ImFont* const small = layout.roomy_cards ? fonts.note : fonts.small;
    const ImU32 color = eclipse_color(e);
    const EclipseView* const current = view_from_here(e);
    const EclipseView view = current ? *current : day.eclipse_steps[2].view;

    const ImVec2 center(low.x + 6 * unit + radius, low.y + height / 2);
    list->AddCircleFilled(center, radius, IM_COL32(17, 23, 35, 255), 96);
    if (e.solar) {
        const float disc = 0.42f * radius;
        draw_glow(list, center, disc, kSunColor, 0.6f, 0.98f * radius / disc);
        draw_eclipsed_sun(list, center, disc, view, center, radius);
    } else {
        const float disc = 0.33f * radius, size_of_shadow = float(view.ratio) * disc;
        const ImVec2 shadow = cover_center(center, disc, view);
        if (path_overlap(list, center, radius, shadow, size_of_shadow)) list->PathFillConvex(IM_COL32(58, 30, 30, 170));
        draw_eclipsed_moon(list, center, disc, view);
    }
    list->AddCircle(center, radius, kText, 96, 1.4f);

    const float left = center.x + radius + 12 * unit, right = low.x + size.x;
    float y = low.y + 5 * unit;
    text(list, head, ImVec2(left, y), kText, "Buradan görünüş");
    bool hovered;
    if (tap_area("mercegi kapat", ImVec2(right - 40, low.y), ImVec2(40, 36), hovered)) eclipse_open = false, forget_touch();
    const ImVec2 cross(right - 16, y + head->FontSize / 2 + 1);
    for (int side : {-1, 1}) list->AddLine(ImVec2(cross.x - 5, cross.y - 5 * side), ImVec2(cross.x + 5, cross.y + 5 * side), hovered ? kAccent : kDim, 1.6f);
    y += head->FontSize + 2 * unit;
    const std::string best = e.full() ? e.annular ? "halkalı tutulma" : "tam tutulma" : "en çok " + covered_text(e.covered);
    text(list, line, ImVec2(left, y), color, clock_text(current ? now.time : e.peak) + "  ·  " + (current ? eclipse_status(e) : best));

    const float disc = 10.5f * unit, middle = low.y + 0.56f * height;
    const float first = left + 20 * unit, last = std::min(right - 24 * unit, first + 4 * 60 * unit);
    for (int i = 0; i < 5; ++i) {
        const EclipseStep& step = day.eclipse_steps[i];
        const ImVec2 at(first + (last - first) * float(i) / 4, middle);
        draw_eclipse_icon(list, at, disc, e.solar, step.view);
        const bool full = e.full() && step.time >= e.full_from && step.time <= e.full_to;
        const std::string name = i == 0 ? e.rises ? "doğar" : "başlar" : i == 4 ? e.sets ? "batar" : "biter" : full ? e.annular ? "halka" : "tam" : covered_text(step.view.covered);
        text(list, line, ImVec2(at.x, at.y + disc + 3 * unit), kText, clock_text(step.time), 0.5f);
        text(list, small, ImVec2(at.x, at.y + disc + 3 * unit + line->FontSize), kDim, name, 0.5f);
    }
}

// Tutulma günü, tutulan cismin kartı. Buradan görünüyorsa basılınca merceği açar.
void show_eclipse_card(ImDrawList* list, const Eclipse& e, ImVec2 low, ImVec2 high, float pad, float above, float first, float step) {
    ImFont *const head = layout.roomy_cards ? fonts.medium : fonts.body, *const line = layout.roomy_cards ? fonts.note : fonts.small;
    const float left = low.x + pad, right = high.x - pad, y = low.y + above, room = right - left;
    bool hovered = false;
    if (e.visible && tap_area("tutulma", low, ImVec2(high.x - low.x, high.y - low.y), hovered)) eclipse_open = !eclipse_open, forget_touch();
    if (hovered) list->AddRectFilled(low, high, kHover, 8);
    const ImVec2 icon(left + 9, y + head->FontSize / 2 + 0.5f);
    const EclipseView* const here = view_from_here(e);
    if (now.eclipse) draw_eclipse_icon(list, icon, 8.5f, e.solar, here ? *here : now.eclipse->center);
    else draw_body(list, icon, e.solar ? 6.5f : 8.5f, e.solar);
    std::string value = here ? eclipse_status(e) : "", title = eclipse_title(e);
    const float info = e.visible ? 24 : 0, indent = layout.roomy_cards ? 28 : 24;
    auto fits = [&] { return indent + text_width(head, title) + info + 6 + text_width(head, value) <= room; };
    if (!fits() && here) value = here->covered >= 1 ? "tam" : covered_text(here->covered);
    if (!fits()) title = "Tutulma";
    text(list, head, ImVec2(left + indent, y), eclipse_color(e), title);
    if (e.visible) draw_info(list, ImVec2(left + indent + text_width(head, title) + 15, y + head->FontSize / 2 + 1), eclipse_color(e), eclipse_open);
    text(list, head, ImVec2(right, y), kText, value, 1);
    const std::string full = clock_text(e.full_from) + " – " + clock_text(e.full_to);
    std::string name = e.annular ? "Halkalı tutulma" : "Tam tutulma";
    if (text_width(line, name) + text_width(line, full) + 8 > room) name = e.annular ? "Halkalı" : "Tam";
    using Rows = std::array<std::pair<std::string, std::string>, 3>;
    const Rows rows = !e.visible ? Rows{{{"Buradan görünmez", ""}, {"Başlangıç", clock_text(e.start)}, {"Bitiş", clock_text(e.end)}}}
                                 : Rows{{{e.rises ? "Doğuşta" : "Başlangıç", clock_text(e.from)},
                                         e.full() ? std::pair{name, full} : std::pair{"En çok " + covered_text(e.covered), clock_text(e.peak)},
                                         {e.sets ? "Batışta" : "Bitiş", clock_text(e.to)}}};
    for (int row = 0; row < 3; ++row) {
        text(list, line, ImVec2(left, y + first + float(row) * step), kDim, rows[row].first);
        text(list, line, ImVec2(right, y + first + float(row) * step), kText, rows[row].second, 1);
    }
}

// Dikey ekranda ve büyük pencerede haritadaki cisimlerin ayrıntısı
void show_cards(ImDrawList* list, ImVec2 corner, float width) {
    const float card = width / 2;
    ImFont *const head = layout.roomy_cards ? fonts.medium : fonts.body, *const line = layout.roomy_cards ? fonts.note : fonts.small;
    const float pad = layout.roomy_cards ? 28 : 12, step = layout.roomy_cards ? 36 : 21, first = layout.roomy_cards ? 50 : 29, above = layout.roomy_cards ? 24 : 9;
    const Details* details = stage.details();
    const Eclipse* const eclipse = todays_eclipse();
    const bool open = eclipse && eclipse->visible && eclipse_open;
    hairline(list, ImVec2(corner.x, corner.y), ImVec2(corner.x + width, corner.y));
    // Mercek yandaki kartın yerine açılır, dar ekranda ikisinin.
    const float tall = std::min(layout.display.y - corner.y - 10, layout.roomy_cards ? 226.0f : layout.cards + 6);
    const bool narrow = card - 2 * pad < kViewWidth * std::max(1.0f, (tall - 4) / kViewHeight);
    if (open && narrow) return show_eclipse_view(list, *eclipse, ImVec2(corner.x, corner.y + 4), ImVec2(width, tall - 4));
    if (open) show_eclipse_view(list, *eclipse, ImVec2(corner.x + (eclipse->solar ? card + pad : pad), corner.y + 4), ImVec2(card - 2 * pad, tall - 4));
    hairline(list, ImVec2(corner.x + card, corner.y + 14), ImVec2(corner.x + card, corner.y + layout.cards - 6));
    for (int i = 0; i < 2; ++i) {
        const ImVec2 low(corner.x + i * card + 2, corner.y + 4), high(low.x + card - 4, corner.y + layout.cards);
        if (eclipse && eclipse->solar == !i) {
            show_eclipse_card(list, *eclipse, low, high, pad, above, first, step);
            continue;
        }
        if (open) continue;
        ImGui::SetCursorScreenPos(low);
        ImGui::InvisibleButton(i ? "ay" : "gunes", ImVec2(high.x - low.x, high.y - low.y));
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) list->AddRectFilled(low, high, kHover, 8);
        const float left = low.x + pad, right = high.x - pad, y = low.y + above;
        const ImVec2 icon(left + 9, y + head->FontSize / 2 + 0.5f);
        if (i) draw_moon(list, icon, 8.5f);
        else draw_sun(list, icon, 6.5f);
        text(list, head, ImVec2(left + 28, y), kText, i ? "Ay" : "Güneş");
        text(list, head, ImVec2(right, y), kText,
             i ? format("%%%.0f", now.phase.illuminated * 100) : format("%.0f°", now.sun.apparent_altitude), 1);
        const std::pair<const char*, std::string> rows[] = {
            {i ? kPhases[int(phase_name(now.phase))] : "Tepe", i ? "" : clock_text(day.sun.transit)},
            {"Doğuş", !i ? event_text(day.sun.sunrise) : details ? event_text(details->moon.rises) : kPending},
            {"Batış", !i ? event_text(day.sun.sunset) : details ? event_text(details->moon.sets) : kPending}};
        for (int row = 0; row < 3; ++row) {
            text(list, line, ImVec2(left, y + first + row * step), kDim, rows[row].first);
            text(list, line, ImVec2(right, y + first + row * step), kText, rows[row].second, 1);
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

// --- Alarm sesi ---

void play_sound(const std::string& name) {
    sound_panel.playing = name, sound_panel.error.clear();
    if (sound_host.play_sound) sound_host.play_sound(name);
}

void browse(const std::filesystem::path& folder) {
    namespace fs = std::filesystem;
    std::vector<fs::path> folders, files;
    std::error_code error;
    for (fs::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error)) {
        std::error_code unreadable;
        if (entry->path().filename().string()[0] == '.') continue;
        if (entry->is_directory(unreadable)) folders.push_back(entry->path());
        else if (sound_like(entry->path())) files.push_back(entry->path());
    }
    if (error) {
        sound_panel.error = "Bu klasör açılamadı";
        return;
    }
    std::sort(folders.begin(), folders.end()), std::sort(files.begin(), files.end());
    sound_panel.folder = folder, sound_panel.folders = std::move(folders), sound_panel.files = std::move(files);
    sound_panel.browsing = true, sound_panel.scroll = 0, sound_panel.error.clear();
}

// Dosya seçildi: kopyalanır, alarmın sesi olur ve dinletilir.
void take_sound(const PickedSound& picked) {
    sound_panel.picking = false;
    if (picked.list) {
        sound_panel.listed = *picked.list;
        sound_panel.browsing = true, sound_panel.scroll = 0, sound_panel.error.clear();
        return;
    }
    if (!picked.file.empty()) {
        if (const std::string name = add_sound(settings_folder, picked.file, picked.title); !name.empty()) {
            alarms.sound(sound_panel.prayer, sound_panel.edge).name = name;
            save_alarm_settings();
            sound_panel.own = own_sounds(settings_folder), sound_panel.browsing = false, sound_panel.scroll = 1e6f;
            return play_sound(name);
        }
    }
    sound_panel.error = picked.file.empty() ? picked.error : "Dosya kopyalanamadı";
}

// Eklenen ses silinir; onu kullanan alarmlar ilk hazır sese döner.
void forget_sound(const std::string& name) {
    if (sound_panel.playing == name) play_sound("");
    sound_panel.error.clear();
    remove_sound(settings_folder, name);
    auto change = [&](Sound& sound) { if (sound.name == name) sound.name = kUsualSound; };
    for (auto& prayer : alarms.sounds) for (Sound& sound : prayer) change(sound);
    if (alarms.common) change(*alarms.common);
    save_alarm_settings();
    sound_panel.own = own_sounds(settings_folder);
}

void draw_cross(ImDrawList* list, ImVec2 center, float size, ImU32 color) {
    for (const float side : {-1.0f, 1.0f}) list->AddLine(ImVec2(center.x - size, center.y - size * side), ImVec2(center.x + size, center.y + size * side), color, 1.6f);
}

constexpr float kSoundRow = 40, kSoundHead = 54, kSoundFoot = 92;

// Panelin kayan kısmı; `y` satırların başladığı yer. Bittiği yeri döner.
float show_sounds(ImDrawList* list, float x, float right, float y) {
    SoundPanel& panel = sound_panel;
    Sound& chosen = alarms.sound(panel.prayer, panel.edge);
    auto heading = [&](const char* name) { text(list, fonts.small, ImVec2(x, y), kAccent, name), y += 24; };
    // Boş yere değil, satıra basıldıysa ve liste parmakla kaymadıysa true.
    auto pressed = [&](const char* name, float left, float width, bool& hovered) { return tap_area(name, ImVec2(left, y), ImVec2(width, kSoundRow), hovered) && !panel.moved; };
    auto row = [&](const std::string& name) {
        ImGui::PushID(name.c_str());
        const bool on = chosen.name == name, playing = panel.playing == name, own = on && name.find(':') != std::string::npos;
        const float middle = y + kSoundRow / 2 - 1, tools = own ? 80 : 44;
        bool hovered, lit, crossed = false;
        if (pressed("sec", x - 8, right - x + 16 - tools, hovered)) {
            if (!panel.playing.empty()) play_sound("");  // seçti: dinlemesi bitti
            if (!on) chosen.name = name, panel.error.clear(), save_alarm_settings();
        }
        if (pressed("dinle", right - 36, 44, lit)) play_sound(playing ? "" : name);
        const bool gone = own && pressed("sil", right - 72, 36, crossed);
        if (on || hovered) list->AddRectFilled(ImVec2(x - 8, y), ImVec2(right + 8, y + kSoundRow - 2), kHover, 8);
        list->AddCircle(ImVec2(x + 8, middle), 7, on ? kAccent : kFaint, 24, 1.6f);
        if (on) list->AddCircleFilled(ImVec2(x + 8, middle), 3.6f, kAccent, 16);
        text(list, fonts.body, ImVec2(x + 28, middle - fonts.body->FontSize / 2), on ? kText : kDim, fit(fonts.body, sound_title(name), right - x - 28 - tools));
        const ImVec2 play(right - 13, middle);
        list->AddCircle(play, 13, playing || lit ? kAccent : kFaint, 32, 1.3f);
        if (playing) for (const float side : {-3.0f, 3.0f}) list->AddRectFilled(ImVec2(play.x + side - 1.5f, middle - 5), ImVec2(play.x + side + 1.5f, middle + 5), kAccent);
        else list->AddTriangleFilled(ImVec2(play.x - 3.5f, middle - 5.5f), ImVec2(play.x + 5.5f, middle), ImVec2(play.x - 3.5f, middle + 5.5f), lit ? kAccent : kText);
        if (own) draw_cross(list, ImVec2(right - 54, middle), 4, crossed ? kText : kDim);
        ImGui::PopID();
        y += kSoundRow;
        if (gone) forget_sound(std::string(name));
    };
    if (panel.browsing) {
        auto entry = [&](const std::filesystem::path& path, const std::string& name, bool folder) {
            if (!ImGui::IsRectVisible(ImVec2(x, y), ImVec2(right, y + kSoundRow))) return y += kSoundRow, false;  // telefonda binlerce ses olabilir
            bool hovered;
            ImGui::PushID(path.c_str());
            const bool taken = pressed("ac", x - 8, right - x + 16, hovered);
            ImGui::PopID();
            if (hovered) list->AddRectFilled(ImVec2(x - 8, y), ImVec2(right + 8, y + kSoundRow - 2), kHover, 8);
            const float middle = y + kSoundRow / 2 - 1;
            if (!folder) draw_note(list, ImVec2(x + 6, middle), kAccent);
            if (name == "..") {  // bir üst klasör; yazı tipinin noktaları burada seçilmeyecek kadar küçüktür
                for (const float dot : {26.0f, 34.0f}) list->AddCircleFilled(ImVec2(x + dot, middle + 3), 2.2f, hovered ? kAccent : kText, 16);
            } else {
                text(list, fonts.body, ImVec2(x + 22, middle - fonts.body->FontSize / 2), folder ? kDim : kText, fit(fonts.body, name, right - x - 44));
                if (folder) chevron(list, ImVec2(right - 6, middle), 1, 0, kFaint);
            }
            y += kSoundRow;
            return taken;
        };
        if (panel.folder.empty()) {
            auto pick = [&](const std::string& address) { panel.picking = true, panel.error.clear(), sound_host.pick_sound(address); };
            if (entry("baska", "Başka yerden seç", true) && !panel.picking) pick("");
            for (const ListedSound& sound : panel.listed) if (entry(sound.address, sound.title, false) && !panel.picking) pick(sound.address);
            if (panel.listed.empty()) text(list, fonts.small, ImVec2(x, y + 8), kFaint, "Telefonda ses dosyası bulunamadı"), y += 34;
            return y;
        }
        const auto folders = panel.folders, files = panel.files;  // seçim listeyi değiştirir
        const std::filesystem::path here = panel.folder;
        if (here.has_relative_path() && entry(here.parent_path(), "..", true)) return browse(here.parent_path()), y;
        for (const auto& path : folders) if (entry(path, path.filename().string(), true)) return browse(path), y;
        for (const auto& path : files) if (entry(path, path.filename().string(), false)) return take_sound({path, path.filename().string(), "", {}}), y;
        if (files.empty()) text(list, fonts.small, ImVec2(x, y + 8), kFaint, "Bu klasörde ses dosyası yok"), y += 34;
        return y;
    }
    heading("Hazır sesler");
    for (const ReadySound& sound : kReadySounds) row(sound.name);
    y += 8, heading("Kendi seslerim");
    for (const std::string& name : std::vector<std::string>(panel.own)) row(name);
    bool hovered;
    y += 4;
    if (pressed("ekle", x, right - x, hovered) && !panel.picking) {
        play_sound(""), panel.press_scroll = panel.scroll;
        if (sound_host.list_sounds) panel.picking = true, sound_host.list_sounds();
        else if (std::filesystem::path music = read_environment("HOME") / "Music"; browse(music), !panel.browsing) browse(read_environment("HOME"));
    }
    list->AddRect(ImVec2(x, y), ImVec2(right, y + 36), hovered ? kAccent : kFaint, 9);
    text(list, fonts.body, ImVec2((x + right) / 2, y + 18 - fonts.body->FontSize / 2), hovered ? kAccent : kText, sound_host.list_sounds ? "+  Telefondan ses ekle" : "+  Dosya ekle", 0.5f);
    return y + 46;
}

// Seçili alarmın sesi: telefonda alttan çıkan, bilgisayarda satırın yanında duran panel.
void show_sound_panel() {
    SoundPanel& panel = sound_panel;
    if (!panel.open) return;
    if (!panel.playing.empty() && sound_host.sound_state) {
        const SoundState state = sound_host.sound_state();
        if (state == SoundState::Failed) panel.error = "Bu ses çalınamadı";
        if (state != SoundState::Playing) panel.playing.clear();
    }
    if (panel.picking && sound_host.picked_sound) if (const auto picked = sound_host.picked_sound()) take_sound(*picked);

    const ImVec2 display = layout.display;
    const bool broad = layout.broad();
    const float rows = panel.browsing ? float(1 + panel.folders.size() + panel.files.size() + panel.listed.size()) * kSoundRow + 34 : 24 + 4 * kSoundRow + 32 + float(panel.own.size()) * kSoundRow + 50;
    const float foot = panel.browsing ? 14 : kSoundFoot, margin = broad ? 20 : 0;
    const float width = broad ? 372 : std::min(display.x, 440.0f), height = std::min({kSoundHead + rows + foot, broad ? 560.0f : display.y, display.y - 2 * margin});
    const ImVec2 low = broad ? ImVec2(panel.beside, std::clamp(panel.level - 120, margin, display.y - margin - height)) : ImVec2(std::floor((display.x - width) / 2), std::floor(display.y - height));
    const ImVec2 high(low.x + width, low.y + height);
    if (!ImGui::IsPopupOpen("ses")) {
        if (panel.shown) {  // dışına basıldı: kapandı
            if (!panel.playing.empty()) play_sound("");
            panel = {}, editor.touched = ImGui::GetTime(), forget_touch();
            return;
        }
        ImGui::OpenPopup("ses");
    }
    ImGui::SetNextWindowPos(low), ImGui::SetNextWindowSize(ImVec2(width, std::ceil(height)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, 0);
    if (ImGui::BeginPopup("ses", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImDrawList* const list = ImGui::GetWindowDrawList();
        const float x = low.x + 20, right = high.x - 20;
        list->PushClipRectFullScreen();
        if (!broad) list->AddRectFilled(ImVec2(0, 0), display, IM_COL32(0, 0, 0, 140));
        list->AddRectFilled(low, ImVec2(high.x, high.y + (broad ? 0 : 20)), kSurface, 14);
        list->AddRect(low, ImVec2(high.x, high.y + (broad ? 0 : 20)), kLine, 14);
        list->PopClipRect();

        // Kayan liste
        const float top = low.y + kSoundHead - 4, bottom = high.y - foot;
        const ImGuiIO& io = ImGui::GetIO();
        const bool inside = io.MousePos.x > low.x && io.MousePos.x < high.x && io.MousePos.y > top && io.MousePos.y < bottom;
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) panel.pressed = inside, panel.moved = panel.speed != 0, panel.speed = 0, panel.press_y = io.MousePos.y, panel.press_scroll = panel.scroll;
        if (panel.pressed && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            if (std::fabs(io.MousePos.y - panel.press_y) > 8) panel.moved = true;
            if (panel.moved) {
                const float to = panel.press_scroll + panel.press_y - io.MousePos.y, step = std::max(io.DeltaTime, 0.001f);
                panel.speed += ((to - panel.scroll) / step - panel.speed) * std::min(1.0f, step * 25);
                panel.scroll = to;
            }
        } else if (panel.speed != 0) {
            panel.scroll += panel.speed * io.DeltaTime, panel.speed *= std::exp(-2.5f * io.DeltaTime);
            if (std::fabs(panel.speed) < 15) panel.speed = 0;
        }
        if (inside) panel.scroll -= io.MouseWheel * kSoundRow;
        const float most = std::max(0.0f, rows - (bottom - top) + 4);
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && (panel.scroll < 0 || panel.scroll > most)) panel.speed = 0;
        panel.scroll = std::clamp(panel.scroll, 0.0f, most);
        ImGui::PushClipRect(ImVec2(low.x, top), ImVec2(high.x, bottom), true);
        show_sounds(list, x, right, std::floor(top + 4 - panel.scroll));
        ImGui::PopClipRect();
        if (most > 0) {
            const float whole = bottom - top - 8, bar = std::max(24.0f, whole * (bottom - top) / rows), from = top + 4 + (whole - bar) * std::min(1.0f, panel.scroll / most);
            list->AddRectFilled(ImVec2(high.x - 7, from), ImVec2(high.x - 4, from + bar), kFaint, 1.5f);
        }

        // Başlık
        bool hovered;
        const float middle = low.y + 28;
        if (panel.browsing) {
            if (tap_area("geri", ImVec2(low.x, low.y), ImVec2(44, 50), hovered)) panel.browsing = false, panel.scroll = 1e6f, panel.error.clear();
            chevron(list, ImVec2(x + 5, middle), -1, 0, hovered ? kAccent : kText);
        } else {
            draw_note(list, ImVec2(x + 8, middle), kAccent);
        }
        const std::string title = !panel.browsing ? "Alarm sesi" : panel.folder.empty() ? "Telefondaki sesler" : panel.folder.filename().string();
        text(list, fonts.body, ImVec2(x + 24, middle - fonts.body->FontSize / 2), kText, fit(fonts.body, title, 160));
        const std::string note = !panel.error.empty() ? panel.error : panel.browsing ? "" : alarm_text(panel.prayer, panel.edge, std::max(0, alarms.at(panel.prayer, panel.edge)));
        const float from = x + 24 + std::min(160.0f, text_width(fonts.body, title)) + 12;
        text(list, fonts.small, ImVec2(right - 26, middle - fonts.small->FontSize / 2), panel.error.empty() ? kDim : kKerahat, fit(fonts.small, note, right - 26 - from), 1);
        const bool close = tap_area("kapat", ImVec2(right - 22, low.y), ImVec2(42, 50), hovered) || close_popup;
        draw_cross(list, ImVec2(right - 5, middle), 5, hovered ? kAccent : kDim);

        if (!panel.browsing) {
            float y = bottom + 6;
            hairline(list, ImVec2(x, y), ImVec2(right, y)), y += 8;
            auto toggle = [&](const char* name, bool on) {
                const bool pressed = tap_area(name, ImVec2(x - 8, y), ImVec2(right - x + 16, 34), hovered);
                if (hovered) list->AddRectFilled(ImVec2(x - 8, y), ImVec2(right + 8, y + 34), kHover, 8);
                text(list, fonts.body, ImVec2(x, y + 17 - fonts.body->FontSize / 2), kText, name);
                list->AddRectFilled(ImVec2(right - 40, y + 6), ImVec2(right, y + 28), on ? kAccent : kFaint, 11);
                list->AddCircleFilled(ImVec2(on ? right - 11 : right - 29, y + 17), 8, on ? kInk : kText, 24);
                y += 36;
                return pressed;
            };
            Sound& chosen = alarms.sound(panel.prayer, panel.edge);
            if (toggle("Kapatana kadar çalsın", chosen.endless)) chosen.endless = !chosen.endless, save_alarm_settings();
            if (toggle("Bütün alarmlarda bu ses", alarms.common.has_value())) {
                const Sound sound = alarms.sound(panel.prayer, panel.edge);
                if (alarms.common) alarms.common.reset(), alarms.sound(panel.prayer, panel.edge) = sound;  // öbürleri kendi sesine döner
                else alarms.common = sound;
                save_alarm_settings();
            }
        }
        if (close) ImGui::CloseCurrentPopup();
        panel.shown = true;
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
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
    // Geniş ekranda satırın üstünde, küçük ekranda ortada.
    const bool broad = layout.broad();
    ImGui::SetNextWindowPos(broad ? ImVec2(layout.edge, low.y - 8) : ImVec2(layout.display.x / 2, layout.display.y / 2), 0, broad ? ImVec2(0, 1) : ImVec2(0.5f, 0.5f));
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
    const LabelBox box = settings_button();
    const ImVec2 size(kButton, kButton), low(box.left, box.top);
    begin_panel("ayar", low, size);
    settings_button(ImGui::GetWindowDrawList(), low, size);
    ImGui::End();
}

// Büyük pencere: solda imsakiye, haritanın altında gün çubuğu ile Güneş ve Ay
void show_column(MapView& map) {
    const ImVec2 display = layout.display;
    begin_panel("vakitler", ImVec2(0, layout.remaining), ImVec2(layout.divider, display.y - layout.remaining));
    ImDrawList* list = ImGui::GetWindowDrawList();
    show_remaining(list, ImVec2(layout.edge, layout.remaining));
    show_prayers(list, ImVec2(layout.edge - layout.inset, layout.rows), layout.column + 2 * layout.inset);
    show_place(list, map, ImVec2(layout.edge - 10, layout.place), ImVec2(layout.column + 20, layout.roomy ? 96 : 86));
    show_method(list, ImVec2(layout.edge - 10, display.y - layout.top - 28));
    show_sound_panel();
    ImGui::End();
    if (mode != Mode::Sky || layout.cards == 0) return;
    begin_panel("bilgiler", ImVec2(layout.divider + 1, layout.panel), ImVec2(display.x - layout.divider - 1, display.y - layout.panel));
    list = ImGui::GetWindowDrawList();
    const float left = layout.map_low.x, width = layout.map_width();
    show_timeline(list, ImVec2(left + 10, layout.timeline), width - 20);
    show_cards(list, ImVec2(left, layout.cards_top), width);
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
    } else {
        const float width = display.x - 2 * kMargin;
        show_place(list, map, ImVec2(kMargin - 6, top + 6), ImVec2(width + 12, kPlaceHeight - 14));
        float next = top + kPlaceHeight;
        if (mode == Mode::Sky) {
            show_timeline(list, ImVec2(kMargin + 4, next + 34), width - 8);
            next += kTimelineHeight;
        }
        show_prayers(list, ImVec2(kMargin, next), width);
        next += layout.cell * 6 / layout.columns + list_growth;
        if (layout.cards > 0) show_cards(list, ImVec2(kMargin, next + 4), width);
    }
    show_sound_panel();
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
    const LabelBox box = periods_button();
    const ImVec2 size(box.right - box.left, kButton), low(box.left, box.top);
    begin_panel("renkler", low, size);
    ImDrawList* list = ImGui::GetWindowDrawList();
    bool hovered;
    if (tap_area("vakit renkleri", low, size, hovered)) show_periods = !show_periods, forget_touch();
    draw_button(list, low, ImVec2(low.x + size.x, low.y + size.y), show_periods);
    draw_sunrise(list, ImVec2(low.x + 21, low.y + size.y / 2));
    text(list, fonts.small, ImVec2(low.x + 40, low.y + (size.y - fonts.small->FontSize) / 2), show_periods || hovered ? kAccent : kText, kPeriodsLabel);
    ImGui::End();
}

// Kartları olmayan ekranda tutulmanın düğmesi ve üstünde açılan mercek
void show_eclipse_button() {
    const auto button = eclipse_button();
    if (!button) return;
    const Eclipse& e = *todays_eclipse();
    const ImVec2 low(button->box.left, button->box.top), size(button->box.right - low.x, kButton);
    begin_panel("tutulma", low, size);
    ImDrawList* list = ImGui::GetWindowDrawList();
    bool hovered;
    if (tap_area("tutulma", low, size, hovered)) eclipse_open = !eclipse_open, forget_touch();
    draw_button(list, low, ImVec2(low.x + size.x, low.y + size.y), eclipse_open);
    const ImVec2 icon(low.x + 17, low.y + size.y / 2);
    if (button->icon) draw_eclipse_icon(list, icon, 7, e.solar, day.eclipse_steps[2].view);
    text(list, fonts.small, ImVec2(low.x + (button->icon ? 31.0f : 12.0f), low.y + (size.y - fonts.small->FontSize) / 2), hovered || eclipse_open ? kAccent : kText, button->text);
    draw_info(list, ImVec2(low.x + size.x - 15, low.y + size.y / 2), eclipse_color(e), eclipse_open);
    ImGui::End();
    if (!eclipse_open) return;
    const LabelBox lens = lens_box(button->box);
    const ImVec2 corner(lens.left, lens.top), box(lens.right - lens.left, lens.bottom - lens.top);
    begin_panel("mercek", corner, box);
    list = ImGui::GetWindowDrawList();
    list->AddRectFilled(corner, ImVec2(corner.x + box.x, corner.y + box.y), kSurface, 10);
    list->AddRect(corner, ImVec2(corner.x + box.x, corner.y + box.y), kLine, 10);
    show_eclipse_view(list, e, ImVec2(corner.x + kLensEdge, corner.y + kLensEdge), ImVec2(box.x - 2 * kLensEdge, box.y - 2 * kLensEdge));
    ImGui::End();
}

// Tekerleği olmayan ekranda yakınlaştırma
void show_zoom(MapView& map) {
    const float size = 46, x = layout.map_high.x - size - kMargin, y = layout.panel - 2 * size - 14;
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

void show_search(const Places& places, const World& world, MapView& map) {
    const float margin = layout.broad() ? 18 : kMargin, width = (layout.shape == Layout::Shape::Short ? layout.display.x * 0.56f : layout.map_width()) - 2 * margin;
    const std::size_t limit = std::size_t(std::clamp((layout.panel - layout.map_low.y - margin - 70) / 50, 1.0f, 7.0f));
    if (found.size() > limit) found.resize(limit);
    begin_panel("arama", ImVec2(layout.map_low.x + margin, layout.map_low.y + margin), ImVec2(std::min(430.0f, width), found.empty() ? 52 : 60 + found.size() * 50.0f));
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
    if (search_opened && layout.broad() && !touching()) ImGui::SetKeyboardFocusHere();  // telefonda klavye haritayı kapatmasın
    search_opened = false;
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
    if (chosen) choose_spot(describe(places, world, 0, 0, chosen));
    if (chosen || close) toggle_mode(map);  // adıyla seçildiyse iş bitmiştir; haritadan seçerken açık kalır
    if (query[0] == 0) clear_search();
}

// Çerçevenin köşelerini zeminin rengiyle yuvarlar.
void round_corners(ImDrawList* list, ImVec2 low, ImVec2 high, float radius) {
    const float quarter = 1.57079633f;
    const std::pair<ImVec2, ImVec2> corners[] = {{low, {1, 1}}, {{high.x, low.y}, {-1, 1}}, {high, {-1, -1}}, {{low.x, high.y}, {1, -1}}};
    for (int i = 0; i < 4; ++i) {
        const auto [corner, inward] = corners[i];
        list->PathLineTo(corner);
        list->PathArcTo(ImVec2(corner.x + inward.x * radius, corner.y + inward.y * radius), radius, quarter * float(i + 3), quarter * float(i + 2), 12);
        list->PathFillConvex(kInk);
    }
}

void render(const Places& places, const World& world, MapView& map, Worker& worker) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    if (editor.prayer < 0) {
        for (int i = 0; i < 6; ++i) alarm_rows[std::size_t(i)] = std::any_of(std::begin(kAlarmEdges), std::end(kAlarmEdges), [&](AlarmEdge edge) { return alarms.at(i, edge) >= 0; });
    }
    arrange(display);
    if (mode == Mode::Select && !layout.broad()) editor.prayer = editor.chosen = -1;  // yer seçilirken alarm kurulmaz
    // Tıklanınca panellerin önüne geçmemeli.
    const ImVec2 low = layout.map_low, high = layout.map_high;
    if (layout.broad()) {
        ImDrawList* ground = ImGui::GetBackgroundDrawList();
        ground->AddRectFilled(ImVec2(0, 0), display, kInk);
        hairline(ground, ImVec2(layout.divider, layout.top), ImVec2(layout.divider, display.y - layout.top));
    }
    begin_panel("dunya", low, ImVec2(high.x - low.x, high.y - low.y), ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(low, high, kInk);
    auto click = map.update(ImVec2(low.x, layout.header), ImVec2(high.x, layout.panel), layout.map_latitude, mode == Mode::Select);
    // Kaydırılmış haritayı çift tıklama ya da dokunuş bütün dünyaya döndürür.
    if (mode == Mode::Sky && map.hovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) map.show_world();
    if (click && mode == Mode::Select) {
        choose_spot(describe(places, world, click->latitude, click->longitude, click->place));
    }
    stage.update(worker, double(std::time(nullptr)), map.pixels_per_degree());
    if (const Eclipse* e = todays_eclipse(); !e || !e->visible) eclipse_open = false;
    map.draw_land(list);
    if (mode == Mode::Sky) {
        draw_sky(list, map);
        if (!layout.broad()) draw_shade(list);
    } else {
        map.draw_labels(list, fonts.small, wanted.spot.location);
        draw_pin(list, map, nullptr);
        if (map.hovered() && !touching() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const double latitude = map.mouse_latitude(), longitude = map.mouse_longitude();
            Spot here = describe(places, world, latitude, longitude, {});
            ImGui::PushFont(fonts.small);
            ImGui::SetTooltip("%s\n%s", name_text(here).c_str(), here.detail.c_str());
            ImGui::PopFont();
        }
    }
    if (layout.broad()) round_corners(list, low, high, 12);
    ImGui::End();
    const Mode shown = mode;  // düğme kipi değiştirirse yerleşim bir sonraki karede değişir
    if (shown == Mode::Sky || layout.broad()) show_header();
    if (shown == Mode::Sky) show_periods_button(), show_eclipse_button();
    if (shown == Mode::Sky && !layout.broad()) show_settings_corner();
    if (layout.broad()) show_column(map);
    else if (!layout.typing) show_strip(map);
    if (!layout.typing && layout.shape == Layout::Shape::Short) show_place_corner(map);
    if (shown == Mode::Select) {
        show_search(places, world, map);
        if (!layout.typing && (!layout.broad() || touching()) && found.empty()) show_zoom(map);  // sonuç listesini örtmesin
    }
    close_popup = false;
}

void load_fonts(const std::string& path, float density, bool large) {
    static const ImWchar all[] = {0x20, 0x24F, 0x2B0, 0x36F, 0x400, 0x45F, 0x1E00, 0x1EFF, 0x2010, 0x2044, 0x2248, 0x2248, 0};
    static const ImWchar digits[] = {'0', ':', 0};
    static const ImWchar turkish[] = {0x20, 0x17F, 0x2010, 0x203A, 0x2248, 0x2248, 0};
    const bool found = usable_font(path);
    if (!found) std::fprintf(stderr, "vakit: sistemin yazı tipi okunamadı, ImGui'ninki kullanılıyor\n");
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
    fonts.least_mark = load(10, digits);
    fonts.tiny_mark = load(9, digits);
    fonts.long_mark = load(11, digits);
    fonts.mark = load(13, digits);
    fonts.chosen_mark = load(15, digits);
    fonts.note = fonts.medium = fonts.name = fonts.headline = fonts.clock = fonts.number = nullptr;
    if (!large) return;
    fonts.note = load(22, all);
    fonts.medium = load(27, turkish);
    fonts.name = load(35, all);
    fonts.headline = load(50, turkish);
    fonts.clock = load(66, digits);
    fonts.number = load(96, digits);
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
    alarms_changed = host_.alarms_changed, alarm_warning = host_.alarm_warning;
    sound_host = host_;
    alarms = load_alarms(settings_folder);
    set_style();
    load_fonts(host_.font, host_.density, host_.large_type);
    loading_ = worker_.start([this] {
        zones = ZoneList(std::string(host_.file("data/zones.tsv")));
        data_ = std::make_unique<Data>(host_, worker_);
        restore_spot(data_->places, data_->world);
        stage.open(double(std::time(nullptr)));
        return MapView::paint(data_->world, host_.map_width);
    });
}

App::~App() {  // Android aynı süreçte yeniden başlatabilir
    mode = Mode::Sky, live = true, show_periods = false, calendar_open = settings_open = close_popup = eclipse_open = false;
    clear_search(), search_opened = false, first_run = false, editor = {}, sound_panel = {}, sound_host = {};
    stage.forget();
}

bool App::prepare() {
    if (!arrived(loading_)) return false;
    const std::vector<ImU32> pixels = loading_.get();
    load_gl(host_.gl);
    pack_font_texture();
    data_->map.upload(pixels);
    if (first_run && mode == Mode::Sky) open_selection(data_->map);
    return ready_ = true;
}

void App::lose_graphics() {
    if (!ready_) return;  // daha hiçbir şey yüklenmedi
    ready_ = false;
    loading_ = worker_.start([this] { return MapView::paint(data_->world, host_.map_width); });
}

void App::hide() {
    if (!sound_panel.playing.empty()) play_sound("");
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
    if (sound_panel.browsing) return sound_panel.browsing = false, true;
    if (calendar_open || settings_open || sound_panel.open) return close_popup = true;
    if (editor.prayer >= 0) return editor.prayer = -1, true;
    if (ready_ && mode == Mode::Sky && eclipse_open) return eclipse_open = false, true;
    if (!ready_ || mode != Mode::Select) return false;
    toggle_mode(data_->map);
    return true;
}

double App::wait() {
    if (!ready_) return 0.05;
    // Boştayken yalnız saniye değişince çizilir.
    if (sound_panel.speed != 0) return 0;  // liste kayıyor; parmak durunca hız kendiliğinden söner
    if (busy_ <= 0 && sound_panel.open && (sound_panel.picking || !sound_panel.playing.empty())) return 0.2;  // bitince görünsün
    if (editor.chosen >= 0 && busy_ <= 0) {  // seçim kendiliğinden kalkar
        const double left = editor.touched + kChosenTime - ImGui::GetTime();
        if (left <= 0) return 0;
        if (left < 1) return left + 0.005;
    }
    if (busy_ <= 0 && !data_->map.moving() && !data_->map.painting() && !stage.calculating()) {
        if (stage.detailing()) return 0.1;  // gelince görünsün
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
