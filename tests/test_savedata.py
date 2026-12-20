"""Unit tests for clean-room BH2000.BIN savegame parser & editor (synthetic fixture)."""

from __future__ import annotations

import struct
import unittest

from tools.savedata_inspect import (
    FOOTER_MAGIC,
    PLACEHOLDER_NAME,
    apply_debug_unlock,
    set_trinket_delta,
    summarize_save,
)


def _build_tbb(base_ptr: int, cols: list[tuple[str, int]], rows: list[list[object]]) -> bytes:
    pool = bytearray()
    str_ptrs: dict[str, int] = {}
    str_off = 20 + len(cols) * 16
    str_base = base_ptr + str_off + 4

    def intern(s: str) -> int:
        if s not in str_ptrs:
            str_ptrs[s] = str_base + len(pool)
            pool.extend(s.encode("utf-8") + b"\x00")
        return str_ptrs[s]

    encoded_rows: list[list[int]] = []
    for row in rows:
        er: list[int] = []
        for (_, ctype), val in zip(cols, row):
            if ctype == 3:
                er.append(intern(str(val)))
            else:
                er.append(int(val))
        encoded_rows.append(er)

    out = bytearray()
    out.extend(struct.pack("<I4sIII", base_ptr, b"151\x00", 3, len(rows), len(cols)))
    for cname, ctype in cols:
        out.extend(struct.pack("<I12s", ctype, cname.encode("ascii")[:11]))
    out.extend(struct.pack("<I", len(pool)))
    out.extend(pool)
    while len(out) % 4 != 0:
        out.append(0)
    out.extend(struct.pack("<I12sI", 1, b"data", len(encoded_rows)))
    for er in encoded_rows:
        out.extend(struct.pack(f"<{len(cols)}I", *er))
    return bytes(out)


def _build_synthetic_save() -> bytearray:
    sections = [
        (
            "beit_db",
            _build_tbb(
                0x08C00000,
                [("id", 1), ("name", 3), ("f_gch_mak", 0), ("getyear", 1)],
                [
                    [0, "Baseball Superstar", 1, 20060101],
                    [1, "The Elf King", 1, 0],
                    [99, PLACEHOLDER_NAME, 1, 0],
                ],
            ),
        ),
        (
            "dougu_db",
            _build_tbb(
                0x08C10000,
                [("id", 1), ("name", 3), ("f_gch_mak", 0), ("getyear", 1)],
                [
                    [0, "Eye Spy", 1, 0],
                    [1, "Handy Light", 1, 0],
                    [99, PLACEHOLDER_NAME, 0, 0],
                ],
            ),
        ),
        (
            "hazure_db",
            _build_tbb(
                0x08C20000,
                [("id", 1), ("name", 3), ("f_gch_mak", 0), ("number", 1), ("getyear0", 1)],
                [
                    [1, "Shuriken", 1, 0, 0],
                    [2, "Morning Star", 1, 2, 20060101],
                ],
            ),
        ),
        (
            "main_db",
            _build_tbb(
                0x08C30000,
                [("name", 3), ("money", 1), ("play_time", 1)],
                [["Alex", 1500, 42]],
            ),
        ),
        (
            "shougou_db",
            _build_tbb(
                0x08C40000,
                [("id", 1), ("name", 3), ("f_having", 0)],
                [[0, "Rookie", 1], [1, "Pro", 0]],
            ),
        ),
    ]

    body = bytearray()
    for name, payload in sections:
        body.extend(struct.pack("<16sIIII", name.encode("ascii"), len(payload), len(payload), 0, 0))
        body.extend(payload)
        while len(body) % 16 != 0:
            body.append(0)
    total_size = 16 + len(body) + len(FOOTER_MAGIC)
    buf = bytearray(struct.pack("<IIII", 100, total_size, len(sections), 0))
    buf.extend(body)
    buf.extend(FOOTER_MAGIC)
    return buf


class SavedataTests(unittest.TestCase):
    def test_summarize_trinket_delta_and_debug_unlock(self) -> None:
        buf = _build_synthetic_save()
        summary = summarize_save(buf)
        self.assertEqual(summary["player_name"], "Alex")
        self.assertEqual(summary["money"], 1500)
        self.assertEqual(summary["jobs_unlocked"], 1)
        self.assertEqual(summary["jobs_total"], 2)
        self.assertEqual(summary["tools_unlocked"], 0)
        self.assertEqual(summary["tools_total"], 2)
        self.assertEqual(summary["trinkets_owned_unique"], 1)
        self.assertEqual(summary["trinkets_owned_total"], 2)
        self.assertEqual(summary["trinkets_total"], 2)
        self.assertEqual(summary["titles_unlocked"], 1)

        # Add & remove trinket
        self.assertEqual(set_trinket_delta(buf, 1, +1), 1)
        self.assertEqual(summarize_save(buf)["trinkets_owned_unique"], 2)
        self.assertEqual(set_trinket_delta(buf, 1, -1), 0)
        self.assertEqual(summarize_save(buf)["trinkets_owned_unique"], 1)

        # Debug unlock all jobs & tools + max money
        apply_debug_unlock(buf, money=999999)
        after = summarize_save(buf)
        self.assertEqual(after["money"], 999999)
        self.assertEqual(after["jobs_unlocked"], 2)
        self.assertEqual(after["tools_unlocked"], 2)


if __name__ == "__main__":
    unittest.main()
