# `hell2k` Compatibility & Playtest Tracker

Tracking table for *WTF: Work Time Fun* (`ULUS-10172`, v1.01) across **Web**, **Windows (SDL3)**, and **Android (AOT / Interp)**.
Status legend:
- **OK** — Plays smoothly with working graphics and audio
- **Needs work** — Boots/playable with known issues listed in Notes
- **Untested** — Not yet playtested on real hardware

---

## Core & System Modes

| Area | Status | Notes |
|---|---|---|
| Boot & Title Screen | **OK** | Boots cleanly on Web, Windows SDL3, and Android AOT |
| Main Menu / Job Board / Capsule Machine | **OK** | Smooth on Edge WebGL2 and Android AOT |
| Emails / Inbox | **Needs work** | Minor slowdown reported on Web; verify on Android AOT |
| Saves (`sceUtilitySavedata`) | **Untested** | Portable ms0 save path wired; needs full save/reload test |
| FMV Cutscenes (37 `.pmf` files) | **Needs work** | Demuxer + WebCodecs wired on Web; native/Android H.264 decode TBD |
| Ad-Hoc / Game Sharing (`sceNetAdhoc*`) | **Stubbed** | Offline stubs return clean errors so game never hangs |

---

## Minigames & Overlays (50 `b*_ol_rel.bin` at `0x09F19200`)

| ID | Overlay | Game / Mode | Status | Notes |
|---|---|---|---|---|
| `b00` | `b00_ol_rel.bin` | Baseball Superstar | **OK** | Verified playable on Android AOT after `1b1a141` (`vcrs.t` fallback) |
| `b01` | `b01_ol_rel.bin` | *(TBD)* | Untested | Uses `stream/b01_erkonig.sgb` |
| `b02` | `b02_ol_rel.bin` | Lumberjack | **OK** | Verified playable |
| `b03` | `b03_ol_rel.bin` | *(TBD)* | Untested | |
| `b04` | `b04_ol_rel.bin` | Pendemonium (Pen Capper) | **Needs work** | Gameplay OK; music plays slow on minigame title menu (Play / How To / Exit) |
| `b05` | `b05_ol_rel.bin` | *(TBD)* | Untested | |
| `b06` | `b06_ol_rel.bin` | *(TBD)* | Untested | |
| `b07` | `b07_ol_rel.bin` | *(TBD)* | Untested | |
| `b08` | `b08_ol_rel.bin` | *(TBD)* | Untested | |
| `b09` | `b09_ol_rel.bin` | *(TBD)* | Untested | |
| `b10` | `b10_ol_rel.bin` | *(TBD)* | Untested | |
| `b11` | `b11_ol_rel.bin` | *(TBD)* | Untested | |
| `b12` | `b12_ol_rel.bin` | *(TBD)* | Untested | |
| `b13` | `b13_ol_rel.bin` | *(TBD)* | Untested | |
| `b14` | `b14_ol_rel.bin` | *(TBD)* | Untested | |
| `b15` | `b15_ol_rel.bin` | *(TBD)* | Untested | |
| `b16` | `b16_ol_rel.bin` | *(TBD)* | Untested | |
| `b17` | `b17_ol_rel.bin` | *(TBD)* | Untested | |
| `b18` | `b18_ol_rel.bin` | *(TBD)* | Untested | |
| `b19` | `b19_ol_rel.bin` | *(TBD)* | Untested | |
| `b20` | `b20_ol_rel.bin` | *(TBD)* | Untested | |
| `b21` | `b21_ol_rel.bin` | *(TBD)* | Untested | |
| `b22` | `b22_ol_rel.bin` | *(TBD)* | Untested | |
| `b23` | `b23_ol_rel.bin` | *(TBD)* | Untested | |
| `b25` | `b25_ol_rel.bin` | *(TBD)* | Untested | |
| `b26` | `b26_ol_rel.bin` | *(TBD)* | Untested | |
| `b27` | `b27_ol_rel.bin` | *(TBD)* | Untested | |
| `b28` | `b28_ol_rel.bin` | *(TBD)* | Untested | |
| `b29` | `b29_ol_rel.bin` | *(TBD)* | Untested | |
| `b30` | `b30_ol_rel.bin` | *(TBD)* | Untested | |
| `b31` | `b31_ol_rel.bin` | *(TBD)* | Untested | |
| `b32` | `b32_ol_rel.bin` | *(TBD)* | Untested | |
| `b36` | `b36_ol_rel.bin` | *(TBD)* | Untested | |
| `b50` | `b50_ol_rel.bin` | *(TBD)* | Untested | |
| `b51` | `b51_ol_rel.bin` | *(TBD)* | Untested | |
| `b70` | `b70_ol_rel.bin` | *(TBD)* | Untested | |
| `b71` | `b71_ol_rel.bin` | *(TBD)* | Untested | |
| `b72` | `b72_ol_rel.bin` | *(TBD)* | Untested | |
| `b73` | `b73_ol_rel.bin` | *(TBD)* | Untested | |
| `b74` | `b74_ol_rel.bin` | *(TBD)* | Untested | |
| `b75` | `b75_ol_rel.bin` | *(TBD)* | Untested | |
| `b76` | `b76_ol_rel.bin` | *(TBD)* | Untested | |
| `b77` | `b77_ol_rel.bin` | *(TBD)* | Untested | |
| `b78` | `b78_ol_rel.bin` | *(TBD)* | Untested | |
| `b79` | `b79_ol_rel.bin` | *(TBD)* | Untested | |
| `b80` | `b80_ol_rel.bin` | Lumberjack Challenge | Untested | Uses `stream/b80_makiwari_amb.sgb` |
| `b81` | `b81_ol_rel.bin` | Séance | Untested | |
| `b83` | `b83_ol_rel.bin` | *(TBD)* | Untested | |
| `b84` | `b84_ol_rel.bin` | *(TBD)* | Untested | |
| `b86` | `b86_ol_rel.bin` | *(TBD)* | Untested | |
| *(ID TBD)* | — | Counting People (Traffic Counter) | **OK** | White background fixed (`6cb45fb` VRAM-tail texture clamp) |
| *(ID TBD)* | — | Chick Sorting (Chicks!) | **OK** | Verified smooth with clean audio on Android AOT |
