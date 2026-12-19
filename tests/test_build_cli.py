"""Unit and regression tests for build.py interactive console menu and CLI."""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

import build  # type: ignore[import-not-found]


class BuildCliTests(unittest.TestCase):
    def test_all_menu_entries_parse_cleanly(self) -> None:
        parser = build.build_parser()
        for label, argv in build.MENU:
            args = parser.parse_args(argv)
            self.assertTrue(hasattr(args, "func"), f"Menu item '{label}' failed to resolve func")

    def test_interactive_menu_dispatches_and_quits(self) -> None:
        inputs = iter(["invalid", str(len(build.MENU)), "q"])
        dispatched: list[list[str]] = []

        def fake_dispatch(argv: list[str]) -> int:
            dispatched.append(argv)
            return 0

        rc = build.run_menu(input_fn=lambda _: next(inputs), dispatch=fake_dispatch)
        self.assertEqual(rc, 0)
        self.assertEqual(dispatched, [["info"]])

    def test_page_urls_includes_localhost(self) -> None:
        urls = build.page_urls(5173, lan=False, query="?profile")
        self.assertEqual(urls, ["http://localhost:5173/?profile"])


if __name__ == "__main__":
    unittest.main()
