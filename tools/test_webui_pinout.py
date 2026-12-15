#!/usr/bin/env python3
"""Source contracts for the «Pinos» screen of the v2 panel (webpanel/js/pins.js)."""

from pathlib import Path
import unittest
from panel_sources import panel_js


ROOT = Path(__file__).resolve().parents[1]


class WebUiPinoutContracts(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.pins = (ROOT / "webpanel/js/pins.js").read_text(encoding="utf-8")
        cls.js = panel_js()

    def test_board_comes_from_the_firmware(self) -> None:
        # The server is the last word on the pins; the panel keeps no table of its own.
        self.assertIn('api("/api/pins")', self.pins)
        self.assertIn("config.usablePins", self.pins)  # older firmware: the lists /config sends
        self.assertIn('loadScript("pins")', self.js)

    def test_every_state_keeps_its_words_and_its_class(self) -> None:
        self.assertIn('const st = o.cf ? "cf" : o.u ? "used" : o.rsv ? "rsv" : o.ino ? "ino" : "free"', self.pins)
        for words in ("Em conflito", "Em uso", "Livre · só entrada", "Livre", "Reservado"):
            self.assertIn(words, self.pins)

    def test_conflicts_ignore_the_shared_i2c_bus(self) -> None:
        self.assertIn("o.cf = owners.length > 1 && i2c.indexOf(p.g) < 0;", self.pins)


if __name__ == "__main__":
    unittest.main()
