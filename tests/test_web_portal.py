import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
CMAKE = shutil.which("cmake")


@unittest.skipUnless(CMAKE, "CMake is required to exercise web portal staging")
class WebPortalTests(unittest.TestCase):
    def setUp(self):
        workspace = tempfile.TemporaryDirectory()
        self.addCleanup(workspace.cleanup)
        self.root = Path(workspace.name)
        self.source = self.root / "source"
        self.build = self.root / "build"
        self.publish = self.root / "publish"

        self.assets = json.loads((ROOT / "web/assets.json").read_text(encoding="utf-8"))
        self.config = json.loads((ROOT / "config/web-portal.json").read_text(encoding="utf-8"))
        for relative in (
            "cmake/WebPortal.cmake", "web/index.html", "web/assets.json",
            f"web/themes/{self.config['theme']}.css", *self.assets.values(),
        ):
            target = self.source / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / relative, target)

        (self.source / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.24)\n"
            "project(web_portal_test NONE)\n"
            "set(HELL2K_ZERO_PRELOAD ON)\n"
            "set(HELL2K_PURE_INTERPRETER ON)\n"
            "include(cmake/WebPortal.cmake)\n"
            "hell2k_prepare_web_portal()\n",
            encoding="utf-8",
        )

    def cmake(self, *args):
        result = subprocess.run([CMAKE, *args], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def configure(self):
        (self.source / "config/web-portal.json").write_text(json.dumps(self.config), encoding="utf-8")
        self.cmake("-S", self.source, "-B", self.build)
        return (self.build / "portal-shell.html").read_text(encoding="utf-8")

    def install(self):
        # The real build writes these runtime files after the portal is configured.
        for filename in ("index.html", "index.js", "index.wasm", "index.data"):
            (self.build / filename).write_bytes(b"fixture")
        self.cmake("--install", self.build, "--component", "web-portal", "--prefix", self.publish)
        return {file.relative_to(self.publish).as_posix() for file in self.publish.rglob("*") if file.is_file()}

    def test_theme_and_allowlisted_assets_are_installed(self):
        html = self.configure()
        self.assertIn('href="./styles/theme.css"', html)
        self.assertIn("{{{ SCRIPT }}}", html)
        self.assertIn(f'<a href="{self.config["donationUrl"]}"', html)
        self.assertEqual(
            self.install(),
            {*self.assets, "index.html", "index.js", "index.wasm", "styles/theme.css"},
        )

    def test_feature_switches_and_theme_free_build(self):
        self.config.update(
            theme="", projectName='Test & "Play"', nativeDownloads=False,
            memoryCardSync=False, firefoxNotice=False, mobileNotice=False, donationUrl="",
        )
        html = self.configure()
        self.assertIn("Test &amp; &quot;Play&quot;", html)
        for attribute in ("native-downloads", "memory-card-sync", "firefox-notice", "mobile-notice"):
            self.assertIn(f'data-{attribute}="false"', html)
        self.assertIn('data-donation-url=""', html)  # the style hides the donation line
        self.assertNotIn("styles/theme.css", html)
        self.assertNotIn("styles/theme.css", self.install())
