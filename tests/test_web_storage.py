"""All GitHub Pages sites of one owner share one browser storage, so every name must be ours and no delete may be global."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]
FILES = sorted([*(ROOT / "web").rglob("*.js"), *(ROOT / "web").rglob("*.html"), *(ROOT / "src/host").glob("*.cpp"),
                *(ROOT / "src/platform").glob("*.cpp")])

# The first argument of each call that names something in the browser's storage.
NAMED = re.compile(r"(?:(?:local|session)Storage\.(?:getItem|setItem|removeItem)|indexedDB\.(?:open|deleteDatabase)"
                   r"|caches\.(?:open|delete)|getFileHandle|getDirectoryHandle|removeEntry)\(\s*([^,)]+)")
MOUNT = re.compile(r"FS\.mount\(\s*IDBFS\s*,[^,]*,\s*([^,)]+)\)")
GLOBAL = re.compile(r"(?:local|session)Storage\.clear\(|indexedDB\.databases\(|caches\.keys\("
                    r"|(?:local|session)Storage\[|Clear-Site-Data")


def value(argument: str, text: str) -> str:
    """The literal behind an argument: a quoted text, or a constant of the same file."""
    argument = argument.strip()
    if argument[0] not in "'\"":
        found = re.search(rf"\b(?:var|let|const)\s+{re.escape(argument)}\s*=\s*(['\"][^'\"]*['\"])", text)
        if not found:
            return f"<unknown: {argument}>"
        argument = found[1]
    return argument.strip("'\"")


def problems(text: str) -> list[str]:
    found = [f"global access: {match[0]}" for match in GLOBAL.finditer(text)]
    for pattern, prefix in ((NAMED, r"hell2k[-_.]"), (MOUNT, r"/hell2k/")):
        found += [name for name in (value(match[1], text) for match in pattern.finditer(text))
                  if not re.match(prefix, name)]
    return found


class WebStorageTests(unittest.TestCase):
    def test_every_name_is_ours(self):
        for file in FILES:
            with self.subTest(file=file.relative_to(ROOT).as_posix()):
                self.assertEqual(problems(file.read_text(encoding="utf-8")), [])

    def test_the_check_sees_the_real_names(self):
        text = "\n".join(file.read_text(encoding="utf-8") for file in FILES)
        self.assertGreaterEqual(len(NAMED.findall(text)), 8)
        self.assertEqual(len(MOUNT.findall(text)), 1)

    def test_page_and_runtime_use_the_same_save_folder(self):
        for name in ("web/scripts/portal.js", "web/scripts/memory_card.js"):
            text = (ROOT / name).read_text(encoding="utf-8")
            self.assertEqual(value("SAVE_ROOT", text), "/hell2k/ms0/PSP/SAVEDATA", name)
        self.assertIn('"/hell2k/ms0"', (ROOT / "src/host/main.cpp").read_text(encoding="utf-8"))

    def test_bad_code_is_refused(self):
        for text in ("localStorage.clear()", "localStorage.getItem('pspweb-ui')", "indexedDB.deleteDatabase(name)",
                     "var S = '/game/ms0'; FS.mount(IDBFS, {}, S)", "caches.keys()", "root.removeEntry('game.iso')"):
            self.assertTrue(problems(text), text)
