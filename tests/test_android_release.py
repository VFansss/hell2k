"""Guards the Android packaging rules that would silently hurt players when broken."""

import re
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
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


if __name__ == "__main__":
    unittest.main()
