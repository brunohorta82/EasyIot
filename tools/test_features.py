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
  and link none of the other modules' libraries. The generic ESP8266 envs are
  FEATURES_EXPLICIT with every module but HAN, OLED, the irrigation scheduler
  and the drivers this chip refuses (TMF882X, LD2410, LD2420, LD2412, TOFSENSE).
* The irrigation scheduler is opt-in everywhere: only the OnOfre Rega
  (ESP32C6_IRRIGATION), the generic 8 MB ESP32 (ESP32_RELEASE, ESP32_TEST,
  ESP32_DEBUG) and OnOfre C6 (ESP32C6_RELEASE) carry it.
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
from panel_sources import panel_js

MODULES = ["ACTUATORS", "KNX", "HAN", "IRRIGATION", "OLED", "PZEM", "SENSORS_BASIC", "SENSORS_I2C",
           "PRESENCE_LD", "LD2410", "TMF882X", "WATER_METER", "TOFSENSE"]
LEGACY_FLAGS = {"OLED": "NO_OLED_DISPLAY"}
GENERATED = {"IndexHtml.h", "IndexJs.h", "StylesMinCss.h", "PinsJs.h", "WizardJs.h", "FlavorBaseJs.h", "FlavorLedJs.h", "FlavorHeatJs.h", "FlavorIrrigationJs.h", "FlavorDeyeJs.h", "Features.h"}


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

    def test_legacy_envs_keep_every_module_but_han_and_the_scheduler(self) -> None:
        run = self.probe()
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(run.stdout.split(), [m for m in MODULES if m not in ("HAN", "IRRIGATION")])

    def test_a_legacy_no_flag_still_leaves_its_module_out(self) -> None:
        for module in MODULES:
            if module in ("IRRIGATION", "HAN"):
                continue
            flag = LEGACY_FLAGS.get(module, "NO_" + module)
            run = self.probe("-D" + flag)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertNotIn(module, run.stdout.split(), flag)
            self.assertEqual(len(run.stdout.split()), len(MODULES) - 3, flag)

    def test_the_han_reader_is_opt_in_everywhere(self) -> None:
        run = self.probe("-DWITH_HAN", "-DHAN_MODE")
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertIn("HAN", run.stdout.split())
        run = self.probe("-DHAN_MODE")
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("HAN_MODE needs the HAN reader", run.stderr)
        run = self.probe("-DNO_HAN")
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("opt-in", run.stderr)

    def test_the_irrigation_scheduler_is_opt_in_everywhere(self) -> None:
        run = self.probe("-DWITH_IRRIGATION")
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(run.stdout.split(), [m for m in MODULES if m != "HAN"])
        run = self.probe("-DWITH_IRRIGATION", "-DWITH_HAN")
        self.assertEqual(run.stdout.split(), MODULES)
        run = self.probe("-DWITH_IRRIGATION", "-DIRRIGATION_MODE")
        self.assertEqual(run.returncode, 0, run.stderr)
        run = self.probe("-DIRRIGATION_MODE")
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("IRRIGATION_MODE needs", run.stderr)
        run = self.probe("-DNO_IRRIGATION")
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("opt-in", run.stderr)

    def test_the_generic_esp8266_flavor_keeps_relays_knx_and_the_sensors_it_runs(self) -> None:
        run = self.probe(*[flag.replace(" ", "") for flag in _lines(_ini()["flavor_esp8266"]["build_flags"])])
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(run.stdout.split(), [m for m in MODULES if m not in GENERIC_ESP8266_LEFT_OUT])

    def test_the_pzem_esp8266_flavor_is_relays_pzem_and_oled(self) -> None:
        run = self.probe(*[flag.replace(" ", "") for flag in _lines(_ini()["flavor_esp8266_pzem"]["build_flags"])
                           if flag.startswith("-D WITH_") or flag == "-D FEATURES_EXPLICIT"])
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(run.stdout.split(), ["ACTUATORS", "KNX", "OLED", "PZEM"])

    def test_the_han_flavor_has_the_han_reader_only(self) -> None:
        run = self.probe("-DFEATURES_EXPLICIT", "-DWITH_HAN", "-DHAN_MODE")
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(run.stdout.split(), ["HAN"])

    def test_an_explicit_env_cannot_use_the_legacy_flags(self) -> None:
        run = self.probe("-DFEATURES_EXPLICIT", "-DWITH_HAN", "-DNO_KNX")
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("FEATURES_EXPLICIT", run.stderr)

    def test_garden_valves_follow_the_relays_unless_the_image_opts_out(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        source = '#include "Features.h"\n#ifdef WITH_GARDEN_VALVES\n#error valves\n#endif\nint main(){return 0;}\n'
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "probe.cpp"
            path.write_text(source, encoding="utf-8")
            off = subprocess.run([compiler, "-std=c++11", "-DNO_GARDEN_VALVES", "-I", str(ROOT / "include"),
                                  str(path), "-fsyntax-only"], capture_output=True, text=True)
            self.assertEqual(off.returncode, 0, off.stderr)
            on = subprocess.run([compiler, "-std=c++11", "-I", str(ROOT / "include"), str(path), "-fsyntax-only"],
                                capture_output=True, text=True)
            self.assertNotEqual(on.returncode, 0)
            self.assertIn("valves", on.stderr)
            # Explicit mode still reads the opt-out (it is not a NO_<MODULE> flag).
            explicit = subprocess.run(
                [compiler, "-std=c++11", "-DFEATURES_EXPLICIT", "-DWITH_ACTUATORS", "-DNO_GARDEN_VALVES",
                 "-I", str(ROOT / "include"), str(path), "-fsyntax-only"],
                capture_output=True, text=True)
            self.assertEqual(explicit.returncode, 0, explicit.stderr)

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
        self.assertRegex(select, r"#if defined\(WITH_ACTUATORS\) && defined\(WITH_GARDEN_VALVES\)\s*\n\s*case GARDEN:")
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
                                ("SENSORS_I2C", ["LTR303X"]),
                                ("SHT4X", ["SHT4X"]),
                                ("PRESENCE_LD", ["LD2420", "LD2412"]),
                                ("LD2410", ["LD2410"]),
                                ("TMF882X", ["TMF882X"]),
                                ("WATER_METER", ["LDC1612"]),
                                ("TOFSENSE", ["TOFSENSE"])):
            for driver in drivers:
                case = switch.index(f"case {driver}:")
                opened = switch[:case].rfind("#ifdef ")
                guard = switch[opened:switch.index("\n", opened)]
                expected = "#ifdef WITH_SHT4X" if module == "SHT4X" else f"#ifdef WITH_{module}"
                self.assertEqual(guard, expected, driver)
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
        panel = panel_js()
        for token in set(re.findall(r'\bm: "([a-z0-9_]+)"', panel)):
            # Valves are a slice of the actuators, not a symbol-check module:
            # Motor, Climate and LED keep relays and leave the valves out.
            if token == "valves":
                continue
            self.assertIn(token, tokens.values(), token)
        self.assertIn('#ifdef WITH_GARDEN_VALVES', config)
        self.assertIn('modules.add(F("valves"));', config)
        self.assertIn('"modules", "firmware"', panel)  # never posted back
        for token in check_flavor_symbols.MODULE_SYMBOLS:
            self.assertIn(token, tokens.values(), token)
        self.assertEqual(set(check_flavor_symbols.MODULE_SYMBOLS), set(tokens.values()))

    def test_the_panel_offers_only_what_the_image_carries(self) -> None:
        panel = panel_js()
        has = panel[panel.index("function hasModule(m)"):]
        has = has[:has.index("\n}\n")]
        # An older firmware lists no modules and carries them all.
        self.assertIn("return !mods || mods.indexOf(m) >= 0;", has)
        # The assistant and the «Adicionar» button read the same list (index.js).
        self.assertIn("function offered() { return offeredDrivers(); }", panel)
        fill = panel[panel.index("function offeredDrivers()"):]
        fill = fill[:fill.index("\n}\n")]
        self.assertIn("hasModule(d.m)", fill)
        # Nothing this image can add: the assistant says so instead of a form that only fails.
        self.assertIn("Este firmware não tem funções para adicionar.", panel)
        self.assertIn("hasModule(t.m)", panel)
        # Every relay, light, cover and gate needs the actuators. The valve is
        # its own module, so an image can keep the relays and drop the valves.
        drivers = panel[panel.index("const DRIVERS = ["):panel.index("const DEYE_DRIVER")]
        for v in (1, 2, 3, 4, 5, 7, 8, 9):
            self.assertRegex(drivers, r"\{ v: %d, m: \"actuators\"," % v)
        self.assertRegex(drivers, r"\{ v: 10, m: \"valves\",")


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
        explicit = ("flavor_esp8266_han", "env:ESP8266-HAN_RELEASE", "env:ESP8266-HAN_DEBUG",
                    "flavor_esp8266", "flavor_esp8266_pzem", "env:ESP8266-PZEM_RELEASE",
                    "env:ESP8266-PZEM_DEBUG", "flavor_unitc6l_water", "env:ESP32C6_UNITC6L_WATER",
                    "env:ESP32C6_UNITC6L_WATER_DEBUG", "env:ESP32C6_NANO_WATER", "env:ESP32C3_HAN",
                    "env:ESP32C6_EASYHAN_RELEASE", "env:ESP32C6_HAN_RELEASE") + GENERIC_ESP8266_ENVS
        for section in ini.sections():
            if section in explicit:
                continue
            for key in ("build_flags", "build_unflags"):
                self.assertNotIn("FEATURES_EXPLICIT", ini[section].get(key, ""), section)
                flags = ini[section].get(key, "")
                # The Rega names the scheduler, which no legacy env gets by default.
                if section in SCHEDULER_CARRIERS and key == "build_flags":
                    flags = flags.replace("-D WITH_IRRIGATION", "")
                if section in HAN_CARRIERS and key == "build_flags":
                    flags = flags.replace("-D WITH_HAN", "")
                self.assertNotIn("WITH_", flags, section)
                self.assertNotIn("NO_IRRIGATION", flags, section)


SCHEDULER_CARRIERS = ("env:ESP32C6_IRRIGATION", "env:ESP32_RELEASE", "env:ESP32_TEST", "env:ESP32_DEBUG",
                       "env:ESP32C6_RELEASE")
HAN_CARRIERS = ("env:ESP32C6_EASYHAN_RELEASE",)
GENERIC_ESP8266_ENVS = ("env:ESP8266_RELEASE", "env:ESP8266_TEST", "env:ESP8266_DEBUG")
# PZEM moved to OnOfre PZEM. The radars, TMF882x and TOFSense stay out: this
# chip refuses them (Sensors.h) and 9.277 stopped compiling them here.
GENERIC_ESP8266_LEFT_OUT = ("HAN", "OLED", "IRRIGATION", "PZEM", "PRESENCE_LD", "LD2410",
                            "TMF882X", "TOFSENSE")


class GenericEsp8266FlavorEnvs(unittest.TestCase):
    def test_the_generic_envs_are_the_flavor(self) -> None:
        ini = _ini()
        flavor = _lines(ini["flavor_esp8266"]["build_flags"])
        self.assertEqual(flavor[0], "-D FEATURES_EXPLICIT")
        self.assertEqual(sorted(flavor[1:]),
                         sorted("-D WITH_" + m for m in MODULES if m not in GENERIC_ESP8266_LEFT_OUT))
        for env in GENERIC_ESP8266_ENVS:
            self.assertIn("${ESP8266.build_flags}", ini[env]["build_flags"], env)
            self.assertIn("${flavor_esp8266.build_flags}", ini[env]["build_flags"], env)
            self.assertEqual(ini[env]["lib_deps"].strip(), "${flavor_esp8266.lib_deps}", env)
            # HAN_MODE (the HAN first-boot template) needs the HAN reader.
            self.assertIn("HAN_MODE", ini[env]["build_unflags"], env)

    def test_the_generic_flavor_drops_the_display_and_the_pzem_libraries(self) -> None:
        ini = _ini()
        libs = _lines(ini["flavor_esp8266"]["lib_deps"])
        shared = _lines(ini["extra"]["lib_deps"]) + _lines(ini["ESP8266"]["lib_deps"])
        shared = [lib for lib in shared if not lib.startswith("${")]
        dropped = ("SSD1306", "PZEM")
        self.assertEqual(sorted(libs), sorted(lib for lib in shared if not any(name in lib for name in dropped)))
        self.assertTrue(any("PZEM" in lib for lib in shared))

    def test_the_release_label_is_onofre_and_the_ota_variant_stays_esp8266(self) -> None:
        ini = _ini()
        release = ini["env:ESP8266_RELEASE"]["build_flags"]
        self.assertIn("""-D ONOFRE_FLAVOR_LABEL='"OnOfre"'""", release)
        self.assertNotIn("ONOFRE_OTA_VARIANT", release)
        self.assertNotIn("ONOFRE_OTA_VARIANT", ini["flavor_esp8266"]["build_flags"])
        # The chip default in Constants.h: no variant query, the x-ESP8266-version header.
        constants = _read("include", "Constants.h")
        self.assertIn("x-ESP8266-version", constants)
        self.assertNotIn("ESP8266 · Geral", ini["platformio"].get("build_flags", "") + release)

    def test_only_the_named_images_carry_the_scheduler(self) -> None:
        ini = _ini()
        carriers = sorted(section for section in ini.sections()
                          if "WITH_IRRIGATION" in ini[section].get("build_flags", ""))
        self.assertEqual(carriers, sorted(SCHEDULER_CARRIERS))
        self.assertEqual(ini["env:ESP32C6_IRRIGATION_DEBUG"]["extends"].strip(), "env:ESP32C6_IRRIGATION")

    def test_every_build_of_a_flavor_env_checks_its_symbols(self) -> None:
        post = _read("tools", "post_extra_script.py")
        export = post[post.index("def export_firmware_candidate("):]
        self.assertIn("if check_flavor_symbols(env) != 0:", export)
        self.assertLess(export.index("check_flavor_symbols(env)"), export.index("export_firmware.py"))
        self.assertEqual(check_flavor_symbols.FLAVORS["ESP8266-HAN_RELEASE"]["modules"], {"han"})
        self.assertIs(check_flavor_symbols.FLAVORS["ESP8266-HAN_DEBUG"],
                      check_flavor_symbols.FLAVORS["ESP8266-HAN_RELEASE"])
        self.assertEqual(check_flavor_symbols.FLAVORS["ESP8266-PZEM_RELEASE"]["modules"],
                         {"actuators", "knx", "pzem", "oled"})
        self.assertIs(check_flavor_symbols.FLAVORS["ESP8266-PZEM_DEBUG"],
                      check_flavor_symbols.FLAVORS["ESP8266-PZEM_RELEASE"])


class PzemEsp8266FlavorEnvs(unittest.TestCase):
    def test_both_pzem_envs_are_the_flavor(self) -> None:
        ini = _ini()
        flavor = _lines(ini["flavor_esp8266_pzem"]["build_flags"])
        self.assertEqual(flavor, [
            "-D FEATURES_EXPLICIT",
            "-D WITH_ACTUATORS",
            "-D WITH_KNX",
            "-D WITH_PZEM",
            "-D WITH_OLED",
            """-D ONOFRE_OTA_VARIANT='"ESP8266-PZEM"'""",
        ])
        for env in ("env:ESP8266-PZEM_RELEASE", "env:ESP8266-PZEM_DEBUG"):
            self.assertIn("${flavor_esp8266_pzem.build_flags}", ini[env]["build_flags"], env)
            self.assertEqual(ini[env]["lib_deps"].strip(), "${flavor_esp8266_pzem.lib_deps}", env)
            self.assertIn("HAN_MODE", ini[env]["build_unflags"], env)
        release = ini["env:ESP8266-PZEM_RELEASE"]["build_flags"]
        self.assertIn("""-D ONOFRE_FLAVOR_LABEL='"OnOfre PZEM"'""", release)
        # The variant lives on the flavor, not as a second name on the env.
        self.assertNotIn("ONOFRE_OTA_VARIANT", release)
        self.assertIn("ESP8266-PZEM", "\n".join(flavor))
        self.assertNotIn(""""ESP8266"'""", "\n".join(flavor))
        han = ini["env:ESP8266-HAN_RELEASE"]["build_flags"]
        self.assertIn("""-D ONOFRE_FLAVOR_LABEL='"OnOfre Han"'""", han)
        self.assertNotIn("PZEM", han)
        self.assertNotIn("ONOFRE_OTA_VARIANT", han)

    def test_the_pzem_flavor_links_the_meter_the_display_and_the_base(self) -> None:
        ini = _ini()
        libs = "\n".join(_lines(ini["flavor_esp8266_pzem"]["lib_deps"]))
        for name in ("PZEM004T", "PZEM004Tv30", "SSD1306", "Button2", "JustWifi",
                     "AsyncMqttClient", "KNX"):
            self.assertIn(name, libs, name)
        for name in ("DHT", "Dallas", "NewPing", "Sensirion", "OPENTERM", "NeoPixel", "TMF882", "ld2410"):
            self.assertNotIn(name, libs, name)

    def test_ota_workflow_publishes_the_variant_beside_the_general_image(self) -> None:
        workflow = _read(".github", "workflows", "firmware-ota.yml")
        self.assertRegex(
            workflow,
            r"env: ESP8266_RELEASE,\s+mcu: ESP8266,\s+chip: esp8266,\s+flash_size: 4MB",
        )
        self.assertRegex(
            workflow,
            r"env: ESP8266-HAN_RELEASE,\s+mcu: ESP8266-HAN,\s+chip: esp8266,\s+flash_size: 4MB",
        )
        self.assertRegex(
            workflow,
            r"env: ESP8266-PZEM_RELEASE,\s+mcu: ESP8266-PZEM,\s+chip: esp8266,\s+flash_size: 4MB",
        )


class FlavorSymbolCheck(unittest.TestCase):
    HAN_IMAGE = [
        "ModbusMaster::ModbusMasterTransaction(unsigned char)",
        "hanpace::poll(hanpace::Pacer&, unsigned long)",
        "Sensor::loop()",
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
                             ("Adafruit_SSD1306::display()", "oled"),
                             ("SensirionI2cSht4x::measureLowestPrecision(float&, float&)", "sht4x")):
            problems = check_flavor_symbols.check("ESP8266-HAN_RELEASE", self.HAN_IMAGE + [leak])
            self.assertEqual(len(problems), 1, leak)
            self.assertIn(f"module '{module}'", problems[0], leak)

    def test_an_empty_symbol_table_fails(self) -> None:
        self.assertTrue(check_flavor_symbols.check("ESP8266-HAN_RELEASE", []))

    def test_other_envs_are_not_checked(self) -> None:
        self.assertEqual(check_flavor_symbols.check("native", ["ESPKNXIP::__loop_knx()"]), [])

    GENERIC_IMAGE = [
        "ConfigOnofre::loopActuators()",
        "Actuator::changeState(StateOrigin, int)",
        "ESPKNXIP::__loop_knx()",
        "Irrigation::statusJson(ArduinoJson::V743PF22::JsonVariant&)",  # the kept-schedule stub
        "DHT::read(bool)",
    ]

    def test_the_generic_esp8266_image_passes(self) -> None:
        for env in ("ESP8266_RELEASE", "ESP8266_TEST", "ESP8266_DEBUG"):
            self.assertEqual(check_flavor_symbols.check(env, self.GENERIC_IMAGE), [], env)

    def test_the_generic_esp8266_image_without_han_oled_pzem_and_the_scheduler(self) -> None:
        for leak, module in (("ModbusMaster::readHoldingRegisters(unsigned short, unsigned short)", "han"),
                             ("Irrigation::startPendingZones()", "irrigation"),
                             ("hanpace::poll(hanpace::Pacer&, unsigned long)", "han"),
                             ("Adafruit_SSD1306::display()", "oled"),
                             ("Adafruit_GFX::drawPixel(short, short, unsigned short)", "oled"),
                             ("PZEM004Tv30::voltage()", "pzem"),
                             ("(anonymous namespace)::pzemV03", "pzem"),
                             ("ld2410::read()", "ld2410"),
                             ("SparkFun_TMF882X::begin()", "tmf882x"),
                             ("Sensor::tofsenseRead()", "tofsense")):
            problems = check_flavor_symbols.check("ESP8266_RELEASE", self.GENERIC_IMAGE + [leak])
            self.assertEqual(len(problems), 1, leak)
            self.assertIn(f"module '{module}'", problems[0], leak)

    PZEM_IMAGE = [
        "ConfigOnofre::loopActuators()",
        "Actuator::changeState(StateOrigin, int)",
        "PZEM004Tv30::voltage()",
        "ESPKNXIP::__loop_knx()",
        "Adafruit_SSD1306::display()",
        "Irrigation::statusJson(ArduinoJson::V743PF22::JsonVariant&)",
    ]

    def test_the_pzem_esp8266_image_passes(self) -> None:
        for env in ("ESP8266-PZEM_RELEASE", "ESP8266-PZEM_DEBUG"):
            self.assertEqual(check_flavor_symbols.check(env, self.PZEM_IMAGE), [], env)

    def test_the_pzem_esp8266_image_has_relays_knx_the_meter_and_the_display(self) -> None:
        for leak, module in (("DHT::read(bool)", "sensors_basic"),
                             ("ModbusMaster::readHoldingRegisters(unsigned short, unsigned short)", "han"),
                             ("Irrigation::startPendingZones()", "irrigation"),
                             ("ld2412::Parser::feed(unsigned char)", "presence_ld")):
            problems = check_flavor_symbols.check("ESP8266-PZEM_RELEASE", self.PZEM_IMAGE + [leak])
            self.assertEqual(len(problems), 1, leak)
            self.assertIn(f"module '{module}'", problems[0], leak)

    def test_the_pzem_esp8266_image_keeps_the_meter(self) -> None:
        image = [name for name in self.PZEM_IMAGE if "PZEM" not in name and "SSD1306" not in name]
        problems = check_flavor_symbols.check("ESP8266-PZEM_RELEASE", image)
        self.assertGreaterEqual(len(problems), 2)
        self.assertTrue(any("PZEM004T" in problem for problem in problems))
        self.assertTrue(any("Adafruit_SSD1306" in problem for problem in problems))

    def test_the_generic_esp8266_image_keeps_its_relays_and_knx(self) -> None:
        image = [name for name in self.GENERIC_IMAGE if "Actuator::" not in name]
        problems = check_flavor_symbols.check("ESP8266_RELEASE", image)
        self.assertEqual(len(problems), 1)
        self.assertIn("Actuator", problems[0])

    def test_no_other_esp32_image_carries_the_scheduler(self) -> None:
        for env in check_flavor_symbols.WITHOUT_IRRIGATION:
            # OnOfre 32 (4 MB) must still link the strip and the boiler.
            present = ["ConfigOnofre::loop()", "Actuator::loop()"]
            if env == "ESP32_4M_RELEASE":
                present += ["ledStripSetup()", "boilerOnEspNowPacket()"]
            self.assertEqual(check_flavor_symbols.check(env, present), [], env)
            problems = check_flavor_symbols.check(env, present + ["Irrigation::startPendingZones()"])
            self.assertEqual(len(problems), 1, env)
            self.assertIn("module 'irrigation'", problems[0], env)
            self.assertTrue(check_flavor_symbols.check(env, []), env)
        # Every ESP32-family env of platformio.ini but the Rega is listed, or is
        # an explicit flavor that does not name the scheduler.
        ini = _ini()
        envs = {s[4:] for s in ini.sections() if s.startswith("env:ESP32")}
        envs -= {"ESP32C6_IRRIGATION", "ESP32C6_IRRIGATION_DEBUG", "ESP32_RELEASE", "ESP32_TEST", "ESP32_DEBUG",
                 "ESP32C6_RELEASE"}
        explicit = {env for env, flavor in check_flavor_symbols.FLAVORS.items()
                    if "irrigation" not in flavor.get("modules", {"irrigation"})
                    or "irrigation" in flavor.get("without", ())}
        self.assertLessEqual(envs, set(check_flavor_symbols.WITHOUT_IRRIGATION) | explicit)
        for env in explicit & envs:
            problems = check_flavor_symbols.check(env, ["Irrigation::startPendingZones()"])
            self.assertTrue(any("module 'irrigation'" in p for p in problems), env)

    def test_the_rega_must_carry_the_scheduler(self) -> None:
        for env in ("ESP32C6_IRRIGATION", "ESP32C6_IRRIGATION_DEBUG", "ESP32_RELEASE", "ESP32_TEST", "ESP32_DEBUG",
                    "ESP32C6_RELEASE"):
            present = ["ConfigOnofre::loop()", "Irrigation::startPendingZones()",
                       "Actuator::changeState()", "ESPKNXIP::__loop_knx()"]
            if env == "ESP32C6_RELEASE":
                present += ["deyeBleLoop()", "ledStripSetup()", "boilerOnEspNowPacket()"]
            self.assertEqual(check_flavor_symbols.check(env, present), [], env)
            self.assertTrue(check_flavor_symbols.check(env, ["ConfigOnofre::loop()"]), env)

    def test_garden_leaves_energy_out_and_bridge_leaves_the_pzem_out(self) -> None:
        ini = _ini()
        garden_flags = ini["env:ESP32C6_IRRIGATION"]["build_flags"]
        for flag in ("-D NO_PZEM", "-D NO_OLED_DISPLAY", "-D NO_DEYE_SOLARMAN",
                     "-D WITH_IRRIGATION", "-D IRRIGATION_MODE"):
            self.assertIn(flag, garden_flags)
        self.assertNotIn("ONOFRE_OTA_VARIANT", garden_flags)
        self.assertIn("""-D ONOFRE_FLAVOR_LABEL='"OnOfre Garden"'""", garden_flags)
        self.assertNotIn("DEYE_BLE_SUPPORT", garden_flags)
        garden_libs = ini["env:ESP32C6_IRRIGATION"]["lib_deps"]
        self.assertNotIn("PZEM", garden_libs)
        self.assertNotIn("SSD1306", garden_libs)
        for name in ("DHT", "DallasTemperature", "NewPing", "Sensirion", "TMF882x", "ld2410", "KNX", "OPENTERM"):
            self.assertIn(name, garden_libs, name)
        ignored = ini["env:ESP32C6_IRRIGATION"]["lib_ignore"]
        for name in ("PZEM004T", "PZEM004Tv30", "PZEM-004T-v30", "Adafruit SSD1306", "Adafruit GFX Library"):
            self.assertIn(name, ignored, name)
        # The debug env extends Garden, so it inherits the trim.
        self.assertEqual(ini["env:ESP32C6_IRRIGATION_DEBUG"]["extends"].strip(), "env:ESP32C6_IRRIGATION")
        compiler = _compiler()
        if compiler is not None:
            program = (
                '#include "Features.h"\n#include <cstdio>\nint main() {\n'
                '#ifdef WITH_PZEM\n  std::puts("PZEM");\n#endif\n'
                '#ifdef WITH_OLED\n  std::puts("OLED");\n#endif\n'
                '#ifdef WITH_DEYE_SOLARMAN\n  std::puts("DEYE");\n#endif\n'
                '#ifdef WITH_IRRIGATION\n  std::puts("IRRIGATION");\n#endif\n'
                '#ifdef WITH_GARDEN_VALVES\n  std::puts("VALVES");\n#endif\n'
                '#ifdef WITH_ACTUATORS\n  std::puts("ACTUATORS");\n#endif\n'
                '#ifdef WITH_KNX\n  std::puts("KNX");\n#endif\n'
                "  return 0;\n}\n"
            )
            with tempfile.TemporaryDirectory() as tmp:
                source = Path(tmp) / "probe.cpp"
                binary = Path(tmp) / "probe"
                source.write_text(program, encoding="utf-8")
                build = subprocess.run(
                    [compiler, "-std=c++11", "-DESP32", "-DWITH_IRRIGATION", "-DNO_PZEM",
                     "-DNO_OLED_DISPLAY", "-DNO_DEYE_SOLARMAN", "-I", str(ROOT / "include"),
                     str(source), "-o", str(binary)],
                    capture_output=True, text=True)
                self.assertEqual(build.returncode, 0, build.stderr)
                out = subprocess.run([str(binary)], check=True, capture_output=True, text=True).stdout.split()
            self.assertEqual(out, ["IRRIGATION", "VALVES", "ACTUATORS", "KNX"])

        bridge_flags = ini["env:ESP32C6_DEYE_8M"]["build_flags"]
        self.assertIn("-D NO_PZEM", bridge_flags)
        self.assertIn("-D NO_OLED_DISPLAY", bridge_flags)
        self.assertNotIn("NO_DEYE_SOLARMAN", bridge_flags)
        self.assertIn("""-D ONOFRE_OTA_VARIANT='"ESP32-C6-DEYE-8M"'""", bridge_flags)
        self.assertIn("${deye_ble.build_flags}", bridge_flags)
        self.assertIn("-D ONOFRE_PROV_BOTH", bridge_flags)
        bridge_ignored = ini["env:ESP32C6_DEYE_8M"]["lib_ignore"]
        for name in ("PZEM004T", "PZEM004Tv30", "PZEM-004T-v30", "Adafruit SSD1306",
                     "Adafruit GFX Library", "ESPAsyncTCP"):
            self.assertIn(name, bridge_ignored, name)

        garden = ["ConfigOnofre::loop()", "Irrigation::startPendingZones()",
                  "Actuator::changeState()", "ESPKNXIP::__loop_knx()"]
        for env in ("ESP32C6_IRRIGATION", "ESP32C6_IRRIGATION_DEBUG"):
            self.assertEqual(check_flavor_symbols.check(env, garden), [], env)
            for leak, module in (("PZEM004Tv30::voltage()", "pzem"),
                                 ("Adafruit_SSD1306::display()", "oled"),
                                 ("Adafruit_GFX::drawPixel(short, short, unsigned short)", "oled"),
                                 ("Sensor::deyeSolarmanLoop()", "deye_solarman"),
                                 ("deye::startPoll(char const*)", "deye_solarman"),
                                 ("deyeble::startPoll(unsigned int)", "deye_ble"),
                                 ("Sensor::deyeBleLoop()", "deye_ble")):
                problems = check_flavor_symbols.check(env, garden + [leak])
                self.assertTrue(any(f"module '{module}'" in problem for problem in problems), (env, leak, problems))
        # The generic 8 MB image still carries energy. This trim is Garden only.
        self.assertEqual(
            check_flavor_symbols.check("ESP32_RELEASE", garden + ["PZEM004Tv30::voltage()", "Sensor::deyeSolarmanLoop()"]),
            [])

        bridge = ["ConfigOnofre::loop()", "ESPKNXIP::__loop_knx()",
                  "Sensor::deyeBleLoop()", "deyeble::startPoll()", "Sensor::deyeSolarmanLoop()"]
        self.assertEqual(check_flavor_symbols.check("ESP32C6_DEYE_8M", bridge), [])
        for leak, module in (("PZEM004Tv30::voltage()", "pzem"),
                             ("Adafruit_SSD1306::display()", "oled")):
            problems = check_flavor_symbols.check("ESP32C6_DEYE_8M", bridge + [leak])
            self.assertTrue(any(f"module '{module}'" in problem for problem in problems), leak)
        # Dropping either Deye reader fails the image.
        self.assertTrue(check_flavor_symbols.check(
            "ESP32C6_DEYE_8M", ["ConfigOnofre::loop()", "ESPKNXIP::__loop_knx()", "Sensor::deyeSolarmanLoop()"]))
        self.assertTrue(check_flavor_symbols.check(
            "ESP32C6_DEYE_8M", ["ConfigOnofre::loop()", "ESPKNXIP::__loop_knx()", "deyeble::startPoll()"]))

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
