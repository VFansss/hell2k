# `SAVEDATA.md` — *WTF: Work Time Fun* (`ULUS-10172`) Savegame Specification

> **License:** Clean-room MIT documentation (safe for upstream sharing with `sp00nznet/wtf-psp-recomp` and other clean-room tools).
> **Verified on:** `ULUS-10172` (USA v1.01) save slot `PSP/SAVEDATA/ULUS10172DATA00/BH2000.BIN` (`256,336` bytes = `0x3E950`).

---

## 1. File Container Layout (`BH2000.BIN`)

`BH2000.BIN` is **unencrypted** and has **no checksum** (only a fixed ASCII footer). It is a 16-byte aligned container of **7 named sections**, 6 of which are self-describing **`TBB 151`** database tables and 1 is the raw `mail_box` blob.

### Global Header (`+0x0000`, 16 bytes, little-endian)

| Offset | Type | Value (`ULUS-10172`) | Meaning |
|---|---|---|---|
| `+0x00` | `u32` | `100` (`0x64`) | Save format version |
| `+0x04` | `u32` | `256336` (`0x3E950`) | Total file size in bytes |
| `+0x08` | `u32` | `7` | Number of sections |
| `+0x0C` | `u32` | `0` | Reserved / padding |

### Section Header (32 bytes, repeated `num_sections` times starting at `+0x0010`)

| Offset | Type | Meaning |
|---|---|---|
| `+0x00` | `char[16]` | NUL-terminated ASCII section name (`beit_db`, `dougu_db`, `hazure_db`, `main_db`, `shougou_db`, `mail_db`, `mail_box`) |
| `+0x10` | `u32` | `body_size` (exact byte length of the section body) |
| `+0x14` | `u32` | `body_size` (duplicate / allocated size) |
| `+0x18` | `u32` | Reserved (`0`) |
| `+0x1C` | `u32` | Reserved (`0`) |
| `+0x20` | `u8[body_size]` | Section payload |

The next section starts at `(section_offset + 0x20 + body_size + 15) & ~15` (16-byte aligned).

### File Footer (`+0x3E940`, 16 bytes)

Fixed 16-byte ASCII sentinel: `*********FOOTER\x00` (`2a 2a 2a 2a 2a 2a 2a 2a 2a 46 4f 4f 54 45 52 00`).

---

## 2. The 7 Sections

| # | Section | Header Offset | Body Offset | Body Size | Format | Contents |
|---|---|---|---|---|---|---|
| 0 | `beit_db` | `0x00010` | `0x00030` | `0x5DD0` (24,016 B) | `TBB 151` | 100 rows × 27 cols — **Jobs / Minigames** (41 named entries; 40 playable jobs + `b24` placeholder) |
| 1 | `dougu_db` | `0x05E00` | `0x05E20` | `0x07D4` (2,004 B) | `TBB 151` | 14 rows × 7 cols — **Tools** (10 real tools `d00`..`d09`) |
| 2 | `hazure_db` | `0x06600` | `0x06620` | `0x2690C` (157,964 B) | `TBB 151` | 448 rows × 28 cols — **Trinkets / Capsule Prizes** (255 capsule-obtainable `f_gch_mak != 0`) |
| 3 | `main_db` | `0x2CF30` | `0x2CF50` | `0x0550` (1,360 B) | `TBB 151` | 1 row × 36 cols — **Player Profile & Money** |
| 4 | `shougou_db` | `0x2D4A0` | `0x2D4C0` | `0x9684` (38,532 B) | `TBB 151` | 300 rows × 7 cols — **Player Titles / Ranks** |
| 5 | `mail_db` | `0x36B50` | `0x36B70` | `0x07AC` (1,964 B) | `TBB 151` | 1 row × 2 cols — Mail DB version (`mejor_ver`, `minor_ver`) |
| 6 | `mail_box` | `0x37320` | `0x37340` | `0x75F8` (30,200 B) | Raw | Inbox messages (`WTF Net`, timestamps, senders, read state) |

---

## 3. `TBB 151` Table Binary Format

Every `TBB 151` body starts with:

| Body Offset | Type | Meaning |
|---|---|---|
| `+0x00` | `u32` | `base_ptr` — PSP guest RAM base address when the table was serialized (used to resolve string pointers!) |
| `+0x04` | `char[4]` | Magic `"151\0"` |
| `+0x08` | `u32` | Version (`3`) |
| `+0x0C` | `u32` | Metadata count (not row count) |
| `+0x10` | `u32` | `ncols` — number of columns |
| `+0x14` | `Col[ncols]` | Column definitions, **16 bytes each**: `u32 col_type` (`0`=bool, `1`=u32/int, `3`=UTF-8 string ptr, `4`=special ref) + `char[12]` NUL-terminated column name |
| `str_off` (`0x14 + ncols*16`) | `u32` | `str_size` — byte length of the UTF-8 string pool immediately following |
| `str_off + 4` | `u8[str_size]` | UTF-8 string pool (`str_base = base_ptr + str_off + 4`) |
| `data_off` (`(str_off + 4 + str_size + 3) & ~3`) | `u32` | Chunk count (`1`) |
| `data_off + 4` | `char[12]` | `"data\0..."` |
| `data_off + 16` | `u32` | `nrows` — actual number of data rows |
| `data_off + 20` | `u32[nrows * ncols]` | Row-major 32-bit cells (`cell(r, c)` at `body + data_off + 20 + (r * ncols + c) * 4`) |

### Resolving Strings (`col_type == 3`)
For any string cell with value `ptr`:
- Relative byte offset inside the section body is `rel = ptr - base_ptr`.
- Read NUL-terminated UTF-8 string at `body + rel`.
- Unused/placeholder rows in `beit_db`, `dougu_db`, and `hazure_db` have `name == "\uFF22"` (fullwidth `'B'`, UTF-8 `EF BC A2`).

---

## 4. Key Fields for UI Recaps, Debug Mode, and Online Trading

### Player Profile (`main_db`, row `0`, `rows_off = 0x2D24C`)
- **`name`** (col `0`, string): Player display name (default `"Wtf Jr."`)
- **`sex`** (col `2`, u32): `0` = Male, `1` = Female, `2` = `?`
- **`adrs`** (col `3`, string): Player address / location
- **`blood`** (col `4`, u32): Blood type (`0`=A, `1`=B, `2`=O, `3`=AB, `4`=?`)
- **`birthday`** (col `5`, u32): `YYYYMMDD` (e.g. `19800101`)
- **`money`** (col `6`, u32, file offset `0x2D264`): Current cash balance
- **`comment`** (col `7`, string): Profile message (default `"Work is fun"`)
- **`now_title`** (col `10`, u32): Equipped title ID (indexes `shougou_db`)
- **`play_time`** (col `32`, u32): Total play time counter

### Jobs (`beit_db`, `rows_off = 0x01254`, 100 rows × 27 cols)
- Valid entries: rows where `name != ""` and `name != "Ｂ"` (`\uFF22`).
- **Unlocked check:** `getyear` (col `5`) `!= 0` (format `YYYYMMDD`, e.g. `20060101`).
  - Fresh save starts with **4 unlocked**: `b00` (Baseball Superstar), `b04` (Pendemonium), `b05` (Traffic Counter), `b12` (Mushroom Xing).
- **Stats per job:** `playtimes` (col `6`), `totalwages` (col `8`), `hiwages` (col `9`), `lastwages` (col `12`), `rank_score` (col `15`).

### Tools (`dougu_db`, `rows_off = 0x06004`, 14 rows × 7 cols)
- Valid entries: **10 real tools** (`d00` Eye Spy .. `d09` Matchmaker) where `name != "Ｂ"`.
- **Unlocked check:** `getyear` (col `4`) `!= 0` (format `YYYYMMDD`).

### Trinkets (`hazure_db`, `rows_off = 0x20A24`, 448 rows × 28 cols)
- **Owned slots (`BOOT.BIN` ground truth):** `BOOT.BIN` (`m09_hazurelist`) tracks up to **3 owned copies** per trinket in **`getyear0`** (col `5`), **`getyear1`** (col `12`), and **`getyear2`** (col `19`) — each non-zero slot (`YYYYMMDD`) is one owned copy (`number` col `3` stays `0` in real saves!).
- **Owned unique count:** number of valid rows with at least one non-zero `getyear0`/`getyear1`/`getyear2` (or `number > 0`).
- **Owned total count:** sum of `max(non_zero(getyear0, getyear1, getyear2), number)` across all valid rows.
- **Adding a trinket (for online trading / rewards):**
  1. Locate row by `id` (col `0`).
  2. Increment `number` (col `3`, clamp `0..999`).
  3. If `getyear0` (col `5`) is `0`, set `getyear0 = YYYYMMDD` (e.g. `20260101`).
- **Removing a trinket (for online trading):**
  1. Locate row by `id` (col `0`).
  2. Decrement `number` (col `3`, floor `0`).
  3. If `number == 0`, set `getyear0 = 0`.

### Titles (`shougou_db`, `rows_off = 0x34964`, 300 rows × 7 cols)
- **Unlocked check:** `f_having` (col `2`) `!= 0`.

---

## 5. Reference Tooling

Use [tools/savedata_inspect.py](tools/savedata_inspect.py) to inspect or edit any `BH2000.BIN`:
```bash
py tools/savedata_inspect.py path/to/BH2000.BIN --list-jobs --list-tools
py tools/savedata_inspect.py path/to/BH2000.BIN --add-trinket 1
py tools/savedata_inspect.py path/to/BH2000.BIN --remove-trinket 1
py tools/savedata_inspect.py path/to/BH2000.BIN --unlock-all
```
