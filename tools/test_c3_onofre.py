#!/usr/bin/env python3
"""OnOfre C3: the functions of the OnOfre 32 (4 MB) on an ESP32-C3, under its own OTA variant."""

from __future__ import annotations

from pathlib import Path
import unittest

import check_flavor_symbols
from test_onofre_c6 import _defines, _parser, _probe

ROOT = Path(__file__).resolve().parent.parent
ENV = "ESP32C3_ONOFRE_RELEASE"
REFERENCE = "ESP32_4M_RELEASE"
MODULES = ("ACTUATORS", "KNX", "PZEM", "OLED", "GARDEN_VALVES", "IRRIGATION", "SENSORS_BASIC", "SENSORS_I2C",
           "PRESENCE_LD", "LD2410", "TMF882X", "WATER_METER", "TOFSENSE", "DEYE_SOLARMAN", "PANEL_HEAT", "HAN",
           "SHT4X")


def _modules(env: str, *extra: str) -> list[str]:
    defines = ["-D" + name for name in _defines(env)] + ["-DESP32"] + list(extra)
    return _probe(defines, MODULES)


class OnofreC3(unittest.TestCase):
    def test_board_and_variant_are_the_c3s(self) -> None:
        env = _parser()["env:" + ENV]
        flags = env["build_flags"]
        self.assertEqual(env["extends"].strip(), "ESP32_C3")
        self.assertEqual(env["board_build.partitions"].strip(), "partitions_custom_4m.csv")
        self.assertIn("""-D ONOFRE_OTA_VARIANT='"ESP32-C3-ONOFRE"'""", flags)
        self.assertIn("""-D ONOFRE_FLAVOR_LABEL='"OnOfre C3"'""", flags)
        self.assertIn("-D ESP32C3", flags)
        # Not the HAN reader, and the access point (LEGACY_PROVISON) is kept.
        self.assertIn("-D HAN_MODE", env["build_unflags"])
        self.assertNotIn("LEGACY_PROVISON", env["build_unflags"])
        self.assertNotIn("ONOFRE_PROV_BOTH", flags)

    def test_same_modules_as_the_onofre_32_4mb(self) -> None:
        self.assertEqual(_modules(ENV, "-DESP32C3"), _modules(REFERENCE))

    def test_every_sensor_is_in_and_energy_is_out(self) -> None:
        kept = _modules(ENV, "-DESP32C3")
        for module in ("ACTUATORS", "KNX", "SENSORS_BASIC", "SENSORS_I2C", "PRESENCE_LD", "LD2410", "TMF882X",
                       "WATER_METER", "TOFSENSE", "GARDEN_VALVES"):
            self.assertIn(module, kept)
        for module in ("PZEM", "OLED", "DEYE_SOLARMAN", "IRRIGATION", "HAN", "PANEL_HEAT"):
            self.assertNotIn(module, kept)

    def test_the_strip_and_the_boiler_stay_and_the_libraries_are_there(self) -> None:
        env = _parser()["env:" + ENV]
        self.assertIn("-D BOILER_SUPPORT", env["build_flags"])
        self.assertNotIn("LED_STRIP", env["build_unflags"])
        # It inherits the C3 library list (the sensors and the strip) and adds the access point's.
        self.assertIn("${ESP32_C3.lib_deps}", env["lib_deps"])
        self.assertIn("JustWifi", env["lib_deps"])
        for lib in ("LD2410", "TMF882x", "NeoPixelBus", "DHT", "DallasTemperature", "NewPing", "SHT4x"):
            self.assertIn(lib, _parser()["ESP32_C3"]["lib_deps"] + _parser()["extra"]["lib_deps"], lib)
        for lib in ("PZEM004T", "PZEM004Tv30", "Adafruit SSD1306"):
            self.assertIn(lib, env["lib_ignore"])

    def test_the_plain_c3_variant_stays_the_onofre_led_image(self) -> None:
        ini = _parser()
        self.assertNotIn("ONOFRE_OTA_VARIANT", ini["env:ESP32C3_LED_RELEASE"]["build_flags"])
        owners = [s for s in ini.sections() if "ESP32-C3-ONOFRE" in ini[s].get("build_flags", "")]
        self.assertEqual(owners, ["env:" + ENV])

    def test_published_by_the_release_matrix_and_checked_for_symbols(self) -> None:
        workflow = (ROOT / ".github" / "workflows" / "firmware-ota.yml").read_text(encoding="utf-8")
        self.assertRegex(workflow, r"env: ESP32C3_ONOFRE_RELEASE,\s+mcu: ESP32-C3-ONOFRE,\s+chip: esp32c3,\s+flash_size: 4MB")
        entry = check_flavor_symbols.FLAVORS[ENV]
        for module in entry["without"]:
            self.assertTrue(module in check_flavor_symbols.MODULE_SYMBOLS or module in check_flavor_symbols.EXTRA_SYMBOLS, module)
        self.assertNotIn("led", entry["without"])
        self.assertNotIn("boiler", entry["without"])
        self.assertTrue(any("ledStripSetup" in required for required in entry["required"]))


if __name__ == "__main__":
    unittest.main()
