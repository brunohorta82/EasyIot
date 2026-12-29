#!/usr/bin/env python3
"""GET /api/pins and the classic ESP32 pin table (HANDOFF step 6).

* tools/test_pin_caps.cpp, built with the host compiler against
  include/PinCaps.h: ADC/touch/DAC channels, strapping, flash, UART, USB and
  the board labels for each chip, from the datasheets.
* Source contracts: the route authorizes, reads under the feature lease and
  lists only offered pins; the classic ESP32 no longer offers GPIO20/37/38,
  which the WROOM-32 does not have, while ESP32C3_HAN keeps its table.
"""

from __future__ import annotations

from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent
SERVER = (ROOT / "src" / "WebServer.cpp").read_text(encoding="utf-8")
PINS = (ROOT / "src" / "PinsApi.cpp").read_text(encoding="utf-8")
CONSTANTS = (ROOT / "include" / "Constants.h").read_text(encoding="utf-8")


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


class PinCapsHostTest(unittest.TestCase):
    def test_tables(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_pin_caps"
            subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_pin_caps.cpp"),
                 "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class ApiPinsContract(unittest.TestCase):
    def test_route_is_authorized_and_leased(self) -> None:
        route = SERVER.split('server.on(ROUTE("/api/pins"), HTTP_GET', 1)[1].split("request->send(response); });", 1)[0]
        order = [route.index(x) for x in (
            "authorizeRequest(request)", 'config.waitBeginFeatureAccess("web"', "pinsJson(root);", "config.endFeatureAccess();")]
        self.assertEqual(order, sorted(order))
        self.assertIn("sendFeatureBusy(request);", route)

    def test_only_offered_pins_and_every_owner(self) -> None:
        self.assertIn("offeredPin(gpio, &inputOnly)", PINS)
        self.assertNotIn("DefaultPins::outputInputPins", PINS)  # one table copy in RAM
        config_src = (ROOT / "src" / "ConfigOnofre.cpp").read_text(encoding="utf-8")
        offered = config_src.split("bool offeredPin(unsigned gpio, bool *inputOnly)", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("DefaultPins::outputInputPins", offered)
        self.assertIn("DefaultPins::intputOnlyPins", offered)
        self.assertIn("antennaReservesPin(p)", offered)
        for role in ('F("input")', 'F("output")', 'F("sensor")', 'F("strip")', 'F("boiler")'):
            self.assertIn(role, PINS)
        self.assertIn("Sensor::fixedRuntimeInputs(s.driver, claimed)", PINS)


class ClassicEsp32PinTable(unittest.TestCase):
    def _tables(self):
        block = CONSTANTS.split("namespace DefaultPins", 1)[1].split("#ifdef ESP32C3", 1)[0]
        c3, classic = block.split("#else", 1)
        return c3, classic.split("#endif", 1)[0]

    def test_classic_esp32_has_no_missing_gpio(self) -> None:
        _, classic = self._tables()
        out = [int(x) for x in re.search(r"outputInputPins\[\] = \{([^}]*)\}", classic).group(1).split(",")]
        inp = [int(x) for x in re.search(r"intputOnlyPins\[\] = \{([^}]*)\}", classic).group(1).split(",")]
        self.assertNotIn(20, out)
        self.assertNotIn(37, inp)
        self.assertNotIn(38, inp)
        self.assertIn(21, out)  # the HAN RX the classic table promises

    def test_atoms3_offers_only_the_pins_the_board_brings_out(self) -> None:
        _, classic = self._tables()
        s3 = classic.split("#elif defined(CONFIG_IDF_TARGET_ESP32S3)", 1)[1].split("#else", 1)[0]
        out = [int(x) for x in re.search(r"outputInputPins\[\] = \{([^}]*)\}", s3).group(1).split(",")]
        self.assertEqual(out, [1, 2, 5, 6, 7, 8, 38, 39])
        self.assertNotIn("intputOnlyPins", s3)  # the S3 has no input-only pins

    def test_pico_drops_the_flash_and_psram_pins(self) -> None:
        _, classic = self._tables()
        pico = classic.split("#else", 1)[1]
        out = [int(x) for x in re.search(r"outputInputPins\[\] = \{([^}]*)\}", pico).group(1).split(",")]
        for gpio in (6, 7, 8, 9, 10, 11, 16, 17):
            self.assertNotIn(gpio, out, gpio)
        for gpio in (4, 5, 12, 13, 14, 19, 20, 21, 22, 25, 26, 27):
            self.assertIn(gpio, out, gpio)
        boiler = (ROOT / "src" / "Boiler.cpp").read_text(encoding="utf-8")
        branch = boiler.split("#if defined(ONOFRE_PICO)", 1)[1].split("#else", 1)[0]
        safe = [int(x) for x in re.search(r"safePins\[\] = \{([^}]*)\}", branch).group(1).split(",")]
        for gpio in (6, 7, 8, 9, 10, 11, 16, 17):
            self.assertNotIn(gpio, safe, gpio)
        for gpio in (4, 5, 20, 25, 32, 33):
            self.assertIn(gpio, safe, gpio)

    def test_c3_han_keeps_its_meter_pair(self) -> None:
        c3, _ = self._tables()
        self.assertIn("#if defined(CONFIG_IDF_TARGET_ESP32C3)", c3)
        out = [int(x) for x in re.search(r"outputInputPins\[\] = \{([^}]*)\}", c3).group(1).split(",")]
        self.assertIn(7, out)
        self.assertIn(21, out)


class C6PinTable(unittest.TestCase):
    def _c6(self) -> str:
        block = CONSTANTS.split("#ifdef ESP32C6\n// Seeed XIAO", 1)[1]
        return block.split("#ifdef ESP8266", 1)[0]

    @staticmethod
    def _pins(text: str) -> list[int]:
        return [int(x) for x in re.search(r"outputInputPins\[\] = \{([^}]*)\}", text).group(1).split(",")]

    def test_uart0_pair_offered_only_with_the_console_on_usb(self) -> None:
        c6 = self._c6()
        usb = c6.split("#elif defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT", 1)[1]
        usb, uart = usb.split("#else", 1)
        self.assertIn(16, self._pins(usb))
        self.assertIn(17, self._pins(usb))
        self.assertNotIn(16, self._pins(uart))
        self.assertNotIn(17, self._pins(uart))
        # The two lists differ only by the UART0 pair.
        self.assertEqual(sorted(set(self._pins(usb)) - set(self._pins(uart))), [16, 17])

    def test_every_c6_env_has_the_console_on_usb(self) -> None:
        ini = (ROOT / "platformio.ini").read_text(encoding="utf-8")
        base = ini.split("[ESP32_C6]", 1)[1].split("\n[", 1)[0]
        self.assertIn("-D ARDUINO_USB_CDC_ON_BOOT=1", base)


if __name__ == "__main__":
    unittest.main()
