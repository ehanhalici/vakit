# Derleme tanımı CMakeLists.txt'dedir; bu dosya yalnız alışılmış komutları ona bağlar.
PC = build/pc

# Android araçları ortamda yoksa android/shell.nix getirir.
ANDROID_RUN = $(if $(ANDROID_NDK_ROOT),sh -c,nix-shell android/shell.nix --run)
GRADLE = gradle -p android --project-cache-dir ../build/android/.gradle
APK = build/android/gradle/outputs/apk/debug/vakit-debug.apk

.PHONY: all main run test moon-data clean android android-install android-release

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

# Telefona doğrudan kurulan deneme paketi
android:
	$(ANDROID_RUN) '$(GRADLE) assembleDebug'
	@echo "Hazır: $(APK)"

android-install: android
	$(ANDROID_RUN) 'adb install -r $(APK)'

# Play paketi; android/keystore.properties varsa imzalanır
android-release:
	$(ANDROID_RUN) '$(GRADLE) bundleRelease'

clean:
	rm -rf build main
