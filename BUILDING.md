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

## Dynamic JIT (`pspjit`) Build & Benchmark Flags
The standalone MIT dynamic JIT library (`src/jit/`, WebAssembly + ARM64 backends) is enabled by default (`-DHELL2K_ENABLE_JIT=ON`):
- **Compile-time toggle:** pass `-DHELL2K_ENABLE_JIT=OFF` to CMake to build strictly without JIT emitters.
- **Web A/B benchmark:** append `?profile&jit=1` vs `?profile&jit=0` to the URL.
- **Native / Headless A/B benchmark:** pass `--jit` or `--no-jit` on the command line.
- **Android A/B benchmark:** toggle **"Dynamic ARM64 JIT (faster non-AOT)"** in the launcher screen.
