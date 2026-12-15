#!/usr/bin/env python3
"""Onofre Motor (ONOFRE_MOTOR): host test of include/MotorLogic.h and the source
contracts that keep the motor out of every other image.

The DC gate controller Nuno Barradas wrote for 9.271 (BTS7960 H-bridge, soft
start, deceleration, anti-crush on the current sense, photocell, push button,
auto-close) became the Onofre Motor flavor: the state machine is a header with
no hardware in it, driven here by tools/test_motor_logic.cpp (state machine,
limits, safety stops); src/OnofreMotor.cpp is the ESP32 glue.
"""

from __future__ import annotations

import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GUARD = "#if defined(ESP32) && defined(ONOFRE_MOTOR)"


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _env_sections(ini: str) -> dict[str, str]:
    sections: dict[str, str] = {}
    name = None
    for line in ini.splitlines():
        m = re.fullmatch(r"\s*\[([^\]]+)\]\s*", line)
        if m:
            name = m.group(1)
            sections[name] = ""
        elif name is not None:
            sections[name] += line + "\n"
    return sections


class MotorLogicHostTest(unittest.TestCase):
    def test_state_machine_limits_and_safety_stops(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_motor_logic"
            # C++11: the classic ESP32 core builds as gnu++11.
            subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_motor_logic.cpp"),
                 "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertRegex(result.stdout, r"\d+ checks, 0 failures")

    def test_logic_header_has_no_hardware(self) -> None:
        header = _read("include", "MotorLogic.h")
        self.assertNotIn("Arduino.h", header)
        self.assertNotIn("digitalWrite", header)
        self.assertNotIn("millis()", header)


class MotorBuildContractTest(unittest.TestCase):
    def setUp(self) -> None:
        self.ini = _read("platformio.ini")
        self.sections = _env_sections(self.ini)

    def test_only_the_motor_env_defines_the_flag(self) -> None:
        carriers = [name for name, body in self.sections.items()
                    if re.search(r"^\s*-D\s*ONOFRE_MOTOR\b", body, re.M)]
        self.assertEqual(carriers, ["env:ESP32_MOTOR_RELEASE"])
        motor = self.sections["env:ESP32_MOTOR_RELEASE"]
        self.assertIn("extends = ESP32_4M", motor)
        self.assertIn("ONOFRE_OTA_VARIANT='\"ESP32-MOTOR\"'", motor)
        # The generic 4 MB image is unchanged (Nuno had put the motor in it).
        self.assertNotIn("MOTOR", self.sections["env:ESP32_4M_RELEASE"])

    def test_every_call_into_the_motor_is_behind_the_guard(self) -> None:
        for path in list((ROOT / "src").glob("*.cpp")) + list((ROOT / "include").glob("*.h")):
            if path.name in ("OnofreMotor.cpp", "OnofreMotor.h", "MotorLogic.h"):
                continue
            text = path.read_text(encoding="utf-8", errors="replace")
            if "onofreMotor" not in text and "OnofreMotor.h" not in text and "FlavorMotorJs.h" not in text:
                continue
            depth_ok = []
            stack: list[bool] = []
            for line in text.splitlines():
                s = line.strip()
                if s.startswith("#if"):
                    stack.append(s == GUARD)
                elif s.startswith("#endif") and stack:
                    stack.pop()
                elif s.startswith("#else") and stack:
                    stack[-1] = False
                if ("onofreMotor" in s or "OnofreMotor.h" in s or "flavor_motor_js" in s or "FlavorMotorJs.h" in s) and not s.startswith("//"):
                    depth_ok.append((any(stack), s))
            bad = [s for ok, s in depth_ok if not ok]
            self.assertEqual(bad, [], f"{path.name}: motor code outside {GUARD}")

    def test_driver_and_header_are_guarded(self) -> None:
        self.assertIn(GUARD, _read("src", "OnofreMotor.cpp"))
        self.assertIn(GUARD, _read("include", "OnofreMotor.h"))
        self.assertIn('#error "Onofre Motor: classic ESP32', _read("src", "OnofreMotor.cpp"))

    def test_template_is_offered_only_by_the_motor_build(self) -> None:
        templates = _read("src", "Templates.cpp")
        available = templates[templates.index("bool templateAvailable(int templateId)"):]
        available = available[: available.index("\n}\n")]
        self.assertRegex(available, re.escape(GUARD) + r"\s*\n\s*case Template::MOTOR:\s*\n\s*return true;")


    def test_release_matrix_publishes_the_motor_variant(self) -> None:
        wf = (ROOT / ".github/workflows/firmware-ota.yml").read_text(encoding="utf-8")
        self.assertRegex(
            wf,
            r"env: ESP32_MOTOR_RELEASE,\s+mcu: ESP32-MOTOR,\s+chip: esp32,\s+flash_size: 4MB",
        )
        ini = (ROOT / "platformio.ini").read_text(encoding="utf-8")
        body = ini.split("[env:ESP32_MOTOR_RELEASE]", 1)[1].split("\n[", 1)[0]
        # The matrix mcu is the folder the release uploads to and must match the
        # variant the firmware asks the cloud for.
        self.assertIn("""-D ONOFRE_OTA_VARIANT='"ESP32-MOTOR"'""", body)
        self.assertIn("extends = ESP32_4M", body)


class MotorSafetyContractTest(unittest.TestCase):
    def setUp(self) -> None:
        self.cpp = _read("src", "OnofreMotor.cpp")

    def test_auto_close_is_off_by_default(self) -> None:
        self.assertRegex(self.cpp, r"bool autoClose = false;")
        self.assertRegex(_read("include", "MotorLogic.h"), r"bool autoClose = false;")

    def test_retained_mqtt_commands_cannot_move_the_gate(self) -> None:
        self.assertIn("kRetainedGuardMs", self.cpp)
        handler = self.cpp[self.cpp.index("bool onofreMotorHandleMqtt("):]
        self.assertLess(handler.index("kRetainedGuardMs"), handler.index("runCommand("))

    def test_web_task_only_queues(self) -> None:
        # AsyncTCP handlers run in another task: they must not drive the bridge.
        for fn in ("int onofreMotorQueue(", "int onofreMotorQueueHardware("):
            body = self.cpp[self.cpp.index(fn):]
            body = body[: body.index("\n}\n")]
            self.assertNotIn("runCommand(", body)
            self.assertNotIn("writeDrive(", body)
            self.assertIn("portENTER_CRITICAL", body)

    def test_enable_goes_low_before_pwm_changes(self) -> None:
        init = self.cpp[self.cpp.index("void initHardware()"):]
        self.assertLess(init.index("digitalWrite(cfg.pins[P_EN], LOW)"), init.index("ledcAttachPin("))

    def test_current_sense_on_adc1_only(self) -> None:
        self.assertRegex(self.cpp, r"bool adcPinOk\(int p\) \{ return p == 32 \|\| p == 33 \|\| p == 34 \|\| p == 35 \|\| p == 36 \|\| p == 39; \}")


class MotorPanelContractTest(unittest.TestCase):
    def test_panel_knows_the_flavor(self) -> None:
        js = _read("webpanel", "js", "index.js")
        self.assertIn('motor: ["Motor", "i-gate"]', js)
        self.assertIn('motor: "flavor-motor"', js)
        self.assertIn('name === "motor" ? []', js)  # no flavor-base: the motor file is self-contained
        # The firmware names the motor in flavorUi, only in the motor build.
        cfg = _read("src", "ConfigOnofre.cpp")
        mask = cfg[cfg.index("uint8_t flavorUiMask()"):]
        mask = mask[:mask.index("\n}\n")]
        self.assertIn(GUARD + "\n  // The Onofre Motor build exists for the motor", mask)
        self.assertIn("mask |= kFlavorUiMotor;", mask)
        names = cfg[cfg.index("void flavorUiJson(JsonArray out, uint8_t mask)"):]
        self.assertIn(GUARD + "\n  if (mask & kFlavorUiMotor)\n    out.add(F(\"motor\"));", names)
        flavor = _read("webpanel", "js", "flavor-motor.js")
        self.assertIn('E.registerFlavor("motor"', flavor)
        for route in ("/motor/state", "/motor/set", "/motor/pins", "/motor/create", "/motor/remove"):
            self.assertIn(route, flavor)
            self.assertIn(f'ROUTE("{route}")', _read("src", "WebServer.cpp"))

    def test_flavor_file_is_generated_and_served_only_by_the_motor_build(self) -> None:
        self.assertIn('"flavor-motor.js", "flavor_motor_js", "FlavorMotorJs.h"', _read("tools", "html_converter.py"))
        server = _read("src", "WebServer.cpp")
        i = server.index('ROUTE("/js/flavor-motor.js")')
        self.assertIn(GUARD, server[max(0, i - 200):i])


if __name__ == "__main__":
    unittest.main()
