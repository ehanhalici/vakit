# Akıllı saatin öykünücüsü (`make watch-emulator`). Uygulamayı derlemek için gerekmez; ilk açılışta 2 GB kadar iner.
# Android SDK lisansı (https://developer.android.com/studio/terms) kabul edilmiş sayılır.
{ api ? "36" }:  # 36: Wear OS 6, 33: Wear OS 4
let
  pkgs = import <nixpkgs> {
    config.allowUnfree = true;
    config.android_sdk.accept_license = true;
  };
  sdk = (pkgs.androidenv.composeAndroidPackages {
    platformVersions = [ api ];
    includeEmulator = true;
    includeSystemImages = true;
    systemImageTypes = [ "android-wear" ];
    abiVersions = [ "x86_64" ];
    cmakeVersions = [ ];
  }).androidsdk;
in
pkgs.mkShell rec {
  buildInputs = [ sdk pkgs.jdk21 ];
  ANDROID_HOME = "${sdk}/libexec/android-sdk";
  ANDROID_SDK_ROOT = ANDROID_HOME;
  WATCH_API = api;
}
