"""Unit and regression tests for build.py: commands, menu, groups of builds, workflows, release notes."""

from __future__ import annotations

import contextlib
import io
import json
import re
import shlex
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

import build  # type: ignore[import-not-found]


class BuildCliTests(unittest.TestCase):
    def test_chains_use_existing_commands(self) -> None:
        parser = build.build_parser()
        for category, commands in build.all_commands().items():
            for command in commands:
                self.assertNotEqual(bool(command.func), bool(command.chain), command.name)
                for step in command.chain:
                    parser.parse_args(step.split())

    def test_builds_patch_again_when_the_patches_change(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            framework, patch = Path(folder) / "PSPRecomp", Path(folder) / "0001.patch"
            patch.write_bytes(b"one\n")
            with mock.patch.object(build, "FRAMEWORK_DIR", framework), \
                    mock.patch.object(build, "ROOT", Path(folder)), \
                    mock.patch.object(build, "_git_lines", return_value=["f6e7d41"]), \
                    mock.patch.object(build, "framework_patches", return_value=[patch]):
                self.assertEqual(build.framework_state(), "missing")
                framework.mkdir()
                (framework / "CMakeLists.txt").touch()
                self.assertEqual(build.framework_state(), "out of date", "never patched")
                (framework / build.FRAMEWORK_STAMP).write_text(build.framework_stamp())
                patch.write_bytes(b"one\r\n")
                self.assertEqual(build.framework_state(), "ready", "line endings do not matter")
                patch.write_bytes(b"two\n")
                self.assertEqual(build.framework_state(), "out of date")
                with mock.patch.object(build, "run") as run, contextlib.redirect_stdout(io.StringIO()):
                    build.need_framework()
                self.assertEqual([next(w for w in ("stash", "submodule", "apply") if w in call.args[0])
                                  for call in run.call_args_list], ["stash", "submodule", "apply"])
                self.assertEqual(build.framework_state(), "ready")

    def test_menu_shows_only_this_system(self) -> None:
        for category, commands in build.menu_sections().items():
            self.assertLess(len(commands), 10, f"{category}: two-digit numbers end at 9")
            self.assertTrue(all(build.works_here(c) for c in commands), category)
        self.assertEqual(list(build.COMMANDS)[-1], "chain", "chains are the last numbered section")
        self.assertFalse(any(command.internal for _, command in build.menu_entries().values()))

    def test_menu_shows_every_command(self) -> None:
        with contextlib.redirect_stdout(io.StringIO()) as out:
            build.print_menu()
        for category, commands in build.all_commands().items():
            for command in filter(build.works_here, commands):
                self.assertRegex(out.getvalue(), rf"build\.py {category} {command.name}\n")

    def test_first_run_command_has_a_number(self) -> None:
        self.assertEqual(build.menu_entries()["21"][1].name, build.SYSTEM)

    def test_steps_are_described_from_the_chain(self) -> None:
        self.assertEqual(build.describe(["build web", "run web"]), "BUILD > RUN")
        self.assertEqual(build.describe(["check legal", "check cpp"]), "CHECK legal + cpp")
        self.assertEqual(build.describe(["chain check-all", "build web", "build android"]),
                         "CHECK all > BUILD web + android")

    def test_a_command_for_another_system_is_refused(self) -> None:
        other = next(s for s in build.SYSTEMS if s != build.SYSTEM)
        with contextlib.redirect_stderr(io.StringIO()) as err:
            self.assertEqual(build.main(["build", other]), 1)
        self.assertIn("works only on", err.getvalue())

    def test_build_groups_keep_private_and_public_apart(self) -> None:
        builds = [build.Command("web", "", print), build.Command("web-private", "", print, private=True)]
        made = build.group_commands({"release": ["web"], "private": ["web-private"], "testing": []}, builds)
        self.assertEqual({c.name: c.chain for c in made}, {
            "for-release": ("chain check-all", "build web"), "for-private": ("build web-private",)})
        for wrong in ({"release": ["web-private"]}, {"testing": ["web-private"]}, {"private": ["web"]},
                      {"testing": ["typo"]}):
            with self.subTest(wrong), self.assertRaises(build.ToolError):
                build.group_commands(wrong, builds)

    def test_local_file_changes_only_testing(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "build-for.local.json"
            self.assertEqual(build.read_groups(path, ["testing"]), {})
            for text in ('{"release": ["web"]}', "[]", '{"testing": "web"}', "{"):
                path.write_text(text, encoding="utf-8")
                with self.subTest(text), self.assertRaises(build.ToolError):
                    build.read_groups(path, ["testing"])

    def test_chain_reports_what_this_system_cannot_build(self) -> None:
        other = build.Command("other", "", print, systems=("elsewhere",))
        here = build.Command("here", "", print)
        out = io.StringIO()
        with contextlib.redirect_stdout(out), mock.patch.object(build, "main", return_value=0) as steps, \
                mock.patch.object(build, "find_command", side_effect=lambda s: other if "other" in s else here):
            self.assertEqual(build.run_chain(["build other", "build here"]), 0)
            self.assertIn("SKIPPED build other", out.getvalue())
            with self.assertRaises(build.ToolError):
                build.run_chain(["check here", "build other"])  # the check alone would look like a success
        self.assertEqual(steps.call_count, 1)

    def test_menu_dispatches_and_quits(self) -> None:
        answers = iter(["nope", "1", "19x", "11", "q"])
        calls: list[list[str]] = []
        with contextlib.redirect_stdout(io.StringIO()):
            build.run_menu(lambda _: next(answers), lambda argv: calls.append(argv) or 0)
        self.assertEqual(calls, [["build", "web"]])

    def test_chain_stops_at_the_first_failure(self) -> None:
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()), \
                mock.patch.object(build, "main", side_effect=[0, 3]) as steps:
            self.assertEqual(build.run_chain(["check legal", "check python", "check cpp"]), 3)
        self.assertEqual(steps.call_count, 2)

    def test_a_category_alone_is_not_a_success(self) -> None:
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(build.main(["check"]), 2)

    def test_workflows_use_existing_commands(self) -> None:
        parser = build.build_parser()
        for path in sorted((ROOT / ".github").rglob("*.yml")):
            for line in path.read_text(encoding="utf-8").splitlines():
                match = re.search(r"python3? build\.py ([^|&;>#)]+)", line)
                if match and not line.lstrip().startswith("#"):
                    with self.subTest(file=path.name, line=line.strip()):
                        try:
                            parser.parse_args(shlex.split(match[1]))
                        except SystemExit:
                            self.fail("build.py does not accept this command")

    def test_bump(self) -> None:
        self.assertEqual(build.bumped("1.2.3", "patch"), "1.2.4")
        self.assertEqual(build.bumped("1.2.3", "minor"), "1.3.0")
        with self.assertRaises(build.ToolError):
            build.bumped("1.2.3-rc.1", "patch")

    def test_ranges(self) -> None:
        cases = {"bytes=0-9": (0, 9), "bytes=90-": (90, 99), "bytes=-10": (90, 99), "bytes=5-500": (5, 99),
                 "bytes=100-": None, "bytes=-0": None, "bytes=-": None, "junk": None}
        for header, expected in cases.items():
            self.assertEqual(build.parse_range(header, 100), expected, header)

    def test_page_urls_includes_localhost(self) -> None:
        urls = build.page_urls(5173, lan=False, query="?profile")
        self.assertEqual(urls, ["http://localhost:5173/?profile"])

    def test_release_notes_parser(self) -> None:
        args = build.build_parser().parse_args(["project", "release-notes", "v0.1.0"])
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

    def test_release_workflow_builds_what_the_list_says_and_nothing_private(self) -> None:
        release = json.loads((ROOT / "config" / "build-for.json").read_text(encoding="utf-8"))["release"]
        folder = ROOT / ".github" / "workflows"
        built = re.findall(r"build\.py build ([\w-]+)", (folder / "release.yml").read_text(encoding="utf-8"))
        self.assertEqual(sorted(built), sorted(release))
        private = [c.name for commands in build.all_commands().values() for c in commands if c.private]
        for path in folder.glob("*.yml"):
            text = path.read_text(encoding="utf-8")
            for name in private:
                self.assertNotRegex(text, rf"build\.py \w+ {name}\b", path.name)

    def test_private_builds_have_their_own_folders(self) -> None:
        ignored = (ROOT / ".gitignore").read_text(encoding="utf-8").splitlines()
        self.assertLessEqual({"build/", "dist/", "private/", "work/"}, set(ignored))
        self.assertNotIn(build.DIST_DIR, build.PRIVATE_DIR.parents, "publishing all of dist/ must be safe")
        for command in build.COMMANDS["build"]:
            self.assertEqual(command.private, "private" in command.name, command.name)
            self.assertEqual(build.output_dir(command.name).parent == build.PRIVATE_DIR, command.private, command.name)

    def test_private_windows_is_the_public_program_plus_the_game(self) -> None:
        """Checked with stand-ins: private builds are never compiled by tests."""
        with tempfile.TemporaryDirectory() as tmp:
            built, disc = Path(tmp) / "built", Path(tmp) / "disc"
            built.mkdir()
            disc.mkdir()
            (built / f"hell2k{build.EXE}").write_bytes(b"program")
            (disc / "data").write_bytes(b"game")
            with mock.patch.multiple(build, PRIVATE_DIR=Path(tmp) / "private", DISC_DIR=disc,
                                     missing_dlls=mock.Mock(return_value=[]), need_game=mock.DEFAULT,
                                     need_game_code=mock.DEFAULT, build_preset=mock.DEFAULT) as fake, \
                    contextlib.redirect_stdout(io.StringIO()):
                fake["build_preset"].return_value = built
                args = build.argparse.Namespace(jobs=0)
                build.cmd_private_windows(args)
                fake["need_game_code"].assert_not_called()
                self.assertEqual(fake["build_preset"].call_args.args[0], "windows")
                folder = Path(tmp) / "private" / "windows-private" / "hell2k"
                self.assertTrue((folder / f"hell2k{build.EXE}").is_file())
                self.assertTrue((folder / "game" / "disc" / "data").is_file())
                build.cmd_private_windows(args, recompiled=True)
                fake["need_game_code"].assert_called_once()
                self.assertEqual(fake["build_preset"].call_args.args[0], "windows-private-recompiled")

    def test_output_holds_only_the_last_build(self) -> None:
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(build, "DIST_DIR", Path(tmp)):
            (build.new_output("windows") / "hell2k-0.0.1-windows-x64.zip").touch()
            self.assertEqual(list(build.new_output("windows").iterdir()), [])

    def test_package_names_say_version_system_and_processor(self) -> None:
        with mock.patch.object(build, "project_version", return_value="1.2.3"):
            self.assertEqual(build.package_name("windows", "x64"), "hell2k-1.2.3-windows-x64")
            self.assertEqual(build.package_name("android", build.apk_machine("arm64-v8a,x86_64"), "debug"),
                             "hell2k-1.2.3-android-arm64-x64-debug")

    def test_private_commands_say_do_not_redistribute(self) -> None:
        for category in ("build", "run"):
            for command in build.COMMANDS[category]:
                before = f"{category.upper()} - " if command.internal else ""
                self.assertEqual(command.title(category).startswith(f"{before}{build.PRIVATE_MARK} "),
                                 "private" in command.name, command.name)
        self.assertIn(build.PRIVATE_MARK, build.find_command("chain for-private").title("chain"))

    def test_old_names_point_to_real_commands(self) -> None:
        for old, new in build.OLD_NAMES.items():
            self.assertEqual(build.find_command(new).name, new.split()[1])
            with contextlib.redirect_stderr(io.StringIO()) as err:
                self.assertEqual(build.main([old]), 1)
            self.assertIn(new, err.getvalue())

    def test_a_program_missing_its_dlls_is_refused(self) -> None:
        with tempfile.TemporaryDirectory() as tmp, \
                mock.patch.object(build, "windows_imports", return_value=["libstdc++-6.dll", "api-ms-win-crt-a.dll"]):
            (Path(tmp) / "hell2k.exe").write_bytes(b"")
            self.assertEqual(build.missing_dlls(Path(tmp)), ["libstdc++-6.dll"])
            (Path(tmp) / "libstdc++-6.dll").write_bytes(b"")
            self.assertEqual(build.missing_dlls(Path(tmp)), [])

    def test_building_guide_covers_every_command(self) -> None:
        guide = (ROOT / "BUILDING.md").read_text(encoding="utf-8")
        for category, commands in build.all_commands().items():
            for command in commands:
                if command.systems and "windows" not in command.systems:
                    continue  # the guide shows Windows as the example
                self.assertRegex(guide, rf"build\.py {category} {command.name}[ `]", "document it in BUILDING.md")

    def test_version_file_is_valid_semver(self) -> None:
        version_file = ROOT / "VERSION"
        self.assertTrue(version_file.is_file(), "Root VERSION file must exist")
        version = version_file.read_text(encoding="utf-8").strip()
        self.assertRegex(version, r"^\d+\.\d+\.\d+(-[0-9A-Za-z.-]+)?$")


if __name__ == "__main__":
    unittest.main()
