// OmniPlay Native for Android: the same C++ app (../../CMakeLists.txt) built with the NDK, started by
// SDLActivity (Java, from SDL 3.2.30) through MainActivity (Kotlin). libretro cores are bundled per ABI in
// cores/<abi>/ (fetched by ../fetch-cores.py) and loaded from the app's native library folder.
import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

val signing = Properties().apply {
    val f = rootProject.file("keystore.properties")  // not in git; points at the release key kept outside the repo
    if (f.exists()) f.inputStream().use { load(it) }
}

android {
    namespace = "com.tarikfnaf13.omniplay"
    compileSdk = 34
    buildToolsVersion = "36.0.0"
    ndkPath = System.getenv("ANDROID_NDK_HOME")
    ndkVersion = "28.2.13676358"  // NDK r28c

    defaultConfig {
        applicationId = "com.tarikfnaf13.omniplay"  // same as OmniPlay Mobil 0.x: installs as its update
        minSdk = 24
        targetSdk = 34
        versionCode = 10  // 1.0.0 was 6, 1.1.0 was 7, 1.1.1 was 8, 1.2.0 was 9
        versionName = "1.2.5"
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a", "x86_64") }  // armeabi-v7a: 32-bit TV sticks (Mi TV Stick)
        externalNativeBuild {
            cmake { arguments += listOf("-DANDROID_STL=c++_shared", "-DCMAKE_BUILD_TYPE=Release") }
        }
    }

    signingConfigs {
        create("release") {
            if (signing["storeFile"] != null) {
                storeFile = file(signing["storeFile"] as String)
                storePassword = signing["storePassword"] as String
                keyAlias = signing["keyAlias"] as String
                keyPassword = signing["keyPassword"] as String
            }
        }
    }
    buildTypes {
        release {
            isMinifyEnabled = false
            if (signing["storeFile"] != null) signingConfig = signingConfigs.getByName("release")
        }
    }

    externalNativeBuild {
        cmake {
            path = file("../../CMakeLists.txt")
            version = System.getenv("OMNIPLAY_CMAKE_VERSION") ?: "3.22.1"
        }
    }

    sourceSets["main"].apply {
        assets.srcDir(layout.buildDirectory.dir("generated/omniplay-assets"))
        assets.srcDir("core-files")  // core support files (PPSSPP pack) from fetch-cores.py, under system/
        jniLibs.srcDir("cores")
    }
    packaging { jniLibs { useLegacyPackaging = true } }  // cores are dlopen()ed from the library folder

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
}

// Fonts, wallpaper, logo and shaders go into the APK under assets/ (read through SDL_LoadFile).
val copyOmniPlayAssets by tasks.registering(Copy::class) {
    from(rootProject.file("../assets"))
    into(layout.buildDirectory.dir("generated/omniplay-assets/assets"))
}
tasks.named("preBuild") { dependsOn(copyOmniPlayAssets) }
