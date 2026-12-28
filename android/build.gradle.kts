// Android paketi. Derlenecek C++ kaynaklarını kökteki CMakeLists.txt belirler; veriler data/'dan
// doğrudan alınır, kopyası tutulmaz. Araçların sürümleri shell.nix ile aynıdır.
import java.util.Properties

plugins {
    id("com.android.application") version "8.13.2"
}

val output = file("../build/android")
layout.buildDirectory.set(output.resolve("gradle"))

// Yayın imzası isteğe bağlıdır: storeFile, storePassword, keyAlias, keyPassword. Depoya girmez. Yoksa bilgisayardaki
// deneme anahtarı kullanılır; onunla imzalanan paket Play'e yüklenemez ama önceki sürümlerin üstüne kurulur.
val signing = Properties().apply {
    file("keystore.properties").takeIf { it.exists() }?.inputStream()?.use { load(it) }
}

android {
    namespace = "io.github.ehanhalici.vakit"
    compileSdk = 36
    buildToolsVersion = "36.0.0"
    ndkVersion = "28.2.13676358"

    defaultConfig {
        applicationId = "io.github.ehanhalici.vakit"
        minSdk = 26
        targetSdk = 36
        versionCode = providers.gradleProperty("vakit.code").get().toInt()
        versionName = providers.gradleProperty("vakit.version").get()
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a", "x86_64") }
        externalNativeBuild {
            cmake {
                // Deneme sürümü de eniyilenir; yoksa hesaplar telefonda çok yavaş kalır.
                arguments += listOf("-DANDROID_STL=c++_static", "-DCMAKE_BUILD_TYPE=RelWithDebInfo")
                targets += "vakit"
            }
        }
    }
    externalNativeBuild {
        cmake {
            path = file("../CMakeLists.txt")
            version = "3.31.6"
            buildStagingDirectory = output.resolve("cxx")
        }
    }
    buildFeatures { prefab = true }
    androidResources { noCompress += "bin" }  // belleğe eşlenebilsinler
    sourceSets["main"].apply {
        manifest.srcFile("AndroidManifest.xml")
        java.setSrcDirs(listOf("java", "shared/java"))
        res.setSrcDirs(listOf("res", "shared/res"))
        assets.setSrcDirs(listOf("../data"))
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    if (!signing.isEmpty) {
        signingConfigs.create("release") {
            storeFile = file(signing.getProperty("storeFile"))
            storePassword = signing.getProperty("storePassword")
            keyAlias = signing.getProperty("keyAlias")
            keyPassword = signing.getProperty("keyPassword")
        }
    }
    buildTypes["release"].apply {
        isMinifyEnabled = true
        proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"))
        signingConfig = signingConfigs.findByName("release") ?: signingConfigs.getByName("debug")
    }
}

dependencies {
    implementation("androidx.games:games-activity:4.4.2")
    implementation("androidx.appcompat:appcompat:1.7.1")
    // Eski kotlin-stdlib-jdk7/8 parçaları kotlin-stdlib'e katıldı; aynı sürümde hizalanmazlarsa çakışırlar.
    implementation(platform("org.jetbrains.kotlin:kotlin-bom:1.8.22"))
}
