"""The web, Windows and Android clients can only meet if they use the same relay address."""
from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
RELAY_URL = "https://relay-save-now.sss-net.workers.dev/v1/games/hell2k"
CLIENTS = (
    "web/scripts/memory_card.js",
    "src/platform/memory_card_sync.hpp",
    "src/platform/memory_card_sync.cpp",
    "android/app/src/main/java/org/hell2k/app/MemoryCardEngine.java",
)


class RelayUrlTests(unittest.TestCase):
    def test_every_client_uses_the_shared_relay(self) -> None:
        for client in CLIENTS:
            text = (ROOT / client).read_text(encoding="utf-8")
            urls = re.findall(r'https://[^"\s]*workers\.dev[^"\s]*', text)
            self.assertEqual(urls, [] if client.endswith(".cpp") else [RELAY_URL], client)

    def test_the_game_prefix_is_only_in_the_base_address(self) -> None:
        for client in CLIENTS:
            text = (ROOT / client).read_text(encoding="utf-8").replace(RELAY_URL, "")
            self.assertNotIn("/v1/", text, client)
            self.assertNotIn("/games/", text, client)


if __name__ == "__main__":
    unittest.main()
