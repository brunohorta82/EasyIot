#!/usr/bin/env python3
"""Source contracts for the BTF-Lighting SP803E board (phase 1).

The strip's data pin (GPIO16) and the on-board key (GPIO0) are fixed by the
build. They must never leak into the general pin list, and the board must have
its own OTA variant so the cloud never hands it the generic 4 MB image.
"""

import configparser
import json
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
import firmware_source
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parents[1]
ENV = "env:ESP32_SP803E_RELEASE"


def flags(section: str) -> str:
    ini = configparser.ConfigParser(interpolation=None, strict=False)
    ini.read(ROOT / "platformio.ini")
    return ini[section]["build_flags"]


class Sp803eContracts(unittest.TestCase):
    def test_env_pins_variant_and_layout(self) -> None:
        ini = (ROOT / "platformio.ini").read_text(encoding="utf-8")
        body = ini.split("[" + ENV + "]", 1)[1].split("\n[", 1)[0]
        self.assertIn("extends = ESP32_4M", body)
        self.assertIn("-D LED_STRIP_PIN=16", body)
        self.assertIn("-D LED_STRIP_BUTTON_PIN=0", body)
        self.assertIn("""-D ONOFRE_OTA_VARIANT='"ESP32-SP803E"'""", body)
        self.assertIn("-DBOARD_HAS_PSRAM", body)  # unflagged: the WROOM has no PSRAM
        # The 4 MB variant name must not be defined a second time.
        self.assertNotIn("ESP32_4M.build_flags", body)
        self.assertIn("${ESP32_8M.build_flags}", body)

    def test_ota_workflow_builds_the_variant(self) -> None:
        wf = (ROOT / ".github/workflows/firmware-ota.yml").read_text(encoding="utf-8")
        self.assertRegex(
            wf,
            r"env: ESP32_SP803E_RELEASE,\s+mcu: ESP32-SP803E,\s+chip: esp32,\s+flash_size: 4MB",
        )

    def test_strip_pin_is_not_a_general_pin(self) -> None:
        constants = firmware_source.read(ROOT / "include/Constants.h")
        # The classic-ESP32 table (the ESP8266 has its own, where 16 is a normal pin).
        esp32 = constants.split("#if defined(ESP32) && !defined(ESP32C6) && !defined(ESP32C3)", 1)[1].split("#endif", 1)[0]
        table = re.search(r"outputInputPins\[\]\s*=\s*\{([^}]*)\}", esp32).group(1)
        pins = {int(p) for p in re.findall(r"\d+", table)}
        self.assertNotIn(16, pins)
        self.assertNotIn(0, pins)
        cpp = firmware_source.read(ROOT / "src/LedStrip.cpp")
        self.assertIn("stripPinAllowed(pin)", cpp)
        self.assertIn("pin == LED_STRIP_PIN", cpp)

    def test_button_is_read_only_and_resets_through_the_panel_path(self) -> None:
        cpp = firmware_source.read(ROOT / "src/LedStrip.cpp")
        block = cpp.split("// The board's own key", 1)[1].split("void ledStripSetup()", 1)[0]
        self.assertIn("stripButton.begin(LED_STRIP_BUTTON_PIN)", cpp)
        self.assertNotIn("OUTPUT", cpp[cpp.index("stripButton.begin") - 200 : cpp.index("stripButton.begin") + 400])
        self.assertIn("config.requestLoadDefaults()", block)
        self.assertIn("kButtonResetMs = 10000", block)
        self.assertIn("kButtonCycleMs = 1000", block)
        self.assertIn("kButtonResetMaxMs = 30000", block)
        # The reset is taken on release only, inside the 10-30 s window, never while
        # the key is still down (a line held low for good must never wipe the board).
        self.assertNotIn("setLongClickDetectedHandler", cpp)
        released = block.split("void onButtonReleased", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("held > kButtonResetMaxMs) return", released)
        self.assertLess(released.index("kButtonResetMaxMs"), released.index("requestLoadDefaults"))
        # Button2 only starts after the key has read released, so a key held at boot is ignored.
        poll = block.split("void buttonPoll", 1)[1]
        self.assertLess(poll.index("== LOW"), poll.index("stripButton.begin"))

    def test_panel_offers_the_board_pin_for_the_strip_only(self) -> None:
        js = panel_js()
        self.assertIn("config.ledStripPin", js)
        # The assistant picks the board's strip pin only for the strip.
        self.assertIn("W.d.v === 200 && config.ledStripPin != null", js)
        self.assertIn('"ledStripPin"', js)  # read-only: never sent back with POST /config
        cfg = firmware_source.read(ROOT / "src/ConfigOnofre.cpp")
        self.assertIn('root["ledStripPin"]', cfg)


    def test_env_boots_as_a_strip_controller(self) -> None:
        # LED_STRIP_MODE: the first boot selects the LED_STRIP_BOARD template, so
        # the setup portal reports needsTemplate false and asks only for Wi-Fi.
        ini = (ROOT / "platformio.ini").read_text(encoding="utf-8")
        body = ini.split("[" + ENV + "]", 1)[1].split("\n[", 1)[0]
        self.assertIn("-D LED_STRIP_MODE", body)
        self.assertIn("-D TEST_TEMPLATE", body.split("build_flags", 1)[0])  # unflagged: no DUAL_LIGHT
        self.assertIn("-D LED_STRIP\n", ini.split("[ESP32_8M]", 1)[1].split("\n[", 1)[0] + "\n")
        cfg = (ROOT / "src/ConfigOnofre.cpp").read_text(encoding="utf-8")
        init = cfg.split("ConfigOnofre &ConfigOnofre::init()", 1)[1].split("\n}\n", 1)[0]
        mode = init.split("#ifdef LED_STRIP_MODE", 1)[1].split("#endif", 1)[0]
        # loadTemplate (not templateSelect) is what sets templateId.
        self.assertIn("loadTemplate(Template::LED_STRIP_BOARD);", mode)
        self.assertLess(init.index("#ifdef LED_STRIP_MODE"), init.index("persist()"))
        self.assertIn("this->templateId = templateId;", cfg.split("bool ConfigOnofre::loadTemplate", 1)[1][:300])
        portal = (ROOT / "src/SetupPortal.cpp").read_text(encoding="utf-8")
        self.assertIn('doc[JSON_KEY("needsTemplate")] = templateId == Template::NO_TEMPLATE && setupAsksTemplate();', portal)
        self.assertIn("const bool needsTemplate = config.templateId == Template::NO_TEMPLATE && setupAsksTemplate();", portal)
        # A board set up before this version, with nothing configured, takes its strip on load.
        migration = cfg.split("A strip controller saved before LED_STRIP_MODE", 1)[1].split("#endif", 1)[0]
        self.assertIn("templateId == Template::NO_TEMPLATE && actuatores.empty() && sensors.empty() && !keptFeatures", migration)
        header = (ROOT / "include/LedStrip.h").read_text(encoding="utf-8")
        self.assertIn("#if defined(LED_STRIP) && defined(LED_STRIP_PIN)\n#define LED_STRIP_TEMPLATE", header)
        self.assertIn('#error "LED_STRIP_MODE needs LED_STRIP', header)

    def test_template_creates_the_default_addressable_strip(self) -> None:
        templates = (ROOT / "src/Templates.cpp").read_text(encoding="utf-8")
        case = templates.split("case Template::LED_STRIP_BOARD:", 2)[2].split("break;", 1)[0]
        self.assertIn("ledStripCreateDefault() != 0", case)
        cpp = (ROOT / "src/LedStrip.cpp").read_text(encoding="utf-8")
        self.assertIn("#define LED_STRIP_COUNT 60", cpp)
        default = cpp.split("int ledStripCreateDefault()", 1)[1].split("\n}\n", 1)[0]
        # Whatever is stored wins: the default never replaces an existing strip.
        self.assertLess(default.index("if (!created) load();"), default.index("if (created) return 0;"))
        self.assertIn('createStrip("Fita LED", ledStripBoardPin(), LED_STRIP_COUNT, true)', default)
        create = cpp.split("static int createStrip(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("st.type = ledtype::WS2812B;", create)
        self.assertIn("st.brightness = 255;", create)
        self.assertIn("setupDone = !needsSetup;", create)
        self.assertIn("if (needsSetup) st.colorOrder = ledtype::GRB;", create)
        self.assertIn("return createStrip(name, pin, count, false);", cpp)  # the panel's own strip needs no wizard
        types = (ROOT / "include/LedStripTypes.h").read_text(encoding="utf-8")
        self.assertIn("GRB = 0,", types)
        self.assertIn("WS2812B = 0,", types)

    def test_setup_done_is_persisted_and_reported(self) -> None:
        cpp = (ROOT / "src/LedStrip.cpp").read_text(encoding="utf-8")
        self.assertIn('doc["sd"] = setupDone;', cpp)
        # A file from before the flag belongs to a strip a person set up.
        self.assertIn('setupDone = doc["sd"] | true;', cpp)
        command = cpp.split("void applyCommand(const char *payload)", 1)[1].split("void haDevice", 1)[0]
        self.assertIn('setupDone = doc["setupDone"];', command)
        self.assertIn('doc["setupDone"].is<bool>() ||', command)  # saved at once, not 3 s later
        self.assertIn('root["ledSetupDone"] = setupDone;', cpp.split("void ledStripConfigJson", 1)[1].split("\n}\n", 1)[0])
        self.assertIn('root["setupDone"] = setupDone;', cpp.split("void ledStripStateJson", 1)[1])

    def test_panel_wizard_contracts(self) -> None:
        js = panel_js()
        load = js.split("async function load()", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("ledWizardMaybe();", load)
        maybe = js.split("function ledWizardMaybe()", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("config.ledSupport !== true", maybe)
        self.assertIn("config.ledSetupDone !== false", maybe)
        self.assertIn("Configura a tua fita", js)
        self.assertIn('data-lw="save">Guardar e concluir', js)
        self.assertIn('data-lw="skip">Usar predefinição', js)
        finish = js.split("async function ledWizardFinish(skip)", 1)[1].split("\n}\n", 1)[0]
        self.assertIn('api("/led/set"', finish)
        self.assertIn("config.ledSetupDone = true;", finish)
        self.assertIn('"ledSetupDone"', js.split("const READ_ONLY_CONFIG_FIELDS", 1)[1].split("];", 1)[0])
        offered = js.split("function templateOffered(t)", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("t.v === 11", offered)
        self.assertIn("config.ledStripPin != null", offered)
        self.assertIn('{ v: 11, n: "Fita LED" }', js)

    def test_panel_wizard_command_on_node(self) -> None:
        # Both buttons send setupDone; "save" also sends the four answers.
        node = shutil.which("node")
        if node is None:
            self.skipTest("node is not installed")
        js = panel_js()
        fn = "function ledWizardCommand(skip)" + js.split("function ledWizardCommand(skip)", 1)[1].split("\n}\n", 1)[0] + "\n}\n"
        script = (
            "const LW_MAX_LEDS = 600; const f = {};\n"
            "const $ = (id) => f[id];\n" + fn +
            "const out = [];\n"
            "out.push(ledWizardCommand(true));\n"
            "Object.assign(f, {'lw-n': {value: '144'}, 'lw-lm': {value: '2,5'}, 'lw-type': {value: '3'}, 'lw-ord': {value: '1'}});\n"
            "out.push(ledWizardCommand(false));\n"
            "f['lw-n'].value = '0'; out.push(ledWizardCommand(false));\n"
            "f['lw-n'].value = '60'; f['lw-lm'].value = ''; out.push(ledWizardCommand(false));\n"
            "console.log(JSON.stringify(out));\n"
        )
        result = subprocess.run([node, "-e", script], capture_output=True, text=True, check=True)
        skip, save, bad, nolimit = json.loads(result.stdout)
        self.assertEqual(skip, {"setupDone": True})
        self.assertEqual(save, {"stripType": 3, "leds": 144, "colorOrder": 1, "limit": 2500, "setupDone": True})
        self.assertIn("err", bad)
        self.assertEqual(nolimit["limit"], 0)

    def test_numeric_power_commands(self) -> None:
        # The apps send what they send every other light on firmware 9.0 and
        # later: 100 on, 0 off, 102 toggle. The strip took only ON/OFF and JSON,
        # so a tap in the iOS app reached the strip and did nothing.
        cpp = (ROOT / "src/LedStrip.cpp").read_text(encoding="utf-8")
        word = cpp.split("int powerWord(const char *payload)", 1)[1].split("\n    }\n", 1)[0]
        self.assertIn('strncmp(payload, "100", 3) == 0)) return 1;', word)
        self.assertIn("(n == 1 && payload[0] == '0')) return 0;", word)
        self.assertIn('strncmp(payload, "102", 3) == 0) return 2;', word)
        self.assertIn('strncasecmp(payload, "ON", 2) == 0', word)
        self.assertIn('strncasecmp(payload, "OFF", 3) == 0', word)
        command = cpp.split("void applyCommand(const char *payload)", 1)[1].split("JsonDocument doc;", 1)[0]
        self.assertIn("const int power = powerWord(payload);", command)
        self.assertIn("st.on = power == 2 ? !st.on : power == 1;", command)
        # Checked before the JSON parse: "100" and "0" are valid JSON numbers and
        # the parse would take them as a command with no keys (the bug).
        # Same rules on the host.
        cxx = shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")
        if cxx is None:
            self.skipTest("no C++ compiler")
        source = (
            "#include <cstring>\n#include <strings.h>\n#include <cstdio>\n"
            "int powerWord(const char *payload)" + word + "\n    }\n"
            "int main(){const char*c[]={\"100\",\"0\",\"102\",\"ON\",\"off\",\" 100 \",\"0\\n\","
            "\"1000\",\"00\",\"10\",\"{\\\"state\\\":\\\"ON\\\"}\",\"\",\"on \"};"
            "for(auto s:c)printf(\"%d \",powerWord(s));}\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "p.cpp"
            exe = Path(tmp) / "p"
            src.write_text(source, encoding="utf-8")
            subprocess.run([cxx, "-std=c++17", str(src), "-o", str(exe)], check=True, capture_output=True)
            out = subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout.split()
        self.assertEqual(out, ["1", "0", "2", "1", "0", "1", "0", "-1", "-1", "-1", "-1", "-1", "1"])


LEFT_OUT = ("SENSORS_BASIC", "SENSORS_I2C", "PRESENCE_LD", "LD2410", "TMF882X", "WATER_METER", "TOFSENSE",
            "PZEM", "OLED_DISPLAY", "DEYE_SOLARMAN")
MODULES = ("ACTUATORS", "KNX", "HAN", "IRRIGATION", "OLED", "PZEM", "SENSORS_BASIC", "SENSORS_I2C",
           "PRESENCE_LD", "LD2410", "TMF882X", "WATER_METER", "TOFSENSE", "DEYE_SOLARMAN")


def env_section() -> configparser.SectionProxy:
    ini = configparser.ConfigParser(interpolation=None, strict=False, inline_comment_prefixes=(";",))
    ini.read(ROOT / "platformio.ini", encoding="utf-8")
    return ini[ENV]


def lines(value: str) -> list:
    return [line.strip() for line in value.splitlines() if line.strip() and not line.strip().startswith(";")]


class Sp803eDiet(unittest.TestCase):
    """The strip controller leaves out what it never uses (9.270)."""

    def test_the_env_leaves_the_modules_out_and_only_this_env(self) -> None:
        section = env_section()
        own = lines(section["build_flags"])
        for module in LEFT_OUT:
            self.assertIn("-D NO_" + module, own, module)
        self.assertIn("-D BOILER_SUPPORT", lines(section["build_unflags"]))
        # NO_DEYE_SOLARMAN: images with no energy. A flag that lives in a shared
        # section counts when the env's build_flags pull that section in.
        ini = (ROOT / "platformio.ini").read_text(encoding="utf-8")

        def resolved(env: str) -> str:
            body = ini.split("[env:" + env + "]", 1)[1].split("\n[", 1)[0]
            parts = [body]
            for name in re.findall(r"\$\{([A-Za-z0-9_]+)\.build_flags\}", body):
                header = "[" + name + "]"
                if header in ini:
                    parts.append(ini.split(header, 1)[1].split("\n[", 1)[0])
            return "\n".join(parts)

        owners = [m.group(1) for m in re.finditer(r"^\[env:([^\]]+)\]", ini, re.M)
                  if re.search(r"^\s*-D NO_DEYE_SOLARMAN\b", resolved(m.group(1)), re.M)]
        self.assertEqual(owners, [
            "ESP32C3_HAN", "ESP32C3_LED_DEBUG", "ESP32C3_LED_RELEASE", "ESP32C3_ONOFRE_RELEASE",
            "ESP32C6_IRRIGATION", "ESP32C6_EASYHAN_RELEASE", "ESP32C6_HAN_RELEASE",
            "ESP32C6_CLIMATE_RELEASE", "ESP32C6_LED_RELEASE", "ESP32C6_UNITC6L_WATER",
            "ESP32C6_NANO_WATER", "ESP32_4M_RELEASE",
            "ESP32_MOTOR_RELEASE", "ESP32_ATOM_AC_RELEASE", "ESP32S3_ATOM_AC_RELEASE", "ESP32C3_AC_MIDEA_RELEASE", "ESP32_BOILER_RELEASE", "ESP32_PICO_8M_HEAT_RELEASE",
            "ESP32_PICO_8M_PZEM_RELEASE", "ESP32_SP803E_RELEASE",
        ])
        # The strip, its audio effects and the board's wiring stay.
        for kept in ("-D LED_STRIP_PIN=16", "-D LED_STRIP_BUTTON_PIN=0", "-D AUDIO_REACTIVE", "-D LED_STRIP_MODE"):
            self.assertIn(kept, own)
        # A first-boot template needs its module: none of these is one.
        for forbidden in ("HAN_MODE", "WATER_METER_MODE", "TOFSENSE_MODE", "IRRIGATION_MODE"):
            self.assertNotIn("-D " + forbidden, own)

    def test_the_libraries_of_the_left_out_modules_are_not_linked(self) -> None:
        deps = " ".join(lines(env_section()["lib_deps"]))
        for library in ("DHT", "DallasTemperature", "PZEM", "Sensirion", "SSD1306", "NewPing", "TMF882x",
                        "LD2410", "Unified Sensor"):
            self.assertNotIn(library, deps, library)
        # What the strip, the cloud and the panel need.
        for library in ("NeoPixelBus", "AsyncMqttClient", "AsyncWebServer", "PubSubClient", "ArduinoJson",
                        "Button2", "JustWifi", "ESP KNX IP Library"):
            self.assertIn(library, deps, library)

    def test_features_h_gives_this_env_the_actuators_and_knx_only(self) -> None:
        cxx = shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")
        if cxx is None:
            self.skipTest("no C++ compiler")
        program = '#include "Features.h"\n#include <cstdio>\nint main() {\n'
        for module in MODULES:
            program += '#ifdef WITH_%s\n  std::puts("%s");\n#endif\n' % (module, module)
        program += "  return 0;\n}\n"
        defines = ["-D" + flag[3:].replace(" ", "") for flag in lines(env_section()["build_flags"])
                   if flag.startswith("-D NO_")]
        defines += ["-DESP32", "-DLED_STRIP", "-DLED_STRIP_PIN=16", "-DLED_STRIP_MODE"]
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "probe.cpp"
            exe = Path(tmp) / "probe"
            src.write_text(program, encoding="utf-8")
            subprocess.run([cxx, "-std=c++11", *defines, "-I", str(ROOT / "include"), str(src), "-o", str(exe)],
                           check=True, capture_output=True)
            out = subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout.split()
        self.assertEqual(out, ["ACTUATORS", "KNX"])

    def test_the_deye_poller_is_on_everywhere_else(self) -> None:
        cxx = shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")
        if cxx is None:
            self.skipTest("no C++ compiler")
        program = '#include "Features.h"\n#ifndef WITH_DEYE_SOLARMAN\n#error off\n#endif\nint main(){return 0;}\n'
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "probe.cpp"
            src.write_text(program, encoding="utf-8")
            for extra in ([], ["-DDEYE_BLE_SUPPORT"], ["-DFEATURES_EXPLICIT", "-DWITH_WATER_METER"]):
                run = subprocess.run([cxx, "-std=c++11", "-DESP32", *extra, "-I", str(ROOT / "include"), str(src),
                                      "-fsyntax-only"], capture_output=True, text=True)
                self.assertEqual(run.returncode, 0, (extra, run.stderr))
            # The ESP8266 never had it; the Bluetooth reader cannot do without it.
            off = subprocess.run([cxx, "-std=c++11", "-I", str(ROOT / "include"), str(src), "-fsyntax-only"],
                                 capture_output=True, text=True)
            self.assertNotEqual(off.returncode, 0)
            both = Path(tmp) / "both.cpp"
            both.write_text('#include "Features.h"\nint main(){return 0;}\n', encoding="utf-8")
            run = subprocess.run([cxx, "-std=c++11", "-DESP32", "-DDEYE_BLE_SUPPORT", "-DNO_DEYE_SOLARMAN",
                                  "-I", str(ROOT / "include"), str(both), "-fsyntax-only"],
                                 capture_output=True, text=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertIn("cannot be built with NO_DEYE_SOLARMAN", run.stderr)

    def test_a_deye_feature_stored_by_an_older_build_is_kept_not_run(self) -> None:
        # A DEYE_SOLARMAN feature falls to the default of the support switch, so
        # storedFeatureRuns() is false and load() keeps it as stored (StoredFeatures.h).
        header = firmware_source.read(ROOT / "include/Sensors.h")
        switch = header.split("static bool isSupportedOnCurrentTarget(", 1)[1].split("case INVALID_SENSOR:", 1)[0]
        self.assertRegex(switch, r"#ifdef WITH_DEYE_SOLARMAN\s*case DEYE_SOLARMAN:\s*#endif")
        cfg = firmware_source.read(ROOT / "src/ConfigOnofre.cpp")
        gate = cfg.split("bool storedFeatureRuns(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("Sensor::isSupportedOnCurrentTarget(", gate)
        # Nothing of the poller is built or called without the flag.
        worker = (ROOT / "src/DeyeSolarman.cpp").read_text(encoding="utf-8")
        self.assertTrue(worker.startswith('#include "Features.h"\n#ifdef WITH_DEYE_SOLARMAN'))
        self.assertIn("#ifdef WITH_DEYE_SOLARMAN", (ROOT / "include/DeyeSolarman.h").read_text(encoding="utf-8"))
        # The panel is told through "deyeSupport", which only the poller's builds report.
        self.assertRegex(cfg, r'#ifdef WITH_DEYE_SOLARMAN\s*(?://[^\n]*\s*)*root\["deyeSupport"\] = true;')

    def test_the_symbol_check_knows_this_env(self) -> None:
        import check_flavor_symbols as checker
        flavor = checker.FLAVORS[ENV[4:]]
        self.assertLessEqual({"boiler", "deye_solarman", "sensors_basic", "pzem", "oled", "irrigation"},
                             flavor["without"])
        base = ["ConfigOnofre::loop()", "ledStripSetup()", "audio::Analyzer::processBlock(unsigned short const*, unsigned short)"]
        self.assertEqual(checker.check(ENV[4:], base), [])
        for leaked in ("boilerLoop()", "deye::startPoll(char const*)", "DHT::read(bool)",
                       "PZEM004T::crc(unsigned char*, unsigned char)", "Adafruit_GFX::display()",
                       "Irrigation::startPendingZones()", "ltr303::computeLux()"):
            self.assertTrue(checker.check(ENV[4:], base + [leaked]), leaked)
        # An empty symbol table (nm printed nothing) cannot pass.
        self.assertTrue(checker.check(ENV[4:], []))
        self.assertTrue(checker.check(ENV[4:], ["ConfigOnofre::loop()"]))


if __name__ == "__main__":
    unittest.main()
