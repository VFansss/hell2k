plugins {
    id("com.android.application")
}

android {
    namespace = "org.hell2k.app"
    compileSdk = 36

    defaultConfig {
        applicationId = "org.hell2k.app"
        minSdk = 26
        targetSdk = 36
        versionCode = 1
        versionName = "0.1.0"

        ndk {
            abiFilters += listOf("arm64-v8a", "x86_64")
        }
        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DHELL2K_ENABLE_SDL3=ON",
                    "-DHELL2K_BUILD_TESTS=OFF"
                )
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("../../CMakeLists.txt")
            version = "3.24.0+"
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}
