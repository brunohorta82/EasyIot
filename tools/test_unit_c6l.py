#!/usr/bin/env python3
"""M5Stack Unit C6L as a water meter: host test of include/UnitC6L.h (the LoRa
radio and the display parked at boot) and the source contracts of its build.

The board's pins, its 16 MB partition table and its OTA variant belong to its
own env; none of it may leak into another C6 build.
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
ENV = "env:ESP32C6_UNITC6L_WATER"
VARIANT = "ESP32-C6-UNITC6L"
FLASH_BYTES = 16 * 1024 * 1024


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _ini() -> configparser.ConfigParser:
    ini = configparser.ConfigParser(interpolation=None, strict=False)
    ini.read(ROOT / "platformio.ini")
    return ini


def _partitions() -> list[tuple[str, str, str, int, int]]:
    table = ROOT / _ini()[ENV]["board_build.partitions"].strip()
    rows = []
    for line in table.read_text(encoding="utf-8").splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        name, kind, subtype, offset, size = [cell.strip() for cell in line.split(",")[:5]]
        rows.append((name, kind, subtype, int(offset, 16), int(size, 16)))
    return rows


class UnitC6LHostTest(unittest.TestCase):
    def test_parking_sequence(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_unit_c6l"
            subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_unit_c6l.cpp"),
                 "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class UnitC6LBuildContracts(unittest.TestCase):
    def test_env_pins_variant_and_flavor(self) -> None:
        env = _ini()[ENV]
        flags = env["build_flags"]
        self.assertEqual(env["extends"].strip(), "ESP32_C6")
        self.assertIn("${ESP32_C6.build_flags}", flags)
        self.assertEqual(env["lib_deps"].strip(), "${ESP32_C6.lib_deps}")
        self.assertIn("""-D ONOFRE_FLAVOR_LABEL='"OnOfre Water"'""", flags)
        for flag in ("-D UNIT_C6L", "-D ONOFRE_I2C_SDA=5", "-D ONOFRE_I2C_SCL=4", "-D WATER_METER_MODE",
                     f"""-D ONOFRE_OTA_VARIANT='"{VARIANT}"'""", "-D CORE_DEBUG_LEVEL=0", "-fno-exceptions"):
            self.assertIn(flag, flags)
        # Flavor plan: base + water meter only, named explicitly.
        self.assertIn("${flavor_unitc6l_water.build_flags}", flags)
        flavor = [line.strip() for line in _ini()["flavor_unitc6l_water"]["build_flags"].splitlines()
                  if line.strip()]
        self.assertEqual(flavor, ["-D FEATURES_EXPLICIT", "-D WITH_WATER_METER", "-D NO_DEYE_SOLARMAN"])
        self.assertNotIn("NO_", flags)
        self.assertNotIn("LED_STRIP", flags)
        self.assertNotIn("deye_ble", flags)
        # No LoRa library yet: the link is a later phase.
        self.assertNotIn("RadioLib", env.get("lib_deps", ""))
        # More than 8 MB: Wi-Fi over Bluetooth, so the access-point flag is taken out.
        self.assertIn("-D LEGACY_PROVISON", env["build_unflags"])
        self.assertIn("-D DEBUG_ONOFRE", env["build_unflags"])
        self.assertIn("-fexceptions", env["build_unflags"])
        self.assertEqual(env["board_upload.flash_size"].strip(), "16MB")
        self.assertEqual(int(env["board_upload.maximum_size"]), FLASH_BYTES)

    def test_board_flags_are_not_a_global_change(self) -> None:
        ini = _ini()
        for name in ini.sections():
            if name in (ENV, ENV + "_DEBUG", "flavor_unitc6l_water"):
                continue
            flags = ini[name].get("build_flags", "")
            for flag in ("UNIT_C6L", VARIANT):
                self.assertNotIn(flag, flags, name)
            # OnOfre Mini Water is a water meter too; it does not take this board's pins.
            if name != "env:ESP32C6_NANO_WATER":
                self.assertNotIn("WATER_METER_MODE", flags, name)

    def test_partition_table_fits_16_mb_without_overlap(self) -> None:
        rows = _partitions()
        apps = [row for row in rows if row[1] == "app"]
        self.assertEqual([row[2] for row in apps], ["ota_0", "ota_1"])
        self.assertEqual(apps[0][4], apps[1][4])
        self.assertGreaterEqual(apps[0][4], 0x330000)  # at least the 8 MB boards' slot
        self.assertEqual(apps[0][3] % 0x10000, 0)
        self.assertEqual(apps[1][3] % 0x10000, 0)
        self.assertIn("spiffs", [row[0] for row in rows])  # the label LittleFS looks for
        end = 0x9000
        for name, _kind, _subtype, offset, size in rows:
            self.assertGreaterEqual(offset, end, name)
            end = offset + size
        self.assertLessEqual(end, FLASH_BYTES)

    def test_ota_workflow_builds_the_variant(self) -> None:
        self.assertRegex(
            _read(".github", "workflows", "firmware-ota.yml"),
            rf"env: ESP32C6_UNITC6L_WATER,\s+mcu: {VARIANT},\s+chip: esp32c6,\s+flash_size: 16MB",
        )

    def test_only_the_grove_pins_are_offered(self) -> None:
        constants = _read("include", "Constants.h")
        board = constants.split("#elif defined(UNIT_C6L)", 1)[1].split("#else", 1)[0]
        pins = {int(p) for p in re.findall(r"\d+", re.search(r"\{([^}]*)\}", board).group(1))}
        self.assertEqual(pins, {4, 5})

    def test_debug_env_keeps_the_logs_and_bluetooth(self) -> None:
        debug = _ini()[ENV + "_DEBUG"]
        self.assertEqual(debug["extends"].strip(), ENV)
        self.assertIn("-D LEGACY_PROVISON", debug["build_unflags"])
        self.assertNotIn("DEBUG_ONOFRE", debug["build_unflags"])

    def test_a_fresh_board_advertises_its_bluetooth_name(self) -> None:
        # init() is the first-boot path (no stored file); without the name the
        # board advertised as "" and the apps' "ONOFRE" prefix never matched.
        config = _read("src", "ConfigOnofre.cpp")
        init = config.split("ConfigOnofre &ConfigOnofre::init()", 1)[1].split("\n}\n", 1)[0]
        self.assertIn('snprintf(provisionId, sizeof(provisionId), "ONOFRE%s", chipId);', init)

    def test_a_blank_file_system_is_mounted_after_formatting(self) -> None:
        main = _read("src", "main.cpp")
        body = main.split("void startFileSystem()", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("!LittleFS.format() || !LittleFS.begin()", body)

    def test_display_runs_under_the_sensor_lease(self) -> None:
        config = _read("src", "ConfigOnofre.cpp")
        body = config.split("void ConfigOnofre::loopSensors()", 1)[1].split("\n}\n", 1)[0]
        self.assertLess(body.index("unitc6l::displayLoop(sensors)"), body.rindex("endFeatureAccess()"))
        driver = _read("src", "UnitC6LDisplay.cpp")
        self.assertTrue(driver.startswith("#ifdef UNIT_C6L"))
        self.assertNotIn("delay(", driver)

    def test_header_pins_match_the_build(self) -> None:
        header = _read("include", "UnitC6L.h")
        self.assertRegex(header, r"IO_GROVE_SDA = 5;")
        self.assertRegex(header, r"IO_GROVE_SCL = 4;")

    def test_radio_is_parked_before_the_configuration_loads(self) -> None:
        main = _read("src", "main.cpp")
        setup = main.split("void setup()", 1)[1]
        self.assertLess(setup.index("unitc6l::parkAtBoot()"), setup.index("config.load();"))
        # The expander's bus is handed back, or Wire stays on its pins.
        source = _read("src", "UnitC6L.cpp")
        self.assertLess(source.index("Wire.begin(IO_EXPANDER_SDA, IO_EXPANDER_SCL"), source.index("Wire.end();"))
        self.assertTrue(source.startswith("#ifdef UNIT_C6L"))

    def test_fresh_board_comes_up_as_a_water_meter(self) -> None:
        config = _read("src", "ConfigOnofre.cpp")
        block = config.split("#ifdef WATER_METER_MODE", 1)[1].split("#endif", 1)[0]
        self.assertIn("templateSelect(Template::WATER_METER);", block)

    def test_xiao_antenna_switch_is_not_offered(self) -> None:
        # GPIO3 is the expander's interrupt line on this board.
        config = _read("src", "ConfigOnofre.cpp")
        self.assertEqual(config.count("#if defined(ESP32C6) && !defined(UNIT_C6L)"), 2)


if __name__ == "__main__":
    unittest.main()
