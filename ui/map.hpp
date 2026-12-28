// Dünya haritası: arazi, sınırlar, yer adları, gece ve vakit örtüsü. ImGui çizim listesine çizer; nereyi
// gösterdiğini Camera bilir, renk kuşaklarının yerini Bands; uzun süren işleri Worker yapar.
#pragma once

#include <cmath>
#include <future>
#include <memory>
#include <optional>
#include <vector>

#include "bands.hpp"
#include "camera.hpp"
#include "gl.hpp"
#include "imgui.h"
#include "worker.hpp"
#include "../src/places.hpp"
#include "../src/prayer.hpp"

class MapView {
public:
    struct Click {
        double latitude, longitude;
        std::optional<vakit::Place> place;  // adı görünen bir yere tıklandıysa
    };

    // Verilenler haritadan ve işçinin son işinden uzun yaşamalı.
    MapView(const vakit::Places& places, const vakit::World& world, const vakit::Borders& borders, Worker& worker);
    ~MapView();

    // Dünya dokusunu belleğe boyar; uzun sürer, GL kullanmaz. `width` 4320 veya 2160 piksel.
    static std::vector<ImU32> paint(const vakit::World& world, int width);
    // Boyananı GL'ye yükler. Bağlam kaybolursa ikisi de yeniden çağrılır.
    void upload(const std::vector<ImU32>& world);
    // Harita artık görünmüyor: yeniden üretilebilenleri bırakır. Bağlam geçerli olmalı.
    void release();

    // Bütün dünyayı gösterir; geçiş yumuşaktır.
    void show_world() { camera_.show_world(); }
    void fly_to(double latitude, double longitude, double scale) { camera_.fly_to(latitude, longitude, scale); }  // scale: dp / derece
    void zoom(double factor) { camera_.zoom(factor); }  // ortadaki noktaya
    void pinch(ImVec2 center, double ratio, ImVec2 pan) { camera_.pinch({center.x, center.y}, ratio, {pan.x, pan.y}); }

    // Geçerli pencerenin tamamına yerleşir; fareyi işler. `center`, panellerin örtmediği alandır;
    // `latitude` ile `cover` için bkz. Camera::place. Tıklama varsa döner.
    std::optional<Click> update(ImVec2 center_min, ImVec2 center_max, double latitude, bool cover);

    void draw_land(ImDrawList* list);
    void draw_night(ImDrawList* list, const vakit::Location& subsolar);
    // Güneş tutulurken Ay'ın yere düşen gölgesi
    void draw_shadow(ImDrawList* list, double time);
    // Gecenin yerine: her yer, o anda içinde bulunduğu vaktin rengiyle. İlk hesap telefonda bir saniye
    // sürebildiğinden arka plandadır; renkler henüz hazır değilse çizmez ve false döner.
    bool draw_periods(ImDrawList* list, double time, const vakit::Method& method);
    static ImU32 period_color(vakit::Period period);
    void draw_labels(ImDrawList* list, ImFont* font, const vakit::Location& pin);  // pin: seçili yer; işareti adını örtmesin
    // Yer üstünde ilerleyen bir noktanın yolu; ileriye doğru soluklaşır.
    void draw_path(ImDrawList* list, const std::vector<vakit::Location>& path, ImU32 color) const;

    // En yakın dünya kopyasındaki ekran noktası.
    ImVec2 screen(double latitude, double longitude) const;
    // Görünüm değişiyor; art arda çizmek gerekir.
    bool moving() const { return camera_.moving(); }
    // Arka planda hazırlananlar bekleniyor.
    bool painting() const { return measuring_.valid() || detail_loading_.valid(); }
    double pixels_per_degree() const { return camera_.frame().view.scale * camera_.frame().density; }
    bool hovered() const { return hovered_; }
    double mouse_latitude() const { return camera_.frame().latitude_at(ImGui::GetIO().MousePos.y); }
    double mouse_longitude() const { return camera_.frame().longitude_at(ImGui::GetIO().MousePos.x); }

private:
    // Yalnız yakında gereken dokular. Kıyı orada çizgiden kesilir; kara ve su ayrı durur.
    struct Detail {
        std::vector<ImU32> ground;
        std::vector<unsigned char> depth;  // sığ suyun üstüne binen koyuluk
    };

    void load_detail();
    void load_periods();
    bool update_layer(const Frame& shown);
    void paint_land(ImDrawList* list, const Frame& f);
    void draw_ground(ImDrawList* list, const Frame& f);
    // Renk kuşakları; `shift` derece batıya kaymış. Kenarları ekranın pikselinde yumuşar.
    void draw_bands(ImDrawList* list, const Bands& bands, const std::vector<ImU32>& colors, double shift);
    void cut_rows(const Frame& f, vakit::Borders::Kind kind, std::vector<std::vector<float>>& rows) const;
    void find_labels(const Frame& f, ImFont* font);

    const vakit::Places& places_;
    const vakit::World& world_;
    const vakit::Borders& borders_;
    Worker& worker_;
    Camera camera_;
    bool hovered_ = false;
    unsigned world_texture_ = 0, ground_ = 0, depth_ = 0, twilight_ = 0, shadow_ = 0;
    std::future<Detail> detail_loading_;

    // Kara ve sınırlar on binlerce noktadır. Görünenden geniş bir yüzeye bir kez çizilir (bkz. Camera::new_layer).
    Canvas canvas_;
    std::unique_ptr<ImDrawList> canvas_list_;
    Frame layer_;            // yüzeydeki resmin yeri
    Frame layered_, last_;  // resim çizilirken ve bir önceki karede görünen
    std::vector<std::vector<float>> coast_cuts_, lake_cuts_;  // satır başına kesişim boylamları

    std::vector<vakit::Place> labels_;  // adı yazılan yerler
    Frame labelled_;            // labels_ bu alan için seçildi
    bool labels_wide_ = false;  // görünenden geniş mi?
    std::vector<int> visible_;  // find_labels'ın geçici listesi; belleği yeniden kullanılır

    double twilight_latitude_ = 1e9;        // alaca karanlık dokusu bu mevsim içindir
    double shadow_time_ = NAN;              // gölge dokusu bu an içindir
    vakit::Location horizon_sun_;           // horizon_ bu tepe noktası içindir
    std::vector<vakit::Location> horizon_;  // Güneş'in doğduğu ve battığı çizgi
    Bands night_;                           // onun gece yanı
    double night_latitude_ = 0;             // Güneş bu enlemdeyken

    const std::shared_ptr<PeriodCurves> curves_;  // yalnız arka plandaki işler kullanır
    std::future<Bands> measuring_;
    Bands periods_;  // hazır değilse boş
    double periods_day_ = 0, measuring_day_ = 0;  // eğrilerin ve çıkarılmakta olanların günü
    vakit::Method periods_method_, measuring_method_;
    // draw_bands'in geçici listeleri; bellekleri yeniden kullanılır
    struct Stop {
        double x;  // yakında dünyanın öbür ucu milyonlarca piksel öteye düşer, float yetmez
        std::array<float, 4> slope;  // buradan sonra rengin değişme hızına eklenen
    };
    std::vector<Stop> stops_;
    std::vector<float> line_, previous_line_;
};
