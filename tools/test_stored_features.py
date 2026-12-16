#!/usr/bin/env python3
"""A stored feature whose module is not in the build: kept, inert, flagged.

Two parts:

* tools/test_stored_features.cpp, built three times with the host compiler
  against the real support switches lifted out of include/Sensors.h and
  src/ConfigOnofre.cpp, under include/Features.h: as an ESP8266 image with
  every legacy module plus the HAN reader (-DWITH_HAN), as one without the
  reader (the reader is opt-in), and as the ESP8266-HAN image
  (FEATURES_EXPLICIT + WITH_HAN: no relays, no DHT). A build
  without a module loads, edits and saves a configuration that uses it; the
  build with every module then reads that saved file back and must run it
  again, unchanged.
* Source contracts for the firmware wiring the C++ test cannot run: load(),
  persist(), POST /config, GET /config, the cloud sync, Home Assistant and the
  web panel.
"""

from __future__ import annotations

from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

from test_config_updates import block_after
import firmware_source
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parent.parent
TEST_SOURCE = ROOT / "tools" / "test_stored_features.cpp"


def _read(*parts: str) -> str:
    return firmware_source.read(ROOT.joinpath(*parts))


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _balanced(source: str, start: int) -> int:
    """Index just past the brace block that opens at or after `start`."""
    depth = 0
    index = source.index("{", start)
    while index < len(source):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return index + 1
        index += 1
    raise AssertionError("unbalanced block")


def _block(source: str, signature: str) -> str:
    """The signature and its body; braces in strings and comments do not count."""
    return signature + "{" + block_after(source, re.escape(signature)) + "}"


def support_header() -> str:
    """The support switches as the firmware has them, under include/Features.h:
    enum SensorDriver and Sensor::isSupportedOnCurrentTarget() from Sensors.h,
    enum ActuatorDriver from Actuatores.h and supportedActuatorDriver() from
    ConfigOnofre.cpp."""
    sensors = _read("include", "Sensors.h")
    enum_start = sensors.index("enum SensorDriver")
    enum_end = sensors.index("};", enum_start) + 2
    start = sensors.index("static bool isSupportedOnCurrentTarget(")
    function = sensors[start:_balanced(sensors, start)]
    actuators = _read("include", "Actuatores.h")
    act_start = actuators.index("enum ActuatorDriver")
    act_end = actuators.index("};", act_start) + 2
    config = _read("src", "ConfigOnofre.cpp")
    sup_start = config.index("bool supportedActuatorDriver(")
    supported = config[sup_start:_balanced(config, sup_start)]
    return (
        "#pragma once\n"
        + '#include "Features.h"\n'
        + sensors[enum_start:enum_end]
        + "\nstruct Sensor\n{\n"
        + function
        + "\n};\n"
        + actuators[act_start:act_end]
        + "\nstatic "
        + supported
        + "\n"
    )


class StoredFeaturesHostTest(unittest.TestCase):
    def test_a_build_without_han_keeps_the_meter_and_a_build_with_it_runs_it(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            Path(tmp, "sensor_support.h").write_text(support_header(), encoding="utf-8")
            saved = Path(tmp) / "saved.json"
            binaries = {}
            for name, defines in (("with_han", ["-DESP8266", "-DWITH_HAN"]),
                                  ("without_han", ["-DESP8266"]),
                                  ("han_image", ["-DESP8266", "-DFEATURES_EXPLICIT", "-DWITH_HAN"])):
                binary = Path(tmp) / name
                base = [
                    compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                    *defines, "-I", tmp, "-I", str(ROOT / "include"),
                    str(TEST_SOURCE), "-o", str(binary),
                ]
                build = subprocess.run(
                    base[:1] + ["-fsanitize=address,undefined"] + base[1:],
                    capture_output=True, text=True,
                )
                if build.returncode != 0:
                    build = subprocess.run(base, capture_output=True, text=True)
                self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
                binaries[name] = binary

            run = subprocess.run([str(binaries["with_han"])], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("HAN built", run.stdout)

            run = subprocess.run([str(binaries["without_han"]), "--write-saved", str(saved)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("HAN not built", run.stdout)

            # Moving back: the same file on a build that has the reader.
            run = subprocess.run([str(binaries["with_han"]), "--read-back", str(saved)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

            # A backup taken on the build without HAN carries the kept meter...
            copy = Path(tmp) / "backup.json"
            run = subprocess.run([str(binaries["without_han"]), "--write-backup", str(copy)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn('"driver":80', copy.read_text(encoding="utf-8"))
            self.assertNotIn('"unsupported"', copy.read_text(encoding="utf-8"))
            # ...restored on a build with the reader, the meter runs...
            run = subprocess.run([str(binaries["with_han"]), "--restore", str(copy)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("restore: HAN runs", run.stdout)
            # ...and restored on one without it, it is kept again.
            run = subprocess.run([str(binaries["without_han"]), "--restore", str(copy)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("restore: HAN kept", run.stdout)

    def test_the_han_image_keeps_relays_and_sensors_and_the_esp8266_image_runs_them(self) -> None:
        """A board that used the HAN image as a relay board (177910/177911:
        lights, KNX and a DHT22) updates to the HAN-only image: its relays and
        DHT are kept, not run; moved to the ESP8266 image they run again."""
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            Path(tmp, "sensor_support.h").write_text(support_header(), encoding="utf-8")
            binaries = {}
            for name, defines in (("esp8266", ["-DESP8266"]),
                                  ("han_image", ["-DESP8266", "-DFEATURES_EXPLICIT", "-DWITH_HAN"])):
                # The generic image has no HAN reader. The first test's
                # "with_han" build is the one that still runs a stored meter.
                binary = Path(tmp) / name
                build = subprocess.run(
                    [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1", *defines,
                     "-I", tmp, "-I", str(ROOT / "include"), str(TEST_SOURCE), "-o", str(binary)],
                    capture_output=True, text=True)
                self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
                binaries[name] = binary

            # On the HAN image the meter runs; the light and the DHT are kept.
            saved = Path(tmp) / "saved.json"
            run = subprocess.run([str(binaries["han_image"]), "--write-saved", str(saved)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("HAN built, actuators not built", run.stdout)
            text = saved.read_text(encoding="utf-8")
            self.assertIn('"id":"123luz7"', text)
            self.assertIn('"id":"123dht122"', text)

            # Moved to the generic ESP8266 image: the light and the DHT run.
            # The meter stays stored; that image does not carry the reader.
            run = subprocess.run([str(binaries["esp8266"]), "--read-back", str(saved)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("moving back: meter kept, light and DHT run", run.stdout)

            # A backup taken on the HAN image restores on either.
            copy = Path(tmp) / "backup.json"
            run = subprocess.run([str(binaries["han_image"]), "--write-backup", str(copy)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            run = subprocess.run([str(binaries["han_image"]), "--restore", str(copy)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("restore: relay kept", run.stdout)
            run = subprocess.run([str(binaries["esp8266"]), "--restore", str(copy)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("restore: relay runs", run.stdout)


class StoredFeaturesFirmwareContracts(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.config = _read("src", "ConfigOnofre.cpp")
        cls.header = _read("include", "ConfigOnofre.h")
        cls.templates = _read("src", "Templates.cpp")
        cls.discovery = _read("src", "HomeAssistantMqttDiscovery.cpp")
        cls.cloud = _read("src", "CloudIO.cpp")
        cls.panel = panel_js()
        cls.css = _read("webpanel", "css", "styles.css")

    def test_one_test_decides_what_is_loaded_and_what_is_kept(self) -> None:
        runs = _block(self.config, "bool storedFeatureRuns(")
        self.assertIn("Sensor::isSupportedOnCurrentTarget(", runs)
        self.assertIn("supportedActuatorDriver(", runs)
        self.assertIn("validOutputPin(", runs)
        self.assertIn("validInputPin(", runs)
        # An unknown group is kept, not loaded.
        self.assertRegex(runs, r'strcmp\(group, "ACTUATOR"\) != 0\)\s*return false;')
        kept = _block(self.config, "bool forEachKeptFeature(")
        self.assertIn("storedFeatureRuns(cfg, feature) || each(raw, feature)", kept)
        self.assertIn("return complete && parsed;", kept)

    def test_load_leaves_the_feature_out_before_anything_starts(self) -> None:
        load = _block(self.config, "ConfigOnofre &ConfigOnofre::load()")
        gate = load.index("if (!storedFeatureRuns(*this, d.as<JsonObjectConst>()))")
        self.assertLess(gate, load.index("Actuator actuator;"))
        self.assertLess(gate, load.index("Sensor sensor;"))
        self.assertLess(gate, load.index("actuator.setup();"))
        branch = _block(load[gate:], "if (!storedFeatureRuns(")
        self.assertIn("keptFeatures = true;", branch)
        self.assertIn("continue;", branch)
        self.assertLess(load.index("keptFeatures = false;"), gate)

    def test_a_save_copies_the_kept_features_unless_removed(self) -> None:
        persist = _block(self.config, "bool ConfigOnofre::persist(")
        copy = persist.index("forEachKeptFeature(")
        self.assertLess(persist.index("for (auto &ss : sensors)"), copy)
        self.assertLess(copy, persist.index('writer.text("]}")'))
        self.assertIn("writer.text(raw.c_str())", persist)  # byte for byte
        self.assertIn("gone.equals(id)", persist)
        # Only a committed file changes what is kept.
        self.assertLess(persist.index("writer.commit()"), persist.index("keptFeatures = stillKept;"))
        self.assertIn("bool persist(const std::vector<String> *forget = nullptr);", self.header)

    def test_post_config_hands_its_removals_to_the_save(self) -> None:
        update = _block(self.config, "ConfigUpdateResult ConfigOnofre::update(")
        self.assertIn("forget.push_back(id);", update)
        self.assertIn("if (!persist(&forget))", update)
        self.assertNotIn("if (!persist())", update)

    def test_get_config_flags_them_and_the_cloud_never_sees_them(self) -> None:
        json = _block(self.config, "void ConfigOnofre::json(")
        listing = json[json.index("if (allFields && keptFeatures)"):]
        self.assertIn('entry["unsupported"] = true;', listing[:600])
        # The cloud sync is the payload without allFields.
        self.assertIn("config.json(root, false);", self.cloud)

    def test_home_assistant_and_mqtt_only_announce_the_live_graph(self) -> None:
        init = _block(self.discovery, "void initHomeAssistantDiscovery()")
        self.assertIn("config.actuatores", init)
        self.assertIn("config.sensors", init)
        self.assertNotIn("keptFeatures", init)
        self.assertNotIn("forEachKeptFeature", self.discovery)

    def test_the_flag_costs_no_static_ram(self) -> None:
        # In the padding after the restart reason, not a new word of its own.
        self.assertRegex(self.header, r"char restartReasonText\[48\]\{\};\n(\s*//[^\n]*\n)*\s*bool keptFeatures = false;")

    def test_a_template_replaces_the_kept_features_too(self) -> None:
        select = _block(self.templates, "bool templateSelect(")
        self.assertLess(select.index("config.sensors.clear();"), select.index("config.dropKeptFeatures();"))

    def test_a_backup_carries_them_as_stored(self) -> None:
        backup = _block(self.config, "bool ConfigOnofre::backup(")
        copy = backup.index("forEachKeptFeature(")
        self.assertLess(backup.index("for (const auto &sensor : sensors)"), copy)
        self.assertIn("if (keptFeatures)", backup)
        self.assertIn("features.add(serialized(raw))", backup)  # the stored text
        self.assertNotIn("unsupported", backup.replace('"unsupported" flag', ""))
        self.assertIn("return complete;", backup)
        self.assertIn("bool backup(JsonVariant &root);", self.header)
        # An incomplete copy is refused, never handed out.
        web = _read("src", "WebServer.cpp")
        handler = web[web.index('server.on("/backup"'):]
        handler = handler[:handler.index("/*STAGE FULL RECOVERY*/")]
        self.assertIn("const bool complete = config.backup(root);", handler)
        self.assertIn("if (!complete || document.overflowed())", handler)

    def test_a_restore_writes_them_back_by_the_same_test_load_applies(self) -> None:
        restore = _block(self.config, "ConfigUpdateResult ConfigOnofre::stageRestore(")
        gate = restore.index("if (!storedFeatureRuns(*this, feature))")
        # Ids are checked first, for every feature: a kept one can be removed.
        self.assertLess(restore.index('boundedString(feature, "id"'), gate)
        self.assertLess(restore.index("keptId.equals(id)"), gate)
        self.assertLess(restore.index("(knownGroup && !driverValue.is<unsigned int>())"), gate)
        # Before any check of pins or drivers, and nothing claimed for it.
        for later in ("readPinArrayStrict(", "Sensor::isSupportedOnCurrentTarget(",
                      "supportedActuatorDriver(", "plans.push_back(plan);"):
            self.assertLess(gate, restore.index(later), later)
        branch = _block(restore[gate:], "if (!storedFeatureRuns(")
        # Written to the transaction as it was backed up (streamed, 9.251).
        self.assertIn("writer.value(feature)", branch)
        self.assertIn("keptIds.push_back(id);", branch)
        self.assertIn("continue;", branch)
        self.assertNotIn("plans.push_back", branch)
        # The chip family is still checked first.
        self.assertLess(restore.index("currentMcuName()"), gate)
        # And the panel still compares the variant only when it knows it.
        panel_restore = _block(self.panel, "async function restoreConfig(")
        self.assertIn('if (variant && String(snapshot.target.mcu || "") !== variant)', panel_restore)

    def test_the_panel_greys_them_out_and_can_remove_them(self) -> None:
        self.assertIn("Não disponível nesta versão do firmware.", self.panel)
        adopt = _block(self.panel, "function adopt(")
        self.assertIn("f.unsupported === true", adopt)
        # Every configuration read from the device goes through adopt().
        for assignment in re.findall(r"\bconfig = ([^;]+);", self.panel):
            if assignment.strip() in ("{}",):
                continue
            self.assertIn("adopt(", assignment, assignment)
        self.assertIn('"unsupportedFeatures"]', self.panel)  # never posted back
        self.assertIn("config.unsupportedFeatures = (config.unsupportedFeatures || []).filter(", self.panel)
        self.assertIn(".feature-card.unsupported", self.css)


if __name__ == "__main__":
    unittest.main()
