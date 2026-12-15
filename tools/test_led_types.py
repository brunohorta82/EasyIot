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
from panel_sources import panel_js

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
        self.js = panel_js()

    def test_old_config_loads_as_before(self) -> None:
        load = _body(self.cpp, "    void load()")
        self.assertIn("ledtype::readHardware(doc)", load)
        self.assertNotIn('doc["ty"]', load)  # read only through readHardware
        for key, default in (("ty", "0"), ("co", "0"), ("wm", "0"), ("wh", "0"), ("fq", "-1")):
            self.assertIn('doc["%s"] | %s' % (key, default), self.header)
        # Clocked/PWM fields (parts 3 and 4): all optional, read with a default.
        self.assertIn('doc["p2"][i] | -1', self.header)
        self.assertIn('doc["ct"] | (int)kCctDefaultK', self.header)
        save = _body(self.cpp, "    void save()")
        for key in ("co", "ty", "wm", "wh", "p2", "fq", "ct"):
            self.assertIn('doc["%s"]' % key, save)
        # The colour order keeps the meaning it has had since 9.225.
        self.assertIn("GRB = 0, RGB, BRG, RBG, GBR, BGR", self.header)

    def test_segment_array_unchanged(self) -> None:
        # Saved segments are positional; nothing was added for the white channel.
        save = _body(self.cpp, "    void save()")
        self.assertEqual(len(re.findall(r"(?<![A-Za-z_])a\.add\(", save)), 22)

    def test_mqtt_contract(self) -> None:
        publish = _body(self.cpp, "    void publishState()")
        # The colour mode follows the type: rgb and rgbw as before; brightness, color_temp
        # and rgbww for the PWM strips (ledtype::colorMode, tested on the host).
        self.assertIn('doc["color_mode"] = ledtype::colorMode(st.type);', publish)
        # White only for RGBW strips, as an optional extra field.
        self.assertRegex(publish, r'else if \(rgbw\(\)\)\s*\{\s*c\["w"\] = st\.white;\s*doc\["white"\] = st\.white;')
        # RGBWW: Home Assistant's c/w pair; CCT types: color_temp (Kelvin), optional.
        self.assertIn('c["c"] =', publish)
        self.assertIn('if (ledtype::hasCct(st.type)) doc["color_temp"] = st.cct;', publish)
        for key in ('doc["state"]', 'doc["brightness"]', 'c["r"]', 'c["g"]', 'c["b"]', 'doc["effect"]'):
            self.assertIn(key, publish)
        self.assertIn('modes.add(ledtype::colorMode(st.type));', self.cpp)
        self.assertIn('o["color_temp_kelvin"] = true;', self.cpp)
        self.assertIn('doc["color"]["w"]', self.cpp)
        self.assertIn('doc["color"]["c"]', self.cpp)
        # A one-wire RGB strip publishes exactly what it did: no white, no color_temp.
        self.assertIn('default: return isRgbw(t) ? "rgbw" : "rgb";', self.header)

    def test_discovery_resent_on_mode_change(self) -> None:
        hw = _body(self.cpp, "    bool applyHardware(")
        self.assertIn("const char *oldMode = ledtype::colorMode(st.type);", hw)
        self.assertIn("if (strcmp(oldMode, ledtype::colorMode(st.type)) != 0) needsDiscovery = true;", hw)
        # Pins are validated before anything changes.
        self.assertLess(hw.index("validatePins"), hw.index("st.type = (uint8_t)ty;"))
        self.assertIn("if (err != ledtype::PIN_OK) return false;", hw)
        # A colour order sent along with a refused type is not applied either.
        apply = _body(self.cpp, "    void applyCommand(const char *payload)")
        self.assertLess(apply.index("applyHardware("), apply.index('if (!doc["colorOrder"].isNull() && hwOk)'))

    def test_new_command_fields_are_optional(self) -> None:
        apply = _body(self.cpp, "    void applyCommand(const char *payload)")
        for key in ('doc["pins"]', 'doc["busSpeed"]', 'doc["cct"]', 'doc["color_temp"]'):
            self.assertIn(key, apply)
        state = self.cpp[self.cpp.index("void ledStripStateJson("):]
        for key in ('root["pins"]', 'root["busSpeed"]', 'root["cct"]', 'root["hwError"]', 'root["typeInfo"]', 'root["colorMode"]'):
            self.assertIn(key, state)

    def test_pwm_is_one_pixel(self) -> None:
        self.assertIn("uint16_t outCount() { return pwm() ? 1 : st.count; }", self.cpp)
        self.assertIn("engines[i].resize(pwm() ? 1 : g.stop - g.start + 1);", self.cpp)
        # The LED count stays saved, so going back to a digital strip keeps it.
        save = _body(self.cpp, "    void save()")
        self.assertIn('doc["n"] = st.count;', save)

    def test_sp803e_pwm_pins(self) -> None:
        parser = configparser.ConfigParser(interpolation=None, strict=False)
        parser.read(ROOT / "platformio.ini")
        self.assertIn("-D LED_STRIP_PWM_PINS=25,26,27", parser["env:ESP32_SP803E_RELEASE"]["build_flags"])
        self.assertIn('JsonArray pd = root["pwmPins"]', self.cpp)

    @unittest.skip("HANDOFF 5b: o ecrã deste sabor volta no PR dos sabores do painel v2")

    def test_panel_type_selector(self) -> None:
        fn = self.js[self.js.index("function ledHwPins(s, ty)"):]
        fn = fn[:fn.index("\n}\n")]
        # Clock pin for clocked types, one select per PWM channel, a speed for both.
        self.assertIn('"RELÓGIO"', fn)
        self.assertIn('"BRANCO QUENTE", "BRANCO FRIO"', fn)
        self.assertIn("s.pwmPins", fn)
        self.assertIn('"led-pin" + i', fn)
        self.assertIn('"FREQUÊNCIA PWM"', fn)
        self.assertIn('data-led-hw', fn)
        self.assertIn('id="led-ct"', self.js)
        self.assertIn('min="2700" max="6500"', self.js)
        self.assertIn("kCctWarmK = 2700", self.header)
        self.assertIn("kCctCoolK = 6500", self.header)
        # The built-in palette gradients come from the firmware, not the panel's script.
        self.assertIn("const LED_PALETTE_GRADIENTS = [];", self.js)
        self.assertNotIn('"#ff0000 0%, #ffff00 16%', self.js)
        self.assertIn('"/ledstate" + (LED_PALETTE_GRADIENTS.length ? "" : "?pal=1")', self.js)
        self.assertIn('request->hasParam("pal")', _read("src", "WebServer.cpp"))

    @unittest.skip("HANDOFF 5b: o ecrã deste sabor volta no PR dos sabores do painel v2")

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
        # ESP32_8M, ESP32_C3 and the SP803E, whose library list leaves the sensor libraries out.
        self.assertEqual(ini.count("makuna/NeoPixelBus@2.8.4"), 3)
        parser = configparser.ConfigParser(interpolation=None, strict=False)
        parser.read(ROOT / "platformio.ini")
        for section in parser.sections():
            # The ESP8266 has no memory for the strip; the irrigation C6 has no strip
            # and needs its OTA headroom.
            if not (section.startswith("env:ESP8266") or section.startswith("env:ESP32C6_IRRIGATION")):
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
        for t in ("WS2811_400K", "SK6812_RGB", "TM1914", "SK6812_RGBW", "WS2814_RGBW", "TM1814_RGBW", "UCS8904_RGBW",
                  "WS2801", "LPD8806", "LPD6803", "P9813", "APA102"):
            self.assertIn("case ledtype::%s:" % t, bus)
        # Clocked strips on the SPI peripheral at a selectable clock; PWM on LEDC, both cores.
        for m in ("DotStarSpiHzMethod", "Ws2801SpiHzMethod", "Lpd8806SpiHzMethod", "Lpd6803SpiHzMethod", "P9813SpiHzMethod"):
            self.assertIn(m, bus)
        self.assertIn("NeoSpiSettings(hz)", bus)
        for f in ("ledcAttach(pin[i], hz, bits)", "ledcSetup(i, hz, bits)", "ledcAttachPin(pin[i], i)"):
            self.assertIn(f, bus)


if __name__ == "__main__":
    unittest.main()
