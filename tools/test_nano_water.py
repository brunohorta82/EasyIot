#!/usr/bin/env python3
"""M5Stack NanoC6 as OnOfre Mini Water: the release env's contracts.

4 MB of flash, the old partition table, Grove I2C on GPIO2/GPIO1, the OTA
variant boards already in the field ask for, and the OnOfre Water feature set
without the Unit C6L display and LoRa radio.
"""

from __future__ import annotations

import configparser
import re
import unittest
from pathlib import Path

import check_flavor_symbols

ROOT = Path(__file__).resolve().parent.parent
ENV = "env:ESP32C6_NANO_WATER"
VARIANT = "ESP32-C6-NANO"
FLASH_BYTES = 4 * 1024 * 1024
# partitions_custom_c6.csv: two slots of 0x1C0000.
SLOT_BYTES = 0x1C0000


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _ini() -> configparser.ConfigParser:
    ini = configparser.ConfigParser(interpolation=None, strict=False)
    ini.read(ROOT / "platformio.ini")
    return ini


def _partitions(name: str) -> list[tuple[str, str, str, int, int]]:
    rows = []
    for line in (ROOT / name).read_text(encoding="utf-8").splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        cells = [cell.strip() for cell in line.split(",")]
        name_c, kind, subtype, offset, size = cells[:5]
        rows.append((name_c, kind, subtype, int(offset, 16), int(size, 16)))
    return rows


class NanoWaterBuildContracts(unittest.TestCase):
    def test_env_is_the_water_flavor_on_the_shared_c6_section(self) -> None:
        env = _ini()[ENV]
        flags = env["build_flags"]
        self.assertEqual(env["extends"].strip(), "ESP32_C6")
        self.assertIn("${ESP32_C6.build_flags}", flags)
        self.assertEqual(env["lib_deps"].strip(), "${ESP32_C6.lib_deps}")
        self.assertIn("${flavor_unitc6l_water.build_flags}", flags)
        flavor = [line.strip() for line in _ini()["flavor_unitc6l_water"]["build_flags"].splitlines()
                  if line.strip() and not line.strip().startswith(";")]
        self.assertEqual(flavor, ["-D FEATURES_EXPLICIT", "-D WITH_WATER_METER", "-D NO_DEYE_SOLARMAN"])
        self.assertIn("""-D ONOFRE_FLAVOR_LABEL='"OnOfre Mini Water"'""", flags)
        self.assertIn(f"""-D ONOFRE_OTA_VARIANT='"{VARIANT}"'""", flags)
        self.assertIn("-D ONOFRE_I2C_SDA=2", flags)
        self.assertIn("-D ONOFRE_I2C_SCL=1", flags)
        self.assertIn("-D WATER_METER_MODE", flags)
        # Not the Unit C6L board: no display, no LoRa, no Bluetooth-only setup.
        self.assertNotIn("UNIT_C6L", flags)
        self.assertNotIn("ONOFRE_I2C_SDA=5", flags)
        self.assertNotIn("core_ble_prov", flags)
        self.assertNotIn("LEGACY_PROVISON", env.get("build_unflags", ""))
        ignored = env["lib_ignore"]
        self.assertIn("ESP KNX IP Library", ignored)
        self.assertIn("ESPAsyncTCP", ignored)

    def test_flash_header_is_4mb_and_the_old_table_fits(self) -> None:
        env = _ini()[ENV]
        self.assertEqual(env["board_build.partitions"].strip(), "partitions_custom_c6.csv")
        self.assertEqual(env["board_upload.flash_size"].strip(), "4MB")
        self.assertEqual(int(env["board_upload.maximum_size"]), FLASH_BYTES)
        self.assertNotIn("16MB", env["board_upload.flash_size"])
        rows = _partitions("partitions_custom_c6.csv")
        apps = [row for row in rows if row[1] == "app"]
        self.assertEqual([row[2] for row in apps], ["ota_0", "ota_1"])
        self.assertEqual(apps[0][4], apps[1][4])
        self.assertEqual(apps[0][4], SLOT_BYTES)
        end = 0x9000
        for name, _kind, _subtype, offset, size in rows:
            self.assertGreaterEqual(offset, end, name)
            end = offset + size
        self.assertLessEqual(end, FLASH_BYTES)
        self.assertIn("spiffs", [row[0] for row in rows])

    def test_the_variant_and_label_belong_only_to_this_env(self) -> None:
        ini = _ini()
        for name in ini.sections():
            if name == ENV:
                continue
            flags = ini[name].get("build_flags", "")
            self.assertNotIn(VARIANT, flags, name)
            self.assertNotIn("OnOfre Mini Water", flags, name)

    def test_ota_workflow_publishes_the_4mb_variant(self) -> None:
        self.assertRegex(
            _read(".github", "workflows", "firmware-ota.yml"),
            rf"env: ESP32C6_NANO_WATER,\s+mcu: {VARIANT},\s+chip: esp32c6,\s+flash_size: 4MB",
        )

    def test_a_fresh_board_comes_up_as_a_water_meter(self) -> None:
        config = _read("src", "ConfigOnofre.cpp")
        block = config.split("#ifdef WATER_METER_MODE", 1)[1].split("#endif", 1)[0]
        self.assertIn("templateSelect(Template::WATER_METER);", block)

    def test_flavor_symbols_are_the_water_meter_and_not_the_unit_c6l(self) -> None:
        image = ["ConfigOnofre::loop()", "Sensor::ldcWater()"]
        self.assertEqual(check_flavor_symbols.check("ESP32C6_NANO_WATER", image), [])
        leaked = check_flavor_symbols.check(
            "ESP32C6_NANO_WATER", image + ["unitc6l::displayLoop()"])
        self.assertTrue(any("unit_c6l" in problem for problem in leaked), leaked)
        deye = check_flavor_symbols.check(
            "ESP32C6_NANO_WATER", image + ["Sensor::deyeSolarmanLoop()"])
        self.assertTrue(any("deye_solarman" in problem for problem in deye), deye)
        self.assertTrue(check_flavor_symbols.check("ESP32C6_NANO_WATER", ["ConfigOnofre::loop()"]))


if __name__ == "__main__":
    unittest.main()
