#include "map.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

#ifdef __ANDROID__
#include <GLES3/gl3.h>
#else
#include <GLFW/glfw3.h>  // işletim sisteminin GL başlığı
#endif

using namespace vakit;

namespace {

constexpr double kDegree = 0.017453292519943295;  // radyan
constexpr int kDetailWidth = 2160;  // yakındaki kara ve su dokuları; rakım verisi bu kadar ayrıntılı
constexpr int kNightWidth = 1024, kNightHeight = 512;
constexpr int kPeriodsWidth = 1440, kPeriodsHeight = 720;  // bir piksel bir dakika, çeyrek derece
constexpr float kPeriodsVeil = 0.62f;  // altındaki kara ve deniz seçilsin
// Ölçekler piksel / derecedir.
constexpr double kMaximumScale = 800;  // sınır çizgileri daha ayrıntılı değil
constexpr double kProvinceScale = 35, kDistrictScale = 130;  // bundan yakında il, ilçe sınırı görünür
constexpr double kDetailLoadScale = 20;  // yakın harita burada yüklenir ki eşikte hazır olsun
constexpr float kSnapPixels = 12, kDragPixels = 4;  // dp
constexpr float kTouchSnapPixels = 20, kTouchDragPixels = 9;  // parmak titrer
constexpr double kDetailPixels = 0.5;  // çizgilerde bundan küçük girinti çıkıntı atlanır
constexpr ImU32 kLakeColor = IM_COL32(14, 22, 32, 120);
constexpr std::size_t kMaximumLabels = 90;
constexpr int kExaminedLabels = 4000;

struct Color {
    float r, g, b;
};

Color mix(Color a, Color b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

float smooth(float low, float high, float x) {
    x = std::clamp((x - low) / (high - low), 0.0f, 1.0f);
    return x * x * (3 - 2 * x);
}

Color land_color(float elevation, float latitude) {
    static constexpr struct {
        float height;
        Color color;
    } kRamp[] = {{0, {68, 77, 86}},     {300, {79, 87, 94}},     {1000, {97, 101, 104}},
                 {2000, {110, 110, 109}}, {3500, {126, 125, 124}}, {5500, {158, 160, 162}}};
    Color color = kRamp[0].color;
    for (std::size_t i = 1; i < std::size(kRamp); ++i) {
        float t = std::clamp((elevation - kRamp[i - 1].height) / (kRamp[i].height - kRamp[i - 1].height), 0.0f, 1.0f);
        color = mix(color, kRamp[i].color, t);
    }
    float snow_line = 7400 - 98 * std::fabs(latitude);
    return mix(color, {164, 172, 182}, smooth(snow_line, snow_line + 1200, elevation));
}

// Halkaların içini çift-tek kuralıyla satır satır doldurur.
std::vector<bool> fill(const World& world, bool lakes, int width) {
    const int height = width / 2;
    const float cells = width / 360.0f;  // derece başına
    std::vector<std::vector<float>> crossings(height);
    for (const World::Ring& ring : world.rings()) {
        if ((ring.country == World::kLake) != lakes) continue;
        for (std::size_t i = 0, j = ring.points.size() - 1; i < ring.points.size(); j = i++) {
            const auto *a = &ring.points[i], *b = &ring.points[j];
            if (a->latitude < b->latitude) std::swap(a, b);
            // Satır merkezinin enlemi 90 - (satır + 0.5) / cells
            int first = std::max(0, int(std::ceil((90 - a->latitude) * cells - 0.5f)));
            int last = std::min(height - 1, int(std::ceil((90 - b->latitude) * cells - 0.5f)) - 1);
            for (int row = first; row <= last; ++row) {
                float latitude = 90 - (row + 0.5f) / cells;
                float t = (latitude - a->latitude) / (b->latitude - a->latitude);
                crossings[row].push_back(a->longitude + (b->longitude - a->longitude) * t);
            }
        }
    }
    std::vector<bool> inside(std::size_t(width) * height);
    for (int row = 0; row < height; ++row) {
        auto& x = crossings[row];
        std::sort(x.begin(), x.end());
        for (std::size_t i = 0; i + 1 < x.size(); i += 2) {
            int from = std::max(0, int(std::ceil((x[i] + 180) * cells - 0.5f)));
            int to = std::min(width, int(std::ceil((x[i + 1] + 180) * cells - 0.5f)));
            for (int column = from; column < to; ++column) inside[std::size_t(row) * width + column] = true;
        }
    }
    return inside;
}

Color ground_color(const World& world, float latitude, float longitude) {
    // Deniz dibi kıyıdaki karayı gölgelemesin
    auto height = [&](double north, double east) {
        return std::max(0.0f, float(world.elevation(std::clamp(latitude + north, -90.0, 90.0), longitude + east)));
    };
    Color color = land_color(height(0, 0), latitude);
    // Kuzeybatıdan ışık
    float east_metres = 111320 / 3.0f * std::max(0.05f, std::cos(latitude * float(kDegree)));
    float east = (height(0, 1 / 6.0) - height(0, -1 / 6.0)) / east_metres;
    float north = (height(1 / 6.0, 0) - height(-1 / 6.0, 0)) / (111320 / 3.0f);
    float light = std::clamp(1 + 7 * (east - north), 0.7f, 1.25f);
    return {color.r * light, color.g * light, color.b * light};
}

Color water_color(float elevation) {
    return mix({34, 49, 64}, {17, 26, 38}, std::sqrt(std::clamp(-elevation / 6000, 0.0f, 1.0f)));
}

// İşi çekirdeklere dağıtır: her iş parçacığı body(ilk satır, adım) ile kendi satırlarını yapar.
template <class Body>
void in_parallel(Body body) {
    const int count = std::clamp(int(std::thread::hardware_concurrency()), 1, 16);
    std::vector<std::thread> threads;
    for (int i = 0; i < count; ++i) threads.emplace_back(body, i, count);
    for (std::thread& thread : threads) thread.join();
}

// Bütün dünyayı `width` x `width / 2` piksele boyar; color(piksel, enlem, boylam).
template <class Function>
std::vector<ImU32> paint(int width, Function color) {
    const int height = width / 2;
    const float step = 360.0f / width;
    std::vector<ImU32> pixels(std::size_t(width) * height);
    auto rows = [&](int first, int stride) {
        for (int row = first; row < height; row += stride) {
            for (int column = 0; column < width; ++column) {
                std::size_t i = std::size_t(row) * width + column;
                Color c = color(i, 90 - (row + 0.5f) * step, (column + 0.5f) * step - 180);
                auto byte = [](float v) { return int(std::clamp(v, 0.0f, 255.0f)); };
                pixels[i] = IM_COL32(byte(c.r), byte(c.g), byte(c.b), 255);
            }
        }
    };
    in_parallel(rows);
    return pixels;
}

double wrap(double longitude) { return std::remainder(longitude, 360.0); }

}  // namespace

MapView::MapView(const Places& places, const World& world, ReadBorders read_borders)
    : places_(places), world_(world), read_borders_(std::move(read_borders)) {
    positions_.reserve(places.all().size());
    for (const Place& place : places.all()) positions_.emplace_back(float(place.location.longitude), float(place.location.latitude));
}

std::vector<ImU32> MapView::paint(const World& world, int width) {
    const std::vector<bool> land = fill(world, false, width), lake = fill(world, true, width);
    return ::paint(width, [&](std::size_t i, float latitude, float longitude) {
        return lake[i] ? water_color(0) : land[i] ? ground_color(world, latitude, longitude)
                                                  : water_color(float(world.elevation(latitude, longitude)));
    });
}

void MapView::upload(const std::vector<ImU32>& world) {
    world_texture_ = upload_texture(world);
    ground_ = water_ = 0, detail_ = {};  // gerekince yeniden yüklenir
    layer_.forget(), layer_frame_ = {};
    night_ = make_texture(false), periods_ = make_texture(false);
    night_latitude_ = 1e9, periods_ready_ = false;  // yeniden boyansınlar
}

void MapView::release() {
    layer_.release(), layer_frame_ = {};
    if (std::max(view_.scale, target_.scale) >= kDetailLoadScale) return;  // dönünce hemen gerekecek
    delete_texture(ground_), delete_texture(water_);
    detail_ = {};
}

// Yakınlaşılınca sınırları okur, dokuları boyar; bitene dek uzaktan görünüş büyütülür.
void MapView::load_detail() {
    if (detail_loading_.valid()) {
        if (detail_loading_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        detail_ = detail_loading_.get();
        ground_ = upload_texture(detail_.ground), water_ = upload_texture(detail_.water);
        std::vector<ImU32>().swap(detail_.ground), std::vector<ImU32>().swap(detail_.water);
    } else if (!detail_.borders && std::max(view_.scale, target_.scale) >= kDetailLoadScale) {
        detail_loading_ = std::async(std::launch::async, [this] {
            // Yakında kıyı çizgiden kesilir; kara ve su ayrı durur.
            Detail out;
            out.borders = read_borders_();
            out.ground = ::paint(kDetailWidth, [&](std::size_t, float latitude, float longitude) { return ground_color(world_, latitude, longitude); });
            out.water = ::paint(kDetailWidth, [&](std::size_t, float latitude, float longitude) {
                return water_color(float(world_.elevation(latitude, longitude)));
            });
            return out;
        });
    }
}

void MapView::show_world() { whole_world_ = true; }

void MapView::fly_to(double latitude, double longitude, float pixels_per_degree) {
    whole_world_ = false;
    target_ = {latitude, view_.longitude + wrap(longitude - view_.longitude),
               std::max(target_.scale, double(pixels_per_degree))};
}

void MapView::zoom(double factor) {
    whole_world_ = false;
    target_.scale *= factor;
}

void MapView::pinch(ImVec2 center, double ratio, ImVec2 pan) {
    if (view_.scale == 0) return;
    whole_world_ = false;
    // Parmakların altındaki yer parmaklarla birlikte gider.
    const double x = center.x - middle_.x, y = center.y - middle_.y;
    const double longitude = view_.longitude + (x - pan.x) / view_.scale, latitude = view_.latitude - (y - pan.y) / view_.scale;
    view_.scale *= ratio;
    clamp(view_);
    view_.longitude = longitude - x / view_.scale;
    view_.latitude = latitude + y / view_.scale;
    clamp(view_);
    target_ = view_;
}

void MapView::clamp(View& view) const {
    view.scale = std::clamp(view.scale, double(size_.x) / 360, kMaximumScale);
    double edge = std::max(0.0, 90 - area_.y / 2 / view.scale);
    view.latitude = std::clamp(view.latitude, -edge, edge);
}

ImVec2 MapView::screen(double latitude, double longitude) const {
    return ImVec2(middle_.x + float(wrap(longitude - view_.longitude) * view_.scale),
                  middle_.y - float((latitude - view_.latitude) * view_.scale));
}

bool MapView::moving() const {
    double pixels = std::fabs(target_.longitude - view_.longitude) + std::fabs(target_.latitude - view_.latitude);
    return pixels * view_.scale > 0.05 || std::fabs(target_.scale / view_.scale - 1) > 1e-4;
}

double MapView::mouse_latitude() const {
    return std::clamp(view_.latitude - (ImGui::GetIO().MousePos.y - middle_.y) / view_.scale, -90.0, 90.0);
}

double MapView::mouse_longitude() const {
    return wrap(view_.longitude + (ImGui::GetIO().MousePos.x - middle_.x) / view_.scale);
}

std::optional<MapView::Click> MapView::update(ImVec2 center_min, ImVec2 center_max, double latitude, bool cover) {
    ImGuiIO& io = ImGui::GetIO();
    origin_ = ImGui::GetWindowPos(), size_ = ImGui::GetWindowSize();
    middle_ = ImVec2((center_min.x + center_max.x) / 2, (center_min.y + center_max.y) / 2);
    area_ = ImVec2(center_max.x - center_min.x, center_max.y - center_min.y);
    if (view_.scale == 0) view_.scale = size_.x / 360;
    if (whole_world_) target_ = {latitude, view_.longitude - wrap(view_.longitude), 0};

    density_ = std::max(1.0f, io.DisplayFramebufferScale.y);
    const bool touch = io.MouseSource == ImGuiMouseSource_TouchScreen;
    const float drag = touch ? kTouchDragPixels : kDragPixels, snap = touch ? kTouchSnapPixels : kSnapPixels;

    ImGui::SetCursorScreenPos(origin_);
    ImGui::InvisibleButton("harita", size_);
    hovered_ = ImGui::IsItemHovered();
    std::optional<Click> click;
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, drag)) {
        whole_world_ = false;
        view_.longitude -= io.MouseDelta.x / view_.scale;
        view_.latitude += io.MouseDelta.y / view_.scale;
        clamp(view_);
        target_ = view_;
    }
    if (ImGui::IsItemDeactivated() && hovered_ &&
        io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < drag * drag) {
        click = Click{mouse_latitude(), mouse_longitude(), nullptr};
        float best = snap * snap;
        for (const Label& label : labels_) {
            float dx = label.point.x - io.MousePos.x, dy = label.point.y - io.MousePos.y;
            if (dx * dx + dy * dy < best) best = dx * dx + dy * dy, click->place = label.place;
        }
    }
    if (hovered_ && io.MouseWheel != 0) {
        // İmlecin altındaki yer sabit kalır.
        whole_world_ = false;
        double x = (io.MousePos.x - middle_.x), y = (io.MousePos.y - middle_.y);
        double longitude = target_.longitude + x / target_.scale, latitude = target_.latitude - y / target_.scale;
        target_.scale *= std::pow(1.25, io.MouseWheel);
        clamp(target_);
        target_.longitude = longitude - x / target_.scale;
        target_.latitude = latitude + y / target_.scale;
    }
    if (cover) target_.scale = std::max(target_.scale, double(area_.y) / 180);
    clamp(target_);

    double t = 1 - std::exp(-12.0 * std::min(io.DeltaTime, 0.1f));
    double ratio = target_.scale / view_.scale;
    view_.scale *= std::pow(ratio, t);
    // Merkez, ölçekle birlikte ilerler ki yakınlaşırken imlecin altı kaymasın.
    double s = std::fabs(ratio - 1) > 1e-4 ? (1 / view_.scale - ratio / target_.scale) / (1 / target_.scale - ratio / target_.scale) : t;
    view_.longitude += (target_.longitude - view_.longitude) * s;
    view_.latitude += (target_.latitude - view_.latitude) * s;
    clamp(view_);
    if (!moving()) view_ = target_;
    return click;
}

// `shift`: dokunun sola kayması, tur
void MapView::draw_texture(ImDrawList* list, unsigned texture, double shift) const {
    // Doku yatayda yinelenir, düşeyde kutup satırı uzar; bütün pencere kaplanır.
    auto u = [&](float x) { return float((view_.longitude + (x - middle_.x) / view_.scale + 180) / 360 + shift); };
    auto v = [&](float y) { return float((90 - view_.latitude + (y - middle_.y) / view_.scale) / 180); };
    ImVec2 end(origin_.x + size_.x, origin_.y + size_.y);
    list->AddImage(ImTextureID(texture), origin_, end, ImVec2(u(origin_.x), v(origin_.y)), ImVec2(u(end.x), v(end.y)));
}

void MapView::draw_line(ImDrawList* list, const Borders::Line& line, ImU32 color, float width) const {
    const World::Point &low = line.low, &high = line.high;
    if (low.latitude > north_ || high.latitude < south_) return;
    const double west = west_, east = east_;
    if (std::max(high.latitude - low.latitude, high.longitude - low.longitude) * view_.scale * density_ < 1.5) return;
    const float detail = float(kDetailPixels / view_.scale);  // çizginin kalınlığına göre; daha incesi diken diken olur
    for (double shift = std::ceil((west - high.longitude) / 360) * 360; low.longitude + shift <= east; shift += 360) {
        for (std::size_t i = 0; i < line.count; ++i) {
            if (line.detail[i] < detail) continue;
            const World::Point& p = line.points[i];
            // Tarih çizgisi ve kutup boyunca giden kapanış kenarları sınır değildir.
            bool edge = std::fabs(p.longitude) > 179.99f || p.latitude < -89.9f;
            if (edge) list->PathStroke(color, 0, width);
            else list->PathLineTo(ImVec2(middle_.x + float((p.longitude + shift - view_.longitude) * view_.scale),
                                         middle_.y - float((p.latitude - view_.latitude) * view_.scale)));
        }
        list->PathStroke(color, 0, width);
    }
}

// Çizgilerin, her piksel satırını kestiği boylamlar; soldan sağa, çift sayıda.
void MapView::cut_rows(Borders::Kind kind, std::vector<std::vector<float>>& rows) const {
    const int height = int(size_.y * density_);  // ekranın pikselleri
    const double pixels = view_.scale * density_;  // derece başına
    const double north = view_.latitude + (middle_.y - origin_.y) / view_.scale;  // en üst satır
    const double west = view_.longitude - (middle_.x - origin_.x) / view_.scale, east = west + size_.x / view_.scale;
    // Ekranın solunda kalan çizgilerin yeri değil, yalnız tek mi çift mi kestiği önemlidir;
    // sağda kalanlar hiç önemli değildir. Tarih çizgisi görünüyorsa hepsi gerekir.
    const bool whole = west < -180 || east > 180;
    const float detail = float(kDetailPixels / pixels);  // çizilen kıyıyla aynı noktalar
    rows.resize(height);  // bellek kareler arasında yeniden kullanılır
    for (auto& row : rows) row.clear();
    std::vector<char> inside(height, 0);
    for (const Borders::Line& line : detail_.borders->lines(kind)) {
        if (line.low.latitude > north || line.high.latitude < north - height / pixels) continue;
        if (!whole && line.low.longitude > east) continue;
        const bool left = !whole && line.high.longitude < west;
        auto cut = [&](const World::Point* a, const World::Point* b) {
            if (a->latitude < b->latitude) std::swap(a, b);
            int first = int(std::max(0.0, std::ceil((north - a->latitude) * pixels - 0.5)));
            int last = int(std::min<double>(height, std::ceil((north - b->latitude) * pixels - 0.5)));
            if (first >= last) return;
            if (left) {
                for (int row = first; row < last; ++row) inside[row] ^= 1;
                return;
            }
            const double step = (b->longitude - a->longitude) / ((a->latitude - b->latitude) * pixels);
            double longitude = a->longitude + step * ((a->latitude - north) * pixels + first + 0.5);
            for (int row = first; row < last; ++row, longitude += step) rows[row].push_back(float(longitude));
        };
        if (left) {  // yalnız iki uç yeter: aradaki gidiş dönüşler birbirini götürür
            cut(&line.points[0], &line.points[line.count - 1]);
            continue;
        }
        const World::Point* previous = line.points;
        for (std::size_t i = 1; i < line.count; ++i) {
            if (line.detail[i] < detail) continue;
            cut(previous, &line.points[i]);
            previous = &line.points[i];
        }
    }
    for (int row = 0; row < height; ++row) {
        if (inside[row]) rows[row].push_back(-1000);
        std::sort(rows[row].begin(), rows[row].end());
        if (rows[row].size() % 2) rows[row].push_back(1000);
    }
}

// Kıyı çizgilerinin içini ekranın piksel satırlarıyla doldurur; göller dışarıda kalır.
void MapView::draw_ground(ImDrawList* list) {
    cut_rows(Borders::Kind::Coast, coast_cuts_);
    cut_rows(Borders::Kind::Lake, lake_cuts_);
    const double north = view_.latitude + (middle_.y - origin_.y) / view_.scale;
    const double west = view_.longitude - (middle_.x - origin_.x) / view_.scale, east = west + size_.x / view_.scale;
    const bool whole = west < -180 || east > 180;
    list->PushTextureID(ImTextureID(ground_));
    const float line = float(1 / density_);  // bir ekran satırı, dp
    for (int row = 0; row < int(coast_cuts_.size()); ++row) {
        const std::vector<float>&coast = coast_cuts_[row], &lakes = lake_cuts_[row];
        const float v = float((90 - north + (row + 0.5) * line / view_.scale) / 180), y = origin_.y + row * line;
        auto draw = [&](double left, double right) {
            left = std::max(left, west), right = std::min(right, east);
            if (left >= right) return;
            list->PrimReserve(6, 4);
            list->PrimRectUV(ImVec2(origin_.x + float((left - west) * view_.scale), y),
                             ImVec2(origin_.x + float((right - west) * view_.scale), y + line),
                             ImVec2(float((left + 180) / 360), v), ImVec2(float((right + 180) / 360), v), IM_COL32_WHITE);
        };
        auto span = [&](double from, double to) {
            if (!whole) return draw(from, to);
            for (double shift = std::ceil((west - to) / 360) * 360; from + shift <= east; shift += 360) draw(from + shift, to + shift);
        };
        for (std::size_t i = 0; i + 1 < coast.size(); i += 2) {
            float from = coast[i];
            const float to = coast[i + 1];
            for (std::size_t j = 0; j + 1 < lakes.size() && from < to; j += 2) {
                if (lakes[j + 1] <= from || lakes[j] >= to) continue;
                if (lakes[j] > from) span(from, lakes[j]);
                from = lakes[j + 1];
            }
            if (from < to) span(from, to);
        }
    }
    list->PopTextureID();
}

bool MapView::Frame::same_place(const Frame& o) const {
    auto same = [](ImVec2 a, ImVec2 b) { return a.x == b.x && a.y == b.y; };
    return view.scale == o.view.scale && same(origin, o.origin) && same(size, o.size) && same(middle, o.middle) &&
           same(area, o.area) && density == o.density && detailed == o.detailed;
}

// Katmanı bu kareye hazırlar; saklamaya değmiyorsa (yakınlaşılıyorsa) veya olmuyorsa false.
bool MapView::update_layer(const Frame& frame) {
    const bool usable = layer_.texture() && layer_frame_.same_place(frame);
    if (usable && layer_frame_.view == frame.view) return true;
    const float bottom = middle_.y + area_.y / 2;  // altını panel örter
    if (usable && !(last_frame_.view == frame.view)) {  // kayıyor: katman görünen yeri örttükçe yeter
        const float x = layer_low_.x + float((layer_frame_.view.longitude - view_.longitude) * view_.scale);
        const float y = layer_low_.y + float((view_.latitude - layer_frame_.view.latitude) * view_.scale);
        if (x <= origin_.x && y <= origin_.y && x + layer_size_.x >= origin_.x + size_.x && y + layer_size_.y >= bottom) return true;
    }
    if (!last_frame_.same_place(frame)) return false;
    const float density = float(density_);
    const int width = int(std::ceil(size_.x * density)), height = int(std::ceil((bottom - origin_.y) * density));
    const int side = std::min(width / 2, 512), above = std::min(height / 4, 256);
    // Bütün çizim işlevleri görünen yeri bu ikisinden bilir; katman çizilirken geniş tutulur.
    const ImVec2 origin = origin_, size = size_;
    origin_ = layer_low_ = ImVec2(origin.x - side / density, origin.y - above / density);
    size_ = layer_size_ = ImVec2((width + 2 * side) / density, (height + 2 * above) / density);
    if (!layer_list_) layer_list_ = std::make_unique<ImDrawList>(ImGui::GetDrawListSharedData());
    ImDrawList* list = layer_list_.get();
    list->_ResetForNewFrame();
    list->PushTextureID(ImGui::GetIO().Fonts->TexID);
    list->PushClipRect(origin_, ImVec2(origin_.x + size_.x, origin_.y + size_.y));
    paint_land(list);
    list->PopClipRect();
    list->PopTextureID();
    origin_ = origin, size_ = size;
    const bool done = layer_.render(list, layer_low_, width + 2 * side, height + 2 * above, density);
    layer_frame_ = done ? frame : Frame{};
    layer_list_->_ClearFreeMemory();
    return done;
}

void MapView::draw_land(ImDrawList* list) {
    load_detail();
    const Frame frame = {view_, origin_, size_, middle_, area_, density_, detail_.borders != nullptr};
    if (update_layer(frame)) {
        const ImVec2 low(layer_low_.x + float((layer_frame_.view.longitude - view_.longitude) * view_.scale),
                         layer_low_.y + float((view_.latitude - layer_frame_.view.latitude) * view_.scale));
        // Çizim yüzeyinde satırlar alttan yukarı durur.
        list->AddImage(ImTextureID(layer_.texture()), low, ImVec2(low.x + layer_size_.x, low.y + layer_size_.y), ImVec2(0, 1), ImVec2(1, 0));
    } else {
        paint_land(list);
    }
    last_frame_ = frame;
}

void MapView::paint_land(ImDrawList* list) {
    // Görünen aralık; on binlerce çizginin her biri için yeniden hesaplanmaz.
    west_ = view_.longitude - (middle_.x - origin_.x) / view_.scale, east_ = west_ + size_.x / view_.scale;
    north_ = view_.latitude + (middle_.y - origin_.y) / view_.scale, south_ = north_ - size_.y / view_.scale;
    const bool close = view_.scale > kProvinceScale && detail_.borders;
    draw_texture(list, close ? water_ : world_texture_);
    if (!close) {
        for (const World::Ring& ring : world_.rings()) {
            ImU32 color = ring.country == World::kLake ? kLakeColor : IM_COL32(16, 24, 34, view_.scale > 12 ? 170 : 120);
            draw_line(list, {ring.points.data(), ring.detail.data(), ring.points.size(), ring.low, ring.high}, color, 1);
        }
        return;
    }
    draw_ground(list);
    // Çizgiler eşiği geçince birden değil, yakınlaştıkça belirir. Önemli olan üstte kalır.
    auto alpha = [&](double start, int full) { return int(full * smooth(float(start), float(start * 1.5), float(view_.scale))); };
    const struct {
        Borders::Kind kind;
        ImU32 color;
        float width;
    } layers[] = {{Borders::Kind::Lake, kLakeColor, 1},  // tam sayı kalınlık, ImGui'de iki kat ucuzdur
                  {Borders::Kind::District, IM_COL32(16, 24, 34, alpha(kDistrictScale, 130)), 1},
                  {Borders::Kind::Province, IM_COL32(12, 18, 28, alpha(kProvinceScale, 160)), 2},
                  {Borders::Kind::Coast, IM_COL32(16, 24, 34, 200), 1},
                  {Borders::Kind::Country, IM_COL32(12, 16, 24, 230), 3}};
    for (const auto& layer : layers) {
        if (!(layer.color >> IM_COL32_A_SHIFT)) continue;
        for (const Borders::Line& line : detail_.borders->lines(layer.kind)) draw_line(list, line, layer.color, layer.width);
    }
}

void MapView::draw_night(ImDrawList* list, const Location& sun) {
    // Doku Güneş'in boylamına göredir; yer döndükçe kaydırılır, ancak mevsimle yeniden boyanır.
    if (std::fabs(sun.latitude - night_latitude_) > 0.02) {
        night_latitude_ = sun.latitude;
        std::vector<ImU32> pixels(kNightWidth * kNightHeight);
        std::vector<float> hour(kNightWidth);
        for (int x = 0; x < kNightWidth; ++x) {
            hour[x] = float(std::cos(((x + 0.5) * 360 / kNightWidth - 180) * kDegree));
        }
        const float day = float(std::sin(kStandardHorizon * kDegree)), dark = float(std::sin(-18 * kDegree));
        for (int y = 0; y < kNightHeight; ++y) {
            double latitude = (90 - (y + 0.5) * 180 / kNightHeight) * kDegree;
            float a = float(std::sin(latitude) * std::sin(sun.latitude * kDegree));
            float b = float(std::cos(latitude) * std::cos(sun.latitude * kDegree));
            for (int x = 0; x < kNightWidth; ++x) {
                // Güneşin yüksekliğinin sinüsü: batışta hafif, -18 derecede tam karanlık.
                float t = (day - (a + b * hour[x])) / (day - dark);
                float alpha = t <= 0 ? 0 : 0.24f + 0.36f * std::min(t, 1.0f);
                pixels[y * kNightWidth + x] = IM_COL32(6, 9, 16, int(alpha * 255));
            }
        }
        glBindTexture(GL_TEXTURE_2D, night_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kNightWidth, kNightHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    }
    draw_texture(list, night_, -sun.longitude / 360);

    // Güneşin doğduğu ve battığı çizgi: tepe noktasından 90°50' uzaktaki çember.
    std::vector<Location> circle;
    const double radius = (90 - kStandardHorizon) * kDegree, phi = sun.latitude * kDegree;
    for (int i = 0; i <= 360; ++i) {
        double bearing = i * kDegree;
        double latitude = std::asin(std::sin(phi) * std::cos(radius) + std::cos(phi) * std::sin(radius) * std::cos(bearing));
        double longitude = std::atan2(std::sin(bearing) * std::sin(radius) * std::cos(phi),
                                      std::cos(radius) - std::sin(phi) * std::sin(latitude));
        circle.push_back({latitude / kDegree, sun.longitude + longitude / kDegree});
    }
    for (std::size_t i = 1; i < circle.size(); ++i) {
        ImVec2 a = screen(circle[i - 1].latitude, circle[i - 1].longitude), b = screen(circle[i].latitude, circle[i].longitude);
        if (std::fabs(a.x - b.x) < 180 * view_.scale) list->AddLine(a, b, IM_COL32(214, 181, 122, 90), 1.2f);
    }
}

// Gün boyunca akan bir tayf: siyah gece, mor sabah, yeşil kuşluk, sarı öğle, turuncu ikindi, lacivert akşam.
// Üç kerahat de kırmızıdır; ikindininki daha koyu.
ImU32 MapView::period_color(Period period) {
    switch (period) {
        case Period::Sabah: return IM_COL32(136, 104, 196, 255);
        case Period::GunesKerahati:
        case Period::OgleKerahati: return IM_COL32(222, 62, 58, 255);
        case Period::Kusluk: return IM_COL32(104, 178, 150, 255);
        case Period::Ogle: return IM_COL32(240, 212, 106, 255);
        case Period::Ikindi: return IM_COL32(232, 148, 62, 255);
        case Period::IkindiKerahati: return IM_COL32(178, 34, 52, 255);
        case Period::Aksam: return IM_COL32(44, 72, 158, 255);
        case Period::Yatsi: return IM_COL32(8, 10, 18, 255);
    }
    return 0;
}

// Vakitler yalnız enleme ve yerel güneş saatine bağlıdır. Doku bu ikisine göre günde bir kez boyanır,
// yer döndükçe haritanın üstünde kayar.
std::vector<ImU32> MapView::paint_periods(double midnight, const Method& method) {
    if (calendars_.empty() || !(calendars_method_ == method)) {
        calendars_.clear(), calendars_method_ = method;
        for (int y = 0; y < kPeriodsHeight; ++y) {
            calendars_.emplace_back(Location{90 - (y + 0.5) * 180 / kPeriodsHeight, 0}, "", method);
        }
    }
    const Date date = utc_date(midnight);
    std::vector<ImU32> pixels(kPeriodsWidth * kPeriodsHeight);  // kutupta vaktin tanımsız olduğu satırlar saydam kalır
    in_parallel([&](int first, int stride) {
        for (int y = first; y < kPeriodsHeight; y += stride) {
            const auto times = calendars_[y].times(date, 0);
            if (!times) continue;
            for (int x = 0; x < kPeriodsWidth; ++x) {
                const ImU32 color = period_color(period_at(*times, midnight + (x + 0.5) * 86400 / kPeriodsWidth));
                pixels[y * kPeriodsWidth + x] = (color & 0x00FFFFFF) | ImU32(kPeriodsVeil * 255) << IM_COL32_A_SHIFT;
            }
        }
    });
    return pixels;
}

bool MapView::draw_periods(ImDrawList* list, double time, const Method& method) {
    const double midnight = std::floor(time / 86400) * 86400;
    if (painting_.valid() && painting_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const std::vector<ImU32> pixels = painting_.get();
        glBindTexture(GL_TEXTURE_2D, periods_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kPeriodsWidth, kPeriodsHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        periods_day_ = painting_day_, periods_method_ = painting_method_, periods_ready_ = true;
    }
    if (!painting_.valid() && (!periods_ready_ || periods_day_ != midnight || !(periods_method_ == method))) {
        painting_day_ = midnight, painting_method_ = method;
        painting_ = std::async(std::launch::async, [this, midnight, method] { return paint_periods(midnight, method); });
    }
    if (!periods_ready_) return false;  // gün veya yöntem değişirken ise bir an önceki renkler kalır
    // Kutbun ötesine, başlığın arkasına taşmasın.
    const float north = screen(90, view_.longitude).y, south = screen(-90, view_.longitude).y;
    list->PushClipRect(ImVec2(origin_.x, north), ImVec2(origin_.x + size_.x, south), true);
    draw_texture(list, periods_, (time - midnight) / 86400 - 0.5);
    list->PopClipRect();
    return true;
}

void MapView::draw_path(ImDrawList* list, const std::vector<Location>& path, ImU32 color) const {
    for (std::size_t i = 1; i < path.size(); ++i) {
        ImVec2 a = screen(path[i - 1].latitude, path[i - 1].longitude), b = screen(path[i].latitude, path[i].longitude);
        if (std::fabs(a.x - b.x) > 180 * view_.scale) continue;  // haritanın öbür ucundan sürer
        ImU32 alpha = ImU32(200 - 150 * i / path.size());
        list->AddLine(a, b, (color & 0x00FFFFFF) | alpha << IM_COL32_A_SHIFT, 1.6f);
    }
}

void MapView::find_labels(ImFont* font) {
    labels_.clear();
    std::vector<ImVec4> boxes;
    int examined = 0;
    // Yuvarlama payıyla görünen aralık; kesin sınama aşağıdadır.
    const float north = float(view_.latitude + (middle_.y - origin_.y) / view_.scale + 0.01);
    const float south = float(north - size_.y / view_.scale - 0.02);
    const float west = float(wrap(view_.longitude - (middle_.x - origin_.x) / view_.scale - 0.01));
    const float width = float(size_.x / view_.scale + 0.02);
    for (std::size_t i = 0; i < positions_.size(); ++i) {
        if (positions_[i].y > north || positions_[i].y < south) continue;
        const float east = positions_[i].x - west;  // batı kenarından uzaklık
        if ((east < 0 ? east + 360 : east) > width) continue;
        const Place& place = places_.all()[i];
        ImVec2 point = screen(place.location.latitude, place.location.longitude);
        if (point.x < origin_.x || point.x > origin_.x + size_.x || point.y < origin_.y ||
            point.y > origin_.y + size_.y) continue;
        if (++examined > kExaminedLabels || labels_.size() == kMaximumLabels) break;
        ImVec2 text = font->CalcTextSizeA(font->FontSize, 1e6f, 0, place.name.data(), place.name.data() + place.name.size());
        ImVec4 box(point.x - 8, point.y - text.y / 2 - 3, point.x + text.x + 14, point.y + text.y / 2 + 3);
        bool free = std::none_of(boxes.begin(), boxes.end(), [&](const ImVec4& b) {
            return box.x < b.z && b.x < box.z && box.y < b.w && b.y < box.w;
        });
        if (free) boxes.push_back(box), labels_.push_back({&place, point});
    }
}

void MapView::draw_labels(ImDrawList* list, ImFont* font) {
    find_labels(font);
    for (const Label& label : labels_) {
        const char *begin = label.place->name.data(), *end = begin + label.place->name.size();
        list->AddCircleFilled(label.point, 3.5f, IM_COL32(11, 14, 20, 220));
        list->AddCircleFilled(label.point, 2.2f, IM_COL32(204, 211, 223, 255));
        ImVec2 text(label.point.x + 7, label.point.y - font->FontSize / 2);
        for (ImVec2 d : {ImVec2(-1, 0), ImVec2(1, 0), ImVec2(0, -1), ImVec2(1, 1)}) {
            list->AddText(font, font->FontSize, ImVec2(text.x + d.x, text.y + d.y), IM_COL32(8, 14, 24, 170), begin, end);
        }
        list->AddText(font, font->FontSize, text, IM_COL32(236, 234, 228, 255), begin, end);
    }
}
