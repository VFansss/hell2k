"""Pure-Python stdlib ISO9660 reader and extractor for PSP UMD images.

Clean-room MIT-licensed module (safe for upstream sharing).
Supports direct in-memory reads, full extraction to a local working folder,
and WebFS manifest generation for browser streaming without requiring 7z or WSL2.
"""

from __future__ import annotations

import json
import struct
from dataclasses import dataclass
from pathlib import Path
from typing import BinaryIO

SECTOR_SIZE = 2048


@dataclass(frozen=True)
class IsoEntry:
    path: str
    lba: int
    size: int
    is_dir: bool


def _iter_dir_records(stream: BinaryIO, lba: int, size: int) -> list[tuple[str, int, int, bool]]:
    stream.seek(lba * SECTOR_SIZE)
    data = stream.read(size)
    pos = 0
    entries: list[tuple[str, int, int, bool]] = []
    while pos < len(data):
        rec_len = data[pos]
        if rec_len == 0:
            next_sector = ((pos // SECTOR_SIZE) + 1) * SECTOR_SIZE
            if next_sector >= len(data):
                break
            pos = next_sector
            continue
        ent_lba = struct.unpack_from("<I", data, pos + 2)[0]
        ent_size = struct.unpack_from("<I", data, pos + 10)[0]
        flags = data[pos + 25]
        name_len = data[pos + 32]
        raw_name = data[pos + 33 : pos + 33 + name_len]
        if raw_name not in (b"\x00", b"\x01"):
            name = raw_name.decode("latin1").split(";")[0]
            entries.append((name, ent_lba, ent_size, bool(flags & 0x02)))
        pos += rec_len
    return entries


def list_iso_entries(iso_path: Path) -> list[IsoEntry]:
    """Walk an ISO9660 image and return every file and directory entry."""
    results: list[IsoEntry] = []
    with iso_path.open("rb") as f:
        f.seek(16 * SECTOR_SIZE)
        pvd = f.read(SECTOR_SIZE)
        if len(pvd) < SECTOR_SIZE or pvd[0] != 1 or pvd[1:6] != b"CD001":
            raise ValueError(f"Not a valid ISO9660 image: {iso_path}")
        root_rec = pvd[156 : 156 + 34]
        root_lba = struct.unpack_from("<I", root_rec, 2)[0]
        root_size = struct.unpack_from("<I", root_rec, 10)[0]

        def walk(prefix: str, lba: int, size: int) -> None:
            for name, ent_lba, ent_size, is_dir in _iter_dir_records(f, lba, size):
                rel = f"{prefix}/{name}" if prefix else name
                results.append(IsoEntry(path=rel, lba=ent_lba, size=ent_size, is_dir=is_dir))
                if is_dir:
                    walk(rel, ent_lba, ent_size)

        walk("", root_lba, root_size)
    return results


def read_iso_file(iso_path: Path, target_path: str) -> bytes:
    """Read a single file directly from an ISO9660 image into memory."""
    wanted = target_path.strip("/").upper()
    entries = list_iso_entries(iso_path)
    for ent in entries:
        if not ent.is_dir and ent.path.upper() == wanted:
            with iso_path.open("rb") as f:
                f.seek(ent.lba * SECTOR_SIZE)
                return f.read(ent.size)
    raise FileNotFoundError(f"{target_path} not found in {iso_path}")


def extract_iso(
    iso_path: Path,
    out_dir: Path,
    *,
    skip_update: bool = True,
    write_manifest: Path | None = None,
) -> list[IsoEntry]:
    """Extract all files from an ISO9660 image into out_dir."""
    entries = list_iso_entries(iso_path)
    out_dir.mkdir(parents=True, exist_ok=True)
    manifest_files: list[dict[str, object]] = []

    with iso_path.open("rb") as f:
        for ent in entries:
            if skip_update and ent.path.upper().startswith("PSP_GAME/SYSDIR/UPDATE"):
                continue
            dest = out_dir / ent.path
            if ent.is_dir:
                dest.mkdir(parents=True, exist_ok=True)
                continue
            dest.parent.mkdir(parents=True, exist_ok=True)
            if not dest.exists() or dest.stat().st_size != ent.size:
                f.seek(ent.lba * SECTOR_SIZE)
                remaining = ent.size
                with dest.open("wb") as out:
                    while remaining > 0:
                        chunk = f.read(min(remaining, 1024 * 1024))
                        if not chunk:
                            break
                        out.write(chunk)
                        remaining -= len(chunk)
            manifest_files.append(
                {
                    "path": ent.path,
                    "size": ent.size,
                    "lbn": ent.lba,
                }
            )

    if write_manifest is not None:
        write_manifest.parent.mkdir(parents=True, exist_ok=True)
        write_manifest.write_text(
            json.dumps({"files": manifest_files}, indent=2) + "\n",
            encoding="utf-8",
        )

    return entries


def write_webfs_manifest(disc_dir: Path, out_manifest: Path) -> int:
    """Write line-based WebFs manifest ('D <path>' / 'F <size> <path>')."""
    lines: list[str] = []
    for item in sorted(disc_dir.rglob("*")):
        rel = item.relative_to(disc_dir).as_posix()
        if item.is_dir():
            lines.append(f"D {rel}")
        elif item.is_file():
            lines.append(f"F {item.stat().st_size} {rel}")
    out_manifest.parent.mkdir(parents=True, exist_ok=True)
    out_manifest.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    return len(lines)
