#!/usr/bin/env python3
"""Builds and runs the LD2410 / LD2412 tuning host test (tools/test_ld24_config.cpp),
and checks at the source level how the settings are wired.

The mapping (metres to gates, presets to thresholds, what to write) and the
frames are pure (include/Ld24Config.h) and run in the C++ test. What cannot run
on a host is the wiring: when the radar is read and written, that an old
configuration leaves it alone, that the fields stay out of the cloud's payload
and out of the ESP8266 image. Those are pinned here.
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
TEST_SOURCE = ROOT / "tools" / "test_ld24_config.cpp"


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _block(source: str, signature: str, end: str = "\n}\n") -> str:
    start = source.index(signature)
    return source[start:source.index(end, start)]


class Ld24ConfigHostTest(unittest.TestCase):
    def test_mapping_and_frames(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_ld24_config"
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


class Ld24WiringTest(unittest.TestCase):
    def test_ld2410_begin_is_no_longer_inverted(self) -> None:
        loop = _read("src", "Sensors.cpp")
        body = loop[loop.index("  case LD2410:", loop.index("void Sensor::loop()")):]
        body = body[:body.index("\n    break;\n  }")]
        self.assertIn("if (!radar.begin(Serial1))", body)
        self.assertNotIn("if (radar.begin(Serial1))", body)
        # After an exchange the library's parser starts afresh.
        self.assertIn("radar = ld2410();", body)
        self.assertIn("radar.begin(Serial1, false);", body)

    def test_both_radars_sync_at_start_up(self) -> None:
        loop = _read("src", "Sensors.cpp")
        for case in ("  case LD2410:", "  case LD2412:"):
            body = loop[loop.index(case, loop.index("void Sensor::loop()")):]
            body = body[:body.index("\n  break;") if case.endswith("LD2412:") else body.index("\n    break;\n  }")]
            self.assertIn("requestRadarSync(", body, case)
            self.assertIn("runRadarSync(*this, Serial1)", body, case)

    def test_nothing_is_written_blind_or_twice(self) -> None:
        sync = _block(_read("src", "Sensors.cpp"), "bool syncRadar(Sensor &sensor, Stream &port)")
        # Writes only after a successful read, only when the user chose
        # something, and only what the plan says differs.
        self.assertIn("if (reported.read && sensor.radarSettings.touchesAnything())", sync)
        self.assertIn("if (plan.any())", sync)
        self.assertLess(sync.index("radarRead(port, model, reported)"), sync.index("ld24::commandsFor("))
        # Every exchange ends the configuration mode, so the radar reports again.
        self.assertGreaterEqual(sync.count("ld24::CMD_END_CONFIG"), 2)

    def test_settings_travel_with_the_configuration(self) -> None:
        config = _read("src", "ConfigOnofre.cpp")
        # load, restore, update
        self.assertGreaterEqual(config.count("readRadarSettings("), 4)
        # stored, backed up, restored, shown to the panel
        self.assertGreaterEqual(config.count("writeRadarSettings("), 5)
        # A save applies a change at once (the loop does the writing).
        self.assertIn("if (readRadarSettings(feature, sensor))\n            sensor.requestRadarSync();", config)
        # The cloud's sync is not sent fields it does not know.
        self.assertIn("    if (allFields)\n    {\n      writeRadarSettings(s, a);\n      writeRadarReported(s, a);", config)

    def test_payload_keys(self) -> None:
        config = _read("src", "ConfigOnofre.cpp")
        write = _block(config, "static void writeRadarSettings(const Sensor &sensor, JsonObject out)")
        for key in ("radarMaxGate", "radarIdle", "radarPreset", "radarAdvanced", "radarMove", "radarStill"):
            self.assertIn('"' + key + '"', write, key)
        # Every key is conditional: an untouched radar stores nothing.
        self.assertIn("if (settings.maxGate > 0)", write)
        self.assertIn("if (settings.idleSeconds >= 0)", write)
        self.assertIn("if (settings.preset != ld24::Preset::NONE)", write)
        self.assertIn("if (settings.advanced)", write)
        reported = _block(config, "static void writeRadarReported(const Sensor &sensor, JsonObject out)")
        for key in ("read", "gates", "gateCm", "maxMovingGate", "maxStillGate", "idle", "move", "still"):
            self.assertIn('radar["' + key + '"]', reported, key)
        read = _block(config, "static bool readRadarSettings(JsonVariantConst value, Sensor &sensor)")
        # Absent fields keep what is stored: each one is read only when present.
        for key in ("radarMaxGate", "radarIdle", "radarPreset", "radarAdvanced"):
            self.assertRegex(read, r'value\["' + key + r'"\];\n  if \(\w+\.is<')

    def test_an_old_configuration_changes_nothing(self) -> None:
        header = _read("include", "Ld24Config.h")
        settings = _block(header, "  struct Settings", "\n  };\n")
        self.assertIn("int16_t maxGate = -1;", settings)
        self.assertIn("int32_t idleSeconds = -1;", settings)
        self.assertIn("Preset preset = Preset::NONE;", settings)
        self.assertIn("bool advanced = false;", settings)

    def test_esp8266_carries_none_of_it(self) -> None:
        header = _read("include", "Sensors.h")
        self.assertIn('#ifdef ESP32\n#include "Ld24Config.h"\n#endif', header)
        members = header[header.index("  ld24::Settings radarSettings;") - 400:header.index("  ld24::Settings radarSettings;")]
        self.assertIn("#ifdef ESP32", members)
        config = _read("src", "ConfigOnofre.cpp")
        for call in re.finditer(r"(read|write)Radar(Settings|Reported)\(", config):
            before = config[:call.start()]
            self.assertGreater(before.rfind("#ifdef ESP32"), before.rfind("#endif"),
                               "every radar call sits inside #ifdef ESP32")

    def test_panel(self) -> None:
        panel = panel_js()
        self.assertIn('const RADAR_DRIVERS = ["LD2410", "LD2412"];', panel)
        editor = _block(panel, "function radarEditor(f, i) {")
        for label in ("ALCANCE MÁXIMO", "TEMPO SEM PRESENÇA", "SENSIBILIDADE", "Avançado"):
            self.assertIn(label, editor)
        # Presets only where the factory table is known.
        self.assertIn('f.driver === "LD2410" ?', editor)
        self.assertIn('Não mexer', panel)
        self.assertIn("(RADAR_DRIVERS.indexOf(f.driver) >= 0 ? radarEditor(f, i) : \"\")", panel)


if __name__ == "__main__":
    unittest.main()
