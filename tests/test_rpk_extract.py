"""Unit and regression tests for tools/rpk_extract.py (synthetic RPK\\x1a + MWo3)."""

from __future__ import annotations

import gzip
import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import rpk_extract  # type: ignore[import-not-found]


def _build_synthetic_rpk(pkh_path: Path, pkb_path: Path) -> None:
    overlay_plain = struct.pack("<4sIIII", b"MWo3", 1, 0x09F19200, 0x4000, 0x200) + b"\x00" * 64
    overlay_gz = gzip.compress(overlay_plain)
    plain_txt = b"hello wtf"

    # Sector 1: plain_txt, Sector 2: overlay_gz
    pkb = bytearray(4 * 2048)
    pkb[1 * 2048 : 1 * 2048 + len(plain_txt)] = plain_txt
    pkb[2 * 2048 : 2 * 2048 + len(overlay_gz)] = overlay_gz
    pkb_path.write_bytes(pkb)

    names = [b"en/readme.txt\x00", b"hlmodule/rel/b02_ol_rel.bin.p\x00"]
    str_base = 16 + len(names) * 12
    str_blob = b"".join(names)
    pkh = bytearray()
    pkh += struct.pack("<4sIII", b"RPK\x1a", 0, len(names), str_base + len(str_blob))
    pkh += struct.pack("<III", str_base, 1, len(plain_txt))
    pkh += struct.pack("<III", str_base + len(names[0]), 2, len(overlay_gz))
    pkh += str_blob
    pkh_path.write_bytes(pkh)


class RpkExtractTests(unittest.TestCase):
    def test_parse_and_extract_synthetic_rpk_and_mwo3(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            pkh = root / "test.pkh"
            pkb = root / "test.pkb"
            _build_synthetic_rpk(pkh, pkb)

            entries = rpk_extract.parse_rpk_index(pkh.read_bytes())
            self.assertEqual(len(entries), 2)
            self.assertEqual(entries[0].name, "en/readme.txt")
            self.assertEqual(entries[1].name, "hlmodule/rel/b02_ol_rel.bin.p")
            self.assertEqual(rpk_extract.read_rpk_entry(pkb, entries[0]), b"hello wtf")

            out_dir = root / "overlays"
            extracted = rpk_extract.extract_overlays(pkh, pkb, out_dir)
            self.assertEqual(len(extracted), 1)
            ent, hdr = extracted[0]
            self.assertEqual(ent.name, "hlmodule/rel/b02_ol_rel.bin.p")
            self.assertEqual(hdr.load_address, 0x09F19200)
            self.assertEqual(hdr.code_size, 0x4000)
            self.assertTrue((out_dir / "b02_ol_rel.bin").is_file())


if __name__ == "__main__":
    unittest.main()
