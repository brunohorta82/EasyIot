#!/usr/bin/env python3
"""The Início hero card on a phone: the two rings shrink with the card instead of pushing it wider.

Two fixed 150px rings and their gap need 314px. On a phone narrower than about 375px the card has
less than that inside its padding, the grid column grew to fit them, and the card (overflow hidden)
cut the second ring and the end of the «Ligado há» line.
"""

from __future__ import annotations

from pathlib import Path
import re
import unittest

CSS = (Path(__file__).resolve().parent.parent / "webpanel" / "css" / "styles.css").read_text(encoding="utf-8")


def rule(selector: str) -> str:
    match = re.search(r"(?m)^" + re.escape(selector) + r"\{([^}]*)\}", CSS)
    assert match, selector
    return match.group(1)


class HeroRings(unittest.TestCase):
    def test_the_hero_column_can_shrink_below_its_content(self) -> None:
        self.assertIn("grid-template-columns:minmax(0,1fr)", rule(".hero"))
        wide = re.search(r"@media\(min-width:760px\)\{\.hero\{([^}]*)\}", CSS).group(1)
        self.assertIn("minmax(0,1.25fr) minmax(0,1fr)", wide)

    def test_the_rings_shrink_with_the_card(self) -> None:
        self.assertIn("min-width:0", rule(".rings"))
        ring = rule(".rg")
        self.assertIn("flex:0 1 150px", ring)
        self.assertIn("min-width:0", ring)
        self.assertIn("aspect-ratio:1", ring)
        # No fixed width: min(44vw,150px) was 150px on every phone and never shrank.
        self.assertNotIn("width:min(", ring)

    def test_the_glow_is_not_cut_by_the_svg_box(self) -> None:
        # r=52 with an 8px stroke leaves 4 of 60 units; the 6px drop-shadow needs more.
        self.assertIn("overflow:visible", rule(".rg svg"))


if __name__ == "__main__":
    unittest.main()
