#!/usr/bin/env python3
"""Guided calibration of the water meter (LDC1612).

* tools/test_water_calibration.cpp, built with the host compiler against
  include/WaterCalibration.h: the threshold with and without a calibration,
  the quality of a measurement and a whole run of the session.
* Source contracts: the detector uses the calibrated cap, holds its count
  while the water is declared shut, feeds the session windows and turns; the
  two amplitudes are loaded, stored and backed up, shown to the panel only
  (not the cloud sync); the route answers status without an error code; the
  panel has the three steps.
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


class WaterCalibrationHostTest(unittest.TestCase):
    def test_maths_and_session(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_water_calibration"
            build = subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_water_calibration.cpp"),
                 "-o", str(binary)],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


class WaterCalibrationContracts(unittest.TestCase):
    def test_detector_uses_the_calibration(self) -> None:
        loop = _read("src", "Sensors.cpp")
        self.assertIn("waterFloor = watercal::floorFor(quiet, waterCalibrated() ? waterSignal : 0);", loop)
        self.assertNotIn("kFloorMax = 600", loop)
        # Shut water counts nothing; an open tap counts against the provisional threshold.
        self.assertIn("if (waterCal.holdsCount())\n    {\n      waterAbove = false;\n      return;\n    }", loop)
        self.assertIn("waterFloor = watercal::provisionalFloor(waterCal.noise);", loop)
        self.assertIn("waterCal.window(waterAmplitude, millis());", loop)
        self.assertIn("waterUnsavedTurns++;\n#ifdef WITH_WATER_CALIBRATION\n        waterCal.turn(waterAmplitude);", loop)
        # ESP32 only: on the ESP8266 the state would cost static RAM.
        self.assertIn("#if defined(ESP32) && defined(WITH_WATER_METER)\n#define WITH_WATER_CALIBRATION",
                      _read("include", "Features.h"))

    def test_start_waits_for_a_settled_filter_and_save_needs_a_usable_result(self) -> None:
        src = _read("src", "Sensors.cpp")
        self.assertIn("if (!waterPrimed || waterWindowsSettled < 2)\n      return false;\n    waterCal.start(millis());", src)
        self.assertIn("if (waterCal.phase != watercal::Phase::DONE ||\n        !watercal::usable(waterCal.noise, waterCal.signal))\n      return false;", src)

    def test_config_round_trip(self) -> None:
        src = _read("src", "ConfigOnofre.cpp")
        self.assertIn('sensor.waterNoise = d[F("waterNoise")] | 0L;', src)
        self.assertIn("if (sensor.waterCalibrated())\n        sensor.applyWaterCalibration();", src)
        self.assertIn('a[F("waterNoise")] = ss.waterNoise;', src)        # persist
        self.assertIn('item[F("waterSignal")] = sensor.waterSignal;', src)  # backup
        # The panel sees it; the cloud sync does not.
        self.assertIn('if (allFields)\n      {\n        a[F("waterNoise")] = s.waterNoise;', src)

    def test_route(self) -> None:
        web = _read("src", "WebServer.cpp")
        self.assertIn('ROUTE("/water/calibrate")', web)
        route = web[web.index('ROUTE("/water/calibrate")'):]
        route = route[:route.index("#endif")]
        self.assertIn("authorizeRequest(request)", route)
        self.assertIn("config.endFeatureAccess();", route)
        # 409 means a busy lease to the panel, which retries it.
        self.assertNotIn("setCode(409)", route)

    def test_panel_steps(self) -> None:
        panel = panel_js()
        for text in ("Fecha toda a água da casa", "A água está fechada", "Abre uma torneira",
                     "Sinal bom", "Sinal insuficiente", "Guardar calibração", "Não vi a roda a rodar"):
            self.assertIn(text, panel)
        self.assertIn('api("/water/calibrate"', panel)
        self.assertIn("waterCalBlock(f)", panel)


if __name__ == "__main__":
    unittest.main()
