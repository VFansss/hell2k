# `hell2k` — Cross-Platform Port & Static Recompiler for *WTF: Work Time Fun* (PSP)

Open-source (**AGPL-3.0-only**) cross-platform port and static recompiler for **WTF: Work Time Fun** (`ULUS-10172`, v1.01, internal codename `hell2k` / *Baito Hell 2000*).

> **Bring Your Own Legal ISO.** This repository contains **zero** copyrighted game code, disc assets, decryption keys, or generated C++ output. All game-derived files stay strictly local in gitignored `work/` and `build/` folders and are enforced by `py build.py publish-check` in CI.

## Dual Runtime Modes (One Codebase)

1. **Zero-Build Web Mode (`web-zero`):** A **~1.17 MB** WebAssembly + WebGL2 runtime containing **0 bytes of game code**. Drop your legal `WTF: Work Time Fun (USA).iso` into the browser (cached locally in OPFS, read on-demand via `File.slice()`) and play immediately.
2. **Static Recomp AOT Mode (`web-aot` / native):** Compiles your legal `BOOT.BIN` ahead-of-time into C++20 for maximum CPU performance, with automatic interpreter fallback for dynamic overlays (`0x09F19200`) and unseeded internal jump entries.

## Quickstart (Zero WSL2 — Native Windows, macOS, Linux)

```bash
py build.py             # Interactive console menu (open-oca style)
py build.py setup       # Clone PSPRecomp, apply patches, build native tools + Vite
py build.py extract     # Extract your legal ISO into gitignored work/disc/
py build.py build web-zero -j4   # Build 0-byte game-data GitHub Pages bundle
py build.py dev --mode zero --lan # Serve over HTTPS on LAN / Tailscale
py build.py test        # Run publish-check + Python + C++ regression tests
```

See [BUILDING.md](BUILDING.md) for full cross-platform build details and [docs/LEARNINGS.md](docs/LEARNINGS.md) for verified technical facts, addresses, and decisions.

## Credits & Upstream Projects

See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) for full license texts and attributions:
- [`jessicanataliagta/PSPRecomp`](https://github.com/jessicanataliagta/PSPRecomp) (MIT) — Core Allegrex MIPS recompiler, ELF loader, and runtime
- [`snuri00/psp-web-recomp`](https://github.com/snuri00/psp-web-recomp) (MIT + `at3_standalone` LGPL-2.1+) — WebGL2/GLES3 GE renderer, HLE host, and patches `0001..0010`
- [`TeamGDB/Yakumo`](https://github.com/TeamGDB/Yakumo) (MIT / GPL-3.0 `adhoc/`) — SDL3, Android, ISO, and PSMF/AVC media reference
- [`SaintlySinnerA1/PSPRecomp-Research`](https://github.com/SaintlySinnerA1/PSPRecomp-Research) (MIT) — PSP NID tables and HLE research
- [`sp00nznet/wtf-psp-recomp`](https://github.com/sp00nznet/wtf-psp-recomp) (MIT clean-room) — *Work Time Fun* disc notes and microgame research
- **FFmpeg**, **PPSSPP**, **SDL3**, **Emscripten**
