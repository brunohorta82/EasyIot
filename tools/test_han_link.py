#!/usr/bin/env python3
"""EasyHAN board (nikito7, easyhan.pt): host test of include/HanLink.h and the
source contracts of its build.

The board's meter UART (RX 4, TX 5), the MAX3485 enable (GPIO3) and the LED
(GPIO2) are fixed by the build, never by a global change to every C6. What the
build adds over the other HAN boards (8N1/8N2 and EB1/EB3 from the meter's own
answers) sits behind HAN_METER_AUTODETECT, so their reading stays as it was.
"""

from __future__ import annotations

import configparser
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ENV = "env:ESP32C6_EASYHAN_RELEASE"


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _ini() -> configparser.ConfigParser:
    ini = configparser.ConfigParser(interpolation=None, strict=False)
    ini.read(ROOT / "platformio.ini")
    return ini


def _conditions_at(source: str, needle: str) -> list[list[str]]:
    """The preprocessor conditions open on every line that contains needle."""
    stack: list[str] = []
    found: list[list[str]] = []
    for line in source.splitlines():
        directive = line.strip()
        if directive.startswith("#if"):
            stack.append(directive)
        elif directive.startswith("#else") and stack:
            stack[-1] = "!" + stack[-1]
        elif directive.startswith("#endif") and stack:
            stack.pop()
        elif needle in line:
            found.append(list(stack))
    if not found:
        raise AssertionError(f"{needle} not found")
    return found


class HanLinkHostTest(unittest.TestCase):
    def test_logic(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_han_link"
            subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_han_link.cpp"),
                 "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class EasyHanBuildContracts(unittest.TestCase):
    def test_env_pins_variant_and_flavor(self) -> None:
        env = _ini()[ENV]
        flags = env["build_flags"]
        self.assertEqual(env["extends"].strip(), "ESP32_C6")
        self.assertIn("""-D ONOFRE_FLAVOR_LABEL='"Nikito Easy HAN"'""", flags)
        for flag in ("-D ONOFRE_HAN_RX=4", "-D ONOFRE_HAN_TX=5", "-D ONOFRE_HAN_DIR=3",
                     "-D ONOFRE_HAN_LED=2", "-D HAN_MODE", "-D EASYHAN_B5",
                     "-D HAN_METER_AUTODETECT", """-D ONOFRE_OTA_VARIANT='"ESP32-C6-EASYHAN"'""",
                     "-fno-exceptions"):
            self.assertIn(flag, flags)
        # The same functions as the other HAN images: the reader, nothing else.
        self.assertIn("-D FEATURES_EXPLICIT", flags)
        self.assertIn("-D NO_DEYE_SOLARMAN", flags)
        for flag in ("-D NO_KNX", "-D NO_OLED_DISPLAY", "-D NO_TMF882X", "-D NO_LD2410",
                     "-D WITH_ACTUATORS", "-D WITH_PZEM", "-D WITH_SENSORS_BASIC"):
            self.assertNotIn(flag, flags)
        self.assertNotIn("LED_STRIP", flags)
        self.assertNotIn("deye_ble", flags)
        self.assertNotIn("NO_HAN", flags)
        # The reader is opt-in, so this image has to name it.
        self.assertIn("-D WITH_HAN", flags)
        # The irrigation scheduler is opt-in (Features.h): not named, not carried.
        self.assertNotIn("IRRIGATION", flags)
        # 8 MB: Wi-Fi over Bluetooth, so the access-point flag is taken out.
        self.assertIn("-D LEGACY_PROVISON", env["build_unflags"])
        self.assertIn("-fexceptions", env["build_unflags"])
        self.assertEqual(env["board_upload.flash_size"].strip(), "8MB")

    def test_pins_are_not_a_global_change(self) -> None:
        ini = _ini()
        for name in ini.sections():
            if name == ENV:
                continue
            flags = ini[name].get("build_flags", "")
            # The 16 MB C6 OnOfre Han names its own UART. It is not the EasyHAN
            # pinout, and it does not repeat HAN_METER_AUTODETECT (Features.h
            # turns that on for every image that carries the reader).
            if name == "env:ESP32C6_HAN_RELEASE":
                self.assertIn("-D ONOFRE_HAN_RX=21", flags)
                self.assertIn("-D ONOFRE_HAN_TX=7", flags)
                self.assertNotIn("ONOFRE_HAN_DIR", flags)
                self.assertNotIn("ONOFRE_HAN_LED", flags)
                self.assertNotIn("EASYHAN_B5", flags)
                self.assertNotIn("HAN_METER_AUTODETECT", flags)
                continue
            for flag in ("ONOFRE_HAN_", "EASYHAN_B5", "HAN_METER_AUTODETECT"):
                self.assertNotIn(flag, flags, name)

    def test_partition_table_has_two_large_slots(self) -> None:
        table = ROOT / _ini()[ENV]["board_build.partitions"].strip()
        apps = [line.split(",") for line in table.read_text(encoding="utf-8").splitlines()
                if line.strip() and not line.startswith("#") and ",app," in line.replace(" ", "")]
        self.assertEqual([a[2].strip() for a in apps], ["ota_0", "ota_1"])
        for app in apps:
            self.assertEqual(int(app[4].strip(), 16), 0x330000)

    def test_ota_workflow_builds_the_variant(self) -> None:
        self.assertRegex(
            _read(".github", "workflows", "firmware-ota.yml"),
            r"env: ESP32C6_EASYHAN_RELEASE,\s+mcu: ESP32-C6-EASYHAN,\s+chip: esp32c6,\s+flash_size: 8MB",
        )

    def test_led_and_driver_enable_are_not_general_pins(self) -> None:
        constants = _read("include", "Constants.h")
        c6 = constants.split("#ifdef ESP32C6\n// Seeed XIAO", 1)[1].split("#ifdef ESP8266", 1)[0]
        board = c6.split("#ifdef EASYHAN_B5", 1)[1].split("#else", 1)[0]
        pins = {int(p) for p in re.findall(r"\d+", re.search(r"\{([^}]*)\}", board).group(1))}
        self.assertNotIn(2, pins)
        self.assertNotIn(3, pins)
        # RX/TX stay valid: the HAN reader claims them as its own.
        self.assertTrue({4, 5} <= pins)

    def test_runtime_pins_follow_the_build(self) -> None:
        sensors_h = _read("include", "Sensors.h")
        self.assertIn("constexpr unsigned int HAN_RX{ONOFRE_HAN_RX};", sensors_h)
        self.assertIn("constexpr unsigned int HAN_TX{ONOFRE_HAN_TX};", sensors_h)
        # Without the flags, the other ESP32 HAN builds keep RX 21 / TX 7.
        self.assertIn("constexpr unsigned int HAN_RX{21u};", sensors_h)
        self.assertIn("constexpr unsigned int HAN_TX{7u};", sensors_h)

    def test_reader_drives_the_transceiver(self) -> None:
        cpp = _read("src", "Sensors.cpp")
        self.assertIn("modbus->preTransmission(hanDriverEnable);", cpp)
        self.assertIn("modbus->postTransmission(hanDriverDisable);", cpp)
        self.assertIn("digitalWrite(ONOFRE_HAN_DIR, HIGH);", cpp)
        self.assertIn("digitalWrite(ONOFRE_HAN_DIR, LOW);", cpp)
        # The callbacks are installed after begin(), which never clears them.
        init = cpp[cpp.index("hanBeginSerial();\n#else"):]
        self.assertLess(init.index("modbus->begin(1, Serial1);"), init.index("modbus->preTransmission("))

    def test_other_han_boards_keep_their_reading(self) -> None:
        cpp = _read("src", "Sensors.cpp")
        pace = _read("include", "HanPace.h")
        # Everything the board adds to the reader is behind its flag...
        for needle in ("const bool hanAutodetect = true;", "hanpace::WithPhases()",
                       '"SERIAL_8N2"', "hanBeginSerial();", "han.reopenSerial", "han.threePhaseFound"):
            for stack in _conditions_at(cpp, needle):
                self.assertTrue(any(c.startswith("#if") and "HAN_METER_AUTODETECT" in c for c in stack), needle)
        # ...and the others say so to the sequencer, which then neither swaps
        # the stop bits nor probes for a three-phase meter (tools/test_han_pace.cpp
        # runs both ways).
        for needle in ("const bool hanAutodetect = false;", "hanpace::SinglePhaseOnly()"):
            for stack in _conditions_at(cpp, needle):
                self.assertTrue(any(c.startswith("!#if") and "HAN_METER_AUTODETECT" in c for c in stack), needle)
        self.assertIn("hanAutodetect, stopBits, phases);", cpp)
        guarded = pace[pace.index("if (autodetect)"):pace.index("case Step::PHASE_PROBE:")]
        self.assertIn("hanlink::nextStopBits", guarded)
        self.assertIn("probe = result == 0x00 && phases == hanlink::Phases::UNKNOWN;", guarded)
        self.assertEqual(pace.count("hanlink::nextStopBits"), 1)
        self.assertIn("pass.threePhase = autodetect && phases == hanlink::Phases::THREE;", pace)
        # The fixed 8N1 open and the old label are still there for everyone else.
        self.assertIn('obj["comm"] = F("SWSERIAL_8N1");', cpp)
        self.assertIn("Serial1.begin(9600, SERIAL_8N1,", cpp)

    def test_phase_entities_only_for_three_phase_meters(self) -> None:
        discovery = _read("src", "HomeAssistantMqttDiscovery.cpp")
        self.assertIn("if (hanMeterPhases() == 3)", discovery)
        # No HAN board has an SHT4x, so the meter is not a climate sensor.
        han = discovery.split("case HAN:", 1)[1].split("break;", 1)[0]
        self.assertNotIn("Temperature", han)
        self.assertNotIn("Humidity", han)


if __name__ == "__main__":
    unittest.main()
