#!/usr/bin/env python3
"""Samsung NASA bus listener: host test of include/SamsungNasa.h and the source
contracts of src/SamsungNasaBus.cpp.

The listener exists to confirm the protocol on a given air conditioner before
anything is built on it, so it must never put a byte on the units' bus: no TX
pin on the UART, no write, and only the OnOfre Bridge and the OnOfre AC (ATOM)
builds carry it.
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
BRIDGE = "env:ESP32C6_DEYE_8M"
ATOM = "env:ESP32_ATOM_AC_RELEASE"


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


class NasaProtocolHostTest(unittest.TestCase):
    def test_protocol(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_samsung_nasa"
            subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_samsung_nasa.cpp"),
                 "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class BusContracts(unittest.TestCase):
    """Listening is the default; a byte goes on the bus only with control on."""

    def setUp(self) -> None:
        self.src = _read("src", "SamsungNasaBus.cpp")
        self.proto = _read("include", "SamsungNasa.h")

    def test_tx_pin_only_with_control(self) -> None:
        begins = [b.replace(" ", "") for b in re.findall(r"Serial1\.begin\(([^)]*)\)", self.src)]
        self.assertEqual(begins, ["kBaud,SERIAL_8E1,cfg.rx,cfg.idle", "kBaud,SERIAL_8E1,cfg.rx,-1"])
        self.assertIn("if (cfg.control && cfg.idle >= 0)", self.src)
        self.assertRegex(self.src, r"if \(uartTxAttached\(\)\)\n    \{\n      Serial1\.end\(\);")
        self.assertIn("uart_get_TxPin(1) >= 0", self.src)
        self.assertIn("== U1TXD_OUT_IDX", self.src)

    def test_one_write_behind_the_control_switch(self) -> None:
        self.assertEqual(self.src.count("Serial1.write"), 1)
        body = self.src.split("void transmit(uint32_t now)", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("if (!cfg.control || cfg.idle < 0)\n    return;", body)
        self.assertIn("Serial1.write", body)
        for forbidden in ("Serial1.print", "uart_write_bytes", "Serial1.setPins"):
            self.assertNotIn(forbidden, self.src)

    def test_idle_pin_is_only_held_high(self) -> None:
        writes = re.findall(r"digitalWrite\(([^)]*)\)", self.src)
        self.assertEqual(writes, ["cfg.idle, HIGH"])

    def test_off_until_configured(self) -> None:
        self.assertRegex(self.src, r"bool enabled = false;")
        self.assertRegex(self.src, r"bool control = false;")
        self.assertIn('"/nasa.json"', self.src)


class BuildContracts(unittest.TestCase):
    def test_atom_image(self) -> None:
        ini = _read("platformio.ini")
        body = ini.split("[env:ESP32_ATOM_AC_RELEASE]", 1)[1].split("\n[", 1)[0]
        self.assertIn("extends = ESP32_4M", body)
        self.assertIn("""-D ONOFRE_OTA_VARIANT='"ESP32-ATOM-AC"'""", body)
        self.assertIn("-D FEATURES_EXPLICIT", body)
        self.assertIn("-DBOARD_HAS_PSRAM", body)  # unflagged: the PICO-D4 has none
        ota = _read(".github", "workflows", "firmware-ota.yml")
        self.assertRegex(ota, r"env: ESP32_ATOM_AC_RELEASE,\s+mcu: ESP32-ATOM-AC,\s+chip: esp32,\s+flash_size: 4MB")

    def test_only_the_bridge_and_atom_builds_carry_it(self) -> None:
        ini = configparser.ConfigParser(interpolation=None, strict=False)
        ini.read(ROOT / "platformio.ini")
        carriers = [s for s in ini.sections() if "SAMSUNG_NASA_BUS" in ini[s].get("build_flags", "")]
        self.assertEqual(sorted(carriers), sorted([BRIDGE, ATOM]))

    def test_hooks_are_guarded(self) -> None:
        main = _read("src", "main.cpp")
        web = _read("src", "WebServer.cpp")
        cfg = _read("include", "ConfigOnofre.h")
        self.assertIn("#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)\n  samsungNasaSetup();", main)
        self.assertIn("#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)\n    samsungNasaLoop();", main)
        self.assertIn('ROUTE("/nasa/state")', web)
        self.assertIn('ROUTE("/nasa/config")', web)
        self.assertIn('ROUTE("/nasa/command")', web)
        self.assertIn("samsungNasaUsesPin(pin)", cfg)


if __name__ == "__main__":
    unittest.main()
