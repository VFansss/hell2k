#!/usr/bin/env python3
"""hell2k: one program to build, run, install, check (Python 3 stdlib only, no WSL2, no Bash).

  build.py                       menu with every command
  build.py <category> <command>  run one command, for example: build.py run dev

To add a command, write its function and add one line to COMMANDS. Menu, help and tests follow.
Everything PRIVATE contains game data or code made from it, goes in private/, and is never published.

build/ holds unfinished pieces. `build X` leaves the finished result in dist/X, or in private/X when it is PRIVATE.
"""

from __future__ import annotations

import argparse
import datetime
import functools
import hashlib
import http.server
import json
import mimetypes
import os
import platform
import re
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time
import zipfile
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Sequence

ROOT = Path(__file__).resolve().parent
NAME = "hell2k"
WORK_DIR = ROOT / "work"
FRAMEWORK_DIR = ROOT / "src" / "third_party" / "PSPRecomp"  # submodule: Git pins the commit
FRAMEWORK_STAMP = ".hell2k-patches"
DISC_DIR = WORK_DIR / "disc"
BOOT_BIN = DISC_DIR / "PSP_GAME" / "SYSDIR" / "BOOT.BIN"
GENERATED_DIR = WORK_DIR / "generated" / "hell2k"
# Written last: without them the work was interrupted, and starts again.
DISC_MANIFEST = WORK_DIR / "disc_manifest.json"
GENERATED_DONE = WORK_DIR / "generated" / "complete"
BUILD_DIR = ROOT / "build"
TOOLS_BUILD_DIR = BUILD_DIR / "recompiler"
PRIVATE_DIR = ROOT / "private"  # finished, with game data or code: outside dist/, so that it cannot be published
PRIVATE_MARK = "(! Do not redistribute)"
SIGNING_FILE = Path.home() / ".hell2k-signing" / "signing.properties"  # the owner's Android key, never in the repo
DIST_DIR = ROOT / "dist"  # public files only, checked before they get here

DEV_PORT = 5173
SERVE_PORT = 8080
SYSTEM = {"Windows": "windows", "Darwin": "macos", "Linux": "linux"}.get(platform.system(), "unknown")
SYSTEMS = {"windows": "Windows", "linux": "Linux", "macos": "macOS"}
MACHINE = platform.machine().lower()
MACHINE = {"amd64": "x64", "x86_64": "x64", "aarch64": "arm64"}.get(MACHINE, MACHINE)
EXE = ".exe" if os.name == "nt" else ""

DEFAULT_ISO_CANDIDATES = [
    ROOT / ".references" / "game iso" / "WTF - Work Time Fun (USA).iso",
    WORK_DIR / "WTF - Work Time Fun (USA).iso",
]
VERSION_RE = re.compile(r"\d+\.\d+\.\d+(-[0-9A-Za-z.-]+)?")

sys.path.insert(0, str(ROOT / "tools"))
import iso_extract  # noqa: E402
import publish_check  # noqa: E402


class ToolError(RuntimeError):
    """A required tool or artifact is missing or failed; message explains how to fix it."""


# ---- tools & environment -------------------------------------------------------------------

def tool(name: str) -> str:
    found = shutil.which(name)
    if found:
        return found
    raise ToolError(f"'{name}' not found: run 'build.py install tools'")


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


def java_major(home: Path) -> int:
    """Major version of a JDK folder, 0 when it is not one."""
    try:
        match = re.search(r'JAVA_VERSION="(\d+)', (home / "release").read_text(encoding="utf-8", errors="replace"))
    except OSError:
        return 0
    return int(match[1]) if match and (home / "bin" / f"javac{EXE}").is_file() else 0


def find_java() -> Path:
    """A JDK 17 to 21 for Gradle, so the system JAVA_HOME can point to a newer one that other tools want."""
    homes = [Path(os.environ["JAVA_HOME"])] if os.environ.get("JAVA_HOME") else []
    for folder in ("C:/Program Files/Microsoft", "C:/Program Files/Eclipse Adoptium", "C:/Program Files/Java",
                   "/usr/lib/jvm", "/Library/Java/JavaVirtualMachines"):
        if Path(folder).is_dir():
            homes += [p / "Contents" / "Home" if (p / "Contents").is_dir() else p for p in Path(folder).iterdir()]
    usable = [(java_major(home), home) for home in homes if 17 <= java_major(home) <= 21]
    if not usable:
        raise ToolError("no JDK 17 to 21 found for Gradle: install JDK 21 or set JAVA_HOME to one")
    return max(usable, key=lambda item: item[0])[1]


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


# ---- network addresses & servers -----------------------------------------------------------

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
                "           Use 'build.py run dev-lan' (HTTPS) to test from phones or other PCs.",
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


def parse_range(header: str, size: int) -> tuple[int, int] | None:
    """Single 'bytes=' range as inclusive (start, end), or None when it cannot be satisfied."""
    match = re.fullmatch(r"bytes=(\d*)-(\d*)", header.strip())
    if not match or match.groups() == ("", ""):
        return None
    first, last = match.groups()
    if not first:  # suffix form: the last N bytes
        start, end = max(size - int(last), 0), size - 1
    else:
        start, end = int(first), min(int(last) if last else size - 1, size - 1)
    return (start, end) if start <= end else None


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
        span = parse_range(range_hdr, size)
        if span is None:
            self.send_error(416, "Requested Range Not Satisfiable")
            return None
        start, end = span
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


# ---- version & release notes ---------------------------------------------------------------

def project_version() -> str:
    version = (ROOT / "VERSION").read_text(encoding="utf-8").strip()
    if not VERSION_RE.fullmatch(version):
        raise ToolError(f"invalid VERSION '{version}' (expected MAJOR.MINOR.PATCH[-prerelease])")
    return version


def cmd_check_version(args: argparse.Namespace) -> int:
    expected = f"v{project_version()}"
    if args.tag != expected:
        raise ToolError(f"tag '{args.tag}' does not match VERSION ('{expected}')")
    print(f"[build.py] {args.tag} matches VERSION.")
    return 0


def bumped(version: str, part: str) -> str:
    if "-" in version:
        raise ToolError(f"VERSION is the pre-release '{version}': edit the file by hand")
    major, minor, patch = map(int, version.split("."))
    return f"{major}.{minor + 1}.0" if part == "minor" else f"{major}.{minor}.{patch + 1}"


def cmd_bump(part: str) -> int:
    """Minor or patch. Major is the owner's decision, made by hand."""
    old = project_version()
    new = bumped(old, part)
    (ROOT / "VERSION").write_text(new + "\n", encoding="utf-8", newline="\n")
    print(f"[build.py] VERSION: {old} -> {new}")
    return 0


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


# ---- build ---------------------------------------------------------------------------------

def output_dir(command: str) -> Path:
    """Where `build <command>` leaves its finished result."""
    return (PRIVATE_DIR if "private" in command else DIST_DIR) / command


def new_output(command: str) -> Path:
    """The same folder, emptied: it holds only the last build."""
    folder = output_dir(command)
    if folder.exists():
        try:
            shutil.rmtree(folder)
        except PermissionError as exc:
            raise ToolError(f"cannot replace {folder}: close the program that uses it ({exc})") from exc
    folder.mkdir(parents=True)
    return folder


def package_name(system: str, machine: str, variant: str = "") -> str:
    """The name players see: hell2k-1.2.3-windows-x64. A variant is written only when it is not for them."""
    return "-".join(filter(None, (NAME, project_version(), system, machine, variant)))


def build_preset(preset: str, jobs: int = 0, *, target: str = "", options: Sequence[str] = ()) -> Path:
    need_framework()
    tool("ninja")
    env, configure = None, [tool("cmake")]
    if preset.startswith("web"):
        env = emsdk_env()
        emcmake = shutil.which("emcmake", path=env["PATH"])
        if not emcmake:
            raise ToolError("emcmake not found in Emscripten PATH.")
        configure = [emcmake, "cmake"]
    run([*configure, "--preset", preset, *options], env=env)
    out = BUILD_DIR / preset
    run([tool("cmake"), "--build", str(out), *(["--target", target] if target else []),
         *(["-j", str(jobs)] if jobs else [])], env=env)
    return out


def check_public(path: Path) -> None:
    if publish_check.main([str(path)]) != 0:
        raise ToolError(f"{path} contains something that must not be published")


def done(what: str, path: Path) -> int:
    say(f"[build.py] {what}: {path}")
    return 0


def cmd_build_headless(args: argparse.Namespace) -> int:
    return done("Headless runner and C++ tests", build_preset("headless", args.jobs))


def cmd_build_desktop(args: argparse.Namespace) -> int:
    """On Windows also the ZIP for players: it takes seconds, and shows at once if the program works only here."""
    built = build_preset(SYSTEM, args.jobs, target="hell2k_sdl3")
    output = new_output(SYSTEM)
    program = stage_desktop(built, output / NAME)
    for name in ("LICENSE", "LICENSE-MIT", "THIRD_PARTY_LICENSES.md", "README.md"):
        shutil.copy2(ROOT / name, output / NAME)
    check_public(output / NAME)
    if SYSTEM == "windows":
        archive = output / f"{package_name(SYSTEM, MACHINE)}.zip"
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
            for path in sorted(p for p in (output / NAME).rglob("*") if p.is_file()):
                z.write(path, path.relative_to(output))
        done("Packaged", archive)
    return done("Built", program)


def windows_imports(path: Path) -> list[str]:
    """DLL names in the import table of a 64-bit Windows program."""
    data = path.read_bytes()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    count, optional = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
    sections = [struct.unpack_from("<4I", data, pe + 24 + optional + 40 * i + 8) for i in range(count)]

    def offset(rva: int) -> int:
        return next(rva - start + raw for size, start, raw_size, raw in sections
                    if start <= rva < start + max(size, raw_size))

    entry, names = offset(struct.unpack_from("<I", data, pe + 24 + 112 + 8)[0]), []
    while name := struct.unpack_from("<I", data, entry + 12)[0]:
        begin = offset(name)
        names.append(data[begin:data.index(b"\0", begin)].decode("ascii"))
        entry += 20
    return names


def missing_dlls(folder: Path) -> list[str]:
    """DLLs that neither the folder nor Windows provides: the program would not start for players."""
    system = Path(os.environ.get("SystemRoot", "C:/Windows")) / "System32"
    return sorted({name for program in [*folder.glob("*.exe"), *folder.glob("*.dll")]
                   for name in windows_imports(program)
                   if not (folder / name).is_file() and not name.lower().startswith("api-ms-win-")
                   and not (system / name).is_file()})


def stage_desktop(built: Path, folder: Path) -> Path:
    """Put the program and what it needs in the folder, and return the program."""
    (folder / "config").mkdir(parents=True)
    for path in [built / f"hell2k{EXE}", *built.glob("SDL3.dll")]:
        shutil.copy2(path, folder)
    shutil.copy2(ROOT / "config" / "controls.json", folder / "config")
    missing = missing_dlls(folder) if SYSTEM == "windows" else []
    if missing:
        raise ToolError(f"hell2k.exe needs DLLs that players do not have: {', '.join(missing)}")
    return folder / f"hell2k{EXE}"


def cmd_private_windows(args: argparse.Namespace, *, recompiled: bool = False) -> int:
    """The public program with the game beside it. `recompiled` also puts the game's code, translated to C++, inside."""
    need_game_code() if recompiled else need_game()
    command = "windows-private-recompiled" if recompiled else "windows-private"
    built = build_preset(command if recompiled else "windows", args.jobs, target="hell2k_sdl3")
    folder = new_output(command) / NAME
    stage_desktop(built, folder)
    shutil.copytree(DISC_DIR, folder / "game" / "disc")
    return done(PRIVATE_MARK, folder)


def copy_game(target: Path) -> None:
    """Copied once: the disc never changes."""
    if (target / BOOT_BIN.relative_to(DISC_DIR)).is_file():
        return
    if target.exists():
        shutil.rmtree(target)
    shutil.copytree(DISC_DIR, target)


def signing_values() -> dict[str, str]:
    """Read SIGNING_FILE as the environment variables Gradle expects. Variables already set, as in CI, win."""
    names = ["hell2k.android.keystore.path", "hell2k.android.keystore.password",
             "hell2k.android.key.alias", "hell2k.android.key.password"]
    if "HELL2K_ANDROID_KEYSTORE_PATH" in os.environ or not SIGNING_FILE.is_file():
        return {}
    lines = [line.partition("=") for line in SIGNING_FILE.read_text(encoding="utf-8-sig").splitlines()]
    values = {name.strip(): value.strip() for name, _, value in lines}
    missing = [name for name in names if not values.get(name)]
    if missing:
        raise ToolError(f"{SIGNING_FILE} has no value for: {', '.join(missing)}")
    keystore = SIGNING_FILE.parent / values[names[0]]  # a full path also works
    if not keystore.is_file():
        raise ToolError(f"{SIGNING_FILE}: {keystore} not found")
    values[names[0]] = str(keystore)
    return {name.upper().replace(".", "_"): values[name] for name in names}


def build_apk(kind: str, *, abis: str, options: Sequence[str] = ()) -> Path:
    """Run Gradle and return the only APK it made. `kind` is "debug" or "release"."""
    need_framework()
    sdk = find_android_sdk()
    if sdk is None:
        raise ToolError("Android SDK not found: install it or set ANDROID_HOME")
    java = find_java()
    env = {**os.environ, "ANDROID_HOME": str(sdk), "ANDROID_SDK_ROOT": str(sdk), "JAVA_HOME": str(java)}
    if kind == "release":
        env |= signing_values()  # not on the command line, where other programs could read them
    output = ROOT / "android" / "app" / "build" / "outputs" / "apk" / kind
    if output.exists():
        shutil.rmtree(output)  # Gradle uses the same name for every variant: never pick up an older one
    gradlew = ROOT / "android" / ("gradlew.bat" if os.name == "nt" else "gradlew")
    run([str(gradlew), f"assemble{kind.capitalize()}", f"-Phell2k.abis={abis}", *options],
        cwd=ROOT / "android", env=env)
    apks = list(output.glob("*.apk"))
    if len(apks) != 1:
        raise ToolError(f"expected one APK in {output}, found {len(apks)}")
    return apks[0]


def apk_machine(abis: str) -> str:
    return "-".join({"arm64-v8a": "arm64", "x86_64": "x64"}.get(abi, abi) for abi in abis.split(","))


def cmd_android_debug(args: argparse.Namespace) -> int:
    apk = build_apk("debug", abis=args.abis)
    target = new_output("android-debug") / f"{package_name('android', apk_machine(args.abis), 'debug')}.apk"
    shutil.copy2(apk, target)
    return done("Built (debug key, for testing only)", target)


def cmd_android_release(_args: argparse.Namespace) -> int:
    output = new_output("android-release")
    apk = build_apk("release", abis="arm64-v8a")
    signed = "unsigned" not in apk.name
    if signed:
        sdk = find_android_sdk()
        jar = max((sdk / "build-tools").glob("*/lib/apksigner.jar"), default=None,
                  key=lambda p: [int(n) for n in re.findall(r"\d+", p.parts[-3])])
        if jar is None:
            raise ToolError("apksigner not found in the Android SDK build-tools")
        run([str(find_java() / "bin" / f"java{EXE}"), "-jar", str(jar), "verify", "--print-certs", str(apk)])
    check_public(apk)
    with zipfile.ZipFile(apk) as z:
        if "assets/licenses/LICENSE-MIT" not in z.namelist():
            raise ToolError("the license notices are missing from the APK")
    target = output / f"{package_name('android', 'arm64', '' if signed else 'unsigned')}.apk"
    shutil.copy2(apk, target)
    return done("Packaged" if signed else "Packaged WITHOUT a signature, it cannot be installed", target)


def cmd_private_android(args: argparse.Namespace) -> int:
    """The public APK with the game inside, signed with the owner's key when there is one."""
    need_game()
    assets = WORK_DIR / "android_bundled_assets"
    copy_game(assets / "bundled_disc")
    has_key = "HELL2K_ANDROID_KEYSTORE_PATH" in os.environ or SIGNING_FILE.is_file()
    apk = build_apk("release" if has_key else "debug", abis=args.abis, options=[f"-Phell2k.bundleAssetsDir={assets.as_posix()}"])
    target = (new_output("android-private")
              / f"DO-NOT-REDISTRIBUTE-{package_name('android', apk_machine(args.abis))}.apk")
    shutil.copy2(apk, target)
    return done(PRIVATE_MARK, target)


def cmd_build_web(args: argparse.Namespace) -> int:
    """The public site: no game data, the player opens their own ISO."""
    out = build_preset("web", args.jobs)
    site = new_output("web")
    run([tool("cmake"), "--install", str(out), "--component", "web-portal", "--prefix", str(site)])
    for name in ("index.html", "index.wasm", "coi-serviceworker.js", "scripts/portal.js", "scripts/iso_bridge.js",
                 "controls.json", "licenses/LICENSE-MIT"):
        if not (site / name).is_file():
            raise ToolError(f"{name} is missing from {site}")
    check_public(site)
    return done("Built", site)


PRIVATE_SITE = ("index.html", "index.js", "index.wasm", "index.data", "coi-serviceworker.js", "controls.json",
                "icons", "licenses", "scripts", "styles")


def cmd_private_web(args: argparse.Namespace) -> int:
    """The public site with the game inside. Compiled apart, because Emscripten adds the files when it links."""
    need_game()
    preload = WORK_DIR / "preload"
    (preload / "ms0").mkdir(parents=True, exist_ok=True)
    eboot = preload / "EBOOT.BIN"
    if not eboot.exists() or eboot.stat().st_size != BOOT_BIN.stat().st_size:
        shutil.copy2(BOOT_BIN, eboot)
    iso_extract.write_webfs_manifest(DISC_DIR, preload / "disc.manifest")
    built = build_preset("web-private", args.jobs, options=[f"-DHELL2K_PRELOAD_DIR={preload.as_posix()}"])
    site = new_output("web-private")
    for name in PRIVATE_SITE:
        copy = shutil.copytree if (built / name).is_dir() else shutil.copy2
        copy(built / name, site / name)
    shutil.copytree(DISC_DIR, site / "disc")
    return done(PRIVATE_MARK, site)


# ---- run -----------------------------------------------------------------------------------

def start_program(program: Path, args: Sequence[str], *, cwd: Path, build_with: str) -> int:
    if not program.is_file():
        raise ToolError(f"{program} not found: use 'build.py {build_with}'")
    made = datetime.datetime.fromtimestamp(program.stat().st_mtime)
    say(f"[build.py] Starting the build of {made:%Y-%m-%d %H:%M}")
    run([str(program), *args], cwd=cwd)
    return 0


def cmd_run_desktop(args: argparse.Namespace) -> int:
    return start_program(output_dir(SYSTEM) / NAME / f"hell2k{EXE}", args.args, cwd=ROOT,
                         build_with=f"chain build-run-{SYSTEM}")


def cmd_run_private_windows(args: argparse.Namespace) -> int:
    folder = output_dir("windows-private") / NAME
    return start_program(folder / "hell2k.exe", args.args, cwd=folder, build_with="build windows-private")


WEB_BUILDS = ("web", "web-private")


def web_folder(build: str) -> Path:
    folder = output_dir(build)
    page = folder / "index.html"
    if not page.is_file():
        raise ToolError(f"{page} not found: make the build '{build}' first")
    made = datetime.datetime.fromtimestamp((folder / "index.wasm").stat().st_mtime)
    say(f"[build.py] Serving '{build}', built on {made:%Y-%m-%d %H:%M}")
    return folder


def cmd_run_web(args: argparse.Namespace) -> int:
    """The site as it is published, through a plain HTTP server (COOP/COEP + HTTP Range)."""
    folder = web_folder(args.build)
    need_ports(args.port)
    mimetypes.add_type("application/wasm", ".wasm")
    mimetypes.add_type("application/javascript", ".mjs")
    handler = functools.partial(_CoiRangeHandler, directory=str(folder))
    with ExclusiveServer(("0.0.0.0" if args.lan else "127.0.0.1", args.port), handler) as httpd:
        print_urls(args.port, args.lan, args.build)
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            say("\n[build.py] Stopped.")
    return 0


def cmd_run_dev(args: argparse.Namespace) -> int:
    """Vite: the page and its scripts reload while you edit them. HTTPS for other devices, which threads need."""
    folder = web_folder(args.build)
    if not (ROOT / "node_modules").is_dir():
        run([tool("npm"), "ci"])
    need_ports(args.port)
    https = args.https or args.lan

    def on_line(line: str) -> bool:
        if "ready in" in line:
            threading.Timer(0.25, print_urls, (args.port, args.lan, f"Vite / {args.build}", https)).start()
        return True

    group = Group()
    group.start("vite", [tool("npx"), "vite", "--config", str(ROOT / "vite.config.mjs"), "--port", str(args.port),
                         "--strictPort", *(["--host", "0.0.0.0"] if args.lan else [])],
                env={"HELL2K_WEB_DIR": str(folder), "HELL2K_DEV_PORT": str(args.port),
                     "HELL2K_HTTPS": "1" if https else "0"}, on_line=on_line)
    return group.wait()


# ---- what builds need -------------------------------------------------------------------------------

# Program -> how to install it on (windows, macos, linux with apt).
TOOLS = {
    "git": ("winget install Git.Git", "xcode-select --install", "sudo apt install git"),
    "cmake": ("winget install Kitware.CMake", "brew install cmake", "sudo apt install cmake"),
    "ninja": ("winget install Ninja-build.Ninja", "brew install ninja", "sudo apt install ninja-build"),
    "node": ("winget install OpenJS.NodeJS.LTS", "brew install node", "https://nodejs.org"),
    "bun": ("winget install Oven-sh.Bun", "https://bun.sh", "https://bun.sh"),
}
COMPILER = ("winget install BrechtSanders.WinLibs.POSIX.UCRT", "xcode-select --install", "sudo apt install g++")


def cmd_install_tools(_args: argparse.Namespace) -> int:
    """Only shows the commands: changing the computer stays the person's choice."""
    column = {"windows": 0, "macos": 1}.get(SYSTEM, 2)
    missing = [(name, how[column]) for name, how in TOOLS.items() if not shutil.which(name)]
    if not any(map(shutil.which, ("g++", "clang++", "cl"))):
        missing.append(("C++ compiler", COMPILER[column]))
    if not shutil.which("emcc") and find_emsdk_dir() is None:
        missing.append(("Emscripten, for the web builds", "https://emscripten.org/docs/getting_started/downloads.html"))
    if find_android_sdk() is None:
        missing.append(("Android SDK, for the APK", "https://developer.android.com/studio"))
    else:
        try:
            find_java()
        except ToolError as exc:
            missing.append(("JDK, for the APK", str(exc)))
    for name, how in missing:
        print(f"[build.py] missing {name}: {how}")
    if missing:
        print("[build.py] After installing, open a new terminal so that it sees the new programs.")
        return 1
    print("[build.py] Every tool is installed.")
    return 0


def framework_patches() -> list[Path]:
    return sorted((ROOT / "patches").glob("*.patch"))


def framework_stamp() -> str:
    """Identify the pinned commit and the patches, whatever line endings Git gave them."""
    pinned = _git_lines(["rev-parse", f":{FRAMEWORK_DIR.relative_to(ROOT).as_posix()}"])
    digest = hashlib.sha256("".join(pinned).encode())
    for patch in framework_patches():
        digest.update(patch.read_bytes().replace(b"\r\n", b"\n"))
    return digest.hexdigest()


def framework_state() -> str:
    if not (FRAMEWORK_DIR / "CMakeLists.txt").is_file():
        return "missing"
    stamp = FRAMEWORK_DIR / FRAMEWORK_STAMP
    return "ready" if stamp.is_file() and stamp.read_text().strip() == framework_stamp() else "out of date"


def need_framework() -> None:
    """Check out the submodule and apply patches/ inside it, without committing them there."""
    state = framework_state()
    if state == "ready":
        return
    print(f"[build.py] PSPRecomp is {state}: preparing it", flush=True)
    git = tool("git")
    if state == "out of date":  # a stash, so that no hand-made edit is lost
        run([git, "-c", "user.name=hell2k-setup", "-c", "user.email=setup@localhost",
             "stash", "push", "--include-untracked"], cwd=FRAMEWORK_DIR)
    run([git, "submodule", "update", "--init", "--force", str(FRAMEWORK_DIR)])
    run([git, "apply", "--whitespace=nowarn", *map(str, framework_patches())], cwd=FRAMEWORK_DIR)
    (FRAMEWORK_DIR / FRAMEWORK_STAMP).write_text(framework_stamp() + "\n")


def find_iso() -> Path:
    for path in DEFAULT_ISO_CANDIDATES:
        if path.is_file():
            return path
    if not sys.stdin.isatty():
        raise ToolError(f"game ISO not found: put it in {DEFAULT_ISO_CANDIDATES[-1]}")
    path = Path(input("Path of your WTF: Work Time Fun (USA) ISO: ").strip().strip('"'))
    if not path.is_file():
        raise ToolError(f"ISO not found: {path}")
    return path


def need_game() -> None:
    if BOOT_BIN.is_file() and DISC_MANIFEST.is_file():
        return
    iso = find_iso()
    print(f"[build.py] Extracting {iso.name}", flush=True)
    iso_extract.extract_iso(iso, DISC_DIR, write_manifest=DISC_MANIFEST)
    if not BOOT_BIN.is_file():
        raise ToolError(f"{iso} is not WTF: Work Time Fun (USA)")


def build_recompiler() -> Path:
    need_framework()
    run([tool("cmake"), "--fresh", "-S", str(FRAMEWORK_DIR), "-B", str(TOOLS_BUILD_DIR), "-G", "Ninja",
         "-DCMAKE_BUILD_TYPE=Release"])
    run([tool("cmake"), "--build", str(TOOLS_BUILD_DIR), "--target", "psp_analyze", "psp_recomp"])
    return TOOLS_BUILD_DIR / f"psp_recomp{EXE}"


def game_code_ready() -> bool:
    return GENERATED_DONE.is_file() and GENERATED_DONE.read_text().strip() == framework_stamp()


def need_game_code() -> None:
    """Translate the game's own code into C++, again when PSPRecomp or its patches change."""
    need_game()
    if game_code_ready():
        return
    print("[build.py] Recompiling the game code", flush=True)
    recompiler, overlays = build_recompiler(), GENERATED_DIR.parent / "overlays"
    GENERATED_DONE.unlink(missing_ok=True)
    if GENERATED_DIR.exists():
        shutil.rmtree(GENERATED_DIR)
    GENERATED_DIR.mkdir(parents=True)
    run([str(recompiler), str(BOOT_BIN), "--auto", str(GENERATED_DIR), "0x08900000", "0x4000"])
    run([sys.executable, str(ROOT / "tools" / "recomp_overlays.py"), "--disc", str(DISC_DIR),
         "--recomp", str(recompiler), "--out", str(overlays), "--clean"])
    GENERATED_DONE.write_text(framework_stamp() + "\n")


# ---- check ---------------------------------------------------------------------------------

def cmd_check_legal(args: argparse.Namespace) -> int:
    return publish_check.main(args.paths)


def cmd_check_cpp(args: argparse.Namespace) -> int:
    """Builds first: an old test program would pass for new code."""
    program = build_preset("headless", args.jobs) / f"hell2k_tests{EXE}"
    run([str(program)])
    if not shutil.which("node"):
        if os.environ.get("CI"):
            raise ToolError("Node.js is missing, so the generated WebAssembly cannot be tested")
        print("[build.py] SKIPPED the test of the generated WebAssembly: Node.js is not installed")
        return 0
    run([sys.executable, "-m", "unittest", "tests.test_jit_wasm"], env={**os.environ, "HELL2K_TESTS": str(program)})
    return 0


def cmd_check_recompiler(_args: argparse.Namespace) -> int:
    """Only `build windows-private-recompiled` uses it, so nothing else would notice a patch that breaks it."""
    return done("Recompiler", build_recompiler())


def cmd_check_python(_args: argparse.Namespace) -> int:
    run([sys.executable, "-m", "unittest", "discover", "-s", "tests", "-p", "test_*.py"])
    return 0


def cmd_check_server(_args: argparse.Namespace) -> int:
    run([tool("bun"), "test"], cwd=ROOT / "server")
    return 0


# ---- project -------------------------------------------------------------------------------

def cmd_info(_args: argparse.Namespace) -> int:
    print(f"[build.py] {NAME} {project_version()}: {ROOT}")
    print(f"[build.py] Host OS:          {platform.system()} {platform.release()} ({platform.machine()})")
    print("[build.py] Tools:")
    print(f"    {'python':<10} {sys.version.split()[0]}")
    for name in ("git", "cmake", "ninja", "g++", "node", "npm", "bun", "tailscale"):
        print(f"    {name:<10} {version_of(name)}")
    emsdk = find_emsdk_dir()
    print(f"    {'emcc':<10} {shutil.which('emcc') or (f'emsdk -> {emsdk}' if emsdk else 'missing')}")
    try:
        print(f"    {'jdk':<10} {find_java()}")
    except ToolError:
        print(f"    {'jdk':<10} missing (17 to 21)")
    android_sdk = find_android_sdk()
    print(f"    {'android':<10} {android_sdk if android_sdk else 'missing'}")
    print("[build.py] Networks:")
    print(f"    LAN        {', '.join(lan_addresses()) or '-'}")
    print(f"    Tailscale  {', '.join(tailscale_names()) or '-'}")
    print("[build.py] Local state (gitignored):")
    print(f"    framework  {framework_state()}")
    print(f"    game       {'ready' if BOOT_BIN.is_file() else 'missing'}")
    print(f"    game code  {'ready' if game_code_ready() else 'missing'}")
    print(f"    Vite       {'ready' if (ROOT / 'node_modules').is_dir() else 'missing'}")
    return 0


# ---- the commands --------------------------------------------------------------------------

def jobs_option(p: argparse.ArgumentParser) -> None:
    p.add_argument("-j", "--jobs", type=int, default=0, help="Parallel compile jobs (default: Ninja decides)")


def program_args(p: argparse.ArgumentParser) -> None:
    p.add_argument("args", nargs="*", help="Passed to the program; put -- before options")


def abis_option(p: argparse.ArgumentParser) -> None:
    p.add_argument("--abis", default="arm64-v8a", help="Processor types, for example arm64-v8a,x86_64")


def web_options(p: argparse.ArgumentParser) -> None:
    p.add_argument("--build", choices=WEB_BUILDS, default="web", help="Which web build to serve")
    p.add_argument("--port", type=int, default=SERVE_PORT)
    p.add_argument("--lan", action="store_true", help="Let other devices connect (no threads without HTTPS)")


def dev_options(p: argparse.ArgumentParser, **defaults: object) -> None:
    web_options(p)
    p.add_argument("--https", action="store_true", help="Use HTTPS on this computer too")
    p.set_defaults(**{"port": DEV_PORT, **defaults})


def paths_argument(p: argparse.ArgumentParser) -> None:
    p.add_argument("paths", nargs="*", help="Built folders or archives (.zip, .apk) to inspect instead of the repo")


def tag_argument(p: argparse.ArgumentParser) -> None:
    p.add_argument("tag")


@dataclass(frozen=True)
class Command:
    name: str
    label: str
    func: Callable[[argparse.Namespace], int] | None = None
    options: Callable[[argparse.ArgumentParser], None] | None = None
    chain: tuple[str, ...] = ()  # existing commands, run in order until one fails; used instead of func
    private: bool = False  # contains game data or code made from it: never published
    internal: bool = False  # used by workflows, scripts or debugging: last in the menu, without a number
    systems: tuple[str, ...] = ()  # systems where it works, when not all: ("macos",)

    def title(self, category: str) -> str:
        mark = f"{PRIVATE_MARK} " if self.private else ""
        if self.internal:  # their section mixes categories, so the category stands out
            return f"{category.upper()} - {mark}{self.label}"
        return mark + (self.label if category == "chain" else f"{category.capitalize()} - {self.label}")


def per_system(name: str, label: str, func: Callable | None = None, options: Callable | None = None,
               chain: tuple[str, ...] = ()) -> list[Command]:
    """The same command for each desktop system. Each works only there, and the menu shows only yours."""
    result = []
    for system, title in SYSTEMS.items():
        target = f"{title} {MACHINE.replace('arm', 'ARM')}" if system == SYSTEM else title
        result.append(Command(name.format(system), label.format(target), func, options,
                              tuple(step.format(system) for step in chain), systems=(system,)))
    return result


# In "build", labels are the job names of the pipeline: "Windows x64" is the job "Build - Windows x64".
COMMANDS: dict[str, list[Command]] = {
    "build": [
        Command("web", "Web", cmd_build_web, jobs_option),
        *per_system("{}", "{}", cmd_build_desktop, jobs_option),
        Command("android-debug", "Android ARM64 + debug", cmd_android_debug, abis_option),
        Command("android-release", "Android ARM64 + release", cmd_android_release),
        Command("web-private", "Web + game", cmd_private_web, jobs_option, private=True),
        Command("windows-private", "Windows x64 + game", cmd_private_windows, jobs_option, private=True,
                systems=("windows",)),
        Command("android-private", "Android ARM64 + game", cmd_private_android, abis_option, private=True),
        Command("windows-private-recompiled", "Windows x64 + game, code translated by PSPRecomp, slow to compile",
                functools.partial(cmd_private_windows, recompiled=True), jobs_option, private=True, internal=True,
                systems=("windows",)),
        Command("headless", "Runner without a window, for tools/headless_test.py", cmd_build_headless,
                jobs_option, internal=True),
    ],
    "run": [
        *per_system("{}", "{}", cmd_run_desktop, program_args),
        Command("windows-private", "Windows x64 + game", cmd_run_private_windows, program_args,
                private=True, systems=("windows",)),
        Command("web", "Web, as published", cmd_run_web, web_options),
        Command("dev", "Web dev", cmd_run_dev, dev_options),
        Command("dev-lan", "Web dev + network", cmd_run_dev, functools.partial(dev_options, lan=True)),
        Command("dev-lan-private", "Web dev + network + game", cmd_run_dev,
                functools.partial(dev_options, lan=True, build="web-private"), private=True),
    ],
    "install": [
        Command("tools", "Find missing tools", cmd_install_tools),
    ],
    "check": [
        Command("legal", "Legal", cmd_check_legal, paths_argument),
        Command("cpp", "C++ tests", cmd_check_cpp, jobs_option),
        Command("python", "Python tests", cmd_check_python),
        Command("server", "Relay server tests", cmd_check_server),
        Command("recompiler", "Recompiler still compiles, for the CI workflow", cmd_check_recompiler, internal=True),
    ],
    "project": [
        Command("info", "Info", cmd_info),
        Command("bump-patch", "Version + fix", lambda _args: cmd_bump("patch")),
        Command("bump-minor", "Version + feature", lambda _args: cmd_bump("minor")),
        Command("check-version", "Tag matches VERSION, for the release workflow", cmd_check_version,
                tag_argument, internal=True),
        Command("release-notes", "Changes without a pull request, for the release workflow",
                cmd_release_notes, tag_argument, internal=True),
    ],
    "chain": [
        # "for-testing", "for-release" and "for-private" come from config/build-for.json.
        *per_system("build-run-{}", "Run fresh {} build", chain=("build {}", "run {}")),
        Command("build-run-dev", "Run fresh web build", chain=("build web", "run dev")),
        Command("check-all", "All checks",
                chain=("check legal", "check cpp", "check python", "check server")),
    ],
}

# Names used before 2026-12-23. They only point to the new ones.
OLD_NAMES = {
    "dev": "run dev", "serve": "run web", "test": "chain check-all", "setup": "install tools",
    "publish-check": "check legal", "info": "project info", "release-notes": "project release-notes",
}


# Which builds go together is in config/build-for.json, easy to change by hand. What each build is, and
# whether it is private, stays in the code: a wrong list can never publish game data.
BUILD_FOR = ROOT / "config" / "build-for.json"
BUILD_FOR_LOCAL = ROOT / "config" / "build-for.local.json"  # gitignored; may change only "testing"
GROUPS = {  # name -> (label, steps before the builds)
    "testing": ("Testing builds", ()),
    "release": ("Release builds", ("chain check-all",)),
    "private": ("All private builds", ()),
}


def read_groups(path: Path, allowed: Sequence[str]) -> dict[str, list[str]]:
    if not path.is_file():
        return {}
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        raise ToolError(f"{path.name} is not valid JSON: {exc}") from exc
    if not isinstance(data, dict) or not all(
            isinstance(v, list) and all(isinstance(n, str) for n in v) for v in data.values()):
        raise ToolError(f'{path.name} must look like {{"testing": ["windows"]}}')
    for name in data:
        if name not in allowed:
            raise ToolError(f"{path.name}: '{name}' is not allowed here (only: {', '.join(allowed)})")
    return data


def group_commands(groups: dict[str, list[str]], builds: Sequence[Command]) -> list[Command]:
    known = {b.name: b for b in builds}
    result = []
    for group, (label, before) in GROUPS.items():
        names = groups.get(group, [])
        for name in names:
            if name not in known:
                raise ToolError(f"build-for: '{name}' in '{group}' is not a build (known: {', '.join(known)})")
            if known[name].private != (group == "private"):
                kind = "private" if known[name].private else "public"
                raise ToolError(f"build-for: '{name}' is a {kind} build, it cannot be in '{group}'")
        if names:
            result.append(Command(f"for-{group}", label, chain=(*before, *(f"build {name}" for name in names)),
                                  private=group == "private"))
    return result


def all_commands() -> dict[str, list[Command]]:
    """COMMANDS plus the groups of build-for.json. Chains go from the shortest to the longest."""
    groups = read_groups(BUILD_FOR, list(GROUPS)) | read_groups(BUILD_FOR_LOCAL, ["testing"])
    chains = [*COMMANDS["chain"], *group_commands(groups, COMMANDS["build"])]
    sizes = {f"chain {c.name}": len(c.chain) for c in chains}
    return {**COMMANDS, "chain": sorted(chains, key=lambda c: sum(sizes.get(step, 1) for step in c.chain))}


def find_command(step: str) -> Command:
    category, name = step.split()
    return next(c for c in all_commands()[category] if c.name == name)


def works_here(command: Command) -> bool:
    return not command.systems or SYSTEM in command.systems


def possible_steps(steps: Sequence[str]) -> list[str]:
    """The steps this system can do. Empty when it can do none of the builds: checks alone make nothing."""
    possible = [s for s in steps if works_here(find_command(s))]
    builds = [s for s in steps if s.startswith("build ")]
    return possible if not builds or any(s in possible for s in builds) else []


def describe(steps: Sequence[str]) -> str:
    """'BUILD > RUN', or with names when they differ: 'CHECK all > BUILD windows + android-release'."""
    parts: list[tuple[str, list[str]]] = []
    for step in steps:
        category, name = step.split()
        if category == "chain":  # "chain check-all" reads as "CHECK all"
            category, _, name = name.partition("-")
        if parts and parts[-1][0] == category:
            parts[-1][1].append(name)
        else:
            parts.append((category, [name]))
    if len(parts) > 1 and len({name for _, names in parts for name in names}) == 1:
        return " > ".join(category.upper() for category, _ in parts)
    return " > ".join(f"{category.upper()} {' + '.join(names)}" for category, names in parts)


def run_chain(steps: Sequence[str]) -> int:
    todo = possible_steps(steps)
    skipped = [s for s in steps if s not in todo]
    if not todo:
        raise ToolError(f"nothing here can be built on {SYSTEM}: {', '.join(steps)}")
    for i, step in enumerate(todo, 1):
        print(f"[build.py] === {i}/{len(todo)}: {step} ===", flush=True)
        code = main(step.split())
        if code != 0:
            print(f"[build.py] Stopped at '{step}'.", file=sys.stderr)
            return code
    for step in skipped:
        print(f"[build.py] SKIPPED {step}: not possible on {SYSTEM}")
    return 0


# ---- menu & command line -------------------------------------------------------------------

def in_menu(command: Command) -> bool:
    return works_here(command) and (not command.chain or bool(possible_steps(command.chain)))


def menu_sections() -> dict[str, list[Command]]:
    """What a person can do on this system, by category."""
    return {category: [c for c in commands if in_menu(c) and not c.internal]
            for category, commands in all_commands().items()}


def menu_entries() -> dict[str, tuple[str, Command]]:
    """Number -> (category, command). First digit: category. Second: position in it, at most nine."""
    return {f"{digit}{position}": (category, command)
            for digit, (category, commands) in enumerate(menu_sections().items(), 1)
            for position, command in enumerate(commands, 1)}


def print_menu() -> None:
    sections: dict[str, list[tuple[str, str, Command]]] = {}  # title -> (number, category, command)
    for number, (category, command) in menu_entries().items():
        sections.setdefault(category, []).append((number, category, command))
    # Last and without a number: they are not for people, but nothing exists that the menu does not show.
    sections["internal"] = [("--", category, c) for category, commands in all_commands().items()
                            for c in commands if c.internal and in_menu(c)]
    print(f"\n=== {NAME} {project_version()} ===")
    for title, rows in sections.items():
        if not rows:
            continue
        print(f"\n  {title.upper()}")
        titles = [c.title(category) for _, category, c in rows]
        wide = max(map(len, titles))
        texts = [f"{name:<{wide}}   {describe(possible_steps(c.chain))}" if c.chain else name
                 for name, (_, _, c) in zip(titles, rows)]
        column = max(40, *map(len, texts))  # the same column everywhere, unless a chain is longer
        for (number, category, command), text in zip(rows, texts):
            print(f"  {number}  {text:<{column}}   build.py {category} {command.name}")
    print("\n   q  Quit")


def run_menu(input_fn: Callable[[str], str] = input, dispatch: Callable[[list[str]], int] | None = None) -> int:
    dispatch = dispatch or main
    while True:
        print_menu()
        try:
            choice = input_fn("> ").strip().lower()
        except (EOFError, KeyboardInterrupt):
            return 0
        if choice in ("q", "quit", "exit", ""):
            return 0
        entry = menu_entries().get(choice)
        if entry:
            dispatch([entry[0], entry[1].name])
        else:
            print("Pick a number from the list, or q.")


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="build.py", description=f"{NAME} (no arguments: menu)")
    categories = parser.add_subparsers(dest="category", metavar="category")
    for category, commands in all_commands().items():
        group = categories.add_parser(category, help=", ".join(c.name for c in commands))
        names = group.add_subparsers(dest="command", metavar="command", required=True)
        for command in commands:
            text = command.title(category) + (f": {describe(command.chain)}" if command.chain else "")
            p = names.add_parser(command.name, help=text, description=text)
            if command.options:
                command.options(p)
            func = command.func or (lambda _args, steps=command.chain: run_chain(steps))
            p.set_defaults(func=func, entry=command)
    return parser


def main(argv: list[str] | None = None) -> int:
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(errors="replace")
    argv = sys.argv[1:] if argv is None else argv
    try:
        if not argv:
            return run_menu()
        if argv[0] in OLD_NAMES:
            raise ToolError(f"'{argv[0]}' is now 'build.py {OLD_NAMES[argv[0]]}'")
        if len(argv) == 1 and argv[0] in COMMANDS:
            for command in all_commands()[argv[0]]:
                print(f"  build.py {argv[0]} {command.name:<20} {command.title(argv[0])}")
            return 2  # nothing was done: a workflow that forgot the name must not pass
        args = build_parser().parse_args(argv)
        if not works_here(args.entry):
            raise ToolError(f"'{' '.join(argv[:2])}' works only on {', '.join(args.entry.systems)}, this is {SYSTEM}")
        return args.func(args)
    except ToolError as exc:
        print(f"[build.py] {exc}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("\n[build.py] Interrupted.", file=sys.stderr)
        return 130


if __name__ == "__main__":
    raise SystemExit(main())
