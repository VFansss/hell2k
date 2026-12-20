"""Clean-room MIT parser, inspector, and editor for WTF: Work Time Fun savegames (BH2000.BIN).

SPDX-License-Identifier: MIT
Pure Python 3 stdlib — safe for upstream sharing and for Web/Android/Desktop save recaps
and future online trinket trading.
"""

from __future__ import annotations

import argparse
import json
import struct
import sys
from dataclasses import dataclass
from pathlib import Path

PLACEHOLDER_NAME = "\uff22"  # Fullwidth 'B' (UTF-8 EF BC A2) used for unused table slots
FOOTER_MAGIC = b"*********FOOTER\x00"


@dataclass
class TbbColumn:
    name: str
    col_type: int  # 0 = bool/flag, 1 = u32/int, 3 = string pointer, 4 = special/ref


@dataclass
class TbbTable:
    section_name: str
    body_offset: int
    body_size: int
    base_ptr: int
    columns: list[TbbColumn]
    str_base: int
    rows_offset: int  # relative to body_offset
    nrows: int

    def col_index(self, name: str) -> int:
        for i, col in enumerate(self.columns):
            if col.name == name:
                return i
        return -1

    def cell_file_offset(self, row: int, col: int) -> int:
        return self.body_offset + self.rows_offset + (row * len(self.columns) + col) * 4

    def read_rows(self, data: bytes | bytearray) -> list[dict[str, object]]:
        ncols = len(self.columns)
        rows: list[dict[str, object]] = []
        for r in range(self.nrows):
            off = self.body_offset + self.rows_offset + r * ncols * 4
            vals = struct.unpack_from(f"<{ncols}I", data, off)
            row: dict[str, object] = {}
            for col, val in zip(self.columns, vals):
                if col.col_type == 3 and val >= self.str_base:
                    rel = val - self.base_ptr
                    if 0 <= rel < self.body_size:
                        abs_off = self.body_offset + rel
                        end = data.find(b"\x00", abs_off, self.body_offset + self.body_size)
                        if end >= abs_off:
                            row[col.name] = bytes(data[abs_off:end]).decode("utf-8", "replace")
                            continue
                row[col.name] = val
            rows.append(row)
        return rows


def parse_save_sections(data: bytes | bytearray) -> dict[str, TbbTable]:
    if len(data) < 32:
        raise ValueError("BH2000.BIN too small")
    ver, total_sz, num_sec, _ = struct.unpack_from("<IIII", data, 0)
    if ver != 100 or num_sec == 0 or num_sec > 32:
        raise ValueError(f"Unexpected BH2000.BIN header: ver={ver}, num_sec={num_sec}")

    tables: dict[str, TbbTable] = {}
    pos = 16
    for _ in range(num_sec):
        if pos + 32 > len(data):
            break
        sec_name = bytes(data[pos : pos + 16]).split(b"\x00", 1)[0].decode("ascii", "replace")
        sz1 = struct.unpack_from("<I", data, pos + 16)[0]
        body = pos + 32
        if body + 20 <= len(data) and bytes(data[body + 4 : body + 8]) == b"151\x00":
            base_ptr, _, _, _, ncols = struct.unpack_from("<I4sIII", data, body)
            cols: list[TbbColumn] = []
            for c in range(ncols):
                ctype, raw_name = struct.unpack_from("<I12s", data, body + 20 + c * 16)
                cname = raw_name.split(b"\x00", 1)[0].decode("ascii", "replace")
                cols.append(TbbColumn(cname, ctype))
            str_off = 20 + ncols * 16
            str_sz = struct.unpack_from("<I", data, body + str_off)[0]
            str_base = base_ptr + str_off + 4
            rpos = (str_off + 4 + str_sz + 3) & ~3
            # Skip nchunks(4) + "data\0..."(12), then read nrows(4)
            nrows = struct.unpack_from("<I", data, body + rpos + 16)[0]
            rows_offset = rpos + 20
            tables[sec_name] = TbbTable(sec_name, body, sz1, base_ptr, cols, str_base, rows_offset, nrows)
        pos = (body + sz1 + 15) & ~15
    return tables


def is_real_name(val: object) -> bool:
    return isinstance(val, str) and bool(val.strip()) and val != PLACEHOLDER_NAME


def summarize_save(data: bytes | bytearray) -> dict[str, object]:
    tables = parse_save_sections(data)
    main_rows = tables["main_db"].read_rows(data) if "main_db" in tables else []
    profile = main_rows[0] if main_rows else {}

    jobs = [r for r in tables["beit_db"].read_rows(data) if is_real_name(r.get("name"))] if "beit_db" in tables else []
    tools = [r for r in tables["dougu_db"].read_rows(data) if is_real_name(r.get("name"))] if "dougu_db" in tables else []
    trinkets = [r for r in tables["hazure_db"].read_rows(data) if is_real_name(r.get("name"))] if "hazure_db" in tables else []
    titles = [r for r in tables["shougou_db"].read_rows(data) if is_real_name(r.get("name"))] if "shougou_db" in tables else []

    def _trinket_owned(r: dict[str, object]) -> int:
        slots = sum(1 for k in ("getyear0", "getyear1", "getyear2") if int(r.get(k, 0)) != 0)
        return max(slots, int(r.get("number", 0)))

    return {
        "player_name": profile.get("name", ""),
        "money": int(profile.get("money", 0)),
        "play_time": int(profile.get("play_time", 0)),
        "jobs_unlocked": sum(1 for r in jobs if int(r.get("getyear", 0)) != 0),
        "jobs_total": len(jobs),
        "tools_unlocked": sum(1 for r in tools if int(r.get("getyear", 0)) != 0),
        "tools_total": len(tools),
        "trinkets_owned_unique": sum(1 for r in trinkets if _trinket_owned(r) > 0),
        "trinkets_owned_total": sum(_trinket_owned(r) for r in trinkets),
        "trinkets_total": len(trinkets),
        "titles_unlocked": sum(1 for r in titles if int(r.get("f_having", 0)) != 0),
        "titles_total": len(titles),
    }


def set_trinket_delta(data: bytearray, trinket_id: int, delta: int, date_yyyymmdd: int = 20260101) -> int:
    """Add (+delta) or remove (-delta) a trinket by ID in hazure_db. Returns new count."""
    tables = parse_save_sections(data)
    tbl = tables["hazure_db"]
    rows = tbl.read_rows(data)
    c_num = tbl.col_index("number")
    c_y0 = tbl.col_index("getyear0")
    for idx, row in enumerate(rows):
        if int(row.get("id", -1)) == trinket_id and is_real_name(row.get("name")):
            cur = int(row.get("number", 0))
            nxt = max(0, min(999, cur + delta))
            struct.pack_into("<I", data, tbl.cell_file_offset(idx, c_num), nxt)
            if nxt > 0 and int(row.get("getyear0", 0)) == 0 and c_y0 >= 0:
                struct.pack_into("<I", data, tbl.cell_file_offset(idx, c_y0), date_yyyymmdd)
            elif nxt == 0 and c_y0 >= 0:
                struct.pack_into("<I", data, tbl.cell_file_offset(idx, c_y0), 0)
            return nxt
    raise KeyError(f"Trinket id {trinket_id} not found")


def apply_debug_unlock(data: bytearray, money: int = 999999, date_yyyymmdd: int = 20260101) -> None:
    """Unlock all real jobs & tools and set max money in-place."""
    tables = parse_save_sections(data)
    if "main_db" in tables and tables["main_db"].nrows > 0:
        t = tables["main_db"]
        c_money = t.col_index("money")
        if c_money >= 0:
            struct.pack_into("<I", data, t.cell_file_offset(0, c_money), money)
    for sec in ("beit_db", "dougu_db"):
        if sec not in tables:
            continue
        t = tables[sec]
        rows = t.read_rows(data)
        c_gy = t.col_index("getyear")
        if c_gy < 0:
            continue
        for idx, row in enumerate(rows):
            if is_real_name(row.get("name")) and int(row.get("getyear", 0)) == 0:
                struct.pack_into("<I", data, t.cell_file_offset(idx, c_gy), date_yyyymmdd)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Inspect or edit a WTF: Work Time Fun BH2000.BIN savegame")
    parser.add_argument("path", type=Path, help="Path to BH2000.BIN")
    parser.add_argument("--list-jobs", action="store_true", help="List all real jobs with IDs")
    parser.add_argument("--list-tools", action="store_true", help="List all real tools with IDs")
    parser.add_argument("--add-trinket", type=int, help="Increment trinket count by ID")
    parser.add_argument("--remove-trinket", type=int, help="Decrement trinket count by ID")
    parser.add_argument("--unlock-all", action="store_true", help="Set max money and unlock all jobs & tools")
    parser.add_argument("-o", "--output", type=Path, help="Output file when modifying (defaults to in-place)")
    args = parser.parse_args(argv)

    buf = bytearray(args.path.read_bytes())
    modified = False
    if args.add_trinket is not None:
        new_count = set_trinket_delta(buf, args.add_trinket, +1)
        print(f"trinket {args.add_trinket} -> count={new_count}")
        modified = True
    if args.remove_trinket is not None:
        new_count = set_trinket_delta(buf, args.remove_trinket, -1)
        print(f"trinket {args.remove_trinket} -> count={new_count}")
        modified = True
    if args.unlock_all:
        apply_debug_unlock(buf)
        modified = True
    if modified:
        (args.output or args.path).write_bytes(buf)

    print(json.dumps(summarize_save(buf), indent=2, ensure_ascii=False))
    tables = parse_save_sections(buf)
    if args.list_jobs and "beit_db" in tables:
        for r in tables["beit_db"].read_rows(buf):
            if is_real_name(r.get("name")):
                print(f"  b{int(r['id']):02d}  {r['name']:<26}  unlocked={int(r.get('getyear', 0)) != 0}")
    if args.list_tools and "dougu_db" in tables:
        for r in tables["dougu_db"].read_rows(buf):
            if is_real_name(r.get("name")):
                print(f"  d{int(r['id']):02d}  {r['name']:<26}  unlocked={int(r.get('getyear', 0)) != 0}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
