#!/usr/bin/env python3
"""Source contracts for the BTF-Lighting SP803E board (phase 1).

The strip's data pin (GPIO16) and the on-board key (GPIO0) are fixed by the
build. They must never leak into the general pin list, and the board must have
its own OTA variant so the cloud never hands it the generic 4 MB image.
"""

import configparser
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENV = "env:ESP32_SP803E_RELEASE"


def flags(section: str) -> str:
    ini = configparser.ConfigParser(interpolation=None, strict=False)
    ini.read(ROOT / "platformio.ini")
    return ini[section]["build_flags"]


class Sp803eContracts(unittest.TestCase):
    def test_env_pins_variant_and_layout(self) -> None:
        ini = (ROOT / "platformio.ini").read_text(encoding="utf-8")
        body = ini.split("[" + ENV + "]", 1)[1].split("\n[", 1)[0]
        self.assertIn("extends = ESP32_4M", body)
        self.assertIn("-D LED_STRIP_PIN=16", body)
        self.assertIn("-D LED_STRIP_BUTTON_PIN=0", body)
        self.assertIn("""-D ONOFRE_OTA_VARIANT='"ESP32-SP803E"'""", body)
        self.assertIn("-DBOARD_HAS_PSRAM", body)  # unflagged: the WROOM has no PSRAM
        # The 4 MB variant name must not be defined a second time.
        self.assertNotIn("ESP32_4M.build_flags", body)
        self.assertIn("${ESP32_8M.build_flags}", body)

    def test_ota_workflow_builds_the_variant(self) -> None:
        wf = (ROOT / ".github/workflows/firmware-ota.yml").read_text(encoding="utf-8")
        self.assertRegex(
            wf,
            r"env: ESP32_SP803E_RELEASE,\s+mcu: ESP32-SP803E,\s+chip: esp32,\s+flash_size: 4MB",
        )

    def test_strip_pin_is_not_a_general_pin(self) -> None:
        constants = (ROOT / "include/Constants.h").read_text(encoding="utf-8")
        # The classic-ESP32 table (the ESP8266 has its own, where 16 is a normal pin).
        esp32 = constants.split("#if defined(ESP32) && !defined(ESP32C6) && !defined(ESP32C3)", 1)[1].split("#endif", 1)[0]
        table = re.search(r"outputInputPins\[\]\s*=\s*\{([^}]*)\}", esp32).group(1)
        pins = {int(p) for p in re.findall(r"\d+", table)}
        self.assertNotIn(16, pins)
        self.assertNotIn(0, pins)
        cpp = (ROOT / "src/LedStrip.cpp").read_text(encoding="utf-8")
        self.assertIn("stripPinAllowed(pin)", cpp)
        self.assertIn("pin == LED_STRIP_PIN", cpp)

    def test_button_is_read_only_and_resets_through_the_panel_path(self) -> None:
        cpp = (ROOT / "src/LedStrip.cpp").read_text(encoding="utf-8")
        block = cpp.split("// The board's own key", 1)[1].split("void ledStripSetup()", 1)[0]
        self.assertIn("stripButton.begin(LED_STRIP_BUTTON_PIN)", cpp)
        self.assertNotIn("OUTPUT", cpp[cpp.index("stripButton.begin") - 200 : cpp.index("stripButton.begin") + 400])
        self.assertIn("config.requestLoadDefaults()", block)
        self.assertIn("kButtonResetMs = 10000", block)
        self.assertIn("kButtonCycleMs = 1000", block)
        self.assertIn("kButtonResetMaxMs = 30000", block)
        # The reset is taken on release only, inside the 10-30 s window, never while
        # the key is still down (a line held low for good must never wipe the board).
        self.assertNotIn("setLongClickDetectedHandler", cpp)
        released = block.split("void onButtonReleased", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("held > kButtonResetMaxMs) return", released)
        self.assertLess(released.index("kButtonResetMaxMs"), released.index("requestLoadDefaults"))
        # Button2 only starts after the key has read released, so a key held at boot is ignored.
        poll = block.split("void buttonPoll", 1)[1]
        self.assertLess(poll.index("== LOW"), poll.index("stripButton.begin"))

    def test_panel_offers_the_board_pin_for_the_strip_only(self) -> None:
        js = (ROOT / "webpanel/js/index.js").read_text(encoding="utf-8")
        self.assertIn("config.ledStripPin", js)
        self.assertIn("fillNewFeaturePins(!!d && d.v === 200)", js)
        self.assertIn('"ledStripPin"', js)  # read-only: never sent back with POST /config
        cfg = (ROOT / "src/ConfigOnofre.cpp").read_text(encoding="utf-8")
        self.assertIn('root["ledStripPin"]', cfg)


if __name__ == "__main__":
    unittest.main()
