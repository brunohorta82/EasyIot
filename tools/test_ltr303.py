#!/usr/bin/env python3
"""Builds and runs the LTR-303 host test (tools/test_ltr303.cpp), and pins how
src/Sensors.cpp drives the sensor.

The lux used to come out about 96 times too low: the LTR303 library's
setPowerUp() reset the gain to 1X while lux was divided by 48, the integration
time set (50 ms) was not the one divided by (100 ms), and the channel ratio was
an integer division. The checks below keep each of those from coming back.
"""

from __future__ import annotations

from pathlib import Path
import configparser
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent
TEST_SOURCE = ROOT / "tools" / "test_ltr303.cpp"


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _ltr_block() -> str:
    loop = _read("src", "Sensors.cpp")
    block = loop[loop.index("  case LTR303X:\n  {"):]
    return block[:block.index("\n  break;")]


class Ltr303HostTest(unittest.TestCase):
    def test_lux_formula_and_automatic_gain(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_ltr303"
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


class Ltr303WiringTest(unittest.TestCase):
    def test_the_library_is_gone(self) -> None:
        self.assertNotIn("<LTR303.h>", _read("src", "Sensors.cpp"))
        self.assertIn('#include "Ltr303Lux.h"', _read("src", "Sensors.cpp"))
        ini = configparser.ConfigParser(interpolation=None, strict=False)
        ini.read(ROOT / "platformio.ini", encoding="utf-8")
        for section in ini.sections():
            self.assertNotIn("brunohorta82/LTR303", ini[section].get("lib_deps", ""), section)

    def test_gain_and_mode_are_one_write(self) -> None:
        block = _ltr_block()
        # No separate power-up write that would reset the gain to 1X.
        self.assertNotIn("0x01)", block)
        self.assertNotIn("setPowerUp", block)
        self.assertIn("ltr303::writeRegister(address, ltr303::REG_CONTR, ltr303::controlByte(ltrGain));", block)

    def test_lux_uses_the_settings_the_sensor_has(self) -> None:
        block = _ltr_block()
        # The integration time written is the one the lux is divided by.
        self.assertIn("ltr303::measRateByte(ltr303::INTEGRATION, ltr303::REPEAT_RATE)", block)
        self.assertIn("ltr303::computeLux(ch0, ch1, gain, ltr303::INTEGRATION, lux)", block)
        # And the data was measured with the gain the lux is divided by.
        self.assertIn("ltr303::statusGain(status) != ltrGain", block)

    def test_payload_keeps_its_keys(self) -> None:
        block = _ltr_block()
        for key in ("gain", "ch0", "ch1", "lux"):
            self.assertIn('obj["%s"]' % key, block, key)
        self.assertEqual(block.count('obj["'), 4)
        discovery = _read("src", "HomeAssistantMqttDiscovery.cpp")
        self.assertIn('"{{value_json.lux  | round(2) }}"', discovery)

    def test_the_flavor_check_knows_the_new_symbols(self) -> None:
        self.assertIn(r'"sensors_i2c": r"\bLTR303\b|\bltr303::"', _read("tools", "check_flavor_symbols.py"))


if __name__ == "__main__":
    unittest.main()
