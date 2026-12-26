// Vakit'in arayüzü. Bütün hesap src/ içindedir; burası yalnız gösterir ve pencereyi, olayları,
// dosyaları tanımaz: onları giriş noktası sağlar.
//
// Kullanım: ImGui bağlamı kurulur, App oluşturulur, load() (istenirse başka iş parçacığında)
// ve ardından GL bağlamında create_graphics() çağrılır. Sonra her karede, ImGui::NewFrame() ile
// ImGui::Render() arasında frame().
#pragma once

#include <memory>
#include <string>

#include "host.hpp"

class App {
public:
    explicit App(Host host);
    ~App();

    void load();             // verileri okur, haritayı boyar; GL kullanmaz, uzun sürer
    void create_graphics();  // boyananları ekran kartına yükler
    void hide();             // pencere görünmüyor; bağlam gitmeden çağrılır, bellek bırakılır
    void lose_graphics() { ready_ = false; }  // GL bağlamı gitti; load() ve create_graphics() yeniden gerekir
    void frame();            // create_graphics() çağrılana dek bekleme ekranı

    // Açık takvimi, ayarları veya yer seçimini kapatır; kapatacak bir şey yoksa false.
    bool back();

    // İki parmak: `x`, `y` parmakların ortası, `dx`, `dy` onun kayması (dp); `ratio` aralarının açılma oranı.
    void pinch(float x, float y, float ratio, float dx, float dy);

    // Arama kutusunun yazısı. Ekran klavyesi yazının tamamını verir; harf harf olay gerekmez.
    const char* search_text() const;
    void stop_typing();  // ekran klavyesini kullanıcı kapattı
    void set_search_text(const std::string& text);

    // Bir sonraki kareye kadar olay beklenecek en uzun süre, saniye; 0 ise beklenmez.
    double wait();
    // Bekleme bitti: `event` bir olayla mı, süreyle mi?
    void woke(bool event);

private:
    struct Data;
    Host host_;
    std::unique_ptr<Data> data_;
    bool ready_ = false;
    int busy_ = 0;  // art arda çizilecek kare; ImGui'nin yerleşmesi birkaç kare alır
};
