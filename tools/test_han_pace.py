#!/usr/bin/env python3
"""HAN reader pacing: host test of include/HanPace.h and the source contracts
of the reader that uses it.

E-Redes asks for a second of silence between Modbus requests to the meter
(feedback from nikito7, author of the EasyHAN board). The reader used to send
a pass's nine to twelve requests back to back; it now sends one per loop call,
at least hanpace::MIN_REQUEST_GAP_MS after the previous one completed, on every
HAN board, without holding the loop in between.

Follow-up, from nikito7's answers: the second comes from E-Redes' «Requisitos
dos módulos HAN»; a Janz GPRS meter, known by register 0x0003 (asked once per
boot), is left alone for 35 s after an error; and the EasyHAN LED stays lit
after any error.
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
                self.assertEqual(stack, ["#ifdef WITH_HAN"])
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
                         ["ModbusMaster *modbus", "SoftwareSerial softwareSerial",
                          "hanpace::Pacer hanPacer"])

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
        self.assertIn("digitalWrite(ONOFRE_HAN_LED, hanLed.answer(han.step, han.result, millis()) ? HIGH : LOW);", sent)
        self.assertNotIn("ONOFRE_HAN_LED", case[case.index("if (han.finished)"):])
        # The blink is ended from the top of Sensor::loop(), ahead of its early returns.
        loop = cpp[cpp.index("void Sensor::loop()"):]
        self.assertLess(loop.index("hanLed.tick(millis())"), loop.index("hasRuntimeInputTopology()"))
        # EasyHAN only: no other build has the pin.
        self.assertIn("#if defined(ESP32) && defined(WITH_HAN) && defined(ONOFRE_HAN_LED)", loop[:loop.index("hanLed.tick")])

    def test_led_stays_lit_after_any_error(self) -> None:
        pace = _read("include", "HanPace.h")
        rule = pace[pace.index("constexpr bool ledStaysOn("):]
        rule = rule[:rule.index("\n  }\n")]
        # Any result other than success, with the probe's expected refusal on
        # a single-phase meter as the only exception. 0x81 is no special case.
        self.assertIn("result != 0x00", rule)
        self.assertIn("step == Step::PHASE_PROBE", rule)
        self.assertNotIn("ACCESS_DENIED", rule)
        self.assertNotIn("meterAnswered", rule)

    def test_the_second_cites_its_source(self) -> None:
        pace = _read("include", "HanPace.h")
        constant = pace.index("constexpr uint32_t MIN_REQUEST_GAP_MS = 1000;")
        self.assertIn("«Requisitos dos\n   *  módulos HAN» (E-Redes, 2021)", pace[constant - 400:constant])
        self.assertIn("e-redes.pt/sites/eredes/files/2021-04/Requisitos", pace)
        self.assertIn("Requisitos dos módulos HAN", _read("CHANGELOG.md"))

    def test_janz_gprs_wait_is_a_named_constant(self) -> None:
        pace = _read("include", "HanPace.h")
        self.assertIn("constexpr uint32_t JANZ_GPRS_ERROR_GAP_MS = 35000;", pace)
        self.assertIn("constexpr uint32_t ERROR_REQUEST_GAP_MS = 5000;", pace)
        self.assertEqual(len(re.findall(r"\b35000\b", pace)), 1)
        # The two codes of nikito7's driver: 6619395 and 6623491.
        codes = dict(re.findall(r"constexpr uint32_t (JANZ_GPRS_\w+_PHASE) = (0x[0-9A-F]+);", pace))
        self.assertEqual({name: int(value, 16) for name, value in codes.items()},
                         {"JANZ_GPRS_SINGLE_PHASE": 6619395, "JANZ_GPRS_THREE_PHASE": 6623491})

    def test_the_meter_is_asked_who_it_is_through_the_sequencer_only(self) -> None:
        # One place asks for register 0x0003, and it is a step of the pass:
        # paced like every other request, and gated on MeterId::pending().
        pace = _read("include", "HanPace.h")
        self.assertEqual(pace.count("readInputRegisters(MANUFACTURER_MODEL_CODES_AND_YEAR"), 1)
        self.assertIn("pass.has(Step::CLOCK) && pacer.meter.pending()", pace)
        self.assertNotIn("MANUFACTURER_MODEL_CODES_AND_YEAR", _read("src", "Sensors.cpp"))

    def test_meter_is_an_additive_field(self) -> None:
        case = _han_case()
        finished = case[case.index("if (han.finished)"):]
        self.assertIn('if (hanPacer.meter.known())\n        obj[F("meter")] = hanMeterName(hanPacer.meter.code);', finished)
        # After the keys that were already there, outside every per-board #if.
        self.assertLess(finished.index('obj["signal"]'), finished.index('obj[F("meter")]'))
        self.assertLess(finished.index('obj["comm"] = F("SWSERIAL_8N1");'), finished.index('obj[F("meter")]'))
        for key in ("status", "errorCount", "signal", "comm", "phases"):
            self.assertIn(f'obj["{key}"]', finished)
        # No HAN board has an SHT4x, so the meter payload has neither.
        for key in ("temperature", "humidity"):
            self.assertNotIn(f'obj["{key}"]', finished)
        # Its texts are in flash, like the clock errors.
        cpp = _read("src", "Sensors.cpp")
        names = cpp[cpp.index("String hanMeterName(uint32_t code)"):]
        names = names[:names.index("\n  }\n")]
        self.assertNotRegex(names, r'return "')
        self.assertIn('return F("Janz GPRS");', names)

    def test_load_profile_is_read_by_its_column_ids(self) -> None:
        pace = _read("include", "HanPace.h")
        master = _read("src", "ModbusMaster.cpp")
        # Index 0 is every configured column (DEF-C44-509). Index 6 is only the
        # fallback after exception 0x82, which is what a meter that answered
        # the old request still does.
        self.assertIn("bus.readLastProfile(pacer.profile.retrieveIndex, 0x01)", pace)
        self.assertIn("retrieveIndex = 0x06", pace)
        self.assertIn("readInputRegisters(LOAD_PROFILE_CONFIGURED_MEASUREMENTS, 1)", pace)
        self.assertEqual(pace.count("readInputRegisters(LOAD_PROFILE_CONFIGURED_MEASUREMENTS"), 1)
        self.assertIn("hanload::decode(", pace)
        self.assertIn("hanload::unpackLastProfile", master)
        self.assertEqual(master.count("u8ModbusADU[2] >> 1"), 2)

    def test_request_timeout_stays_two_seconds(self) -> None:
        header = _read("include", "ModbusMaster.h")
        self.assertIn("static const uint16_t ku16MBResponseTimeout = 2000;", header)
        self.assertIn("1.5 s is too short for some E-Redes meters", header)


if __name__ == "__main__":
    unittest.main()
