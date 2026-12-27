#!/usr/bin/env python3
"""Builds and runs the Solarman V5 / Deye host test (tools/test_solarman_v5.cpp).

The protocol code in src/SolarmanV5.cpp is pure: byte buffers in, byte buffers
out. It is compiled here with the host C++ compiler, so a framing or register-map
mistake fails the quick checks instead of a poll on a real inverter.
"""

from __future__ import annotations

from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parent.parent
TEST_SOURCE = ROOT / "tools" / "test_solarman_v5.cpp"
UNIT_SOURCE = ROOT / "src" / "SolarmanV5.cpp"


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


class SolarmanV5HostTest(unittest.TestCase):
    def test_protocol_and_register_maps(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_solarman_v5"
            base = [
                compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                "-I", str(ROOT / "include"),
                str(TEST_SOURCE), str(UNIT_SOURCE), "-o", str(binary),
            ]
            # Sanitizers catch an out-of-bounds read in the parser; not every
            # host toolchain ships them, so fall back to a plain build.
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

    def test_unit_is_kept_off_the_esp8266(self) -> None:
        # The ESP8266 loop must never block on a socket, and its static RAM has
        # no slack: the protocol code compiles only on ESP32 and on the host.
        source = UNIT_SOURCE.read_text(encoding="utf-8")
        self.assertIn("#if defined(ESP32) || !defined(ARDUINO)", source)


def _block(source: str, signature: str) -> str:
    start = source.index(signature)
    return source[start:source.index("\n}\n", start)]


class DeyeDriverContracts(unittest.TestCase):
    """The firmware side of the driver, checked at the source level."""

    @classmethod
    def setUpClass(cls) -> None:
        read = lambda *parts: ROOT.joinpath(*parts).read_text(encoding="utf-8")
        cls.config = read("src", "ConfigOnofre.cpp")
        cls.sensors = read("src", "Sensors.cpp")
        cls.sensor_header = read("include", "Sensors.h")
        cls.worker = read("src", "DeyeSolarman.cpp")
        cls.panel = panel_js()

    def test_settings_survive_every_round_trip(self) -> None:
        # Host, serial and model cannot be rediscovered from the hardware; a
        # path that drops them leaves a feature that never reads again.
        for signature in (
            "bool ConfigOnofre::persist(",
            "bool ConfigOnofre::backup(",
            "void ConfigOnofre::json(",
            "ConfigUpdateResult ConfigOnofre::stageRestore(",
        ):
            self.assertIn("deye::writeSettings", _block(self.config, signature), signature)
        for signature in (
            "ConfigOnofre &ConfigOnofre::load(",
            "ConfigUpdateResult ConfigOnofre::stageRestore(",
            "ConfigUpdateResult preparePinUpdate(",
            "ConfigUpdateResult ConfigOnofre::update(",
        ):
            self.assertIn("deye::readSettings", _block(self.config, signature), signature)

    def test_esp8266_never_runs_the_driver(self) -> None:
        capability = self.sensor_header[
            self.sensor_header.index("static bool isSupportedOnCurrentTarget("):
        ]
        switch = capability[:capability.index("#ifdef ESP8266")]
        # Accepted only inside the Wi-Fi poller's guard, which is the ESP32 family
        # minus the images that say NO_DEYE_SOLARMAN (include/Features.h); the
        # ESP8266 falls to default.
        self.assertRegex(switch, r"#ifdef WITH_DEYE_SOLARMAN\s*case DEYE_SOLARMAN:\s*#endif\s*break;")
        self.assertTrue(self.worker.startswith('#include "Features.h"\n#ifdef WITH_DEYE_SOLARMAN'))
        features = (ROOT / "include" / "Features.h").read_text(encoding="utf-8")
        self.assertIn("#if defined(ESP32) && !defined(NO_DEYE_SOLARMAN)\n#define WITH_DEYE_SOLARMAN", features)

    def test_the_socket_stays_out_of_the_feature_lease(self) -> None:
        # Sensor::loop() runs with the lease the actuators and web handlers
        # wait on: it may only hand over and collect polls.
        self.assertNotIn("WiFiClient", self.sensors)
        self.assertIn("deyeSolarmanLoop();", self.sensors)
        loop = _block(self.worker, "void Sensor::deyeSolarmanLoop()")
        self.assertNotIn("connect(", loop)
        self.assertIn("deye::startPoll(", loop)

    def test_payload_is_tagged_for_the_cloud(self) -> None:
        publish = _block(self.worker, "void Sensor::publishDeyeState(")
        self.assertIn('obj["inverter"] = "DEYE";', publish)
        for key in ("power", "pv", "grid", "batteryPower", "soc", "batteryVoltage",
                    "batteryCurrent", "voltage", "frequency", "powerImport",
                    "powerExport", "production", "status", "errorCount", "model",
                    "runState", "faults", "faultWords", "alarmWords", "gridRelay",
                    "genRelay", "gridStop", "serial", "pollMs", "detail"):
            self.assertIn(f'obj["{key}"]', publish, key)

    def test_every_discovery_path_is_in_the_payload(self) -> None:
        # Each Home Assistant entity reads a key the payload writes, and the
        # entity ids follow the ESPHome bridge's (label slug == unique id).
        discovery = (ROOT / "src" / "HomeAssistantMqttDiscovery.cpp").read_text()
        detail = _block(self.worker, "void addDeyeDetail(")
        rows = re.findall(r'\{"(\w+)", "([\w.\[\]]+)", "([^"]+)", ', discovery)
        self.assertGreater(len(rows), 60)
        for uid, path, label in rows:
            if path.startswith("detail."):
                key = path[len("detail."):].split("[")[0]
                self.assertIn(f'"{key}"', detail, path)
            if "_" in uid:
                slug = re.sub(r"[^a-z0-9]+", "_", label.lower()).strip("_")
                self.assertEqual(uid, slug, label)

    def test_panel_offers_it_only_where_it_runs(self) -> None:
        self.assertIn('{ v: 98, t: "DEYE_SOLARMAN", n: "Inversor Deye (por IP)", pins: 0 }', self.panel)
        self.assertIn("config.deyeSupport === true", self.panel)
        self.assertIn('"DEYE_SOLARMAN", "DEYE_BLE"]', self.panel)  # ENERGY_DRIVERS
        self.assertIn('root["deyeSupport"] = true;', self.config)


if __name__ == "__main__":
    unittest.main()
