#!/usr/bin/env python3
"""Tests for the access-point setup JSON API used by the OnOfre apps.

The pure rules (scan dedupe/sort, disconnect reason -> state, request
validation, JSON spellings) are compiled and run on the host from
tools/test_setup_portal_logic.cpp. The radio and web-server side has no host
harness, so its contracts are checked at the source level, like the other
captive-portal tests.
"""

from __future__ import annotations

from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent
TEST_SOURCE = ROOT / "tools" / "test_setup_portal_logic.cpp"
LOGIC_SOURCE = ROOT / "src" / "SetupPortalLogic.cpp"
PORTAL_SOURCE = ROOT / "src" / "SetupPortal.cpp"
WEB_SERVER = ROOT / "src" / "WebServer.cpp"
CORE_WIFI = ROOT / "src" / "CoreWiFi.cpp"
CAPTIVE_HEADER = ROOT / "webpanel" / "captive" / "portal.html"
CONSTANTS = ROOT / "include" / "Constants.h"


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _read(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def _block(source: str, signature: str) -> str:
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 0
    for index in range(opening, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[opening + 1:index]
    raise AssertionError(f"unbalanced block after {signature}")


class SetupPortalLogicHostTest(unittest.TestCase):
    def test_rules_on_the_host(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_setup_portal_logic"
            base = [
                compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                "-I", str(ROOT / "include"),
                str(TEST_SOURCE), str(LOGIC_SOURCE), "-o", str(binary),
            ]
            build = subprocess.run(
                base[:1] + ["-fsanitize=address,undefined"] + base[1:],
                capture_output=True, text=True,
            )
            if build.returncode != 0:
                build = subprocess.run(base, capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("all checks passed", run.stdout)


class SetupPortalContracts(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.portal = _read(PORTAL_SOURCE)
        cls.server = _read(WEB_SERVER)
        cls.wifi = _read(CORE_WIFI)
        cls.captive = _read(CAPTIVE_HEADER)
        cls.constants = _read(CONSTANTS)

    def test_routes_are_the_agreed_ones(self) -> None:
        for route in ("/api/info", "/api/scan", "/api/wifi", "/api/wifi/status"):
            self.assertIn(f'PSTR("{route}")', self.portal)

    def test_captive_handler_answers_the_api_before_anything_else(self) -> None:
        # The captive handler takes every request on the AP (AP-only filter);
        # the API must be dispatched before it takes the lease or renders HTML.
        handler = _block(self.server, "void handleRequest(AsyncWebServerRequest *request)")
        api = handler.index("setupApiHandleRequest(request)")
        self.assertLess(api, handler.index("waitBeginFeatureAccess"))
        self.assertLess(api, handler.index("beginChunkedResponse"))
        self.assertIn("setupApiHandleBody(request, data, len, index, total);", self.server)
        captive = _block(self.server, "void setupCaptivePortal()")
        self.assertIn("setupPortalBegin();", captive)

    def test_template_list_is_exactly_the_captive_whitelist(self) -> None:
        info = _block(self.portal, "void handleInfo(AsyncWebServerRequest *request)")
        self.assertIn("isCaptiveTemplateAllowed(id)", info)
        self.assertIn("id = Template::NO_TEMPLATE + 1", info)
        self.assertIn("id <= Template::LED_STRIP_BOARD", info)
        # The loop's upper bound really is the last enum member.
        enum = re.search(r"enum Template\s*\{(.*?)\};", self.constants, re.DOTALL)
        self.assertIsNotNone(enum)
        members = [m.strip() for m in enum.group(1).split(",") if m.strip()]
        self.assertEqual(members[-1], "LED_STRIP_BOARD")

    def test_template_names_match_the_html_select(self) -> None:
        select = re.search(r'<select[^>]*name="t"[^>]*>(.*?)</select>', self.captive)
        self.assertIsNotNone(select)
        options = dict(re.findall(r'<option value="(\d+)">([^<]*)</option>', select.group(1)))
        enum = re.search(r"enum Template\s*\{(.*?)\};", self.constants, re.DOTALL)
        members = [m.strip() for m in enum.group(1).split(",") if m.strip()]
        table = re.search(r"kTemplateNames\[\] PROGMEM = \{(.*?)\};", self.portal, re.DOTALL)
        self.assertIsNotNone(table)
        entries = re.findall(r"(kTemplate\w+),\s*// (\w+)", table.group(1))
        self.assertEqual([member for _, member in entries], members)
        strings = dict(re.findall(r'const char (kTemplate\w+)\[\] PROGMEM = "([^"]*)";', self.portal))
        for template_id, name in options.items():
            if template_id == "0":
                continue
            symbol = entries[int(template_id)][0]
            self.assertEqual(strings[symbol], name, f"template {template_id}")

    def test_form_accepts_a_full_wpa2_password(self) -> None:
        self.assertNotIn('maxlength="24"', self.captive)
        self.assertRegex(self.captive, r'<input id="p" name="p" type="password" maxlength="63"')

    def test_password_never_reaches_a_log(self) -> None:
        for line in re.findall(r"Log\.\w+\((.*?)\);", self.portal, re.DOTALL):
            for argument in line.split(","):
                argument = argument.strip()
                # Format strings may say "password"; only the values matter.
                if argument.startswith('"'):
                    continue
                if "password" in argument.lower():
                    self.assertRegex(argument, r"^(strlen\(password\).*|static_cast<unsigned>\(strlen\(password\)\))$")

    def test_only_a_confirmed_join_is_stored(self) -> None:
        self.assertEqual(self.portal.count("config.persist()"), 1)
        commit = _block(self.portal, "case Phase::COMMITTING:")
        self.assertIn("config.persist()", commit)
        self.assertIn("strlcpy(config.wifiSecret", commit)
        joining = _block(self.portal, "case Phase::JOINING:")
        self.assertOrdered(joining, "WiFi.status() == WL_CONNECTED", "Phase::COMMITTING")
        end = _block(self.portal, "void endJoin(")
        self.assertNotIn("persist", end)
        self.assertNotIn("config.", end)
        start = _block(self.portal, "void startJoin(")
        self.assertOrdered(start, "WiFi.persistent(false);", "WiFi.begin(")

    def test_justwifi_stays_out_of_the_way(self) -> None:
        loop = _block(self.wifi, "void loopWiFi()")
        self.assertOrdered(loop, "setupPortalLoop();", "jw.loop();")
        self.assertIn("!setupPortalOwnsStation()", loop)
        connected = _block(self.wifi, "bool wifiConnected()")
        self.assertOrdered(connected, "setupPortalOwnsStation()", "return false;", "WL_CONNECTED")
        waiting = _block(self.portal, "case Phase::WAITING:")
        self.assertOrdered(waiting, "justWifiJoinInProgress()", "jw.enableSTA(false);", "startJoin(")

    def assertOrdered(self, text: str, *needles: str) -> None:
        position = -1
        for needle in needles:
            found = text.find(needle, position + 1)
            self.assertGreater(found, position, f"{needle!r} missing or out of order")
            position = found


if __name__ == "__main__":
    unittest.main(verbosity=2)
