<p align="center">
  <img src="media/banner.svg" alt="hell2k — an Odd Jobs Payroll check for WTF: Work Time Fun" width="100%" />
</p>

<h1 align="center">hell2k</h1>

<p align="center">
  <a href="https://vfansss.github.io/hell2k/"><img src="https://img.shields.io/badge/%E2%96%B6%20Play-in%20your%20browser-21625C?style=for-the-badge" alt="Play in your browser" /></a>
  <a href="BUILDING.md"><img src="https://img.shields.io/badge/Build-from%20source-FFC15A?style=for-the-badge" alt="Build from source" /></a>
</p>

<p align="center">
  <a href="https://github.com/VFansss/hell2k/actions/workflows/ci.yml"><img src="https://github.com/VFansss/hell2k/actions/workflows/ci.yml/badge.svg" alt="CI" /></a>
  <a href="https://github.com/VFansss/hell2k/actions/workflows/deploy-web.yml"><img src="https://github.com/VFansss/hell2k/actions/workflows/deploy-web.yml/badge.svg" alt="Web deployment" /></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-AGPL--3.0--only-21625C" alt="AGPL-3.0-only" /></a>
  <img src="https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&amp;logoColor=white" alt="C++20" />
  <img src="https://img.shields.io/badge/WebAssembly-WebGL%202-654FF0?logo=webassembly&amp;logoColor=white" alt="WebAssembly and WebGL 2" />
</p>

**hell2k** is an independent, open-source preservation project for the PSP game **WTF: Work Time Fun**. It aims to keep the original collection of odd jobs and minigames playable on modern systems, using a portable runtime and a static recompilation toolchain. The supported disc target is the **North American release (ULUS-10172, v1.01)**.

> [!IMPORTANT]
> Bring your own legally obtained ISO of the supported release. The repository and public web build ship the runtime and tools only. Game binaries, assets, and generated C++ stay in local, gitignored directories.

## Play in your browser

The [GitHub Pages player](https://vfansss.github.io/hell2k/) requires a successful [web deployment](https://github.com/VFansss/hell2k/actions/workflows/deploy-web.yml). If the page is unavailable, you can run the web build locally using the commands below.

1. Open the player in a browser with WebAssembly and WebGL 2 support.
2. Select or drop your *WTF: Work Time Fun* ISO into the player.
3. The runtime reads the disc image on demand. The ISO stays on your device, and the player can cache it in browser storage for later visits.

## Runtime modes

| Mode | How it works |
| --- | --- |
| **Web player** (`web-zero`) | The published WebAssembly runtime interprets the original PSP code directly from the ISO you supply. |
| **Static recompilation** (native / `web-aot`) | A local build translates the main PSP executable into C++20 ahead of time. Dynamically loaded minigame code and other paths outside the recompilation fall back to the interpreter. |

## Build from source

The build tools run natively on Windows, macOS, and Linux. You will need Python 3.11+, Git, CMake, Ninja, and a C++20 compiler. The local web workflow also uses Emscripten and Node.js. On macOS and Linux, use `python3` in place of `py`.

```text
py build.py setup
py build.py build web-zero -j4
py build.py dev --mode zero
```

See [BUILDING.md](BUILDING.md) for native builds, local ISO extraction, and recompilation. Run `py build.py test` to check repository hygiene and run the Python and C++ tests. Technical findings and runtime decisions are recorded in [docs/LEARNINGS.md](docs/LEARNINGS.md).

## Credits and licensing

hell2k is licensed under [AGPL-3.0-only](LICENSE). Its toolchain and runtime build on work from [PSPRecomp](https://github.com/jessicanataliagta/PSPRecomp) and [psp-web-recomp](https://github.com/snuri00/psp-web-recomp), with research and reference work from [Yakumo](https://github.com/TeamGDB/Yakumo), [PSPRecomp-Research](https://github.com/SaintlySinnerA1/PSPRecomp-Research), and [wtf-psp-recomp](https://github.com/sp00nznet/wtf-psp-recomp). See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) for component licenses and attributions.
