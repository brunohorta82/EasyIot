#!/usr/bin/env python3
"""OnOfre PZEM on an ESP32-PICO with 8 MB: the functions of the ESP8266 OnOfre PZEM, nothing else."""

from __future__ import annotations

from pathlib import Path
import re
import unittest

import check_flavor_symbols
from test_onofre_c6 import _defines, _parser, _probe

ROOT = Path(__file__).resolve().parent.parent
ENV = "ESP32_PICO_8M_PZEM_RELEASE"
# What the ESP8266 OnOfre PZEM carries (FEATURES_EXPLICIT: relays, KNX, PZEM, OLED), plus the garden
# valves, which are plain relays there too.
KEPT = ("ACTUATORS", "KNX", "PZEM", "OLED", "GARDEN_VALVES")
GONE = ("IRRIGATION", "SENSORS_BASIC", "SENSORS_I2C", "PRESENCE_LD", "LD2410", "TMF882X", "WATER_METER",
        "TOFSENSE", "DEYE_SOLARMAN", "PANEL_HEAT", "HAN", "SHT4X")


class PzemPico(unittest.TestCase):
    def test_board_and_variant_are_the_picos(self) -> None:
        env = _parser()["env:" + ENV]
        flags = env["build_flags"]
        self.assertEqual(env["extends"].strip(), "ESP32_8M")
        self.assertEqual(env["board_build.flash_mode"].strip(), "dio")      # the in-package flash does not start in QIO
        self.assertEqual(env["board_upload.flash_size"].strip(), "8MB")
        self.assertIn("-DBOARD_HAS_PSRAM", env["build_unflags"])
        self.assertIn("""-D ONOFRE_OTA_VARIANT='"ESP32-PICO-8M-PZEM"'""", flags)
        self.assertIn("""-D ONOFRE_FLAVOR_LABEL='"OnOfre PZEM PICO"'""", flags)
        self.assertIn("-D ONOFRE_PICO", flags)
        self.assertNotIn("deye_ble", flags)

    def test_same_functions_as_the_esp8266_pzem(self) -> None:
        defines = ["-D" + name for name in _defines(ENV)]
        defines.append("-DESP32")
        self.assertEqual(_probe(defines, KEPT + GONE), list(KEPT))

    def test_it_finds_its_own_meter_and_no_other_image_does(self) -> None:
        ini = _parser()
        self.assertIn("-D PZEM_DISCOVERY", ini["env:" + ENV]["build_flags"])
        main = (ROOT / "src" / "main.cpp").read_text(encoding="utf-8")
        call = main[main.index("config.i2cDiscovery();"):]
        call = call[:call.index("#endif\n#endif")]
        self.assertIn("defined(PZEM_DISCOVERY) && defined(WITH_PZEM)", call)
        self.assertIn("config.pzemDiscovery();", call)
        carriers = [s for s in ini.sections() if "PZEM_DISCOVERY" in ini[s].get("build_flags", "")]
        self.assertEqual(carriers, ["env:" + ENV])

    def test_the_strip_and_the_boiler_are_unflagged(self) -> None:
        unflags = _parser()["env:" + ENV]["build_unflags"]
        self.assertIn("-D LED_STRIP", unflags)
        self.assertIn("-D BOILER_SUPPORT", unflags)

    def test_published_by_the_release_matrix_and_checked_for_symbols(self) -> None:
        workflow = (ROOT / ".github" / "workflows" / "firmware-ota.yml").read_text(encoding="utf-8")
        self.assertRegex(workflow, r"env: ESP32_PICO_8M_PZEM_RELEASE,\s+mcu: ESP32-PICO-8M-PZEM,\s+chip: esp32,\s+flash_size: 8MB")
        entry = check_flavor_symbols.FLAVORS[ENV]
        for module in entry["without"]:
            self.assertTrue(module in check_flavor_symbols.MODULE_SYMBOLS or module in check_flavor_symbols.EXTRA_SYMBOLS, module)
        self.assertNotIn("pzem", entry["without"])
        self.assertNotIn("oled", entry["without"])
        self.assertTrue(any("PZEM" in required for required in entry["required"]))

    def test_the_generic_esp32_images_no_longer_carry_the_scheduler(self) -> None:
        for env in ("ESP32_RELEASE", "ESP32C6_RELEASE"):
            self.assertIn("irrigation", check_flavor_symbols.FLAVORS[env]["without"], env)
            self.assertNotIn(check_flavor_symbols.IRRIGATION_SCHEDULER, check_flavor_symbols.FLAVORS[env]["required"], env)


if __name__ == "__main__":
    unittest.main()
