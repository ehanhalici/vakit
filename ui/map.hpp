// Dünya haritası (eşit aralıklı izdüşüm): kaydırma, yakınlaştırma, arazi, sınırlar,
// yer adları, gece ve vakit örtüsü. ImGui çizim listesine çizer.
#pragma once

#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <vector>

#include "gl.hpp"
#include "imgui.h"
#include "../src/places.hpp"
#include "../src/prayer.hpp"

class MapView {
public:
    struct Click {
        double latitude, longitude;
        const vakit::Place* place;  // adı görünen bir yere tıklandıysa
    };

    using ReadBorders = std::function<std::unique_ptr<const vakit::Borders>()>;
    // `read_borders`, ilk yakınlaşmada başka iş parçacığında çağrılır.
    MapView(const vakit::Places& places, const vakit::World& world, ReadBorders read_borders);

    // Dünya dokusunu belleğe boyar; uzun sürer, GL kullanmaz. `width` 4320 veya 2160 piksel.
    static std::vector<ImU32> paint(const vakit::World& world, int width);
    // Boyananı GL'ye yükler. Bağlam kaybolursa ikisi de yeniden çağrılır.
    void upload(const std::vector<ImU32>& world);
    // Harita artık görünmüyor: yeniden üretilebilenleri bırakır. Bağlam geçerli olmalı.
    void release();

    // Bütün dünyayı gösterir; geçiş yumuşaktır.
    void show_world();
    void fly_to(double latitude, double longitude, float pixels_per_degree);

    // Geçerli pencerenin tamamına yerleşir; fareyi işler. `center`, panellerin
    // örtmediği alandır. Bütün dünya gösterilirken ortada `latitude` enlemi durur; sığıyorsa
    // ekvator. `cover` ise kutupların ötesinde boşluk kalmayacak kadar yakındır.
    // Tıklama varsa döner.
    std::optional<Click> update(ImVec2 center_min, ImVec2 center_max, double latitude, bool cover);
    // Ortadaki noktaya yakınlaşır (factor > 1) veya uzaklaşır.
    void zoom(double factor);
    // İki parmak: ortaları `center`'a `pan` kadar kayarak geldi, araları `ratio` katına çıktı.
    void pinch(ImVec2 center, double ratio, ImVec2 pan);

    void draw_land(ImDrawList* list);
    void draw_night(ImDrawList* list, const vakit::Location& subsolar);
    // Gecenin yerine: her yer, o anda içinde bulunduğu vaktin rengiyle. İlk hesap telefonda bir saniye
    // sürebildiğinden arka plandadır; renkler henüz hazır değilse çizmez ve false döner.
    bool draw_periods(ImDrawList* list, double time, const vakit::Method& method);
    static ImU32 period_color(vakit::Period period);
    void draw_labels(ImDrawList* list, ImFont* font);
    // Yer üstünde ilerleyen bir noktanın yolu; ileriye doğru soluklaşır.
    void draw_path(ImDrawList* list, const std::vector<vakit::Location>& path, ImU32 color) const;

    // En yakın dünya kopyasındaki ekran noktası.
    ImVec2 screen(double latitude, double longitude) const;
    // Geçiş sürüyor; art arda çizmek gerekir.
    bool moving() const;
    // Arka planda hazırlananlar bekleniyor.
    bool painting() const { return painting_.valid() || detail_loading_.valid(); }
    double pixels_per_degree() const { return view_.scale * density_; }
    bool hovered() const { return hovered_; }
    double mouse_latitude() const;
    double mouse_longitude() const;

private:
    struct View {
        double latitude = 0, longitude = 0, scale = 0;  // scale: piksel / derece
        bool operator==(const View& o) const { return latitude == o.latitude && longitude == o.longitude && scale == o.scale; }
    };
    // Haritanın ekrandaki yeri; yer değişmeden yalnız `view` kayıyorsa çizilmiş katman da kaydırılır.
    struct Frame {
        View view;
        ImVec2 origin, size, middle, area;
        double density = 0;
        bool detailed = false;
        bool same_place(const Frame& o) const;
    };
    // Yalnız yakında gereken, büyük veriler
    struct Detail {
        std::unique_ptr<const vakit::Borders> borders;
        std::vector<ImU32> ground, water;  // ekran kartına yüklenince boşalır
    };
    struct Label {
        const vakit::Place* place;
        ImVec2 point;
    };

    void clamp(View& view) const;
    void draw_texture(ImDrawList* list, unsigned texture, double shift = 0) const;
    void load_detail();
    void paint_land(ImDrawList* list);
    bool update_layer(const Frame& frame);
    void draw_ground(ImDrawList* list);
    std::vector<ImU32> paint_periods(double midnight, const vakit::Method& method);
    void cut_rows(vakit::Borders::Kind kind, std::vector<std::vector<float>>& rows) const;
    void draw_line(ImDrawList* list, const vakit::Borders::Line& line, ImU32 color, float width) const;
    void find_labels(ImFont* font);

    const vakit::Places& places_;
    const vakit::World& world_;
    unsigned world_texture_ = 0, ground_ = 0, water_ = 0, night_ = 0, periods_ = 0;
    View view_, target_;
    ImVec2 origin_, size_, middle_, area_;  // pencere ve görünen alan, dp
    double west_ = 0, east_ = 0, north_ = 0, south_ = 0;  // çizilen aralık, derece
    double density_ = 1;                    // dp başına piksel
    bool whole_world_ = true, hovered_ = false;
    std::vector<ImVec2> positions_;  // bütün yerlerin boylamı ve enlemi; görünmeyenler hızla elenir
    std::vector<Label> labels_;
    std::vector<std::vector<float>> coast_cuts_, lake_cuts_;  // satır başına kesişim boylamları
    double night_latitude_ = 1e9;
    ReadBorders read_borders_;
    Detail detail_;
    std::future<Detail> detail_loading_;
    // Kara ve sınırlar on binlerce noktadır. Görünenden geniş bir katmana bir kez çizilir.
    Canvas layer_;
    std::unique_ptr<ImDrawList> layer_list_;
    Frame layer_frame_, last_frame_;  // katmanın ve bir önceki karenin yeri
    ImVec2 layer_low_, layer_size_;   // katmanın köşesi ve boyu, dp
    double periods_day_ = 0, painting_day_ = 0;  // vakit dokusunun ve boyanmakta olanın günü
    vakit::Method periods_method_, painting_method_, calendars_method_;
    bool periods_ready_ = false;
    std::vector<vakit::PrayerCalendar> calendars_;  // dokunun her satırının enlemi için
    std::future<std::vector<ImU32>> painting_;  // calendars_'ı kullanır; ondan önce yok edilmeli
};
