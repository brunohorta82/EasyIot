#!/usr/bin/env python3
"""Tank percentage on the level meters (TOFSense, SEN0676).

* tools/test_level_meter.cpp, built with the host compiler against
  include/LevelMeter.h: when two distances count as a tank, and the clamped
  0-100 % with one decimal.
* Source contracts: both drivers publish "level" beside "distance" only when
  calibrated; the two distances are loaded, stored, backed up, edited from the
  panel (absent = leave alone) and shown to the panel only (not the cloud
  sync); Home Assistant gets a "%" entity; the panel edits and shows them.
"""

from __future__ import annotations

from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parent.parent


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


class LevelMeterHostTest(unittest.TestCase):
    def test_maths(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_level_meter"
            build = subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_level_meter.cpp"),
                 "-o", str(binary)],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


class LevelMeterContracts(unittest.TestCase):
    def test_esp32_only(self) -> None:
        self.assertIn("#if defined(ESP32) && defined(WITH_TOFSENSE)\n#define WITH_TANK_LEVEL",
                      _read("include", "Features.h"))

    def test_both_drivers_publish_level_when_calibrated(self) -> None:
        loop = _read("src", "Sensors.cpp")
        self.assertIn('if (levelShown())\n          obj["level"] = levelmeter::percent(distanceMm / 10.0f, levelEmptyCm, levelFullCm);', loop)
        self.assertIn('if (levelShown())\n            obj["level"] = levelmeter::percent(value / 10.0f, levelEmptyCm, levelFullCm);', loop)
        self.assertNotIn("levelCalibrated()", loop)
        sensors_h = _read("include", "Sensors.h")
        self.assertIn("levelmeter::showsPercent(levelMode, levelEmptyCm, levelFullCm)", sensors_h)

    def test_config_round_trip(self) -> None:
        src = _read("src", "ConfigOnofre.cpp")
        self.assertIn('sensor.levelEmptyCm = levelmeter::sanitize(d[F("levelEmptyCm")] | 0.0f);', src)
        self.assertIn('a[F("levelEmptyCm")] = ss.levelEmptyCm;', src)        # persist
        self.assertIn('item[F("levelEmptyCm")] = sensor.levelEmptyCm;', src)  # backup
        self.assertIn('    if (s.isLevelMeter())\n    {\n      a[F("levelMode")] = levelmeter::modeName(s.levelMode);', src)  # panel + cloud sync
        self.assertIn('JsonVariantConst emptyCm = feature[F("levelEmptyCm")];', src)
        self.assertIn('removeFromHomeAssistant("sensor", String(F("level")) + id);', src)

    def test_level_mode_round_trip(self) -> None:
        src = _read("src", "ConfigOnofre.cpp")
        # Migration: absent or unknown falls back to the default from calibration.
        self.assertIn('if (!levelmeter::parseMode(d[F("levelMode")] | "", sensor.levelMode))\n'
                      '        sensor.levelMode = levelmeter::defaultMode(sensor.levelEmptyCm, sensor.levelFullCm);', src)
        self.assertIn('a[F("levelMode")] = levelmeter::modeName(ss.levelMode);', src)       # persist
        self.assertIn('item[F("levelMode")] = levelmeter::modeName(sensor.levelMode);', src)  # backup
        # Feature update: absent or unknown leaves it alone.
        self.assertIn('levelmeter::parseMode(feature[F("levelMode")] | "", sensor.levelMode);', src)

    def test_level_config_command(self) -> None:
        cloud = _read("src", "CloudIO.cpp")
        self.assertIn('strncmp(command.payload, "LEVEL_CONFIG:", 13) == 0', cloud)
        self.assertIn("config.setLevelConfig(command.payload + 13)", cloud)
        src = _read("src", "ConfigOnofre.cpp")
        body = src[src.index("ConfigUpdateResult ConfigOnofre::setLevelConfig"):]
        body = body[:body.index("\n}\n")]
        self.assertIn("levelmeter::parseConfigCommand(argument, command)", body)
        self.assertIn("sensor.isLevelMeter()", body)
        self.assertIn("addToHomeAssistant(sensor);", body)
        self.assertIn("requestCloudIOSync();", body)
        self.assertIn("persist()", body)

    def test_home_assistant_entity(self) -> None:
        ha = _read("src", "HomeAssistantMqttDiscovery.cpp")
        self.assertIn("if (!s.levelShown())", ha)
        self.assertIn('object[F("unit_of_meas")] = F("%");', ha)
        self.assertIn('{{ value_json.level | round(1) }}', ha)
        self.assertEqual(ha.count("announceTankLevel(s, object, uniqueId);"), 2)

    def test_panel(self) -> None:
        js = panel_js()
        self.assertIn('data-f="levelEmptyCm"', js)
        self.assertIn('data-f="levelFullCm"', js)
        self.assertIn('if (o.level != null', js)
        self.assertIn('data-f="levelMode"', js)
        self.assertIn('>Tanque</option>', js)
        self.assertIn('>Distância</option>', js)
        self.assertIn('(tank ? tankDistances(f, i, v) :', js)
        self.assertIn('if (levelModeOf(f) === "TANK" && o.level != null', js)


if __name__ == "__main__":
    unittest.main()
