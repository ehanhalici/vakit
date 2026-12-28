// Akıllı saat paketi (Wear OS 3 ve üstü): kutucuklar, kadrandaki küçük alanlar ve yer seçimi. Hesap ve veriler
// telefondakiyle aynıdır; telefona ihtiyaç duymaz.
import java.util.Properties

plugins {
    id("com.android.application")
}

val output = file("../../build/android/wear")
layout.buildDirectory.set(output.resolve("gradle"))

// Play, saat ve telefon paketlerini aynı uygulama sayar: kimlik ve imza aynı, sürüm numarası ayrı olmalıdır.
val signing = Properties().apply {
    file("../keystore.properties").takeIf { it.exists() }?.inputStream()?.use { load(it) }
}

android {
    namespace = "io.github.ehanhalici.vakit"
    compileSdk = 36
    buildToolsVersion = "36.0.0"
    ndkVersion = "28.2.13676358"

    defaultConfig {
        applicationId = "io.github.ehanhalici.vakit"
        minSdk = 30
        targetSdk = 36
        versionCode = 100000 + providers.gradleProperty("vakit.code").get().toInt()
        versionName = providers.gradleProperty("vakit.version").get()
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a", "x86_64") }
        externalNativeBuild {
            cmake {
                arguments += listOf("-DANDROID_STL=c++_static", "-DCMAKE_BUILD_TYPE=RelWithDebInfo", "-DVAKIT_WATCH=ON")
                targets += "vakit"
            }
        }
    }
    externalNativeBuild {
        cmake {
            path = file("../../CMakeLists.txt")
            version = "3.31.6"
            buildStagingDirectory = output.resolve("cxx")
        }
    }
    androidResources {
        noCompress += "bin"  // belleğe eşlenir
        ignoreAssetsPatterns += listOf("!map.bin", "!elevation.bin", "!borders.bin")  // saatte harita yok
    }
    sourceSets["main"].apply {
        manifest.srcFile("AndroidManifest.xml")
        java.setSrcDirs(listOf("java", "../shared/java"))
        res.setSrcDirs(listOf("res", "../shared/res"))
        assets.setSrcDirs(listOf("../../data"))
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    if (!signing.isEmpty) {
        signingConfigs.create("release") {
            storeFile = file("..").resolve(signing.getProperty("storeFile"))
            storePassword = signing.getProperty("storePassword")
            keyAlias = signing.getProperty("keyAlias")
            keyPassword = signing.getProperty("keyPassword")
        }
    }
    buildTypes["release"].apply {
        isMinifyEnabled = true
        isShrinkResources = true
        proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"))
        signingConfig = signingConfigs.findByName("release") ?: signingConfigs.getByName("debug")
    }
}

dependencies {
    implementation("androidx.wear.tiles:tiles:1.6.2")
    implementation("androidx.wear.watchface:watchface-complications-data-source:1.3.0")
    implementation("androidx.concurrent:concurrent-futures:1.3.0")
}
