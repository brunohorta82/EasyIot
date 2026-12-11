#!/usr/bin/env python3
"""Prove from the linked ELF that a flavor image carries only its modules.

An env built with FEATURES_EXPLICIT (include/Features.h) names the modules it
carries; everything else must be absent from the image, not merely unused.
This reads the ELF's symbol table with nm and fails when a symbol of a module
the flavor leaves out is linked in, or when a symbol the flavor must have is
missing (which also catches an nm that printed nothing).

tools/post_extra_script.py runs it after every build of a listed env, so the
firmware size workflow, which builds them on every pull request, runs it too.

    python3 tools/check_flavor_symbols.py --env ESP8266-HAN_RELEASE \\
        --elf .pio/build/ESP8266-HAN_RELEASE/firmware.elf --nm xtensa-lx106-elf-nm
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys

# Symbols of each optional module, matched against demangled names.
MODULE_SYMBOLS: dict[str, str] = {
    "actuators": r"\bActuator::|\bShutters\b|Button2|actuatoresCallback|createHaSwitch",
    "knx": r"(?i)knx",
    "pzem": r"(?i)pzem",
    "irrigation": r"\bIrrigationProgram\b|Irrigation::(startPendingZones|raining|closeActiveZones|zoneCountdown)\b",
    "oled": r"Adafruit_SSD1306|Adafruit_GFX",
    "sensors_basic": r"\bDHT::|DallasTemperature|\bOneWire\b|\bNewPing\b",
    "sensors_i2c": r"\bLTR303\b|\bltr303::",
    "water_meter": r"Sensor::ldcWater",
    "presence_ld": r"\bld2412::",
    "ld2410": r"\bld2410\b",
    "tmf882x": r"TMF882X",
    "tofsense": r"(?i)tofsense",
}

# What each flavor env carries. The base (Wi-Fi, MQTT, cloud, panel, OTA, ...)
# is not listed: it is in every image.
FLAVORS: dict[str, dict[str, object]] = {
    "ESP8266-HAN_RELEASE": {
        "modules": {"han"},
        # The HAN reader itself, so an empty symbol table can never pass.
        "required": [r"ModbusMaster::", r"hanpace::"],
    },
}
FLAVORS["ESP8266-HAN_DEBUG"] = FLAVORS["ESP8266-HAN_RELEASE"]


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
    carried = flavor["modules"]
    for module, pattern in MODULE_SYMBOLS.items():
        if module in carried:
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
    parser.add_argument("--nm", default="nm")
    args = parser.parse_args(argv)
    if args.env not in FLAVORS:
        print(f"{args.env}: not a flavor env, nothing to check")
        return 0
    problems = check(args.env, symbols(args.elf, args.nm))
    for problem in problems:
        print(f"[FAIL] {problem}")
    if problems:
        return 1
    print(f"[OK] {args.env}: only the modules {sorted(FLAVORS[args.env]['modules'])} besides the base")
    return 0


if __name__ == "__main__":
    sys.exit(main())
