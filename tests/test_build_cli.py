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

    def test_release_notes_parser(self) -> None:
        args = build.build_parser().parse_args(["release-notes", "v0.1.0"])
        self.assertEqual(args.tag, "v0.1.0")
        self.assertIs(args.func, build.cmd_release_notes)

    def test_render_direct_commit_notes_groups_and_skips_pr_squashes(self) -> None:
        commits = [
            ("aaaa111", "feat(jit): add dynamic WebAssembly backend"),
            ("bbbb222", "fix(audio): eliminate sceAudio silence gaps"),
            ("cccc333", "perf: hoist overlay tag check"),
            ("dddd444", "docs: update compatibility matrix"),
            ("eeee555", "ci: deploy web-zero on push to master"),
            ("ffff666", "feat(save): cloud save sync (#42)"),
            ("9999000", "Misc cleanup without prefix"),
        ]
        out = build.render_direct_commit_notes(commits)
        self.assertIn("### Direct Commits", out)
        self.assertIn("#### Features\n- **jit:** add dynamic WebAssembly backend (`aaaa111`)", out)
        self.assertIn("#### Fixes\n- **audio:** eliminate sceAudio silence gaps (`bbbb222`)", out)
        self.assertIn("#### Performance\n- hoist overlay tag check (`cccc333`)", out)
        self.assertIn("#### Documentation\n- update compatibility matrix (`dddd444`)", out)
        self.assertIn("#### Maintenance\n- deploy web-zero on push to master (`eeee555`)", out)
        self.assertIn("#### Other\n- Misc cleanup without prefix (`9999000`)", out)
        self.assertNotIn("ffff666", out)

    def test_render_direct_commit_notes_empty(self) -> None:
        self.assertEqual(build.render_direct_commit_notes([]), "")
        self.assertEqual(build.render_direct_commit_notes([("1234567", "feat: merged PR (#7)")]), "")

    def test_patches_have_valid_utf8_mbox_headers(self) -> None:
        patches = sorted((ROOT / "patches").glob("*.patch"))
        self.assertGreater(len(patches), 0, "Expected at least one patch in patches/")
        for patch in patches:
            raw = patch.read_bytes()
            self.assertFalse(raw.startswith(b"\xff\xfe") or raw.startswith(b"\xfe\xff"),
                             f"{patch.name} must be UTF-8, not UTF-16")
            text = raw.decode("utf-8")
            head = "\n".join(text.splitlines()[:10])
            self.assertIn("From:", head, f"{patch.name} missing mbox 'From:' header for git am")
            self.assertIn("Subject:", head, f"{patch.name} missing mbox 'Subject:' header for git am")

    def test_version_file_is_valid_semver(self) -> None:
        import re

        version_file = ROOT / "VERSION"
        self.assertTrue(version_file.is_file(), "Root VERSION file must exist")
        version = version_file.read_text(encoding="utf-8").strip()
        self.assertRegex(version, r"^\d+\.\d+\.\d+(-[0-9A-Za-z.-]+)?$")


if __name__ == "__main__":
    unittest.main()
