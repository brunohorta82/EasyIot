#!/usr/bin/env python3
"""include/Features.h decides the modules of an image; the ESP8266-HAN image
carries the base and the HAN reader only.

* Features.h, built with the host compiler: the legacy NO_<MODULE> flags still
  give every other env exactly the modules it had, and FEATURES_EXPLICIT gives
  an env only the modules it names.
* Source contracts: every file that asks about a module includes Features.h
  first and asks it, never the build flags; an image without actuators cannot
  add one; /config, the panel and the symbol check name the same modules.
* platformio.ini: the ESP8266-HAN envs are FEATURES_EXPLICIT with WITH_HAN only,
  and link none of the other modules' libraries.
* tools/check_flavor_symbols.py, which every build of a flavor env runs on its
  ELF (tools/post_extra_script.py): no KNX, PZEM, irrigation scheduler, relay,
  button, OLED or sensor-library symbol may be linked into the HAN image. Its
  rules are tested here on symbol lists, and on a locally built ELF when there
  is one.
"""

from __future__ import annotations

from pathlib import Path
import configparser
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import check_flavor_symbols  # noqa: E402

MODULES = ["ACTUATORS", "KNX", "HAN", "IRRIGATION", "OLED", "PZEM", "SENSORS_BASIC", "SENSORS_I2C",
           "PRESENCE_LD", "LD2410", "TMF882X", "WATER_METER", "TOFSENSE"]
LEGACY_FLAGS = {"OLED": "NO_OLED_DISPLAY"}
GENERATED = {"IndexHtml.h", "IndexJs.h", "StylesMinCss.h", "Features.h"}


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _sources() -> list[Path]:
    files = sorted((ROOT / "src").rglob("*.c*")) + sorted((ROOT / "include").rglob("*.h*"))
    return [f for f in files if f.name not in GENERATED]


def _ini() -> configparser.ConfigParser:
    parser = configparser.ConfigParser(interpolation=None, strict=False, inline_comment_prefixes=(";",))
    parser.read(ROOT / "platformio.ini", encoding="utf-8")
    return parser


def _lines(value: str) -> list[str]:
    return [line.strip() for line in value.splitlines() if line.strip() and not line.strip().startswith(";")]


class FeaturesHeaderOnTheHost(unittest.TestCase):
    """What Features.h defines, for each way an env can choose its modules."""

    def probe(self, *defines: str) -> subprocess.CompletedProcess:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        program = '#include "Features.h"\n#include <cstdio>\nint main() {\n'
        for module in MODULES:
            program += f'#ifdef WITH_{module}\n  std::puts("{module}");\n#endif\n'
        program += "  return 0;\n}\n"
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "probe.cpp"
            source.write_text(program, encoding="utf-8")
            binary = Path(tmp) / "probe"
            build = subprocess.run([compiler, "-std=c++11", *defines, "-I", str(ROOT / "include"),
                                    str(source), "-o", str(binary)], capture_output=True, text=True)
            if build.returncode != 0:
                return build
            return subprocess.run([str(binary)], capture_output=True, text=True)

    def test_legacy_envs_keep_every_module(self) -> None:
        run = self.probe()
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(run.stdout.split(), MODULES)

    def test_a_legacy_no_flag_still_leaves_its_module_out(self) -> None:
        for module in MODULES:
            flag = LEGACY_FLAGS.get(module, "NO_" + module)
            extra = ["-DNO_IRRIGATION"] if module == "ACTUATORS" else []
            run = self.probe("-D" + flag, *extra)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertNotIn(module, run.stdout.split(), flag)
            self.assertEqual(len(run.stdout.split()), len(MODULES) - 1 - len(extra), flag)

    def test_the_han_flavor_has_the_han_reader_only(self) -> None:
        run = self.probe("-DFEATURES_EXPLICIT", "-DWITH_HAN", "-DHAN_MODE")
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(run.stdout.split(), ["HAN"])

    def test_an_explicit_env_cannot_use_the_legacy_flags(self) -> None:
        run = self.probe("-DFEATURES_EXPLICIT", "-DWITH_HAN", "-DNO_KNX")
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("FEATURES_EXPLICIT", run.stderr)

    def test_a_first_boot_template_needs_its_module(self) -> None:
        run = self.probe("-DFEATURES_EXPLICIT", "-DHAN_MODE")
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("HAN_MODE needs the HAN reader", run.stderr)
        run = self.probe("-DNO_HAN", "-DHAN_MODE")
        self.assertNotEqual(run.returncode, 0)
        run = self.probe("-DFEATURES_EXPLICIT", "-DWITH_IRRIGATION")
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("needs WITH_ACTUATORS", run.stderr)


class FeatureSourceContracts(unittest.TestCase):
    def test_every_file_asking_about_a_module_includes_features_first(self) -> None:
        for path in _sources():
            text = path.read_text(encoding="utf-8")
            use = re.search(r"\bWITH_[A-Z0-9_]+\b", text)
            if not use:
                continue
            include = text.find('#include "Features.h"')
            self.assertGreaterEqual(include, 0, f"{path.name} uses {use.group(0)} without Features.h")
            self.assertLess(include, use.start(), f"{path.name} uses {use.group(0)} before Features.h")
            # First, so no header included before it can ask about a module.
            first = re.search(r"^\s*#\s*include\b.*$", text, re.M)
            self.assertEqual(first.group(0).strip(), '#include "Features.h"', path.name)

    def test_nothing_but_features_h_reads_the_module_flags(self) -> None:
        legacy = re.compile(r"^\s*#\s*(?:if|ifdef|ifndef|elif)\b[^\n]*\bNO_(?:ACTUATORS|KNX|HAN|IRRIGATION|"
                            r"OLED_DISPLAY|PZEM|SENSORS_BASIC|SENSORS_I2C|PRESENCE_LD|LD2410|TMF882X|"
                            r"WATER_METER|TOFSENSE)\b", re.M)
        for path in _sources():
            text = path.read_text(encoding="utf-8")
            self.assertIsNone(legacy.search(text), f"{path.name} tests a NO_ flag; ask Features.h (WITH_)")

    def test_an_image_without_actuators_cannot_add_one(self) -> None:
        header = _read("include", "ConfigOnofre.h")
        self.assertRegex(header, r"#ifdef WITH_ACTUATORS\s*\n\s*std::vector<Actuator> actuatores;\s*\n#else"
                                 r"(?:\s*//[^\n]*)*\s*NoActuators actuatores;")
        empty = header[header.index("struct NoActuators"):]
        empty = empty[:empty.index("};")]
        self.assertNotIn("push_back", empty)
        self.assertNotIn("emplace", empty)
        self.assertIn("Actuator *begin() const { return nullptr; }", empty)
        self.assertIn("Actuator *end() const { return nullptr; }", empty)

        config = _read("src", "ConfigOnofre.cpp")
        supported = config[config.index("bool supportedActuatorDriver("):]
        supported = supported[:supported.index("\n}\n")]
        self.assertRegex(supported, r"#ifndef WITH_ACTUATORS[^#]*return false;\s*#else")

        templates = _read("src", "Templates.cpp")
        select = templates[templates.index("bool templateSelect("):]
        self.assertRegex(select, r"#ifdef WITH_ACTUATORS\s*\n\s*case Template::DUAL_LIGHT:")
        self.assertRegex(select, r"#ifdef WITH_ACTUATORS\s*\n\s*case GARDEN:")
        prepare = templates[templates.index("int prepareNewFeature("):]
        self.assertRegex(prepare, r"#ifdef WITH_ACTUATORS\s*\n\s*if \(isSupportedActuatorDriverCode\(driverCode\)\)")

    def test_the_sensor_support_switch_follows_the_modules(self) -> None:
        sensors = _read("include", "Sensors.h")
        start = sensors.index("static bool isSupportedOnCurrentTarget(")
        switch = sensors[start:sensors.index("case INVALID_SENSOR:", start)]
        for module, drivers in (("SENSORS_BASIC", ["DHT_11", "DHT_21", "DHT_22", "PIR", "RAIN", "DOOR",
                                                   "WINDOW", "DS18B20", "HCSR04"]),
                                ("PZEM", ["PZEM_004T_V03", "PZEM_004T_V01"]),
                                ("HAN", ["HAN"]),
                                ("SENSORS_I2C", ["LTR303X", "SHT4X"]),
                                ("PRESENCE_LD", ["LD2420", "LD2412"]),
                                ("LD2410", ["LD2410"]),
                                ("TMF882X", ["TMF882X"]),
                                ("WATER_METER", ["LDC1612"]),
                                ("TOFSENSE", ["TOFSENSE"])):
            for driver in drivers:
                case = switch.index(f"case {driver}:")
                opened = switch[:case].rfind("#ifdef ")
                guard = switch[opened:switch.index("\n", opened)]
                self.assertEqual(guard, f"#ifdef WITH_{module}", driver)
                self.assertNotIn("#endif", switch[opened:case], driver)

    def test_config_the_panel_and_the_symbol_check_name_the_same_modules(self) -> None:
        config = _read("src", "ConfigOnofre.cpp")
        listed = re.findall(r"#ifdef WITH_([A-Z0-9_]+)\s*\n\s*modules\.add\(F\(\"([a-z0-9_]+)\"\)\);", config)
        self.assertEqual([module for module, _ in listed], MODULES)
        tokens = {module: token for module, token in listed}
        for module, token in tokens.items():
            self.assertEqual(token, module.lower(), module)
        self.assertIn('JsonArray modules = root[F("modules")].to<JsonArray>();', config)
        # Everything the panel or the symbol check names is a module /config lists.
        panel = _read("webpanel", "js", "index.js")
        for token in set(re.findall(r'\bm: "([a-z0-9_]+)"', panel)):
            self.assertIn(token, tokens.values(), token)
        self.assertIn('"modules", "firmware"', panel)  # never posted back
        for token in check_flavor_symbols.MODULE_SYMBOLS:
            self.assertIn(token, tokens.values(), token)
        self.assertEqual(set(check_flavor_symbols.MODULE_SYMBOLS) | {"han"}, set(tokens.values()))

    def test_the_panel_offers_only_what_the_image_carries(self) -> None:
        panel = _read("webpanel", "js", "index.js")
        has = panel[panel.index("function hasModule(m)"):]
        has = has[:has.index("\n}\n")]
        # An older firmware lists no modules and carries them all.
        self.assertIn("return !mods || mods.indexOf(m) >= 0;", has)
        fill = panel[panel.index("function fillNewFeatureForm()"):]
        fill = fill[:fill.index("\n}\n")]
        self.assertIn("hasModule(d.m)", fill)
        self.assertIn('$("nf-card").classList.toggle("hide", !canAdd);', fill)
        self.assertIn("hasModule(t.m)", panel)
        html = _read("webpanel", "index.html")
        self.assertIn('id="nf-sec"', html)
        self.assertIn('id="nf-card"', html)
        # Every relay, light, cover, gate and valve driver needs the actuators.
        drivers = panel[panel.index("const DRIVERS = ["):panel.index("const DEYE_DRIVER")]
        for v in (1, 2, 3, 4, 5, 7, 8, 9, 10):
            self.assertRegex(drivers, r"\{ v: %d, m: \"actuators\"," % v)


class HanFlavorEnvs(unittest.TestCase):
    MODULE_LIBS = re.compile(r"(?i)PZEM|DHT|Dallas|KNX|SSD1306|LTR303|NewPing|OPENTERM|Unified Sensor|"
                             r"NeoPixel|TMF882|ld2410")

    def test_both_han_envs_are_the_han_flavor(self) -> None:
        ini = _ini()
        flavor = _lines(ini["flavor_esp8266_han"]["build_flags"])
        self.assertEqual(flavor, ["-D FEATURES_EXPLICIT", "-D WITH_HAN"])
        for env in ("env:ESP8266-HAN_RELEASE", "env:ESP8266-HAN_DEBUG"):
            self.assertIn("${flavor_esp8266_han.build_flags}", ini[env]["build_flags"], env)
            self.assertEqual(ini[env]["lib_deps"].strip(), "${flavor_esp8266_han.lib_deps}", env)
            # HAN_MODE (first-boot template) still comes from [ESP8266].
            self.assertIn("${ESP8266.build_flags}", ini[env]["build_flags"], env)
            self.assertNotIn("HAN_MODE", ini[env].get("build_unflags", ""), env)

    def test_the_han_flavor_links_no_module_library(self) -> None:
        ini = _ini()
        libs = _lines(ini["flavor_esp8266_han"]["lib_deps"])
        self.assertTrue(libs)
        for lib in libs:
            self.assertIsNone(self.MODULE_LIBS.search(lib), lib)
        # The same pins as every other env.
        shared = _lines(ini["extra"]["lib_deps"]) + _lines(ini["ESP8266"]["lib_deps"])
        for lib in libs:
            self.assertIn(lib, shared, lib)

    def test_the_other_envs_choose_their_modules_as_before(self) -> None:
        ini = _ini()
        for section in ini.sections():
            if section in ("flavor_esp8266_han", "env:ESP8266-HAN_RELEASE", "env:ESP8266-HAN_DEBUG"):
                continue
            for key in ("build_flags", "build_unflags"):
                self.assertNotIn("FEATURES_EXPLICIT", ini[section].get(key, ""), section)
                self.assertNotIn("WITH_", ini[section].get(key, ""), section)

    def test_every_build_of_a_flavor_env_checks_its_symbols(self) -> None:
        post = _read("tools", "post_extra_script.py")
        export = post[post.index("def export_firmware_candidate("):]
        self.assertIn("if check_flavor_symbols(env) != 0:", export)
        self.assertLess(export.index("check_flavor_symbols(env)"), export.index("export_firmware.py"))
        self.assertEqual(check_flavor_symbols.FLAVORS["ESP8266-HAN_RELEASE"]["modules"], {"han"})
        self.assertIs(check_flavor_symbols.FLAVORS["ESP8266-HAN_DEBUG"],
                      check_flavor_symbols.FLAVORS["ESP8266-HAN_RELEASE"])


class FlavorSymbolCheck(unittest.TestCase):
    HAN_IMAGE = [
        "ModbusMaster::ModbusMasterTransaction(unsigned char)",
        "hanpace::poll(hanpace::Pacer&, unsigned long)",
        "Sensor::loop()",
        "SensirionI2cSht4x::measureLowestPrecision(float&, float&)",
        "Irrigation::statusJson(ArduinoJson::V743PF22::JsonVariant&)",  # the empty stub
        "ConfigOnofre::loopActuators()",  # loops over an empty list
    ]

    def test_the_han_image_passes(self) -> None:
        self.assertEqual(check_flavor_symbols.check("ESP8266-HAN_RELEASE", self.HAN_IMAGE), [])

    def test_a_module_left_in_fails(self) -> None:
        for leak, module in (("ESPKNXIP::__loop_knx()", "knx"),
                             ("PZEM004Tv30::voltage()", "pzem"),
                             ("(anonymous namespace)::pzemV03", "pzem"),
                             ("Irrigation::startPendingZones()", "irrigation"),
                             ("IrrigationProgram::IrrigationProgram(IrrigationProgram const&)", "irrigation"),
                             ("Actuator::changeState(StateOrigin, int)", "actuators"),
                             ("Shutters::loop()", "actuators"),
                             ("Button2::loop()", "actuators"),
                             ("DHT::read(bool)", "sensors_basic"),
                             ("DallasTemperature::begin()", "sensors_basic"),
                             ("Adafruit_SSD1306::display()", "oled")):
            problems = check_flavor_symbols.check("ESP8266-HAN_RELEASE", self.HAN_IMAGE + [leak])
            self.assertEqual(len(problems), 1, leak)
            self.assertIn(f"module '{module}'", problems[0], leak)

    def test_an_empty_symbol_table_fails(self) -> None:
        self.assertTrue(check_flavor_symbols.check("ESP8266-HAN_RELEASE", []))

    def test_other_envs_are_not_checked(self) -> None:
        self.assertEqual(check_flavor_symbols.check("ESP8266_RELEASE", ["ESPKNXIP::__loop_knx()"]), [])

    def test_a_locally_built_han_image(self) -> None:
        build = ROOT / ".pio" / "build" / "ESP8266-HAN_RELEASE"
        elves = sorted(build.glob("*.elf")) if build.is_dir() else []
        nm = Path.home() / ".platformio" / "packages" / "toolchain-xtensa" / "bin" / "xtensa-lx106-elf-nm"
        if not elves or not nm.exists():
            self.skipTest("no local ESP8266-HAN_RELEASE build (the firmware build checks it instead)")
        names = check_flavor_symbols.symbols(str(elves[-1]), str(nm))
        self.assertEqual(check_flavor_symbols.check("ESP8266-HAN_RELEASE", names), [])


if __name__ == "__main__":
    unittest.main()
