# Building `hell2k` (Native Windows, macOS, Linux, Web, Android)

No WSL2 or Bash scripts required. All orchestration runs via Python 3 stdlib ([build.py](build.py)), CMake 3.24+, and Ninja.

## Prerequisites
- **Python 3.11+** (`py` on Windows, `python3` on macOS/Linux)
- **Git**, **CMake 3.24+**, **Ninja**, and a **C++20 compiler** (GCC / `w64devkit`, Clang, or MSVC)
- **WebAssembly builds:** Native [Emscripten SDK (`emsdk`)](https://emscripten.org) 7.0.1, the version CI uses (auto-detected from `PATH`, `EMSDK`, `~/tools/emsdk`, `~/emsdk`)
- **Vite dev server:** Node.js 20+
- **Web client tests:** Bun 1.4+
- **Android builds:** Android SDK + NDK (`ANDROID_HOME`) + JDK 17 to 21 (found by `build.py` even when `JAVA_HOME` points to a newer one)

## Commands

Run `py build.py` for a menu, or `py build.py <category> <command>`. On macOS and Linux use `python3`. `--help` after a command shows its options.

Start with `py build.py chain build-run-dev` for the browser or `py build.py chain build-run-windows` for the desktop. Each command prepares what it needs by itself, and private builds ask where your ISO is. If a program is missing on your computer, `py build.py install tools` says how to install it.

### Build

Each command leaves its finished result in a folder with its own name, emptied every time:

| Folder | What is in it |
| --- | --- |
| `build/` | Unfinished pieces of the compiler. Deleting it only means compiling everything again |
| `dist/<command>/` | Finished, can be published |
| `private/<command>/` | Finished, **(! Do not redistribute)** |

| Command | What it does |
| --- | --- |
| `build.py build web` | Public site, checked, in `dist/web/` |
| `build.py build windows` | Program in `dist/windows/hell2k/`, and beside it `hell2k-<version>-windows-x64.zip` for players, checked for game data and missing DLLs. On Linux and macOS, `build linux` and `build macos` make only the program |
| `build.py build android-debug` | APK to try on your phone, in `dist/android-debug/`. Signed with a debug key, it installs next to the public app (`--abis`) |
| `build.py build android-release` | APK for players, in `dist/android-release/`, checked. See [signing](#android-release-signing) |
| `build.py build web-private` | **(! Do not redistribute)** The public site with your game inside |
| `build.py build windows-private` | **(! Do not redistribute)** The public program with your game beside it |
| `build.py build android-private` | **(! Do not redistribute)** The public APK with your game inside (`--abis`), signed with your release key if you have one, otherwise with the debug key |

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

Builds prepare everything else by themselves.

### Check

| Command | What it does |
| --- | --- |
| `build.py check legal` | Look for game data in the repository, or in the folders and packages you name |
| `build.py check cpp` | Build and run the C++ tests, then run the generated WebAssembly in Node.js |
| `build.py check python` | Python tests |
| `build.py check web` | Tests of the web client: save parser, Memory Card encryption, game launch (Bun) |

### Project

| Command | What it does |
| --- | --- |
| `build.py project info` | Versions, tools, network addresses, what is installed |
| `build.py project bump-patch` | Next `VERSION` for a fix |
| `build.py project bump-minor` | Next `VERSION` for a feature |

### Chain

| Command | What it does |
| --- | --- |
| `build.py chain build-run-windows` | `build windows`, `run windows` |
| `build.py chain build-run-dev` | `build web`, `run dev` |
| `build.py chain check-all` | Every `check` command above. Run it before committing |
| `build.py chain for-testing` | The builds listed under `testing` |
| `build.py chain for-release` | `check-all`, then the builds listed under `release` |
| `build.py chain for-private` | **(! Do not redistribute)** The builds listed under `private` |

### Internal

Commands of the categories above that people do not need. The menu lists them last, without a number.

| Command | Who uses it |
| --- | --- |
| `build.py project check-version` | Release workflow: the tag must match `VERSION` |
| `build.py project release-notes` | Release workflow: commits that reached `master` without a pull request |
| `build.py build headless` | `tools/headless_test.py`: runner without a window |
| `build.py check recompiler` | CI workflow: `psp_recomp` still compiles with our patches |
| `build.py build windows-private-recompiled` | **(! Do not redistribute)** Nobody, normally. The program with the game's code translated to C++ by PSPRecomp: about an hour to compile, kept in case a minigame is too slow without it |

`config/build-for.json` lists which builds go together. To test something else on your computer only, write your own `testing` list in `config/build-for.local.json`, which git ignores.

Builds marked **(! Do not redistribute)** contain game data or code made from it. They go in `private/` and must never be published or shared. `build.py` refuses them in the public lists, and `check legal` rejects a program that contains recompiled game code.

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

To sign on your computer, put the key in a folder named `.hell2k-signing` in your home folder, and beside it a file `signing.properties`:

```
hell2k.android.keystore.path=hell2k-release.jks
hell2k.android.keystore.password=...
hell2k.android.key.alias=hell2k
hell2k.android.key.password=...
```

`build.py` reads it only for `build android-release` and `build android-private`. Write the passwords as they are, without quotes. They are plain text, so keep the folder private. Do not use `~/.gradle/gradle.properties`: every Gradle project you build could read them there. **Never** put them in `android/gradle.properties`, which is in git.

Environment variables work too, and win over the file. The release workflow uses them:

| Environment variable | Same value in `signing.properties` |
| --- | --- |
| `HELL2K_ANDROID_KEYSTORE_PATH` | `hell2k.android.keystore.path` |
| `HELL2K_ANDROID_KEYSTORE_PASSWORD` | `hell2k.android.keystore.password` |
| `HELL2K_ANDROID_KEY_ALIAS` | `hell2k.android.key.alias` |
| `HELL2K_ANDROID_KEY_PASSWORD` | `hell2k.android.key.password` |

Then `py build.py build android-release` writes `dist/android-release/hell2k-<version>-android-arm64.apk`. It is the same app that GitHub publishes, with the same key, so one can update the other. Without the values the name ends in `-unsigned.apk`, which cannot be installed.

The release workflow uses four repository secrets: `HELL2K_ANDROID_KEYSTORE_BASE64` (the keystore encoded as base64) and the last three variables above. A tag fails without them; a manual run builds an unsigned APK for inspection. The build log prints the certificate: its SHA-256 must be the same in every release.
