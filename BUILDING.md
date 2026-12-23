# Building `hell2k` (Native Windows, macOS, Linux, Web, Android)

No WSL2 or Bash scripts required. All orchestration runs via Python 3 stdlib ([build.py](build.py)), CMake 3.24+, and Ninja.

## Prerequisites
- **Python 3.11+** (`py` on Windows, `python3` on macOS/Linux)
- **Git**, **CMake 3.24+**, **Ninja**, and a **C++20 compiler** (GCC / `w64devkit`, Clang, or MSVC)
- **WebAssembly builds:** Native [Emscripten SDK (`emsdk`)](https://emscripten.org) (auto-detected from `PATH`, `EMSDK`, `~/tools/emsdk`, `~/emsdk`)
- **Vite dev server / Cloudflare backend:** Node.js 20+ (and Bun 1.4+ for local `server/`)
- **Android builds:** Android SDK + NDK (`ANDROID_HOME`) + JDK 17+

## Common Commands

```bash
# Interactive menu (all commands below are also listed here)
py build.py

# 1. Fetch patched PSPRecomp, build psp_analyze & psp_recomp, install Vite
py build.py setup

# 2. Build native headless runner + C++ regression tests
py build.py build win-x64-headless -j4
py build.py test

# 3. Build Zero-Preload WebAssembly bundle (0 bytes of game data — GitHub Pages ready, with WASM JIT)
py build.py build web-zero -j4
py build.py dev --mode zero --lan    # HTTPS on LAN / Tailscale (?profile&jit=1 vs ?profile&jit=0)

# 4. Build public Android ARM64 APK (0 bytes of game data, with Dynamic ARM64 JIT)
py build.py build android --abis arm64-v8a --interp

# 5. Build Windows x64 Desktop GUI (SDL3 + OpenGL 3.3)
py build.py build win-x64 -j4

# 6. Local BYO-ISO workflow (for web-interp / web-aot / local AOT development)
py build.py extract --iso "path/to/WTF - Work Time Fun (USA).iso"
py build.py build web-interp -j4
py build.py recomp                   # Generates work/generated/hell2k/ + overlays
py build.py build web-aot -j4
```

## PSP-V-JIT build and benchmark flags

The standalone MIT dynamic JIT library (`src/jit/`, WebAssembly + ARM64 backends) is enabled by default (`-DHELL2K_ENABLE_JIT=ON`):
- **Compile-time toggle:** pass `-DHELL2K_ENABLE_JIT=OFF` to CMake to disable runtime JIT execution.
- **Web A/B benchmark:** append `?profile&jit=1` vs `?profile&jit=0` to the URL.
- **Native / Headless A/B benchmark:** pass `--jit` or `--no-jit` on the command line.
- **Android A/B benchmark:** toggle **"PSP-V-JIT (ARM64)"** in the launcher screen.

See [PSP-V-JIT](docs/PSP-V-JIT.md) for backend scope, date versions, tested games, and integration pitfalls.

## Web portal configuration

See the [web portal design and reuse guide](docs/WEB_PORTAL.md) for UX principles, source layout, and how to adapt the portal to another game.

Edit [`config/web-portal.json`](config/web-portal.json) to set the site title, repository URL, and disc label. Choose a stylesheet by its name in [`web/themes/`](web/themes), or set `theme` to an empty string to use the base layout and palette. Set `themeColor` to match the browser chrome to your theme.

| Switch | Effect when disabled |
| --- | --- |
| `nativeDownloads` | Hides native download links, the download section, and the mobile download prompt. |
| `memoryCardSync` | Disables the web sync dialog and its entry points. Local save status and ZIP backups remain available. |
| `firefoxNotice` | Suppresses the Firefox performance notice. |
| `mobileNotice` | Suppresses the mobile performance notice. This notice requires native downloads. |

Vite reads this file live. Static builds resolve it when CMake configures the portal. The shared [asset manifest](web/assets.json) maps source files to their published URLs, including original icons in [`packaging/web/icons/`](packaging/web/icons). GitHub Pages installs the `web-portal` component from the zero-preload interpreter build. That component is available only for zero-preload interpreter builds.

To reuse the portal, keep the page, scripts, and base styles in `web/`, and supply your own project config, theme, and icons. Adapt the runtime and game-specific integrations in the ISO bridge, save parser, and touch controls to match your target.

## GitHub Pages and releases

Pull requests build the zero-preload web bundle. Pushes to `master` build and deploy it to GitHub Pages independently of version tags. Running **Deploy Web** on a feature branch builds the Pages artifact for inspection.

Run **Release (Zero-Game-Code Public Builds)** manually on a branch to verify the Windows ZIP and Android ARM64 APK. To publish a GitHub Release, push a `v` tag matching the `VERSION` file at a commit on `master`. The release workflow checks both conditions before building and then publishes the two packages with their SHA-256 checksums.

### Android release signing

Every public APK must be signed with the same key. A different key, or a debug APK, forces players to uninstall the app and lose their saves. The key never enters git: keep the `.jks` file and its passwords in a private place with an offline backup, because a lost key cannot be replaced.

Create it once, outside the repository. `keytool` comes with the JDK and asks for the passwords:

```
keytool -genkeypair -v -keystore hell2k-release.jks -alias hell2k -keyalg RSA -keysize 4096 -validity 10000
```

Gradle reads four values from environment variables, or from the matching properties in `~/.gradle/gradle.properties`:

| Environment variable | Gradle property |
| --- | --- |
| `HELL2K_ANDROID_KEYSTORE_PATH` | `hell2k.android.keystore.path` |
| `HELL2K_ANDROID_KEYSTORE_PASSWORD` | `hell2k.android.keystore.password` |
| `HELL2K_ANDROID_KEY_ALIAS` | `hell2k.android.key.alias` |
| `HELL2K_ANDROID_KEY_PASSWORD` | `hell2k.android.key.password` |

Then `py build.py build android --release --abis arm64-v8a --interp` writes `android/app/build/outputs/apk/release/app-release.apk`. Without the values the file is `app-release-unsigned.apk`, which cannot be installed.

The release workflow uses four repository secrets: `HELL2K_ANDROID_KEYSTORE_BASE64` (the keystore encoded as base64) and the last three variables above. A tag fails without them; a manual run builds an unsigned APK for inspection. The build log prints the certificate: its SHA-256 must be the same in every release.
