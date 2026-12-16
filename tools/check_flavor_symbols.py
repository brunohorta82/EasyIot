#!/usr/bin/env python3
"""Prove from the linked ELF that an image carries only its modules.

An env built with FEATURES_EXPLICIT (include/Features.h) names the modules it
carries; everything else must be absent from the image, not merely unused.
An env still on the legacy NO_<MODULE> flags lists only the modules it must
leave out (the irrigation scheduler, which only the OnOfre Rega carries). This reads the ELF's symbol table with nm and fails when a
symbol of a module the image leaves out is linked in, or when a symbol the
image must have is missing (which also catches an nm that printed nothing).

tools/post_extra_script.py runs it after every build of a listed env that has
that hook; the firmware size workflow runs it after every build, C6 included.

    python3 tools/check_flavor_symbols.py --env ESP8266-HAN_RELEASE \\
        --elf .pio/build/ESP8266-HAN_RELEASE/firmware.elf --nm auto
"""

from __future__ import annotations

import argparse
import glob
import os
import re
import subprocess
import sys

# Symbols of each optional module, matched against demangled names.
MODULE_SYMBOLS: dict[str, str] = {
    "actuators": r"\bActuator::|\bShutters\b|Button2|actuatoresCallback|createHaSwitch",
    "knx": r"(?i)knx",
    "han": r"\bModbusMaster::|\bhanpace::",
    "pzem": r"(?i)pzem",
    # The scheduler only: closeActiveZones/zoneCountdown/isRunningZone serve the
    # valves on every image (Irrigation.cpp) and are not its symbols.
    "irrigation": r"\bIrrigationProgram\b|Irrigation::(startPendingZones|raining)\b",
    "oled": r"Adafruit_SSD1306|Adafruit_GFX",
    "sensors_basic": r"\bDHT::|DallasTemperature|\bOneWire\b|\bNewPing\b",
    "sensors_i2c": r"\bLTR303\b|\bltr303::",
    "water_meter": r"Sensor::ldcWater",
    "presence_ld": r"\bld2412::",
    "ld2410": r"\bld2410\b",
    "tmf882x": r"TMF882X",
    "tofsense": r"(?i)tofsense",
}

# Left-out things that are not one of the numbered modules (include/Features.h),
# so they are not in MODULE_SYMBOLS (that list is the one /config and the panel
# name): the boiler with the room thermostat and its ESP-NOW link, and the Deye
# inverter poller over Wi-Fi. A "without" flavor may list them like a module.
EXTRA_SYMBOLS: dict[str, str] = {
    "boiler": r"\bboiler[A-Z]|BoilerConfig|\bespNow[A-Z]|RoomThermostat|\bthermostat[A-Z]|OpenTherm",
    "deye_solarman": r"\bdeye::|\bsolarman::|DeyeSolarman|prepareDeyeSolarman|removeDeyeFromHomeAssistant"
                     r"|Sensor::publishDeyeState|Sensor::deyeSolarmanLoop",
    # The Onofre Motor (ONOFRE_MOTOR): its driver and its state machine.
    "motor": r"\bonofreMotor[A-Z]|\bmotorlogic::",
}

# What each flavor env carries. The base (Wi-Fi, MQTT, cloud, panel, OTA, ...)
# is not listed: it is in every image. "modules": the image carries these and
# nothing else (FEATURES_EXPLICIT). "without": a legacy env, which must leave
# these out and may carry anything else.
BASE_SYMBOL = r"\bConfigOnofre::"
IRRIGATION_SCHEDULER = r"Irrigation::startPendingZones\b"

FLAVORS: dict[str, dict[str, object]] = {
    "ESP8266-HAN_RELEASE": {
        "modules": {"han"},
        # The HAN reader itself, so an empty symbol table can never pass.
        "required": [r"ModbusMaster::", r"hanpace::"],
    },
    # OnOfre, the generic ESP8266: relays, KNX, the sensors this chip runs and
    # the LD2420 / LD2412 radars. Not the HAN reader, the OLED, the PZEM (that
    # is ESP8266-PZEM), the scheduler, LD2410, TMF882x or TOFSense
    # (Bruno, 16 Dec 2026).
    "ESP8266_RELEASE": {
        "modules": set(MODULE_SYMBOLS) - {"han", "oled", "irrigation", "pzem",
                                          "ld2410", "tmf882x", "tofsense"},
        "required": [r"\bActuator::", r"ESPKNXIP::"],
    },
    # OnOfre PZEM: relays, the meter and its OLED. Nothing else.
    "ESP8266-PZEM_RELEASE": {
        "modules": {"actuators", "pzem", "oled"},
        "required": [r"\bActuator::", r"PZEM004T", r"Adafruit_SSD1306"],
    },
    # The OnOfre Rega is the one image that runs the scheduler.
    "ESP32C6_IRRIGATION": {
        "without": set(),
        "required": [IRRIGATION_SCHEDULER],
    },
}
# M5Stack Unit C6L: base + water meter (Bruno, 11 Dec 2026).
FLAVORS["ESP32C6_UNITC6L_WATER"] = {
    "modules": {"water_meter"},
    "required": [r"Sensor::ldcWater", r"unitc6l::displayLoop"],
}
FLAVORS["ESP32C6_UNITC6L_WATER_DEBUG"] = FLAVORS["ESP32C6_UNITC6L_WATER"]
FLAVORS["ESP8266-HAN_DEBUG"] = FLAVORS["ESP8266-HAN_RELEASE"]
FLAVORS["ESP8266_TEST"] = FLAVORS["ESP8266_RELEASE"]
FLAVORS["ESP8266_DEBUG"] = FLAVORS["ESP8266_RELEASE"]
FLAVORS["ESP8266-PZEM_DEBUG"] = FLAVORS["ESP8266-PZEM_RELEASE"]
FLAVORS["ESP32C6_IRRIGATION_DEBUG"] = FLAVORS["ESP32C6_IRRIGATION"]

# Every other ESP32-family image: the garden valves are plain relays there and
# the irrigation scheduler is left out.
WITHOUT_IRRIGATION = (
    "ESP32_RELEASE", "ESP32_TEST", "ESP32_DEBUG", "ESP32_4M_RELEASE", "ESP32_4M_DEBUG",
    "ESP32C3_HAN", "ESP32C3_LED_RELEASE", "ESP32C3_LED_DEBUG",
    "ESP32C6_NANO_TOFSENSE_DEBUG", "ESP32C6_DEYE_BLE_BENCH", "ESP32C6_DEYE_8M",
    "ESP32C6_EASYHAN_RELEASE",
)
for _env in WITHOUT_IRRIGATION:
    FLAVORS[_env] = {"without": {"irrigation", "motor"}, "required": [BASE_SYMBOL]}

# BTF-Lighting SP803E: an LED-strip controller. Besides the scheduler it leaves
# out the boiler and thermostat, every sensor driver with its libraries, the PZEM
# and its OLED, and the Deye poller (Bruno, 15 Dec 2026). It must still carry the
# strip, its music-reactive effects and the base.
FLAVORS["ESP32_SP803E_RELEASE"] = {
    "without": {"irrigation", "sensors_basic", "sensors_i2c", "presence_ld", "ld2410", "tmf882x",
                "water_meter", "tofsense", "pzem", "oled", "boiler", "deye_solarman", "motor"},
    "required": [BASE_SYMBOL, r"\bledStripSetup\b", r"\baudio::Analyzer::"],
}

# Onofre Caldeira / Termóstato: the boiler, the room thermostat, the Deye poller
# over Wi-Fi (Bruno, 16 Dec 2026) and the base, without the scheduler, the
# radars, the time-of-flight sensors, the water meter, the PZEM and its OLED
# (Bruno, 15 Dec 2026).
FLAVORS["ESP32_BOILER_RELEASE"] = {
    "without": {"irrigation", "presence_ld", "ld2410", "tmf882x", "water_meter", "tofsense", "pzem", "oled"},
    "required": [BASE_SYMBOL, r"\bboilerOnEspNowPacket\b", r"\bSensor::deyeSolarmanLoop\b"],
}


# Onofre Motor (Nuno Barradas's DC gate controller, 15 Dec 2026): the general
# 4 MB image plus the motor, without the boiler/thermostat and the scheduler.
FLAVORS["ESP32_MOTOR_RELEASE"] = {
    "without": {"irrigation", "boiler"},
    "required": [BASE_SYMBOL, r"\bonofreMotorLoop\b"],
}

def find_nm(elf: str) -> str:
    """The toolchain nm for an ELF's architecture, from the PlatformIO packages."""
    with open(elf, "rb") as handle:
        header = handle.read(20)
    machine = int.from_bytes(header[18:20], "little") if len(header) >= 20 else 0
    pattern = {94: "xtensa-*-elf-nm", 243: "riscv32-*-elf-nm"}.get(machine)
    if pattern:
        roots = [os.environ.get("PLATFORMIO_CORE_DIR", ""), os.path.expanduser("~/.platformio")]
        for root in filter(None, roots):
            found = sorted(glob.glob(os.path.join(root, "packages", "*", "bin", pattern)))
            if found:
                return found[0]
    return "nm"


def symbols(elf: str, nm: str) -> list[str]:
    result = subprocess.run([nm, "-C", elf], capture_output=True, text=True, check=False)
    if result.returncode != 0:
        raise SystemExit(f"{nm} failed on {elf}: {result.stderr.strip()}")
    names = []
    for line in result.stdout.splitlines():
        parts = line.split(None, 2)
        if len(parts) == 3:
            names.append(parts[2])
        elif len(parts) == 2:
            names.append(parts[1])
    return names


def check(env: str, names: list[str]) -> list[str]:
    """Problems found in an env's symbol list; empty when the image is right."""
    flavor = FLAVORS.get(env)
    if flavor is None:
        return []
    problems = []
    if "modules" in flavor:
        left_out = set(MODULE_SYMBOLS) - set(flavor["modules"])
    else:
        left_out = set(flavor["without"])
    for module, pattern in {**MODULE_SYMBOLS, **EXTRA_SYMBOLS}.items():
        if module not in left_out:
            continue
        found = sorted({name for name in names if re.search(pattern, name)})
        if found:
            shown = ", ".join(found[:5]) + (" ..." if len(found) > 5 else "")
            problems.append(f"module '{module}' is not in {env} but {len(found)} symbol(s) are: {shown}")
    for pattern in flavor["required"]:
        if not any(re.search(pattern, name) for name in names):
            problems.append(f"{env} must carry a symbol matching {pattern!r}, and none does")
    return problems


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--env", required=True)
    parser.add_argument("--elf", required=True)
    parser.add_argument("--nm", default="nm", help="the nm to use, or 'auto' to find the toolchain's")
    args = parser.parse_args(argv)
    if args.env not in FLAVORS:
        print(f"{args.env}: not a flavor env, nothing to check")
        return 0
    nm = find_nm(args.elf) if args.nm == "auto" else args.nm
    problems = check(args.env, symbols(args.elf, nm))
    for problem in problems:
        print(f"[FAIL] {problem}")
    if problems:
        return 1
    flavor = FLAVORS[args.env]
    if "modules" in flavor:
        print(f"[OK] {args.env}: only the modules {sorted(flavor['modules'])} besides the base")
    else:
        print(f"[OK] {args.env}: none of {sorted(flavor['without'])}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
