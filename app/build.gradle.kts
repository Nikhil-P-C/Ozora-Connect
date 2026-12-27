plugins {
    alias(libs.plugins.android.application)
}

android {
    namespace = "com.ozora.connect"
    compileSdk = 36

    defaultConfig {
        applicationId = "com.ozora.connect"
        minSdk = 28
        targetSdk = 36
        versionCode = 128
        versionName = "1.28ff"
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a") }
    }
    buildTypes {
        release { isMinifyEnabled = false }
    }
    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }
}
