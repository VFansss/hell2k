"""Unit and regression tests for tools/publish_check.py."""

from __future__ import annotations

import contextlib
import io
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import publish_check  # type: ignore[import-not-found]


class PublishCheckTests(unittest.TestCase):
    def test_clean_source_file_passes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "src").mkdir()
            (root / "src" / "main.cpp").write_text("int main() { return 0; }\n", encoding="utf-8")
            violations = publish_check.run_check(root, ["src/main.cpp"])
            self.assertEqual(violations, [])

    def test_forbidden_game_extensions_blocked(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for name in ("game.iso", "movie.pmf", "audio.sgb", "pack.pkb", "out.wasm"):
                (root / name).write_bytes(b"placeholder")
                violations = publish_check.run_check(root, [name])
                self.assertTrue(violations, f"Expected violation for {name}")

    def test_forbidden_magic_headers_blocked_even_with_innocent_name(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for idx, magic in enumerate((b"\x7fELF\x01\x01", b"~PSP\x00\x00", b"RPK\x1a\x00\x00", b"PSMF0014")):
                name = f"blob_{idx}.dat"
                (root / name).write_bytes(magic + b"\x00" * 32)
                violations = publish_check.run_check(root, [name])
                self.assertTrue(violations, f"Expected magic violation for {magic!r}")

    def test_generated_recompiler_cpp_blocked(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "unit.cpp").write_text(
                "void sub_089A3270(Runtime &rt, AllegrexContext &ctx) {}\n",
                encoding="utf-8",
            )
            violations = publish_check.run_check(root, ["unit.cpp"])
            self.assertTrue(violations)

    def check_package(self, files: dict[str, bytes]) -> int:
        with tempfile.TemporaryDirectory() as tmp:
            package = Path(tmp) / "package.apk"
            with zipfile.ZipFile(package, "w") as z:
                for name, data in files.items():
                    z.writestr(name, data)
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                return publish_check.main([str(package)])

    def test_packages_are_opened_and_inspected(self) -> None:
        arm = b"\x7fELF" + b"\0" * 14 + b"\xb7\0"
        psp = b"\x7fELF" + b"\0" * 14 + b"\x08\0"
        public = arm + publish_check.PUBLIC_MARKER
        self.assertEqual(self.check_package({"lib/arm64-v8a/libmain.so": public, "lib/arm64-v8a/libSDL3.so": arm}), 0)
        for wrong in ({"lib/arm64-v8a/libmain.so": arm},  # recompiled game code inside
                      {"lib/x.so": psp}, {"assets/bundled_disc/data.sgb": b"x"}, {"index.data": b"x"},
                      {"assets/any.bin": b"PSMF0014"}):
            with self.subTest(wrong):
                self.assertEqual(self.check_package(wrong), 1)

    def test_a_missing_package_is_not_a_success(self) -> None:
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(publish_check.main(["does-not-exist"]), 1)

    def test_current_repo_is_clean(self) -> None:
        violations = publish_check.run_check(ROOT)
        self.assertEqual(violations, [])


if __name__ == "__main__":
    unittest.main()
