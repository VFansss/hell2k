import json
from pathlib import Path
import unittest


class TouchControlProfileTests(unittest.TestCase):
    def test_circle_is_available_in_every_lite_profile(self):
        path = Path(__file__).resolve().parents[1] / "config" / "controls.json"
        controls = json.loads(path.read_text(encoding="utf-8"))
        profiles = {"default": controls["default"], **controls["overlays"]}
        for name, profile in profiles.items():
            with self.subTest(profile=name):
                self.assertIs(profile["circle"], True)
