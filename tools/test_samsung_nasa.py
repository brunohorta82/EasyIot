#!/usr/bin/env python3
"""Samsung NASA bus: host test of include/SamsungNasa.h and the source
contracts of src/SamsungNasaBus.cpp.

Listening is the default: no TX pin on the UART and no write until "control"
is on. Only the OnOfre Bridge and the OnOfre AC (ATOM) builds carry the bus.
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
ATOMS3 = "env:ESP32S3_ATOM_AC_RELEASE"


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
        self.assertEqual(begins, ["baud,SERIAL_8E1,cfg.rx,cfg.idle", "baud,SERIAL_8E1,cfg.rx,-1"])
        self.assertIn("if (cfg.control && cfg.idle >= 0)", self.src)
        self.assertRegex(self.src, r"if \(uartTxAttached\(\)\)\n    \{\n      Serial1\.end\(\);")
        self.assertIn("uart_get_TxPin(1) >= 0", self.src)
        self.assertIn("== U1TXD_OUT_IDX", self.src)

    def test_one_write_behind_the_control_switch(self) -> None:
        self.assertEqual(self.src.count("Serial1.write"), 2)  # one per protocol
        body = self.src.split("void transmit(uint32_t now)", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("if (!cfg.control || cfg.idle < 0)\n    return;", body)
        self.assertIn("Serial1.write", body)
        for forbidden in ("Serial1.print", "uart_write_bytes", "Serial1.setPins"):
            self.assertNotIn(forbidden, self.src)

    def test_idle_pin_is_only_held_high(self) -> None:
        writes = re.findall(r"digitalWrite\(([^)]*)\)", self.src)
        self.assertEqual(writes, ["cfg.idle, HIGH"])
        self.assertEqual(re.findall(r"gpio_set_level\(([^)]*)\)", self.src), ["pin, 1"])

    def test_the_line_is_held_from_power_on(self) -> None:
        hold = self.src.split("void holdIdle()", 1)[1].split("\n}\n", 1)[0]
        # High before it is an output, so that it never starts low.
        self.assertLess(hold.index("gpio_set_level(pin, 1)"), hold.index("pinMode(cfg.idle, OUTPUT)"))
        off = self.src.split("void start()", 1)[1].split("if (cfg.rx < 0)", 1)[0]
        self.assertIn("holdIdle();", off)
        self.assertIn("!config.pinInUse(", off)
        power = self.src.split("void samsungNasaPowerOn()", 1)[1].split("\n}\n", 1)[0]
        self.assertEqual(re.findall(r"pinMode\(([^)]*)\)", power),
                         ["SAMSUNG_NASA_LINE_TX, INPUT_PULLUP", "SAMSUNG_NASA_LINE_RX, INPUT_PULLUP"])
        setup = _read("src", "main.cpp").split("\nvoid setup()", 1)[1]
        steps = ["samsungNasaPowerOn();", "startFileSystem();", "samsungNasaLoadConfig();", "config.load();",
                 "setupWiFi();", "samsungNasaSetup();"]
        self.assertEqual([setup.index(s) for s in steps], sorted(setup.index(s) for s in steps))
        ini = _read("platformio.ini")
        for tx, rx, env in ((26, 32, "ESP32_ATOM_AC_RELEASE"), (2, 1, "ESP32S3_ATOM_AC_RELEASE")):
            block = ini.split(f"[env:{env}]", 1)[1].split("\n[env:", 1)[0]
            self.assertIn(f"-D SAMSUNG_NASA_LINE_TX={tx}\n", block)
            self.assertIn(f"-D SAMSUNG_NASA_LINE_RX={rx}\n", block)

    def test_off_until_configured(self) -> None:
        self.assertRegex(self.src, r"bool enabled = false;")
        self.assertRegex(self.src, r"bool control = false;")
        self.assertIn('"/nasa.json"', self.src)

    def test_an_unconfigured_ac_board_is_ready_for_commands(self) -> None:
        body = self.src.split("void listenByDefault()", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("#if defined(SAMSUNG_NASA_LINE_TX) && defined(SAMSUNG_NASA_LINE_RX)", body)
        self.assertIn("cfg.control = true;", body)
        self.assertIn("cfg.idle = SAMSUNG_NASA_LINE_TX;", body)

    def test_an_older_unit_that_is_off_has_no_room_temperature(self) -> None:
        body = self.src.split("void recordOld(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("if (in->climate.power != 1 && !in->rested)\n      return;", body)
        # Only after a rest, and only when no other unit shares the outdoor one.
        rest = self.src[self.src.index("void readRestingRoom("):self.src.index("void transmitOld(")]
        self.assertIn("if (indoorCount != 1)", rest)
        self.assertLess(rest.index("kRestMs"), rest.index("in.rested = true;"))
        self.assertRegex(body, r"if \(!s\.on && !in->rested\)\n  \{\n    in->climate\.room = nasa::kUnknownTemp;")

    def test_the_older_protocol_is_sent_only_with_commands_on(self) -> None:
        old = self.src.split("void transmitOld(uint32_t now)", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("if (!cfg.control || cfg.idle < 0 || !oldLine() || Serial1.available() > 0)", old)
        # Never a NASA packet on a line that is not known to be NASA.
        queue = self.src.split("bool enqueue(", 1)[1].split("\n}\n", 1)[0]
        self.assertLess(queue.index("if (oldLine())"), queue.index("if (!packetsOk)"))
        self.assertLess(queue.index("if (!packetsOk)"), queue.index("queue[queueCount++]"))
        other = self.src.split("void tryOtherBaud(uint32_t now)", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("if (!listening || packetsOk || oldFrames >= kOldSure", other)
        # The transceiver's input is never let go of while looking for the speed.
        self.assertIn("Serial1.updateBaudRate(baud);", other)
        self.assertNotIn("start(", other)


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

    def test_atoms3_image(self) -> None:
        ini = _read("platformio.ini")
        body = ini.split("[env:ESP32S3_ATOM_AC_RELEASE]", 1)[1].split("\n[", 1)[0]
        self.assertIn("extends = ESP32_8M", body)
        self.assertIn("board = m5stack-atoms3", body)
        self.assertIn("""-D ONOFRE_OTA_VARIANT='"ESP32-S3-ATOM-AC"'""", body)
        self.assertIn("-D FEATURES_EXPLICIT", body)
        self.assertIn("-DBOARD_HAS_PSRAM", body)  # unflagged: the S3FN8 has none
        ota = _read(".github", "workflows", "firmware-ota.yml")
        self.assertRegex(ota, r"env: ESP32S3_ATOM_AC_RELEASE,\s+mcu: ESP32-S3-ATOM-AC,\s+chip: esp32s3,\s+flash_size: 8MB")
        # The S3's ROM looks for the bootloader at 0x0, like the C3's.
        self.assertIn("esp32c3|esp32s3) BOOT_OFFSET=0x0", ota)
        bus = _read("src", "SamsungNasaBus.cpp")
        self.assertIn("static const int8_t ok[] = {1, 2, 5, 6, 7, 8, 38, 39};", bus)

    def test_atoms3_default_pins_stay_off_the_flash(self) -> None:
        # 9.305 scanned I2C on GPIO32/33 at boot; on the S3 GPIO26-32 are the
        # SPI flash, so the board reset in a loop. No default pin may be one of
        # the flash's, the USB's (19, 20) or a strap (0, 3, 45, 46).
        import re
        constants = _read("include", "Constants.h")
        pins = {name: int(value) for name, value in
                re.findall(r"constexpr (?:unsigned )?int (\w+)\{ONOFRE_S3_PINS \? (\d+)u? :", constants)}
        self.assertEqual(set(pins), {"INPUT_ONE", "INPUT_TWO", "OUTPUT_ONE", "OUTPUT_TWO", "PZEM_TX", "PZEM_RX", "SDA", "SCL"})
        for name, pin in pins.items():
            self.assertIn(pin, (5, 6, 7, 8, 38, 39), name)
        self.assertEqual((pins["SDA"], pins["SCL"]), (38, 39))

    def test_only_the_bridge_and_atom_builds_carry_it(self) -> None:
        ini = configparser.ConfigParser(interpolation=None, strict=False)
        ini.read(ROOT / "platformio.ini")
        carriers = [s for s in ini.sections() if "SAMSUNG_NASA_BUS" in ini[s].get("build_flags", "")]
        self.assertEqual(sorted(carriers), sorted([BRIDGE, ATOM, ATOMS3, "env:ESP32C3_AC_MIDEA_RELEASE"]))

    def test_only_a_numbered_unit_is_kept(self) -> None:
        # 20.FF.FF («AC 256») was stored as a unit, never spoke and could not be removed.
        bus = _read("src", "SamsungNasaBus.cpp")
        self.assertIn("if (nasa::isIndoorUnit(p.source))\n    if (Indoor *in", bus)
        load = bus[bus.index("void load()"):bus.index("void stop(const char *why)")]
        self.assertIn("nasa::isIndoorUnit(a)", load)

    def test_a_unit_can_be_removed(self) -> None:
        bus = _read("src", "SamsungNasaBus.cpp")
        loop = bus[bus.index("void samsungNasaLoop()"):]
        drop = loop[:loop.index("if (hasPending)")]
        # Gone from the list, the file, Home Assistant and the cloud.
        for step in ("dropIndoor(forgetUnit)", "save();", "discoveryTopic(forgetUnit)", "config.requestCloudIOSync();"):
            self.assertIn(step, drop)
        panel = _read("webpanel", "js", "flavor-ac.js")
        # Offered only on a unit that has said nothing, and asked twice.
        self.assertIn('data-fa="ask:', panel[panel.index("if (!c.mode)"):panel.index('const on = c.mode !== "off";')])
        self.assertNotIn('data-fa="forget:', panel[panel.index('const on = c.mode !== "off";'):])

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
