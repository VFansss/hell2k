"""Clean-room MIT parser & extractor for WTF: Work Time Fun RPK\\x1a archives and MWo3 overlays.

SPDX-License-Identifier: MIT
Pure Python 3 stdlib — zero third-party dependencies, safe for upstream sharing
with MIT clean-room projects such as sp00nznet/wtf-psp-recomp.

Format (verified on ULUS-10172 v1.01 data_en.pkh / data_en.pkb):
  - Header (16 bytes, little-endian):
      +0x00  4s  magic       = b"RPK\\x1a"
      +0x04  u32 version     = 0
      +0x08  u32 entry_count = 2954 (in data_en.pkh)
      +0x0C  u32 index_size  = used byte size of .pkh before sector padding
  - Entry table (entry_count * 12 bytes starting at +0x10):
      +0x00  u32 name_offset = offset into .pkh string table (NUL-terminated ASCII)
      +0x04  u32 sector_lba  = 2048-byte sector offset in .pkb (byte offset = sector_lba * 2048)
      +0x08  u32 byte_size   = exact byte length of the entry in .pkb
  - Files ending in ".p" (such as all 50 hlmodule/rel/b*_ol_rel.bin.p overlays) are
    standard GZIP streams (magic 1f 8b 08).
  - Decompressed overlays are Metrowerks CodeWarrior PSP Overlay v3 ("MWo3") binaries
    loaded at fixed guest address 0x09F19200.
"""

from __future__ import annotations

import gzip
import struct
from dataclasses import dataclass
from pathlib import Path

RPK_MAGIC = b"RPK\x1a"
MWO3_MAGIC = b"MWo3"
SECTOR_SIZE = 2048


@dataclass(frozen=True)
class RpkEntry:
    index: int
    name: str
    sector_lba: int
    size: int

    @property
    def byte_offset(self) -> int:
        return self.sector_lba * SECTOR_SIZE


@dataclass(frozen=True)
class Mwo3Header:
    version: int
    load_address: int
    code_size: int
    bss_size: int


def parse_rpk_index(pkh_bytes: bytes) -> list[RpkEntry]:
    """Parse a .pkh RPK\\x1a index buffer into its list of RpkEntry records."""
    if len(pkh_bytes) < 16 or pkh_bytes[:4] != RPK_MAGIC:
        raise ValueError("Invalid RPK\\x1a header")
    _magic, _version, count, _index_size = struct.unpack_from("<4sIII", pkh_bytes, 0)
    table_end = 16 + count * 12
    if table_end > len(pkh_bytes):
        raise ValueError(f"Truncated RPK entry table (need {table_end}, have {len(pkh_bytes)})")

    entries: list[RpkEntry] = []
    for i in range(count):
        name_off, lba, size = struct.unpack_from("<III", pkh_bytes, 16 + i * 12)
        nul = pkh_bytes.find(b"\x00", name_off)
        if nul < 0:
            raise ValueError(f"Unterminated string at offset 0x{name_off:X}")
        name = pkh_bytes[name_off:nul].decode("latin1")
        entries.append(RpkEntry(index=i, name=name, sector_lba=lba, size=size))
    return entries


def parse_mwo3_header(data: bytes) -> Mwo3Header:
    """Parse the first 20 bytes of a Metrowerks CodeWarrior MWo3 overlay."""
    if len(data) < 20 or data[:4] != MWO3_MAGIC:
        raise ValueError("Not an MWo3 overlay binary")
    _magic, version, load_addr, code_size, bss_size = struct.unpack_from("<4sIIII", data, 0)
    return Mwo3Header(
        version=version,
        load_address=load_addr,
        code_size=code_size,
        bss_size=bss_size,
    )


def read_rpk_entry(pkb_path: Path, entry: RpkEntry, *, decompress_p: bool = False) -> bytes:
    """Read a single entry from .pkb, optionally gunzipping '.p' entries."""
    with pkb_path.open("rb") as f:
        f.seek(entry.byte_offset)
        raw = f.read(entry.size)
    if decompress_p and raw.startswith(b"\x1f\x8b"):
        return gzip.decompress(raw)
    return raw


def extract_overlays(pkh_path: Path, pkb_path: Path, out_dir: Path) -> list[tuple[RpkEntry, Mwo3Header]]:
    """Extract and gunzip all 50 b*_ol_rel.bin.p overlays to out_dir and validate MWo3 headers."""
    entries = parse_rpk_index(pkh_path.read_bytes())
    out_dir.mkdir(parents=True, exist_ok=True)
    results: list[tuple[RpkEntry, Mwo3Header]] = []
    for ent in entries:
        if "ol_rel.bin" not in ent.name:
            continue
        raw = read_rpk_entry(pkb_path, ent, decompress_p=True)
        hdr = parse_mwo3_header(raw)
        out_name = Path(ent.name).name
        if out_name.endswith(".p"):
            out_name = out_name[:-2]
        (out_dir / out_name).write_bytes(raw)
        results.append((ent, hdr))
    return results
