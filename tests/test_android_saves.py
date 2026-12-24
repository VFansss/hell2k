"""Runs SavePaths.java, which decides what other Android apps can reach, on a plain JDK."""

import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

import build  # noqa: E402

MAIN = ROOT / "android" / "app" / "src" / "main"
ANDROID = "{http://schemas.android.com/apk/res/android}"
HARNESS = """package org.hell2k.app;
import java.io.File;
public class Harness {
    public static void main(String[] args) throws Exception {
        File root = new File(args[0]);
        for (int i = 1; i < args.length; i++) {
            String[] call = args[i].split("[|]", -1);
            String result;
            try {
                File file = SavePaths.resolve(root, call[0]);
                result = SavePaths.idOf(root, call.length > 1 ? SavePaths.newChild(file, call[1]) : file);
            } catch (java.io.FileNotFoundException e) { result = "refused"; }
            System.out.println(result);
        }
    }
}
"""


class AndroidSavesTests(unittest.TestCase):
    def test_nothing_outside_the_memory_card_is_reachable(self) -> None:
        try:
            java = build.find_java() / "bin"
        except build.ToolError as exc:
            self.skipTest(str(exc))
        with tempfile.TemporaryDirectory() as tmp:
            files = Path(tmp) / "files"
            (files / "ms0" / "PSP").mkdir(parents=True)
            (files / "ms0" / "PSP" / "BH2000.BIN").touch()
            for private in ("disc", "ms0_debug"):
                (files / private).mkdir()
            harness = Path(tmp) / "Harness.java"
            harness.write_text(HARNESS, encoding="utf-8")
            subprocess.run([str(java / f"javac{build.EXE}"), "-d", tmp, str(harness),
                            str(MAIN / "java/org/hell2k/app/SavePaths.java")], check=True)
            cases = {
                "ms0": "ms0", "ms0/PSP/BH2000.BIN": "ms0/PSP/BH2000.BIN", "ms0/PSP/../PSP": "ms0/PSP",
                "ms0/..": "refused", "ms0/../disc": "refused", "ms0/../ms0_debug": "refused",
                "ms0/PSP/../../disc": "refused", "ms0_debug": "refused", "disc": "refused", "": "refused",
                "ms0/PSP|NEW.BIN": "ms0/PSP/NEW.BIN", "ms0/PSP|BH2000.BIN": "ms0/PSP/BH2000 (1).BIN",
                "ms0/PSP|..": "refused", "ms0|../disc/x": "refused", "ms0|": "refused",
            }
            out = subprocess.run([str(java / f"java{build.EXE}"), "-cp", tmp, "org.hell2k.app.Harness",
                                  str(files / "ms0"), *cases], capture_output=True, text=True, check=True).stdout
            self.assertEqual(dict(zip(cases, out.splitlines(), strict=True)), cases)

    def test_only_the_system_picker_can_open_the_provider(self) -> None:
        provider = ET.parse(MAIN / "AndroidManifest.xml").getroot().find("application/provider")
        self.assertEqual(provider.get(ANDROID + "permission"), "android.permission.MANAGE_DOCUMENTS")
        self.assertEqual(provider.get(ANDROID + "authorities"), "${applicationId}.saves")
        source = (MAIN / "java/org/hell2k/app/SaveDocumentsProvider.java").read_text(encoding="utf-8")
        self.assertIn('getPackageName() + ".saves"', source)


if __name__ == "__main__":
    unittest.main()
