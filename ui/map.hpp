// Dünya haritası (eşit aralıklı izdüşüm): kaydırma, yakınlaştırma, arazi, sınırlar,
// yer adları ve gece örtüsü. ImGui çizim listesine çizer.
#pragma once

#include <optional>
#include <vector>

#include "imgui.h"
#include "../src/places.hpp"

class MapView {
public:
    struct Click {
        double latitude, longitude;
        const vakit::Place* place;  // adı görünen bir yere tıklandıysa
    };

    MapView(const vakit::Places& places, const vakit::World& world, const vakit::Borders& borders);  // GL bağlamı ister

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

    void draw_land(ImDrawList* list);
    void draw_night(ImDrawList* list, const vakit::Location& subsolar);
    void draw_labels(ImDrawList* list, ImFont* font);
    // Yer üstünde ilerleyen bir noktanın yolu; ileriye doğru soluklaşır.
    void draw_path(ImDrawList* list, const std::vector<vakit::Location>& path, ImU32 color) const;

    // En yakın dünya kopyasındaki ekran noktası.
    ImVec2 screen(double latitude, double longitude) const;
    // Geçiş sürüyor; art arda çizmek gerekir.
    bool moving() const;
    bool hovered() const { return hovered_; }
    double mouse_latitude() const;
    double mouse_longitude() const;

private:
    struct View {
        double latitude = 0, longitude = 0, scale = 0;  // scale: piksel / derece
    };
    struct Label {
        const vakit::Place* place;
        ImVec2 point;
    };

    void clamp(View& view) const;
    void draw_texture(ImDrawList* list, unsigned texture) const;
    void draw_ground(ImDrawList* list);
    void cut_rows(vakit::Borders::Kind kind, std::vector<std::vector<float>>& rows) const;
    void draw_line(ImDrawList* list, const vakit::Borders::Line& line, ImU32 color, float width) const;
    void find_labels(ImFont* font);

    const vakit::Places& places_;
    const vakit::World& world_;
    const vakit::Borders& borders_;
    unsigned world_texture_ = 0, ground_ = 0, water_ = 0, night_ = 0;
    View view_, target_;
    ImVec2 origin_, size_, middle_, area_;  // pencere ve görünen alan
    bool whole_world_ = true, hovered_ = false;
    std::vector<Label> labels_;
    std::vector<std::vector<float>> coast_cuts_, lake_cuts_;  // satır başına kesişim boylamları
    double night_latitude_ = 1e9, night_longitude_ = 1e9;
};
