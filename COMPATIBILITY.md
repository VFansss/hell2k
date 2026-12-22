# `hell2k` Compatibility & Playtest Tracker

Tracking table for *WTF: Work Time Fun* (`ULUS-10172`, v1.01) across **Web (WASM JIT)**, **Windows (SDL3)**, and **Android (Public ARM64 JIT & Local AOT)**.
Status legend:
- **✅ OK** — Plays smoothly with working graphics and audio
- **⚠️ Needs work** — Boots/playable with known issues listed in Notes
- **Untested** — Not yet playtested on real hardware

---

## Core & System Modes

| Area | Status | Notes |
|---|---|---|
| Boot & Title Screen | **✅ OK** | Intro skip calibrated to frame ~1020 (skips D3, Sony, autosave cat straight to white WTF title) |
| Main Menu / Job Board / Capsule Machine | **✅ OK** | 60 FPS on Android public ARM64 JIT APK (OnePlus Nord 2), smooth on Chrome Mobile WASM JIT & Edge WebGL2 |
| Emails / Inbox | **✅ OK** | Audio crackle/slowdown eliminated by zero-gap `sceAudio` streaming fix (`d4f7fc1`) |
| Saves (`ULUS10172DATA00/BH2000.BIN`) | **✅ OK** | Full format documented in [SAVEDATA.md](SAVEDATA.md); Android launcher recap & Debug Mode verified |
| FMV Cutscenes (37 `.pmf` files) | **⚠️ Needs work** | Demuxer + WebCodecs wired on Web; native/Android H.264 decode TBD |
| Ad-Hoc / Game Sharing (`sceNetAdhoc*`) | **Stubbed** | Offline stubs return clean errors so game never hangs |

---

## Jobs / Minigames (40 Playable Jobs from `beit_db`)

| ID | Overlay | Game Name | Status | Notes |
|---|---|---|---|---|
| `b00` | `b00_ol_rel.bin` | Baseball Superstar | **✅ OK** | Verified on Nord 2 Android AOT |
| `b01` | `b01_ol_rel.bin` | The Elf King | Untested | Uses `stream/b01_erkonig.sgb` |
| `b02` | `b02_ol_rel.bin` | Lumberjack | **✅ OK** | Perfect on Nord 2 |
| `b03` | `b03_ol_rel.bin` | Copycat | **✅ OK** | Perfect on Nord 2 |
| `b04` | `b04_ol_rel.bin` | Pendemonium | **✅ OK** | 60 FPS & clean full-speed title music verified on Android ARM64 JIT + Chrome/Firefox Mobile after zero-gap `sceAudio` fix (`d4f7fc1`) |
| `b05` | `b05_ol_rel.bin` | Traffic Counter | **✅ OK** | White background fixed (`6cb45fb`) |
| `b06` | `b06_ol_rel.bin` | Private Number | **✅ OK** | Gameplay & audio fixed on Nord 2 (`d4f7fc1`) |
| `b07` | `b07_ol_rel.bin` | Three Count | **✅ OK** | Plays well on Nord 2; slight audio delay fixed (250ms -> 60ms adaptive buffer) |
| `b08` | `b08_ol_rel.bin` | Ready to Order? | Untested | |
| `b09` | `b09_ol_rel.bin` | Mad Dribblin' | Untested | |
| `b10` | `b10_ol_rel.bin` | Happy Bullet | Untested | |
| `b11` | `b11_ol_rel.bin` | Chick Sorting | **✅ OK** | Perfect on Nord 2 |
| `b12` | `b12_ol_rel.bin` | Mushroom Xing | Untested | Starter job |
| `b13` | `b13_ol_rel.bin` | Ghost Psychic | Untested | |
| `b14` | `b14_ol_rel.bin` | Cliff Race 2000 | **✅ OK** | Plays on Nord 2; retest timing after exact 59.94 Hz pacing fix |
| `b15` | `b15_ol_rel.bin` | RPS World Championship | Untested | |
| `b16` | `b16_ol_rel.bin` | Caddy's Quest | **✅ OK** | Gameplay perfect on Nord 2; 224-sample audio gap bug fixed (`d4f7fc1`) |
| `b17` | `b17_ol_rel.bin` | Hell Pottery | Untested | |
| `b18` | `b18_ol_rel.bin` | Space Blaster | Untested | |
| `b19` | `b19_ol_rel.bin` | Pollinator | Untested | |
| `b20` | `b20_ol_rel.bin` | William Hell | Untested | |
| `b21` | `b21_ol_rel.bin` | Animal Investigation Corps | **✅ OK** | Verified OK on Nord 2 |
| `b22` | `b22_ol_rel.bin` | Demonstration Round Up | **✅ OK** | Perfect on Nord 2 |
| `b23` | `b23_ol_rel.bin` | Drunken Mayor | Untested | |
| `b25` | `b25_ol_rel.bin` | Karate Superstar | **✅ OK** | Gameplay OK on Nord 2; audio crackle root cause fixed (`d4f7fc1`) |
| `b26` | `b26_ol_rel.bin` | Hand Bell Delight | Untested | |
| `b27` | `b27_ol_rel.bin` | The Net | Untested | |
| `b28` | `b28_ol_rel.bin` | Run Like Heck | Untested | |
| `b29` | `b29_ol_rel.bin` | 4 Fingers | **✅ OK** | Gameplay OK on Nord 2; audio crackle root cause fixed (`d4f7fc1`) |
| `b30` | `b30_ol_rel.bin` | Buddha's Quest | Untested | |
| `b31` | `b31_ol_rel.bin` | Bouncer Bash | Untested | |
| `b32` | `b32_ol_rel.bin` | Perfect Nanny | Untested | |
| `b36` | `b36_ol_rel.bin` | Candy Shop | Untested | |
| `b50` | `b50_ol_rel.bin` | Private Number Deluxe | Untested | |
| `b51` | `b51_ol_rel.bin` | Private Number Executive | Untested | |
| `b80` | `b80_ol_rel.bin` | Lumberjack Challenge | Untested | Uses `stream/b80_makiwari_amb.sgb` |
| `b81` | `b81_ol_rel.bin` | Sёance | Untested | Uses 30 `stream/b81_*.pmf` clips |
| `b83` | `b83_ol_rel.bin` | 3 Legged Challenge | Untested | Uses `stream/b83_m01_kannushi.pmf` |
| `b84` | `b84_ol_rel.bin` | Copycat 2 | Untested | |
| `b86` | `b86_ol_rel.bin` | Cliff Race 2000 VS | Untested | |

---

## Tools (10 Tools from `dougu_db`)

| ID | Tool Name | Status | Notes |
|---|---|---|---|
| `d00` | Eye Spy | **✅ OK** | Added mini touch analog stick beside D-pad on Android |
| `d01` | Handy Light | **✅ OK** | Perfect on Nord 2 |
| `d02` | World Clock | **✅ OK** | Perfect on Nord 2 |
| `d03` | Ramen Timer | **⚠️ Needs work** | Crashed after setup (`.pmf` video playback); added `sceMpeg` crash guards, native H.264 playback TBD |
| `d04` | Chinese Astrologer | **✅ OK** | Perfect on Nord 2 |
| `d05` | Counter | **✅ OK** | Works well on Nord 2 |
| `d06` | BINGO! | **✅ OK** | Perfect on Nord 2 |
| `d07` | Restaurant Bill Splitter | **✅ OK** | Gameplay OK; menu music slowdown/crackle root cause fixed (`d4f7fc1`) |
| `d08` | King of the Castle Tool | **✅ OK** | Perfect on Nord 2 |
| `d09` | Matchmaker | **✅ OK** | Works well on Nord 2; menu audio crackle root cause fixed (`d4f7fc1`) |
