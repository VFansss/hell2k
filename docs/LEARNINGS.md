# `hell2k` — Engineering Learnings, Verified Facts & Decisions

> Living journal of verified facts, confirmed addresses, HLE coverage, architectural decisions, and dead ends already investigated.
> **Read this first** before starting any new worktree or session so discoveries are never repeated.
> All factual *Work Time Fun* (`ULUS-10172`) findings here are kept clean-room so they can also be shared upstream with `sp00nznet/wtf-psp-recomp`.

---

## 1. Confirmed Disc & Binary Facts (`ULUS-10172` v1.01)

- **Title:** *WTF: Work Time Fun* (`ULUS10172`, `DISC_VERSION=1.01`, `PSP_SYSTEM_VER=2.71`, internal codename `hell2k` / *Baito Hell 2000*).
- **Main executable (`PSP_GAME/SYSDIR/BOOT.BIN`):**
  - Size: `1,224,764` bytes (`ET_EXEC`, `e_type=2`, unencrypted ELF in UMD/decrypted dump; zeroed in some PSN dumps where `EBOOT.BIN` must be decrypted with `~PSP` mode 9, key tag `0x88CF097F`).
  - Module name: `hell2k`, entry `0x089A3270`, `$gp = 0x08A30DC0`, stub table `0x089F0BBC..0x089F0DC4`.
  - `.text`: `0x08900000`–`0x089F0448` (~984 KB), **0.11% VFPU** (VFPU is negligible).
  - **Program Headers (`phnum = 51`):**
    - `ph[0]`: `PT_LOAD` (`type=1`), `vaddr = 0x08900000`, `filesz = 0x128DD0` (1.21 MB), `memsz = 0x162CC80` (23.25 MB → ends at `0x09F2CC80`).
    - `ph[1..50]`: `PT_NULL` (`type=0`), all mapped to `vaddr = 0x09F19200`, `filesz = 0`, `memsz = 0x3800..0x14000` (50 minigame code overlays, `b00_ol_rel.bin` .. `b*_ol_rel.bin`).
- **Assets:**
  - `PSP_GAME/USRDIR/data_en.pkh` (156 KB, magic `RPK\x1a`) + `data_en.pkb` (57.66 MB): main archive containing packed assets and the 50 overlay binaries.
  - `PSP_GAME/USRDIR/stream/*.pmf`: 37 movies (`PSMF0014`, 293.79 MB).
  - `PSP_GAME/USRDIR/stream/*.sgb`: 2 RIFF audio streams (3.05 MB).
  - `PSP_GAME/USRDIR/gamesharing_en/b*_bootbin.dat`: 5 standalone Job Share PBPs (`b00`, `b02`, `b04`, `b80`, `b81`, `~PSP` mode 10, key tag `0x09000000`).

---

## 2. Confirmed `BOOT.BIN` (`hell2k`) Import Audit (235 / 235 Resolved)

Compared against `psp-web-recomp/profile/host/` (307 registered HLE handlers):

- **Already present in `psp-web-recomp`:** **170 / 235 (72.3%)** — 130 implemented + 40 intentional stubs (30 valid host no-ops + 10 `sceMpeg` packet-drain stubs).
  - Fully covered: `sceAtrac3plus` (9/9), `ModuleMgrForUser` (7/7), `sceDisplay` (5/5), `sceGe_user` (11/11), `sceAudio` (9/9), `SysMemUserForUser` (6/6), `StdioForUser` (3/3), `Kernel_Library` (2/2), `LoadExecForUser` (2/2), `scePower` (2/2), `sceSuspendForUser` (3/3), `sceMpeg` (25/25 drain-mode).
- **Missing from `psp-web-recomp` (65 / 235):**
  1. **Core / IO / Audio / Input / UMD (8):**
     - `ThreadManForUser`: `sceKernelSuspendThread` (`0x9944F31F`), `sceKernelResumeThread` (`0x75156E8F`), `sceKernelGetThreadStackFreeSize` (`0x52089CA1`)
     - `IoFileMgrForUser`: `sceIoRename` (`0x779103A0`)
     - `UtilsForUser`: `sceKernelGetGPI` (`0x37FB5C42`)
     - `sceCtrl`: `sceCtrlGetSamplingCycle` (`0x02BAAD91`)
     - `sceSasCore`: `__sasSetNoise` (`0xB7660A23`)
     - `sceUmdUser`: `sceUmdDeactivate` (`0xE83742BA`)
  2. **`sceRtc` (7 — needed for clock/timer minigames & saves):**
     - `sceRtcGetCurrentClock` (`0x4CFA57B0`), `sceRtcGetTick` (`0x6FF40ACC`), `sceRtcSetTick` (`0x7ED29E40`), `sceRtcGetDayOfWeek` (`0x57726BC1`), `sceRtcTickAddDays` (`0xE51B4B7A`), `sceRtcTickAddMinutes` (`0xE6605BCA`), `sceRtcFormatRFC2822` (`0xC663B3B9`).
  3. **`sceUtility` (7):**
     - Game Sharing dialog (4): `sceUtilityGameSharing{InitStart,Update,GetStatus,ShutdownStart}` (`0xC492F751`, `0x7853182D`, `0x946963F3`, `0xEFC6F80F`).
     - Module load/unload no-ops (3): `sceUtilityLoadNetModule` (`0x1579A159`), `sceUtilityUnloadNetModule` (`0x64D50C56`), `sceUtilityUnloadAvModule` (`0xF7D8D092`).
  4. **`scePsmf` (7 — movie metadata/EP map for 37 `.pmf` files):**
     - `scePsmfSetPsmf` (`0xC22C8327`), `scePsmfVerifyPsmf` (`0x2673646B`), `scePsmfSpecifyStreamWithStreamTypeNumber` (`0x0C120E1D`), `scePsmfGetPresentationStartTime` (`0x76D3AEBA`), `scePsmfGetPresentationEndTime` (`0xBD8AE0D8`), `scePsmfGetEPWithTimestamp` (`0x7C0E7AC3`), `scePsmfCheckEPmap` (`0x971A3A90`).
  5. **Ad-Hoc / WLAN (36 — Game Sharing & wireless only):**
     - `sceNet` (3), `sceNetAdhoc` (13), `sceNetAdhocctl` (11), `sceNetAdhocMatching` (8), `sceWlanDrv` (1).

---

## 3. Known Traps & Dead Ends Already Caught

- **Trap 1 — `ET_EXEC` memory reservation in `psp-web-recomp/profile/host/main.cpp`:**
  - `main.cpp` assumes a relocatable PRX starting at `kDefaultPspUserLoadBase` (`0x08804000`) and calls `kernel->reserve(load_base, image_end - load_base, ...)`.
  - For `hell2k` (`ET_EXEC` at `0x08900000..0x09F2CC80`), reserving from `0x08804000` wastes ~1 MB of free user RAM below `0x08900000` (leaving only ~844 KB above `0x09F2CC80`).
  - **Fix:** Compute `image_start = min(segment_runtime_address)` across `PT_LOAD` segments (`0x08900000` for `hell2k`) and reserve `[image_start, image_end)`.
- **Trap 2 — Native Linux EGL/GLESv2 in `psp-web-recomp/profile/CMakeLists.txt`:**
  - Upstream `profile/CMakeLists.txt` links `EGL` and `GLESv2` unconditionally when `NOT EMSCRIPTEN`, which breaks native Windows builds (`w64devkit`).
  - **Fix:** Make GL/EGL optional on native headless builds (software GE renderer works everywhere for automated C++ tests; SDL3+GL handles desktop/Android GUI in Phase 1+).
- **Trap 3 — Emscripten 7.0.1 executable name on Windows:**
  - Modern `emsdk` (7.0.1) ships `emcc.exe` / `emcmake.exe` (not `.bat`) under `upstream/emscripten/`. Tool discovery in `build.py` checks `emcc.exe`, `emcc.bat`, and `emcc`.
- **Trap 4 — `psp_recomp --auto` unit span argument is bytes, not function count:**
  - Passing `64` produces 15,810 tiny `.cpp` units; passing `0x4000` (16 KiB address span, matching `psp-web-recomp/scripts/generate.sh`) produces ~64 manageable units.

---

## 4. Architecture Decisions Log

- **2026-12-19 — License:** Repository uses **AGPL-3.0-only** (`LICENSE`), while original *Work Time Fun* tools/docs (`tools/iso_extract.py`, clean-room `RPK\x1a` parser, format notes) are kept clean-room MIT so they can be shared upstream with `sp00nznet/wtf-psp-recomp`.
- **2026-12-19 — Zero WSL2:** All orchestration runs in stdlib-only Python 3 (`build.py`) + CMake + Ninja + native GCC/Clang/MSVC / native Emscripten.
- **2026-12-19 — Regression-first PoC on `feature/poc`:** PoC code is developed incrementally on `feature/poc` with unit/regression tests (`tests/`) and `publish_check` enforced at every milestone; only ISO-derived files and build outputs stay in gitignored `work/` and `build/`.

---

## 5. Phase 0 First Boot Verification (2026-12-19)

- **Native Windows (`w64devkit` GCC 16.2 + Ninja, ZERO WSL2):**
  - `hell2k_headless_interp.exe` (Zero-Build Pure Interpreter mode — zero generated game code, 235 dynamic import trampolines + `psprecomp::interpret`) booted `BOOT.BIN` (`hell2k`) on the first try.
  - All 7 PRX modules (`sc_sascore`, `audiocodec`, `libatrac3plus`, `videocodec`, `mpegbase`, `mpeg`, `psmf`) loaded cleanly via HLE; **zero unimplemented HLE warnings**.
  - Ran 300 frames at **60 flips / 60 frames** (locked 60 FPS): total `10.5 ms/frame` including `8.6 ms/frame` software GE → **~1.9 ms/frame pure MIPS interpreter CPU time** on native x86-64.
  - Frame 300 renders real graphics (`5,421` non-black pixels, `17` unique colors, `1,020` sprites/60 frames).
  - Active guest threads confirmed: `user_main`, `sgx-psp-freq-thr`, 4× `sgx-psp-at3-th`, `sgx-psp-pcm-th`.
- **Portability fixes applied to upstream `psp-web-recomp` host for native Windows:**
  - `src/third_party/at3_shim/Common/MemoryUtil.h`: `#ifdef _WIN32` → `_aligned_malloc`/`_aligned_free` instead of `posix_memalign`.
  - `src/host/savedata.cpp`: `path.string().c_str()` for `::stat`, and `localtime_s` on `_WIN32`.
  - `src/host/ge_gl.hpp` + `src/host/ge_gl_stub.cpp`: optional GLES3 so headless native builds & C++ unit tests run without Linux EGL/GLESv2.
  - `src/host/webfs.cpp` + `tools/iso_extract.py`: strip `\r` and emit LF-only `disc.manifest` (Windows CRLF broke `WebFs::find` on every file).
  - `CMakeLists.txt`: `-pthread -fwasm-exceptions -msimd128` as compile flags + `-include algorithm` for Emscripten 7.0.1 libc++.

---

## 6. Phase 0 WebAssembly Benchmark: Zero-Build Pure Interpreter vs Static Recomp AOT (2026-12-19)

Measured natively on Windows with **Emscripten 7.0.1 + Ninja** and **Microsoft Edge (headless Chromium + SwiftShader WebGL2)** served via `py build.py serve` (`COOP`/`COEP` + HTTP Range):

| Metric | `web-interp` (Zero-Build Pure Interpreter) | `web-aot` (Static Recomp AOT) |
|---|---|---|
| `.wasm` size | **1.17 MB** (0 bytes game code — legal to publish on GitHub Pages) | **25.83 MB** (75 generated units — local BYO-ISO only) |
| Build time (`-j4`) | **47 s** | **5m 20s** |
| Edge WebGL2 (`?profile`) | **Running — 54 FPS (SwiftShader), 0.6 ms/frame CPU**, all 7 PRX loaded, 0 errors | Halted at `0x0895086C` (`invalid internal function entry`) |
| Edge single-thread (`?threads=0`) | **Running — 9.3 ms/frame CPU**, GE on main thread, 0 errors | — |

### Key Conclusions
1. **Zero-Build Web Mode (`web-interp`) is a clear GO:** at **0.6 ms/frame CPU** in WASM + **1.17 MB `.wasm`**, *Work Time Fun* runs comfortably at 60 FPS on real hardware GPUs without compiling a single line of game C++.
2. **Playtest findings & Patch `0011` (2026-12-19):**
   - **Dynamic overlays at `0x09F19200` already work out of the box** via the `0010` interpreter: Pendemonium booted and played directly from `data_en.pkb` over HTTP Range!
   - **Baseball Superstar (`0x0894DD4C: 0x6686830C`)** hit unimplemented `vcrs.t` (`opcode 0x19, sub=5`: `(s.y*t.z, s.z*t.x, s.x*t.y)`). Implemented `vcrs.t` + `vdet.p` in `patches/0011` with C++ regression test (`test_vfpu_vcrs_interpreter`).
   - **AOT `0x0895086C` (`invalid internal function entry`)** fixed in `patches/0011` by routing `invalid internal function entry` in `Runtime::unsupported()` to `g_missing_code_handler` (hybrid AOT + interpreter fallback) — **`web-aot` now boots and runs cleanly (54,800 registered AOT entries, 0 errors)!**
   - **WASM `-pthread` speed:** removed `-sALLOW_MEMORY_GROWTH=1` (fixed 256 MB `-sINITIAL_MEMORY=268435456`) and added a self-invalidating 64K-slot direct-mapped decode cache in `interpreter.cpp`.
   - **Remote LAN/Tailscale testing:** browsers require HTTPS for `SharedArrayBuffer` on non-`localhost` IPs; `build.py dev --lan` auto-enables HTTPS via `@vitejs/plugin-basic-ssl`.
   - **Firefox (Gecko) vs Edge (Chromium):** On identical Intel HD hardware, Edge runs smoothly with clean audio while Firefox `OffscreenCanvas` worker compositing throttles to ~24 FPS regardless of resolution; `main.cpp` now auto-defaults Firefox to single-thread WebGL2 (override with `?threads=1`).

---

## 7. Clean-Room `RPK\x1a` & 50 `MWo3` Overlays Confirmed (2026-12-19)

- Full format specification documented in [docs/RPK_FORMAT.md](RPK_FORMAT.md) (MIT clean-room, shareable upstream with `sp00nznet/wtf-psp-recomp`).
- `data_en.pkh` (`RPK\x1a`): 16-byte header + 2,954 × 12-byte entries `(name_off, sector_lba, byte_size)` where `.pkb` byte offset = `sector_lba * 2048`.
- All **50 minigame overlays** (`hlmodule/rel/b*_ol_rel.bin.p`) are standard GZIP streams decompressing to **Metrowerks CodeWarrior `MWo3`** binaries, **50/50 confirmed at fixed load address `0x09F19200`**.
- Verified extractor & unit tests: `tools/rpk_extract.py`, `tests/test_rpk_extract.py`.

---

## 8. Core GE, Video & Diagnostics Fixes (2026-12-20)

- **`GE_CMD_TEXFLUSH` (`0xCB`) missing in `src/host/ge.cpp`:** Upstream `ge.cpp` never handled `0xCB` (`kTexFlush`), so when *Work Time Fun* overwrote a reused main-RAM or VRAM texture buffer (e.g. switching from the menu into a minigame background like Counting People), `prepare_texture()` kept serving the stale/black cached texture. Fixed by bumping `++texture_epoch_; state_dirty_ = true;` on `0xCB` (unchanged textures still short-circuit on `source_hash` with zero WebGL re-upload). Regression test: `test_ge_texflush_invalidates_ram_texture`.
- **GE Lines & Line Strips (`type == 1, 2`):** Implemented screen-space quad line rasterization in `src/host/ge.cpp` (previously unimplemented no-op).
- **VFPU Completeness Audit:** Scanned all `BOOT.BIN` `.text` instructions (`0x08900000`–`0x089F0448`) — **0 remaining unhandled VFPU0/1/4/7 opcodes** after patch `0011` (`vcrs.t` + `vdet.p`).
- **Real `.pmf` MPEG-PS Demuxing + WebCodecs H.264:** Wired `hell2k::demux_psmf_packs()` + `web/webcodecs_video.js` into `src/host/mpeg.cpp` (`sceMpegGetAvcAu` / `sceMpegAvcDecode`) with clean drain fallback when WebCodecs is unavailable.
- **Copyable Diagnostics (`Copy diag` button in `web/index.html`):** One-click clipboard export of URL, browser UA, `crossOriginIsolated`, FPS, `?profile` metrics (`game | GE | GL | draws | readbacks`), and last 80 log lines.

---

## 9. Native Windows SDL3 & Android APK Builds (2026-12-20)

- **Windows Native Desktop (`py build.py build native-sdl3 -j4`):**
  - Builds `build/native-sdl3/hell2k_sdl3.exe` + `SDL3.dll` (SDL3 `3.2.8` via CMake `FetchContent`, MinGW GCC `16.2.0` + Ninja).
  - Verified headless smoke test (`SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy hell2k_sdl3.exe --max-frames 10`): boots `BOOT.BIN`, loads all 7 PRX modules (`sc_sascore`, `audiocodec`, `libatrac3plus`, `videocodec`, `mpegbase`, `mpeg`, `psmf`), renders 10 frames, exits 0.
- **Android APK (`py build.py build android-debug`):**
  - Follows `smashset-forever`'s Gradle 9.8.2 + AGP 9.5.3 + NDK `29.0.14206865` + CMake `4.1.2` + `c++_static` + SDL3 3.2.8 official Java glue (`org.libsdl.app.*`).
  - `CMakeLists.txt` sets `OUTPUT_NAME "main"` on `ANDROID` so `org.libsdl.app.SDLActivity` loads `libSDL3.so` + `libmain.so` automatically.
  - `android/app/build.gradle.kts` reuses `build/native-sdl3/_deps/sdl3-src` when present (`-DFETCHCONTENT_SOURCE_DIR_SDL3=...`) to avoid re-cloning SDL3 locally.
  - Default Android data paths use `SDL_GetAndroidExternalStoragePath()` (`<ext>/disc` and `<ext>/ms0`).
  - Verified clean build of `android/app/build/outputs/apk/debug/app-debug.apk` (**13.35 MB**, zero game data, contains `lib/arm64-v8a/libSDL3.so` + `lib/arm64-v8a/libmain.so`).
  - **Android Debug `-O0` trap & GLES3:** Gradle `assembleDebug` defaulted to `-O0` (~1 FPS in MIPS interpreter) and `ge_gl_stub.cpp` (CPU software rasterizer). Fixed by adding `-O3 -DNDEBUG` to `cFlags`/`cppFlags`, enabling `ge_gl.cpp` + `GLESv3` on `ANDROID`, setting `SDL_GL_SetSwapInterval(0)` (avoiding double VSync + sleep on 90/120 Hz phones), 1× native GLES3 scale, 250 ms audio queue, and 24 ms frame budget.
  - **VRAM-tail texture drop (white backgrounds like Counting People):** `Ge::bind_texture()` called `memory_.raw_pointer(address, texture_bytes(fmt, buf_w, 512))` for POW2 512×512 backgrounds (272 visible rows) placed near the end of 2 MiB VRAM, returning `nullptr` and causing `build_gl_state()` to set `st.texture = false` (white untextured quad). Fixed by clamping `avail_bytes` to the end of VRAM/RAM instead of dropping the texture (`test_ge_vram_tail_texture_not_dropped`).
  - **AOT `"not lowered yet"` fallback (`patches/0011`):** In AOT mode (`hell2k_sdl3_gen`), `psp_recomp` emits `rt.unsupported(0x0894DD4Cu, 0x6686830Cu, "vfpu1 not lowered yet")` for `vcrs.t` in Baseball Superstar (and similar sites). `Runtime::unsupported()` now routes any `"not lowered yet"` site to `g_missing_code_handler` (setting `cpu_.pc = pc` first) so AOT seamlessly falls back to the interpreter instead of halting (`test_aot_not_lowered_fallback_to_interpreter`).

## 10. Confirmed HOME Start Menu Addresses & Single-Slot `System` Shortcut (2026-12-20)

- **GameSingleton (ULUS-10172 v1.01):** static address `0x09DF6760` (returned by `0x08921994`).
- **StartMenu (`m99_md010_1_start.bpk`):** static sub-object at `0x09DF6760 + 0x000D17F4 = 0x09EC7F54` (returned by `0x08921CA8`, updated every frame by `0x089C56D8`).
  - `+0` (`u32`): `result` (`0`=active, `1`..`4`=Job/Tool/Trinket/Title List, `5`=Save, `6`=Erase Data, `7`=Change Profile / `CEditProfile`, `8`=Cancel).
  - `+4` (`u32`): `pending_result` (copied to `+0` once confirm SFX finishes).
  - `+52` (`u8`): `is_open` (`1` while HOME Start Menu is visible).
  - `+56` (`u32`): `model_ptr` (`*(model_ptr + 112)` is the active animation ID: `5` = `m99_mt010_006_start_save_in` when selecting `System`).
  - `+64` (`u8`): `in_system_submenu`; `+65` (`u8`): `in_autosave_submenu`.
- **Single-slot UX (`WtfHooks::step_system_menu_shortcut`):** Because `hell2k` uses automatic single-slot saves (with Debug Mode isolated in `ms0_debug/`), selecting `System` in the HOME Start Menu replaces the unused `Save / Erase Data / Auto Save` rows in the live `m99_tx010_001_start` texture (FNV-1a head hash `0x85F180594DF5F514ull`) with live `RES 1X..4X`, `SKIP INTRO: ON/OFF`, `Change Profile`, and (Desktop only) `FULLSCREEN: ON/OFF`.

---

## 11. Performance Architecture & Future Publishable-Build JIT Roadmap (2026-12-20)

### Completed (Live in `feature/poc`)
- **Tier 1 — Fast Basic-Block MIPS Interpreter (`patches/0012-interpreter-basic-block-cache-and-fast-ram-dispatch.patch`):**
  - 16K direct-mapped pre-decoded `BasicBlock` cache (up to 64 inline `FastOp`s per block, O(1) overlay-tag validation for `>= 0x09F00000`), direct Main-RAM pointer fast-path for loads/stores, cached `target_is_registered`/`fallthrough_is_registered` flags, self-loop fast chaining (`goto RUN_BB`), and inlined hot ALU/bit/mul/scalar-FPU ops (`Lw`/`Sw`/`Addiu`/`Lwc1`/`Swc1`/`AddS`/`MulS`/`Seb`/`Seh`/`Ext`/`Ins`/`Mult`/`Mflo`/`FpuCompare`, etc.).
  - Measured on 300 frames of `BOOT.BIN`: **5.75× faster** on heavy CPU boot/decompression (`92.2 ms → 16.0 ms/frame`) and **2.2× faster** in steady-state (`5.9 ms → 2.7 ms/frame`).
  - Enabled `-O3 -msimd128` on `psprecomp_core` under Emscripten and tuned AudioWorklet pacing (120 ms target, soft fade on underrun).
- **100% Local AOT Static Recompilation (`BOOT.BIN` + all 50 overlays):**
  - `tools/recomp_overlays.py` (invoked by `py build.py recomp`) extracts all 50 CodeWarrior `MWo3` overlays (`64-byte header + pre-linked code + bss`, zero relocations, all mapped at `0x09F19200`) and generates 16 KB-span AOT units (`91,849` entry points across 50 overlays) + `overlay_table.cpp` with O(1) entry bitsets.
  - `src/host/overlay_dispatch.cpp` resolves the active overlay via its 256-byte FNV-1a hash and dispatches directly to native AOT units, logging any miss once and falling back to the basic-block interpreter.
  - Works automatically on Desktop (`hell2k.exe`), Android (`arm64-v8a`), and `web-aot` for **local BYO-ISO builds only** (never committed or published).

### Future Performance Options for Public Zero-Game-Code Releases (100% Legal)
Because public GitHub Releases and GitHub Pages builds must stay `HELL2K_PURE_INTERPRETER=ON` (0 bytes of game code), two future JIT tiers can bring public builds close to AOT speed while remaining 100% legal (translating the user's ISO on-device at runtime, just like PPSSPP/Dolphin):

- **Tier 2 — Native Mini-JIT (`x86_64` + `ARM64`) for Public Desktop & Android Releases:**
  - *Expected speedup:* **5×–10×** over the basic-block interpreter (near-AOT 60 FPS on public Android APKs and public Desktop executables).
  - *Scope:* Emit native `x86_64` / `ARM64` code in RWX/W^X executable memory for the ~35 hottest MIPS ALU/mem/FPU/branch opcodes inside basic blocks, with automatic fallback to `interpreter.cpp` for VFPU/syscalls/rare ops (zero regression risk).
  - *Estimated effort:* 2–4 days (including `W^X` / `mprotect` + ARM64 I-cache invalidation).
- **Tier 3 — Dynamic WebAssembly JIT (`MIPS → .wasm`) for Public GitHub Pages (`web-zero`) *(Highest-leverage generic improvement for the entire PSPRecomp ecosystem)*:**
  - *Expected speedup:* **4×–8×** over the WASM interpreter (near-AOT 60 FPS on Edge, Firefox, and mobile Chrome with **0 bytes of game code** published).
  - *Cross-project value:* 100% generic (`psprecomp_core`, zero WTF-specific code) — works out-of-the-box for WTF, *Smart Bomb*, *God of War*, *Coded Arms*, *MHFU*, and any future `PSPRecomp` title.
  - *Deterministic architecture (~600–900 LOC C++):*
    - Single portable target (WASM bytecode — no `x86_64`/`ARM64` split, no `W^X`/`mprotect`/`MAP_JIT`/I-cache flush).
    - Promote hot MIPS basic blocks (e.g., >64–128 executions) into small `.wasm` modules importing Emscripten's shared linear `WebAssembly.Memory` (direct native-speed access to `ctx.gpr`, `ctx.fpr`, and PSP RAM).
    - Compile asynchronously via `WebAssembly.compile(bytes)` while the basic-block interpreter keeps running (zero stutter), and fall back to the interpreter automatically on any `WebAssembly.validate()` failure or unhandled opcode (VFPU/syscall/import).
    - Start with the ~30–35 hottest MIPS integer/memory/scalar-FPU opcodes (>90% of CPU time), verified bit-for-bit against the reference interpreter in automated Node.js tests (`py build.py test`).
  - *Estimated effort:* 1–2 weeks (best tackled on a dedicated feature branch).


---

## 11. Unified Ephemeral Relay Server & Cross-Platform Memory Card Sync (`feature/save-cloud`, 2026-12-20)

- **The relay moved out of this repository (2026-12-25):** `server/` is gone. All clients use the shared [`relay-save-now`](https://github.com/VFansss/relay-save-now) at `https://relay-save-now.sss-net.workers.dev/v1/games/hell2k`. Its `openapi.yaml` and `docs/websocket-v1.md` are the network contract. The rest of this section describes the old server where it says `server/` or `hell2k-server`.
  - The base URL already holds `/v1/games/hell2k`; clients only append `/health`, `/rooms` and `/rooms/<code>`. It is written in three places: `web/scripts/memory_card.js`, `src/platform/memory_card_sync.hpp`, `MemoryCardEngine.java`. `tests/test_relay_url.py` keeps them equal.
  - **Limits for hell2k** (`config/relay.json` there): 64 KiB per message (was 160), 1 MiB per session (was 2 MiB), 5 MiB per sender IP per day. A chunk of 44000 characters makes a frame of about 59 KB, so do not raise the chunk size. A raw save (Windows never uses gzip) costs about 450 KiB, so one session holds two raw transfers; a third closes it with `limit`. Gzip transfers between web and Android are smaller.
  - **Versions do not mix:** up to 1.4.0 the clients use `hell2k-server.sss-net.workers.dev`, so they cannot meet a newer client. Keep that Worker deployed while old versions are in use. Existing pairings stay valid: the keys live on the devices.
  - The old server also held unused `adhoc` rooms, public lobbies and a mock `/api/*`. They are not in the shared relay; the last copy is `server/` at commit `dca051c`.
  - **Verified on the live relay (2026-12-25)** with synthetic saves, SHA-256 compared: pairing, a transfer each way and reconnection after a restart, for web/Windows, web/Android and Android/Windows. The real client code ran under test drivers (web in Bun, Android on a desktop JVM), so the browser and phone UI were not covered.

- **Architecture Decision — Zero-Storage Ephemeral Relay (`server/`):**
  - Instead of storing `BH2000.BIN` blobs on a central server (avoiding both file-hosting abuse and storing game string pools from `TBB 151`), `hell2k-server` is a stateless WebSocket room broker modeled after `open-oca/server` + `Liquid-co/OpenSave`:
    - Pure TypeScript core (`server/src/core/`), Bun adapter (`server/src/bun/` with `bun:sqlite`), and Cloudflare Workers adapter (`server/src/cloudflare/worker.ts` with SQLite-backed `HubObject` + `RoomObject` WebSocket Hibernation + native edge `LIMITER` 60 req/60s).
    - **Typed room kinds (`RoomKind`):**
      - `memory-card`: max 2 peers, 160 KB/msg cap, 1 MB total session byte cap, max 4 join attempts (brute-force kill), 2 min idle / 5 min max TTL, strictly private (rejects public lobby `list` frames). Supports both 6-char Crockford Base32 pairing codes and atomic symmetric rendezvous (`P<32-hex pairId>`) for already-paired devices.
      - `adhoc`: prepared for PSP Ad-Hoc multiplayer (`sceNetAdhocctl` / `sceNetAdhocMatching` / `sceNetAdhoc` `Ptp`+`GameMode`), 2–4 peers, public `/lobbies` listing, and WebRTC signaling passthrough (`sig`/`direct`/`path`).
    - **Live & Rolling Monitor (`/monitor`, `/monitor/api/{live,summary,events}`):** token-gated (`MONITOR_TOKEN`, 404 when unset, 401 at edge before waking `HubObject`), zero PII/payloads, live breakdown (`memory-card` vs `adhoc`), hourly/7d/30d rolling summaries, daily Cloudflare Free Tier quota meter (100k req/day, soft cap 80k).
    - **Preserved mock API:** `/api/health`, `/api/daily`, `/api/leaderboard/:game`, `/api/rooms` kept intact.
  - **Deployed Cloudflare Worker:** `https://hell2k-server.sss-net.workers.dev` (51.91 KiB / 14.83 KiB gzip, 3 ms startup).
- **Web Memory Card Client (`web/scripts/savedata_parser.js`, `web/scripts/memory_card.js`, `web/index.html`, `web/scripts/iso_bridge.js`):**
  - Clean-room MIT `BH2000.BIN` JS parser extracts player name, file/in-game date, money, jobs unlocked, tools unlocked, trinkets owned (unique & total), titles, play time, and SHA-256 hash.
  - Zero-dependency WebCrypto E2EE: ECDH P-256 + HKDF-SHA256 + 4-digit SAS visual verification + AES-256-GCM + native `CompressionStream('gzip')` (auto-negotiates raw chunked mode via `supportsGzip` when talking to Windows C++), paired auto-reconnect via HMAC-derived `pairId`, live `GET /health` badge that disables Worker sync actions when offline, automatic `.bak` safety backup before overwriting, and awaited `FS.syncfs(false)` flush to IndexedDB.
  - Accessible from the toolbar, from the mobile ISO picker before loading an ISO, and in-game via `System -> SAVE SYNC`.
- **In-Game `System -> SAVE SYNC` (`src/profiles/wtf/wtf_hooks.cpp`):**
  - Row 3 (`anim == 9`, previously blanked Auto Save) is now stamped as `SAVE SYNC` in the 4bpp Start Menu texture; pressing Cross triggers `consume_save_sync_requested()` across Web (`EM_ASM`), Windows SDL3 (`MemoryCardOverlay`), and Android (`GameActivity` JNI -> `MemoryCardActivity`).
- **Windows Desktop Native Client (`src/platform/memory_card_sync.cpp`, `src/platform/memory_card_ui.cpp`):**
  - Zero external libraries: uses Windows CNG `BCrypt` (ECDH P-256 with `BCRYPT_KDF_RAW_SECRET` byte-reversal to big-endian + AES-256-GCM + CSPRNG), portable C++20 SHA-256/HKDF-SHA256, and `WinHTTP` HTTPS + native WebSocket (`WinHttpWebSocketCompleteUpgrade`).
  - Renders a 480×272 RGBA8888 retro PSP-style overlay via `GeGl::set_top_banner` (also toggleable with `F2`) with live `/health` status, offline gating, side-by-side Local/Remote save cards, 6-char code entry, 4-digit SAS verification, paired reconnect, and `.bak` restore.
- **Android Native Client (`android/app/src/main/java/org/hell2k/app/`):**
  - Pure Android SDK (`SaveSummary.java`, `WssClient.java` RFC 6455 over `SSLSocket`, `MemoryCardEngine.java` using `ECDH secp256r1` + `HKDF-SHA256` + `AES/GCM/NoPadding` + `GZIP`, `MemoryCardView.java`, `MemoryCardActivity.java`).
  - Launchable immediately from `LauncherActivity` ("Memory Card Sync (E2EE)") OR in-game via `System -> SAVE SYNC` -> `GameActivity.nativeConsumeSaveSyncRequested()`.
- **Confirmed Cross-Platform Sync Fixes & Traps (2026-12-20):**
  - **Android `WssClient` 32-bit shift overflow (`message is too large: 525755536760361 > 33554432`):** When sending a raw Base64 chunk (`> 65535` bytes) to Windows (`supportsGzip: false`), `WssClient.sendFrame` shifted a 32-bit `int len` right by `56..32` bits (`len >>> (i * 8)`). In Java, `int` shifts wrap mod 32, duplicating the low 32 bits into the high 32 bits of the 64-bit WebSocket payload length (`0x0001DE280001DE28`!). Fixed by widening `long len64 = len & 0xFFFFFFFFL;` AND lowering chunk size to `44000` Base64 chars across Web, Desktop, and Android (so encrypted frames stay ~59 KB < 65,535 B 16-bit WS length and well under the 160 KB server frame cap). Also bumped `server/config.json` `memory_card.session_max_kb` to `2048` so multiple round-trip transfers comfortably fit in one session.
  - **`BH2000.BIN` `main_db.money` is stored in cents:** `147` represents `$1.47` and `14` represents `$0.14` (matches in-game display where jobs pay e.g. `$0.01`–`$0.50` per task). All three clients (`web/scripts/memory_card.js`, `memory_card_sync.cpp`, `SaveSummary.java`, `LauncherActivity.java`) now format money with 2 decimal places (`$X.XX`).
  - **Android in-game `Close` crash:** Starting an opaque `MemoryCardActivity` on top of `GameActivity` (`SDLActivity`) caused Android to tear down `SDLSurface` (`onNativeSurfaceDestroyed`), invalidating the EGL context while `GeGl` still held live GL objects. Fixed by rendering a reusable `MemoryCardView` directly inside `GameActivity.mLayout` while pausing emulation cleanly via JNI `nativeSetPaused(true/false)` (and routing key events via `getWindow().superDispatchKeyEvent` with `mSurface.setFocusable(false)` so gamepad navigation works cleanly without touching the EGL surface).
  - **Android AOT speed trap in fresh worktrees:** A fresh git worktree does not contain gitignored `work/generated/hell2k/`, so building Android without `-Phell2k.aot=true` (or missing `work/generated/`) falls back to `no_generated.cpp` (Pure MIPS Interpreter, very slow on phone). Always ensure `work/generated/hell2k/` is generated (or copied from the main workspace) and build Android with AOT enabled (`py build.py build android --abis arm64-v8a --aot` / `-Phell2k.aot=true`).
  - **Android `NetworkOnMainThreadException` on Back/Cancel & Windows `(Non risponde)` on Disconnect:** Calling `WssClient.close()` synchronously from Android UI handlers wrote a WebSocket CLOSE frame on the main thread (crashing Android), while Windows `stop_ws()` called blocking `WinHttpWebSocketClose` + `ws_thread.join()` on the SDL main thread (freezing the window). Fixed by making `WssClient.close()` fully asynchronous on a daemon thread + `AtomicLong sessionGen` in `MemoryCardEngine`, and refactoring Windows `MemoryCardController` to `std::shared_ptr<Impl>` + `WsHandleBox` with detached handle-close & generation tokens (0 ms main-thread disconnect).
  - **In-game synced save reload (avoiding stale RAM & autosave clobber):** *Work Time Fun* loads `BH2000.BIN` once at boot into live guest RAM TBB tables and may auto-save that RAM copy back over `BH2000.BIN`. Receiving a save or restoring a backup while in-game now automatically triggers an instant soft-reboot of `Runtime`+`Kernel` on Close (preserving SDL window/GL context on Windows & Android via `nativeRequestReload()`, or `window.location.reload()` on Web), and `savedata.cpp` supplies fallback `PARAM.SFO` metadata so standalone synced `BH2000.BIN` files load cleanly on fresh devices.
  - **`hazure_db` trinket ownership uses `getyear0/1/2`, not `number`:** Confirmed in `BOOT.BIN` (`m09_hazurelist` references `getyear%d`, `f_ow_lock%d`, `readflag0`, never `"number"`): each trinket has up to 3 owned slots (`getyear0`, `getyear1`, `getyear2` != 0) while `number` stays `0`. Updated all four parsers (`memory_card_sync.cpp`, `savedata_parser.js`, `SaveSummary.java`, `savedata_inspect.py`) and `SAVEDATA.md`.

---

## 12. Decoupled Dynamic MIPS JIT Engine (`src/jit/`, `feature/jit-engine`, 2026-12-21)

- **Architecture & Reuse Boundary:**
  - The MIT static library `pspvjit` links to `psprecomp_core`. Its CPU backends can be reused with compatible PSPRecomp hosts. The current overlay fingerprint still samples the Work Time Fun overlay window, so other overlay layouts require explicit integration and verification.
  - The public name is **PSP-V-JIT** (`psp-v-jit`). The independent calendar version lives in `src/jit/VERSION.txt` and is exposed by `pspvjit::version()`. On Windows, a bare `VERSION` in the JIT include directory shadows libc++'s `<version>`; the date file uses `.txt`. See [PSP-V-JIT](PSP-V-JIT.md) for test evidence and integration pitfalls.
  - **Shared IR & Dispatcher (`jit_block.{hpp,cpp}`, `jit_engine.{hpp,cpp}`):**
    - 16K direct-mapped hot-block cache (`hot_threshold = 256`, see below), O(1) overlay-tag validation (`0x09F19200` fingerprint), 36+ hot MIPS Allegrex ALU/bit/mul/load/store/scalar-FPU ops, conditional/unconditional/indirect branches, bounded 256-trip self-loop chaining, and clean truncation before unsupported VFPU/syscall ops.
    - **Learning: the first cache settings were too low and had to be raised** (`31729ae`, 2026-12-21). `hot_threshold` started at 64, briefly 32, and went to **256**; the compiled-block limit went from 4,096 to **16,384**. The 4,096 blocks filled up during boot and menus, leaving no room for gameplay code. A higher threshold spends that room on code that is really hot. The two values changed in the same commit as block chaining, so their separate effect on speed was not measured. `JitConfig` kept the old numbers until 2026-12-23 (`99fd9d1`); it is now the only place that defines them. Do not lower either value without testing boot, menus, and a minigame.
    - Compile-time flag `-DHELL2K_ENABLE_JIT=ON/OFF` + runtime A/B toggles: `?jit=0` / `?jit=1` (Web), `--no-jit` / `--jit` (Desktop/Headless), and Launcher checkbox `"Dynamic ARM64 JIT (faster non-AOT)"` (Android).
- **WebAssembly Dynamic JIT Backend (`src/jit/jit_wasm.{hpp,cpp}`):**
  - Emits valid MVP WebAssembly modules (`run(ctx: i32, ram: i32) -> i32`) importing Emscripten's linear `WebAssembly.Memory` (automatically matching `shared` `SharedArrayBuffer` flags when built with `-pthread`).
  - Inserts compiled `instance.exports.run` directly into Emscripten's `wasmTable` (`-sALLOW_TABLE_GROWTH=1`, `-sEXPORTED_RUNTIME_METHODS=wasmMemory,wasmTable`) so C++ dispatches hot blocks via a single `call_indirect` (`JitBlockFn`) with zero JS crossing.
  - Main-RAM fast-path (`(addr - 0x08000000) < 0x02000000`) with exact slow-memory bailout (`ctx->pc = op.pc; return 0;`) for VRAM/Scratchpad accesses.
  - Verified bit-exact in `tests/test_jit_wasm.py` via `WebAssembly.validate()` + real V8 execution (`loop_sum`, RAM `sw`/`lw`, FPU `mul.s`/`add.s`/`c.lt.s` + `FCR31`, `jr $ra`, and VRAM bailout).
- **ARM64 (AArch64) Dynamic JIT Backend (`src/jit/jit_arm64.{hpp,cpp}`):**
  - Emits AArch64 leaf functions (`X0 = ctx`, `X1 = ram`, `W2..W6` scratch, `S0..S1` FPU, zero stack frame) into a 16 MiB `Arm64Arena` (`mmap` RWX with `W^X` `mprotect` fallback on SELinux/Android and `MAP_JIT` + `pthread_jit_write_protect_np` on Apple Silicon, always flushing I-cache via `__builtin___clear_cache`).
  - Explicitly targets ARM64 + WebAssembly (skipping x86_64).
- **Audio HLE Root-Cause Fix — 224-Sample/Frame Silence Holes (`src/host/devices.cpp`, 2026-12-21):**
  - **Symptom:** Pendemonium title music (`b04_ms000_title`), Restaurant Bill Splitter menu, Job List selector, and other SGX 256-sample (`5.80 ms`) audio tracks played at ~69.5% speed with a 60 Hz buzz/crackle across Desktop, Android, and Web — even when video was locked at 60 FPS!
  - **Root cause (confirmed via waveform analysis of `b04_check.wav` + microsecond `audio_output` trace):** `Kernel::audio_output()` computed `start = std::max(now_sample, channel.next_sample)`. Whenever main-thread / GE work exceeded `5.8 ms` of real host wall time inside a frame, `Kernel::now_us()` advanced to `frame_start + 16,682 us` (`+735` samples) *before* `drain_audio()` had even drained the frame (`mix_read_` was still at `frame_start`). When `sgx-psp-pcm-th` then woke up with `channel.next_sample = frame_start + 512`, `std::max(now_sample, channel.next_sample)` jumped from `512` to `735`, abandoning **224 samples (`5.08 ms`) of exact `0x0000` silence** every single frame (`512 / 736 = 69.5%` speed)!
  - **Fix:** For active streams (`channel.next_sample + 4096 >= floor_sample`, where `floor_sample = mix_read_`), anchor `start = std::max(floor_sample, channel.next_sample)` instead of `now_sample`. Verified on `b04_check.wav`: 92 silence gaps dropped to **0** (1041/1041 continuous audio chunks, 100% exact speed). Also implemented `sceAudioChangeChannelConfig` (was a `return_zero` stub) and added an audio-thread grace slice in `Kernel::frame()`.
- **Confirmed Real-Hardware Verification (2026-12-21):**
  - **Android `arm64-v8a` Public APK (10.7 MB, 0 bytes of game code, Dynamic ARM64 JIT):** verified on OnePlus Nord 2 at **60 FPS** (`60 FPS • JIT 13499b` in Pendemonium) with crystal-clear, zero-crackle full-speed audio!
  - **Chrome Mobile (Android, WebAssembly JIT):** verified smooth playability and clean audio across menus, emails, and Pendemonium.
  - **Firefox Mobile (Android, WebAssembly JIT):** clean full-speed audio (frame rate still constrained by Firefox's single-thread WebGL/OffscreenCanvas limitations).

---

## 13. Reusable Web Portal

- `web/index.html` doubles as the Emscripten shell. Its classic `scripts/portal.js` must run before Emscripten's generated script so the runtime receives the global `Module` configuration.
- `config/web-portal.json` selects project identity, theme, notices, native downloads, and Memory Card Sync. The sync switch controls the web UI and its entry points while preserving status and ZIP import/export.
- CMake and Vite share `web/assets.json`. The service worker stays at the published root to control the whole site. The zero-preload interpreter's CMake install component stages only the manifest assets, the selected theme, and the HTML/JS/WASM runtime.
- The compact portal places Memory Card first because phones can serve as the user's save-sync hub. The portal moves the DOM to keep reading and keyboard order aligned, then presents browser play, native downloads when enabled, and any applicable compatibility notice before the player.
- The WTF skin uses neutral graphite for the terminal, a paper ticket for ISO selection, green phosphor for ready and running states, and amber while the player is waiting or reading the ISO. The display follows the existing runtime controls and does not imply the disc was validated before Play.
- Preloaded browser builds used to start the guest directly from Emscripten's main function. Both preloaded and player-supplied game data now wait for the same Play control. The ready screen only offers to clear an ISO when its data came from the browser cache.
- **Skip intro on the web did nothing visible up to 1.4.0:** the page only counted browser frames and pressed Cross near the end; the fast-forward existed only in the SDL app. `skip_intro_frames()` in `src/host/main.cpp` now runs guest frames without waiting.
  - **Drawing is about 90% of an intro frame** (software renderer: 27 of 30 ms), so running faster is not enough: `Ge::set_drawing(false)` skips 14 frames of 16. The lists still run, so vertex addresses and texture flushes stay right.
  - Frames that wait for the disc (`Kernel::disc_loading()`) do not count, or Cross would be pressed too early. Never leave out slow frames as well: on a slow device the skip would not end.
  - Do not call `WtfHooks::set_config()` while the game runs: it starts the skip again and presses Cross in the game. Use `set_skip_intro()`.
  - Headless Chromium without a GPU: 261 guest frames in 42 s before, the title screen (frame 1020) after about 20 s now.

## 14. Android Portal

- The launcher, settings screen, and Memory Card share the web portal's graphite and olive palette. The Memory Card remains available before importing game data, and the launcher waits for Play after the first import. A fresh Android launch with an already imported ISO goes directly to the game. Returning from the in-game menu opens the launcher without restarting the game.
- Android and browser settings use Play and Runtime groups. Show FPS belongs to Runtime on both platforms. Existing preference keys remain stable.
- A phone screenshot at 120% scaling showed that the inherited Android Switch styling could render nearly invisible controls. Settings give the label its own wrapping column and use explicit switch drawables with fixed dp dimensions, independent of font scaling.
- Save synchronization is blocked in debug mode in the launcher, browser portal, desktop F2 overlay, and the in-game System menu. A browser session that applied debug patches must be reloaded before it can sync, since changing the preference does not undo the guest patches.
- Every shared touch-control profile keeps Circle enabled in LITE mode so players can leave a minigame's HOW TO screen after opening it with Cross. The web portal and Android APK use the same control map.

## 15. Unsupported Menu Actions

- In ULUS-10172 v1.01, the controller vtable slot at `0x08A091E0` calls the new-press query at `0x08950114`. Hell Cantina queries Cross from return PCs `0x089AFC7C` and `0x089AFF38` to confirm one of its three choices. Its separate welcome dismissal uses `0x089AF504`. Tool List confirms from `0x089D1138`, with Ramen Timer at grid slot `2` in `0x08A0216C`. The host overrides the virtual query only for the blocked confirmations, before the guest starts any transition. The boot-time slot and instruction checks scope the hook to the verified guest layout.
- Chicken Sorting is overlay `b11`. Its live-chick-to-Heaven error uses `b11_tx104_001_syouten_ng.gim` and `b11_se006_miss`. The face is a swizzled 96×272 indexed-8 image with a RGBA4444 palette. The sound bank's sequence 7 uses note `0x52`, mapped to mono PSP ADPCM wave 19 with root note `0x5A`. The blocker reads these resources from the player's RPK at runtime and uses the existing host banner and audio mixer. The menu hook and toast still work if either resource is unavailable.

## 16. Public Build and Release Workflows

- GitHub branch filters apply to branch pushes, so the release workflow checks tag ancestry explicitly. A version-tag push can publish only when the tagged commit is reachable from `master` and the tag matches `VERSION`.
- **Android signing:** the workflow used to publish `assembleDebug`, whose key changes on every CI machine and whose ID ends in `.debug`, so players could never have updated. It now builds `assembleRelease` with the key from repository secrets, and a tag without them fails. No public APK had been released before the change.
- **Generated APK assets:** Android Gradle Plugin 9 rejects providers in `assets.srcDir()` ("You cannot add Provider instances to the Android SourceSet API"). Use `variant.sources.assets?.addGeneratedSourceDirectory(...)`.
- **Android backup:** the extracted disc in `files/disc` exceeded the 25 MB backup limit, above which Android backs up nothing, saves included. The rules in `res/xml/` exclude the disc and the debug saves.
- Manual runs on feature branches exercise Pages packaging and Windows and Android release builds without deploying or publishing them. Pushes to `master` deploy the zero-preload Pages bundle without a release tag.

## 17. `build.py` by Category and the Pipeline that Uses It (2026-12-23)

- **Names in older sections changed.** `web-zero` is now `build web`, `web-interp` is `web-private`, `web-aot` is gone, `win-x64` is `windows`, `win-x64-headless` is `headless`, `setup`, `extract` and `recomp` are gone: builds do that work when needed. Typing an old command prints the new one.
- **Private and public builds used to share a path.** `build win-x64` silently linked the recompiled game code when `work/generated/` existed, into the same `build/win-x64/hell2k.exe` that a public build uses; the APK had the same problem. Private builds now have their own names and live in `private/`. What is on the disk never changes what a command builds.
- **Recognising recompiled game code in a finished program:** `src/host/no_generated.cpp` puts the text `HELL2K-NO-GAME-CODE` in the program, and it is linked only when no generated code is. `publish_check` refuses `hell2k.exe`, `libmain.so` and `index.wasm` without it. The rule fails safe: a forgotten marker blocks a legal build and cannot let a private one through.
- **The Windows ZIP made by CI would not have started for players.** GitHub's MinGW links `libstdc++-6.dll`, `libgcc_s_seh-1.dll` and `libwinpthread-1.dll` dynamically, and the ZIP did not contain them. w64devkit links them statically, so the local build worked. The program now links with `-static`, and `build windows`, which always makes the ZIP too, fails when an imported DLL is neither in the package nor in Windows. No release had been published.
- **The web legal check looked at the wrong place:** it inspected the repository, not the bundle. `check legal <path>` now opens folders, ZIPs and APKs. Android's own ELF libraries are accepted; MIPS ones, which can only come from the PSP, are not.
- **Server tests never ran in CI:** `build.py test` skipped them silently when Bun was missing. A missing tool is now an error.
- **The WebAssembly JIT test** could run an old `hell2k_tests`. It now runs only from `check cpp`, which has just built it.
- **Pages** publishes the artifact that CI tested instead of compiling the site again. Twice `deploy-pages` failed with "No artifacts named github-pages" one second after the upload: GitHub lists a new artifact late. The workflow now waits until it is listed.
- **PSPRecomp is a submodule** in `src/third_party/PSPRecomp`, replacing the clone in `work/framework/`. Git records the exact commit; builds apply `patches/` inside it without committing. `.gitmodules` sets `ignore = dirty`, so Git does not report the patches as changes, and does not report hand-made edits either: save those as a patch. When the pinned commit or a patch changes, the next build stashes what is there and starts clean. To take a newer PSPRecomp, check out the new commit in the submodule and `git add` it.
- **Finished files left `build/`.** `build X` puts its result in `dist/X/`, or in `private/X/` when it contains the game, and empties that folder first. CMake presets have the names of the commands. Package names carry version, system and processor: `hell2k-1.2.0-windows-x64.zip`. The private site has its own copy of the disc instead of a link into `work/`, which broke when `work/` was deleted.
- **Decision: private builds are the public ones plus the game.** Until 1.1.1 they also contained the game's code translated by PSPRecomp, which took about an hour to compile. That was for speed, before PSP-V-JIT. Public builds now reach 60 FPS on Windows with the interpreter alone and on a OnePlus Nord 2 with the JIT (section 12), so the owner tests the same engine that players get. Not every minigame has been measured: `build windows-private-recompiled` keeps the old way, on Windows only. PSPRecomp's runtime is still in every build; only its translator is out of the normal path. The Gradle property `hell2k.aot` is gone, so the older notes that ask for it on Android no longer apply.

## 18. Saves in Android's File Picker (2026-12-24)

- `SaveDocumentsProvider` shows only `ms0` to the system file picker, with no extra permission. The game files stay private. Its authority uses the application ID, because the debug app is installed next to the public one.
- **Paths come from other apps.** `SavePaths` follows `..` and links, then refuses everything outside `ms0`. It uses no Android classes, so `tests/test_android_saves.py` runs it on a plain JDK.
- **Copying over an existing save does not replace it.** Android creates a second file, `BH2000 (1).BIN`, which the game ignores: delete or rename the old one first. The game also keeps its save in RAM, so a file changed while it runs can be overwritten (accepted by the owner).

## 19. Browser Storage Shared with Other Sites (2026-12-25)

- **The origin is `vfansss.github.io`, not `/hell2k`.** Every Pages site of the owner shares IndexedDB, OPFS, `localStorage` and the quota. Clearing the site's data deletes everything for all of them.
- **Names:** saves moved from `/game/ms0/PSP/SAVEDATA` to `/hell2k/ms0/PSP/SAVEDATA` (IDBFS names its database after the mount path) and settings from `pspweb-ui` to `hell2k-settings`. There is no migration, by the owner's decision: a ZIP exported before 1.4.0 can be imported. `tests/test_web_storage.py` enforces the prefix.
- **`navigator.storage.persist()` is all or nothing for the origin.** The cached ISO cannot be left out, so "Remember this ISO" is off by default and shows the size: only players who ask for it give up the space. It is asked on Play, not on the first save, because Firefox shows a prompt that would cover the game.
