"""Clean-room MIT headless playtest & screenshot runner for hell2k.

SPDX-License-Identifier: MIT
Wraps hell2k_headless_interp / hell2k_headless_aot to run scripted inputs,
capture profiling logs, and convert PPM frame dumps to PNG (stdlib-only).
"""

from __future__ import annotations

import argparse
import glob
import os
import struct
import subprocess
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def ppm_to_png(src: Path, dst: Path) -> None:
    data = src.read_bytes()
    p1 = data.index(b"\n")
    p2 = data.index(b"\n", p1 + 1)
    p3 = data.index(b"\n", p2 + 1)
    w, h = map(int, data[p1 + 1 : p2].split())
    rgb = data[p3 + 1 :]
    raw = b"".join(b"\x00" + rgb[y * w * 3 : (y + 1) * w * 3] for y in range(h))

    def chunk(tag: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body) & 0xFFFFFFFF)

    png = (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(raw, 6))
        + chunk(b"IEND", b"")
    )
    dst.write_bytes(png)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Run hell2k headless playtest and convert screenshots to PNG")
    parser.add_argument("--frames", type=int, default=600)
    parser.add_argument("--dump-every", type=int, default=120)
    parser.add_argument("--out-dir", type=Path, default=ROOT / "work" / "shots")
    parser.add_argument("--prefix", default="run")
    parser.add_argument("--ms", type=Path, default=ROOT / "work" / "ms0")
    parser.add_argument("--press", action="append", default=[], help="frame:hex_buttons:length")
    parser.add_argument("--wav", type=Path, default=None)
    parser.add_argument("--aot", action="store_true", help="Use hell2k_headless_aot if built")
    args = parser.parse_args(argv)

    exe_name = "hell2k_headless_aot.exe" if args.aot else "hell2k_headless_interp.exe"
    if os.name != "nt":
        exe_name = exe_name.removesuffix(".exe")
    exe = ROOT / "build" / "win-x64-headless" / exe_name
    if not exe.is_file():
        exe = ROOT / "build" / "native" / exe_name
    if not exe.is_file():
        print(f"[headless_test] missing {exe}; run 'py build.py build win-x64-headless' first", file=sys.stderr)
        return 1

    args.out_dir.mkdir(parents=True, exist_ok=True)
    dump_base = args.out_dir / f"{args.prefix}.ppm"
    cmd = [
        str(exe),
        str(ROOT / "work" / "disc" / "PSP_GAME" / "SYSDIR" / "BOOT.BIN"),
        "--disc",
        str(ROOT / "work" / "disc"),
        "--ms",
        str(args.ms),
        "--frames",
        str(args.frames),
        "--dump",
        str(dump_base),
        "--dump-every",
        str(args.dump_every),
    ]
    for p in args.press:
        cmd.extend(["--press", p])
    if args.wav:
        cmd.extend(["--wav", str(args.wav)])

    proc = subprocess.run(cmd, cwd=ROOT)
    for ppm in sorted(glob.glob(str(args.out_dir / f"{args.prefix}.ppm*.ppm"))):
        src = Path(ppm)
        stem = src.name.replace(".ppm.", "_").removesuffix(".ppm")
        dst = args.out_dir / f"{stem}.png"
        ppm_to_png(src, dst)
        src.unlink(missing_ok=True)
    if dump_base.is_file():
        ppm_to_png(dump_base, args.out_dir / f"{args.prefix}_final.png")
        dump_base.unlink(missing_ok=True)
    return proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
