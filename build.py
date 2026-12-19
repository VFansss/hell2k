#!/usr/bin/env python3
"""Cross-platform build, test, and dev orchestrator for hell2k.

Stdlib-only Python 3. Runs natively on Windows, macOS, and Linux (zero WSL2).
"""

from __future__ import annotations

import argparse
import http.server
import mimetypes
import os
import platform
import shutil
import socketserver
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
WORK_DIR = ROOT / "work"
FRAMEWORK_DIR = WORK_DIR / "framework"
TOOLS_BUILD_DIR = WORK_DIR / "build-tools"
DISC_DIR = WORK_DIR / "disc"
GENERATED_DIR = WORK_DIR / "generated" / "hell2k"
BUILD_DIR = ROOT / "build"

PSPRECOMP_URL = "https://github.com/jessicanataliagta/PSPRecomp.git"
PSPRECOMP_COMMIT = "f6e7d41"
DEFAULT_ISO_CANDIDATES = [
    ROOT / ".references" / "game iso" / "WTF - Work Time Fun (USA).iso",
    WORK_DIR / "WTF - Work Time Fun (USA).iso",
]


def find_emsdk_dir() -> Path | None:
    """Locate a native Emscripten SDK installation without relying on WSL2."""
    env_emsdk = os.environ.get("EMSDK")
    candidates: list[Path] = []
    if env_emsdk:
        candidates.append(Path(env_emsdk))
    home = Path.home()
    candidates.extend(
        [
            home / "tools" / "emsdk",
            home / "emsdk",
            Path("C:/emsdk"),
            Path("/opt/emsdk"),
        ]
    )
    for cand in candidates:
        em_dir = cand / "upstream" / "emscripten"
        if any((em_dir / exe).is_file() for exe in ("emcc.exe", "emcc.bat", "emcc")):
            return cand
    return None


def emsdk_env() -> dict[str, str]:
    """Return an environment dictionary with Emscripten on PATH."""
    env = os.environ.copy()
    if shutil.which("emcc"):
        return env
    emsdk = find_emsdk_dir()
    if emsdk is None:
        raise RuntimeError(
            "Emscripten (emcc) not found. Install emsdk or set EMSDK environment variable."
        )
    em_dir = emsdk / "upstream" / "emscripten"
    bin_dir = emsdk / "upstream" / "bin"
    env["EMSDK"] = str(emsdk)
    env["EM_CONFIG"] = str(emsdk / ".emscripten")
    env["PATH"] = os.pathsep.join([str(emsdk), str(em_dir), str(bin_dir), env.get("PATH", "")])
    return env


def run(cmd: list[str], *, cwd: Path = ROOT, env: dict[str, str] | None = None) -> None:
    print(f">>> {' '.join(cmd)}")
    subprocess.run(cmd, cwd=cwd, env=env, check=True)


def find_default_iso(explicit: str | None) -> Path:
    if explicit:
        p = Path(explicit)
        if not p.is_file():
            raise FileNotFoundError(f"ISO not found: {p}")
        return p
    for cand in DEFAULT_ISO_CANDIDATES:
        if cand.is_file():
            return cand
    raise FileNotFoundError(
        "No WTF ISO found. Pass --iso <path> to your legal copy of WTF: Work Time Fun (USA)."
    )


def cmd_info(_args: argparse.Namespace) -> int:
    print(f"hell2k workspace: {ROOT}")
    print(f"Host OS:          {platform.system()} {platform.release()} ({platform.machine()})")
    print(f"Python:           {sys.version.split()[0]}")
    for tool in ("git", "cmake", "ninja", "g++", "clang++", "cl", "node", "bun"):
        path = shutil.which(tool)
        print(f"  {tool:<10} {'OK -> ' + path if path else 'missing'}")
    emsdk = find_emsdk_dir()
    emcc = shutil.which("emcc")
    if emcc:
        print(f"  {'emcc':<10} OK -> {emcc}")
    elif emsdk:
        print(f"  {'emcc':<10} OK (emsdk) -> {emsdk}")
    else:
        print(f"  {'emcc':<10} missing")
    print(f"  framework: {'ready' if (FRAMEWORK_DIR / '.git').exists() else 'not set up (run py build.py setup)'}")
    print(f"  disc/BOOT: {'ready' if (DISC_DIR / 'PSP_GAME' / 'SYSDIR' / 'BOOT.BIN').is_file() else 'not extracted'}")
    return 0


def cmd_publish_check(_args: argparse.Namespace) -> int:
    sys.path.insert(0, str(ROOT / "tools"))
    import publish_check  # type: ignore[import-not-found]

    return publish_check.main([])


def cmd_setup(args: argparse.Namespace) -> int:
    WORK_DIR.mkdir(parents=True, exist_ok=True)
    patches_dir = ROOT / "patches"
    if not patches_dir.is_dir():
        ref_patches = ROOT / ".references" / "psp-web-recomp" / "patches"
        if ref_patches.is_dir():
            patches_dir = ref_patches
        else:
            raise FileNotFoundError("Cannot locate PSPRecomp patches directory.")

    if not (FRAMEWORK_DIR / ".git").exists():
        run(["git", "clone", PSPRECOMP_URL, str(FRAMEWORK_DIR)])
        run(["git", "checkout", "-b", "hell2k", PSPRECOMP_COMMIT], cwd=FRAMEWORK_DIR)
        patch_files = sorted(patches_dir.glob("*.patch"))
        if not patch_files:
            raise FileNotFoundError(f"No *.patch files found in {patches_dir}")
        run(
            [
                "git",
                "-c",
                "user.name=hell2k-setup",
                "-c",
                "user.email=setup@localhost",
                "am",
                "--3way",
                *[str(p) for p in patch_files],
            ],
            cwd=FRAMEWORK_DIR,
        )
    else:
        print(f"PSPRecomp framework already present at {FRAMEWORK_DIR}")

    if not args.no_tools:
        run(
            [
                "cmake",
                "-S",
                str(FRAMEWORK_DIR),
                "-B",
                str(TOOLS_BUILD_DIR),
                "-G",
                "Ninja",
                "-DCMAKE_BUILD_TYPE=Release",
            ]
        )
        run(
            [
                "cmake",
                "--build",
                str(TOOLS_BUILD_DIR),
                "--target",
                "psp_analyze",
                "psp_codegen",
            ]
        )
    print("Setup complete.")
    return 0


def cmd_extract(args: argparse.Namespace) -> int:
    sys.path.insert(0, str(ROOT / "tools"))
    import iso_extract  # type: ignore[import-not-found]

    iso_path = find_default_iso(args.iso)
    manifest = WORK_DIR / "disc_manifest.json"
    entries = iso_extract.extract_iso(iso_path, DISC_DIR, write_manifest=manifest)
    boot = DISC_DIR / "PSP_GAME" / "SYSDIR" / "BOOT.BIN"
    print(f"Extracted {len(entries)} ISO entries to {DISC_DIR}")
    print(f"BOOT.BIN: {boot} ({boot.stat().st_size} bytes)")
    return 0


def cmd_recomp(args: argparse.Namespace) -> int:
    exe_suffix = ".exe" if os.name == "nt" else ""
    codegen = TOOLS_BUILD_DIR / f"psp_codegen{exe_suffix}"
    if not codegen.is_file():
        raise FileNotFoundError(f"Missing {codegen}; run 'py build.py setup' first.")
    boot = Path(args.elf) if args.elf else DISC_DIR / "PSP_GAME" / "SYSDIR" / "BOOT.BIN"
    if not boot.is_file():
        raise FileNotFoundError(f"Missing {boot}; run 'py build.py extract' first.")
    GENERATED_DIR.mkdir(parents=True, exist_ok=True)
    # hell2k BOOT.BIN is ET_EXEC at 0x08900000; pass load base 0x08900000 and unit span 64.
    run(
        [
            str(codegen),
            str(boot),
            "--auto",
            str(GENERATED_DIR),
            "0x08900000",
            str(args.unit_span),
        ]
    )
    return 0


def cmd_test(_args: argparse.Namespace) -> int:
    # 1. Legal hygiene check
    rc = cmd_publish_check(argparse.Namespace())
    if rc != 0:
        return rc
    # 2. Python unit / regression tests
    run([sys.executable, "-m", "unittest", "discover", "-s", "tests", "-p", "test_*.py", "-v"])
    # 3. Native C++ regression tests if built
    exe_suffix = ".exe" if os.name == "nt" else ""
    cpp_test = BUILD_DIR / "native" / f"hell2k_tests{exe_suffix}"
    if cpp_test.is_file():
        run([str(cpp_test)])
    return 0


class _CoiRangeHandler(http.server.SimpleHTTPRequestHandler):
    """Static file server with COOP/COEP headers (SharedArrayBuffer) and HTTP Range."""

    def end_headers(self) -> None:
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cross-Origin-Resource-Policy", "cross-origin")
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def send_head(self):  # type: ignore[override]
        range_hdr = self.headers.get("Range")
        if not range_hdr or not range_hdr.startswith("bytes="):
            return super().send_head()
        path = self.translate_path(self.path)
        if not os.path.isfile(path):
            return super().send_head()
        size = os.path.getsize(path)
        spec = range_hdr[6:].split(",")[0].strip()
        start_s, end_s = spec.split("-", 1)
        start = int(start_s) if start_s else 0
        end = int(end_s) if end_s else size - 1
        end = min(end, size - 1)
        if start > end or start >= size:
            self.send_error(416, "Requested Range Not Satisfiable")
            return None
        length = end - start + 1
        ctype = self.guess_type(path)
        f = open(path, "rb")
        f.seek(start)
        self.send_response(206)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Range", f"bytes {start}-{end}/{size}")
        self.send_header("Content-Length", str(length))
        self.end_headers()
        self._range_remaining = length
        return f

    def copyfile(self, source, outputfile) -> None:  # type: ignore[override]
        remaining = getattr(self, "_range_remaining", None)
        if remaining is None:
            super().copyfile(source, outputfile)
            return
        while remaining > 0:
            chunk = source.read(min(remaining, 64 * 1024))
            if not chunk:
                break
            outputfile.write(chunk)
            remaining -= len(chunk)
        self._range_remaining = None


def cmd_serve(args: argparse.Namespace) -> int:
    serve_dir = Path(args.dir).resolve()
    if not serve_dir.is_dir():
        raise FileNotFoundError(f"Directory does not exist: {serve_dir}")
    mimetypes.add_type("application/wasm", ".wasm")
    mimetypes.add_type("application/javascript", ".mjs")
    host = "0.0.0.0" if args.lan else "127.0.0.1"

    class Handler(_CoiRangeHandler):
        def __init__(self, *a, **kw):
            super().__init__(*a, directory=str(serve_dir), **kw)

    socketserver.ThreadingTCPServer.allow_reuse_address = True
    with socketserver.ThreadingTCPServer((host, args.port), Handler) as httpd:
        print(f"Serving {serve_dir} at http://{host}:{args.port}/ (COOP/COEP + Range enabled)")
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            print("\nStopped.")
    return 0


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(prog="build.py", description="hell2k cross-platform build orchestrator")
    sub = p.add_subparsers(dest="command", required=True)

    sub.add_parser("info", help="Show detected native toolchain and workspace state")
    sub.add_parser("publish-check", help="Verify zero copyrighted game data or generated C++ in repo")

    p_setup = sub.add_parser("setup", help="Clone PSPRecomp, apply patches, and build native tools")
    p_setup.add_argument("--no-tools", action="store_true", help="Skip compiling psp_analyze / psp_codegen")

    p_ext = sub.add_parser("extract", help="Extract WTF ISO into local gitignored work/disc/")
    p_ext.add_argument("--iso", help="Path to WTF: Work Time Fun (USA) ISO")

    p_rec = sub.add_parser("recomp", help="Run psp_codegen on work/disc BOOT.BIN")
    p_rec.add_argument("--elf", help="Override ELF path")
    p_rec.add_argument("--unit-span", type=int, default=64, help="Functions per generated C++ unit")

    sub.add_parser("test", help="Run publish-check and all unit/regression test suites")

    p_srv = sub.add_parser("serve", help="Serve a web build with COOP/COEP + HTTP Range headers")
    p_srv.add_argument("--dir", default=str(BUILD_DIR / "web-interp"), help="Directory to serve")
    p_srv.add_argument("--port", type=int, default=8080, help="HTTP port")
    p_srv.add_argument("--lan", action="store_true", help="Bind 0.0.0.0 for LAN / mobile testing")

    return p


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    dispatch = {
        "info": cmd_info,
        "publish-check": cmd_publish_check,
        "setup": cmd_setup,
        "extract": cmd_extract,
        "recomp": cmd_recomp,
        "test": cmd_test,
        "serve": cmd_serve,
    }
    return dispatch[args.command](args)


if __name__ == "__main__":
    raise SystemExit(main())
