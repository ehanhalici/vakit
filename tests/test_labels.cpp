// Haritadaki yazıların yeri: ad ile Ay yazısı birbirine binmez, yer varken düğmelere, Güneş'e ve Ay'a da değmez.
//
// Arayüzdeki ölçülerle bütün ekran biçimlerinde, Ay'ın gidebildiği her yerde ve çeşitli yerlerde denenir.
#include "../ui/labels.hpp"
#include "check.hpp"

#include <cmath>

struct Screen {
    const char* name;
    float width, top, bottom, latitude;  // latitude: ortadaki enlem
    bool settings;  // sağ alttaki ayar düğmesi
};

struct Place {
    const char* name;
    float latitude, longitude, width;
};

static LabelBox around(float x, float y, float radius) { return {x - radius, y - radius, x + radius, y + radius}; }

static bool inside(const LabelBox& box, const LabelBox& area) {
    return box.left >= area.left && box.right <= area.right && box.top >= area.top && box.bottom <= area.bottom;
}

int main() {
    const Screen screens[] = {
        {"bilgisayar", 1360, 122, 704, 0, false}, {"telefon", 360, 108, 288, 0, true}, {"yatay telefon", 844, 96, 258, 18, true}, {"tablet", 768, 122, 506, 0, true},
    };
    const Place places[] = {
        {"Gümüşkent", 38.7f, 34.4f, 82}, {"Mekke", 21.4f, 39.8f, 50}, {"Cakarta", -6.2f, 106.8f, 62}, {"Quito", -0.2f, -78.5f, 44},
        {"Auckland", -36.8f, 174.8f, 76}, {"Suva", -18.1f, 178.4f, 38}, {"Honolulu", 21.3f, -157.9f, 78}, {"San Francisco", 37.8f, -122.4f, 112},
    };
    const float phase_width = 134, phase_height = 36, light_width = 75;  // "Şişkin ay (küçülen)", en uzunu
    int count = 0, moved = 0, crowded = 0;
    for (const Screen& screen : screens) {
        const float scale = screen.width / 360, radius = std::clamp(screen.width / 900, 0.65f, 1.0f);
        const float middle = &screen == &screens[2] ? screen.bottom / 2 : (screen.top + screen.bottom) / 2;
        auto x_of = [&](float longitude) { return (longitude + 180) * scale; };
        auto y_of = [&](float latitude) { return middle - (latitude - screen.latitude) * scale; };
        for (const Place& place : places) {
            for (float sun_latitude : {-23.4f, 0.0f, 23.4f}) {
                for (float moon_latitude = -28; moon_latitude <= 28; moon_latitude += 4) {
                    for (float moon_longitude = -180; moon_longitude < 180; moon_longitude += 3) {
                        const float age = 120;  // Güneş'ten uzaklığı
                        LabelScene scene;
                        scene.area = {0, screen.top, screen.width, screen.bottom};
                        scene.buttons = {{12, screen.bottom - 44, 187, screen.bottom - 10}};
                        if (screen.settings) scene.buttons.push_back({screen.width - 46, screen.bottom - 44, screen.width - 12, screen.bottom - 10});
                        scene.pin_x = x_of(place.longitude), scene.pin_y = y_of(place.latitude), scene.name_width = place.width, scene.name_height = 19;
                        scene.moon = true, scene.moon_x = x_of(moon_longitude), scene.moon_y = y_of(moon_latitude), scene.moon_radius = 13 * radius + 3;
                        scene.phase_width = phase_width, scene.phase_height = phase_height, scene.light_width = light_width, scene.light_top = 20, scene.phase_above = moon_latitude > sun_latitude;
                        const float sun_longitude = std::remainder(moon_longitude + age, 360.0f);
                        const LabelBox sun = around(x_of(sun_longitude), y_of(sun_latitude), 11 * radius), moon = around(scene.moon_x, scene.moon_y, scene.moon_radius);
                        scene.bodies = {sun, moon};
                        const Labels labels = place_labels(scene);
                        ++count, moved += labels.name.left < scene.pin_x;

                        // Yazılar birbirine binmez; satırın üstünde ve altındaki ikişer piksel boştur.
                        const LabelBox letters{labels.name.left, labels.name.top + 2, labels.name.right, labels.name.bottom - 2};
                        const float together = overlap(letters, labels.phase) + overlap(letters, labels.light);
                        check(together <= 5, "%s, %s, Güneş %.0f, Ay %.0f/%.0f: ad ile Ay yazısı üst üste (%.0f)", screen.name, place.name, sun_latitude, moon_latitude, moon_longitude, together);

                        // Öbür çakışmalar yalnız dar ekranda, hiçbir yan boş değilken olabilir.
                        const LabelBox pin = around(scene.pin_x, scene.pin_y, 9);
                        float rest = 0;
                        for (const LabelBox& line : {labels.phase, labels.light}) {
                            rest += overlap(line, sun) + overlap(line, moon) + overlap(line, pin) + !inside(line, scene.area);
                            for (const LabelBox& button : scene.buttons) rest += overlap(line, button);
                        }
                        bool covered = false;  // yerin kendisi düğmenin altında, adı da öyle
                        for (const LabelBox& button : scene.buttons) covered |= overlap(around(scene.pin_x, scene.pin_y, 14), button) > 0;
                        if (!covered) {
                            rest += overlap(labels.name, sun) + overlap(labels.name, moon) + (labels.name.left < 0 || labels.name.right > screen.width);
                            for (const LabelBox& button : scene.buttons) rest += overlap(labels.name, button);
                        }
                        crowded += rest > 0;
                        check(rest <= 0 || screen.settings, "%s, %s, Güneş %.0f, Ay %.0f/%.0f: yer varken yazı örtülü", screen.name, place.name, sun_latitude, moon_latitude, moon_longitude);
                    }
                }
            }
        }
    }

    // Engel yokken yazılar alıştıkları yerdedir.
    LabelScene plain;
    plain.area = {0, 100, 1000, 700}, plain.pin_x = 300, plain.pin_y = 300, plain.name_width = 80, plain.name_height = 19;
    plain.moon = true, plain.moon_x = 700, plain.moon_y = 400, plain.moon_radius = 16, plain.phase_width = 134, plain.phase_height = 36, plain.light_width = 75, plain.light_top = 20;
    const Labels labels = place_labels(plain);
    check(labels.name.left == 316 && labels.phase.top == 420 && labels.phase.left == 633, "engel yokken yazı yer değiştirdi");
    // Telefonda Ay sağ kenardayken: ad sola geçer, Ay yazısı üstte, Güneş'in yolundan uzakta kalır.
    LabelScene edge = plain;
    edge.area = {0, 108, 360, 288}, edge.pin_x = 214, edge.pin_y = 159, edge.name_width = 82, edge.moon_x = 349, edge.moon_y = 186, edge.moon_radius = 11, edge.phase_above = true;
    const Labels beside = place_labels(edge);
    check(beside.name.right == 198 && beside.phase.top == 128 && beside.phase.right == 352, "Ay sağ kenardayken yazılar beklenen yerde değil");
    plain.pin_x = 950;
    check(place_labels(plain).name.right == 934, "sağda yer yokken ad sola geçmedi");

    check(crowded < count * 0.03, "yazılar %d yerleşimin %d tanesinde bir şeyi örtüyor", count, crowded);
    std::printf("  %d yerleşim denendi; ad %d kez yer değiştirdi, %d kez dar yerde bir şeye değdi\n", count, moved, crowded);
    return report("test_labels");
}
