"""Unit and regression tests for tools/iso_extract.py (synthetic ISO9660 image)."""

from __future__ import annotations

import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import iso_extract  # type: ignore[import-not-found]


def _make_dir_record(name: bytes, lba: int, size: int, is_dir: bool) -> bytes:
    rec_len = 33 + len(name)
    if rec_len % 2:
        rec_len += 1
    buf = bytearray(rec_len)
    buf[0] = rec_len
    struct.pack_into("<I", buf, 2, lba)
    struct.pack_into(">I", buf, 6, lba)
    struct.pack_into("<I", buf, 10, size)
    struct.pack_into(">I", buf, 14, size)
    buf[25] = 0x02 if is_dir else 0x00
    buf[32] = len(name)
    buf[33 : 33 + len(name)] = name
    return bytes(buf)


def _build_synthetic_iso(path: Path, payload: bytes) -> None:
    """Build a minimal 20-sector ISO9660 image with /HELLO.TXT."""
    img = bytearray(20 * 2048)

    # Sector 16: Primary Volume Descriptor
    pvd = 16 * 2048
    img[pvd] = 1
    img[pvd + 1 : pvd + 6] = b"CD001"
    img[pvd + 6] = 1
    root_rec = _make_dir_record(b"\x00", lba=18, size=2048, is_dir=True)
    img[pvd + 156 : pvd + 156 + len(root_rec)] = root_rec

    # Sector 17: Volume Descriptor Set Terminator
    img[17 * 2048] = 255
    img[17 * 2048 + 1 : 17 * 2048 + 6] = b"CD001"

    # Sector 18: Root directory containing '.', '..', and 'HELLO.TXT;1'
    d = 18 * 2048
    recs = (
        _make_dir_record(b"\x00", 18, 2048, True)
        + _make_dir_record(b"\x01", 18, 2048, True)
        + _make_dir_record(b"HELLO.TXT;1", 19, len(payload), False)
    )
    img[d : d + len(recs)] = recs

    # Sector 19: File payload
    img[19 * 2048 : 19 * 2048 + len(payload)] = payload

    path.write_bytes(img)


class IsoExtractTests(unittest.TestCase):
    def test_list_read_and_extract_synthetic_iso(self) -> None:
        payload = b"Work Time Fun clean-room ISO9660 test payload!"
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            iso_path = tmp_path / "test.iso"
            _build_synthetic_iso(iso_path, payload)

            entries = iso_extract.list_iso_entries(iso_path)
            self.assertEqual(len(entries), 1)
            self.assertEqual(entries[0].path, "HELLO.TXT")
            self.assertEqual(entries[0].size, len(payload))
            self.assertEqual(entries[0].lba, 19)

            self.assertEqual(iso_extract.read_iso_file(iso_path, "hello.txt"), payload)

            out_dir = tmp_path / "extracted"
            manifest = tmp_path / "manifest.json"
            iso_extract.extract_iso(iso_path, out_dir, write_manifest=manifest)
            self.assertEqual((out_dir / "HELLO.TXT").read_bytes(), payload)
            self.assertIn("HELLO.TXT", manifest.read_text(encoding="utf-8"))

            webfs_manifest = tmp_path / "disc.manifest"
            iso_extract.write_webfs_manifest(out_dir, webfs_manifest)
            raw = webfs_manifest.read_bytes()
            self.assertNotIn(b"\r", raw, "WebFs manifest must use LF line endings on Windows")
            self.assertIn(f"F {len(payload)} HELLO.TXT\n".encode(), raw)


if __name__ == "__main__":
    unittest.main()
