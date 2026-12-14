#!/usr/bin/env python3
"""ESP8266 mDNS responder guard: host test of include/MdnsGuard.h and the
source contracts that keep it wired into src/CoreWiFi.cpp.

A 9.264 ESP8266-HAN board died of the soft watchdog inside MDNS.update() right
after its Wi-Fi link dropped. The responder is now updated only on a live link,
stopped when the link goes, and rebuilt at most once per interval.
"""

from __future__ import annotations

from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
import firmware_source

ROOT = Path(__file__).resolve().parent.parent


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _read(*parts: str) -> str:
    return firmware_source.read(ROOT.joinpath(*parts))


class MdnsGuardHostTest(unittest.TestCase):
    def test_guard(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_mdns_guard"
            build = subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1", "-I", str(ROOT / "include"),
                 str(ROOT / "tools" / "test_mdns_guard.cpp"), "-o", str(binary)],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


class MdnsGuardWiringTest(unittest.TestCase):
    def setUp(self) -> None:
        self.source = _read("src", "CoreWiFi.cpp")

    def _function(self, signature: str) -> str:
        start = self.source.index(signature)
        end = self.source.index("\n}\n", start)
        return self.source[start:end]

    def test_update_only_on_a_live_link(self) -> None:
        body = self._function("void loopWiFi()")
        self.assertIn("mdnsguard::shouldUpdate(mdnsRunning, link)", body)
        self.assertIn("mdnsguard::shouldStop(mdnsRunning, link)", body)
        # The one MDNS.update() in the file sits behind the guard.
        self.assertEqual(self.source.count("MDNS.update()"), 1)
        update = body.index("MDNS.update()")
        self.assertLess(body.index("shouldUpdate"), update)
        self.assertLess(update - body.index("shouldUpdate"), 120)

    def test_link_means_wifi_and_an_ip(self) -> None:
        self.assertIn("WiFi.status() == WL_CONNECTED", self.source)
        self.assertIn("WiFi.localIP().isSet()", self.source)

    def test_disconnection_stops_the_responder(self) -> None:
        body = self._function("void mdnsCallback(")
        self.assertIn("MESSAGE_DISCONNECTED", body)
        self.assertIn("stopMDNSResponder();", body)
        stop = self._function("void stopMDNSResponder()")
        self.assertIn("MDNS.close();", stop)
        self.assertIn("mdnsRunning = false;", stop)

    def test_flag_follows_the_responder(self) -> None:
        refresh = self._function("void refreshMDNS()")
        self.assertIn("mdnsRunning = success;", refresh)
        self.assertLess(refresh.index("MDNS.close();"), refresh.index("MDNS.begin(String(snapshot.nodeId)"))
        update = self._function("void stopMDNSForUpdate()")
        self.assertIn("mdnsRunning = false;", update)

    def test_rebuilds_are_spaced(self) -> None:
        body = self._function("void loopWiFi()")
        self.assertIn("mdnsguard::refreshDue(", body)
        # A request that comes too soon is kept for later, not lost.
        self.assertIn("requestMDNSRefresh();", body[body.index("refreshDue("):])

    def test_esp32_untouched(self) -> None:
        # The guard is an ESP8266 matter: every use of it sits inside an ESP8266 block.
        stack: list[bool] = []  # per open #if: is this branch ESP8266-only?
        outside = []
        for number, raw in enumerate(self.source.splitlines(), 1):
            line = raw.strip()
            if line.startswith(("#ifdef", "#ifndef", "#if ")):
                stack.append(line.startswith("#ifdef ESP8266") or line.startswith("#if defined(ESP8266)"))
            elif line.startswith("#else") and stack:
                stack[-1] = False
            elif line.startswith("#endif") and stack:
                stack.pop()
            elif ("mdnsguard::" in line or "mdnsRunning" in line) and not any(stack):
                outside.append(number)
        self.assertEqual(outside, [], "mDNS guard used outside an ESP8266 block")


if __name__ == "__main__":
    unittest.main()
