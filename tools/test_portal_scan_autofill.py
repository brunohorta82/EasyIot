#!/usr/bin/env python3
"""Two reports from Nuno Barradas about the setup portal and the panel.

1. «Pesquisar redes nem sempre encontra»: an empty or failed sweep was reported at once as an
   empty list, and the page gave up after 18 s. The firmware now sweeps again (twice) before
   saying there is nothing, and the page waits long enough for that.
2. «As letras dos campos do MQTT não se nota o que se escreve»: browser autofill paints its own
   pale background but keeps the theme's light text. The fields keep their own colours now.
"""

from __future__ import annotations

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parent.parent
PORTAL_CPP = (ROOT / "src" / "SetupPortal.cpp").read_text(encoding="utf-8")
PORTAL_HTML = (ROOT / "webpanel" / "captive" / "portal.html").read_text(encoding="utf-8")
CSS = (ROOT / "webpanel" / "css" / "styles.css").read_text(encoding="utf-8")


class ScanRetries(unittest.TestCase):
    def test_an_empty_sweep_is_swept_again_before_reporting(self) -> None:
        self.assertIn("constexpr uint8_t kScanEmptyRetries = 2;", PORTAL_CPP)
        body = PORTAL_CPP[PORTAL_CPP.index("void serviceScan(Context *context, uint32_t now)"):]
        body = body[:body.index("\n}\n")]
        retry = body[body.index("if (found <= 0)"):]
        self.assertIn("context->scanRetries < kScanEmptyRetries", retry)
        self.assertIn("context->scanRequested = true;", retry)
        # A timed-out sweep goes the same way instead of reporting nothing at once.
        self.assertIn("found = 0;", body[:body.index("if (found <= 0)")])
        # A sweep that found networks resets the count.
        self.assertIn("context->scanRetries = 0;", body)

    def test_the_page_waits_for_the_retries(self) -> None:
        polls = int(re.search(r"c===202&&tries\+\+<(\d+)", PORTAL_HTML).group(1))
        # 1.5 s per poll: room for three sweeps of a few seconds each, plus a busy radio.
        self.assertGreaterEqual(polls * 1.5, 40)


class AutofillStaysReadable(unittest.TestCase):
    def test_the_panel_keeps_its_field_colours(self) -> None:
        self.assertIn("input:-webkit-autofill", CSS)
        self.assertIn("-webkit-text-fill-color:var(--tx)", CSS)
        self.assertIn("box-shadow:0 0 0 1000px var(--s2) inset", CSS)

    def test_the_portal_keeps_its_field_colours_in_both_themes(self) -> None:
        self.assertIn("-webkit-text-fill-color:#fff", PORTAL_HTML)
        self.assertIn("-webkit-text-fill-color:#1b1b1c", PORTAL_HTML)


if __name__ == "__main__":
    unittest.main()
