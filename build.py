#!/usr/bin/env python3
"""hell2k cross-platform orchestrator: build, test, and serve (Python 3 stdlib only, zero WSL2).

With no arguments it opens an interactive console menu; every entry is also a CLI subcommand:

  py build.py dev [--lan] [--mode interp|aot]       Vite dev server (COOP/COEP)
  py build.py serve [--lan] [--mode interp|aot]     Python HTTP server (COOP/COEP + HTTP Range)
  py build.py build [native|web-interp|web-aot|all] Build native headless/tests or Emscripten WASM
  py build.py test                                  Run publish-check + Python & C++ regression tests
  py build.py setup                                 Clone PSPRecomp, apply patches, build tools, npm install
  py build.py extract [--iso path]                  Extract WTF ISO into gitignored work/disc/
  py build.py recomp [--clean]                      Run psp_recomp AOT codegen into work/generated/
  py build.py publish-check                         Verify zero copyrighted game data in repo
  py build.py info                                  Detected tools, versions, and network addresses

--lan binds 0.0.0.0 and prints LAN + Tailscale addresses so phones, tablets, and other PCs can join.
Ctrl+C stops everything started by this script.
"""

from __future__ import annotations

import argparse
import http.server
import json
import mimetypes
import os
import platform
import re
import shutil
import socket
import subprocess
import sys
import threading
import time
from pathlib import Path
from typing import Callable, Sequence

ROOT = Path(__file__).resolve().parent
WORK_DIR = ROOT / "work"
FRAMEWORK_DIR = WORK_DIR / "framework"
TOOLS_BUILD_DIR = WORK_DIR / "build-tools"
DISC_DIR = WORK_DIR / "disc"
GENERATED_DIR = WORK_DIR / "generated" / "hell2k"
BUILD_DIR = ROOT / "build"

DEV_PORT = 5173
SERVE_PORT = 8080

PSPRECOMP_URL = "https://github.com/jessicanataliagta/PSPRecomp.git"
PSPRECOMP_COMMIT = "f6e7d41"
DEFAULT_ISO_CANDIDATES = [
    ROOT / ".references" / "game iso" / "WTF - Work Time Fun (USA).iso",
    WORK_DIR / "WTF - Work Time Fun (USA).iso",
]


class ToolError(RuntimeError):
    """A required tool or artifact is missing or failed; message explains how to fix it."""


# ---- tools & environment -------------------------------------------------------------------

def tool(name: str) -> str:
    found = shutil.which(name)
    if found:
        return found
    hints = {
        "git": "install Git (https://git-scm.com)",
        "cmake": "install CMake 3.24+",
        "ninja": "install Ninja",
        "npm": "install Node.js (https://nodejs.org)",
        "npx": "install Node.js (https://nodejs.org)",
        "bun": "install Bun (https://bun.sh)",
    }
    raise ToolError(f"'{name}' not found: {hints.get(name, 'install it and retry')}")


def version_of(name: str) -> str:
    path = shutil.which(name)
    if not path:
        return "missing"
    try:
        out = subprocess.run([path, "--version"], capture_output=True, text=True, timeout=15)
        lines = (out.stdout or out.stderr).strip().splitlines()
        return lines[0] if lines else "?"
    except (OSError, subprocess.TimeoutExpired):
        return "?"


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


def find_android_sdk() -> Path | None:
    """Locate Android SDK from ANDROID_HOME / ANDROID_SDK_ROOT or standard paths."""
    for var in ("ANDROID_HOME", "ANDROID_SDK_ROOT"):
        val = os.environ.get(var)
        if val and Path(val).is_dir():
            return Path(val)
    home = Path.home()
    candidates = [
        home / "tools" / "android-sdk",
        home / "Android" / "Sdk",
        home / "Library" / "Android" / "sdk",
    ]
    local_app = os.environ.get("LOCALAPPDATA")
    if local_app:
        candidates.append(Path(local_app) / "Android" / "Sdk")
    for cand in candidates:
        if cand.is_dir():
            return cand
    return None


def emsdk_env() -> dict[str, str]:
    env = os.environ.copy()
    if shutil.which("emcc"):
        return env
    emsdk = find_emsdk_dir()
    if emsdk is None:
        raise ToolError("Emscripten (emcc) not found. Install emsdk or set EMSDK.")
    em_dir = emsdk / "upstream" / "emscripten"
    bin_dir = emsdk / "upstream" / "bin"
    env["EMSDK"] = str(emsdk)
    env["EM_CONFIG"] = str(emsdk / ".emscripten")
    env["PATH"] = os.pathsep.join([str(emsdk), str(em_dir), str(bin_dir), env.get("PATH", "")])
    return env


def run(cmd: Sequence[str], *, cwd: Path = ROOT, env: dict[str, str] | None = None) -> None:
    rel = cwd.relative_to(ROOT) if cwd != ROOT and cwd.is_relative_to(ROOT) else cwd
    print(f"[build.py] {' '.join(cmd)}  ({rel})", flush=True)
    res = subprocess.run(list(cmd), cwd=cwd, env=env)
    if res.returncode != 0:
        raise ToolError(f"failed (exit {res.returncode}): {' '.join(cmd)}")


def find_default_iso(explicit: str | None) -> Path:
    if explicit:
        p = Path(explicit)
        if not p.is_file():
            raise ToolError(f"ISO not found: {p}")
        return p
    for cand in DEFAULT_ISO_CANDIDATES:
        if cand.is_file():
            return cand
    raise ToolError(
        "No WTF ISO found. Pass --iso <path> to your legal copy of WTF: Work Time Fun (USA)."
    )


# ---- network addresses & ports (open-oca style) --------------------------------------------

def lan_addresses() -> list[str]:
    """This machine's IPv4 addresses on local networks (excluding loopback)."""
    found: list[str] = []
    try:
        for info in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET):
            ip = str(info[4][0])
            if not ip.startswith("127.") and ip not in found:
                found.append(ip)
    except OSError:
        pass
    return found


def tailscale_names() -> list[str]:
    """Tailscale MagicDNS name and IPv4 if Tailscale is installed and active."""
    exe = shutil.which("tailscale")
    if not exe:
        return []
    names: list[str] = []
    try:
        status = subprocess.run([exe, "status", "--json"], capture_output=True, text=True, timeout=8)
        if status.returncode == 0:
            me = json.loads(status.stdout).get("Self", {})
            dns = str(me.get("DNSName", "")).rstrip(".")
            if dns:
                names.append(dns)
            names += [ip for ip in me.get("TailscaleIPs", []) if ":" not in ip]
    except (OSError, subprocess.TimeoutExpired, ValueError):
        pass
    return names


def page_urls(port: int, lan: bool, query: str = "", https: bool = False) -> list[str]:
    hosts = ["localhost"] + (tailscale_names() + lan_addresses() if lan else [])
    hosts = list(dict.fromkeys(hosts))
    scheme = "https" if https else "http"
    return [f"{scheme}://{h}:{port}/{query}" for h in hosts]


def port_free(port: int) -> bool:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as sock:
        if os.name == "nt":
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)  # type: ignore[attr-defined]
        try:
            sock.bind(("0.0.0.0", port))
            return True
        except OSError:
            return False


def need_ports(*ports: int) -> None:
    busy = [p for p in ports if not port_free(p)]
    if busy:
        names = {DEV_PORT: "Vite", SERVE_PORT: "HTTP server"}
        which = ", ".join(f"{p} ({names.get(p, 'server')})" for p in busy)
        raise ToolError(
            f"port {which} already in use: stop the other server or pass --port <num>."
        )


# ---- process group & safe logging ----------------------------------------------------------

OUT = threading.Lock()


def say(text: str) -> None:
    with OUT:
        print(text, flush=True)


def print_urls(port: int, lan: bool, label: str, https: bool = False) -> None:
    urls = page_urls(port, lan, "?profile", https=https)
    lines = [
        "",
        "[build.py] ============================================================",
        f"[build.py] hell2k ({label}) is ready. Open:",
        *[f"    {u}" for u in urls],
    ]
    if lan and https:
        lines.extend(
            [
                "[build.py] HTTPS is enabled automatically for --lan so SharedArrayBuffer works on other devices.",
                "           Accept the self-signed certificate warning once in the browser.",
            ]
        )
    elif lan:
        lines.extend(
            [
                "[build.py] Note: browsers block SharedArrayBuffer on plain HTTP LAN IPs.",
                "           Use 'py build.py dev --lan' (HTTPS) to test from phones or other PCs.",
            ]
        )
    lines.extend(
        [
            "[build.py] Ctrl+C stops the server.",
            "[build.py] ============================================================",
            "",
        ]
    )
    say("\n".join(lines))


class Group:
    """Managed long-running subprocess group with clean Ctrl+C tree termination."""

    def __init__(self) -> None:
        self.procs: list[tuple[str, subprocess.Popen[str]]] = []

    def start(
        self,
        name: str,
        cmd: Sequence[str],
        cwd: Path = ROOT,
        env: dict[str, str] | None = None,
        on_line: Callable[[str], bool] | None = None,
    ) -> None:
        say(f"[build.py] starting {name}: {' '.join(cmd)}")
        proc = subprocess.Popen(
            list(cmd),
            cwd=cwd,
            env={**os.environ, "FORCE_COLOR": "1", **(env or {})},
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            bufsize=1,
        )
        self.procs.append((name, proc))

        def pump() -> None:
            for line in proc.stdout or []:
                line = line.rstrip("\r\n")
                if on_line is None or on_line(line):
                    say(line)

        threading.Thread(target=pump, daemon=True).start()

    def wait(self) -> int:
        try:
            while True:
                for name, proc in self.procs:
                    if proc.poll() is not None:
                        say(f"\n[build.py] {name} exited ({proc.returncode}).")
                        return proc.returncode or 1
                time.sleep(0.4)
        except KeyboardInterrupt:
            say("\n[build.py] stopping...")
            return 0
        finally:
            self.stop()

    def stop(self) -> None:
        for _, proc in self.procs:
            if proc.poll() is not None:
                continue
            if os.name == "nt":
                subprocess.run(["taskkill", "/PID", str(proc.pid), "/T", "/F"], capture_output=True)
            else:
                proc.terminate()
        for _, proc in self.procs:
            try:
                proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                proc.kill()


# ---- HTTP COOP/COEP + Range server ---------------------------------------------------------

class ExclusiveServer(http.server.ThreadingHTTPServer):
    allow_reuse_address = False


class _CoiRangeHandler(http.server.SimpleHTTPRequestHandler):
    """Static file server with COOP/COEP headers (SharedArrayBuffer) and HTTP Range."""

    def end_headers(self) -> None:
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cross-Origin-Resource-Policy", "cross-origin")
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def log_request(self, code: int | str = "-", size: int | str = "-") -> None:
        if str(code).startswith(("4", "5")):
            super().log_request(code, size)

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


# ---- web build helpers ---------------------------------------------------------------------

def resolve_web_dir(mode: str, explicit_dir: str | None = None) -> Path:
    if explicit_dir:
        return Path(explicit_dir).resolve()
    mapping = {"aot": "web-aot", "zero": "web-zero", "interp": "web-interp"}
    return (BUILD_DIR / mapping.get(mode, "web-interp")).resolve()


def prepare_web_preload() -> Path:
    sys.path.insert(0, str(ROOT / "tools"))
    import iso_extract  # type: ignore[import-not-found]

    boot = DISC_DIR / "PSP_GAME" / "SYSDIR" / "BOOT.BIN"
    if not boot.is_file():
        raise ToolError(f"Missing {boot}; run 'py build.py extract' first.")
    preload = WORK_DIR / "preload"
    (preload / "ms0").mkdir(parents=True, exist_ok=True)
    dst_eboot = preload / "EBOOT.BIN"
    if not dst_eboot.exists() or dst_eboot.stat().st_size != boot.stat().st_size:
        shutil.copy2(boot, dst_eboot)
    iso_extract.write_webfs_manifest(DISC_DIR, preload / "disc.manifest")
    return preload


def _link_disc_into_web_out(out_dir: Path) -> None:
    link = out_dir / "disc"
    if link.exists():
        return
    if os.name == "nt":
        subprocess.run(["cmd", "/c", "mklink", "/J", str(link), str(DISC_DIR)], check=True)
    else:
        os.symlink(DISC_DIR, link)


# ---- commands ------------------------------------------------------------------------------

def cmd_info(_args: argparse.Namespace) -> int:
    print(f"[build.py] hell2k workspace: {ROOT}")
    print(f"[build.py] Host OS:          {platform.system()} {platform.release()} ({platform.machine()})")
    print("[build.py] Tools:")
    print(f"    {'python':<10} {sys.version.split()[0]}")
    for name in ("git", "cmake", "ninja", "g++", "node", "npm", "bun", "tailscale"):
        print(f"    {name:<10} {version_of(name)}")
    emsdk = find_emsdk_dir()
    print(f"    {'emcc':<10} {shutil.which('emcc') or (f'emsdk -> {emsdk}' if emsdk else 'missing')}")
    android_sdk = find_android_sdk()
    print(f"    {'android':<10} {android_sdk if android_sdk else 'missing'}")
    print("[build.py] Networks:")
    print(f"    LAN        {', '.join(lan_addresses()) or '-'}")
    print(f"    Tailscale  {', '.join(tailscale_names()) or '-'}")
    print("[build.py] Local state (gitignored):")
    print(f"    framework  {'ready' if (FRAMEWORK_DIR / '.git').exists() else 'missing (run setup)'}")
    print(f"    disc/BOOT  {'ready' if (DISC_DIR / 'PSP_GAME' / 'SYSDIR' / 'BOOT.BIN').is_file() else 'missing (run extract)'}")
    print(f"    web-interp {'ready' if (BUILD_DIR / 'web-interp' / 'index.html').is_file() else 'not built'}")
    print(f"    web-aot    {'ready' if (BUILD_DIR / 'web-aot' / 'index.html').is_file() else 'not built'}")
    print(f"    vite       {'ready' if (ROOT / 'node_modules' / '.bin' / ('vite.cmd' if os.name == 'nt' else 'vite')).is_file() else 'not installed (run setup)'}")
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
            raise ToolError("Cannot locate PSPRecomp patches directory.")

    if not (FRAMEWORK_DIR / ".git").exists():
        run([tool("git"), "clone", PSPRECOMP_URL, str(FRAMEWORK_DIR)])
        run([tool("git"), "checkout", "-b", "hell2k", PSPRECOMP_COMMIT], cwd=FRAMEWORK_DIR)
        patch_files = sorted(patches_dir.glob("*.patch"))
        if not patch_files:
            raise ToolError(f"No *.patch files found in {patches_dir}")
        run(
            [
                tool("git"),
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
        print(f"[build.py] PSPRecomp framework already present at {FRAMEWORK_DIR}")

    if not args.no_tools:
        run(
            [
                tool("cmake"),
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
                tool("cmake"),
                "--build",
                str(TOOLS_BUILD_DIR),
                "--target",
                "psp_analyze",
                "psp_recomp",
            ]
        )

    if not args.no_web_deps and (ROOT / "package.json").is_file():
        if not (ROOT / "node_modules").is_dir():
            run([tool("npm"), "install"], cwd=ROOT)

    print("[build.py] Setup complete.")
    return 0


def cmd_extract(args: argparse.Namespace) -> int:
    sys.path.insert(0, str(ROOT / "tools"))
    import iso_extract  # type: ignore[import-not-found]

    iso_path = find_default_iso(args.iso)
    manifest = WORK_DIR / "disc_manifest.json"
    entries = iso_extract.extract_iso(iso_path, DISC_DIR, write_manifest=manifest)
    boot = DISC_DIR / "PSP_GAME" / "SYSDIR" / "BOOT.BIN"
    print(f"[build.py] Extracted {len(entries)} ISO entries to {DISC_DIR}")
    print(f"[build.py] BOOT.BIN: {boot} ({boot.stat().st_size} bytes)")
    return 0


def cmd_recomp(args: argparse.Namespace) -> int:
    exe_suffix = ".exe" if os.name == "nt" else ""
    codegen = TOOLS_BUILD_DIR / f"psp_recomp{exe_suffix}"
    if not codegen.is_file():
        raise ToolError(f"Missing {codegen}; run 'py build.py setup' first.")
    boot = Path(args.elf) if args.elf else DISC_DIR / "PSP_GAME" / "SYSDIR" / "BOOT.BIN"
    if not boot.is_file():
        raise ToolError(f"Missing {boot}; run 'py build.py extract' first.")
    if args.clean and GENERATED_DIR.exists():
        shutil.rmtree(GENERATED_DIR)
    GENERATED_DIR.mkdir(parents=True, exist_ok=True)
    run(
        [
            str(codegen),
            str(boot),
            "--auto",
            str(GENERATED_DIR),
            "0x08900000",
            args.unit_span,
        ]
    )
    if not getattr(args, "no_overlays", False):
        ov_script = ROOT / "tools" / "recomp_overlays.py"
        if ov_script.is_file() and (DISC_DIR / "PSP_GAME" / "USRDIR" / "data_en.pkh").is_file():
            ov_cmd = [
                sys.executable,
                str(ov_script),
                "--disc",
                str(DISC_DIR),
                "--recomp",
                str(codegen),
                "--out",
                str(WORK_DIR / "generated" / "overlays"),
            ]
            if args.clean:
                ov_cmd.append("--clean")
            run(ov_cmd)
    return 0


def cmd_build(args: argparse.Namespace) -> int:
    target = args.target
    if target in ("win-x64-headless", "native", "all"):
        run([tool("cmake"), "--preset", "win-x64-headless"])
        build_args = [tool("cmake"), "--build", str(BUILD_DIR / "win-x64-headless")]
        if args.jobs:
            build_args.extend(["-j", str(args.jobs)])
        run(build_args)

    has_local_aot = (WORK_DIR / "generated" / "hell2k" / "generated_registry.cpp").is_file()
    use_aot = (not getattr(args, "interp", False)) and (getattr(args, "aot", False) or has_local_aot)

    if target in ("win-x64", "native-sdl3", "desktop"):
        cfg_args = [tool("cmake"), "--preset", "win-x64"]
        cfg_args.append(f"-DHELL2K_PURE_INTERPRETER={'OFF' if use_aot else 'ON'}")
        say(f"[build.py] win-x64 mode: {'AOT static recomp + OpenGL 3.3' if use_aot else 'Pure interpreter + OpenGL 3.3'}")
        run(cfg_args)
        build_args = [tool("cmake"), "--build", str(BUILD_DIR / "win-x64"), "--target", "hell2k_sdl3"]
        if args.jobs:
            build_args.extend(["-j", str(args.jobs)])
        run(build_args)
        if getattr(args, "bundle_iso", False):
            disc_dir = WORK_DIR / "disc"
            boot_bin = disc_dir / "PSP_GAME" / "SYSDIR" / "BOOT.BIN"
            if not boot_bin.is_file():
                raise ToolError(f"Missing extracted disc at {boot_bin}. Run `py build.py extract` first.")
            priv_dir = BUILD_DIR / "win-x64-private"
            priv_dir.mkdir(parents=True, exist_ok=True)
            stale_exe = priv_dir / "hell2k_sdl3.exe"
            if stale_exe.is_file():
                stale_exe.unlink()
            for name in ("hell2k.exe", "SDL3.dll"):
                src = BUILD_DIR / "win-x64" / name
                if src.is_file():
                    shutil.copy2(src, priv_dir / name)
            if (ROOT / "config" / "controls.json").is_file():
                (priv_dir / "config").mkdir(exist_ok=True)
                shutil.copy2(ROOT / "config" / "controls.json", priv_dir / "config" / "controls.json")
            priv_disc = priv_dir / "game" / "disc"
            if not (priv_disc / "PSP_GAME" / "SYSDIR" / "BOOT.BIN").is_file():
                if priv_disc.exists():
                    shutil.rmtree(priv_disc)
                shutil.copytree(disc_dir, priv_disc)
            say(f"[build.py] Private Windows bundle ready at: {priv_dir}")

    if target == "android":
        sdk = find_android_sdk()
        if sdk is None:
            raise ToolError("Android SDK not found. Install Android SDK or set ANDROID_HOME.")
        gradlew = ROOT / "android" / ("gradlew.bat" if os.name == "nt" else "gradlew")
        if not gradlew.is_file():
            raise ToolError(f"Missing Gradle wrapper at {gradlew}")
        env = os.environ.copy()
        env["ANDROID_HOME"] = str(sdk)
        env["ANDROID_SDK_ROOT"] = str(sdk)
        gradle_task = "assembleRelease" if args.release else "assembleDebug"
        cmd = [str(gradlew), gradle_task]
        if args.abis:
            cmd.append(f"-Phell2k.abis={args.abis}")
        if use_aot:
            cmd.append("-Phell2k.aot=true")
        if getattr(args, "bundle_iso", False):
            disc_dir = WORK_DIR / "disc"
            boot_bin = disc_dir / "PSP_GAME" / "SYSDIR" / "BOOT.BIN"
            if not boot_bin.is_file():
                raise ToolError(f"Missing extracted disc at {boot_bin}. Run `py build.py extract` first.")
            stage_root = WORK_DIR / "android_bundled_assets"
            stage_disc = stage_root / "bundled_disc"
            if not (stage_disc / "PSP_GAME" / "SYSDIR" / "BOOT.BIN").is_file():
                if stage_disc.exists():
                    shutil.rmtree(stage_disc)
                shutil.copytree(disc_dir, stage_disc)
            cmd.append(f"-Phell2k.bundleAssetsDir={stage_root.resolve().as_posix()}")
        run(cmd, cwd=ROOT / "android", env=env)
        return 0

    if target in ("web-zero", "web-interp", "web-aot", "all"):
        env = emsdk_env()
        emcmake = shutil.which("emcmake", path=env["PATH"])
        if not emcmake:
            raise ToolError("emcmake not found in Emscripten PATH.")
        presets = ["web-zero", "web-interp", "web-aot"] if target == "all" else [target]
        for preset in presets:
            out_dir = BUILD_DIR / preset
            cfg_cmd = [emcmake, "cmake", "--preset", preset, "-G", "Ninja"]
            if preset != "web-zero":
                preload = prepare_web_preload()
                cfg_cmd.append(f"-DHELL2K_PRELOAD_DIR={preload.as_posix()}")
            run(cfg_cmd, env=env)
            build_args = [tool("cmake"), "--build", str(out_dir)]
            if args.jobs:
                build_args.extend(["-j", str(args.jobs)])
            run(build_args, env=env)
            if preset != "web-zero":
                _link_disc_into_web_out(out_dir)
    return 0


def cmd_test(_args: argparse.Namespace) -> int:
    rc = cmd_publish_check(argparse.Namespace())
    if rc != 0:
        return rc
    run([sys.executable, "-m", "unittest", "discover", "-s", "tests", "-p", "test_*.py", "-v"])
    exe_suffix = ".exe" if os.name == "nt" else ""
    cpp_test = BUILD_DIR / "win-x64-headless" / f"hell2k_tests{exe_suffix}"
    if not cpp_test.is_file():
        cpp_test = BUILD_DIR / "native" / f"hell2k_tests{exe_suffix}"
    if cpp_test.is_file():
        run([str(cpp_test)])
    if shutil.which("bun") and (ROOT / "server" / "tests").is_dir():
        run([tool("bun"), "test"], cwd=ROOT / "server")
    return 0


def cmd_dev(args: argparse.Namespace) -> int:
    """Host hell2k via Vite dev server (COOP/COEP headers, auto-HTTPS on --lan for other devices)."""
    web_dir = resolve_web_dir(args.mode, args.dir)
    if not (web_dir / "index.html").is_file():
        raise ToolError(
            f"{web_dir / 'index.html'} not found. Build it first with 'py build.py build web-{args.mode}'."
        )
    if not (ROOT / "node_modules").is_dir():
        run([tool("npm"), "install"], cwd=ROOT)
    need_ports(args.port)
    use_https = bool(args.https or args.lan)
    group = Group()
    vite_cmd = [
        tool("npx"),
        "vite",
        "--config",
        str(ROOT / "vite.config.mjs"),
        "--port",
        str(args.port),
        "--strictPort",
    ] + (["--host", "0.0.0.0"] if args.lan else [])

    def on_vite(line: str) -> bool:
        if "ready in" in line:
            threading.Timer(
                0.25, print_urls, (args.port, args.lan, f"Vite / web-{args.mode}", use_https)
            ).start()
        return True

    group.start(
        "vite",
        vite_cmd,
        cwd=ROOT,
        env={
            "HELL2K_WEB_DIR": str(web_dir),
            "HELL2K_DEV_PORT": str(args.port),
            "HELL2K_HTTPS": "1" if use_https else "0",
        },
        on_line=on_vite,
    )
    return group.wait()


def cmd_serve(args: argparse.Namespace) -> int:
    """Serve hell2k via stdlib Python HTTP server (COOP/COEP + HTTP Range, --lan for other devices)."""
    serve_dir = resolve_web_dir(args.mode, args.dir)
    if not (serve_dir / "index.html").is_file():
        raise ToolError(
            f"{serve_dir / 'index.html'} not found. Build it first with 'py build.py build web-{args.mode}'."
        )
    need_ports(args.port)
    mimetypes.add_type("application/wasm", ".wasm")
    mimetypes.add_type("application/javascript", ".mjs")
    host = "0.0.0.0" if args.lan else "127.0.0.1"

    class Handler(_CoiRangeHandler):
        def __init__(self, *a, **kw):
            super().__init__(*a, directory=str(serve_dir), **kw)

    with ExclusiveServer((host, args.port), Handler) as httpd:
        print_urls(args.port, args.lan, f"HTTP Range / web-{args.mode}")
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            say("\n[build.py] Stopped.")
    return 0


def cmd_run(args: argparse.Namespace) -> int:
    exe_suffix = ".exe" if os.name == "nt" else ""
    base = BUILD_DIR / ("win-x64-private" if args.private else "win-x64")
    exe = base / f"hell2k{exe_suffix}"
    if not exe.is_file():
        raise ToolError(f"{exe} not found. Build it first with 'py build.py build win-x64'.")
    cmd = [str(exe)]
    if args.debug:
        cmd.append("--debug")
    run(cmd, cwd=base if args.private else ROOT)
    return 0


# ---- release notes (direct commits since previous v* tag) ----------------------------------

RELEASE_NOTE_GROUPS: list[tuple[str, tuple[str, ...]]] = [
    ("Features", ("feat",)),
    ("Fixes", ("fix",)),
    ("Performance", ("perf",)),
    ("Refactoring", ("refactor",)),
    ("Documentation", ("docs",)),
    ("Maintenance", ("chore", "ci", "build", "test", "style")),
]

COMMIT_SUBJECT_RE = re.compile(r"^(?P<type>[a-z]+)(?:\((?P<scope>[^)]+)\))?(?P<breaking>!)?:\s*(?P<desc>.+)$")
PR_SUFFIX_RE = re.compile(r"\(#\d+\)\s*$")


def _git_lines(args: Sequence[str], cwd: Path = ROOT) -> list[str]:
    proc = subprocess.run(
        [tool("git"), *args],
        cwd=cwd,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    if proc.returncode != 0:
        return []
    return [line for line in proc.stdout.splitlines() if line.strip()]


def previous_release_tag(tag: str, cwd: Path = ROOT) -> str | None:
    """Return the most recent v* tag reachable from `tag` before `tag` itself."""
    is_prerelease = "-" in tag
    tags = _git_lines(["tag", "--list", "v*", "--merged", tag, "--sort=-v:refname"], cwd=cwd)
    for candidate in tags:
        if candidate == tag:
            continue
        if not is_prerelease and "-" in candidate:
            continue
        return candidate
    return None


def render_direct_commit_notes(commits: Sequence[tuple[str, str]]) -> str:
    """Group `(short_sha, subject)` pairs by Conventional Commit type into Markdown."""
    type_to_group: dict[str, str] = {}
    for group_name, prefixes in RELEASE_NOTE_GROUPS:
        for prefix in prefixes:
            type_to_group[prefix] = group_name

    grouped: dict[str, list[str]] = {name: [] for name, _ in RELEASE_NOTE_GROUPS}
    grouped["Other"] = []

    for sha, subject in commits:
        text = subject.strip()
        if not text or PR_SUFFIX_RE.search(text):
            continue
        match = COMMIT_SUBJECT_RE.match(text)
        if match:
            ctype = match.group("type")
            scope = match.group("scope")
            desc = match.group("desc").strip()
            group_name = type_to_group.get(ctype, "Other")
            bullet = f"- **{scope}:** {desc} (`{sha}`)" if scope else f"- {desc} (`{sha}`)"
        else:
            group_name = "Other"
            bullet = f"- {text} (`{sha}`)"
        grouped[group_name].append(bullet)

    sections: list[str] = []
    for group_name in [name for name, _ in RELEASE_NOTE_GROUPS] + ["Other"]:
        items = grouped[group_name]
        if not items:
            continue
        sections.append(f"#### {group_name}\n" + "\n".join(items))

    if not sections:
        return ""
    return "### Direct Commits\n\n" + "\n\n".join(sections)


def cmd_release_notes(args: argparse.Namespace) -> int:
    tag = args.tag
    prev = previous_release_tag(tag)
    rev_range = f"{prev}..{tag}" if prev else tag
    lines = _git_lines(["log", "--first-parent", "--no-merges", "--format=%h%x09%s", rev_range])
    commits: list[tuple[str, str]] = []
    for line in lines:
        if "\t" in line:
            sha, subject = line.split("\t", 1)
            commits.append((sha.strip(), subject.strip()))
    rendered = render_direct_commit_notes(commits)
    if rendered:
        print(rendered)
    return 0


# ---- interactive menu (open-oca style) -----------------------------------------------------

MENU: list[tuple[str, list[str]]] = [
    ("Dev via Vite (Zero-Build WASM, this machine)", ["dev", "--mode", "interp"]),
    ("Dev via Vite on network (LAN / Tailscale: phone & other PCs)", ["dev", "--mode", "interp", "--lan"]),
    ("Serve via Python HTTP+Range (Zero-Build WASM, this machine)", ["serve", "--mode", "interp"]),
    ("Serve via Python HTTP+Range on network (LAN / Tailscale)", ["serve", "--mode", "interp", "--lan"]),
    ("Dev via Vite on network (AOT Static Recomp)", ["dev", "--mode", "aot", "--lan"]),
    ("Build WebAssembly: Zero-Build Pure Interpreter (fast, ~45s)", ["build", "web-interp", "-j4"]),
    ("Build WebAssembly: Static Recomp AOT", ["build", "web-aot", "-j4"]),
    ("Build Windows x64 Desktop GUI (SDL3)", ["build", "win-x64", "-j4"]),
    ("Run Windows x64 Desktop GUI", ["run"]),
    ("Build Android Debug APK (Gradle + NDK)", ["build", "android", "--abis", "arm64-v8a"]),
    ("Build Windows x64 Headless + C++ regression tests", ["build", "win-x64-headless", "-j4"]),
    ("Run all tests (publish-check + Python + C++)", ["test"]),
    ("Extract WTF ISO into work/disc/", ["extract"]),
    ("Recompile BOOT.BIN -> work/generated/ (AOT codegen)", ["recomp"]),
    ("Setup: PSPRecomp + patches + native tools + Vite", ["setup"]),
    ("Info: tools, versions, LAN & Tailscale addresses", ["info"]),
]


def run_menu(
    input_fn: Callable[[str], str] = input,
    dispatch: Callable[[list[str]], int] | None = None,
) -> int:
    """Interactive console menu: pick a number, run it; q leaves."""
    dispatch = dispatch or main
    while True:
        print("\n=== hell2k - build.py ===")
        for i, (label, argv) in enumerate(MENU, 1):
            print(f"  {i:>2}. {label:<62} py build.py {' '.join(argv)}")
        print("   q. Quit")
        try:
            choice = input_fn("> ").strip().lower()
        except (EOFError, KeyboardInterrupt):
            return 0
        if choice in ("q", "quit", "exit", ""):
            return 0
        if choice.isdigit() and 1 <= int(choice) <= len(MENU):
            dispatch(MENU[int(choice) - 1][1])
        else:
            print("[build.py] Pick a number from the list, or q.")


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog="build.py",
        description="hell2k cross-platform build, test, and dev orchestrator (run with no args for menu)",
    )
    sub = p.add_subparsers(dest="command")

    p_dev = sub.add_parser("dev", help="Host via Vite dev server (COOP/COEP; auto-HTTPS on --lan)")
    p_dev.add_argument("--mode", choices=("zero", "interp", "aot"), default="interp")
    p_dev.add_argument("--dir", help="Override directory served by Vite")
    p_dev.add_argument("--port", type=int, default=DEV_PORT)
    p_dev.add_argument("--lan", action="store_true", help="Bind 0.0.0.0 + HTTPS and print LAN/Tailscale URLs")
    p_dev.add_argument("--https", action="store_true", help="Force HTTPS even on localhost")
    p_dev.set_defaults(func=cmd_dev)

    p_srv = sub.add_parser("serve", help="Serve via Python HTTP server (COOP/COEP + HTTP Range)")
    p_srv.add_argument("--mode", choices=("zero", "interp", "aot"), default="interp")
    p_srv.add_argument("--dir", help="Override directory to serve")
    p_srv.add_argument("--port", type=int, default=SERVE_PORT)
    p_srv.add_argument("--lan", action="store_true", help="Bind 0.0.0.0 and print LAN/Tailscale URLs")
    p_srv.set_defaults(func=cmd_serve)

    p_bld = sub.add_parser("build", help="Build Windows x64 GUI/headless, Android APK, and/or Emscripten WASM targets")
    p_bld.add_argument(
        "target",
        choices=(
            "win-x64",
            "win-x64-headless",
            "native",
            "native-sdl3",
            "desktop",
            "android",
            "web-zero",
            "web-interp",
            "web-aot",
            "all",
        ),
        default="win-x64-headless",
        nargs="?",
    )
    p_bld.add_argument("-j", "--jobs", type=int, default=0, help="Parallel compile jobs (0 = ninja default)")
    p_bld.add_argument("--release", action="store_true", help="Android: build release APK instead of debug")
    p_bld.add_argument("--abis", help="Android: comma-separated ABI list (e.g. arm64-v8a)")
    p_bld.add_argument("--aot", action="store_true", help="Force AOT static recomp (auto-enabled by default when work/generated/hell2k exists)")
    p_bld.add_argument("--interp", action="store_true", help="Force pure interpreter mode even when local AOT C++ exists")
    p_bld.add_argument(
        "--bundle-iso",
        action="store_true",
        help="Local private build only (never distribute): bundle local extracted work/disc into Android APK or win-x64-private",
    )
    p_bld.set_defaults(func=cmd_build)

    p_run = sub.add_parser("run", help="Launch Windows x64 Desktop SDL3 executable")
    p_run.add_argument("--debug", action="store_true", help="Launch in isolated Debug Mode (ms0_debug)")
    p_run.add_argument("--private", action="store_true", help="Launch from build/win-x64-private/")
    p_run.set_defaults(func=cmd_run)

    sub.add_parser("test", help="Run publish-check and all unit/regression test suites").set_defaults(func=cmd_test)

    p_setup = sub.add_parser("setup", help="Clone PSPRecomp, apply patches, build native tools, install Vite")
    p_setup.add_argument("--no-tools", action="store_true", help="Skip compiling psp_analyze / psp_recomp")
    p_setup.add_argument("--no-web-deps", action="store_true", help="Skip npm install for Vite")
    p_setup.set_defaults(func=cmd_setup)

    p_ext = sub.add_parser("extract", help="Extract WTF ISO into local gitignored work/disc/")
    p_ext.add_argument("--iso", help="Path to WTF: Work Time Fun (USA) ISO")
    p_ext.set_defaults(func=cmd_extract)

    p_rec = sub.add_parser("recomp", help="Run psp_recomp on work/disc BOOT.BIN")
    p_rec.add_argument("--elf", help="Override ELF path")
    p_rec.add_argument("--unit-span", default="0x4000", help="Address span in bytes per generated C++ unit")
    p_rec.add_argument("--clean", action="store_true", help="Clean generated dir before codegen")
    p_rec.set_defaults(func=cmd_recomp)

    sub.add_parser("publish-check", help="Verify zero copyrighted game data or generated C++ in repo").set_defaults(
        func=cmd_publish_check
    )
    p_rn = sub.add_parser(
        "release-notes",
        help="Print Markdown notes for direct commits pushed to master/main since the previous v* tag",
    )
    p_rn.add_argument("tag", help="Release tag (e.g. v0.1.0)")
    p_rn.set_defaults(func=cmd_release_notes)
    sub.add_parser("info", help="Show detected tools, versions, and network addresses").set_defaults(func=cmd_info)
    return p


def main(argv: list[str] | None = None) -> int:
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(errors="replace")  # type: ignore[union-attr]
    args = build_parser().parse_args(argv)
    if not args.command:
        return run_menu()
    try:
        return args.func(args)
    except ToolError as exc:
        print(f"[build.py] {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
