# Third-Party Licenses and Attributions

`hell2k` is licensed under **AGPL-3.0-only** (see [LICENSE](LICENSE)) and builds upon or draws reference from the following open-source projects. Original copyright notices and license headers are preserved in every adapted file.

PSP-V-JIT (`src/jit/`) and designated original clean-room files, including the `RPK\x1a` archive tools and standalone format documentation, are available under the [MIT License](LICENSE-MIT).

---

## Upstream Projects

### 1. PSPRecomp
- **Repository:** https://github.com/jessicanataliagta/PSPRecomp (submodule `src/third_party/PSPRecomp`; our changes are in `patches/`)
- **License:** MIT
- **Usage:** Core MIPS Allegrex static recompiler, ELF loader, runtime dispatch, and analysis tools (`psp_analyze`, `psp_codegen`).

### 2. psp-web-recomp
- **Repository:** https://github.com/snuri00/psp-web-recomp
- **License:** MIT (with `at3_standalone` under LGPL-2.1+)
- **Usage:** Runtime patches `0001`–`0010` (including fallback MIPS interpreter `0010` and dynamic module support `0006`), WebGL2/GLES3 GE renderer (`ge`, `ge_gl`, `ge_worker`), PSP HLE host (`kernel`, `devices`, `io`, `modules`, `sas`, `atrac`, `savedata`, `mpeg`, `webfs`), shared PSP ADPCM decoding (`vag_adpcm.hpp`), and `at3_standalone`.

### 3. FFmpeg / `at3_standalone` (via PPSSPP & `psp-web-recomp`)
- **Repositories:** https://ffmpeg.org / https://github.com/hrydgard/ppsspp
- **License:** LGPL-2.1-or-later
- **Usage:** Standalone ATRAC3 / ATRAC3+ audio decoding in WebAssembly and native builds.

### 4. Yakumo
- **Repository:** https://github.com/TeamGDB/Yakumo
- **License:** MIT (except `adhoc/` under GPL-3.0 with Classpath Exception)
- **Usage:** Reference for SDL3 desktop/Android platform layer, direct ISO reading, PSMF/AVC media decoding, and HLE behavior.

### 5. PSPRecomp-Research
- **Repository:** https://github.com/SaintlySinnerA1/PSPRecomp-Research
- **License:** MIT
- **Usage:** Reference for PSP NID tables (`configs/nids.csv`), HLE implementations, and `publish_check` hygiene patterns.

### 6. wtf-psp-recomp
- **Repository:** https://github.com/sp00nznet/wtf-psp-recomp
- **License:** MIT
- **Usage:** Reference for *Work Time Fun* (`ULUS-10172`) disc structure notes and microgame analysis.
