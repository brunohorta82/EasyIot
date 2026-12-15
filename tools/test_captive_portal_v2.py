#!/usr/bin/env python3
"""Captive portal v2 with the firmware flavor (HANDOFF step 3).

* tools/test_captive_template.cpp, built with the host compiler against
  include/CaptiveTemplate.h: tokens are replaced at every chunk size, unknown
  braces (CSS, JS) pass through, values are written once, never re-expanded.
* The template (webpanel/captive/portal.html) only uses tokens the handler
  sets, has no external resource, and its embedded copy stays within 8 KB gzip.
* Every release env names its flavor label; /config and /api/info report
  flavor, flavorLabel and chip.
"""

from __future__ import annotations

import gzip
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent
HTML = (ROOT / "webpanel" / "captive" / "portal.html").read_text(encoding="utf-8")
SERVER = (ROOT / "src" / "WebServer.cpp").read_text(encoding="utf-8")
CONFIG = (ROOT / "src" / "ConfigOnofre.cpp").read_text(encoding="utf-8")
PORTAL = (ROOT / "src" / "SetupPortal.cpp").read_text(encoding="utf-8")
PIO = (ROOT / "platformio.ini").read_text(encoding="utf-8")


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


class TemplateHostTest(unittest.TestCase):
    def test_template_stream(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_captive_template"
            subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_captive_template.cpp"),
                 "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class PortalTemplateTests(unittest.TestCase):
    def test_every_token_is_set_by_the_handler(self) -> None:
        tokens = set(re.findall(r"\{([A-Z]{2})\}", HTML))
        self.assertEqual(tokens, {"FL", "FI", "CH", "FW", "NM", "MA", "TH", "SC", "RS"})
        for token in tokens:
            self.assertIn(f'page->set("{token}"', SERVER, token)

    def test_identity_card_is_first_content_without_js(self) -> None:
        s1 = HTML.split('id="s1"', 1)[1].split("</section>", 1)[0]
        for token in ("{FL}", "{FI}", "{CH}", "{FW}", "{NM}", "{MA}"):
            self.assertIn(token, s1)
        self.assertIn("Este equipamento", s1)

    def test_no_external_resources(self) -> None:
        self.assertNotRegex(HTML, r'(src|href)="https?://')
        self.assertNotIn("@import", HTML)

    def test_embedded_copy_is_the_minified_template_within_budget(self) -> None:
        header = (ROOT / "include" / "CaptivePortalHtml.h").read_text(encoding="utf-8")
        body = header.split("PROGMEM = {", 1)[1].split("};", 1)[0]
        data = bytes(int(b, 16) for b in re.findall(r"0x([0-9a-f]{2})", body))
        text = data.decode("utf-8")
        self.assertEqual(set(re.findall(r"\{([A-Z]{2})\}", text)), set(re.findall(r"\{([A-Z]{2})\}", HTML)))
        self.assertLessEqual(len(gzip.compress(data, compresslevel=9, mtime=0)), 8192)


class FlavorTests(unittest.TestCase):
    def test_every_release_env_has_a_label(self) -> None:
        matrix = json.loads(subprocess.run(
            ["python3", str(ROOT / "tools" / "size_report.py"), "matrix"],
            check=True, capture_output=True, text=True).stdout)
        for entry in matrix["include"]:
            env = entry["env"]
            block = PIO.split(f"[env:{env}]", 1)[1].split("\n[", 1)[0]
            self.assertRegex(block, r"-D ONOFRE_FLAVOR_LABEL='\"[^\"']+\"'", env)

    def test_config_and_info_report_the_flavor(self) -> None:
        for field in ("flavor", "flavorLabel", "chip"):
            self.assertIn(f'root[F("{field}")]', CONFIG)
            self.assertIn(f'doc[JSON_KEY("{field}")]', PORTAL)
        self.assertIn("return otaVariantName();", CONFIG.split("const char *firmwareFlavor()", 1)[1][:200])


if __name__ == "__main__":
    unittest.main()
