#!/usr/bin/env python3
"""Builds and runs the presence -> outputs host test (tools/test_motion_outputs.cpp),
and checks at the source level that the automation is wired the way it has to be.

The decision itself (include/MotionOutputs.h) is pure and is exercised by the C++
test against a clock it owns. What cannot run on a host is the wiring: which
drivers call it, which actuators it may touch, and how the two options travel
through a configuration. Those are pinned here.
"""

from __future__ import annotations

from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
import firmware_source
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parent.parent
TEST_SOURCE = ROOT / "tools" / "test_motion_outputs.cpp"


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _read(*parts: str) -> str:
    return firmware_source.read(ROOT.joinpath(*parts))


def _block(source: str, signature: str, end: str = "\n}\n") -> str:
    start = source.index(signature)
    return source[start:source.index(end, start)]


class MotionOutputsHostTest(unittest.TestCase):
    def test_decision(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_motion_outputs"
            base = [
                compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                "-I", str(ROOT / "include"), str(TEST_SOURCE), "-o", str(binary),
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


class MotionOutputsWiringTest(unittest.TestCase):
    def test_only_lights_and_switches_are_ever_switched(self) -> None:
        driver = _block(_read("src", "Sensors.cpp"), "void Sensor::driveMotionOutputs(bool detected)")
        guard = driver.index("if (!actuator.isLight() && !actuator.isSwitch())")
        self.assertLess(guard, driver.index("actuator.changeState("),
                        "the kind of actuator is checked before anything is switched")
        self.assertIn("StateOrigin::AUTO", driver)
        # Switching off is for what this sensor switched on, nothing else.
        self.assertIn("else if (motionHold.owned & (1u << i))", driver)

    def test_every_presence_driver_feeds_the_automation(self) -> None:
        loop = _read("src", "Sensors.cpp")
        for case, call in (
            ("  case PIR:", "driveMotionOutputs(readPINToInt(inputs[0]) != 0);"),
            ("  case LD2410:", "driveMotionOutputs(radar.isConnected() && radar.presenceDetected());"),
            ("  case LD2420:", "driveMotionOutputs(present && lastFrame != 0 && millis() - lastFrame <= 10000ul);"),
            ("  case LD2412:", "driveMotionOutputs(present);"),
        ):
            body = loop[loop.index(case, loop.index("void Sensor::loop()")):]
            body = body[:body.index("\n  break;")]
            self.assertIn(call, body, case)
        header = _read("include", "Sensors.h")
        self.assertIn("return driver == PIR || driver == LD2410 || driver == LD2420 || driver == LD2412;", header)

    def test_a_pir_is_read_on_every_pass(self) -> None:
        loop = _read("src", "Sensors.cpp")
        pir = loop[loop.index("  case PIR:", loop.index("void Sensor::loop()")):]
        self.assertLess(pir.index("driveMotionOutputs("), pir.index("if (lastRead + delayRead < millis())"),
                        "the light must not wait for the publishing interval")

    def test_options_travel_with_the_configuration(self) -> None:
        config = _read("src", "ConfigOnofre.cpp")
        # stored, backed up, restored and shown to the panel
        self.assertGreaterEqual(config.count("writeMotionOutputs("), 5)
        self.assertGreaterEqual(config.count("readMotionOutputs("), 4)
        # The cloud's sync is not sent a field it does not know.
        self.assertIn("if (allFields)\n      writeMotionOutputs(s, a);", config)
        # An app that does not send the list must not wipe it.
        update = config[config.index('JsonVariantConst outputs = feature["motionOutputs"];'):]
        self.assertIn("if (outputs.is<JsonArrayConst>())", update[:200])
        self.assertIn('readMotionOffDelay(feature["motionOffDelay"], sensor.motionOffDelay)', config)
        # Copied into the document, not linked to a sensor copy that dies first.
        self.assertIn("ids.add(static_cast<const char *>(id));", config)

    def test_the_panel_offers_only_lights_and_switches(self) -> None:
        panel = panel_js()
        targets = _block(panel, "function motionTargets() {", "\n}\n")
        self.assertIn("/^(LIGHT|SWITCH)_/", targets)
        self.assertIn('const PRESENCE_DRIVERS = ["PIR", "LD2410", "LD2420", "LD2412"];', panel)
        self.assertIn("MOTION_MAX_OUTPUTS = 4;", panel)
        self.assertIn("constexpr uint8_t MAX_OUTPUTS = 4;", _read("include", "MotionOutputs.h"))


if __name__ == "__main__":
    unittest.main()
