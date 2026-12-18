plugins {
    id("com.android.application") version "8.5.2"
    id("org.jetbrains.kotlin.android") version "1.9.24"
}

val versionCodeProperty = providers.gradleProperty("vinextVersionCode").orNull
val releaseVersionCode = if (versionCodeProperty == null) {
    600
} else {
    versionCodeProperty.toIntOrNull()
        ?: error("vinextVersionCode must be a positive Android versionCode")
}
require(releaseVersionCode in 1..2_100_000_000) {
    "vinextVersionCode must be in Android's supported range 1..2,100,000,000"
}

android {
    namespace = "ai.vinext"
    compileSdk = 34
    buildToolsVersion = "35.0.0"
    ndkVersion = "26.3.11579264"
    defaultConfig {
        applicationId = "ai.vinext.phantom"
        minSdk = 24
        targetSdk = 34
        versionCode = releaseVersionCode
        versionName = "8.0.0-vinext"
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a", "x86_64", "x86") }
    }
    sourceSets {
        getByName("main") {
            manifest.srcFile("AndroidManifest.xml")
        }
    }
    externalNativeBuild {
        cmake { path = file("CMakeLists.txt") }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
}
