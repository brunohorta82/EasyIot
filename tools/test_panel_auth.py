#!/usr/bin/env python3
"""Web panel password, optional and off by default (9.275): host test of
include/PanelAuth.h and the source contracts that wire it into the firmware
and the panel.

Like a Shelly, the panel and its HTTP API answer without a password unless the
user turns on «Proteger o painel com palavra-passe». An empty apiPassword is
that choice; admin / xpto, the default every board had until 9.274, loads as no
password, and a password the user chose keeps protecting the panel.
"""

from __future__ import annotations

from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest
import firmware_source
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parent.parent


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _read(*parts: str) -> str:
    return firmware_source.read(ROOT.joinpath(*parts))


def _function(source: str, signature: str) -> str:
    start = source.index(signature)
    end = source.index("\n}\n", start)
    return source[start:end]


class PanelAuthHostTest(unittest.TestCase):
    def test_rules(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_panel_auth"
            build = subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1", "-I", str(ROOT / "include"),
                 str(ROOT / "tools" / "test_panel_auth.cpp"), "-o", str(binary)],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


class PanelAuthFirmwareTest(unittest.TestCase):
    def setUp(self) -> None:
        self.web = _read("src", "WebServer.cpp")
        self.config = _read("src", "ConfigOnofre.cpp")
        self.constants = _read("include", "Constants.h")

    def test_new_boards_have_no_password(self) -> None:
        self.assertRegex(self.constants, r'constexpr const char \*apiPassword\{""\};')
        self.assertNotIn('"xpto"', self.constants)

    def test_open_panel_skips_the_challenge(self) -> None:
        body = _function(self.web, "bool authorizeRequest(")
        skip = body.index("if (!panelauth::required(webApiPassword))")
        self.assertIn("return true;", body[skip:skip + 80])
        self.assertLess(skip, body.index("request->authenticate(webApiUser"))
        # Still the one place that authenticates: every route goes through it.
        self.assertEqual(self.web.count("request->authenticate(webApiUser"), 1)

    def test_old_files_load_open(self) -> None:
        self.assertIn('panelauth::fromStored(doc["apiPassword"].as<const char *>())', self.config)
        self.assertNotIn('doc["apiPassword"] | constantsConfig::apiPassword', self.config)

    def test_file_keeps_its_format(self) -> None:
        # Written only when there is one: an older firmware reads the absence
        # as its own admin / xpto default after a downgrade.
        self.assertIn('if (panelauth::required(apiPassword))\n    doc["apiPassword"] = apiPassword;', self.config)
        self.assertIn('if (panelauth::required(apiPassword))\n    restoredConfig["apiPassword"] = apiPassword;', self.config)

    def test_update_follows_api_auth(self) -> None:
        update = _function(self.config, "ConfigUpdateResult ConfigOnofre::update(")
        check = update.index("panelauth::updateAcceptable(")
        self.assertLess(check, update.index("tryBeginConfigUpdate()"), "refused before anything changes")
        self.assertIn("panelauth::afterUpdate(", update)
        scalar = _function(self.config, "bool validateConfigScalarTypes(")
        self.assertIn('root["apiAuth"]', scalar)
        self.assertIn("apiAuthValue.is<bool>()", scalar)
        # A change of the protection restarts, as a credential change always did.
        self.assertIn("strcmp(previousApiPassword, apiPassword) != 0", update)

    def test_config_says_whether_never_what(self) -> None:
        body = _function(self.config, "void ConfigOnofre::json(")
        self.assertIn('root["apiAuth"] = panelauth::required(apiPassword);', body)
        # Only for the panel: the cloud sync (allFields false) is unchanged.
        self.assertGreater(body.index('root["apiAuth"]'), body.index("if (allFields)"))
        for secret in ("apiPassword", "wifiSecret", "mqttPassword", "cloudIOPassword", "accessPointPassword"):
            self.assertNotRegex(body, r'root\["' + secret + r'"\]', secret + " in GET /config")
        backup = _function(self.config, "bool ConfigOnofre::backup(")
        for secret in ("apiPassword", "wifiSecret", "mqttPassword", "cloudIOPassword", "accessPointPassword"):
            self.assertNotIn('"' + secret + '"', backup, secret + " in GET /backup")


class PanelAuthPanelTest(unittest.TestCase):
    def setUp(self) -> None:
        self.js = panel_js()
        self.html = (ROOT / "webpanel" / "index.html").read_text(encoding="utf-8")

    def test_switch_in_access_card(self) -> None:
        card = self.html[self.html.index("<h3>Acesso ao painel</h3>"):]
        card = card[:card.index('<div class="card"')]
        self.assertIn('id="s-apiAuth"', card)
        self.assertIn('aria-checked="false"', card)
        self.assertIn("Proteger o painel com palavra-passe", card)
        self.assertIn('<div id="s-apiBox" hidden>', card)
        self.assertLess(card.index('id="s-apiBox"'), card.index('id="s-apiPw"'))

    def test_save_sends_api_auth(self) -> None:
        self.assertIn('body.apiAuth = $("s-apiAuth").getAttribute("aria-checked") === "true";', self.js)
        self.assertIn("if (body.apiAuth && $(\"s-apiPw\").value) body.apiPassword", self.js)
        self.assertIn("Para proteger o painel, escolhe uma palavra-passe.", self.js)
        self.assertIn("setApiAuth(!!config.apiAuth);", self.js)

    def test_generated_headers_follow(self) -> None:
        index_js = (ROOT / "include" / "IndexJs.h").read_bytes()
        index_html = (ROOT / "include" / "IndexHtml.h").read_bytes()
        self.assertTrue(index_js and index_html)
        # Regenerated, not hand-edited: html_converter.py writes both.
        self.assertTrue(re.search(rb"PROGMEM", index_js))


if __name__ == "__main__":
    unittest.main()
