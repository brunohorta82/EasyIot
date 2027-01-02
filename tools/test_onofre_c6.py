"""OnOfre C6 and the trimmed OnOfre 32 (4 MB) image.

ESP32C6_RELEASE is the generic 8 MB ESP32 (ESP32_RELEASE) on a 16 MB C6, plus
Bluetooth Wi-Fi provisioning. ESP32_4M_RELEASE drops the PZEM, its OLED and the
Deye poller over Wi-Fi, and keeps the OTA variant ESP32-4M.
"""

from __future__ import annotations

import configparser
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

import firmware_source

ROOT = Path(__file__).resolve().parent.parent

# Modules Features.h turns on for a legacy ESP32 image with no NO_* flag,
# (no irrigation scheduler: only the OnOfre Rega carries it).
EIGHT_MB_MODULES = (
    "ACTUATORS", "KNX", "OLED", "PZEM", "SENSORS_BASIC", "SENSORS_I2C",
    "PRESENCE_LD", "LD2410", "TMF882X", "WATER_METER", "TOFSENSE", "GARDEN_VALVES",
    "DEYE_SOLARMAN", "PANEL_HEAT", "SHT4X",
)


def _parser() -> configparser.ConfigParser:
    parser = configparser.ConfigParser(interpolation=None, strict=False, inline_comment_prefixes=(";",))
    parser.read(ROOT / "platformio.ini", encoding="utf-8")
    return parser


def _resolve(ini: configparser.ConfigParser, section: str, key: str, depth: int = 0) -> str:
    if depth > 10:
        raise AssertionError(f"{section}.{key}: too deep")
    if section in ini and key in ini[section]:
        value = ini[section][key]
    elif section in ini and "extends" in ini[section]:
        return _resolve(ini, ini[section]["extends"].strip(), key, depth + 1)
    else:
        return ""

    def expand(match: re.Match) -> str:
        return _resolve(ini, match.group(1), match.group(2), depth + 1)

    return re.sub(r"\$\{([^.}]+)\.([^}]+)\}", expand, value)


def _defines(env: str) -> list[str]:
    ini = _parser()
    flags = _resolve(ini, "env:" + env, "build_flags")
    unflags = _resolve(ini, "env:" + env, "build_unflags")
    gone = set(re.findall(r"-D\s*([A-Za-z0-9_]+)", unflags))
    names = []
    for name in re.findall(r"-D\s*([A-Za-z0-9_]+)(?!=)", flags):
        if name not in gone and name not in names:
            names.append(name)
    return names


def _cxx() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _probe(defines: list[str], modules: tuple[str, ...]) -> list[str]:
    cxx = _cxx()
    if cxx is None:
        raise unittest.SkipTest("no C++ compiler")
    program = '#include "Features.h"\n#include <cstdio>\nint main() {\n'
    for module in modules:
        program += '#ifdef WITH_%s\n  std::puts("%s");\n#endif\n' % (module, module)
    program += "  return 0;\n}\n"
    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp) / "probe.cpp"
        exe = Path(tmp) / "probe"
        src.write_text(program, encoding="utf-8")
        build = subprocess.run([cxx, "-std=c++11", *defines, "-I", str(ROOT / "include"), str(src), "-o", str(exe)],
                               capture_output=True, text=True)
        if build.returncode != 0:
            raise AssertionError(build.stderr)
        return subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout.split()


class OnOfreC6(unittest.TestCase):
    def test_layout_label_and_variant(self) -> None:
        ini = _parser()
        env = ini["env:ESP32C6_RELEASE"]
        flags = env["build_flags"]
        unflags = env["build_unflags"]
        self.assertEqual(env["extends"].strip(), "ESP32_C6")
        self.assertIn("partitions_custom_c6_16m.csv", env["board_build.partitions"])
        self.assertIn("16MB", env["board_upload.flash_size"])
        self.assertIn("""-D ONOFRE_FLAVOR_LABEL='"OnOfre C6"'""", flags)
        self.assertIn("""-D ONOFRE_OTA_VARIANT='"ESP32-C6-ONOFRE"'""", flags)
        self.assertNotIn("WITH_IRRIGATION", flags)
        self.assertIn("-D LED_STRIP", flags)
        self.assertIn("-D BOILER_SUPPORT", flags)
        self.assertIn("-D ONOFRE_PROV_BOTH", flags)
        self.assertIn("${deye_ble.build_flags}", flags)
        self.assertIn("${deye_ble.lib_deps}", env["lib_deps"])
        # 2.8.x has no C6 RMT method (include/LedBus.h).
        self.assertIn("76afe832f74b0738a3fa1bba0caf389ade9e7693", env["lib_deps"])
        for flag in ("ONOFRE_PROV_STARTS_BT_CONTROLLER", "ONOFRE_PROTOCOMM_NIMBLE_LOCAL",
                     "ONOFRE_PROV_STATIC_RANDOM_ADDR", "MYNEWT_VAL_BLE_SM_LEGACY=1",
                     "MYNEWT_VAL_BLE_SM_SC=1"):
            self.assertIn(flag, flags)
        self.assertNotIn("LEGACY_PROVISON", unflags)
        self.assertIn("CONFIG_BT_NIMBLE_ROLE_PERIPHERAL_DISABLED", unflags)
        self.assertIn("CONFIG_BT_NIMBLE_ROLE_BROADCASTER_DISABLED", unflags)
        self.assertNotIn("IRRIGATION_MODE", flags)
        self.assertIn("HAN_MODE", unflags)
        self.assertNotIn("BOARD_HAS_PSRAM", flags)
        self.assertNotIn("FEATURES_EXPLICIT", flags)
        for absent in ("NO_PZEM", "NO_DEYE_SOLARMAN", "NO_OLED_DISPLAY", "NO_GARDEN_VALVES"):
            self.assertNotIn(absent, flags)

    def test_the_variant_is_unique_and_published(self) -> None:
        ini = (ROOT / "platformio.ini").read_text(encoding="utf-8")
        self.assertEqual(ini.count("-D ONOFRE_OTA_VARIANT='\"ESP32-C6-ONOFRE\"'"), 1)
        wf = (ROOT / ".github/workflows/firmware-ota.yml").read_text(encoding="utf-8")
        self.assertRegex(
            wf,
            r"env: ESP32C6_RELEASE,\s+mcu: ESP32-C6-ONOFRE,\s+chip: esp32c6,\s+flash_size: 16MB",
        )

    def test_the_8mb_c6_image_is_the_same_image_on_the_8mb_layout(self) -> None:
        ini = _parser()
        big, small = ini["env:ESP32C6_RELEASE"], ini["env:ESP32C6_8M_RELEASE"]
        swaps = (('"OnOfre C6"', '"OnOfre C6 (8 MB)"'), ('"ESP32-C6-ONOFRE"', '"ESP32-C6-ONOFRE-8M"'))
        expected = big["build_flags"]
        for old, new in swaps:
            self.assertEqual(expected.count(old), 1)
            expected = expected.replace(old, new)
        self.assertEqual(small["build_flags"], expected)
        for key in ("extends", "build_unflags", "lib_deps"):
            self.assertEqual(small[key], big[key])
        self.assertIn("partitions_custom_c6_easyhan.csv", small["board_build.partitions"])
        self.assertIn("8MB", small["board_upload.flash_size"])
        self.assertEqual(small["board_upload.maximum_size"].strip(), "8388608")
        text = (ROOT / "platformio.ini").read_text(encoding="utf-8")
        self.assertEqual(text.count("-D ONOFRE_OTA_VARIANT='\"ESP32-C6-ONOFRE-8M\"'"), 1)
        wf = (ROOT / ".github/workflows/firmware-ota.yml").read_text(encoding="utf-8")
        self.assertRegex(
            wf,
            r"env: ESP32C6_8M_RELEASE,\s+mcu: ESP32-C6-ONOFRE-8M,\s+chip: esp32c6,\s+flash_size: 8MB",
        )

    def test_same_modules_as_the_8mb_image(self) -> None:
        defines = ["-D" + name for name in _defines("ESP32C6_RELEASE")]
        defines.append("-DESP32")  # target builtin, not a -D in platformio.ini
        self.assertEqual(_probe(defines, EIGHT_MB_MODULES), list(EIGHT_MB_MODULES))


class OnOfre32FourMeg(unittest.TestCase):
    def test_energy_is_out_and_the_variant_stays(self) -> None:
        ini = _parser()
        env = ini["env:ESP32_4M_RELEASE"]
        flags = env["build_flags"]
        self.assertIn("""-D ONOFRE_FLAVOR_LABEL='"OnOfre 32 (4 MB)"'""", flags)
        self.assertIn("""-D ONOFRE_OTA_VARIANT='"ESP32-4M"'""", ini["ESP32_4M"]["build_flags"])
        self.assertNotIn("ONOFRE_OTA_VARIANT", flags)
        for flag in ("-D NO_PZEM", "-D NO_OLED_DISPLAY", "-D NO_DEYE_SOLARMAN", "-D NO_PANEL_HEAT"):
            self.assertIn(flag, flags)
        self.assertNotIn("DEYE_BLE", flags)
        self.assertNotIn("ONOFRE_PROV_BOTH", flags)
        ignored = env["lib_ignore"]
        self.assertIn("${ESP32_8M.lib_ignore}", ignored)
        for library in ("PZEM004T", "PZEM004Tv30", "Adafruit SSD1306", "Adafruit GFX Library"):
            self.assertIn(library, ignored)

    def test_the_modules_that_stay(self) -> None:
        kept = ("ACTUATORS", "KNX", "SENSORS_BASIC", "SENSORS_I2C", "PRESENCE_LD", "LD2410",
                "TMF882X", "WATER_METER", "TOFSENSE", "GARDEN_VALVES", "SHT4X")
        gone = ("OLED", "PZEM", "DEYE_SOLARMAN", "IRRIGATION", "PANEL_HEAT", "HAN")
        defines = ["-D" + name for name in _defines("ESP32_4M_RELEASE")]
        defines.append("-DESP32")
        self.assertEqual(_probe(defines, kept + gone), list(kept))

    def test_symbol_check_drops_energy_and_keeps_the_strip_and_boiler(self) -> None:
        text = firmware_source.read(ROOT / "tools/check_flavor_symbols.py")
        entry = text[text.index('FLAVORS["ESP32_4M_RELEASE"]'):]
        entry = entry[:entry.index("}\n")]
        for module in ("pzem", "oled", "deye_solarman", "irrigation"):
            self.assertIn('"' + module + '"', entry)
        self.assertIn("ledStripSetup", entry)
        self.assertIn("boilerOnEspNowPacket", entry)


if __name__ == "__main__":
    unittest.main()
