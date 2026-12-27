// Haritanın neresi, ne kadar yakından görünüyor. Salt hesaptır: arayüzü ve ekran kartını bilmez;
// tests/test_camera.cpp milyonlarca rastgele hareketle sınar.
//
// Dünya eşit aralıklı izdüşümdedir ve yatayda yinelenir; bu yüzden görünümün boylamı ±180'i aşabilir.
// Ekrandaki yerler ve boylar dp'dir.
#pragma once

#include <cmath>

struct ScreenPoint {
    double x = 0, y = 0;
};

struct View {  // Frame::middle'da duran yer
    double latitude = 0, longitude = 0, scale = 0;  // scale: dp / derece
    bool operator==(const View& o) const { return latitude == o.latitude && longitude == o.longitude && scale == o.scale; }
};

// Bir dikdörtgene çizilen harita. Bütün çizim işlevleri nereyi çizeceğini bundan bilir.
struct Frame {
    View view;
    ScreenPoint origin, size;  // çizilen dikdörtgen
    ScreenPoint middle;        // görünümün ekrandaki yeri; panellerin örtmediği alanın ortası
    double bottom = 0;         // bundan aşağısını panel örter
    double density = 1;        // dp başına piksel

    double west() const { return view.longitude - (middle.x - origin.x) / view.scale; }
    double east() const { return west() + size.x / view.scale; }
    double north() const { return view.latitude + (middle.y - origin.y) / view.scale; }
    double south() const { return north() - size.y / view.scale; }

    ScreenPoint screen(double latitude, double longitude) const;  // en yakın dünya kopyasında
    double latitude_at(double y) const;
    double longitude_at(double x) const;
    bool same_place(const Frame& o) const;  // görünüm dışında her şey aynı
};

double wrap(double longitude);  // [-180, 180]

// `from`-`to` boylamlarının, `west`-`east` aralığında görünen kopyaları için draw(kayma). En geniş görünüm iki
// turdur; sınır, bozuk bir konumda bile döngünün biteceğini baştan belli eder.
template <class Draw>
void each_copy(double from, double to, double west, double east, Draw draw) {
    const double first = std::ceil((west - to) / 360);
    for (int i = 0; i < 4; ++i) {
        const double shift = (first + i) * 360;
        if (!(from + shift <= east)) return;
        draw(shift);
    }
}

// --- Saklanan resim: harita ekrandan geniş bir yüzeye çizilir; görünüm değişirken kaydırılır, büyütülür. ---

struct Box {
    double left, top, right, bottom;
};
Box placed(const Frame& layer, const Frame& shown);   // `layer`e çizilmiş resmin, `shown` gösterilirken yeri
bool covers(const Frame& layer, const Frame& shown);  // yeri dolduruyor ve büyütülünce fazla bulanıklaşmıyor mu?

class Camera {
public:
    static constexpr double kMaximumScale = 800;  // sınır çizgileri daha ayrıntılı değil

    // Her karenin başında: pencere ve panellerin örtmediği alan. Bütün dünya gösterilirken ortada `latitude`
    // enlemi durur; sığıyorsa ekvator. `cover` ise kutupların ötesinde boşluk kalmayacak kadar yakındır.
    void place(ScreenPoint origin, ScreenPoint size, ScreenPoint area_low, ScreenPoint area_high, double density, double latitude, bool cover);

    void show_world() { whole_world_ = true; }  // geçiş yumuşaktır
    void fly_to(double latitude, double longitude, double scale);
    void zoom(double factor);  // ortadaki nokta sabit kalır
    void drag(double dx, double dy);
    void wheel(ScreenPoint cursor, double ticks);  // imlecin altındaki yer sabit kalır
    // İki parmak: ortaları `center`'a `pan` kadar kayarak geldi, araları `ratio` katına çıktı.
    void pinch(ScreenPoint center, double ratio, ScreenPoint pan);
    void advance(double seconds);  // hedefe doğru ilerler; karenin sonunda bir kez

    // Görünüm değişiyor veya az önce değişti. Art arda çizilmeli; duran harita ancak bu bitince keskinleşir.
    bool moving() const { return !arrived() || still_ < kSettled; }
    bool zooming() const { return steady_ < kSettled; }  // ölçek için aynısı
    const Frame& frame() const { return frame_; }

    bool needs_layer(const Frame& layer) const;  // saklanan resim bu karede yetmiyor mu?
    Frame new_layer() const;  // çizilecek resim; bu kareyi hep örter, hareket sürüyorsa sonrakileri de gözetir
    const View& target() const { return target_; }

private:
    // Parmak titrer, olayı bir kare gecikir; bu kadar kare değişmeyen görünüm durmuş sayılır.
    static constexpr int kSettled = 3;

    bool arrived() const;  // hedefe varıldı
    void clamp(View& view) const;
    Frame frame_;
    View last_;                   // bir önceki kare
    int still_ = 0, steady_ = 0;  // görünüm ve ölçek kaç karedir aynı
    double trend_ = 0;            // son ölçek değişiminin yönü
    View target_;
    double visible_height_ = 1, least_scale_ = 0;
    bool whole_world_ = true;
};
