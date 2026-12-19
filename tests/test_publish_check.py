"""Unit and regression tests for tools/publish_check.py."""

from __future__ import annotations

import sys
import tempfile
import unittest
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

    def test_current_repo_is_clean(self) -> None:
        violations = publish_check.run_check(ROOT)
        self.assertEqual(violations, [])


if __name__ == "__main__":
    unittest.main()
