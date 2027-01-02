#!/usr/bin/env python3
"""Builds and runs the Deye WiBLE host test (tools/test_deye_ble.cpp), and checks
the Bluetooth driver's contracts at the source level.

The protocol code in src/DeyeBleProtocol.cpp is pure: text and byte buffers in,
byte buffers out. It is compiled here with the host C++ compiler together with
the register map it shares with the Wi-Fi driver (src/SolarmanV5.cpp).
"""

from __future__ import annotations

import configparser
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parent.parent
TEST_SOURCE = ROOT / "tools" / "test_deye_ble.cpp"
UNITS = [ROOT / "src" / "DeyeBleProtocol.cpp", ROOT / "src" / "SolarmanV5.cpp"]


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _block(source: str, signature: str) -> str:
    start = source.index(signature)
    return source[start:source.index("\n}\n", start)]


class DeyeBleHostTest(unittest.TestCase):
    def test_protocol_reassembly_and_shared_map(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_deye_ble"
            base = [
                compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                "-I", str(ROOT / "include"),
                str(TEST_SOURCE), *map(str, UNITS), "-o", str(binary),
            ]
            build = subprocess.run(
                base[:1] + ["-fsanitize=address,undefined"] + base[1:],
                capture_output=True, text=True,
            )
            if build.returncode != 0:
                build = subprocess.run(base, capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("all checks passed", run.stdout)


class DeyeBleDriverContracts(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.config = _read("src", "ConfigOnofre.cpp")
        cls.sensors = _read("src", "Sensors.cpp")
        cls.sensor_header = _read("include", "Sensors.h")
        cls.worker = _read("src", "DeyeBle.cpp")
        cls.protocol = _read("src", "DeyeBleProtocol.cpp")
        cls.panel = panel_js()
        cls.ini = _read("platformio.ini")

    def test_code_exists_only_where_the_stack_is_built(self) -> None:
        # Every other build must stay exactly as it was.
        self.assertTrue(self.worker.startswith("#ifdef DEYE_BLE_SUPPORT"))
        self.assertIn("#if defined(DEYE_BLE_SUPPORT) || !defined(ARDUINO)", self.protocol)
        self.assertIn("DEYE_BLE = 99", self.sensor_header)
        capability = self.sensor_header[
            self.sensor_header.index("static bool isSupportedOnCurrentTarget("):
        ]
        switch = capability[:capability.index("#ifdef ESP8266")]
        self.assertRegex(switch, r"#ifdef DEYE_BLE_SUPPORT\s*(//[^\n]*\n\s*)*case DEYE_BLE:\s*#endif")

    def test_settings_survive_every_round_trip(self) -> None:
        for signature in (
            "bool ConfigOnofre::persist(",
            "bool ConfigOnofre::backup(",
            "void ConfigOnofre::json(",
            "ConfigUpdateResult ConfigOnofre::stageRestore(",
        ):
            self.assertIn("deyeble::writeSettings", _block(self.config, signature), signature)
        for signature in (
            "ConfigOnofre &ConfigOnofre::load(",
            "ConfigUpdateResult ConfigOnofre::stageRestore(",
            "ConfigUpdateResult preparePinUpdate(",
            "ConfigUpdateResult ConfigOnofre::update(",
        ):
            self.assertIn("deyeble::readSettings", _block(self.config, signature), signature)

    def test_radio_stays_out_of_the_feature_lease(self) -> None:
        self.assertNotIn("NimBLE", self.sensors)
        self.assertIn("deyeBleLoop();", self.sensors)
        loop = _block(self.worker, "void Sensor::deyeBleLoop()")
        self.assertNotIn("connect(", loop)
        self.assertIn("deyeble::startPoll(", loop)
        # Same payload as the Wi-Fi reader, so the cloud needs no change.
        self.assertIn("publishDeyeState(result);", loop)

    def test_read_and_disconnect_is_the_default(self) -> None:
        defaults = _block(self.worker, "void defaultSettings(Settings &settings)")
        self.assertIn("settings.keepConnected = false;", defaults)
        poll = _block(self.worker, "void runPoll(const PollRequest &job, deye::PollResult &out)")
        self.assertIn("if (!job.keepConnected || !statusOk || !serialOk || !genOk)", poll)

    def test_panel_offers_it_only_where_it_runs(self) -> None:
        self.assertIn('{ v: 99, t: "DEYE_BLE", n: "Inversor Deye (por Bluetooth)", pins: 0 }', self.panel)
        self.assertIn("config.deyeBleSupport === true", self.panel)
        self.assertIn('"DEYE_SOLARMAN", "DEYE_BLE"]', self.panel)  # ENERGY_DRIVERS
        self.assertIn('root["deyeBleSupport"] = true;', self.config)

    def test_only_builds_with_room_carry_the_stack(self) -> None:
        parser = configparser.ConfigParser(interpolation=None, strict=False)
        parser.read_string(self.ini)
        self.assertRegex(parser["deye_ble"]["lib_deps"], r"h2zero/NimBLE-Arduino@\d+\.\d+\.\d+")
        carrying = {
            name[len("env:"):]
            for name in parser.sections()
            if name.startswith("env:") and "${deye_ble.build_flags}" in parser[name].get("build_flags", "")
        }
        self.assertEqual(
            carrying,
            # ESP32C6_DEYE_8M (9.247): the bridge on an 8 MB C6, 3.3 MB OTA slots. The 4 MB
            # OTA env (ESP32C6_DEYE) was removed: only the USB-only bench env carries it on 4 MB.
            {"ESP32_RELEASE", "ESP32_TEST", "ESP32_DEBUG", "ESP32C6_DEYE_BLE_BENCH", "ESP32C6_DEYE_8M",
             "ESP32C6_RELEASE", "ESP32C6_8M_RELEASE"},
        )
        # Never through a shared section that 4 MB or C6 builds extend.
        for shared in ("ESP32_8M", "ESP32_4M", "ESP32_C3", "ESP32_C6"):
            self.assertNotIn("deye_ble", parser[shared].get("build_flags", ""), shared)
            self.assertNotIn("deye_ble", parser[shared].get("lib_deps", ""), shared)

    def test_production_bridge_env_has_two_ota_slots_and_its_own_variant(self) -> None:
        parser = configparser.ConfigParser(interpolation=None, strict=False)
        parser.read_string(self.ini)
        env = parser["env:ESP32C6_DEYE_8M"]
        table = ROOT / env["board_build.partitions"].strip()
        rows = [
            [field.strip() for field in line.split(",")]
            for line in table.read_text(encoding="utf-8").splitlines()
            if line.strip() and not line.lstrip().startswith("#")
        ]
        apps = [row for row in rows if row[1] == "app"]
        self.assertEqual([row[2] for row in apps], ["ota_0", "ota_1"])
        self.assertEqual(int(apps[0][4], 16), int(apps[1][4], 16))
        self.assertGreaterEqual(int(apps[0][4], 16), 3 * 1024 * 1024)
        # Contiguous. The tail of the 16 MB flash is left unused, as on the Unit C6L.
        for previous, following in zip(rows, rows[1:]):
            self.assertEqual(int(previous[3], 16) + int(previous[4], 16), int(following[3], 16))
        end = int(rows[-1][3], 16) + int(rows[-1][4], 16)
        self.assertLessEqual(end, 16 * 1024 * 1024)
        self.assertGreater(end, 8 * 1024 * 1024)
        self.assertIn("board_upload.flash_size", env)
        self.assertIn("16MB", env["board_upload.flash_size"])
        self.assertIn("ONOFRE_OTA_VARIANT='\"ESP32-C6-DEYE-8M\"'", env["build_flags"])
        self.assertNotIn("NO_KNX", env["build_flags"])
        # The PZEM leaves. The OLED was already out and stays out. Both Deye
        # readers stay: NO_DEYE_SOLARMAN would refuse the Bluetooth reader.
        self.assertIn("-D NO_PZEM", env["build_flags"])
        self.assertIn("-D NO_OLED_DISPLAY", env["build_flags"])
        self.assertNotIn("NO_DEYE_SOLARMAN", env["build_flags"])
        for name in ("PZEM004T", "PZEM004Tv30", "PZEM-004T-v30", "Adafruit SSD1306"):
            self.assertIn(name, env["lib_ignore"])
        # Access point (LEGACY_PROVISON stays) and Bluetooth provisioning.
        self.assertIn("-D ONOFRE_PROV_BOTH", env["build_flags"])
        for flag in ("ONOFRE_PROV_STARTS_BT_CONTROLLER", "ONOFRE_PROTOCOMM_NIMBLE_LOCAL",
                     "ONOFRE_PROV_STATIC_RANDOM_ADDR", "MYNEWT_VAL_BLE_SM_LEGACY=1",
                     "MYNEWT_VAL_BLE_SM_SC=1"):
            self.assertIn(flag, env["build_flags"])
        unflags = env.get("build_unflags", "")
        self.assertNotIn("LEGACY_PROVISON", unflags)
        self.assertIn("CONFIG_BT_NIMBLE_ROLE_PERIPHERAL_DISABLED", unflags)
        self.assertIn("CONFIG_BT_NIMBLE_ROLE_BROADCASTER_DISABLED", unflags)
        # A bridge with a different partition table must only ever get its own image.
        workflow = (ROOT / ".github/workflows/firmware-ota.yml").read_text(encoding="utf-8")
        self.assertRegex(workflow, r"env:\s*ESP32C6_DEYE_8M\s*,\s*mcu:\s*ESP32-C6-DEYE-8M\s*,")
        # The removed 4 MB image must not come back in the OTA matrix nor the build file.
        self.assertNotRegex(workflow, r"env:\s*ESP32C6_DEYE\s*,")
        self.assertNotIn("[env:ESP32C6_DEYE]", self.ini)

    def test_station_sleeps_where_bluetooth_shares_the_radio(self) -> None:
        # Wi-Fi and Bluetooth share one radio. With modem sleep off the logger
        # connection timed out about half the time (Bridge, 9.278 to 9.302).
        wifi = (ROOT / "src/CoreWiFi.cpp").read_text(encoding="utf-8")
        self.assertRegex(
            wifi,
            r"#if defined\(ESP32\) && defined\(DEYE_BLE_SUPPORT\)\s*"
            r"constexpr bool kStationModemSleep = true;\s*#else\s*"
            r"constexpr bool kStationModemSleep = false;")
        self.assertNotIn("WiFi.setSleep(false)", wifi)
        self.assertEqual(wifi.count("WiFi.setSleep(kStationModemSleep)"), 2)


if __name__ == "__main__":
    unittest.main()
