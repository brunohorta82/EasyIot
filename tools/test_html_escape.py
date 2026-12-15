#!/usr/bin/env python3
"""XSS through a neighbour's Wi-Fi name in the captive portal.

The scan list (GET /?sc) wrote WiFi.SSID(i) straight into the HTML, so a
network called <img src=x onerror=...> ran script in the setup page of every
device nearby. Two parts:

* tools/test_html_escape.cpp, built with the host compiler against
  include/HtmlEscape.h: & < > " ' become entities, UTF-8 is untouched.
* Source contracts for the captive handler: the SSID and the stored name only
  reach the page through htmlEscapeAppend, and the SSID is substituted last so
  a name like "{r}" cannot pull the other placeholders into it.
"""

from __future__ import annotations

from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent
WEB_SERVER = ROOT / "src" / "WebServer.cpp"


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


class HtmlEscapeHostTest(unittest.TestCase):
    def test_escape(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_html_escape"
            subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_html_escape.cpp"),
                 "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class CaptiveEscapeContract(unittest.TestCase):
    def setUp(self) -> None:
        self.server = WEB_SERVER.read_text(encoding="utf-8")

    def test_ssid_is_escaped_and_substituted_last(self) -> None:
        self.assertNotIn('item.replace("{v}", WiFi.SSID(', self.server)
        self.assertIn("htmlEscapeAppend(ssidHtml, WiFi.SSID(indices[i]).c_str())", self.server)
        block = self.server.split('String item = FPSTR(HTTP_ITEM);', 1)[1].split("scan += item;", 1)[0]
        self.assertLess(block.index('item.replace("{i}"'), block.index('item.replace("{v}", ssidHtml)'))
        self.assertLess(block.index('item.replace("{r}"'), block.index('item.replace("{v}", ssidHtml)'))

    def test_stored_name_is_escaped(self) -> None:
        self.assertNotIn('form.replace("{n}", config.nodeId)', self.server)
        self.assertNotIn('String(config.nodeId) + ".local"', self.server)
        self.assertIn("htmlEscapeAppend(nameHtml, config.nodeId)", self.server)


if __name__ == "__main__":
    unittest.main()
