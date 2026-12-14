#!/usr/bin/env python3
"""Builds and runs the restart report host test (tools/test_restart_report.cpp),
and checks how the report is wired into the firmware.

A device stuck restarting could only be diagnosed with a USB cable: its log lives
in RAM and the restart erases it. The report survives the restart in RTC memory
and goes to the cloud with the next configuration sync.
"""

from __future__ import annotations

from pathlib import Path
import re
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


def _debug_only_lines(source: str) -> set[int]:
    """Line numbers that only exist in a build with DEBUG_ONOFRE defined."""
    stack: list[bool] = []  # per open #if: is this branch debug-only?
    debug_only: set[int] = set()
    for number, raw in enumerate(source.splitlines(), 1):
        line = raw.strip()
        if line.startswith(("#ifdef", "#ifndef", "#if ")) or line == "#if":
            stack.append(line.startswith("#ifdef") and "DEBUG_ONOFRE" in line)
        elif line.startswith("#else") and stack:
            stack[-1] = False
        elif line.startswith("#endif") and stack:
            stack.pop()
        elif any(stack):
            debug_only.add(number)
    return debug_only


class RestartReportHostTest(unittest.TestCase):
    def test_image(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_restart_report"
            base = [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                    "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_restart_report.cpp"),
                    "-o", str(binary)]
            build = subprocess.run(base[:1] + ["-fsanitize=address,undefined"] + base[1:],
                                   capture_output=True, text=True)
            if build.returncode != 0:
                build = subprocess.run(base, capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


class RestartReportWiringTest(unittest.TestCase):
    def test_every_restart_request_says_why(self) -> None:
        bare = []
        for path in (ROOT / "src").glob("*.cpp"):
            for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
                if "requestRestart()" in line and "ConfigOnofre::requestRestart" not in line:
                    bare.append(f"{path.name}:{number}")
        self.assertEqual(bare, [], "a restart request with no reason")

    def test_armed_right_before_the_restart(self) -> None:
        main = _read("src", "main.cpp")
        arm = main.index("restartreport::arm(reason);")
        restart = main.index("ESP.restart();", arm)
        self.assertLess(restart - arm, 200)
        self.assertEqual(main.count("ESP.restart();"), 1, "every restart goes through the armed path")
        # A requested restart, and the end of an update on the ESP32 family
        # (where the update library no longer restarts by itself).
        self.assertIn("restartWithReport(config.restartReason());", main)
        self.assertIn("restartWithReport(reason);", main)

    def test_taken_once_at_boot_and_sent_with_the_sync(self) -> None:
        self.assertEqual(_read("src", "main.cpp").count("restartreport::takeAtBoot();"), 1)
        # In every build, not only debug ones: 9.243 and 9.244 took the report
        # inside the debug banner, so release firmware wrote it and never sent it.
        main = _read("src", "main.cpp")
        lines = main.splitlines()
        debug_only = _debug_only_lines(main)
        take = next(i for i, l in enumerate(lines, 1) if "restartreport::takeAtBoot();" in l)
        self.assertNotIn(take, debug_only, "the report is only read in debug builds")
        call = next(i for i, l in enumerate(lines, 1) if l.strip() == "recordBoot();")
        self.assertNotIn(call, debug_only, "recordBoot() only runs in debug builds")
        self.assertGreater(main.index("recordBoot();"), main.index("void setup()"))
        cloud = _read("src", "CloudIO.cpp")
        self.assertIn('root["resetReason"] = deviceResetReason();', cloud)
        self.assertIn('root["lastRestart"] = restartreport::previous();', cloud)

    def test_esp8266_report_clears_the_bootloader_area(self) -> None:
        source = _read("src", "RestartReport.cpp")
        block = int(re.search(r"kRtcBlock = (\d+);", source).group(1))
        # eboot reads its OTA command from the first 128 bytes of RTC user memory.
        self.assertGreaterEqual(block * 4, 128)
        # The cloud's restart counter lives at block 0 and must not be overlapped.
        self.assertIn("ESP.rtcUserMemoryWrite(0, cells, sizeof(cells));", _read("src", "CloudIO.cpp"))

    def test_esp8266_crash_handler_writes_the_report_without_allocating(self) -> None:
        source = _read("src", "RestartReport.cpp")
        start = source.index("void custom_crash_callback(struct rst_info *info, uint32_t stack, uint32_t stack_end)")
        self.assertIn('extern "C"', source[:start])
        body = source[start:source.index("#endif", start)]
        self.assertIn("write(image);", body)
        self.assertIn("deviceLogTailInto(", body)
        # The heap may be what failed.
        for forbidden in ("String", "malloc", "strdup", "new ", "printf", "deviceLogText"):
            self.assertNotIn(forbidden, body, forbidden)

    def test_loop_phase_reaches_the_crash_report(self) -> None:
        # A soft watchdog's pc says where the CPU was, not where the time went:
        # loop() marks the phase it enters and the crash handler reports the last.
        source = _read("src", "RestartReport.cpp")
        start = source.index("void custom_crash_callback(struct rst_info *info, uint32_t stack, uint32_t stack_end)")
        body = source[start:source.index("#endif", start)]
        self.assertIn("facts.phase = currentPhase;", body)
        self.assertIn("facts.phaseAgeMs = millis() - phaseSince;", body)
        main = _read("src", "main.cpp")
        loop = main[main.index("void loop()"):]
        for phase in ("ROUTINES", "OTA_RETRY", "WEB", "MQTT", "MQTT_DISCOVERY", "ACTUATORS", "LED", "SENSORS",
                      "I2C_DISCOVERY"):
            self.assertIn(f"restartreport::enterPhase(restartreport::PHASE_{phase});", loop, phase)
        # The loop ends by saying it is out of its own steps.
        self.assertTrue(loop.rstrip().endswith("restartreport::enterPhase(restartreport::PHASE_NONE);\n}"))
        wifi = _read("src", "CoreWiFi.cpp")
        for phase in ("WIFI", "MDNS_UPDATE", "MDNS_REFRESH"):
            self.assertIn(f"restartreport::enterPhase(restartreport::PHASE_{phase});", wifi, phase)
        # Only the ESP8266 keeps one; on the other chips the call compiles to nothing.
        header = _read("include", "RestartReport.h")
        self.assertIn("inline void enterPhase(Phase) {}", header)

    def test_no_static_buffer_on_the_esp8266(self) -> None:
        # Its static RAM is within a few hundred bytes of the budget.
        source = _read("src", "RestartReport.cpp")
        self.assertNotRegex(source, r"static\s+(restartreport::)?Image\s")
        self.assertIn("char *found = nullptr;", source)


if __name__ == "__main__":
    unittest.main()
