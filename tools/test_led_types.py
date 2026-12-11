#!/usr/bin/env python3
"""Strip types, colour orders and the white channel of the LED strip.

Builds and runs tools/test_led_types.cpp (type and order parsing, the defaults an
old /led.json loads with, WLED's auto-white modes), then pins the wiring around
it: the stored keys, the MQTT/Home Assistant contract, the panel's lists and the
library pins.
"""

from __future__ import annotations

from pathlib import Path
import configparser
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent
TEST_SOURCE = ROOT / "tools" / "test_led_types.cpp"


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _body(source: str, signature: str) -> str:
    start = source.index(signature)
    return source[start:source.index("\n    }\n", start)]


class LedTypesHostTest(unittest.TestCase):
    def test_types_orders_white(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_led_types"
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


class LedTypesWiringTest(unittest.TestCase):
    def setUp(self) -> None:
        self.cpp = _read("src", "LedStrip.cpp")
        self.header = _read("include", "LedStripTypes.h")
        self.js = _read("webpanel", "js", "index.js")

    def test_old_config_loads_as_before(self) -> None:
        load = _body(self.cpp, "    void load()")
        self.assertIn("ledtype::readHardware(doc)", load)
        self.assertNotIn('doc["ty"]', load)  # read only through readHardware
        for key, default in (("ty", "0"), ("co", "0"), ("wm", "0"), ("wh", "0")):
            self.assertIn('doc["%s"] | %s' % (key, default), self.header)
        save = _body(self.cpp, "    void save()")
        for key in ("co", "ty", "wm", "wh"):
            self.assertIn('doc["%s"]' % key, save)
        # The colour order keeps the meaning it has had since 9.225.
        self.assertIn("GRB = 0, RGB, BRG, RBG, GBR, BGR", self.header)

    def test_segment_array_unchanged(self) -> None:
        # Saved segments are positional; nothing was added for the white channel.
        save = _body(self.cpp, "    void save()")
        self.assertEqual(len(re.findall(r"(?<![A-Za-z_])a\.add\(", save)), 22)

    def test_mqtt_contract(self) -> None:
        publish = _body(self.cpp, "    void publishState()")
        self.assertIn('doc["color_mode"] = rgbw() ? "rgbw" : "rgb";', publish)
        # White only for RGBW strips, as an optional extra field.
        self.assertRegex(publish, r'if \(rgbw\(\)\)\s*\{\s*c\["w"\] = st\.white;\s*doc\["white"\] = st\.white;')
        for key in ('doc["state"]', 'doc["brightness"]', 'c["r"]', 'c["g"]', 'c["b"]', 'doc["effect"]'):
            self.assertIn(key, publish)
        self.assertIn('modes.add(rgbw() ? "rgbw" : "rgb");', self.cpp)
        self.assertIn('doc["color"]["w"]', self.cpp)

    def test_panel_lists_come_from_the_firmware(self) -> None:
        # The labels live in the strip's /ledstate, not in the panel's script, which every
        # board embeds: the ESP8266 has no strip and must not grow for it.
        state = self.cpp[self.cpp.index("void ledStripStateJson("):]
        self.assertIn('types.add(ledtype::kTypes[i].label);', state)
        self.assertIn('orders.add(ledtype::kOrderNames[i]);', state)
        self.assertIn('orders.add("GRB (normal)");', state)
        self.assertIn('wms.add(kWhiteLabels[i]);', state)
        self.assertEqual(len(re.findall(r'"[^"]+"', state[state.index("kWhiteLabels[ledtype::WHITE_MODE_COUNT] = {"):].split("};")[0])), 5)
        fill = self.js[self.js.index("function ledHw(s)"):]
        fill = fill[:fill.index("\n}\n")]
        for key in ("s.types", "s.whiteModes", "s.orders", "s.palettes"):
            self.assertIn(key, fill)
        self.assertIn("s.whiteMode % 3 > 0", fill)  # slider only for none (0) and dual (3)
        for name in ("LED_TYPES", "LED_WHITE_MODES", "LED_PALETTES", '"GRB (normal)"'):
            self.assertNotIn(name, self.js)
        for el in ("led-type", "led-wm", "led-w"):
            self.assertIn('id="%s"' % el, self.js)

    def test_library_pins(self) -> None:
        ini = _read("platformio.ini")
        self.assertNotIn("Adafruit NeoPixel", ini)
        self.assertEqual(ini.count("makuna/NeoPixelBus@2.8.4"), 2)
        self.assertIn(
            "NeoPixelBus=https://github.com/Makuna/NeoPixelBus.git#76afe832f74b0738a3fa1bba0caf389ade9e7693", ini)
        parser = configparser.ConfigParser(interpolation=None, strict=False)
        parser.read(ROOT / "platformio.ini")
        for section in parser.sections():
            if not section.startswith("env:ESP8266"):
                continue
            deps = parser[section].get("lib_deps", "")
            flags = parser[section].get("build_flags", "")
            self.assertNotIn("NeoPixelBus", deps, section)
            self.assertNotIn("LED_STRIP", flags, section)
        self.assertNotIn("LED_STRIP", parser["ESP8266"].get("build_flags", ""))

    def test_bus_methods(self) -> None:
        bus = _read("include", "LedBus.h")
        # Arduino 3 (C6): new RMT driver; Arduino 2 (ESP32, C3): RMT channel 0.
        self.assertIn("#if ESP_IDF_VERSION_MAJOR >= 5\n    typedef NeoEsp32RmtXWs2812xMethod M800;", bus)
        self.assertIn("typedef NeoEsp32RmtNWs2812xMethod M800;", bus)
        self.assertIn("NeoBusChannel_0", bus)
        self.assertNotIn("BitBang", bus)
        for t in ("WS2811_400K", "SK6812_RGB", "TM1914", "SK6812_RGBW", "WS2814_RGBW", "TM1814_RGBW", "UCS8904_RGBW"):
            self.assertIn("case ledtype::%s:" % t, bus)


if __name__ == "__main__":
    unittest.main()
