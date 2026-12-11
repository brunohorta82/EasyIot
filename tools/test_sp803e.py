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
import unittest
from pathlib import Path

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
        constants = (ROOT / "include/Constants.h").read_text(encoding="utf-8")
        # The classic-ESP32 table (the ESP8266 has its own, where 16 is a normal pin).
        esp32 = constants.split("#if defined(ESP32) && !defined(ESP32C6) && !defined(ESP32C3)", 1)[1].split("#endif", 1)[0]
        table = re.search(r"outputInputPins\[\]\s*=\s*\{([^}]*)\}", esp32).group(1)
        pins = {int(p) for p in re.findall(r"\d+", table)}
        self.assertNotIn(16, pins)
        self.assertNotIn(0, pins)
        cpp = (ROOT / "src/LedStrip.cpp").read_text(encoding="utf-8")
        self.assertIn("stripPinAllowed(pin)", cpp)
        self.assertIn("pin == LED_STRIP_PIN", cpp)

    def test_button_is_read_only_and_resets_through_the_panel_path(self) -> None:
        cpp = (ROOT / "src/LedStrip.cpp").read_text(encoding="utf-8")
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
        js = (ROOT / "webpanel/js/index.js").read_text(encoding="utf-8")
        self.assertIn("config.ledStripPin", js)
        self.assertIn("fillNewFeaturePins(!!d && d.v === 200)", js)
        self.assertIn('"ledStripPin"', js)  # read-only: never sent back with POST /config
        cfg = (ROOT / "src/ConfigOnofre.cpp").read_text(encoding="utf-8")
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
        self.assertIn('doc[JSON_KEY("needsTemplate")] = templateId == Template::NO_TEMPLATE;', portal)
        self.assertIn("const bool needsTemplate = config.templateId == Template::NO_TEMPLATE;", portal)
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
        js = (ROOT / "webpanel/js/index.js").read_text(encoding="utf-8")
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
        js = (ROOT / "webpanel/js/index.js").read_text(encoding="utf-8")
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

if __name__ == "__main__":
    unittest.main()
