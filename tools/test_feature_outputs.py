#!/usr/bin/env python3
"""Builds and runs the panel-made actuator outputs host test
(tools/test_feature_outputs.cpp), and checks at the source level that the
outputs travel from the «Nova função» form and the function cards to the
firmware the way they have to.

The checks themselves (include/FeatureOutputs.h) are pure and run in the C++
test. What cannot run on a host is the wiring: POST /features passing the
outputs on and restarting for a relay, prepareNewActuator() building a relay
actuator as the templates do while a virtual one stays as it was, and a
/config save switching the control type with the outputs.
"""

from __future__ import annotations

from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest
import firmware_source
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parent.parent
TEST_SOURCE = ROOT / "tools" / "test_feature_outputs.cpp"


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


class FeatureOutputsHostTest(unittest.TestCase):
    def test_checks(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_feature_outputs"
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


class FeatureOutputsWiringTest(unittest.TestCase):
    def setUp(self) -> None:
        self.templates = _read("src", "Templates.cpp")
        self.web = _read("src", "WebServer.cpp")
        self.config = _read("src", "ConfigOnofre.cpp")
        self.panel = panel_js()
        self.html = _read("webpanel", "index.html")

    def test_the_target_none_is_passed_in(self) -> None:
        # noGPIO differs by chip (99 / 999), so the header takes it, never a copy.
        create = _block(self.templates, "int prepareNewActuator(")
        self.assertIn("featureoutputs::checkNew(\n        DefaultPins::noGPIO,", create)
        self.assertNotRegex(_read("include", "FeatureOutputs.h"), r"\b99u?\b")

    def test_post_features_passes_the_outputs_on(self) -> None:
        handler = _block(self.web, 'AsyncCallbackJsonWebHandler("/features"', "request->send(response); }));")
        self.assertRegex(handler, r'prepareNewFeature\([^;]*\["output1"\][^;]*\["output2"\]')
        # A relay actuator starts through a restart, as a template's does; a
        # virtual one is set up live, as before.
        relay = handler[handler.index("else if (relayCreated)"):]
        relay = relay[:relay.index("else\n")]
        self.assertIn('root["restartRequired"] = true;', relay)
        self.assertIn("request->onDisconnect(", relay)
        self.assertIn("config.requestRestart(", relay)
        self.assertIn("config.endFeatureAccess();", relay)
        self.assertIn("config.reloadFeatures().json(root, true);", handler)

    def test_a_virtual_actuator_is_built_as_before(self) -> None:
        create = _block(self.templates, "int prepareNewActuator(")
        self.assertIn("featureoutputs::checkNew(", create)
        virtual = create[create.index("if (output1 == DefaultPins::noGPIO)"):]
        virtual = virtual[:virtual.index("return 0;")]
        for line in ("actuator.typeControl = ActuatorControlType::VIRTUAL;",
                     "actuator.outputs.clear();",
                     "input1, sizeof(actuator.uniqueId));",
                     "actuator.setup();",
                     "config.actuatores.push_back(actuator);"):
            self.assertIn(line, virtual)
        # The inputs are validated before any output, exactly as they were.
        self.assertLess(create.index("config.validInputPin(input1)"),
                        create.index("featureoutputs::checkNew("))

    def test_a_relay_actuator_is_built_as_the_templates_build_it(self) -> None:
        create = _block(self.templates, "int prepareNewActuator(")
        relay = create[create.rindex("ActuatorControlType::GPIO_OUTPUT"):]
        self.assertIn("actuator.outputs.push_back(output1);", relay)
        self.assertIn("if (actuator.isCover())", relay)
        self.assertIn("actuator.outputs.push_back(output2);", relay)
        self.assertIn("output1, sizeof(actuator.uniqueId));", relay)
        self.assertNotIn("setup()", relay)
        # prepareCover() takes (down, up): the order the form sends them in.
        self.assertIn("void prepareCover(String name, unsigned int outputDown, unsigned int outputUp,",
                      self.templates)
        self.assertIn("Shutters(unsigned int downPin, unsigned int upPin", _read("include", "Shutters.h"))

    def test_a_save_may_add_or_drop_the_outputs(self) -> None:
        preflight = _block(self.config, "ConfigUpdateResult preparePinUpdate(")
        self.assertIn("featureoutputs::countChangeAllowed(plan->oldOutputs.size(), pins.size(),", preflight)
        topology = _block(self.config, "ConfigUpdateResult validateActuatorTopology(")
        self.assertIn("nextControlType(actuator, plan) == ActuatorControlType::GPIO_OUTPUT", topology)
        update = _block(self.config, "ConfigUpdateResult ConfigOnofre::update(")
        apply = update[update.index("if (plan->outputsProvided)\n          {"):]
        apply = apply[:apply.index("if (restartRequiredForActuator)")]
        self.assertIn("actuator.typeControl = nextControl;", apply)
        self.assertIn("actuator.outputs = plan->outputs;", apply)
        self.assertIn('removeFromHomeAssistant("light", id);', apply)
        # Unchanged outputs leave the control type alone.
        control = _block(self.config, "ActuatorControlType nextControlType(")
        self.assertIn("if (plan.outputs == plan.oldOutputs)", control)
        self.assertIn("return actuator.typeControl;", control)
        # A changed output map always takes the restart that sets relays up.
        self.assertIn("plan->restartRequired = plan->oldOutputs != plan->outputs ||", preflight)

    def test_the_form_offers_relay_outputs_for_every_actuator(self) -> None:
        drivers = self.panel[self.panel.index("const DRIVERS = ["):self.panel.index("const DEYE_DRIVER")]
        actuators = re.findall(r'\{[^{}]*m: "actuators"[^{}]*\}', drivers)
        self.assertGreaterEqual(len(actuators), 8)
        self.assertIn('m: "valves", t: "GARDEN_VALVE"', drivers)
        for entry in actuators:
            expected = "o: 2" if "COVER" in entry else "o: 1"
            self.assertIn(expected, entry, entry)
        # The «Adicionar função» assistant (wizard.js) asks for each relay output
        # after the inputs; «Nenhum» keeps the function virtual.
        self.assertIn('r.push({ kind: "out", k: k, label: outputLabel(d.o, k)', self.panel)
        self.assertIn("Opcional · sem relé a função fica virtual", self.panel)
        self.assertIn("Nenhuma (virtual)", self.panel)
        self.assertIn('"ENTRADA (botão)"', self.panel)
        add = _block(self.panel, "async function create()", "\n  }\n")
        self.assertIn("body.output1 = outs[0];", add)
        self.assertIn("body.output2 = outs[1];", add)
        # Only pins this board can drive are offered as outputs.
        self.assertIn("config.outInPins || config.usablePins", self.panel)

    def test_a_card_shows_its_outputs_even_when_it_has_none(self) -> None:
        editor = _block(self.panel, "function pinEditor(f, i)")
        self.assertIn("isActuator(f) ? outputBlock(f, i, owner)", editor)
        self.assertIn("!isActuator(f)", editor)
        save = _block(self.panel, "async function save()")
        self.assertIn("f.outputs = f.outputs.filter((p) => p != null);", save)


if __name__ == "__main__":
    unittest.main()
