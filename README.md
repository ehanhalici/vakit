# Vakit

Dünyanın herhangi bir yeri için Güneş'in ve Ay'ın konumunu, Diyanet'e göre namaz vakitlerini ve hicri tarihi gösterir. İnternet gerektirmez.

![Vakit](example.png)

Haritada Güneş ve Ay o an tam tepede oldukları noktada durur; çizgiler önlerindeki 24 saatin yoludur. Yer adına basınca yer seçimi açılır; ad yazarak ya da haritaya tıklayarak yer seçilir. Yaklaştıkça il ve ilçe sınırları görünür. Gün çubuğu sürüklenerek başka bir saate, tarihe tıklanarak başka bir güne gidilir. Kaydırılan harita çift tıklayınca yeniden bütün dünyayı gösterir.

Yerleşim pencereye uyar: geniş ekranda bilgiler tek şeritte, dikey ekranda haritanın altında alt alta, yatay telefonda ise köşelerde ve alttaki ince şeritte durur. Telefon görünümü bilgisayarda boyut verilerek denenebilir: `./main 390x844` veya `./main 844x390`.

## Yöntem

### Güneş ve Ay

Konumlar, Uluslararası Astronomi Birliği'nin SOFA kütüphanesiyle hesaplanır. Ay'ın konumu ayrıca NASA JPL verisiyle düzeltilir (1900-2100). Sonuçlar NASA JPL Horizons ile karşılaştırıldığında fark yaklaşık 1 yay saniyesidir; bu, dolunayın görünen çapının 1800'de biri kadardır. Yerin dönüşündeki önceden bilinemeyen düzensizlik, saatlere en çok 1 saniye ekler.

### Namaz vakitleri

Diyanet'in açıkladığı açılar ve temkin süreleri kullanılır:

| Vakit | Güneş'in durumu | Temkin |
|---|---|---|
| İmsak | ufkun 18° altında | yok |
| Güneş | doğuş | 7 dk önce |
| Öğle | en yüksek nokta | 5 dk sonra |
| İkindi | gölge, cismin boyu + öğle gölgesi | 4 dk sonra |
| Akşam | batış | 7 dk sonra |
| Yatsı | ufkun 17° altında | yok |

Yatsı, kuzeyde 44,4° enleminin üstünde ve bazı ülkelerde 16° ile hesaplanır. Yazın gecenin tam kararmadığı yerlerde Diyanet'in takdir yöntemi uygulanır. Diyanet'in yayımlamadığı yuvarlama gibi ayrıntılar, vakit tablolarından çıkarılmıştır.

Bir vaktin üstüne gelince, Diyanet'in verdiği saat ile olayın gökte gerçekleştiği an arasındaki fark görünür.

189 ülkedeki 274 yerin 2021-2027 tablolarından alınan yaklaşık 296 bin vakitle karşılaştırıldı:

| Enlem | Birebir aynı | En çok 1 dakika farklı |
|---|---|---|
| 44,4° altı | %94,4 | %100 |
| 44,4° üstü | %92,4 | %99,1 |

Farkların çoğu, Diyanet'in kullandığı koordinatları yayımlamamasından kaynaklanır. Kutuplara yakın yerlerde bazı günler fark daha büyük olabilir.

### Hicri takvim

Ay, hilalin dünyanın herhangi bir yerinde ilk görülebildiği akşama göre başlar. Hilalin görülebilmesi için Ay ile Güneş arasında en az 8° açı olmalı, Ay da gün batımında ufuktan en az 5° yüksekte bulunmalıdır.

2022-2035 arasındaki 174 ay başının tamamı Diyanet takvimiyle aynıdır. Bunlardan ikisi (Zilkade 1444 ve Zilhicce 1453) bu kurala uymadığı için resmî tarihiyle ayrıca kaydedilmiştir.

Hicri tarih ve gün adı gece yarısı değil, akşam vaktinde değişir: perşembe akşamı girince cuma yazar.

### Harita ve yerler

Yaklaşık 238 bin şehir, ilçe ve kasaba vardır. Tıklanan noktanın adı ve saat dilimi en yakın yerleşimden alınır, vakitler ise tam o noktaya göre hesaplanır. Saat dilimi kuralları (IANA) programla birlikte gelir; cihazınki daha yeniyse o kullanılır. ≈ ile gösterilen rakımlar yaklaşıktır.

Kaynaklar: yerler [GeoNames](https://www.geonames.org) (CC BY 4.0) ve Diyanet yer listesi, il ve ilçe sınırları [geoBoundaries](https://www.geoboundaries.org) (CC BY 4.0, sadeleştirilmiş), ülkeler ve göller [Natural Earth](https://www.naturalearthdata.com), rakım NOAA ETOPO1.

## NixOS'ta derleme

Gerekli her şeyi `nix-shell` getirir, ayrıca bir şey kurmak gerekmez:

```bash
git clone --recursive https://github.com/ehanhalici/vakit.git
cd vakit
nix-shell
make -j8
./main
```

`--recursive` unutulduysa önce `git submodule update --init` çalıştırılır. Hesapları denetleyen testler `make -j8 test` ile çalışır.

Depoya katkı verenler, her push'tan önce güncel saat dilimi listesini alan hook'u bir kez açar:

```bash
git config core.hooksPath .githooks
```

## Android

Uygulama Android 8.0 ve üstünde çalışır; internet, konum ve depolama izni istemez. Derleme araçlarını `make` kendisi getirir. İlk çalıştırma yaklaşık 2 GB indirir ve Android SDK lisansının kabul edildiği anlamına gelir.

```bash
make android
```

USB hata ayıklaması açık bir telefona `make android-install` kurar.

`make android-release` Google Play'e yüklenecek paketi (AAB) üretir. Paket, `android/keystore.properties` dosyasında `storeFile`, `storePassword`, `keyAlias` ve `keyPassword` yazılıysa imzalanır; bu dosya depoya girmez.
