# Building `hell2k` (Native Windows, macOS, Linux, Web, Android)

No WSL2 or Bash scripts required. All orchestration runs via Python 3 stdlib ([build.py](build.py)), CMake 3.24+, and Ninja.

## Prerequisites
- **Python 3.11+** (`py` on Windows, `python3` on macOS/Linux)
- **Git**, **CMake 3.24+**, **Ninja**, and a **C++20 compiler** (GCC / `w64devkit`, Clang, or MSVC)
- **WebAssembly builds:** Native [Emscripten SDK (`emsdk`)](https://emscripten.org) 7.0.1, the version CI uses (auto-detected from `PATH`, `EMSDK`, `~/tools/emsdk`, `~/emsdk`)
- **Vite dev server / Cloudflare backend:** Node.js 20+ (and Bun 1.4+ for local `server/`)
- **Android builds:** Android SDK + NDK (`ANDROID_HOME`) + JDK 17 to 21 (found by `build.py` even when `JAVA_HOME` points to a newer one)

## Commands

Run `py build.py` for a menu, or `py build.py <category> <command>`. On macOS and Linux use `python3`. `--help` after a command shows its options.

Start with `py build.py chain build-run-dev` for the browser or `py build.py chain build-run-windows` for the desktop. Each command prepares what it needs by itself, private builds included if your ISO is in `work/`, named `WTF - Work Time Fun (USA).iso`. If a program is missing on your computer, `py build.py install tools` says how to install it.

### Build

| Command | What it does |
| --- | --- |
| `build.py build web` | Public site, checked, in `dist/web/` |
| `build.py build windows` | Windows program in `build/desktop/`, and `dist/hell2k-win-x64.zip` for players, checked for game data and missing DLLs. On Linux and macOS, `build linux` and `build macos` make only the program |
| `build.py build android` | APK signed with a debug key, for testing, in `build/android/` (`--abis`) |
| `build.py build android-package` | Release APK in `dist/`, checked. See [signing](#android-release-signing) |
| `build.py build web-private` | **(! Do not redistribute)** Site with your game files and the recompiled game code |
| `build.py build web-private-interp` | **(! Do not redistribute)** The same with the interpreter: faster to build, slower to play |
| `build.py build windows-private` | **(! Do not redistribute)** Program with your game files and the recompiled game code |
| `build.py build android-private` | **(! Do not redistribute)** APK with both (`--no-game` leaves the disc out) |
| `build.py build headless` | Runner without a window, used by `tools/headless_test.py` |

### Run

| Command | What it does |
| --- | --- |
| `build.py run windows` | Start the Windows build that is there (`-- --debug` for debug mode) |
| `build.py run windows-private` | Start the private one |
| `build.py run web` | Serve `dist/web/` as it is published |
| `build.py run dev` | Serve the web build through Vite, which reloads the page while you edit it |
| `build.py run dev-lan` | The same with HTTPS, for phones and other computers on the network or on Tailscale |
| `build.py run dev-lan-private` | The same with the `web-private` build |

### Install

| Command | What it does |
| --- | --- |
| `build.py install tools` | Say which tools are missing and how to install them |
| `build.py install framework` | Fetch the `src/third_party/PSPRecomp` submodule and apply `patches/` inside it |
| `build.py install recompiler` | Build `psp_recomp`, needed only for private builds |
| `build.py install web-tools` | Install Vite |
| `build.py install game` | Extract your ISO into `work/disc/` (`--iso <path>`) |
| `build.py install game-code` | Recompile the extracted game into `work/generated/` (`--clean`) |

Only `tools` is in the menu: builds run the others when needed. Use them to repeat a step or to give it options, such as the path of your ISO.

### Check

| Command | What it does |
| --- | --- |
| `build.py check legal` | Look for game data in the repository, or in the folders and packages you name |
| `build.py check cpp` | Build and run the C++ tests, then run the generated WebAssembly in Node.js |
| `build.py check python` | Python tests |
| `build.py check server` | Relay server tests (Bun) |

### Project

| Command | What it does |
| --- | --- |
| `build.py project info` | Versions, tools, network addresses, what is installed |
| `build.py project bump-patch` | Next `VERSION` for a fix |
| `build.py project bump-minor` | Next `VERSION` for a feature |
| `build.py project check-version` | Check that a release tag matches `VERSION` |
| `build.py project release-notes` | Commits that reached `master` without a pull request |

### Chain

| Command | What it does |
| --- | --- |
| `build.py chain build-run-windows` | `build windows`, `run windows` |
| `build.py chain build-run-dev` | `build web`, `run dev` |
| `build.py chain check-all` | Every `check` command. Run it before committing |
| `build.py chain for-testing` | The builds listed under `testing` |
| `build.py chain for-release` | `check-all`, then the builds listed under `release` |
| `build.py chain for-private` | **(! Do not redistribute)** The builds listed under `private` |

`config/build-for.json` lists which builds go together. To test something else on your computer only, write your own `testing` list in `config/build-for.local.json`, which git ignores.

Builds marked **(! Do not redistribute)** contain game data or code made from it. They go in `build/private/` and must never be published or shared. `build.py` refuses them in the public lists, and `check legal` rejects a program that contains recompiled game code.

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

Every push runs **CI**: checks, then the Windows, Android and web builds. On `master`, **Deploy Web** then publishes to GitHub Pages the exact site that CI built and checked. It compiles nothing. Pushes that only change `.md` files run neither.

Run **Release** manually on a branch to get the Windows ZIP and the Android APK for inspection. To publish, push a `v` tag matching the `VERSION` file at a commit on `master`. The workflow checks both conditions, builds the `release` list, checks the packages again, and publishes them with their SHA-256 checksums.

Workflows only call `build.py`, so every step can be repeated on your computer. Tests fail when a workflow uses a command that does not exist, builds something private, or does not match the `release` list.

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

Then `py build.py build android-package` writes `dist/hell2k-android-arm64.apk`. Without the values the file is `hell2k-android-arm64-unsigned.apk`, which cannot be installed.

The release workflow uses four repository secrets: `HELL2K_ANDROID_KEYSTORE_BASE64` (the keystore encoded as base64) and the last three variables above. A tag fails without them; a manual run builds an unsigned APK for inspection. The build log prints the certificate: its SHA-256 must be the same in every release.
