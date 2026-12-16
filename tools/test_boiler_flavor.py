"""The boiler's own image (ESP32_BOILER_RELEASE) and the 4 MB image without the heat screens."""

from __future__ import annotations

import configparser
import unittest
from pathlib import Path

import firmware_source
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parents[1]


def env_body(name: str) -> str:
    ini = (ROOT / "platformio.ini").read_text(encoding="utf-8")
    return ini.split("[env:" + name + "]", 1)[1].split("\n[", 1)[0]


class BoilerFlavor(unittest.TestCase):
    def test_env_variant_and_layout(self) -> None:
        body = env_body("ESP32_BOILER_RELEASE")
        self.assertIn("extends = ESP32_4M", body)
        self.assertIn("""-D ONOFRE_OTA_VARIANT='"ESP32-BOILER"'""", body)
        self.assertIn("${ESP32_8M.build_flags}", body)  # BOILER_SUPPORT comes from here
        self.assertNotIn("ESP32_4M.build_flags", body)  # no second variant name
        unflags = body.split("build_unflags", 1)[1].split("build_flags =", 1)[0]
        self.assertIn("-D LED_STRIP", unflags)
        self.assertNotIn("BOILER_SUPPORT", unflags)
        self.assertNotIn("NO_PANEL_HEAT", body)
        # OnOfre Climate has no energy and no irrigation valves (Bruno, 16 Dec 2026).
        # The Bluetooth reader was never in this image.
        self.assertIn("-D NO_DEYE_SOLARMAN", body)
        self.assertIn("-D NO_GARDEN_VALVES", body)
        self.assertNotIn("DEYE_BLE_SUPPORT", body)
        ini = configparser.ConfigParser(interpolation=None, strict=False)
        ini.read(ROOT / "platformio.ini")
        self.assertEqual(ini["ESP32_4M"]["board_build.partitions"], "partitions_custom_4m.csv")

    def test_the_c6_image_matches_and_does_not_share_the_update(self) -> None:
        body = env_body("ESP32C6_CLIMATE_RELEASE")
        self.assertIn("""-D ONOFRE_FLAVOR_LABEL='"OnOfre Climate"'""", body)
        self.assertIn("""-D ONOFRE_OTA_VARIANT='"ESP32-C6-CLIMATE"'""", body)
        self.assertIn("-D BOILER_SUPPORT", body)
        self.assertIn("-D NO_DEYE_SOLARMAN", body)
        self.assertIn("-D NO_GARDEN_VALVES", body)
        self.assertIn("partitions_custom_c6_16m.csv", body)
        self.assertIn("16MB", body)
        wf = (ROOT / ".github/workflows/firmware-ota.yml").read_text(encoding="utf-8")
        self.assertRegex(
            wf,
            r"env: ESP32C6_CLIMATE_RELEASE,\s+mcu: ESP32-C6-CLIMATE,\s+chip: esp32c6,\s+flash_size: 16MB",
        )

    def test_release_matrix_builds_it(self) -> None:
        wf = (ROOT / ".github/workflows/firmware-ota.yml").read_text(encoding="utf-8")
        self.assertRegex(wf, r"env: ESP32_BOILER_RELEASE,\s+mcu: ESP32-BOILER,\s+chip: esp32,\s+flash_size: 4MB")

    def test_pico_8m_matches_the_boiler_and_does_not_share_the_update(self) -> None:
        body = env_body("ESP32_PICO_8M_HEAT_RELEASE")
        self.assertIn("extends = ESP32_8M", body)
        self.assertIn("board = esp32dev", body)
        self.assertIn("board_build.flash_mode = dio", body)
        self.assertIn("board_build.f_flash = 40000000L", body)
        self.assertIn("board_upload.flash_size = 8MB", body)
        self.assertIn("partitions_custom.csv", body)
        self.assertNotIn("partitions_custom_4m.csv", body)
        self.assertIn("""-D ONOFRE_FLAVOR_LABEL='"OnOfre Climate PICO"'""", body)
        self.assertIn("""-D ONOFRE_OTA_VARIANT='"ESP32-PICO-8M-HEAT"'""", body)
        self.assertIn("-D ONOFRE_PICO", body)
        self.assertIn("${ESP32_8M.build_flags}", body)  # BOILER_SUPPORT comes from here
        self.assertNotIn("NO_PANEL_HEAT", body)
        self.assertNotIn("DEYE_BLE_SUPPORT", body)
        for flag in ("-D NO_DEYE_SOLARMAN", "-D NO_GARDEN_VALVES", "-D NO_PZEM",
                     "-D NO_OLED_DISPLAY", "-D NO_PRESENCE_LD", "-D NO_LD2410",
                     "-D NO_TMF882X", "-D NO_WATER_METER", "-D NO_TOFSENSE"):
            self.assertIn(flag, body)
        unflags = body.split("build_unflags", 1)[1].split("build_flags =", 1)[0]
        self.assertIn("-D LED_STRIP", unflags)
        self.assertIn("BOARD_HAS_PSRAM", unflags)
        self.assertNotIn("BOILER_SUPPORT", unflags)
        wf = (ROOT / ".github/workflows/firmware-ota.yml").read_text(encoding="utf-8")
        self.assertRegex(
            wf,
            r"env: ESP32_PICO_8M_HEAT_RELEASE,\s+mcu: ESP32-PICO-8M-HEAT,\s+chip: esp32,\s+flash_size: 8MB",
        )
        text = (ROOT / "tools/check_flavor_symbols.py").read_text(encoding="utf-8")
        self.assertIn('FLAVORS["ESP32_PICO_8M_HEAT_RELEASE"] = _CLIMATE', text)

    def test_4m_keeps_the_logic_but_not_the_screens(self) -> None:
        body = env_body("ESP32_4M_RELEASE")
        self.assertIn("-D NO_PANEL_HEAT", body)
        self.assertNotIn("-D BOILER_SUPPORT", body)  # not unflagged: the logic stays
        self.assertIn("-D NO_PANEL_HEAT", env_body("ESP32_4M_DEBUG"))
        self.assertNotIn("NO_PANEL_HEAT", env_body("ESP32_RELEASE"))

    def test_heat_routes_follow_with_panel_heat(self) -> None:
        features = firmware_source.read(ROOT / "include/Features.h")
        self.assertIn("#if defined(ESP32) && defined(BOILER_SUPPORT) && !defined(NO_PANEL_HEAT)\n#define WITH_PANEL_HEAT",
                      features)
        server = (ROOT / "src/WebServer.cpp").read_text(encoding="utf-8")
        self.assertIn('#ifdef WITH_PANEL_HEAT\n#include "FlavorHeatJs.h"\n#endif', server)
        route = server.index('ROUTE("/js/flavor-heat.js")')
        self.assertGreater(server.rfind("#ifdef WITH_PANEL_HEAT", 0, route), server.rfind("#endif", 0, route))

    def test_flavor_ui_names_the_heat_screens_only_where_carried(self) -> None:
        config = firmware_source.read(ROOT / "src/ConfigOnofre.cpp")
        mask = config[config.index("uint8_t flavorUiMask()"):]
        mask = mask[:mask.index("\n}\n")]
        block = mask[mask.index("#ifdef WITH_PANEL_HEAT"):]
        block = block[:block.index("#endif")]
        self.assertIn("kFlavorUiBoiler", block)
        self.assertIn("kFlavorUiThermostat", block)

    def test_symbol_check_knows_the_image(self) -> None:
        text = (ROOT / "tools/check_flavor_symbols.py").read_text(encoding="utf-8")
        entry = text[text.index("_CLIMATE = {"):]
        entry = entry[:entry.index("}\n")]
        for module in ("irrigation", "pzem", "deye_solarman"):
            self.assertIn('"' + module + '"', entry)
        self.assertNotIn('"boiler"', entry)
        self.assertIn("boilerOnEspNowPacket", entry)
        self.assertNotIn("deyeSolarmanLoop", entry)

    def test_panel_degrades_without_a_flavor_ui_entry(self) -> None:
        # A boiler without its screen is not named in flavorUi: the panel shows the generic Início.
        self.assertIn("if (Array.isArray(config.flavorUi)) return config.flavorUi.filter((f) => FLAVORS[f]);", panel_js())


if __name__ == "__main__":
    unittest.main()
