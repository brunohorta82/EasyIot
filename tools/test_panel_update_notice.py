#!/usr/bin/env python3
"""The «version available» notice reaches boards whose flavor screen replaces Início.

The chip only existed in Início and in Sistema, so a LED strip or boiler board never showed it
(reported by Nuno).
"""

from __future__ import annotations

from pathlib import Path
import unittest

JS = Path(__file__).resolve().parent.parent / "webpanel" / "js"
INDEX = (JS / "index.js").read_text(encoding="utf-8")


def body(name: str) -> str:
    start = INDEX.index("function " + name + "(")
    return INDEX[start:INDEX.index("\n}\n", start)]


class UpdateNotice(unittest.TestCase):
    def test_every_flavor_header_has_the_slot(self) -> None:
        self.assertIn("updateSlot()", (JS / "flavor-base.js").read_text(encoding="utf-8"))
        # The motor screen builds its own header: with and without a configured gate.
        self.assertEqual((JS / "flavor-motor.js").read_text(encoding="utf-8").count("updateSlot()"), 2)

    def test_the_version_check_refreshes_menu_and_open_screen(self) -> None:
        check = body("checkForUpdate")
        self.assertIn("renderNav();", check)
        self.assertIn('querySelectorAll(".upd-slot")', check)

    def test_the_menu_marks_sistema_and_the_overflow_button(self) -> None:
        self.assertIn('it.key === "sistema" && updateAvailable()', body("navLink"))
        self.assertIn('more.some((i) => i.key === "sistema")', body("renderNav"))


if __name__ == "__main__":
    unittest.main()
