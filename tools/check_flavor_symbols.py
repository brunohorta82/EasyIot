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
    # The Bluetooth reader (DEYE_BLE_SUPPORT). It shares the Wi-Fi poller's
    # types, so an image that names NO_DEYE_SOLARMAN cannot carry it either.
    "deye_ble": r"\bdeyeble::|Sensor::deyeBleLoop",
    # The Onofre Motor (ONOFRE_MOTOR): its driver and its state machine.
    "motor": r"\bonofreMotor[A-Z]|\bmotorlogic::",
    # The addressable strip, and the SHT4x the HAN boards no longer carry.
    "led": r"\bledStrip[A-Za-z]|NeoPixelBus",
    "sht4x": r"SensirionI2cSht4x",
    # Unit C6L display and parked LoRa radio. The NanoC6 water image must not
    # carry them.
    "unit_c6l": r"unitc6l::",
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
        "without": {"sht4x"},
        # The HAN reader itself, so an empty symbol table can never pass.
        "required": [r"ModbusMaster::", r"hanpace::"],
    },
    # OnOfre, the generic ESP8266: relays, KNX and the sensors this chip runs.
    # Not the HAN reader, the OLED, the PZEM (that is ESP8266-PZEM), the
    # scheduler, or the drivers this chip refuses (Bruno, 16 Dec 2026).
    "ESP8266_RELEASE": {
        "modules": set(MODULE_SYMBOLS) - {"han", "oled", "irrigation", "pzem", "presence_ld", "ld2410",
                                          "tmf882x", "tofsense"},
        "required": [r"\bActuator::", r"ESPKNXIP::"],
    },
    # OnOfre PZEM: relays, KNX, the meter and its OLED.
    "ESP8266-PZEM_RELEASE": {
        "modules": {"actuators", "knx", "pzem", "oled"},
        "without": {"sht4x"},
        "required": [r"\bActuator::", r"ESPKNXIP::", r"PZEM004T", r"Adafruit_SSD1306"],
    },
    # OnOfre Garden is the only image with the scheduler and leaves energy out: the PZEM, its OLED, and both Deye readers. The
    # Bluetooth reader was never in this image (Bruno, 16 Dec 2026).
    "ESP32C6_IRRIGATION": {
        "without": {"han", "pzem", "oled", "deye_solarman", "deye_ble"},
        "required": [IRRIGATION_SCHEDULER, r"\bActuator::", r"ESPKNXIP::"],
    },
}
# Water images read the meter only (Bruno, 16 Dec 2026). The Deye Wi-Fi poller
# is otherwise on for every ESP32, FEATURES_EXPLICIT included.
_WATER_ONLY = {"deye_solarman", "deye_ble", "boiler", "led", "motor", "sht4x"}
# M5Stack Unit C6L: base + water meter, plus the board's own display.
FLAVORS["ESP32C6_UNITC6L_WATER"] = {
    "modules": {"water_meter"},
    "without": set(_WATER_ONLY),
    "required": [r"Sensor::ldcWater", r"unitc6l::displayLoop"],
}
FLAVORS["ESP32C6_UNITC6L_WATER_DEBUG"] = FLAVORS["ESP32C6_UNITC6L_WATER"]
# M5Stack NanoC6: the same water-meter flavor, without the Unit C6L display
# and LoRa radio.
FLAVORS["ESP32C6_NANO_WATER"] = {
    "modules": {"water_meter"},
    "without": set(_WATER_ONLY) | {"unit_c6l"},
    "required": [r"Sensor::ldcWater"],
}
FLAVORS["ESP8266-HAN_DEBUG"] = FLAVORS["ESP8266-HAN_RELEASE"]
FLAVORS["ESP8266_TEST"] = FLAVORS["ESP8266_RELEASE"]
FLAVORS["ESP8266_DEBUG"] = FLAVORS["ESP8266_RELEASE"]
FLAVORS["ESP8266-PZEM_DEBUG"] = FLAVORS["ESP8266-PZEM_RELEASE"]
FLAVORS["ESP32C6_IRRIGATION_DEBUG"] = FLAVORS["ESP32C6_IRRIGATION"]
# The generic 8 MB ESP32 carries the scheduler and, as before, no motor.
FLAVORS["ESP32_RELEASE"] = {
    "without": {"irrigation", "motor", "han"},
    "required": [BASE_SYMBOL],
}
FLAVORS["ESP32_TEST"] = FLAVORS["ESP32_RELEASE"]
FLAVORS["ESP32_DEBUG"] = FLAVORS["ESP32_RELEASE"]
# OnOfre C6: the same modules as the generic 8 MB image (no scheduler), on a 16 MB C6, plus
# Bluetooth provisioning (not a symbol of its own). The strip, the boiler and
# the Deye Bluetooth reader are opt-in flags, so the required symbols demand them.
FLAVORS["ESP32C6_RELEASE"] = {
    "without": {"irrigation", "motor", "han"},
    "required": [BASE_SYMBOL, r"\bdeyeBleLoop\b|deyeble::",
                 r"\bledStripSetup\b", r"\bboilerOnEspNowPacket\b"],
}
# OnOfre C6 (8 MB): the same image on the 8 MB layout.
FLAVORS["ESP32C6_8M_RELEASE"] = FLAVORS["ESP32C6_RELEASE"]

# Every other ESP32-family image: the garden valves are plain relays there and
# the irrigation scheduler is left out. Images with their own entry below are
# not in this list.
WITHOUT_IRRIGATION = (
    "ESP32_4M_RELEASE", "ESP32_4M_DEBUG",
    "ESP32C6_NANO_TOFSENSE_DEBUG", "ESP32C6_DEYE_BLE_BENCH", "ESP32C6_SEN0676_DEBUG",
)
for _env in WITHOUT_IRRIGATION:
    FLAVORS[_env] = {"without": {"irrigation", "motor", "han"}, "required": [BASE_SYMBOL]}
# OnOfre 32 (4 MB): the generic 4 MB release without energy (Bruno, 16 Dec 2026).
# The debug env keeps those drivers, so it stays in WITHOUT_IRRIGATION only.
# The strip and the boiler logic stay; their symbols are what proves it.
FLAVORS["ESP32_4M_RELEASE"] = {
    "without": {"irrigation", "motor", "han", "pzem", "oled", "deye_solarman"},
    "required": [BASE_SYMBOL, r"\bledStripSetup\b", r"\bboilerOnEspNowPacket\b", r"\bActuator::"],
}

# OnOfre C3: the OnOfre 32 (4 MB) functions on an ESP32-C3. The strip and the boiler logic
# stay (their symbols prove it); no energy, no scheduler, no motor, no HAN.
FLAVORS["ESP32C3_ONOFRE_RELEASE"] = {
    "without": {"irrigation", "motor", "han", "pzem", "oled", "deye_solarman"},
    "required": [BASE_SYMBOL, r"\bledStripSetup\b", r"\bboilerOnEspNowPacket\b", r"\bActuator::"],
}

# A HAN image: the reader and, on ESP32, Bluetooth setup. No strip, no SHT4x,
# no energy poller, no boiler.
_HAN_ONLY = {
    "modules": {"han"},
    "without": {"led", "deye_solarman", "sht4x", "boiler"},
    "required": [r"ModbusMaster::", r"hanpace::"],
}
# C3 OnOfre Han: HAN_MODE keeps the OTA variant ESP32-C3-HAN.
FLAVORS["ESP32C3_HAN"] = {
    **_HAN_ONLY,
    "required": [r"ModbusMaster::", r"hanpace::", r"beginProvision"],
}
# EasyHAN and the 16 MB C6 OnOfre Han: the same functions, Bluetooth setup.
# EasyHAN's pins and status LED are the board's; the symbol check cannot see that.
FLAVORS["ESP32C6_EASYHAN_RELEASE"] = FLAVORS["ESP32C3_HAN"]
FLAVORS["ESP32C6_HAN_RELEASE"] = FLAVORS["ESP32C3_HAN"]

# BTF-Lighting SP803E: an LED-strip controller. Besides the scheduler it leaves
# out the boiler and thermostat, every sensor driver with its libraries, the PZEM
# and its OLED, and the Deye poller (Bruno, 15 Dec 2026). It must still carry the
# strip, its music-reactive effects and the base.
FLAVORS["ESP32_SP803E_RELEASE"] = {
    "without": {"irrigation", "sensors_basic", "sensors_i2c", "presence_ld", "ld2410", "tmf882x",
                "water_meter", "tofsense", "pzem", "oled", "boiler", "deye_solarman", "motor", "han"},
    "required": [BASE_SYMBOL, r"\bledStripSetup\b", r"\baudio::Analyzer::"],
}

# OnOfre Climate: the boiler, the room thermostat and the base, without energy
# (PZEM, OLED, the Deye poller), the scheduler and the valves' companions that
# were already out (Bruno, 16 Dec 2026). The C6 image is the same set.
_CLIMATE = {
    "without": {"irrigation", "presence_ld", "ld2410", "tmf882x", "water_meter", "tofsense", "pzem",
                "oled", "han", "deye_solarman", "led", "motor"},
    "required": [BASE_SYMBOL, r"\bboilerOnEspNowPacket\b", r"\bActuator::", r"ESPKNXIP::"],
}
FLAVORS["ESP32_BOILER_RELEASE"] = _CLIMATE
FLAVORS["ESP32C6_CLIMATE_RELEASE"] = _CLIMATE
# Same modules on an ESP32-PICO with 8 MB (ESP32-PICO-8M-HEAT).
FLAVORS["ESP32_PICO_8M_HEAT_RELEASE"] = _CLIMATE

# OnOfre PZEM on an ESP32-PICO with 8 MB: the functions of the ESP8266 OnOfre PZEM
# (relays, KNX, the PZEM and its OLED) and nothing else (Bruno, 16 Dec 2026).
FLAVORS["ESP32_PICO_8M_PZEM_RELEASE"] = {
    "without": {"irrigation", "motor", "han", "led", "boiler", "deye_solarman", "deye_ble",
                "sensors_basic", "sensors_i2c", "presence_ld", "ld2410", "tmf882x", "water_meter",
                "tofsense", "sht4x"},
    "required": [BASE_SYMBOL, r"\bActuator::", r"ESPKNXIP::", r"PZEM004T", r"Adafruit_SSD1306"],
}

# Onofre Motor: the motor, KNX, relays and buttons. No energy, sensors, climate,
# LED strip or irrigation scheduler (Bruno, 16 Dec 2026).
FLAVORS["ESP32_MOTOR_RELEASE"] = {
    "modules": {"actuators", "knx"},
    "without": {"led", "boiler", "deye_solarman", "sht4x"},
    "required": [BASE_SYMBOL, r"\bonofreMotorLoop\b", r"\bActuator::", r"ESPKNXIP::"],
}

# OnOfre AC (M5Stack ATOM Lite + Tail485): the base and the Samsung bus
# (read and control) only. No relays, KNX, sensors, energy, strip or boiler.
FLAVORS["ESP32_ATOM_AC_RELEASE"] = {
    "modules": set(),
    "without": {"led", "boiler", "deye_solarman", "sht4x", "motor"},
    "required": [BASE_SYMBOL, r"\bsamsungNasaLoop\b"],
}
# The same image on an M5Stack AtomS3 Lite (ESP32-S3), which also speaks Midea.
FLAVORS["ESP32S3_ATOM_AC_RELEASE"] = dict(
    FLAVORS["ESP32_ATOM_AC_RELEASE"],
    required=[BASE_SYMBOL, r"\bsamsungNasaLoop\b", r"\bmideaAcLoop\b"])
# OnOfre AC Midea: the Midea plug on an ESP32-C3 SuperMini.
FLAVORS["ESP32C3_AC_MIDEA_RELEASE"] = dict(FLAVORS["ESP32S3_ATOM_AC_RELEASE"])

# OnOfre LED (C3 and C6): relays, KNX and the strip. No energy, sensors or HAN.
# Valves have no symbol of their own; the scheduler, which needs them, is out.
# "led" stays out of "without": the required symbol is what demands the strip.
_LED = {
    "modules": {"actuators", "knx"},
    "without": {"boiler", "deye_solarman", "sht4x", "motor"},
    "required": [BASE_SYMBOL, r"\bledStripSetup\b", r"\bActuator::", r"ESPKNXIP::"],
}
FLAVORS["ESP32C3_LED_RELEASE"] = _LED
FLAVORS["ESP32C3_LED_DEBUG"] = _LED
FLAVORS["ESP32C6_LED_RELEASE"] = _LED

# OnOfre Bridge: KNX is back, both Deye readers stay, the scheduler does not.
# The PZEM is out, and the PZEM OLED stays out (Bruno, 16 Dec 2026).
FLAVORS["ESP32C6_DEYE_8M"] = {
    "without": {"irrigation", "motor", "han", "pzem", "oled"},
    "required": [BASE_SYMBOL, r"ESPKNXIP::", r"\bdeyeBleLoop\b|deyeble::",
                 r"Sensor::deyeSolarmanLoop"],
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
        left_out |= set(flavor.get("without", ()))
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
