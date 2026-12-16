#!/usr/bin/env python3
"""Build the firmware's payload code on the host and print its output.

Compiles the real sources against host stubs, adds a few functions sliced
verbatim out of files too hardware-bound to build whole, links them with
harness.cpp, and gives every other referenced-but-uncalled function an
aborting stand-in generated from the objects' undefined symbols.

Usage: build.py <firmware-root> <arduinojson-src> <workdir>
"""
from __future__ import annotations

import json
import platform
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent

# The ESP8266_RELEASE flavour (platformio.ini [ESP8266] + [flavor_esp8266]),
# minus what only matters to a build for the board. VERSION is fixed so a
# version bump does not change the expected output. ONOFRE_FLAVOR_LABEL is the
# release env's label; the OTA id stays the chip default "ESP8266".
DEFINES = [
    "ESP8266", "ARDUINO_ARCH_ESP8266", 'VERSION="golden"', "CONFIG_LANG_PT",
    "MQTT_MAX_PACKET_SIZE=1000", "ARDUINOJSON_ENABLE_INFINITY=1", 'NTP_SERVER="pt.pool.ntp.org"',
    'TZ_INFO="WET0"', "ATOMIC_FS_UPDATE", "USE_ASYNC_UDP", "WEB_SECURE_ON", 'REALM="onofre"',
    "LEGACY_PROVISON", "SKIP_HTML_CONVERT", "MAX_CALLBACK_ASSIGNMENTS=48",
    "DYNAMIC_JSON_DOCUMENT_SIZE=2048", "ARDUINOJSON_POOL_CAPACITY=32",
    "ARDUINOJSON_ENABLE_PROGMEM=1", "ARDUINOJSON_ENABLE_ARDUINO_STRING=1",
    "FEATURES_EXPLICIT", "WITH_ACTUATORS", "WITH_KNX", "WITH_SENSORS_BASIC",
    "WITH_SENSORS_I2C", "WITH_PRESENCE_LD", "WITH_WATER_METER",
    'ONOFRE_FLAVOR_LABEL="OnOfre"',
]

# Built whole.
SOURCES = ["ConfigOnofre.cpp", "HomeAssistantMqttDiscovery.cpp", "Actuatores.cpp", "Irrigation.cpp",
           "LedStrip.cpp", "FeatureTopic.cpp"]

# Sliced: (file, includes for the slice, function signatures to copy verbatim).
SLICES = [
    ("Sensors.cpp", ['"Sensors.h"', '"ConfigOnofre.h"'],
     ["FeatureTopic Sensor::readTopic()", "FeatureTopic Sensor::cloudIOreadTopic()"],
     "extern ConfigOnofre config;"),
    ("WebServer.cpp", ['"WebServer.h"'], ["void otaStatusJson(JsonVariant &root)"], ""),
]


def compiler() -> str:
    for name in ("clang++", "g++", "c++"):
        if shutil.which(name):
            return name
    raise SystemExit("no host C++ compiler")


def function_body(source: str, signature: str) -> str:
    start = source.index("\n" + signature) + 1
    depth = 0
    for i in range(source.index("{", start), len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start:i + 1] + "\n"
    raise ValueError(f"unbalanced braces after {signature}")


def run(cmd: list[str]) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, text=True, capture_output=True)


def main(root: Path, arduinojson: Path, work: Path) -> int:
    cxx = compiler()
    work.mkdir(parents=True, exist_ok=True)
    flags = ["-std=gnu++17", "-O0", "-w", "-fno-exceptions", "-Wno-builtin-macro-redefined",
             '-D__DATE__="Jan  1 2026"', '-D__TIME__="00:00:00"'] + ["-D" + d for d in DEFINES] + [
        "-I", str(HERE / "stubs"), "-I", str(root / "include"), "-I", str(root / "src"),
        "-I", str(arduinojson)]

    units = [root / "src" / name for name in SOURCES]
    for name, includes, signatures, extra in SLICES:
        source = (root / "src" / name).read_text(encoding="utf-8")
        text = '#include "Features.h"\n' + "".join(f"#include {i}\n" for i in includes) + extra + "\n"
        text += "".join(function_body(source, s) for s in signatures)
        unit = work / f"slice_{name}"
        unit.write_text(text, encoding="utf-8")
        units.append(unit)
    units.append(HERE / "harness.cpp")

    objects = []
    for unit in units:
        obj = work / (unit.stem + ".o")
        result = run([cxx, *flags, "-c", str(unit), "-o", str(obj)])
        if result.returncode != 0:
            sys.stderr.write(result.stderr)
            return 2
        objects.append(obj)

    # Every symbol the objects use but do not define, minus the C and C++
    # runtime: those are the functions the payload code never reaches.
    undefined, defined = set(), set()
    for obj in objects:
        for line in run(["nm", str(obj)]).stdout.splitlines():
            parts = line.split()
            if len(parts) == 2 and parts[0] == "U":
                undefined.add(parts[1])
            elif len(parts) == 3 and parts[1] not in ("U", "u", "w", "v"):
                defined.add(parts[2])
    mangled = sorted(s for s in undefined - defined if re.match(r"_{1,2}Z", s))
    names = run(["c++filt"] + [s[1:] if platform.system() == "Darwin" else s for s in mangled]).stdout.splitlines() \
        if mangled else []
    stubs = []
    data = []
    for symbol, name in zip(mangled, names):
        if name.startswith(("std::", "operator new", "operator delete", "__cxxabiv1", "__gnu_cxx", "typeinfo for std",
                            "vtable for std", "vtable for __cxxabiv1", "typeinfo for __cxxabiv1")):
            continue
        (stubs if "(" in name else data).append((symbol, name))
    lines = ["#include <stdio.h>", "#include <stdlib.h>"]
    for i, (symbol, name) in enumerate(stubs):
        # nm prints the symbol as stored; an asm label is taken verbatim.
        lines.append(f'void hs_f{i}(void) __asm__("{symbol}");')
        lines.append(f'void hs_f{i}(void) {{ fprintf(stderr, "host stub reached: %s\\n", {json.dumps(name)}); abort(); }}')
    for i, (symbol, name) in enumerate(data):
        lines.append(f'__attribute__((aligned(16))) char hs_d{i}[512] __asm__("{symbol}");')
    (work / "autostubs.c").write_text("\n".join(lines) + "\n", encoding="utf-8")
    (work / "autostubs.txt").write_text("".join(f"{n}\n" for _, n in stubs + data), encoding="utf-8")
    cc = "clang" if shutil.which("clang") else "gcc"
    result = run([cc, "-c", "-w", str(work / "autostubs.c"), "-o", str(work / "autostubs.o")])
    if result.returncode != 0:
        sys.stderr.write(result.stderr)
        return 2
    binary = work / "payloads"
    result = run([cxx, *[str(o) for o in objects], str(work / "autostubs.o"), "-o", str(binary)])
    if result.returncode != 0:
        sys.stderr.write(result.stderr)
        return 2
    result = subprocess.run([str(binary)], text=True, capture_output=True)
    sys.stdout.write(result.stdout)
    if result.returncode != 0:
        sys.stderr.write(result.stderr)
        return 3
    return 0


if __name__ == "__main__":
    sys.exit(main(Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])))
