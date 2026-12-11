#!/usr/bin/env python3
"""Source contracts for the ESP32-family over-the-air update (9.257).

A thermostat with a Deye Solarman reader and the ESP-NOW boiler link stalled
after writing each new image (9.249 -> 9.255 -> 9.256, December 2026): the
download finished, the board never came back, and its power had to be cut each
time. There is no host harness for FreeRTOS, the Wi-Fi stack or HTTPUpdate, so
these tests pin the shape that keeps such a stall recoverable:

* network clients, the inverter readers and ESP-NOW stop before the download;
* loop() runs under the task watchdog, with a panic, for the whole update;
* the update library does not restart by itself; the firmware does, with a
  restart report and a short watchdog deadline;
* the outcome is journaled for the panel, including "interrupted" for a reset
  in the middle.

They also check the C++ constants with a host compiler when one is available.
"""

from __future__ import annotations

from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _block(source: str, pattern: str) -> str:
    """The brace block after *pattern* (no braces in strings in these bodies)."""
    match = re.search(pattern, source, flags=re.MULTILINE)
    if match is None:
        raise AssertionError(f"not found: {pattern}")
    start = source.index("{", match.end())
    depth = 0
    for index in range(start, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[start:index + 1]
    raise AssertionError(f"unbalanced block after: {pattern}")


def _ordered(test: unittest.TestCase, text: str, *needles: str) -> None:
    offset = -1
    for needle in needles:
        found = text.find(needle, offset + 1)
        test.assertGreater(found, offset, f"expected {needle!r} after offset {offset}")
        offset = found


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


class Esp32UpdateFlowTest(unittest.TestCase):
    def setUp(self) -> None:
        self.main = _read("src", "main.cpp")
        routines = _block(self.main, r"void\s+checkInternalRoutines\s*\(\s*\)")
        self.ota = _block(routines, r"if\s*\(\s*config\.takeAutoUpdateRequest\s*\(\s*\)\s*\)")

    def test_quiesce_journal_and_watchdog_come_before_the_download(self) -> None:
        _ordered(self, self.ota,
                 "stopWebserver();",
                 "#ifndef ESP8266",
                 "quiesceForUpdate();",
                 "journalOtaInterruption();",
                 "otawatchdog::arm(otawatchdog::kUpdateTimeoutSeconds)",
                 "performUpdate();")

    def test_quiesce_stops_every_network_client(self) -> None:
        quiesce = _block(self.main, r"void\s+quiesceForUpdate\s*\(\s*\)")
        for call in ("disconnectMqttForUpdate();",
                     "disconnectCloudIOForUpdate();",
                     "deye::holdForUpdate(",
                     "deyeble::holdForUpdate(",
                     "espNowShutdownForUpdate();"):
            self.assertIn(call, quiesce)

    def test_every_outcome_restarts_and_says_why(self) -> None:
        esp32 = self.ota[self.ota.index("performUpdate();"):self.ota.index("#else")]
        _ordered(self, esp32,
                 "if (updateResult == AutoUpdateResult::UPDATED)",
                 "clearOtaFailureJournal();",
                 'restartAfterUpdate("atualizacao concluida");',
                 "storeOtaFailureForRestart()",
                 'restartAfterUpdate("atualizacao falhou");')
        self.assertNotIn("startWebserver", esp32)
        self.assertNotIn("endFeatureAccess", esp32, "the lease stays held until the restart")

    def test_restart_runs_under_a_short_deadline_and_never_returns(self) -> None:
        restart = _block(self.main, r"void\s+restartAfterUpdate\s*\(\s*const\s+char\s*\*\s*reason\s*\)")
        _ordered(self, restart,
                 "otawatchdog::arm(otawatchdog::kRestartTimeoutSeconds);",
                 "restartWithReport(reason);",
                 "for (;;)")
        self.assertIn("[[noreturn]] void restartAfterUpdate", self.main)


class PerformUpdateTest(unittest.TestCase):
    def setUp(self) -> None:
        web = _read("src", "WebServer.cpp")
        self.perform = _block(web, r"AutoUpdateResult\s+performUpdate\s*\(\s*\)")
        self.web = web

    def test_library_does_not_restart_on_its_own(self) -> None:
        _ordered(self, self.perform,
                 "httpUpdate.rebootOnUpdate(false);",
                 "httpUpdate.update(client, otaUrl")

    def test_progress_feeds_the_watchdog(self) -> None:
        # Not ESPhttpUpdate (the ESP8266's), which also matches the plain name.
        start = re.search(r"(?<!ESP)httpUpdate\.onProgress\(", self.perform).start()
        progress = self.perform[start:]
        self.assertLess(progress.index("otawatchdog::feed();"), progress.index("otaStatus.percent ="))

    def test_tls_handshake_is_bounded_before_the_request(self) -> None:
        _ordered(self, self.perform,
                 "client.setHandshakeTimeout(otawatchdog::kTlsHandshakeTimeoutSeconds);",
                 "httpUpdate.update(client, otaUrl")

    def test_interrupted_text_fits_the_status_field(self) -> None:
        journal = _block(self.web, r"bool\s+journalOtaInterruption\s*\(\s*\)")
        text = re.search(r'"([^"]+)"', journal).group(1)
        size = int(re.search(r"char\s+error\[(\d+)\]", _read("include", "WebServer.h")).group(1))
        self.assertLess(len(text.encode("utf-8")), size, "the panel would get it cut short")

    def test_esp32_restart_failure_is_restored_at_boot(self) -> None:
        setup = _block(self.main_source(), r"void\s+setup\s*\(")
        _ordered(self, setup, "startFileSystem();", "restoreOtaFailureStatus();")

    @staticmethod
    def main_source() -> str:
        return _read("src", "main.cpp")


class InverterHoldTest(unittest.TestCase):
    def test_held_readers_refuse_new_polls(self) -> None:
        for name, start in (("DeyeSolarman.cpp", r"StartResult\s+startPoll\s*\("),
                            ("DeyeBle.cpp", r"deye::StartResult\s+startPoll\s*\(")):
            body = _block(_read("src", name), start)
            first = body.index("heldForUpdate.load(")
            self.assertLess(first, body.index("phase.load("), name)
            self.assertLess(first, body.index("xTaskCreate("), name)

    def test_hold_waits_a_bounded_time(self) -> None:
        for name in ("DeyeSolarman.cpp", "DeyeBle.cpp"):
            body = _block(_read("src", name), r"bool\s+holdForUpdate\s*\(\s*uint32_t\s+waitMs\s*\)")
            _ordered(self, body, "heldForUpdate.store(true", "millis() - started >= waitMs", "delay(")


class EspNowShutdownTest(unittest.TestCase):
    def test_deinit_only_when_started(self) -> None:
        body = _block(_read("src", "RoomThermostat.cpp"), r"void\s+espNowShutdownForUpdate\s*\(\s*\)")
        _ordered(self, body, "if (!espNowReady)", "esp_now_deinit();", "espNowReady = false;")


class WatchdogConstantsTest(unittest.TestCase):
    def test_constants_compile_on_the_host(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "check.cpp"
            source.write_text(
                '#include "OtaWatchdog.h"\n'
                "static_assert(otawatchdog::kUpdateTimeoutSeconds * 2 < 180 + 1,\n"
                '              "two stalls fit in the panel\'s three-minute wait");\n'
                "int main() { return 0; }\n",
                encoding="utf-8")
            subprocess.run([compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror",
                            "-I", str(ROOT / "include"), str(source), "-o", str(Path(tmp) / "check")],
                           check=True)


class PanelTest(unittest.TestCase):
    def test_no_stale_led_strip_warning(self) -> None:
        # The official ESP32 images carry the strip (-D LED_STRIP); the note
        # dated from when only a separate build had it, and it was shown to
        # every board, strip or not.
        self.assertNotIn("não tem a fita LED", _read("webpanel", "index.html"))


if __name__ == "__main__":
    unittest.main()
