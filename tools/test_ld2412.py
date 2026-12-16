#!/usr/bin/env python3
"""Builds and runs the LD2412 host test (tools/test_ld2412.cpp), and checks that the
driver is known everywhere a sensor driver has to be.

A driver missing from one of those lists does not fail to compile: the sensor is
refused as unsupported, or created with the wrong number of pins, or announced to
the cloud under no name. Each list is pinned here.
"""

from __future__ import annotations

from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parent.parent
TEST_SOURCE = ROOT / "tools" / "test_ld2412.cpp"


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


class Ld2412HostTest(unittest.TestCase):
    def test_frame_parser(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_ld2412"
            base = [
                compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                "-I", str(ROOT / "include"), str(TEST_SOURCE), "-o", str(binary),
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


class Ld2412WiringTest(unittest.TestCase):
    def test_driver_number_is_new_and_stable(self) -> None:
        header = _read("include", "Sensors.h")
        self.assertIn("  LD2412 = 100,", header)
        numbers = re.findall(r"^\s+[A-Z0-9_]+ = (\d+)", header[header.index("enum SensorDriver"):header.index("};")], re.M)
        self.assertEqual(len(numbers), len(set(numbers)), "no two sensor drivers share a number")
        self.assertIn('{ v: 100, m: "presence_ld", t: "LD2412", n: "Presença (LD2412)", pins: 2', panel_js())

    def test_known_as_a_two_pin_esp32_presence_sensor(self) -> None:
        header = _read("include", "Sensors.h")
        self.assertIn("case LD2412:\n      return FeatureDrivers::LD2412;", header)
        self.assertIn("case LD2420:\n    case LD2412:\n      return Family::SECURITY;", header)
        self.assertIn("sensorDriver == LD2420 || sensorDriver == LD2412 || sensorDriver == TOFSENSE", header)
        # Two pins, and supported where the build has the LD24xx module (Features.h).
        self.assertEqual(header.count("case LD2420:\n    case LD2412:\n    case LDC1612:\n    case TOFSENSE:"), 1)
        self.assertIn("#ifdef WITH_PRESENCE_LD\n    case LD2420:\n    case LD2412:\n#endif", header)
        self.assertIn('constexpr const char *LD2412{"LD2412"};', _read("include", "Constants.h"))
        self.assertIn("case SensorDriver::LD2420:\n    case SensorDriver::LD2412:", _read("include", "ConfigOnofre.h"))
        templates = _read("src", "Templates.cpp")
        self.assertIn("prepareLD2412(name, input1, input2);", templates)
        self.assertIn("driverCode == SensorDriver::LD2412 ||", templates)

    def test_publishes_the_ld2410_keys(self) -> None:
        loop = _read("src", "Sensors.cpp")
        block = loop[loop.index("  case LD2412:\n  {"):]
        block = block[:block.index("\n  break;")]
        self.assertIn("Serial1.begin(115200, SERIAL_8N1, inputs[0], inputs[1]);", block)
        for key in ("occupancy", "motion", "movingTargetDistance", "movingTargetEnergy",
                    "stationaryTargetDistance", "stationaryTargetEnergy"):
            self.assertIn('obj["%s"]' % key, block, key)
        # Announced to Home Assistant with the LD2410, whose keys these are.
        discovery = _read("src", "HomeAssistantMqttDiscovery.cpp")
        self.assertRegex(discovery, r"case LD2410:\s*(?:#endif\s*)?(?://[^\n]*\s*)?(?:#ifdef WITH_PRESENCE_LD\s*)?case LD2412:")

    def test_the_esp32_driver_stays_behind_its_flags(self) -> None:
        loop = _read("src", "Sensors.cpp")
        start = loop.index("  case LD2412:\n  {")
        # The first case is still the ESP32 driver, and only with the module.
        stack: list[str] = []
        for line in loop[:start].splitlines():
            directive = line.strip()
            if directive.startswith("#if"):
                stack.append(directive)
            elif directive.startswith("#endif") and stack:
                stack.pop()
        self.assertEqual(stack, ["#ifdef ESP32", "#ifdef WITH_PRESENCE_LD"])
        # OnOfre (ESP8266 + WITH_PRESENCE_LD) has its own reader on SoftwareSerial.
        esp8266 = loop.index("#if defined(ESP8266) && defined(WITH_PRESENCE_LD)\n  case LD2420:")
        self.assertLess(start, esp8266)
        # An ESP8266 image that does not name the module still no-ops both.
        self.assertIn("#if !defined(WITH_PRESENCE_LD)\n  case LD2420:\n  case LD2412:\n#endif", loop)


if __name__ == "__main__":
    unittest.main()
