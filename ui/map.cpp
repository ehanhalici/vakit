#include "map.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <thread>

#include "../src/eclipse.hpp"

using namespace vakit;

namespace {

constexpr double kDegree = 0.017453292519943295;  // radyan
constexpr int kDetailWidth = 2160;  // yakındaki kara ve su dokuları; rakım verisi bu kadar ayrıntılı
constexpr int kTwilightWidth = 1024, kTwilightHeight = 512;
constexpr float kNightVeil = 0.24f, kTwilightVeil = 0.47f;  // batışta birden kararan, -18 dereceye kadar eklenen
constexpr float kShadowVeil = 0.86f;   // tam tutulmanın karanlığı
constexpr float kPeriodsVeil = 0.62f;  // altındaki kara ve deniz seçilsin
// Ölçekler dp / derecedir.
constexpr double kProvinceScale = 35, kDistrictScale = 130;  // bundan yakında il, ilçe sınırı görünür
constexpr double kDetailLoadScale = 20;  // yakın harita burada yüklenir ki eşikte hazır olsun
constexpr float kSnapPixels = 12, kDragPixels = 4;  // dp
constexpr float kTouchSnapPixels = 20, kTouchDragPixels = 9;  // parmak titrer
constexpr double kDetailPixels = 0.5;  // çizgilerde bundan küçük girinti çıkıntı atlanır
constexpr float kStep = 1;             // çizginin birbirinden bundan yakın noktaları tek sayılır, dp
constexpr ImU32 kNightColor = IM_COL32(6, 9, 16, 0);  // saydamlığı ayrıca verilir
constexpr double kNightDrift = 0.0005;  // Güneş'in enlemi bu kadar değişince gece yeniden çıkarılır; en yakında yarım pikselden az
constexpr float kBandLine = 8;    // renk kuşakları en çok bu kadar yüksek dilimlerle çizilir, dp
constexpr double kBandBend = 0.2;  // dilimin içinde kalan satırlar düz çizgiden en çok bu kadar sapar, piksel
constexpr float kSoftness = 0.6f;  // kenarlarının yumuşadığı yarı genişlik, piksel; 0,5 en keskini
constexpr ImU32 kLakeColor = IM_COL32(14, 22, 32, 120);
constexpr int kMaximumLabels = 90, kExaminedLabels = 4000;  // bir ekranda yazılan ad ve bakılan yer
constexpr double kLabelMargin = 0.35;  // adlar, durunca her yandan bu kadar taşan alan için seçilir; ekranın katı
constexpr double kWidestLabel = 300;   // dp
constexpr int kSlices = 12;            // uzun boyamalar bu kadar işe bölünür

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

Color land_color(float elevation) {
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
    return color;
}

constexpr Color kShallow = {34, 49, 64}, kDeep = {17, 26, 38};  // su; aradaki renkler derinliğe göre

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

// Dünyayı satır satır boyar. Rakımlar satırca alınır, renkler metre metre hazırdır: bütün dünya milyonlarca
// pikseldir, her birini baştan hesaplamak açılışı saniyelerce uzatır.
class RowPainter {
public:
    RowPainter(const World& world, int width) : world_(world), width_(width), heights_(width), north_(width), south_(width) {}

    void move_to(int row) {
        latitude_ = 90 - (row + 0.5) * 360 / width_;
        sample(latitude_, heights_);
    }
    // `out`, move_to ile gelinen satır
    void ground(ImU32* out) {
        static const std::vector<Color> kColors = [] {
            std::vector<Color> colors;
            for (int metre = 0; metre <= 9000; ++metre) colors.push_back(land_color(float(metre)));
            return colors;
        }();
        // Kuzeybatıdan ışık; eğim 1/6 derece ötedeki rakımlardan
        sample(std::min(90.0, latitude_ + 1 / 6.0), north_), sample(std::max(-90.0, latitude_ - 1 / 6.0), south_);
        const float metres = 111320 / 3.0f, across = metres * std::max(0.05f, float(std::cos(latitude_ * kDegree)));
        const float snow_line = float(7400 - 98 * std::fabs(latitude_));
        const int side = width_ / 2160;
        auto land = [](float height) { return std::max(0.0f, height); };  // deniz dibi kıyıdaki karayı gölgelemesin
        for (int i = 0; i < width_; ++i) {
            const float height = land(heights_[i]);
            Color color = kColors[std::min(int(height), 9000)];
            if (height > snow_line) color = mix(color, {164, 172, 182}, smooth(snow_line, snow_line + 1200, height));
            const float east = (land(heights_[(i + side) % width_]) - land(heights_[(i - side + width_) % width_])) / across;
            const float light = std::clamp(1 + 7 * (east - (land(north_[i]) - land(south_[i])) / metres), 0.7f, 1.25f);
            out[i] = IM_COL32(int(color.r * light), int(color.g * light), int(color.b * light), 255);
        }
    }
    // Suyun koyuluğu: 0 sığ, 255 altı kilometre
    unsigned char depth(int column) const {
        static const std::vector<unsigned char> kDepths = [] {
            std::vector<unsigned char> depths;
            for (int metre = 0; metre <= 6000; ++metre) depths.push_back(static_cast<unsigned char>(std::lround(255 * std::sqrt(metre / 6000.0))));
            return depths;
        }();
        return kDepths[std::clamp(int(-heights_[column]), 0, 6000)];
    }

private:
    void sample(double latitude, std::vector<float>& out) const {
        const double step = 360.0 / width_;
        world_.elevations(latitude, step / 2 - 180, step, out.size(), out.data());
    }
    const World& world_;
    const int width_;
    double latitude_ = 0;
    std::vector<float> heights_, north_, south_;
};

// Satırları çekirdeklere dağıtır: her iş parçacığı body(ilk satır, son satırın ardı) ile kendi payını yapar.
template <class Body>
void in_parallel(int rows, Body body) {
    const int count = std::clamp(int(std::thread::hardware_concurrency()), 1, 16);
    std::vector<std::thread> threads;
    for (int i = 0; i < count; ++i) threads.emplace_back(body, rows * i / count, rows * (i + 1) / count);
    for (std::thread& thread : threads) thread.join();
}

// Uzun bir boyamayı işçiye dilim dilim verir: seçilen yerin hesabı gibi acil bir iş arkasında beklemez, araya girer.
template <class Paint>
void start_slices(Worker& worker, int rows, Paint paint) {
    for (int i = 0; i < kSlices; ++i) {
        const int from = rows * i / kSlices, to = rows * (i + 1) / kSlices;
        worker.start([paint, from, to] { in_parallel(to - from, [&](int first, int last) { paint(from + first, from + last); }); });
    }
}

ImVec2 im(ScreenPoint p) { return ImVec2(float(p.x), float(p.y)); }

// Çizilen alanın sınırları; on binlerce çizginin her biri için yeniden hesaplanmaz.
struct Reach {
    explicit Reach(const Frame& f) : west(f.west()), east(f.east()), north(f.north()), south(f.south()), smallest(1.5 / (f.view.scale * f.density)) {}
    bool sees(World::Point low, World::Point high) const {
        return low.latitude <= north && high.latitude >= south && low.longitude + std::ceil((west - high.longitude) / 360) * 360 <= east;
    }
    // Noktadan küçük mü? Böyle ada ve göller çizilmez.
    bool tiny(World::Point low, World::Point high) const { return std::max(high.latitude - low.latitude, high.longitude - low.longitude) < smallest; }
    double west, east, north, south, smallest;
};

// Çizilmekte olan yola nokta ekler. ImGui keskin dönüşlerin ucunu diken gibi uzatır; orada çizgi bitip yeniden başlar.
void add_point(ImDrawList* list, ImVec2 point, bool last, ImU32 color, float width) {
    ImVector<ImVec2>& path = list->_Path;
    if (!path.empty()) {
        const ImVec2 step(point.x - path.back().x, point.y - path.back().y);
        const float length = std::hypot(step.x, step.y);
        if (length < kStep) {
            if (!last) return;
            if (path.Size > 1) path.pop_back();  // uç yerinde kalsın ki sonraki parçayla birleşsin
        } else if (path.Size > 1) {
            const ImVec2 corner = path.back(), before(corner.x - path[path.Size - 2].x, corner.y - path[path.Size - 2].y);
            if (step.x * before.x + step.y * before.y < -0.2f * length * std::hypot(before.x, before.y)) {
                list->PathStroke(color, 0, width);
                list->PathLineTo(corner);
            }
        }
    }
    list->PathLineTo(point);
}

void draw_line(ImDrawList* list, const Frame& f, const Reach& reach, Span<World::Point> points, World::Point low, World::Point high, ImU32 color, float width) {
    each_copy(low.longitude, high.longitude, reach.west, reach.east, [&](double shift) {
        for (const World::Point& p : points) {
            // Tarih çizgisi ve kutup boyunca giden kapanış kenarları sınır değildir.
            bool edge = std::fabs(p.longitude) > 179.99f || p.latitude < -89.9f;
            if (edge) list->PathStroke(color, 0, width);
            else add_point(list, ImVec2(float(f.middle.x + (p.longitude + shift - f.view.longitude) * f.view.scale),
                                        float(f.middle.y - (p.latitude - f.view.latitude) * f.view.scale)), &p == points.end() - 1, color, width);
        }
        list->PathStroke(color, 0, width);
    });
}

// Bütün dünyayı tutan bir doku. `shift`: sola kayması, tur
void draw_texture(ImDrawList* list, const Frame& f, unsigned texture, double shift = 0, ImU32 tint = IM_COL32_WHITE) {
    // Doku yatayda yinelenir, düşeyde kutup satırı uzar; bütün alan kaplanır.
    const ImVec2 low(float((f.west() + 180) / 360 + shift), float((90 - f.north()) / 180)), high(float((f.east() + 180) / 360 + shift), float((90 - f.south()) / 180));
    list->AddImage(ImTextureID(texture), im(f.origin), im({f.origin.x + f.size.x, f.origin.y + f.size.y}), low, high, tint);
}

}  // namespace

MapView::MapView(const Places& places, const World& world, const Borders& borders, Worker& worker)
    : places_(places), world_(world), borders_(borders), worker_(worker), curves_(std::make_shared<PeriodCurves>()) {}
MapView::~MapView() = default;

std::vector<ImU32> MapView::paint(const World& world, int width) {
    const std::vector<bool> land = fill(world, false, width), lake = fill(world, true, width);
    std::vector<ImU32> pixels(land.size());
    in_parallel(width / 2, [&](int first, int last) {
        RowPainter painter(world, width);
        for (int row = first; row < last; ++row) {
            const std::size_t start = std::size_t(row) * width;
            painter.move_to(row);
            painter.ground(&pixels[start]);
            for (int i = 0; i < width; ++i) {
                if (land[start + i] && !lake[start + i]) continue;
                const Color color = mix(kShallow, kDeep, lake[start + i] ? 0 : painter.depth(i) / 255.0f);
                pixels[start + i] = IM_COL32(int(color.r), int(color.g), int(color.b), 255);
            }
        }
    });
    return pixels;
}

void MapView::upload(const std::vector<ImU32>& world) {
    world_texture_ = make_texture(true);
    fill_texture(world_texture_, world, true);
    ground_ = depth_ = 0;  // gerekince yeniden yüklenir
    canvas_.forget(), layered_ = {};
    twilight_ = make_texture(false), twilight_latitude_ = 1e9;  // yeniden boyansın
    shadow_ = make_texture(false), shadow_time_ = NAN;
}

void MapView::release() {
    canvas_.release(), layered_ = {};
    if (std::max(camera_.frame().view.scale, camera_.target().scale) >= kDetailLoadScale) return;  // dönünce hemen gerekecek
    delete_texture(ground_), delete_texture(depth_);
}

// Yakınlaşılınca dokuları boyar; bitene dek uzaktan görünüş büyütülür.
void MapView::load_detail() {
    if (arrived(detail_loading_)) {
        const Detail detail = detail_loading_.get();
        ground_ = make_texture(false), depth_ = make_texture(false);  // burada hep büyütülürler
        fill_texture(ground_, detail.ground), fill_texture(depth_, detail.depth);
        layered_ = {};
    } else if (!detail_loading_.valid() && !ground_ && std::max(camera_.frame().view.scale, camera_.target().scale) >= kDetailLoadScale) {
        const auto out = std::make_shared<Detail>();
        out->ground.resize(std::size_t(kDetailWidth) * kDetailWidth / 2), out->depth.resize(out->ground.size());
        start_slices(worker_, kDetailWidth / 2, [out, &world = world_](int first, int last) {
            RowPainter painter(world, kDetailWidth);
            for (int row = first; row < last; ++row) {
                const std::size_t start = std::size_t(row) * kDetailWidth;
                painter.move_to(row);
                painter.ground(&out->ground[start]);
                for (int i = 0; i < kDetailWidth; ++i) out->depth[start + i] = painter.depth(i);
            }
        });
        detail_loading_ = worker_.start([out] { return std::move(*out); });
    }
}

ImVec2 MapView::screen(double latitude, double longitude) const { return im(camera_.frame().screen(latitude, longitude)); }

std::optional<MapView::Click> MapView::update(ImVec2 center_min, ImVec2 center_max, double latitude, bool cover) {
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 origin = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    camera_.place({origin.x, origin.y}, {size.x, size.y}, {center_min.x, center_min.y}, {center_max.x, center_max.y}, io.DisplayFramebufferScale.y, latitude, cover);
    const bool touch = io.MouseSource == ImGuiMouseSource_TouchScreen;
    const float drag = touch ? kTouchDragPixels : kDragPixels, snap = touch ? kTouchSnapPixels : kSnapPixels;

    ImGui::SetCursorScreenPos(origin);
    ImGui::InvisibleButton("harita", size);
    hovered_ = ImGui::IsItemHovered();
    std::optional<Click> click;
    // Hızlı bir çekişte hareketin sonu, bazen de tamamı, düğmenin bırakıldığı kareye düşer.
    const ImVec2 pressed = io.MouseClickedPos[ImGuiMouseButton_Left];
    const bool released = ImGui::IsItemDeactivated() && ImGui::IsMousePosValid();
    const bool dragged = released && (io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] >= drag * drag ||
                                      std::hypot(io.MousePos.x - pressed.x, io.MousePos.y - pressed.y) >= drag);
    if (dragged || (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, drag))) camera_.drag(io.MouseDelta.x, io.MouseDelta.y);
    if (released && !dragged && hovered_) {
        click = Click{mouse_latitude(), mouse_longitude(), {}};
        float best = snap;
        for (const Place& place : labels_) {
            const ImVec2 point = screen(place.location.latitude, place.location.longitude);
            const float distance = std::hypot(point.x - io.MousePos.x, point.y - io.MousePos.y);
            if (distance < best) best = distance, click->place = place;
        }
    }
    if (hovered_ && io.MouseWheel != 0) camera_.wheel({io.MousePos.x, io.MousePos.y}, io.MouseWheel);
    camera_.advance(io.DeltaTime);
    return click;
}

// Çizgilerin, her piksel satırını kestiği boylamlar; soldan sağa, çift sayıda.
void MapView::cut_rows(const Frame& f, Borders::Kind kind, std::vector<std::vector<float>>& rows) const {
    const int height = int(f.size.y * f.density);  // ekranın pikselleri
    const double pixels = f.view.scale * f.density;  // derece başına
    const double north = f.north(), west = f.west(), east = f.east();  // north: en üst satır
    // Ekranın solunda kalan çizgilerin yeri değil, yalnız tek mi çift mi kestiği önemlidir;
    // sağda kalanlar hiç önemli değildir. Tarih çizgisi görünüyorsa hepsi gerekir.
    const bool whole = west < -180 || east > 180;
    const int level = Borders::level(float(kDetailPixels / pixels));
    World::Point points[Borders::kLongest];
    rows.resize(height);  // bellek kareler arasında yeniden kullanılır
    for (auto& row : rows) row.clear();
    std::vector<char> inside(height, 0);
    for (const Borders::Line& line : borders_.lines(kind)) {
        const World::Point low = line.low(), high = line.high();
        if (low.latitude > north || high.latitude < north - height / pixels) continue;
        if (!whole && low.longitude > east) continue;
        const bool left = !whole && high.longitude < west;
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
        // Soldakinin yalnız iki ucu yeter: aradaki gidiş dönüşler birbirini götürür.
        const std::size_t count = borders_.points(line, left ? Borders::kEndsOnly : level, points);
        for (std::size_t i = 1; i < count; ++i) cut(&points[i - 1], &points[i]);
    }
    for (int row = 0; row < height; ++row) {
        if (inside[row]) rows[row].push_back(-1000);
        std::sort(rows[row].begin(), rows[row].end());
        if (rows[row].size() % 2) rows[row].push_back(1000);
    }
}

// Kıyı çizgilerinin içini ekranın piksel satırlarıyla doldurur; göller dışarıda kalır.
void MapView::draw_ground(ImDrawList* list, const Frame& f) {
    cut_rows(f, Borders::Kind::Coast, coast_cuts_);
    cut_rows(f, Borders::Kind::Lake, lake_cuts_);
    const double north = f.north(), west = f.west(), east = f.east(), line = 1 / f.density;  // line: bir ekran satırı, dp
    const bool whole = west < -180 || east > 180;
    list->PushTextureID(ImTextureID(ground_));
    for (int row = 0; row < int(coast_cuts_.size()); ++row) {
        const std::vector<float>&coast = coast_cuts_[row], &lakes = lake_cuts_[row];
        const float v = float((90 - north + (row + 0.5) * line / f.view.scale) / 180), y = float(f.origin.y + row * line);
        auto draw = [&](double left, double right) {
            left = std::max(left, west), right = std::min(right, east);
            if (left >= right) return;
            list->PrimReserve(6, 4);
            list->PrimRectUV(ImVec2(float(f.origin.x + (left - west) * f.view.scale), y),
                             ImVec2(float(f.origin.x + (right - west) * f.view.scale), float(y + line)),
                             ImVec2(float((left + 180) / 360), v), ImVec2(float((right + 180) / 360), v), IM_COL32_WHITE);
        };
        auto span = [&](double from, double to) {
            if (!whole) return draw(from, to);
            each_copy(from, to, west, east, [&](double shift) { draw(from + shift, to + shift); });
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

// Saklanan resmi bu kareye hazırlar; olmuyorsa (pencere büyürken, yüzey kurulamayınca) false. Görünüm değişirken
// eldeki resim kaydırılır, büyütülür; ancak yetmeyince yeniden çizilir. Durunca hep keskin olanı görünür.
bool MapView::update_layer(const Frame& shown) {
    if (canvas_.texture() && layered_.same_place(shown) && !camera_.needs_layer(layer_)) return true;
    if (!last_.same_place(shown)) return false;
    layer_ = camera_.new_layer();
    if (!canvas_list_) canvas_list_ = std::make_unique<ImDrawList>(ImGui::GetDrawListSharedData());
    ImDrawList* list = canvas_list_.get();
    list->_ResetForNewFrame();
    list->PushTextureID(ImGui::GetIO().Fonts->TexID);
    list->PushClipRect(im(layer_.origin), im({layer_.origin.x + layer_.size.x, layer_.origin.y + layer_.size.y}));
    paint_land(list, layer_);
    list->PopClipRect();
    list->PopTextureID();
    const bool done = canvas_.render(list, im(layer_.origin), int(std::lround(layer_.size.x * layer_.density)), int(std::lround(layer_.size.y * layer_.density)), float(layer_.density));
    layered_ = done ? shown : Frame{};
    list->_ClearFreeMemory();
    return done;
}

void MapView::draw_land(ImDrawList* list) {
    // Arka planda bitenler, artık gösterilmeseler de alınır; yoksa painting() hep doğru kalır, çizim hiç durmaz.
    load_detail();
    load_periods();
    const Frame& shown = camera_.frame();
    if (update_layer(shown)) {
        const Box box = placed(layer_, shown);
        // Çizim yüzeyinde satırlar alttan yukarı durur.
        list->AddImage(ImTextureID(canvas_.texture()), im({box.left, box.top}), im({box.right, box.bottom}), ImVec2(0, 1), ImVec2(1, 0));
    } else {
        paint_land(list, shown);
    }
    last_ = shown;
}

void MapView::paint_land(ImDrawList* list, const Frame& f) {
    const Reach reach(f);
    const double scale = f.view.scale;
    const bool close = scale > kProvinceScale && ground_;
    const float detail = float(kDetailPixels / scale);  // çizginin kalınlığına göre; daha incesi diken diken olur
    if (!close) {
        draw_texture(list, f, world_texture_);
        std::vector<World::Point> kept;
        for (const World::Ring& ring : world_.rings()) {
            if (!reach.sees(ring.low, ring.high) || reach.tiny(ring.low, ring.high)) continue;
            kept.clear();
            for (std::size_t i = 0; i < ring.points.size(); ++i) if (ring.detail[i] >= detail) kept.push_back(ring.points[i]);
            ImU32 color = ring.country == World::kLake ? kLakeColor : IM_COL32(16, 24, 34, scale > 12 ? 170 : 120);
            draw_line(list, f, reach, {kept.data(), kept.size()}, ring.low, ring.high, color, 1);
        }
        return;
    }
    const auto solid = [](Color c) { return IM_COL32(int(c.r), int(c.g), int(c.b), 255); };
    list->AddRectFilled(im(f.origin), im({f.origin.x + f.size.x, f.origin.y + f.size.y}), solid(kShallow));
    draw_texture(list, f, depth_, 0, solid(kDeep));
    draw_ground(list, f);
    // Çizgiler eşiği geçince birden değil, yakınlaştıkça belirir. Önemli olan üstte kalır.
    auto alpha = [&](double start, int full) { return int(full * smooth(float(start), float(start * 1.5), float(scale))); };
    const struct {
        Borders::Kind kind;
        ImU32 color;
        float width;
    } layers[] = {{Borders::Kind::Lake, kLakeColor, 1},  // tam sayı kalınlık, ImGui'de iki kat ucuzdur
                  {Borders::Kind::District, IM_COL32(16, 24, 34, alpha(kDistrictScale, 130)), 1},
                  {Borders::Kind::Province, IM_COL32(12, 18, 28, alpha(kProvinceScale, 160)), 2},
                  {Borders::Kind::Coast, IM_COL32(16, 24, 34, 200), 1},
                  {Borders::Kind::Country, IM_COL32(12, 16, 24, 230), 3}};
    const int level = Borders::level(detail);
    World::Point points[Borders::kLongest];
    for (const auto& layer : layers) {
        if (!(layer.color >> IM_COL32_A_SHIFT)) continue;
        for (const Borders::Line& line : borders_.lines(layer.kind)) {
            const World::Point low = line.low(), high = line.high();
            if (!reach.sees(low, high)) continue;
            const std::size_t count = borders_.points(line, level, points);
            // Kapalı olmayan küçük parça bir sınırın devamıdır; atlansa çizgi kesik kesik görünür.
            const bool closed = points[0].longitude == points[count - 1].longitude && points[0].latitude == points[count - 1].latitude;
            if (!closed || !reach.tiny(low, high)) draw_line(list, f, reach, {points, count}, low, high, layer.color, layer.width);
        }
    }
}

// Her enlemde renk, kenarların iki yanındaki kısa rampalar dışında sabittir. Dilimin üst ve alt çizgisinde rampaların
// uçları soldan sağa sıralanıp karşılıklı birleştirilir; üst üste binen rampalar toplanır. Böylece yarı saydam
// kuşaklar ne aralık bırakır ne üst üste biner, incecik kalanları da silikleşerek biter.
void MapView::draw_bands(ImDrawList* list, const Bands& bands, const std::vector<ImU32>& colors, double shift) {
    const Frame& f = camera_.frame();
    const double north = f.north(), south = f.south(), bend = kBandBend / (f.view.scale * f.density);
    const int count = int(colors.size()), rows = int(bands.latitudes.size());  // count: bands.count
    const float left = float(f.origin.x), right = float(f.origin.x + f.size.x);
    const int first = std::max(1, int(std::lower_bound(bands.latitudes.begin(), bands.latitudes.end(), north, std::greater<>()) - bands.latitudes.begin()));
    const int last = std::min(rows - 1, int(std::upper_bound(bands.latitudes.begin(), bands.latitudes.end(), south, std::greater<>()) - bands.latitudes.begin()));
    auto starts = [&](int row) { return &bands.starts[std::size_t(row) * count]; };
    auto defined = [&](int row) { return !std::isnan(*starts(row)); };

    // Görünen yinelemeler; bütün satırlarda aynı sayıda olsun ki çizgiler karşılıklı gelsin.
    float lowest = 1e9f, highest = -1e9f;
    for (int row = first - 1; row <= last; ++row) if (defined(row)) lowest = std::min(lowest, *starts(row)), highest = std::max(highest, *starts(row));
    if (first > last || lowest > highest) return;
    const int from = int(std::floor((f.west() + shift - highest) / 360)), to = int(std::floor((f.east() + shift - lowest) / 360)) + 1;
    const int points = (to - from + 1) * count * 2;

    std::vector<std::array<float, 4>> steps(count);  // kuşağın renginin öncekinden farkı
    auto channels = [](ImU32 c) { return std::array<float, 4>{float(c & 255), float(c >> 8 & 255), float(c >> 16 & 255), float(c >> 24)}; };
    for (int k = 0; k < count; ++k) {
        const auto color = channels(colors[k]), before = channels(colors[(k + count - 1) % count]);
        for (int c = 0; c < 4; ++c) steps[k][c] = color[c] - before[c];
    }
    const std::array<float, 4> outside = channels(colors.back());
    const ImVec2 white = ImGui::GetFontTexUvWhitePixel();

    // Bir çizginin noktaları; `slope` kenarın eğimi, bir derece enlemde kaydığı boylam. Yatık kenar daha geniş yumuşar.
    auto put_line = [&](double latitude, auto start, auto slope) {
        stops_.clear();
        double x = -1e300;  // yuvarlamadan ötürü bile geri gitmesin
        for (int turn = from; turn <= to; ++turn) {
            for (int k = 0; k < count; ++k) {
                x = std::max(x, f.origin.x + (start(k) - shift + turn * 360.0 - f.west()) * f.view.scale);
                const double half = kSoftness * (1 + std::fabs(slope(k))) / f.density;
                stops_.push_back({x - half, {}}), stops_.push_back({x + half, {}});
            }
        }
        // Çok yatık kenarın rampası komşu kenarı aşmaz; aşsa öbür kuşağın rengine bulaşırdı.
        for (int i = 2; i < points; i += 2) stops_[i].x = std::max(stops_[i].x, stops_[i - 2].x);
        for (int i = points - 3; i > 0; i -= 2) stops_[i].x = std::min(stops_[i].x, stops_[i + 2].x);
        for (int i = 0; i < points; i += 2) {
            for (int c = 0; c < 4; ++c) stops_[i].slope[c] = float(steps[i / 2 % count][c] / (stops_[i + 1].x - stops_[i].x)), stops_[i + 1].slope[c] = -stops_[i].slope[c];
        }
        std::sort(stops_.begin(), stops_.end(), [](const Stop& a, const Stop& b) { return a.x < b.x; });
        std::array<double, 4> color{outside[0], outside[1], outside[2], outside[3]}, change{};  // float, yakında uzun aralıkta tonu kaydırır
        const float y = float(f.origin.y + (north - latitude) * f.view.scale);
        list->PrimReserve(0, points);
        std::swap(line_, previous_line_), line_.clear();
        double before = stops_[0].x;
        for (const Stop& stop : stops_) {
            int shown[4];
            for (int c = 0; c < 4; ++c) {
                color[c] += change[c] * (stop.x - before), change[c] += stop.slope[c];
                shown[c] = std::clamp(int(std::lrint(color[c])), 0, 255);
            }
            list->PrimWriteVtx(ImVec2(float(stop.x), y), white, IM_COL32(shown[0], shown[1], shown[2], shown[3]));
            line_.push_back(float(stop.x)), before = stop.x;
        }
    };
    // Son iki çizginin arası
    auto connect = [&] {
        const ImDrawIdx below = list->_VtxCurrentIdx - points, above = below - points;
        list->PrimReserve(6 * (points - 1), 0);
        int unused = 6 * (points - 1);
        for (int i = 0; i + 1 < points; ++i) {
            const float *a = &previous_line_[i], *b = &line_[i];
            if (std::max(a[1], b[1]) <= left || std::min(a[0], b[0]) >= right || std::max(a[1] - a[0], b[1] - b[0]) < 0.01f) continue;
            for (ImDrawIdx index : {above + i, above + i + 1, below + i + 1, above + i, below + i + 1, below + i}) list->PrimWriteIdx(index);
            unused -= 6;
        }
        list->PrimUnreserve(unused, 0);
    };

    // Uzaktan bakınca satırlar pikselden sıktır; düz giden bir aralıkta yalnız ilki ve sonuncusu çizilir. `low` ve `high`,
    // aradaki satırların hepsine kBandBend'den yakın geçen doğruların eğimidir; her satır aralığı biraz daraltır.
    auto next_row = [&](int row) {
        std::array<double, PeriodCurves::kPeriods> low, high;
        low.fill(-1e9), high.fill(1e9);
        int next = row + 1;
        for (; next < last && defined(row) && defined(next) && defined(next + 1); ++next) {
            const double near = bands.latitudes[row] - bands.latitudes[next], far = bands.latitudes[row] - bands.latitudes[next + 1];
            if (far * f.view.scale > kBandLine) break;
            bool straight = true;
            for (int k = 0; k < count; ++k) {
                const double here = starts(next)[k] - starts(row)[k], slope = (starts(next + 1)[k] - starts(row)[k]) / far;
                low[k] = std::max(low[k], (here - bend) / near), high[k] = std::min(high[k], (here + bend) / near);
                straight &= slope >= low[k] && slope <= high[k];
            }
            if (!straight) break;
        }
        return next;
    };
    auto slope_between = [&](int row, int k) {  // satırla bir sonraki arasında
        return (starts(row + 1)[k] - starts(row)[k]) / std::max(1e-9, bands.latitudes[row] - bands.latitudes[row + 1]);
    };
    // Satırın kendisinde: sıçramanın kenarı, sıçradığı için yatık sayılmaz.
    auto slope_at = [&](int row, int k) {
        const double above = row > 0 && defined(row - 1) ? slope_between(row - 1, k) : 1e9;
        const double below = row + 1 < rows && defined(row + 1) ? slope_between(row, k) : 1e9;
        const double least = std::min(std::fabs(above), std::fabs(below));
        return least < 1e9 ? least : 0;
    };
    bool joined = false;  // son çizgi, bu satır aralığının üst kenarı
    for (int row = first - 1, next; row < last; row = next) {
        next = next_row(row);
        if (!defined(row) || !defined(next)) {
            joined = false;
            continue;
        }
        const double high = bands.latitudes[row], height = high - bands.latitudes[next];
        const double top = std::max(0.0, (high - north) / height), bottom = std::min(1.0, (high - south) / height);
        const int lines = std::max(1, int(std::ceil((bottom - top) * height * f.view.scale / kBandLine)));
        for (int i = joined ? 1 : 0; i <= lines; ++i) {
            const double part = top + (bottom - top) * i / lines;
            if (part <= 0 || part >= 1) {
                const int at = part <= 0 ? row : next;
                put_line(bands.latitudes[at], [&](int k) { return double(starts(at)[k]); }, [&](int k) { return slope_at(at, k); });
            } else {
                put_line(high - part * height, [&](int k) { return starts(row)[k] + part * (starts(next)[k] - starts(row)[k]); }, [&](int k) { return slope_between(row, k); });
            }
            if (i > 0) connect();
        }
        joined = true;
    }
}

void MapView::draw_night(ImDrawList* list, const Location& sun) {
    const Frame& f = camera_.frame();
    // Güneşin doğduğu ve battığı çizgi: tepe noktasından 90°50' uzaktaki çember.
    if (horizon_.empty() || horizon_sun_.latitude != sun.latitude || horizon_sun_.longitude != sun.longitude) {
        if (!night_.count || std::fabs(sun.latitude - night_latitude_) > kNightDrift) night_ = night_bands(sun.latitude), night_latitude_ = sun.latitude;
        horizon_sun_ = sun, horizon_.clear();
        const double radius = (90 - kStandardHorizon) * kDegree, phi = sun.latitude * kDegree;
        for (int i = 0; i <= 360; ++i) {
            double bearing = i * kDegree;
            double latitude = std::asin(std::sin(phi) * std::cos(radius) + std::cos(phi) * std::sin(radius) * std::cos(bearing));
            double longitude = std::atan2(std::sin(bearing) * std::sin(radius) * std::cos(phi),
                                          std::cos(radius) - std::sin(phi) * std::sin(latitude));
            horizon_.push_back({latitude / kDegree, sun.longitude + longitude / kDegree});
        }
    }
    draw_bands(list, night_, {kNightColor | ImU32(kNightVeil * 255) << IM_COL32_A_SHIFT, kNightColor}, -sun.longitude);  // gece, gündüz

    // Batıştan sonra giderek koyulaşan karanlık bir dokudur: kenarı olmadığından büyütülünce de düzgün görünür.
    // Güneş'in boylamına göredir; yer döndükçe kaydırılır, ancak mevsimle yeniden boyanır.
    if (std::fabs(sun.latitude - twilight_latitude_) > 0.02) {
        twilight_latitude_ = sun.latitude;
        std::vector<unsigned char> alphas(kTwilightWidth * kTwilightHeight);
        std::vector<float> hour(kTwilightWidth);
        for (int x = 0; x < kTwilightWidth; ++x) {
            hour[x] = float(std::cos(((x + 0.5) * 360 / kTwilightWidth - 180) * kDegree));
        }
        const float day = float(std::sin(kStandardHorizon * kDegree)), dark = float(std::sin(-18 * kDegree));
        for (int y = 0; y < kTwilightHeight; ++y) {
            double latitude = (90 - (y + 0.5) * 180 / kTwilightHeight) * kDegree;
            float a = float(std::sin(latitude) * std::sin(sun.latitude * kDegree));
            float b = float(std::cos(latitude) * std::cos(sun.latitude * kDegree));
            for (int x = 0; x < kTwilightWidth; ++x) {
                const float t = (day - (a + b * hour[x])) / (day - dark);  // güneşin yüksekliğinin sinüsünden
                alphas[y * kTwilightWidth + x] = static_cast<unsigned char>(std::lround(std::clamp(t, 0.0f, 1.0f) * kTwilightVeil * 255));
            }
        }
        fill_texture(twilight_, alphas);
    }
    draw_texture(list, f, twilight_, -sun.longitude / 360, kNightColor | IM_COL32_A_MASK);

    ImVec2 a = screen(horizon_[0].latitude, horizon_[0].longitude);
    for (std::size_t i = 1; i < horizon_.size(); ++i) {
        const ImVec2 b = screen(horizon_[i].latitude, horizon_[i].longitude);
        if (std::fabs(a.x - b.x) < 180 * f.view.scale) list->AddLine(a, b, IM_COL32(214, 181, 122, 90), 1.2f);
        a = b;
    }
}

void MapView::draw_shadow(ImDrawList* list, double time) {
    if (!(std::fabs(time - shadow_time_) < 15)) {  // gölge o sürede dokunun bir noktasından az kayar
        shadow_time_ = time;
        std::vector<unsigned char> alphas = eclipse_shadow(time, kTwilightWidth, kTwilightHeight);
        // Göz karanlığa alışır: az örtülmüş Güneş'in farkı da seçilsin.
        unsigned char veil[256];
        for (int i = 0; i < 256; ++i) veil[i] = static_cast<unsigned char>(std::lround(std::pow(i / 255.0, 0.8) * kShadowVeil * 255));
        for (unsigned char& alpha : alphas) alpha = veil[alpha];
        fill_texture(shadow_, alphas);
    }
    draw_texture(list, camera_.frame(), shadow_, 0, kNightColor | IM_COL32_A_MASK);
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

void MapView::load_periods() {
    if (!arrived(measuring_)) return;
    periods_ = measuring_.get(), periods_day_ = measuring_day_, periods_method_ = measuring_method_;
}

bool MapView::draw_periods(ImDrawList* list, double time, const Method& method) {
    const double midnight = std::floor(time / 86400) * 86400;
    const bool ready = periods_.count;
    if (!measuring_.valid() && (!ready || periods_day_ != midnight || !(periods_method_ == method))) {
        measuring_day_ = midnight, measuring_method_ = method;
        worker_.start([curves = curves_, midnight, method] { curves->start(midnight, method); });
        start_slices(worker_, PeriodCurves::kRows, [curves = curves_](int first, int last) { curves->measure(first, last); });
        start_slices(worker_, PeriodCurves::kRows, [curves = curves_](int first, int last) { curves->refine(first, last); });
        measuring_ = worker_.start([curves = curves_] { return curves->take(); });
    }
    if (!ready) return false;  // gün veya yöntem değişirken ise bir an önceki renkler kalır
    std::vector<ImU32> colors;
    for (int i = 0; i < PeriodCurves::kPeriods; ++i) colors.push_back((period_color(Period(i)) & ~IM_COL32_A_MASK) | ImU32(kPeriodsVeil * 255) << IM_COL32_A_SHIFT);
    draw_bands(list, periods_, colors, (time - midnight) / 240);  // yer 240 saniyede bir derece döner
    return true;
}

void MapView::draw_path(ImDrawList* list, const std::vector<Location>& path, ImU32 color) const {
    for (std::size_t i = 1; i < path.size(); ++i) {
        ImVec2 a = screen(path[i - 1].latitude, path[i - 1].longitude), b = screen(path[i].latitude, path[i].longitude);
        if (std::fabs(a.x - b.x) > 180 * camera_.frame().view.scale) continue;  // haritanın öbür ucundan sürer
        ImU32 alpha = ImU32(200 - 150 * i / path.size());
        list->AddLine(a, b, (color & 0x00FFFFFF) | alpha << IM_COL32_A_SHIFT, 1.6f);
    }
}

// Kalabalıktan başlayarak, adları birbirine değmeyen yerler. Durunca görünenden geniş bir alan için seçilir; harita
// kayarken adlar da onunla kayar, yenileri ancak alan bitince aranır. Yakınlaşırken ölçek biraz değiştikçe seçilir.
// Ne kadar küçük yerlere inileceğini her iki durumda da görünen alan belirler.
void MapView::find_labels(const Frame& f, ImFont* font) {
    const bool zooming = camera_.zooming();
    if (covers(labelled_, f)) {
        const double growth = f.view.scale / labelled_.view.scale;
        if (zooming ? growth > 0.94 && growth < 1.1 : growth == 1 && labels_wide_) return;
    }
    labels_wide_ = !zooming;
    const double margin = zooming ? 0.05 : kLabelMargin;
    labelled_ = f;
    labelled_.origin = {f.origin.x - margin * f.size.x, f.origin.y - margin * f.size.y};
    labelled_.size = {f.size.x * (1 + 2 * margin), f.size.y * (1 + 2 * margin)};

    labels_.clear();
    if (!zooming) places_.within(f.south(), f.north(), f.west(), f.east() - f.west(), kExaminedLabels, visible_);
    const int smallest = zooming || visible_.size() < kExaminedLabels ? INT_MAX : visible_.back();  // sıraları nüfusa göredir
    const double west = labelled_.west(), width = labelled_.east() - west, turn = 360 * f.view.scale;
    places_.within(labelled_.south(), labelled_.north(), west, width, zooming ? kExaminedLabels : 3 * kExaminedLabels, visible_);
    int shown = 0;
    std::vector<ImVec4> boxes;
    const float half = font->FontSize / 2 + 3;
    for (int i : visible_) {
        if (i > smallest || shown == kMaximumLabels) break;
        const Place place = places_.at(std::size_t(i));
        double east = std::remainder(place.location.longitude - west, 360.0);
        if (east < 0) east += 360;
        const float x = float(east * f.view.scale), y = float((labelled_.north() - place.location.latitude) * f.view.scale);
        ImVec4 box(x - 8, y - half, x + 14, y + half);
        auto free = [&] {
            return std::none_of(boxes.begin(), boxes.end(), [&](const ImVec4& b) { return box.x < b.z && b.x < box.z && box.y < b.w && b.y < box.w; });
        };
        if (!free()) continue;  // yazıyı ölçmek pahalıdır; çoğu yer daha adı eklenmeden elenir
        box.z += font->CalcTextSizeA(font->FontSize, 1e6f, 0, place.name.data(), place.name.data() + place.name.size()).x;
        if (!free()) continue;
        labels_.push_back(place);
        const ScreenPoint point = f.screen(place.location.latitude, place.location.longitude);
        shown += point.x >= f.origin.x && point.x <= f.origin.x + f.size.x && point.y >= f.origin.y && point.y <= f.origin.y + f.size.y;
        // Bütün dünya görünürken alanın iki ucu aynı yerdir; uçtaki ad öbür uçta da yer tutar.
        for (double shift : {0.0, -turn, turn}) {
            if (shift != 0 && (width < 360 || box.z + shift < -8 || box.x + shift > turn + kWidestLabel)) continue;
            boxes.emplace_back(float(box.x + shift), box.y, float(box.z + shift), box.w);
        }
    }
}

void MapView::draw_labels(ImDrawList* list, ImFont* font, const Location& pin) {
    const Frame& f = camera_.frame();
    find_labels(f, font);
    for (const Place& place : labels_) {
        const ImVec2 point = screen(place.location.latitude, place.location.longitude);
        if (point.x < f.origin.x || point.x > f.origin.x + f.size.x || point.y < f.origin.y || point.y > f.origin.y + f.size.y) continue;
        const char *begin = place.name.data(), *end = begin + place.name.size();
        list->AddCircleFilled(point, 3.5f, IM_COL32(11, 14, 20, 220));
        list->AddCircleFilled(point, 2.2f, IM_COL32(204, 211, 223, 255));
        const bool pinned = place.location.latitude == pin.latitude && place.location.longitude == pin.longitude;
        ImVec2 text(point.x + (pinned ? 13 : 7), point.y - font->FontSize / 2);
        for (ImVec2 d : {ImVec2(-1, 0), ImVec2(1, 0), ImVec2(0, -1), ImVec2(1, 1)}) {
            list->AddText(font, font->FontSize, ImVec2(text.x + d.x, text.y + d.y), IM_COL32(8, 14, 24, 170), begin, end);
        }
        list->AddText(font, font->FontSize, text, IM_COL32(236, 234, 228, 255), begin, end);
    }
}
