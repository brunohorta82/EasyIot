#!/usr/bin/env python3
"""Midea air conditioner: host test of include/MideaUart.h and the contracts of
src/MideaAc.cpp and its wiring."""
from __future__ import annotations

import configparser
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


class MideaProtocolHostTest(unittest.TestCase):
    def test_protocol(self) -> None:
        compiler = next((c for c in map(shutil.which, ("g++", "c++", "clang++")) if c), None)
        if compiler is None:
            self.skipTest("no C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_midea_uart"
            subprocess.run([compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1", "-I", str(ROOT / "include"),
                            str(ROOT / "tools" / "test_midea_uart.cpp"), "-o", str(binary)], check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class MideaContracts(unittest.TestCase):
    def setUp(self) -> None:
        self.src = _read("src", "MideaAc.cpp")

    def test_off_and_read_only_until_told(self) -> None:
        self.assertIn("bool enabled = false;", self.src)
        self.assertIn("bool control = false;", self.src)
        # One place builds a command, behind the switch and a status to build it on.
        self.assertEqual(self.src.count("midea::controlPayload("), 1)
        before = self.src[:self.src.index("midea::controlPayload(")]
        self.assertIn("if (wanted.any() && cfg.control && status.known)", before[-500:])
        self.assertEqual(self.src.count("Serial1.write"), 1)

    def test_never_takes_a_busy_uart(self) -> None:
        start = self.src[self.src.index("void start()"):self.src.index("void remember(")]
        self.assertLess(start.index("if (Serial1)"), start.index("Serial1.begin("))
        self.assertIn("Serial1.begin(kBaud, SERIAL_8N1, cfg.rx, cfg.tx);", start)
        main = _read("src", "main.cpp")
        self.assertLess(main.index("samsungNasaSetup();"), main.index("mideaAcSetup();"))

    def test_only_the_atoms3_and_the_c3_midea_image_carry_it(self) -> None:
        ini = configparser.ConfigParser(interpolation=None, strict=False)
        ini.read(ROOT / "platformio.ini")
        carriers = [s for s in ini.sections() if "MIDEA_AC" in ini[s].get("build_flags", "")]
        self.assertEqual(sorted(carriers), ["env:ESP32C3_AC_MIDEA_RELEASE", "env:ESP32S3_ATOM_AC_RELEASE"])
        for carrier in carriers:
            self.assertIn("SAMSUNG_NASA_BUS", ini[carrier]["build_flags"])  # the panel screen comes with it

    def test_the_c3_midea_image_starts_on_its_own_pins_and_is_published(self) -> None:
        ini = configparser.ConfigParser(interpolation=None, strict=False)
        ini.read(ROOT / "platformio.ini")
        flags = ini["env:ESP32C3_AC_MIDEA_RELEASE"]["build_flags"]
        self.assertIn("-D MIDEA_LINE_RX=20", flags)
        self.assertIn("-D MIDEA_LINE_TX=21", flags)
        self.assertNotIn("SAMSUNG_NASA_LINE", flags)  # both would want UART1
        self.assertNotIn("MIDEA_LINE", ini["env:ESP32S3_ATOM_AC_RELEASE"]["build_flags"])
        load = _read("src", "MideaAc.cpp").split("void load()", 1)[1].split("void stop(", 1)[0]
        self.assertIn("cfg.enabled = cfg.control = true;", load)
        self.assertIn("""-D ONOFRE_OTA_VARIANT='"ESP32-C3-AC-MIDEA"'""", flags)
        self.assertRegex(_read(".github", "workflows", "firmware-ota.yml"),
                         r"env: ESP32C3_AC_MIDEA_RELEASE,\s+mcu: ESP32-C3-AC-MIDEA,\s+chip: esp32c3,\s+flash_size: 4MB")

    def test_wired_in(self) -> None:
        web = _read("src", "WebServer.cpp")
        for route in ("state", "command", "config"):
            handler = web[web.index(f'ROUTE("/midea/{route}")'):][:220]
            self.assertIn("if (!authorizeRequest(request))", handler)
        self.assertIn("mideaAcUsesPin(pin)", _read("include", "ConfigOnofre.h"))
        self.assertIn("mideaAcHandleMqtt(topic, payload_as_string)", _read("src", "Mqtt.cpp"))

    def test_the_panel_can_silence_the_units_beep(self) -> None:
        js = _read("webpanel", "js", "flavor-ac.js")
        # Only where the board says the unit has one: the Samsung state carries no "beep".
        self.assertIn('typeof st.beep === "boolean"', js)
        self.assertIn('JSON.stringify({ beep: on })', js)
        cpp = _read("src", "MideaAc.cpp")
        self.assertIn('root["beep"] = cfg.beep;', cpp)
        self.assertIn('c.beep = json["beep"].as<bool>();', cpp)

    def test_panel_uses_the_one_that_is_on(self) -> None:
        js = _read("webpanel", "js", "flavor-ac.js")
        self.assertIn('d && d.enabled', js)
        self.assertEqual(len(re.findall(r'api\(base \+ "/(?:state|command|config)"', js)), 4)


if __name__ == "__main__":
    unittest.main()
