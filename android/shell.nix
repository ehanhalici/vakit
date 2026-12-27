# Android derleme araçları. Sürümler sabittir; ilk açılışta 1-2 GB iner.
# Android SDK lisansı (https://developer.android.com/studio/terms) kabul edilmiş sayılır.
let
  pkgs = import <nixpkgs> {
    config.allowUnfree = true;
    config.android_sdk.accept_license = true;
  };
  ndk = "28.2.13676358";
  buildTools = "36.0.0";
  sdk = (pkgs.androidenv.composeAndroidPackages {
    platformVersions = [ "36" ];
    buildToolsVersions = [ buildTools ];
    includeNDK = true;
    ndkVersions = [ ndk ];
    cmakeVersions = [ "3.31.6" ];
    includeEmulator = false;
    includeSystemImages = false;
  }).androidsdk;
in
pkgs.mkShell rec {
  buildInputs = [ sdk pkgs.jdk21 pkgs.gradle pkgs.python3 ];
  ANDROID_HOME = "${sdk}/libexec/android-sdk";
  ANDROID_NDK_ROOT = "${ANDROID_HOME}/ndk/${ndk}";
  JAVA_HOME = pkgs.jdk21.home;
  # Gradle'ın Maven'dan indirdiği aapt2 NixOS'ta çalışmaz.
  GRADLE_OPTS = "-Dorg.gradle.project.android.aapt2FromMavenOverride=${ANDROID_HOME}/build-tools/${buildTools}/aapt2";
}
