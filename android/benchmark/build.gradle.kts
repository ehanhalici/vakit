// Başarım ölçümünün telefondaki yarısı (tools/benchmark.py kurar, işi bitince kaldırır). Uygulamaya girmez.
plugins {
    id("com.android.application")
}

layout.buildDirectory.set(file("../../build/android/benchmark"))

android {
    namespace = "io.github.ehanhalici.vakit.benchmark"
    compileSdk = 36
    buildToolsVersion = "36.0.0"
    defaultConfig {
        minSdk = 26
        targetSdk = 36
    }
    sourceSets["main"].apply {
        manifest.srcFile("AndroidManifest.xml")
        java.setSrcDirs(listOf("java"))
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    lint { checkReleaseBuilds = false }
}
