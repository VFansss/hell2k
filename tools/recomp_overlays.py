"""Clean-room MIT AOT overlay generator for WTF: Work Time Fun (ULUS-10172).

SPDX-License-Identifier: MIT
Pure Python 3 stdlib — extracts all 50 MWo3 overlays (b*_ol_rel.bin.p) from
data_en.pkh / data_en.pkb, wraps each pre-linked code payload at 0x09F19200
into a minimal 32-bit MIPS ELF, runs psp_recomp --auto --namespace ov_<id>,
and emits work/generated/overlays/overlay_table.cpp with O(1) entry bitsets.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import gzip
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rpk_extract  # noqa: E402

OVERLAY_LOAD_BASE = 0x09F19200
UNIT_SPAN_BYTES = 16384
REGISTER_RE = re.compile(r"runtime\.register_function\(0x([0-9A-Fa-f]+)u,\s*&(recomp_unit_\d+)")


def make_minimal_mips_elf(code: bytes, vaddr: int) -> bytes:
    """Wrap pre-linked MIPS machine code into a minimal ET_EXEC ELF32 for psp_recomp."""
    ehdr_sz, phdr_sz, shdr_sz, code_off = 52, 32, 40, 0x100
    shstr = b"\x00.text\x00.shstrtab\x00"
    shstr_off = (code_off + len(code) + 15) & ~15
    shdr_off = (shstr_off + len(shstr) + 15) & ~15
    ehdr = struct.pack(
        "<16sHHIIIIIHHHHHH",
        b"\x7fELF\x01\x01\x01" + b"\x00" * 9,
        2,  # ET_EXEC
        8,  # EM_MIPS
        1,
        vaddr,
        ehdr_sz,
        shdr_off,
        0,
        ehdr_sz,
        phdr_sz,
        1,
        shdr_sz,
        3,
        2,
    )
    phdr = struct.pack("<IIIIIIII", 1, code_off, vaddr, vaddr, len(code), len(code), 5, 0x10)
    sh0 = struct.pack("<IIIIIIIIII", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    sh_text = struct.pack("<IIIIIIIIII", 1, 1, 6, vaddr, code_off, len(code), 0, 0, 4, 0)
    sh_str = struct.pack("<IIIIIIIIII", 7, 3, 0, 0, shstr_off, len(shstr), 0, 0, 1, 0)
    buf = bytearray(shdr_off + 3 * shdr_sz)
    buf[0:ehdr_sz] = ehdr
    buf[ehdr_sz : ehdr_sz + phdr_sz] = phdr
    buf[code_off : code_off + len(code)] = code
    buf[shstr_off : shstr_off + len(shstr)] = shstr
    buf[shdr_off : shdr_off + shdr_sz] = sh0
    buf[shdr_off + shdr_sz : shdr_off + 2 * shdr_sz] = sh_text
    buf[shdr_off + 2 * shdr_sz : shdr_off + 3 * shdr_sz] = sh_str
    return bytes(buf)


def fnv1a_256_words(code: bytes) -> int:
    """Compute the 256-byte (64-word LE) FNV-1a hash matching WtfHooks::active_overlay_hash."""
    h = 14695981039346656037
    padded = code[:256].ljust(256, b"\x00")
    for off in range(0, 256, 4):
        word = struct.unpack_from("<I", padded, off)[0]
        h ^= word
        h = (h * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h


def _recomp_one(
    recomp_exe: Path,
    out_root: Path,
    tmp_dir: Path,
    ov_id: str,
    code: bytes,
    load_addr: int,
) -> dict:
    ns = f"ov_{ov_id}"
    elf_path = tmp_dir / f"{ov_id}.elf"
    ov_dir = out_root / ns
    ov_dir.mkdir(parents=True, exist_ok=True)
    elf_path.write_bytes(make_minimal_mips_elf(code, load_addr))
    res = subprocess.run(
        [
            str(recomp_exe),
            str(elf_path),
            "--auto",
            str(ov_dir),
            hex(load_addr),
            str(UNIT_SPAN_BYTES),
            "--namespace",
            ns,
        ],
        capture_output=True,
        text=True,
    )
    if res.returncode != 0:
        raise RuntimeError(f"psp_recomp failed for {ov_id}: {(res.stderr or res.stdout).strip()}")

    pcs: list[int] = []
    unit_names: list[str] = []
    for unit_cpp in sorted(ov_dir.glob("generated_unit_*.cpp")):
        unit_text = unit_cpp.read_text(encoding="utf-8", errors="ignore")
        unit_names.append(unit_cpp.stem.replace("generated_", "recomp_"))
        for m in REGISTER_RE.finditer(unit_text):
            pcs.append(int(m.group(1), 16))
    # Remove generated_registry.cpp (we dispatch via overlay_table.cpp instead of global register_generated_functions).
    reg_cpp = ov_dir / "generated_registry.cpp"
    if reg_cpp.is_file():
        reg_cpp.unlink()

    max_idx = max(((pc - load_addr) >> 2) for pc in pcs) if pcs else 0
    word_count = (max_idx // 64) + 1
    bits = [0] * word_count
    for pc in pcs:
        if pc >= load_addr and ((pc - load_addr) & 3) == 0:
            idx = (pc - load_addr) >> 2
            bits[idx // 64] |= 1 << (idx % 64)

    return {
        "id": ov_id,
        "ns": ns,
        "hash": fnv1a_256_words(code),
        "code_size": len(code),
        "entry_count": len(pcs),
        "units": unit_names,
        "bits": bits,
    }


def generate_overlays(
    disc_dir: Path,
    recomp_exe: Path,
    out_root: Path,
    clean: bool = False,
    jobs: int | None = None,
) -> list[dict]:
    pkh = disc_dir / "PSP_GAME" / "USRDIR" / "data_en.pkh"
    pkb = disc_dir / "PSP_GAME" / "USRDIR" / "data_en.pkb"
    if not pkh.is_file() or not pkb.is_file():
        raise FileNotFoundError(f"Missing data_en.pkh/pkb in {disc_dir}")

    if clean and out_root.exists():
        shutil.rmtree(out_root)
    out_root.mkdir(parents=True, exist_ok=True)

    entries = [e for e in rpk_extract.parse_rpk_index(pkh.read_bytes()) if "_ol_rel" in e.name]
    tasks: list[tuple[str, bytes, int]] = []
    with open(pkb, "rb") as f:
        for e in entries:
            f.seek(e.byte_offset)
            comp = f.read(e.size)
            raw = gzip.decompress(comp) if comp[:2] == b"\x1f\x8b" else comp
            magic, _oid, load_addr, code_sz, _bss_sz = struct.unpack_from("<4sIIII", raw, 0)
            if magic != rpk_extract.MWO3_MAGIC or load_addr != OVERLAY_LOAD_BASE:
                continue
            ov_id = Path(e.name).name.split("_ol_rel")[0]
            tasks.append((ov_id, raw[64 : 64 + code_sz], load_addr))

    max_workers = jobs or max(1, min(os.cpu_count() or 4, 8))
    results: list[dict] = []
    with tempfile.TemporaryDirectory() as td:
        tmp_dir = Path(td)
        with concurrent.futures.ThreadPoolExecutor(max_workers=max_workers) as pool:
            futs = [
                pool.submit(_recomp_one, recomp_exe, out_root, tmp_dir, ov_id, code, load_addr)
                for ov_id, code, load_addr in tasks
            ]
            for fut in concurrent.futures.as_completed(futs):
                results.append(fut.result())

    results.sort(key=lambda r: r["id"])
    write_overlay_table(out_root / "overlay_table.cpp", results)
    return results


def write_overlay_table(path: Path, results: list[dict]) -> None:
    lines: list[str] = [
        "// Auto-generated by tools/recomp_overlays.py — DO NOT COMMIT.",
        '#include "overlay_dispatch.hpp"',
        "",
        "namespace psprecomp {",
    ]
    for r in results:
        decls = " ".join(f"void {u}(Runtime &, AllegrexContext &);" for u in r["units"])
        lines.append(f"namespace {r['ns']} {{ {decls} }}")
    lines.append("} // namespace psprecomp")
    lines.append("")
    lines.append("namespace hell2k {")
    lines.append("namespace {")
    for r in results:
        words = ", ".join(f"0x{w:016X}ull" for w in r["bits"])
        lines.append(f"static const std::uint64_t kBits_{r['id']}[] = {{{words}}};")
        fns = ", ".join(f"&psprecomp::{r['ns']}::{u}" for u in r["units"])
        lines.append(f"static const psprecomp::Runtime::RecompiledFunction kUnits_{r['id']}[] = {{{fns}}};")
    lines.append("static const OverlayAotEntry kOverlayEntries[] = {")
    for r in results:
        lines.append(
            f'    {{"{r["id"]}", 0x{r["hash"]:016X}ull, {r["code_size"]}u, '
            f"kUnits_{r['id']}, {len(r['units'])}u, kBits_{r['id']}, {len(r['bits'])}u}},"
        )
    lines.append("};")
    lines.append("} // namespace")
    lines.append("")
    lines.append("const OverlayAotEntry *overlay_aot_entries(std::size_t &count_out) noexcept {")
    lines.append(f"    count_out = {len(results)}u;")
    lines.append("    return kOverlayEntries;")
    lines.append("}")
    lines.append("} // namespace hell2k")
    lines.append("")
    path.write_text("\n".join(lines), encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate AOT C++ units for all 50 WTF overlays.")
    ap.add_argument("--disc", type=Path, default=Path("work/disc"))
    ap.add_argument("--recomp", type=Path, default=Path("work/build-tools/psp_recomp.exe"))
    ap.add_argument("--out", type=Path, default=Path("work/generated/overlays"))
    ap.add_argument("--clean", action="store_true")
    ap.add_argument("-j", "--jobs", type=int, default=None)
    args = ap.parse_args()
    results = generate_overlays(args.disc, args.recomp.resolve(), args.out, clean=args.clean, jobs=args.jobs)
    total_entries = sum(r["entry_count"] for r in results)
    print(f"[recomp_overlays] Generated {len(results)} AOT overlays ({total_entries} entry points) -> {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
