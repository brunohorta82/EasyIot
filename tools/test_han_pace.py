#!/usr/bin/env python3
"""HAN reader pacing: host test of include/HanPace.h and the source contracts
of the reader that uses it.

E-Redes asks for a second of silence between Modbus requests to the meter
(feedback from nikito7, author of the EasyHAN board). The reader used to send
a pass's nine to twelve requests back to back; it now sends one per loop call,
at least hanpace::MIN_REQUEST_GAP_MS after the previous one completed, on every
HAN board, without holding the loop in between.
"""

from __future__ import annotations

import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _han_case() -> str:
    cpp = _read("src", "Sensors.cpp")
    start = cpp.index("\n  case HAN:")
    return cpp[start:cpp.index("\n  case ", start + 1)]


class HanPaceHostTest(unittest.TestCase):
    def test_logic(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_han_pace"
            # C++11: the ESP32 and ESP32-C3 builds compile this header as gnu++11.
            subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_han_pace.cpp"),
                 "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class HanReaderContracts(unittest.TestCase):
    def test_the_gap_is_one_named_constant(self) -> None:
        pace = _read("include", "HanPace.h")
        self.assertIn("constexpr uint32_t MIN_REQUEST_GAP_MS = 1000;", pace)
        # Nothing else in the firmware spells the second out for the meter.
        self.assertEqual(len(re.findall(r"\b1000\b", pace.split("namespace hanpace", 1)[1].split("enum class Step", 1)[0])), 1)

    def test_the_reader_never_holds_the_loop(self) -> None:
        case = _han_case()
        self.assertNotIn("delay(", case)
        # Every request to the meter goes through the sequencer: one per call.
        self.assertEqual(case.count("hanpace::poll("), 1)
        for call in ("readInputRegisters", "readLastProfile", "readHoldingRegisters"):
            self.assertNotIn(call, case)
        self.assertNotIn("delay(", _read("include", "HanPace.h").replace("delayRead", ""))

    def test_every_han_board_is_paced(self) -> None:
        # One reader for ESP8266-HAN, ESP32-C3-HAN and the EasyHAN: the call is
        # outside every per-board #if.
        cpp = _read("src", "Sensors.cpp")
        stack: list[str] = []
        for line in cpp.splitlines():
            directive = line.strip()
            if directive.startswith("#if"):
                stack.append(directive)
            elif directive.startswith("#endif") and stack:
                stack.pop()
            elif "hanpace::poll(" in line:
                self.assertEqual(stack, ["#ifndef NO_HAN"])
                return
        self.fail("hanpace::poll( not found")

    def test_an_error_never_pauses_a_pass_half_way(self) -> None:
        # setError() makes Sensor::loop() return early for a minute: it may only
        # be called once the pass has been rendered.
        case = _han_case()
        self.assertEqual(case.count("setError();"), 1)
        self.assertLess(case.index("hanpace::render("), case.index("setError();"))
        self.assertLess(case.index("if (han.finished)"), case.index("setError();"))
        self.assertLess(case.index("setError();"), case.index('obj["errorCount"] = errorCounter;'))

    def test_pass_state_costs_no_static_ram_beyond_the_pacer(self) -> None:
        case = _han_case()
        statics = re.findall(r"^\s*static\s+(.+);", case, re.MULTILINE)
        self.assertEqual(sorted(s.split("=")[0].strip() for s in statics),
                         ["ModbusMaster *modbus", "SensirionI2cSht4x sensor",
                          "SoftwareSerial softwareSerial", "hanpace::Pacer hanPacer"])

    def test_clock_error_texts_are_in_flash_and_unchanged(self) -> None:
        cpp = _read("src", "Sensors.cpp")
        function = cpp[cpp.index("hanClockError(uint8_t result)"):]
        function = function[:function.index("\n  }\n")]
        firmware = re.findall(r'return F\("([^"]+)"\);', function)
        self.assertEqual(firmware, ["Acesso negado contacte a E-Redes", "Problemas na comunicação",
                                    "Função Inválida", "Endereço Inválido", "Erro desconhecido"])
        self.assertNotRegex(function, r'return "')
        # The host test's copy, which the payload comparison runs on.
        test = _read("tools", "test_han_pace.cpp")
        mirror = test[test.index("const char *clockError(uint8_t result)"):]
        mirror = mirror[:mirror.index("\n}\n")]
        self.assertEqual(re.findall(r'return "([^"]+)";', mirror), firmware)
        self.assertEqual(re.findall(r"result == (\w+(?:::\w+)?)", mirror),
                         re.findall(r"result == (\w+(?:::\w+)?)", function))

    def test_led_follows_every_answer(self) -> None:
        cpp = _read("src", "Sensors.cpp")
        case = _han_case()
        # Per request, inside `if (han.sent)`, not at the end of the pass.
        sent = case[case.index("if (han.sent)"):case.index("if (han.finished)")]
        self.assertIn("digitalWrite(ONOFRE_HAN_LED, hanLed.answer(han.result, millis()) ? HIGH : LOW);", sent)
        self.assertNotIn("ONOFRE_HAN_LED", case[case.index("if (han.finished)"):])
        # The blink is ended from the top of Sensor::loop(), ahead of its early returns.
        loop = cpp[cpp.index("void Sensor::loop()"):]
        self.assertLess(loop.index("hanLed.tick(millis())"), loop.index("hasRuntimeInputTopology()"))
        # EasyHAN only: no other build has the pin.
        self.assertIn("#if defined(ESP32) && !defined(NO_HAN) && defined(ONOFRE_HAN_LED)", loop[:loop.index("hanLed.tick")])


if __name__ == "__main__":
    unittest.main()
