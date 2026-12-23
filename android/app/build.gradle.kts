plugins {
    id("com.android.application")
}

val repoRoot: File = rootDir.parentFile
val hell2kVersion: String = repoRoot.resolve("VERSION").readText().trim()
val hell2kVersionCode: Int = run {
    val m = Regex("""^(\d+)\.(\d+)\.(\d+)(?:-.*)?$""").matchEntire(hell2kVersion)
        ?: error("Invalid root VERSION file: '$hell2kVersion'")
    m.groupValues[1].toInt() * 10000 + m.groupValues[2].toInt() * 100 + m.groupValues[3].toInt()
}
val hell2kAbis: List<String> =
    (findProperty("hell2k.abis") as String? ?: "arm64-v8a,x86_64")
        .split(",").map { it.trim() }.filter { it.isNotEmpty() }
val hell2kAot: Boolean =
    (findProperty("hell2k.aot") as String? ?: "false").equals("true", ignoreCase = true)
val hell2kBundleAssetsDir: String? =
    (findProperty("hell2k.bundleAssetsDir") as String?)?.takeIf { it.isNotBlank() }
val hell2kHasBundledDisc: Boolean =
    hell2kBundleAssetsDir != null && file(hell2kBundleAssetsDir).isDirectory

fun signingValue(name: String): String? =
    (findProperty(name) as String?) ?: System.getenv(name.uppercase().replace('.', '_'))

val releaseKeystore = signingValue("hell2k.android.keystore.path")

android {
    namespace = "org.hell2k.app"
    compileSdk = 37
    ndkVersion = "29.0.14206865"

    defaultConfig {
        applicationId = "org.hell2k.app"
        minSdk = 29
        targetSdk = 37
        versionCode = hell2kVersionCode
        versionName = hell2kVersion
        buildConfigField("boolean", "HAS_BUNDLED_DISC", hell2kHasBundledDisc.toString())

        ndk {
            abiFilters += hell2kAbis
        }
        externalNativeBuild {
            cmake {
                val cmakeArgs = mutableListOf(
                    "-DHELL2K_ENABLE_SDL3=ON",
                    "-DHELL2K_BUILD_TESTS=OFF",
                    "-DANDROID_STL=c++_static",
                    "-DHELL2K_PURE_INTERPRETER=${if (hell2kAot) "OFF" else "ON"}",
                )
                val localSdl3 = listOf(
                    repoRoot.resolve("build/desktop/_deps/sdl3-src"),
                    repoRoot.resolve("build/private/desktop-aot/_deps/sdl3-src"),
                ).firstOrNull { it.resolve("CMakeLists.txt").isFile }
                if (localSdl3 != null) {
                    cmakeArgs += "-DFETCHCONTENT_SOURCE_DIR_SDL3=${localSdl3.invariantSeparatorsPath}"
                }
                arguments += cmakeArgs
                // Always optimize native MIPS interpreter & GE even in debug APKs (-O0 is ~30x slower).
                cFlags += listOf("-O3", "-DNDEBUG")
                cppFlags += listOf("-O3", "-DNDEBUG")
                targets += "hell2k_sdl3"
            }
        }
    }

    signingConfigs {
        if (releaseKeystore != null) {
            create("release") {
                storeFile = file(releaseKeystore)
                storePassword = signingValue("hell2k.android.keystore.password")
                keyAlias = signingValue("hell2k.android.key.alias")
                keyPassword = signingValue("hell2k.android.key.password")
            }
        }
    }

    buildTypes {
        getByName("debug") {
            applicationIdSuffix = ".debug"
            versionNameSuffix = "-debug"
        }
        getByName("release") {
            isMinifyEnabled = false
            signingConfig = signingConfigs.findByName("release")
        }
    }

    externalNativeBuild {
        cmake {
            path = repoRoot.resolve("CMakeLists.txt")
            version = "4.1.2"
        }
    }

    packaging {
        jniLibs {
            useLegacyPackaging = false
        }
    }

    buildFeatures {
        buildConfig = true
    }

    androidResources {
        // Avoid re-compressing large already-compressed disc archives/videos in private bundled builds.
        noCompress += listOf("pkb", "pkh", "pmf", "sgb", "bin", "dat", "iso")
    }

    sourceSets {
        getByName("main") {
            // Package shared config/controls.json directly into APK assets (no duplication).
            assets.srcDir(repoRoot.resolve("config"))
            // Optional local private build only: bundle local gitignored disc assets when explicitly requested.
            if (hell2kHasBundledDisc) {
                assets.srcDir(file(hell2kBundleAssetsDir!!))
            }
        }
    }

    lint {
        abortOnError = false
        disable += listOf("GradleDependency", "OldTargetApi", "NewerVersionAvailable")
    }
}

// Ship the license notices inside the APK (assets/licenses/). Generated assets must go through the variant
// API: Android Gradle Plugin 9 rejects providers passed to assets.srcDir().
abstract class CopyLicenseAssets : DefaultTask() {
    @get:InputFiles
    @get:PathSensitive(PathSensitivity.NAME_ONLY)
    abstract val licenses: ConfigurableFileCollection

    @get:OutputDirectory
    abstract val outputDir: DirectoryProperty

    @TaskAction
    fun copy() {
        val out = outputDir.get().asFile
        out.deleteRecursively()
        licenses.forEach { it.copyTo(out.resolve("licenses/${it.name}")) }
    }
}

val copyLicenseAssets = tasks.register<CopyLicenseAssets>("copyLicenseAssets") {
    licenses.from(listOf("LICENSE", "LICENSE-MIT", "THIRD_PARTY_LICENSES.md").map { repoRoot.resolve(it) })
}

androidComponents {
    onVariants { variant ->
        variant.sources.assets?.addGeneratedSourceDirectory(copyLicenseAssets, CopyLicenseAssets::outputDir)
    }
}
