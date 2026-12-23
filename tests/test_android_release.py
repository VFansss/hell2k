"""Guards the Android packaging rules that would silently hurt players when broken."""

import re
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

import build  # noqa: E402

ANDROID = "{http://schemas.android.com/apk/res/android}"
MAIN = ROOT / "android" / "app" / "src" / "main"


class AndroidReleaseTests(unittest.TestCase):
    def test_backup_keeps_saves_and_skips_game_data(self) -> None:
        app = ET.parse(MAIN / "AndroidManifest.xml").getroot().find("application")
        self.assertEqual(app.get(ANDROID + "fullBackupContent"), "@xml/backup_rules")
        self.assertEqual(app.get(ANDROID + "dataExtractionRules"), "@xml/data_extraction_rules")

        rules = ET.parse(MAIN / "res/xml/data_extraction_rules.xml").getroot()
        sections = [ET.parse(MAIN / "res/xml/backup_rules.xml").getroot(), *rules]
        self.assertEqual([s.tag for s in sections], ["full-backup-content", "cloud-backup", "device-transfer"])

        # The folder names come from GameFiles.java, so a rename there fails here.
        source = (MAIN / "java/org/hell2k/app/GameFiles.java").read_text(encoding="utf-8")
        names = dict(re.findall(r'String (\w+_DIR) = "([^"]+)"', source))
        excluded = {names["DISC_DIR"] + "/", names["DISC_DIR"] + "_staging/", names["MS0_DEBUG_DIR"] + "/"}
        for section in sections:
            self.assertEqual({rule.get("path") for rule in section}, excluded, section.tag)

    def test_public_apk_is_a_signed_release_build(self) -> None:
        workflow = (ROOT / ".github/workflows/release.yml").read_text(encoding="utf-8")
        self.assertIn("build.py build android-release", workflow)
        self.assertIn("HELL2K_ANDROID_KEYSTORE_BASE64", workflow)
        package = (ROOT / "build.py").read_text(encoding="utf-8").split("def cmd_android_release")[1].split("\ndef ")[0]
        self.assertIn('build_apk("release"', package)
        self.assertIn("apksigner", package)

    def test_signing_file(self) -> None:
        with tempfile.TemporaryDirectory() as tmp, mock.patch.dict(build.os.environ), \
                mock.patch.object(build, "SIGNING_FILE", Path(tmp) / "signing.properties") as path:
            build.os.environ.pop("HELL2K_ANDROID_KEYSTORE_PATH", None)
            self.assertEqual(build.signing_values(), {}, "without the file the APK is unsigned")
            text = ("hell2k.android.keystore.path=k.jks\nhell2k.android.keystore.password=a=b\\c#\n"
                    "hell2k.android.key.alias = hell2k\nhell2k.android.key.password=")
            path.write_text(text + "top-secret\n", encoding="utf-8")
            with self.assertRaisesRegex(build.ToolError, "k.jks not found"):
                build.signing_values()
            (Path(tmp) / "k.jks").touch()
            self.assertEqual(build.signing_values(), {
                "HELL2K_ANDROID_KEYSTORE_PATH": str(Path(tmp) / "k.jks"), "HELL2K_ANDROID_KEYSTORE_PASSWORD": "a=b\\c#",
                "HELL2K_ANDROID_KEY_ALIAS": "hell2k", "HELL2K_ANDROID_KEY_PASSWORD": "top-secret"})
            path.write_text(text, encoding="utf-8")
            with self.assertRaises(build.ToolError) as error:
                build.signing_values()
            self.assertIn("hell2k.android.key.password", str(error.exception))
            self.assertNotIn("a=b", str(error.exception), "errors never show a password")
            build.os.environ["HELL2K_ANDROID_KEYSTORE_PATH"] = "from CI"
            self.assertEqual(build.signing_values(), {})


if __name__ == "__main__":
    unittest.main()
