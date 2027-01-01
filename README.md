# Vakit

Dünyanın herhangi bir yeri için Güneş'in ve Ay'ın konumunu, Diyanet'e göre namaz vakitlerini ve hicri tarihi gösterir. İnternet gerektirmez.

**[Son sürümü indir](https://github.com/ehanhalici/vakit/releases/latest)**: Linux (x86_64), Android 8.0 üstü ve akıllı saat (Wear OS 3 üstü) için hazır paketler.

![Vakit](example.png)

Haritada Güneş ve Ay o an tam tepede oldukları noktada durur; çizgiler önlerindeki 24 saatin yoludur. Program ilk kez açıldığında İstanbul seçili olarak yer seçimiyle başlar; sonraki açılışlarda son seçilen yeri gösterir. Yer adına basınca yer seçimi açılır; ad yazarak ya da haritaya tıklayarak yer seçilir. Yaklaştıkça il ve ilçe sınırları görünür. Gün çubuğu sürüklenerek başka bir saate, tarihe tıklanarak başka bir güne gidilir. Kaydırılan harita çift tıklayınca yeniden bütün dünyayı gösterir.

Haritanın köşesindeki **Vakitler görünümü** düğmesi, gündüz ve gece yerine her yerin o anda içinde bulunduğu vakti renklendirir; renklerin anlamı vakitlerin altındaki çubuklarda ve gün çubuğunda görünür. Kırmızı, kerahat vaktidir.

![Vakitler görünümü](example-vakitler.png)

Her vaktin altındaki çubuk, o vakit geçtikçe dolar. Çubuktaki kırmızı bölüm kerahattir: güneş doğduktan sonra, öğleden hemen önce ve ikindinin sonunda. Sırası gelene kadar soluktur, kerahat girince parlak kırmızı dolar. Öğleninki kısa olduğundan, seçilebilsin diye biraz geniş çizilir. Öğle ve ikindi kerahatine bir saat kala geri sayım başlar; kerahat sürerken kalan süre kırmızıyla yazılır.

Yerleşim pencereye uyar: bilgisayarda vakitler solda bir listede, dünya sağda, Güneş ve Ay onun altında durur; dar veya uzun pencerede ve telefonda hepsi haritanın altında alt alta, yatay telefonda ise köşelerde ve alttaki ince şeritte durur. Yazılar sistemin ekran ölçeğine göre büyür. Telefon görünümü bilgisayarda boyut verilerek denenebilir: `./main 390x844` veya `./main 844x390`.

### Alarm

Vaktin girişine, çıkışına ve kerahate belirlenen süre kala sesle haber verir. Vakte basınca satırı açılır, çubuğun ucundaki **+** işaretine basınca alarm eklenir. Alarmın işaretinde ne kadar kala çalacağı yazar: 25, yirmi beş dakika; 4:05, dört saat beş dakikadır; 0, tam o andır. Alarm imsaktan en çok 5 saat, öbür vakitlerin girişinden 1 saat, çıkıştan ve kerahatten 1,5 saat önceye kurulur. Girişin alarmı çubuğun solundaki noktalı yerde durur: burası satır açıkken sürüklenecek kadar geniştir, kapanınca küçülür. İşarete basınca seçilir: sürüklenerek süresi değiştirilir, yanında çıkan × ile kaldırılır. Alarmlar her gün yinelenir.

Seçili işaretin yanındaki nota (♪) alarmın sesini açar. Dört hazır ses vardır: iki ton, su damlası, kuş sesi ve yavaş yükselen; her biri yanındaki düğmeyle dinlenir; bir ses seçilince veya pencere kapanınca dinleme kesilir. **Dosya ekle** (telefonda **Telefondan ses ekle**) kendi sesini ekler; dosyanın bir kopyası alındığından aslı silinse de alarm çalar. **Kapatana kadar çalsın** açıkken ses, bildirimdeki **Kapat**'a basılana kadar yinelenir, en çok 10 dakika sürer; kapalıyken bir kez çalar, uzun bir dosya 30 saniyede kesilir. **Bütün alarmlarda bu ses** seçimi hepsine uygular. Telefon sessizdeyken bir kez çalan alarm susar, kapatana kadar çalan yine duyulur.

![Öğlenin çıkmasına 20 dakika kala kurulu alarm](example-alarm.png)

Linux'ta pencere kapalıyken de çalar. Bunun için ilk alarmda programın küçük bir parçası oturum açılışına eklenir (`~/.config/autostart/vakit.desktop`), son alarm kaldırılınca silinir. Bildirim gösteren bir program yoksa haber küçük bir pencerede çıkar. Uyuyan bilgisayarın veya kapalı telefonun kaçırdığı alarm, 10 dakikadan eski değilse açılınca çalar.

## Yöntem

### Güneş ve Ay

Konumlar, Uluslararası Astronomi Birliği'nin SOFA kütüphanesiyle hesaplanır. Ay'ın konumu ayrıca NASA JPL verisiyle düzeltilir (1900-2100). Sonuçlar NASA JPL Horizons ile karşılaştırıldığında fark yaklaşık 1 yay saniyesidir; bu, dolunayın görünen çapının 1800'de biri kadardır. Yerin dönüşündeki önceden bilinemeyen düzensizlik, saatlere en çok 1 saniye ekler.

### Tutulmalar

Tutulma günlerinde harita Güneş ile Ay'ı o anki hâlleriyle gösterir: Güneş tutulmasında Ay'ın gölgesi yeryüzünde gerçek yerinde karartır, Ay tutulmasında Ay bakır rengine döner. Gün çubuğunun altındaki ince şerit, tutulmanın seçili yerden görüldüğü süredir; üstündeki nokta en büyük andır. Tutulma kartına, kartların sığmadığı ekranda haritadaki tutulma düğmesine basınca mercek açılır: tutulmanın seçili yerden görünüşü ve beş aşaması. Gün çubuğu kaydırılınca o da değişir. Başka günlerde bunların hiçbiri görünmez.

![2 Ağustos 2027 Güneş tutulması, İstanbul](example-tutulma.png)

Ay'ın gölge konisi ve yerin gölgesi, yukarıdaki konumlardan hesaplanır; yerin gölgesi hava yüzünden %1 büyük alınır (Danjon). Ay'ın yalnız yarı gölgeden geçtiği tutulmalar gözle seçilmediğinden gösterilmez. NASA'nın 1901-2099 kataloğuyla karşılaştırıldı: yarı gölgedekiler dışındaki 738 tutulmanın hepsi bulunuyor, en büyük an en çok 5 saniye ayrılıyor. ABD Deniz Gözlemevi'nin 47 yer için verdiği başlangıç, en büyük an ve bitiş saatleriyle fark en çok 4 saniyedir.

İlerideki tutulmaların saatinde bir pay daha vardır. Yer düzensiz yavaşlar ve ne kadar yavaşlayacağı önceden bilinemez; NASA ile karşılaştırma bundan etkilenmeyen zaman ölçeğindedir. Program, aradaki farkı bugünkü değerinde (69 saniye) tutar. Bu yüzden saatler yakın yıllarda birkaç saniye, NASA'nın öngörüsüne göre 2100'e doğru iki dakika kadar kayabilir.

### Namaz vakitleri

Diyanet'in açıkladığı açılar ve temkin süreleri kullanılır:

| Vakit | Güneş'in durumu | Temkin |
|---|---|---|
| İmsak | ufkun 18° altında | yok |
| Güneş | doğuş | 7 dk önce |
| Öğle | en yüksek nokta | 5 dk sonra |
| İkindi | gölge, öğle gölgesi + cismin bir boyu (Diyanet takvimi) veya iki boyu (Hanefi) | 4 dk sonra |
| Akşam | batış | 7 dk sonra |
| Yatsı | ufkun 17° altında | yok |

Yatsı, kuzeyde 44,4° enleminin üstünde ve bazı ülkelerde 16° ile hesaplanır. Yazın gecenin tam kararmadığı yerlerde Diyanet'in takdir yöntemi uygulanır. Diyanet'in yayımlamadığı yuvarlama gibi ayrıntılar, vakit tablolarından çıkarılmıştır.

Hesabın iki ayarı vardır; ikisi de saklanır. Bilgisayarda yer adının altındaki satır seçili ayarı gösterir ve basınca pencereyi açar; telefonda haritanın sağ köşesindeki simge açar. Seçilmezse ikisi de Diyanet takvimindeki gibidir.

- **İkindi vakti:** *Erken* ikindi, gölge öğle gölgesinden bir boy uzayınca (Şafii, Maliki, Hanbeli; Diyanet takvimi), *sonraki* ikindi iki boy uzayınca (Hanefi) girer. Varsayılan *erken* ikindidir. İstanbul'da arası mevsime göre 36-74 dakikadır.
- **Yüksek enlemler:** 44,4° enleminin ötesinde imsak ve yatsının yöntemidir; daha güneydeki yerleri, dolayısıyla Türkiye'yi etkilemez.

| Yöntem | Yatsı akşamdan, imsak güneşten en çok ne kadar uzak olabilir? |
|---|---|
| Diyanet'in takdiri | son imsakın oluştuğu günün oranı kadar, 20 dakikalık geçişle |
| Gece yarısı | gecenin yarısı |
| Gecenin yedide biri | gecenin 1/7'si |
| Açı tabanlı | gecenin açı ÷ 60'ı: imsakta 18/60, yatsıda 16/60 |

Son üçü ve sonraki ikindi, 6 şehirde 666 günün [Aladhan](https://aladhan.com) vakitleriyle karşılaştırıldı; temkin farkı dışında en çok 2 dakika ayrılıyor.

Kerahat vakitlerinin üçü de dakikayla değil, güneşin açısıyla bulunur:

| Kerahat | Başlangıç | Bitiş |
|---|---|---|
| Sabah | Güneş vakti | Güneş 5° (bir mızrak boyu) yükselince |
| Öğle | Güneş tepe noktasına 1,25° kala | Tepe noktasını 1,25° geçince (öğle vakti) |
| İkindi | Güneş 5°'ye inince | Akşam vakti |

- **Sabah:** Açı Diyanet'indir (Din İşleri Yüksek Kurulu, *Fetvalar*, 222). Diyanet'in yayımladığı 60 bayram namazı saatiyle karşılaştırıldı: %95'i birebir, biri dışında hepsi en çok 1 dakika farklıdır.
- **Öğle:** Açı, güneşin saat açısıdır. Güneş toplam 2,5°'yi dünyanın her yerinde 10 dakikada alır; Diyanet'in "öğleye 10 dakika kala" ölçüsünün karşılığıdır.
- **İkindi:** Diyanet açı yazmaz, sabahla aynı süreyi (40-50 dakika) verir. Açı, isfirarı sabahki gibi 5° ile tarif eden [Türkiye Takvimi](https://www.turktakvim.com/pdf/en.1.pdf)'ndendir. Türkiye'de 35-46 dakika tutar.

Kışın güneşin 5°'ye hiç çıkmadığı kuzeyde kerahat öğleye kadar ve ikindinin başından beri sürer; yazın hiç 5°'nin altına inmediği yerde sabah ve ikindi kerahati olmaz.

Bir vaktin üstüne gelince, Diyanet'in verdiği saat ile olayın gökte gerçekleştiği an arasındaki fark ve kerahatin saatleri görünür.

Diyanet ayarlarıyla (erken ikindi), 189 ülkedeki 274 yerin 2021-2027 tablolarından alınan yaklaşık 296 bin vakitle karşılaştırıldı:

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

Vakitler görünümü, her enlem için seçili ayarlarla hesaplanır. Ülkeye göre değişen yatsı açısı haritada gözetilmez; o ülkelerde yatsının rengi birkaç dakika geç başlar. Diyanet takdirinde imsak ve yatsı enlemden enleme birkaç dakika ileri geri oynar; haritada sınır bunların ortasından düz geçer. Alttaki saatler ise kesindir.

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

Aynısını, gereken ortamı kendisi açarak `compile.sh` de yapar. Kip yazılmazsa release, platform yazılmazsa Linux'tur:

| Komut | Çıktısı |
|---|---|
| `./compile.sh` | `./main` |
| `./compile.sh debug` | `build/debug/main` |
| `./compile.sh release --android` | yayınlanan APK |
| `./compile.sh debug --android` | deneme APK'sı |
| `./compile.sh release --watch` | akıllı saatin APK'sı |

Depoya katkı verenler, her push'tan önce güncel saat dilimi listesini alan hook'u bir kez açar:

```bash
git config core.hooksPath .githooks
```

## Android

Uygulama Android 8.0 ve üstünde çalışır; internet ve konum izni istemez. Bildirim iznini yalnız ilk alarm kurulurken, ses dosyalarını okuma iznini yalnız alarma telefondan ses eklenirken sorar; ikincisi verilmezse ses, telefonun dosya seçicisinden eklenir. Derleme araçlarını `make` kendisi getirir. İlk çalıştırma yaklaşık 2 GB indirir ve Android SDK lisansının kabul edildiği anlamına gelir.

```bash
make android
```

Bu, geliştirirken kullanılan deneme paketidir; USB hata ayıklaması açık bir telefona `make android-install` kurar. Yayınlanan, küçültülmüş paketi `make android-apk` üretir.

Ana ekrana eklenebilen yedi widget vardır: ikisi sıradaki vakti, biri aynısını ince şeritte, dördü altı vakti gösterir. Yer ve ayarlar uygulamada seçilenlerdir. Widget'lar arka planda çalışmaz: görünüşleri günde on kadar kez, vakit veya kerahat değişince yenilenir, geri sayımı Android'in kendi sayacı işletir. Uyuyan telefonu uyandırmazlar. Pil tasarrufu açıkken de vaktinde yenilenirler; yalnız Vakit'in arka planda çalışması telefonun ayarlarından ayrıca kısıtlandıysa uygulama açılana kadar beklerler.

Alarmlar da uygulama kapalıyken çalar; Android'e yalnız sıradaki alarm verilir. ASUS, Xiaomi, Huawei gibi bazı markalar kapalı uygulamanın alarmını engeller: telefonun ayarlarında Vakit'e "otomatik başlatma" izni verilmelidir. Bir alarm böyle kaçarsa açılan satırda "otomatik başlatma kapalı" yazar.

`make android-release` Google Play'e yüklenecek paketleri (AAB) üretir: telefon ve akıllı saat. İmzaları için `android/keystore.properties` dosyasına `storeFile`, `storePassword`, `keyAlias` ve `keyPassword` yazılır; bu dosya depoya girmez. Dosya yoksa paketler bilgisayardaki deneme anahtarıyla imzalanır, Play bunu kabul etmez.

## Akıllı saat

Wear OS 3 ve üstünü kullanan saatlerde çalışır: Samsung Galaxy Watch 4 ve sonrası, Pixel Watch ve Google'ın saat sistemini kullanan öbür markalar. Telefona ve internete ihtiyaç duymaz, izin istemez. Yer ve hesap ayarları saatteki uygulamada seçilir.

![Akıllı saatte dört kutucuk, kadrandaki küçük alanlar ve uygulama](example-saat.png)

- **Kutucuklar** (saat ekranını yana kaydırınca açılan sayfalar): *Geri sayım* sıradaki vakte kalan süreyi, *Günün halkası* 24 saati vakitlerin renkleriyle, *Vakit listesi* altı vakti, *Ufuktaki güneş* güneşin gün içindeki yüksekliğini gösterir. Kerahat kırmızıdır.
- **Kadrandaki küçük alanlar:** kullanılan kadranda *Sıradaki vakit* veya *Kalan süre* seçilir. Kadranın verdiği yere göre halka, kısa veya uzun yazı olurlar.

Uygulama arka planda çalışmaz: önümüzdeki 30 saatin görünüşlerini saate bir kez verir, kalan süreyi ve halkaları saat kendisi işletir.

```bash
make watch           # deneme paketi
make watch-install   # USB veya Wi-Fi ile bağlı saate kurar; birden çok aygıt varsa DEVICE=seri numarası
make watch-emulator  # öykünücüde akıllı saat açar, ilk seferde 2 GB kadar indirir (SIZE=small, API=33)
```

Yayınlanan, küçültülmüş paketi `make watch-apk` üretir. İmzası telefondakiyle aynıdır.

### Başarım ölçümü

Bağlı telefonda uygulamanın CPU, güç ve bellek kullanımını, harita kaydırırken akıcılığı ve widget'ların yükünü ölçer; sonucu aynı telefondaki önceki ölçümle karşılaştırır:

```bash
make benchmark
```

Yaklaşık 11 dakika sürer, bu sırada telefona dokunulmaz. Seçili yer ve ekran ayarları ölçümden sonra geri gelir. `make benchmark ARGS=--quick` 3 dakikalık kaba bir ölçümdür. `make benchmark ARGS=--battery` hesap yerine gerçek pil akımını ölçer: başlayınca USB kablosu çekilir, telefon ana ekrana dönünce takılır.

Masaüstünün ölçümü programla dakikalarca rastgele oynar; donmayı, yutulan sürüklemeyi ve boşta süren çizimi arar, CPU, yanıt süresi ve belleği ölçer:

```bash
make benchmark-pc
```

Oyunlar görünmeyen ekranlarda geçer. `ARGS="--minutes 60"` süreyi uzatır, `ARGS=--screen` kendi ekranında ve ekran kartıyla oynar; fareyi ele geçirmez. Gerçek CPU değeri `--screen` ile ölçülendir: görünmeyen ekranda ekran kartının işini de işlemci yapar. Donma olursa hareketler, ekran görüntüsü ve programın o anda nerede olduğu `build/play/` altına yazılır.

İşlemcinin zamanının hangi işe gittiği, telefonda ve masaüstünde:

```bash
make profile
```

```bash
make profile-pc
```

Sonuçlar `benchmark/` klasörüne yazılır.

### Hata denetimi

İş parçacığı yarışı, bellek hatası ve sızıntı, sıfıra bölme ve tanımsız davranış; testler ve rastgele bir oyun denetim bayraklarıyla koşar, kod ayrıca durağan olarak incelenir:

```bash
make analyze
```

## Lisans

Vakit özgür yazılımdır: isteyen, istediği amaçla, izin almadan ve adını anmadan kullanabilir, değiştirebilir, dağıtabilir, satabilir ([BSD Zero Clause](LICENSE)).

İçindeki veriler ve kitaplıklar başkalarınındır ve kendi koşullarıyla gelir; GeoNames ile geoBoundaries verisini dağıtan, kaynağını yazmalıdır. Tam liste [data/lisanslar.txt](data/lisanslar.txt) dosyasındadır, iki pakette de bulunur.
