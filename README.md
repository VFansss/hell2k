<p align="center">
  <img src="media/banner.svg" alt="hell2k — Portable PSP runtime and static recompiler for WTF: Work Time Fun" width="100%" />
</p>

<p align="center">
  <a href="https://vfansss.github.io/hell2k/"><img src="https://img.shields.io/badge/%E2%96%B6%20play-in%20your%20browser-097D8A?style=for-the-badge" alt="Play in your browser" /></a>
  <a href="https://github.com/VFansss/hell2k/releases"><img src="https://img.shields.io/badge/download-releases-1B4954?style=for-the-badge" alt="Download releases" /></a>
  <a href="BUILDING.md"><img src="https://img.shields.io/badge/build-from%20source-18A838?style=for-the-badge" alt="Build from source" /></a>
  <a href="COMPATIBILITY.md"><img src="https://img.shields.io/badge/compatibility-tracker-1B4954?style=for-the-badge" alt="Compatibility tracker" /></a>
  <a href="https://paypal.me/VFansss"><img src="https://img.shields.io/badge/support-PayPal-097D8A?style=for-the-badge" alt="Support the developer on PayPal" /></a>
</p>

<p align="center">
  <a href="https://github.com/VFansss/hell2k/actions/workflows/ci.yml"><img src="https://github.com/VFansss/hell2k/actions/workflows/ci.yml/badge.svg?branch=master" alt="CI" /></a>
  <a href="https://github.com/VFansss/hell2k/actions/workflows/deploy-web.yml"><img src="https://github.com/VFansss/hell2k/actions/workflows/deploy-web.yml/badge.svg?branch=master" alt="Deploy Web" /></a>
  <a href="https://github.com/VFansss/hell2k/actions/workflows/release.yml"><img src="https://github.com/VFansss/hell2k/actions/workflows/release.yml/badge.svg" alt="Release" /></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-AGPL--3.0--only-097D8A" alt="License: AGPL-3.0-only" /></a>
  <img src="https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white" alt="C++20" />
  <img src="https://img.shields.io/badge/WebAssembly-WebGL%202-654FF0?logo=webassembly&logoColor=white" alt="WebAssembly and WebGL 2" />
  <img src="https://img.shields.io/badge/dynamic%20JIT-WASM%20%7C%20ARM64-654FF0" alt="Dynamic JIT: WASM and ARM64" />
  <img src="https://img.shields.io/badge/SDL-3-1D4F91" alt="SDL3" />
  <img src="https://img.shields.io/badge/platforms-Web%20%7C%20Windows%20%7C%20Android-097D8A" alt="Platforms: Web, Windows, Android" />
  <img src="https://img.shields.io/badge/original%20assets-0%20bytes-18A838" alt="Zero original assets" />
</p>

| Title screen | Main menu (HOME) |
| :-: | :-: |
| <a href="media/screenshots/screenshot-1.png"><img src="media/screenshots/screenshot-1.png" width="420" alt="WTF: Work Time Fun title screen running in hell2k" /></a> | <a href="media/screenshots/screenshot-2.png"><img src="media/screenshots/screenshot-2.png" width="420" alt="Main HOME hub with Placement Office, Vending Machine, Hell Cantina, and LED displays" /></a> |
| Pendemonium | Lumberjack |
| <a href="media/screenshots/screenshot-3.png"><img src="media/screenshots/screenshot-3.png" width="420" alt="Pendemonium minigame running in hell2k" /></a> | <a href="media/screenshots/screenshot-4.png"><img src="media/screenshots/screenshot-4.png" width="420" alt="Lumberjack minigame running in hell2k" /></a> |
| Baseball Superstar | Chick Sorting |
| <a href="media/screenshots/screenshot-5.png"><img src="media/screenshots/screenshot-5.png" width="420" alt="Baseball Superstar minigame running in hell2k" /></a> | <a href="media/screenshots/screenshot-6.png"><img src="media/screenshots/screenshot-6.png" width="420" alt="Chick Sorting minigame running in hell2k" /></a> |

<p align="center"><sub>Screenshots of <b>hell2k</b> running with a user-supplied copy of <i>WTF: Work Time Fun</i> (<code>ULUS-10172</code> v1.01). Click any image to view full size.</sub></p>

**hell2k** is an independent, open-source preservation project for the PlayStation Portable game **WTF: Work Time Fun** (known internally as `hell2k` / *Baito Hell 2000*). It provides a portable C++20 PSP runtime, a hardware-accelerated GE renderer, and an optional static recompilation toolchain so the original collection of 40 odd-job minigames, 10 tools, and 255 capsule trinkets stays playable on modern browsers, desktops, and mobile devices.

The runtime includes [**PSP-V-JIT**](docs/PSP-V-JIT.md), our MIT-licensed Allegrex recompiler for WebAssembly and ARM64. It compiles frequently executed guest code and gives other PSPRecomp projects a reusable CPU backend.

| Field | Value |
| :--- | :--- |
| **Target Original** | *WTF: Work Time Fun* (`ULUS-10172`, USA v1.01) |
| **Play Online** | <https://vfansss.github.io/hell2k/> |
| **License** | [AGPL-3.0-only](LICENSE) for `hell2k`, [MIT](LICENSE-MIT) for PSP-V-JIT and some files: see [what is under which license](#credits-third-party-libraries--licensing) |
| **Repository** | <https://github.com/VFansss/hell2k> |
| **Platforms** | Web (`WebAssembly` + `WebGL 2`), Windows (`SDL3` + `OpenGL 3.3`), Android (`SDL3` + `GLES 3`), macOS / Linux (from source) |
| **Original Assets** | `0 bytes` — Bring Your Own ISO |

> [!IMPORTANT]
> **Legal & Copyright Notice**: This repository and the published GitHub Pages web build contain **zero copyrighted game files, binaries, assets, audio, movies, or generated game C++**. You must supply your own legally obtained ISO of the supported North American release (**`ULUS-10172`, v1.01**). All ISO-derived files and generated C++ stay in local, gitignored directories.
>
> **hell2k** is an unofficial, independent open-source preservation project and is not affiliated with, sponsored by, or endorsed by any original publisher, developer, or rights holder.

---

## Table of Contents

- [Legal & Copyright (Zero Game Code Policy)](#legal--copyright-zero-game-code-policy)
- [How to Play](#how-to-play)
  - [Play in Your Browser](#play-in-your-browser)
  - [Desktop & Android](#desktop--android)
- [Project Scope & Compatibility](#project-scope--compatibility)
- [Runtime Modes](#runtime-modes)
- [Savedata](#savedata)
- [Building from Source](#building-from-source)
- [Support the Project](#support-the-project)
- [Credits, Third-Party Libraries & Licensing](#credits-third-party-libraries--licensing)
- [Documentation](#documentation)

---

## Legal & Copyright (Zero Game Code Policy)

**hell2k does not contain, host, or distribute any copyrighted material.** Like open-source emulators (PPSSPP, Dolphin, RetroArch) and clean-room engine reimplementations, this project is designed from day one to stay 100% legally clean:

- **0 bytes of game data:** No ISOs, `BOOT.BIN`, `EBOOT.BIN`, `.prx`, `.pkb`/`.pkh`, `.pmf` movies, audio, textures, saves, or decryption keys exist anywhere in this repository, GitHub Pages, or GitHub Releases.
- **0 bytes of translated game code in every public build:** Unlike third-party sites that distribute pre-compiled AOT `.wasm` or `.exe` binaries translated from commercial games, **every public artifact** (GitHub Pages, Windows `hell2k-<version>-windows-x64.zip`, and Android `hell2k-<version>-android-arm64.apk`) is compiled with **`HELL2K_PURE_INTERPRETER=ON`** — containing **0 bytes of game code or assets**, only our own open-source runtime, GE renderer, HLE, and MIPS execution engine (just like PPSSPP or Dolphin):
  - **Windows x64** runs at a locked **60 FPS** on our fast C++ basic-block MIPS interpreter (~2–3 ms/frame CPU) — no JIT needed, no AOT game code shipped.
  - **Android ARM64 & Web (Browser)** pair the same pure-interpreter runtime with our clean-room on-device **Dynamic JIT** (`src/jit/`, ARM64 & WebAssembly) that translates the user's ISO locally at runtime for full 60 FPS gameplay.
- **Client-side Bring Your Own ISO (BYO-ISO):** You supply your own legally obtained *WTF: Work Time Fun* (`ULUS-10172` v1.01) ISO. In the browser, it is read locally on your device and is **never uploaded** to any server.
- **Private builds are the public ones with your game inside:** `py build.py chain for-private` makes them **strictly on your own machine**, in the gitignored `private/` folder, for personal use only.
- **Automated CI enforcement:** Every test run and CI workflow executes [`tools/publish_check.py`](tools/publish_check.py) over all tracked files and inside every finished package, blocking game extensions, PSP/ELF/PMF/RPK/GIM magic headers, and generated recompiler C++.

---

## How to Play

### Play in Your Browser

Open **<https://vfansss.github.io/hell2k/>** — the web player ships the zero-preload WebAssembly runtime (~1.2 MB `.wasm`, 0 bytes of game data):

1. Open <https://vfansss.github.io/hell2k/> in a modern browser with **WebAssembly** and **WebGL 2** support (Chromium-based browsers such as Edge or Chrome are recommended for full multi-threaded performance).
2. Drop or select your legally obtained *WTF: Work Time Fun* (`ULUS-10172` v1.01) `.iso` file.
3. The runtime reads disc sectors directly on demand inside your browser. Your ISO **never leaves your device** and can be cached locally in browser storage for instant subsequent launches.

> You can also serve the web player locally at any time with `py build.py chain build-run-dev`.

### Desktop & Android

- **Windows (`SDL3` + `OpenGL 3.3`)**: Build `hell2k.exe` natively via `py build.py build windows`. Place your ISO next to the executable or pass its path on startup.
- **Android (`SDL3` + `GLES 3`)**: Build an `arm64-v8a` APK via `py build.py build android-debug`. `py build.py build android-release` makes the APK for players and signs it if you have a key: see [signing](BUILDING.md#android-release-signing). Includes touch controls (with mini analog stick for tools like *Eye Spy*) and full controller support.
- **macOS & Linux**: Native headless and SDL3 builds work directly through the same Python + CMake + Ninja workflow (zero WSL2 or Bash scripts required).

---

## Project Scope & Compatibility

**hell2k** targets complete, faithful playability of *WTF: Work Time Fun* (`ULUS-10172` v1.01):

- **40 playable Jobs (minigames)** loaded dynamically from the game's `RPK\x1a` archive (`50` CodeWarrior `MWo3` overlays mapped at `0x09F19200`).
- **10 unlockable Tools** (*Eye Spy*, *Handy Light*, *World Clock*, *Counter*, *BINGO!*, etc.) and **255 capsule machine trinkets**.
- **235 / 235 PSP HLE imports resolved** across kernel threads, filesystem, display, GE graphics, ATRAC3+/SAS audio, RTC clock, savedata, PSMF/MPEG movies, and offline Ad-Hoc stubs.
- **Hardware-accelerated graphics** across WebGL 2 (Web), OpenGL 3.3 (Desktop), and GLES 3 (Android), plus a deterministic software GE renderer for headless C++ regression tests.
- **Quality-of-life host enhancements** such as single-slot automatic save handling, isolated Debug Mode (`ms0_debug/`), and one-click web diagnostics.

See [`COMPATIBILITY.md`](COMPATIBILITY.md) for the live per-job and per-tool playtest status matrix.

---

## Runtime Modes

| Mode | Target | How it works |
| :--- | :--- | :--- |
| **Zero-Build Web Player + WASM JIT** (`build web`) | Browser (GitHub Pages) | Publishes only the ~1.2 MB WebAssembly runtime (`0 bytes` of game data). Dynamically compiles hot MIPS basic blocks into native `.wasm` modules at runtime (`src/jit/jit_wasm.cpp`, toggleable with `?jit=0/1`) directly from the ISO you supply in the browser. |
| **Public Windows x64 & Android ARM64** (`HELL2K_PURE_INTERPRETER=ON`) | GitHub Releases (`0 bytes` game code) | Ships zero translated game code (100% legal to publish). **Windows x64** (`hell2k-<version>-windows-x64.zip`) hits locked 60 FPS using our fast basic-block MIPS interpreter (~2–3 ms/frame CPU, no JIT required). **Android `arm64-v8a`** (`hell2k-<version>-android-arm64.apk`) and Apple Silicon additionally compile hot MIPS blocks on-device to native AArch64 machine code (`src/jit/jit_arm64.cpp`, toggleable via `--no-jit` or the Android launcher checkbox) for 60 FPS gameplay without shipping AOT game code. |
| **Static Recompilation** (`windows-private-recompiled`) | Local, Windows only, no longer needed for normal play | Translates `BOOT.BIN` **and all 50 minigame/tool overlays (`0x09F19200`)** ahead of time into native C++20 via `PSPRecomp`. Any unlowered path seamlessly falls back to the built-in basic-block MIPS Allegrex interpreter / JIT. Generated files stay strictly local (never committed or published). |
| **Headless Runner** (`build headless`) | CI & regression tests | Runs without a window or GPU using the software GE renderer for automated boot, graphics, HLE, and savegame verification. |

---

## Savedata

`hell2k` reads and writes the original unencrypted PSP save container (`PSP/SAVEDATA/ULUS10172DATA00/BH2000.BIN`, `256,336` bytes), so saves are standard and portable across platforms:

| Platform | Save location |
| :--- | :--- |
| **Web** | Browser storage (IndexedDB). The page asks the browser to protect it, but clearing the site's data deletes it: export a ZIP backup |
| **Desktop** | Local `ms0/PSP/SAVEDATA/ULUS10172DATA00/` next to the runtime (with isolated `ms0_debug/` when Debug Mode is active) |
| **Android** | Private app storage. Open Android's **Files** app and choose **hell2k** in its side menu to copy, restore or delete saves. Close the game first: it keeps the save in memory and can write over yours |

The complete binary container layout and `TBB 151` database format are documented in [`SAVEDATA.md`](SAVEDATA.md).

---

## Building from Source

All build orchestration runs natively on **Windows, macOS, and Linux** using stdlib-only Python 3 ([`build.py`](build.py)), CMake 3.24+, and Ninja — no WSL2 or shell scripts required.

**Prerequisites**: Python 3.11+, Git, CMake 3.24+, Ninja, and a C++20 compiler (GCC / `w64devkit`, Clang, or MSVC). Web builds additionally require the native [Emscripten SDK (`emsdk`)](https://emscripten.org/) and Node.js 20+. (On macOS/Linux, use `python3` in place of `py`.)

```powershell
# Interactive menu listing every setup, build, test, and dev command
py build.py

# 1. See which programs are missing, and how to install them
py build.py install tools

# 2. Build the WebAssembly player (0 bytes of game data) and open it
py build.py chain build-run-dev

# 3. Run the legal check and every test
py build.py chain check-all
```

See [`BUILDING.md`](BUILDING.md) for native desktop/SDL3 builds, Android APK builds, local ISO extraction, and AOT static recompilation.

---

## Support the Project

hell2k is free. If you enjoy it, you can support its developer on [PayPal](https://paypal.me/VFansss).

Donations fund the development of hell2k's own code only. They are optional, give no rewards or game content in return, and have no connection with the original publisher or developers of the game.

---

## Credits, Third-Party Libraries & Licensing

| What | License |
| :--- | :--- |
| Everything not listed below | [AGPL-3.0-only](LICENSE) |
| PSP-V-JIT: everything in [`src/jit/`](src/jit/) and [`docs/PSP-V-JIT.md`](docs/PSP-V-JIT.md) | [MIT](LICENSE-MIT) |
| Files that say MIT at the top, such as `src/host/hell2k_hle.cpp`, `tools/iso_extract.py` and `tools/rpk_extract.py` | [MIT](LICENSE-MIT) |
| `SAVEDATA.md`, `docs/RPK_FORMAT.md` and `docs/LEARNINGS.md` | [MIT](LICENSE-MIT) |
| Code from other projects | Its own license: see [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md) |

You can reuse the MIT parts on their own, in any project. `hell2k` as a whole, including every program built from it, is under the AGPL.

`hell2k` builds upon and gratefully acknowledges the following open-source projects (see [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md) for full details and licenses):

- **[PSPRecomp](https://github.com/jessicanataliagta/PSPRecomp)** (MIT) — Core MIPS Allegrex static recompiler, ELF loader, runtime dispatch, and analysis tools.
- **[psp-web-recomp](https://github.com/snuri00/psp-web-recomp)** (MIT / LGPL-2.1+) — Runtime patches, fallback MIPS interpreter, WebGL 2/GLES 3 GE renderer, PSP HLE host, and `at3_standalone`.
- **[FFmpeg](https://ffmpeg.org) / [PPSSPP](https://github.com/hrydgard/ppsspp)** (`at3_standalone`, LGPL-2.1-or-later) — Standalone ATRAC3 / ATRAC3+ audio decoding.
- **[SDL3](https://github.com/libsdl-org/SDL)** (zlib) — Cross-platform desktop and Android windowing, audio, OpenGL/GLES context, and gamepad support.
- **[Yakumo](https://github.com/TeamGDB/Yakumo)** (MIT) — Reference for SDL3 desktop/Android integration, direct ISO reading, and media HLE behavior.
- **[PSPRecomp-Research](https://github.com/SaintlySinnerA1/PSPRecomp-Research)** (MIT) — Reference for PSP NID tables, HLE implementations, and `publish_check` hygiene patterns.
- **[wtf-psp-recomp](https://github.com/sp00nznet/wtf-psp-recomp)** (MIT) — Reference for *Work Time Fun* (`ULUS-10172`) disc structure and microgame analysis.

---

## Documentation

- [`BUILDING.md`](BUILDING.md) — Prerequisites, native/web/Android build profiles, local ISO extraction, and AOT recompilation
- [`docs/WEB_PORTAL.md`](docs/WEB_PORTAL.md) ? Web portal UX, architecture, and customization guide
- [`COMPATIBILITY.md`](COMPATIBILITY.md) — Playtest compatibility matrix for all 40 jobs, 10 tools, and core system modes
- [`SAVEDATA.md`](SAVEDATA.md) — Complete `ULUS10172DATA00/BH2000.BIN` and `TBB 151` savegame binary specification
- [`docs/LEARNINGS.md`](docs/LEARNINGS.md) — Living engineering journal of verified addresses, HLE coverage, traps, and architecture decisions
- [`docs/RPK_FORMAT.md`](docs/RPK_FORMAT.md) — Clean-room specification of the `RPK\x1a` archive (`data_en.pkh` / `data_en.pkb`) and `MWo3` overlays
- [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md) — Upstream attributions and component licenses
- [`AGENTS.md`](AGENTS.md) — Legal/hygiene rules, cross-platform toolchain guidelines, and contribution workflow
- [`media/README.md`](media/README.md) — Guide to the original paycheck banner, LED matrix artwork, screenshots, and regenerating `social-preview.png`
