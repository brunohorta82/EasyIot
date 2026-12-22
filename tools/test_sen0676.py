#!/usr/bin/env python3
"""Builds and runs the SEN0676 host test (tools/test_sen0676.cpp), and checks that
the driver is known everywhere a sensor driver has to be.

A driver missing from one of those lists does not fail to compile: the sensor is
refused as unsupported, or created with the wrong number of pins, or announced to
the cloud under no name. Each list is pinned here.
"""

from __future__ import annotations

from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parent.parent
TEST_SOURCE = ROOT / "tools" / "test_sen0676.cpp"


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


class Sen0676HostTest(unittest.TestCase):
    def test_modbus_helpers(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_sen0676"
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


class Sen0676WiringTest(unittest.TestCase):
    def test_driver_number_and_cloud_name(self) -> None:
        header = _read("include", "Sensors.h")
        self.assertIn("  SEN0676 = 101,", header)
        self.assertIn("case SEN0676:\n      return FeatureDrivers::SEN0676;", header)
        # The text the cloud receives; CloudIO maps it to DISTANCE (cloudio#225).
        self.assertIn('constexpr const char *SEN0676{"SEN0676"};', _read("include", "Constants.h"))
        self.assertIn("case TOFSENSE:\n    case SEN0676:\n      return Family::LEVEL_METER;", header)
        self.assertIn("#ifdef WITH_SEN0676\n    case SEN0676:\n#endif", header)
        self.assertIn('{ v: 101, m: "tofsense", t: "SEN0676"', panel_js())

    def test_created_from_the_panel_with_two_pins(self) -> None:
        templates = _read("src", "Templates.cpp")
        self.assertIn("prepareSen0676(name, input1, input2);", templates)
        self.assertIn("driverCode == SensorDriver::SEN0676 ||", templates)
        self.assertIn("case SensorDriver::SEN0676:\n    case SensorDriver::PZEM_004T_V03:",
                      _read("include", "ConfigOnofre.h"))

    def test_publishes_the_tofsense_distance_key(self) -> None:
        loop = _read("src", "Sensors.cpp")
        block = loop[loop.index("  case SEN0676:\n  {"):]
        block = block[:block.index("\n  break;")]
        self.assertIn("Serial1.begin(115200, SERIAL_8N1, inputs[0], inputs[1]);", block)
        self.assertIn('obj["distance"] = value / 10.0;', block)
        self.assertNotIn("delay(", block)
        self.assertIn('deviceLog("sen0676: sem respostas (rx/tx trocados?)");', block)
        self.assertIn("#ifdef WITH_SEN0676\n  case SEN0676:",
                      _read("src", "HomeAssistantMqttDiscovery.cpp"))


if __name__ == "__main__":
    unittest.main()
