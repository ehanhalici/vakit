# Derleme tanımı CMakeLists.txt'dedir; bu dosya yalnız alışılmış komutları ona bağlar.
PC = build/pc

# Android araçları ortamda yoksa android/shell.nix getirir.
ANDROID_RUN = $(if $(ANDROID_NDK_ROOT),sh -c,nix-shell android/shell.nix --run)
GRADLE = gradle -p android --project-cache-dir ../build/android/.gradle
APK = build/android/gradle/outputs/apk/debug/vakit-debug.apk
RELEASE_APK = build/android/gradle/outputs/apk/release/vakit-release.apk
WATCH_APK = build/android/wear/gradle/outputs/apk/debug/wear-debug.apk
WATCH_RELEASE_APK = build/android/wear/gradle/outputs/apk/release/wear-release.apk

.PHONY: all main run test moon-data data clean android android-apk android-install android-release watch watch-apk watch-install watch-emulator benchmark benchmark-pc profile profile-pc analyze

all: main

$(PC)/Makefile: CMakeLists.txt
	cmake -S . -B $(PC) -G "Unix Makefiles"

main: $(PC)/Makefile
	+cmake --build $(PC) --target main

run: main
	./main

# `make -j8 test` hepsini aynı anda çalıştırır.
test: $(PC)/Makefile
	+cmake --build $(PC) --target check

moon-data: $(PC)/Makefile
	+cmake --build $(PC) --target build_moon
	$(PC)/build_moon 16 17 src/moon_data.inc

# tools/build_places.py ile tools/build_borders.py'nin çıktısından programın verisi (tools/pack_data.cpp)
data: $(PC)/Makefile
	+cmake --build $(PC) --target pack_data
	$(PC)/pack_data .cache/places/places.tsv .cache/borders/borders.raw data

# Telefona doğrudan kurulan deneme paketi
android:
	$(ANDROID_RUN) '$(GRADLE) :assembleDebug'
	@echo "Hazır: $(APK)"

android-install: android
	$(ANDROID_RUN) 'adb install -r $(APK)'

# Yayınlanan paket: küçültülmüş, hata ayıklamaya kapalı
android-apk:
	$(ANDROID_RUN) '$(GRADLE) :assembleRelease'
	@echo "Hazır: $(RELEASE_APK)"

# Akıllı saat (Wear OS): deneme paketi, yayınlanan paket, bağlı saate kurma
watch:
	$(ANDROID_RUN) '$(GRADLE) :wear:assembleDebug'
	@echo "Hazır: $(WATCH_APK)"

watch-apk:
	$(ANDROID_RUN) '$(GRADLE) :wear:assembleRelease'
	@echo "Hazır: $(WATCH_RELEASE_APK)"

watch-install: watch
	$(ANDROID_RUN) 'adb $(if $(DEVICE),-s $(DEVICE)) install -r $(WATCH_APK)'

# Öykünücüde bir akıllı saat açar; ilk seferde indirir (android/wear/emulator.nix). SIZE=small küçük ekran, API=33 eski sürüm
watch-emulator:
	nix-shell android/wear/emulator.nix --argstr api $(or $(API),36) --run 'sh android/wear/emulator.sh $(or $(SIZE),large)'

# Bağlı telefonda CPU, güç ve bellek ölçümü; seçenekler tools/benchmark.py'de (ARGS=--quick)
benchmark: android $(PC)/Makefile
	+cmake --build $(PC) --target test_widget
	$(ANDROID_RUN) '$(GRADLE) :benchmark:assembleDebug && python3 tools/benchmark.py $(ARGS)'

# Masaüstünde donma arayan uzun oyun ve CPU, yanıt, bellek ölçümü; seçenekler tools/play.py'de
benchmark-pc: main
	nix-shell tools/shell.nix --run 'python3 tools/play.py $(ARGS)'

# Gizli hataları arar: iş parçacığı yarışı, bellek, sıfıra bölme (tools/analyze.py)
TESTS = $(addprefix test_,settings timezone places sun moon eclipse hijri prayer diyanet widget alarm marks camera worker scene bands labels text)
analyze: $(PC)/Makefile
	nix-shell --run 'for c in memory thread; do (cmake -S . -B build/$$c -DVAKIT_CHECK=$$c >/dev/null && cmake --build build/$$c -j8 --target main $(TESTS)) & done; wait'
	nix-shell tools/shell.nix --run 'python3 tools/analyze.py'

# İşlemcinin zamanı hangi işe gidiyor: masaüstünde ve bağlı telefonda
profile-pc:
	nix-shell --run 'cmake -S . -B build/profile -DVAKIT_CHECK=profile >/dev/null && cmake --build build/profile -j8 --target main'
	nix-shell tools/shell.nix --run 'python3 tools/play.py --profile --program build/profile/main $(ARGS)'

profile: android
	$(ANDROID_RUN) '$(GRADLE) :benchmark:assembleDebug && python3 tools/benchmark.py --profile $(ARGS)'

# Play paketleri, telefon ve saat; imzaları için android/keystore.properties gerekir
android-release:
	$(ANDROID_RUN) '$(GRADLE) :bundleRelease :wear:bundleRelease'

clean:
	rm -rf build main
