# `RPK\x1a` Archive & `MWo3` Overlay Format (`ULUS-10172`)

> **SPDX-License-Identifier: MIT** — Clean-room factual specification derived directly from `WTF: Work Time Fun (USA)` (`ULUS-10172` v1.01), shareable upstream with `sp00nznet/wtf-psp-recomp`.

## 1. `data_en.pkh` / `data_en.pkb` (`RPK\x1a` Container)

`data_en.pkh` (159,744 bytes) is the directory index for `data_en.pkb` (60,456,960 bytes).

### Header (16 bytes, little-endian)

| Offset | Type | Value (`data_en.pkh`) | Meaning |
|---:|---|---|---|
| `0x00` | `char[4]` | `"RPK\x1a"` (`0x1A4B5052`) | Archive magic |
| `0x04` | `uint32` | `0` | Format version / flags |
| `0x08` | `uint32` | `2954` (`0x0B8A`) | Number of file entries |
| `0x0C` | `uint32` | `159142` (`0x26DA6`) | Used byte size of `.pkh` (before 2048-byte sector padding) |

### Entry Table (`entry_count × 12` bytes, starting at `0x10`)

| Offset | Type | Meaning |
|---:|---|---|
| `+0x00` | `uint32` | Byte offset of NUL-terminated ASCII path inside `.pkh` |
| `+0x04` | `uint32` | 2048-byte sector LBA inside `.pkb` (`byte_offset = sector_lba * 2048`) |
| `+0x08` | `uint32` | Exact payload size in bytes inside `.pkb` |

The string table starts immediately after the entry table (`0x10 + 2954 * 12 = 0x8A88`).

## 2. `.p` Compression & 50 Minigame Overlays (`MWo3`)

- Entries with the `.p` suffix — including all **50 minigame overlays** at `hlmodule/rel/b*_ol_rel.bin.p` — are **standard GZIP streams** (`1F 8B 08`).
- Gunzipping any `b*_ol_rel.bin.p` yields a **Metrowerks CodeWarrior PSP Overlay v3 (`MWo3`)** binary:
  - `+0x00`: `"MWo3"` (`0x336F574D`)
  - `+0x04`: `version` (`1`)
  - `+0x08`: `load_address` (`0x09F19200` for all 50 overlays)
  - `+0x0C`: `code_size` (bytes)
  - `+0x10`: `bss_size` (bytes)

Reference clean-room implementation: [tools/rpk_extract.py](../tools/rpk_extract.py).
