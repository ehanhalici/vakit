// Harita konumunu rastgele hareketlerle sınar: ne yapılırsa yapılsın konum sonlu ve sınırlar içinde kalmalı,
// imlecin altı kaymamalı, saklanan resim hep yeri doldurmalı, geçişler bitmeli.
#include "../ui/camera.hpp"

#include <atomic>
#include <cmath>
#include <limits>
#include <random>

#include "check.hpp"

namespace {

struct Hand {  // rastgele kullanıcı
    std::mt19937 random;
    double between(double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); }
    bool chance(double part) { return between(0, 1) < part; }
    // Çoğu makul, arada bir uçta veya bozuk
    double wild(double low, double high) {
        const double extremes[] = {0, 1e300, -1e300, 1e9, -1e9, std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), std::nan("")};
        return chance(0.02) ? extremes[random() % std::size(extremes)] : between(low, high);
    }
};

struct Window {
    ScreenPoint size, low, high;
    double density, latitude;
    bool cover;
};

Window random_window(Hand& hand) {
    Window w;
    w.size = {std::round(hand.between(320, 3840)), std::round(hand.between(320, 2160))};
    w.density = hand.chance(0.5) ? 1 : std::max(1.0, std::min(hand.between(1, 4), 4000 / w.size.x));
    w.low = {0, hand.chance(0.5) ? 0 : std::round(hand.between(0, 122))};
    w.high = {w.size.x, w.size.y - (hand.chance(0.3) ? 0 : std::round(hand.between(0, w.size.y - w.low.y - 40)))};
    w.latitude = hand.between(-20, 20), w.cover = hand.chance(0.5);
    return w;
}

void place(Camera& camera, const Window& w) { camera.place({0, 0}, w.size, w.low, w.high, w.density, w.latitude, w.cover); }

std::string text(const Frame& f) {
    char out[200];
    std::snprintf(out, sizeof out, "%.6g %.6g @ %.6g, %gx%g", f.view.latitude, f.view.longitude, f.view.scale, f.size.x, f.size.y);
    return out;
}

void check_frame(const Camera& camera, const Window& w) {
    const Frame& f = camera.frame();
    const double height = w.high.y - w.low.y;
    for (const View& v : {f.view, camera.target()}) {
        const double edge = std::max(0.0, 90 - height / 2 / v.scale);
        check(std::isfinite(v.latitude) && std::isfinite(v.longitude) && v.scale >= w.size.x / 360 - 1e-9 && v.scale <= Camera::kMaximumScale &&
                  std::fabs(v.latitude) <= edge + 1e-9, "konum sınırın dışında: %s", text(f).c_str());
    }
    check(std::fabs(f.view.longitude) < 1e4 + 1e6 / f.view.scale * 360, "boylam birikti: %s", text(f).c_str());
    check(f.east() - f.west() <= 360 + 1e-6, "bir turdan geniş görünüm: %s", text(f).c_str());
}

// Rastgele her şey: pencere değişir, girdiler bozuk da olabilir.
void test_random(int game) {
    Hand hand{std::mt19937(unsigned(game))};
    Camera camera;
    Window w = random_window(hand);
    Frame layer;
    for (int step = 0; step < 100000; ++step) {
        if (hand.chance(0.002)) w = random_window(hand);
        place(camera, w);
        const ScreenPoint cursor{hand.wild(0, w.size.x), hand.wild(0, w.size.y)};
        switch (hand.random() % 12) {
            case 0: camera.wheel(cursor, hand.wild(-3, 3)); break;
            case 1: camera.wheel(cursor, hand.random() % 2 ? 1 : -1); break;
            case 2: camera.drag(hand.wild(-300, 300), hand.wild(-300, 300)); break;
            case 6: camera.drag(std::round(hand.between(-60, 60)) / w.density, std::round(hand.between(-60, 60)) / w.density); break;  // tam piksel
            case 3: camera.pinch(cursor, hand.wild(0.8, 1.25), {hand.wild(-40, 40), hand.wild(-40, 40)}); break;
            case 4: if (hand.chance(0.1)) camera.show_world(); break;
            case 5: if (hand.chance(0.1)) camera.fly_to(hand.wild(-90, 90), hand.wild(-180, 180), hand.wild(1, 100)); break;
            case 7: if (hand.chance(0.1)) camera.zoom(hand.wild(0.3, 3)); break;
            default: break;
        }
        camera.advance(hand.wild(0, 0.05));
        check_frame(camera, w);

        // Haritanın saklanan resmi (ui/map.cpp): yenisi istenince yeri hep doldurmalı.
        const Frame& shown = camera.frame();
        if (camera.needs_layer(layer) || !layer.same_place(camera.new_layer())) {
            layer = camera.new_layer();
            check(covers(layer, shown), "yeni resim yetersiz: %s, resim %s", text(shown).c_str(), text(layer).c_str());
            check(layer.east() - layer.west() <= 724, "resim iki turdan geniş: %s", text(layer).c_str());
        }
        // Resimdeki bir nokta, haritadaki yeriyle aynı pikselde olmalı.
        const Box box = placed(layer, shown);
        auto off_pixel = [&](double moved) { return std::fabs(moved * shown.density - std::round(moved * shown.density)); };
        if (!camera.moving()) check(layer.view.scale == shown.view.scale && off_pixel(box.left - layer.origin.x) < 0.02 && off_pixel(box.top - layer.origin.y) < 0.02,
                                    "dururken resim keskin değil: %s, resim %s", text(shown).c_str(), text(layer).c_str());
        check(box.left <= shown.origin.x + 1e-6 && box.top <= shown.origin.y + 1e-6 && box.right >= shown.origin.x + shown.size.x - 1e-6 && box.bottom >= shown.bottom - 1e-6,
              "resim yeri doldurmuyor: %s, resim %s", text(shown).c_str(), text(layer).c_str());
        const double x = hand.between(shown.origin.x, shown.size.x), y = hand.between(shown.origin.y, shown.bottom);
        const double longitude = shown.view.longitude + (x - shown.middle.x) / shown.view.scale, latitude = shown.view.latitude - (y - shown.middle.y) / shown.view.scale;
        const double u = (longitude - layer.west()) / (layer.east() - layer.west()), v = (layer.north() - latitude) / (layer.north() - layer.south());
        check(std::fabs(box.left + u * (box.right - box.left) - x) < 1e-3 && std::fabs(box.top + v * (box.bottom - box.top) - y) < 1e-3, "resim kaymış: %s", text(shown).c_str());
    }
    // Bırakılınca her geçiş biter.
    for (int i = 0; i < 400; ++i) place(camera, w), camera.advance(1 / 60.0);
    check(!camera.moving() && camera.frame().view == camera.target(), "geçiş bitmedi: %s", text(camera.frame()).c_str());
}

// İlk açılışta gidilecek yer, pencere daha yerleşmeden verilir.
void test_early_flight() {
    const Window w{{1360, 860}, {0, 0}, {1360, 704}, 1, 0, true};
    Camera camera;
    camera.fly_to(41.0138, 28.9497, 28);
    for (int i = 0; i < 400; ++i) place(camera, w), camera.advance(1 / 60.0);
    const View& view = camera.frame().view;
    check(!camera.moving() && std::fabs(view.latitude - 41.0138) < 1e-9 && std::fabs(view.longitude - 28.9497) < 1e-9 && view.scale == 28, "ilk uçuş varmadı: %s", text(camera.frame()).c_str());
}

std::atomic<int> grips = 0, redraws_in = 0, redraws_out = 0;

// Tekerlek ve parmaklar, altlarındaki yeri tutmalı.
void test_grip(int game) {
    Hand hand{std::mt19937(unsigned(game) + 77777)};
    const Window w = random_window(hand);
    Camera camera;
    auto settle = [&] { for (int i = 0; i < 200; ++i) place(camera, w), camera.advance(1 / 60.0); };
    settle();
    camera.fly_to(hand.between(-30, 30), hand.between(-180, 180), hand.between(20, 60));
    settle();
    const ScreenPoint cursor{hand.between(0, w.size.x), hand.between(w.low.y, w.high.y)};
    const Frame before = camera.frame();
    // Kutup kenarında enlem sınırına dayanan görünüm kayabilir; yalnız sınırdan uzak denemeler sayılır.
    auto held = [&](ScreenPoint now, const char* what) {
        const Frame& f = camera.frame();
        const double edge = 90 - (w.high.y - w.low.y) / 2 / f.view.scale;
        if (std::fabs(f.view.latitude) > edge - 0.01) return;
        const double latitude = before.view.latitude - (cursor.y - before.middle.y) / before.view.scale, longitude = before.view.longitude + (cursor.x - before.middle.x) / before.view.scale;
        const double x = f.middle.x + (longitude - f.view.longitude) * f.view.scale, y = f.middle.y - (latitude - f.view.latitude) * f.view.scale;
        check(std::hypot(x - now.x, y - now.y) < 0.1, "%s: tutulan yer %.2f dp kaydı", what, std::hypot(x - now.x, y - now.y));
    };
    camera.wheel(cursor, 3);
    int redraws = 0;
    Frame layer = camera.new_layer();
    auto step = [&] {
        place(camera, w), camera.advance(1 / 60.0);
        if (camera.needs_layer(layer)) layer = camera.new_layer(), ++redraws;
    };
    for (int i = 0; i < 200; ++i) step(), held(cursor, "tekerlek");
    check(redraws <= 3, "üç tekerlek tıkı için resim %d kez çizildi", redraws);

    ScreenPoint fingers = cursor;
    camera.wheel(cursor, -3), settle();
    if (std::fabs(camera.frame().view.latitude - before.view.latitude) > 1e-6) return;
    for (int i = 0; i < 20; ++i) {
        const ScreenPoint pan{hand.between(-3, 3), hand.between(-3, 3)};
        fingers = {fingers.x + pan.x, fingers.y + pan.y};
        camera.pinch(fingers, hand.between(0.95, 1.08), pan);
        held(fingers, "iki parmak");
    }
    ++grips;
    // Az kaydırıp duraklamak yeniden çizdirmemeli.
    for (int i = 0; i < 5; ++i) step();
    layer = camera.new_layer(), redraws = 0;
    for (int i = 0; i < 40; ++i) {
        if (i % 5 == 0) camera.drag((i % 10 ? -40 : 40) / w.density, 0);
        step();
    }
    check(redraws == 0, "kısa kaydırmalarda resim %d kez çizildi", redraws);
    // İki parmakla sekiz kat yakınlaşıp uzaklaşma. Olaylar her kareye denk gelmez; duraklama durma sayılmamalı.
    for (double ratio : {1.05, 1 / 1.05}) {
        for (int i = 0; i < 5; ++i) step();
        redraws = 0;
        for (int i = 0; i < 64; ++i) {
            if (i % 3 != 2) camera.pinch(cursor, ratio, {});
            step();
        }
        (ratio > 1 ? redraws_in : redraws_out) += redraws;
    }
}

// 1.1.0 burada donuyordu: bütün dünya görünürken gelen ilk tekerlek, ölçeği daha sıfır olan hedefe bölüyordu.
void test_first_wheel() {
    for (bool settled : {false, true}) {
        const Window w{{1360, 860}, {0, 122}, {1360, 704}, 1, 0, false};
        Camera camera;
        for (int i = 0; i < (settled ? 200 : 1); ++i) place(camera, w), camera.advance(1 / 60.0);
        camera.show_world();
        place(camera, w);
        const Frame before = camera.frame();
        const ScreenPoint cursor{900, before.middle.y};
        camera.wheel(cursor, 1);
        for (int i = 0; i < 200; ++i) place(camera, w), camera.advance(1 / 60.0);
        const Frame& f = camera.frame();
        check(std::fabs(f.view.scale / before.view.scale - 1.25) < 1e-6 && std::fabs(f.longitude_at(cursor.x) - before.longitude_at(cursor.x)) < 0.01,
              "bütün dünyadan ilk tekerlek: %s", text(f).c_str());
    }
}

// Yinelenen dünya: görünen her kopya bir kez, görünmeyen hiç çizilmemeli.
void test_copies() {
    Hand hand{std::mt19937(1448)};
    for (int i = 0; i < 200000; ++i) {
        const double from = hand.between(-180, 180), to = hand.between(from, 180), west = hand.between(-4000, 4000), east = west + hand.between(0.01, 720);
        int count = 0, expected = 0;
        each_copy(from, to, west, east, [&](double shift) { count += to + shift >= west && from + shift <= east ? 1 : 100; });
        for (int turn = -14; turn <= 14; ++turn) expected += to + turn * 360 >= west && from + turn * 360 <= east;
        check(count == expected, "%.2f..%.2f, %.2f..%.2f aralığında %d kopya çizildi, beklenen %d", from, to, west, east, count, expected);
    }
    int count = 0;
    for (double bad : {std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), std::nan("")}) {
        each_copy(-180, 180, bad, bad, [&](double) { ++count; });
        each_copy(bad, bad, -180, 180, [&](double) { ++count; });
    }
    check(count <= 24, "bozuk aralıkta %d kopya", count);
}

}  // namespace

int main() {
    parallel_for(60, [](size_t i) { test_random(int(i)); });
    parallel_for(2000, [](size_t i) { test_grip(int(i)); });
    const double in = double(redraws_in) / grips, out = double(redraws_out) / grips;
    check(grips > 1000 && in < 3.8 && out < 5.5, "iki parmakla sekiz kat yakınlaşırken resim ortalama %.1f, uzaklaşırken %.1f kez çizildi (%d deneme)", in, out, grips.load());
    test_early_flight();
    test_first_wheel();
    test_copies();
    return report("test_camera");
}
