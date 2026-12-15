#!/usr/bin/env python3
"""Quick wins of the panel redesign (HANDOFF step 2).

* Static files carry an ETag generated from their gzip bytes and are served
  with Cache-Control: no-cache, answering 304 with no body while unchanged.
* The overview paints a skeleton with the document, before /config answers.
* Every action that restarts the device ends in the "A reiniciar" overlay,
  which polls until the device is back with a new bootId and reloads itself,
  or says it did not come back after 90 s.
"""

from __future__ import annotations

import gzip
import importlib.util
from pathlib import Path
import re
import unittest
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parent.parent
SERVER = (ROOT / "src" / "WebServer.cpp").read_text(encoding="utf-8")
HTML = (ROOT / "webpanel" / "index.html").read_text(encoding="utf-8")
JS = panel_js()


def _converter():
    spec = importlib.util.spec_from_file_location("html_converter", ROOT / "tools" / "html_converter.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class StaticCacheTests(unittest.TestCase):
    def test_every_static_route_uses_its_etag(self) -> None:
        for name in ("index_html", "index_js", "styles_min_css"):
            self.assertIn(f"sizeof({name}), {name}_etag)", SERVER)

    def test_headers_carry_the_tag_of_their_bytes(self) -> None:
        conv = _converter()
        for header, name in (("IndexHtml.h", "index_html"), ("IndexJs.h", "index_js"), ("StylesMinCss.h", "styles_min_css"),
                             ("PinsJs.h", "pins_js"), ("WizardJs.h", "wizard_js"),
                             ("FlavorBaseJs.h", "flavor_base_js"), ("FlavorLedJs.h", "flavor_led_js"), ("FlavorHeatJs.h", "flavor_heat_js"), ("FlavorIrrigationJs.h", "flavor_irrigation_js"), ("FlavorDeyeJs.h", "flavor_deye_js")):
            text = (ROOT / "include" / header).read_text(encoding="utf-8")
            body = text.split("PROGMEM = {", 1)[1].split("};", 1)[0]
            data = bytes(int(b, 16) for b in re.findall(r"0x([0-9a-f]{2})", body))
            gzip.decompress(data)
            match = re.search(name + r'_etag\[\] PROGMEM = "\\"([0-9a-f]{12})\\"";', text)
            self.assertIsNotNone(match, header)
            self.assertEqual('"' + match.group(1) + '"', conv.asset_etag(data))

    def test_tag_changes_with_content(self) -> None:
        conv = _converter()
        self.assertNotEqual(conv.asset_etag(b"a"), conv.asset_etag(b"b"))
        self.assertRegex(conv.asset_etag(b"a"), r'^"[0-9a-f]{12}"$')


class SkeletonAndRestartTests(unittest.TestCase):
    def test_overview_starts_with_a_skeleton(self) -> None:
        self.assertIn('class="skel tile-skel"', HTML)
        self.assertIn('class="skel sensor-skel"', HTML)

    def test_restart_actions_reopen_by_themselves(self) -> None:
        self.assertIn('id="rb-ov"', HTML)
        self.assertGreaterEqual(JS.count("awaitRestart("), 8)
        for call in ('api("/reboot"', 'api("/load-defaults"', 'api("/restore"', 'api("/templates/change'):
            after = JS.split(call, 1)[1][:400]
            self.assertIn("awaitRestart(", after, call)
        watch = JS.split("function awaitRestart(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("90000", watch)
        self.assertIn("1500 : 3000", watch)
        self.assertIn("window.location.replace(", watch)
        self.assertIn("bootId", watch)


if __name__ == "__main__":
    unittest.main()
