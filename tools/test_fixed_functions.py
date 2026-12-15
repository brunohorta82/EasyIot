#!/usr/bin/env python3
"""A build with nothing to add offers no «Adicionar» and no new function on a pin.

The firmware already says what an image can do: /config lists its "modules" and
whether the strip, the boiler and the Deye reader are there. From that the panel
decides (offeredDrivers(), fixedBuild(), addBlock() in index.js):

* the ESP8266-HAN image (modules: han) has no driver to offer, so the button in
  Funções, the link in Início's empty state and the "Usar este pino" action in
  Pinos are gone; on a free pin the only action is the HAN meter's own editor,
  to move its pins;
* a build that can add still hides the button once no GPIO is free for the
  drivers that need one.

The backend refuses the rest on its own: an image compiled without the actuators
and the sensor libraries answers 3 (unknown driver) to POST /features, which
costs no static RAM.
"""

from __future__ import annotations

from pathlib import Path
import json
import re
import shutil
import subprocess
import unittest

ROOT = Path(__file__).resolve().parent.parent
INDEX = (ROOT / "webpanel" / "js" / "index.js").read_text(encoding="utf-8")
WIZARD = (ROOT / "webpanel" / "js" / "wizard.js").read_text(encoding="utf-8")
PINS = (ROOT / "webpanel" / "js" / "pins.js").read_text(encoding="utf-8")
HTML = (ROOT / "webpanel" / "index.html").read_text(encoding="utf-8")
TEMPLATES = (ROOT / "src" / "Templates.cpp").read_text(encoding="utf-8")
INI = (ROOT / "platformio.ini").read_text(encoding="utf-8")


def block(source: str, start: str, end: str) -> str:
    return source[source.index(start):source.index(end, source.index(start))]


class PanelSources(unittest.TestCase):
    def test_one_list_of_offered_drivers(self) -> None:
        self.assertIn("function offeredDrivers()", INDEX)
        self.assertIn("function offered() { return offeredDrivers(); }", WIZARD)
        self.assertIn("hasModule(d.m)", block(INDEX, "function offeredDrivers()", "function addBlock()"))

    def test_the_add_button_follows_addBlock(self) -> None:
        self.assertIn('data-act="add"', HTML)
        self.assertIn('document.querySelector(\'[data-act="add"]\').hidden = !!noAdd;', INDEX)
        self.assertIn("const noAdd = addBlock();", INDEX)
        # Início: no empty accessories section where nothing can be added.
        self.assertIn('id="h-act"', HTML)
        self.assertIn('$("h-act").hidden = fixed; $("tiles-act").hidden = fixed;', INDEX)

    def test_pins_offer_a_new_function_only_where_one_can_be_added(self) -> None:
        action = block(PINS, "function freeAction(o)", "function detail(a)")
        self.assertEqual(PINS.count("data-puse"), 2)  # the action and its click handler
        self.assertLess(action.index("if (!fixedBuild())"), action.index("data-puse"))
        self.assertIn("HAN_MODBUS", action)
        self.assertIn("data-popen", action)

    def test_the_other_ways_in_are_flavor_screens_of_a_feature_the_build_carries(self) -> None:
        # «Criar» on the LED, boiler, irrigation and Deye screens: those screens
        # are only shown on a build that carries the flavor (flavorUi).
        for name in ("flavor-led.js", "flavor-heat.js", "flavor-irrigation.js", "flavor-deye.js"):
            self.assertIn("EIOT.wizard.open()", (ROOT / "webpanel" / "js" / name).read_text(encoding="utf-8"))


class BackendRefuses(unittest.TestCase):
    def test_an_image_without_a_module_cannot_create_its_features(self) -> None:
        create = block(TEMPLATES, "int prepareNewFeature(", "\nint ")
        self.assertIn("#ifdef WITH_ACTUATORS", create)
        self.assertIn("if (!Sensor::isSupportedOnCurrentTarget(sensorDriver))", create)
        self.assertIn("return 3;", create)
        # The HAN reader is not created by hand: only the template makes it.
        self.assertNotIn("HAN_MODBUS", create)

    def test_the_han_image_is_the_han_module_alone(self) -> None:
        env = block(INI, "[flavor_esp8266_han]", "[env:ESP8266-HAN_RELEASE]")
        self.assertEqual(re.findall(r"-D (WITH_\w+)", env), ["WITH_HAN"])
        self.assertIn("-D FEATURES_EXPLICIT", env)


NODE = shutil.which("node")
DRIVER_SLICE = (INDEX[INDEX.index("const DRIVERS = ["):INDEX.index("const driverInfo")] +
                INDEX[INDEX.index("function hasModule(m)"):INDEX.index("/* ---------------- helpers ---------------- */")])


def decide(config: dict) -> dict:
    script = (DRIVER_SLICE + "\nlet config = " + json.dumps(config) +
              ";\nconsole.log(JSON.stringify({fixed: fixedBuild(), block: addBlock(), "
              "n: offeredDrivers().reduce((a, g) => a + g.items.length, 0)}));")
    out = subprocess.run([NODE, "-e", script], check=True, capture_output=True, text=True).stdout
    return json.loads(out)


@unittest.skipUnless(NODE, "node is needed to run the panel's decision")
class Decision(unittest.TestCase):
    HAN = {"modules": ["han"], "ledSupport": False, "boilerSupport": False, "deyeSupport": False,
           "usablePins": [4, 5, 12, 13, 14], "inputOnlyPins": [], "features": [
               {"id": "han", "driver": "HAN_MODBUS", "inputs": [13, 15], "outputs": []}]}

    def test_the_han_image_has_nothing_to_add(self) -> None:
        got = decide(self.HAN)
        self.assertTrue(got["fixed"])
        self.assertEqual(got["n"], 0)
        self.assertTrue(got["block"])

    def test_an_image_with_actuators_can_add(self) -> None:
        got = decide({**self.HAN, "modules": ["han", "actuators", "sensors_basic"]})
        self.assertFalse(got["fixed"])
        self.assertEqual(got["block"], "")

    def test_an_older_firmware_without_modules_carries_them_all(self) -> None:
        config = {k: v for k, v in self.HAN.items() if k != "modules"}
        self.assertEqual(decide(config)["block"], "")

    def test_the_deye_reader_alone_is_still_something_to_add(self) -> None:
        got = decide({**self.HAN, "deyeSupport": True})
        self.assertFalse(got["fixed"])
        self.assertEqual(got["block"], "")  # pinless: no GPIO needed

    def test_no_free_pin_left_hides_the_button_when_every_driver_needs_one(self) -> None:
        config = {**self.HAN, "modules": ["actuators"], "usablePins": [4, 5, 13], "features": [
            {"id": "a", "driver": "LIGHT_PUSH", "inputs": [4], "outputs": [5]},
            {"id": "b", "driver": "LIGHT_LATCH", "inputs": [13], "outputs": []}]}
        got = decide(config)
        self.assertFalse(got["fixed"])
        self.assertIn("pinos livres", got["block"])
        self.assertEqual(decide({**config, "usablePins": [4, 5, 13, 14]})["block"], "")


if __name__ == "__main__":
    unittest.main()
