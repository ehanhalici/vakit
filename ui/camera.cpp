#include "camera.hpp"

#include <algorithm>

namespace {

constexpr double kStretch = 1.5, kShrink = 0.6;  // saklanan resim en çok bu kadar büyütülür, küçültülür
constexpr double kWiden = 1.35;  // uzaklaşırken çizilen resmin tuttuğu fazla yer
constexpr double kSidePixels = 512, kAbovePixels = 256;  // resmin görünenden taşan payı
constexpr double kFarthest = 3600;  // boylam bunu aşınca on tur geri alınır; hep aynı yöne sürüklemek duyarlığı yemesin

double finite(double value, double fallback) { return std::isfinite(value) ? value : fallback; }

}  // namespace

double wrap(double longitude) { return std::remainder(longitude, 360.0); }

ScreenPoint Frame::screen(double latitude, double longitude) const {
    return {middle.x + wrap(longitude - view.longitude) * view.scale, middle.y - (latitude - view.latitude) * view.scale};
}

double Frame::latitude_at(double y) const { return std::clamp(view.latitude - (y - middle.y) / view.scale, -90.0, 90.0); }
double Frame::longitude_at(double x) const { return wrap(view.longitude + (x - middle.x) / view.scale); }

bool Frame::same_place(const Frame& o) const {
    auto same = [](ScreenPoint a, ScreenPoint b) { return a.x == b.x && a.y == b.y; };
    return same(origin, o.origin) && same(size, o.size) && same(middle, o.middle) && bottom == o.bottom && density == o.density;
}

Box placed(const Frame& layer, const Frame& shown) {
    const double ratio = shown.view.scale / layer.view.scale;
    const double left = shown.middle.x + (layer.origin.x - layer.middle.x) * ratio + (layer.view.longitude - shown.view.longitude) * shown.view.scale;
    const double top = shown.middle.y + (layer.origin.y - layer.middle.y) * ratio - (layer.view.latitude - shown.view.latitude) * shown.view.scale;
    return {left, top, left + layer.size.x * ratio, top + layer.size.y * ratio};
}

bool covers(const Frame& layer, const Frame& shown) {
    if (!(layer.view.scale > 0)) return false;  // daha çizilmedi
    const double ratio = shown.view.scale / layer.view.scale;
    if (!(ratio >= kShrink && ratio <= kStretch)) return false;
    const Box box = placed(layer, shown);
    return box.left <= shown.origin.x && box.top <= shown.origin.y && box.right >= shown.origin.x + shown.size.x && box.bottom >= shown.bottom;
}

bool Camera::needs_layer(const Frame& layer) const {
    if (!covers(layer, frame_)) return true;
    if (moving()) return false;
    // Durunca keskin olmalı. Kaydırma resmi tam piksel oynatır, yeniden çizmek gerekmez; yalnız payının yarısı
    // bittiyse ortalanır ki bir sonraki kaydırma onu beklemesin.
    const double pixels = frame_.view.scale * frame_.density;
    const double x = (layer.view.longitude - frame_.view.longitude) * pixels, y = (layer.view.latitude - frame_.view.latitude) * pixels;
    auto whole = [](double value) { return std::fabs(value - std::round(value)) < 0.01; };
    return layer.view.scale != frame_.view.scale || !whole(x) || !whole(y) ||
           std::fabs(x) > (layer.size.x - frame_.size.x) * frame_.density / 4 ||
           std::fabs(y) > (layer.size.y - (frame_.bottom - frame_.origin.y)) * frame_.density / 4;
}

Frame Camera::new_layer() const {
    const Frame& shown = frame_;
    const double density = shown.density;
    const double width = std::ceil(shown.size.x * density), height = std::ceil((shown.bottom - shown.origin.y) * density);
    const double side = std::floor(std::min(width / 2, kSidePixels)), above = std::floor(std::min(height / 4, kAbovePixels));
    Frame layer = shown;
    layer.origin = {shown.origin.x - side / density, shown.origin.y - above / density};
    layer.size = {(width + 2 * side) / density, (height + 2 * above) / density};
    // Gidilen yer şimdiki görünümü örtüyorsa doğrudan o çizilir; varınca yeniden çizmek gerekmez.
    layer.view = target_;
    if ((!arrived() || !zooming()) && covers(layer, shown)) return layer;
    // Ölçek değişiyor: resim, gidilen yöne doğru olabildiğince uzun yetsin.
    layer.view = shown.view;
    double& scale = layer.view.scale;
    if (trend_ < 0) {  // daha geniş bir yeri tutar
        scale = std::max(scale / kWiden, std::min(scale, shown.size.x / 360));
    } else if (zooming()) {  // taşan paylar kadar yakındır
        scale *= std::min(1 / kShrink, std::min(layer.size.x / shown.size.x, layer.size.y / (shown.bottom - shown.origin.y)));
        scale = std::min(scale, std::max(shown.view.scale, arrived() ? kMaximumScale : target_.scale));
        if (!covers(layer, shown)) scale = shown.view.scale;  // panel görünümü ortadan kaydırmış olabilir
    }
    return layer;
}

void Camera::place(ScreenPoint origin, ScreenPoint size, ScreenPoint area_low, ScreenPoint area_high, double density, double latitude, bool cover) {
    size = {std::max(1.0, finite(size.x, 1)), std::max(1.0, finite(size.y, 1))};
    frame_.origin = origin, frame_.size = size;
    frame_.middle = {(area_low.x + area_high.x) / 2, (area_low.y + area_high.y) / 2};
    frame_.bottom = area_high.y, frame_.density = std::max(1.0, finite(density, 1));
    visible_height_ = std::max(1.0, area_high.y - area_low.y);
    least_scale_ = cover ? visible_height_ / 180 : 0;
    View& view = frame_.view;
    if (view.scale == 0) view.scale = size.x / 360, target_.scale = std::max(target_.scale, view.scale);  // gidilecek yer önceden verilmiş olabilir
    // Hedefin ölçeği hemen sınırına çekilir: girdiler ona böler, sıfır kalırsa boylam sonsuz olur.
    if (whole_world_) target_ = {finite(latitude, 0), view.longitude - wrap(view.longitude), least_scale_};
    clamp(target_);
}

void Camera::clamp(View& view) const {
    view.scale = std::clamp(finite(view.scale, frame_.size.x / 360), frame_.size.x / 360, kMaximumScale);
    const double edge = std::max(0.0, 90 - visible_height_ / 2 / view.scale);
    view.latitude = std::clamp(finite(view.latitude, 0), -edge, edge);
    view.longitude = finite(view.longitude, 0);
}

void Camera::fly_to(double latitude, double longitude, double scale) {
    whole_world_ = false;
    target_ = {latitude, frame_.view.longitude + wrap(finite(longitude, 0) - frame_.view.longitude), std::max(target_.scale, scale)};
    clamp(target_);
}

void Camera::zoom(double factor) {
    whole_world_ = false;
    target_.scale *= std::clamp(finite(factor, 1), 1e-3, 1e3);
    clamp(target_);
}

void Camera::drag(double dx, double dy) {
    if (!std::isfinite(dx) || !std::isfinite(dy)) return;
    whole_world_ = false;
    View& view = frame_.view;
    view.longitude -= dx / view.scale;
    view.latitude += dy / view.scale;
    clamp(view);
    target_ = view;
}

void Camera::wheel(ScreenPoint cursor, double ticks) {
    const double x = cursor.x - frame_.middle.x, y = cursor.y - frame_.middle.y;
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(ticks)) return;
    whole_world_ = false;
    const double longitude = target_.longitude + x / target_.scale, latitude = target_.latitude - y / target_.scale;
    target_.scale = std::max(target_.scale * std::pow(1.25, std::clamp(ticks, -100.0, 100.0)), least_scale_);
    clamp(target_);
    target_.longitude = longitude - x / target_.scale;
    target_.latitude = latitude + y / target_.scale;
    clamp(target_);
}

void Camera::pinch(ScreenPoint center, double ratio, ScreenPoint pan) {
    View& view = frame_.view;
    const double x = center.x - frame_.middle.x, y = center.y - frame_.middle.y;
    if (view.scale == 0 || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(pan.x) || !std::isfinite(pan.y) || !(ratio > 0)) return;
    whole_world_ = false;
    // Parmakların altındaki yer parmaklarla birlikte gider.
    const double longitude = view.longitude + (x - pan.x) / view.scale, latitude = view.latitude - (y - pan.y) / view.scale;
    view.scale = std::max(view.scale * std::min(ratio, 1e3), least_scale_);
    clamp(view);
    view.longitude = longitude - x / view.scale;
    view.latitude = latitude + y / view.scale;
    clamp(view);
    target_ = view;
}

void Camera::advance(double seconds) {
    View& view = frame_.view;
    target_.scale = std::max(target_.scale, least_scale_);
    clamp(target_);
    const double t = 1 - std::exp(-12.0 * std::clamp(finite(seconds, 0), 0.0, 0.1));
    const double ratio = target_.scale / view.scale;
    view.scale *= std::pow(ratio, t);
    // Merkez, ölçekle birlikte ilerler ki yakınlaşırken imlecin altı kaymasın.
    const double s = std::fabs(ratio - 1) > 1e-4 ? (1 / view.scale - ratio / target_.scale) / (1 / target_.scale - ratio / target_.scale) : t;
    view.longitude += (target_.longitude - view.longitude) * s;
    view.latitude += (target_.latitude - view.latitude) * s;
    clamp(view);
    if (std::fabs(view.longitude) > kFarthest) {
        const double turns = view.longitude - wrap(view.longitude);
        view.longitude -= turns, target_.longitude -= turns;
    }
    if (arrived()) view = target_;

    still_ = view == last_ ? std::min(still_ + 1, kSettled) : 0;
    steady_ = view.scale == last_.scale ? std::min(steady_ + 1, kSettled) : 0;
    if (steady_ == 0 && last_.scale > 0) trend_ = view.scale - last_.scale;
    last_ = view;
}

bool Camera::arrived() const {
    const View& view = frame_.view;
    if (view.scale == 0) return true;  // daha ilk kare çizilmedi
    const double distance = std::fabs(target_.longitude - view.longitude) + std::fabs(target_.latitude - view.latitude);
    return distance * view.scale <= 0.05 && std::fabs(target_.scale / view.scale - 1) <= 1e-4;
}
