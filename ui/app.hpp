// Vakit'in arayüzü. Bütün hesap src/ içindedir; burası yalnız gösterir ve pencereyi, olayları,
// dosyaları tanımaz: onları giriş noktası sağlar.
//
// Kullanım: ImGui bağlamı kurulur, App oluşturulur; veriler arka planda yüklenir. Sonra her karede GL bağlamında
// önce prepare(), ardından ImGui::NewFrame() ile ImGui::Render() arasında frame().
//
// İki iş parçacığı vardır: bu işlevlerin çağrıldığı arayüz ve uzun hesaplarla boyamaları yapan Worker.
#pragma once

#include <future>
#include <memory>
#include <string>
#include <vector>

#include "host.hpp"
#include "worker.hpp"

class App {
public:
    explicit App(Host host);
    ~App();

    // Yükleme bittiyse resimleri ekran kartına koyar; yalnız o anda true. Yükleme hatası buradan fırlatılır.
    bool prepare();
    void frame();          // yükleme sürerken bekleme ekranı
    void hide();           // pencere görünmüyor; bağlam gitmeden çağrılır, bellek bırakılır
    void lose_graphics();  // GL bağlamı kayboldu, yenisi kuruldu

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
    std::future<std::vector<unsigned>> loading_;  // boyanmış dünya
    bool ready_ = false;
    int busy_ = 0;   // art arda çizilecek kare; ImGui'nin yerleşmesi birkaç kare alır
    Worker worker_;  // sonda: önce o durur, işleri yukarıdakileri kullanır
};
