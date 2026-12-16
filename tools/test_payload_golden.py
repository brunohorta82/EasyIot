#!/usr/bin/env python3
"""The payloads the ESP8266 image builds stay byte-identical.

tools/payload_golden/build.py compiles the real payload code on the host
(src/ConfigOnofre.cpp, HomeAssistantMqttDiscovery.cpp and what they call) with
the ESP8266_RELEASE flags and the pinned ArduinoJson, runs it on a fixed
configuration with one feature of every kind the image supports, and prints:

  - GET /config, as the panel and as the cloud sync get it;
  - the backup (GET /backup);
  - the configuration file persist() writes;
  - a backup staged for restore (the transaction stageRestore() writes);
  - the device-wide MQTT topics (local and CloudIO);
  - every Home Assistant discovery message, topic and payload.

tools/payload_golden/expected.txt is that output captured on master before the
strings moved to flash (F(), PSTR(), FPSTR()). The host stubs keep the flash
types, so ArduinoJson and String take the same flash-string paths they take on
the board. A change that is meant to alter a payload updates expected.txt in
the same commit (`python3 tools/test_payload_golden.py --update`).

ArduinoJson is fetched at the version platformio.ini pins. Without network the
test is skipped locally and fails on CI.
"""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HARNESS = ROOT / "tools" / "payload_golden"
EXPECTED = HARNESS / "expected.txt"
ARDUINOJSON_URL = "https://github.com/bblanchon/ArduinoJson.git"


def _arduinojson_version() -> str:
    versions = set(re.findall(r"^\s*ArduinoJson@([0-9.]+)\s*$", (ROOT / "platformio.ini").read_text(encoding="utf-8"),
                              re.MULTILINE))
    if len(versions) != 1:
        raise AssertionError(f"expected one pinned ArduinoJson version in platformio.ini, found {versions}")
    return versions.pop()


def _fetch_arduinojson(into: Path) -> bool:
    tag = "v" + _arduinojson_version()
    try:
        subprocess.run(["git", "clone", "-q", "--depth", "1", "--branch", tag, ARDUINOJSON_URL, str(into)],
                       check=True, capture_output=True, timeout=180)
    except (OSError, subprocess.SubprocessError):
        return False
    return (into / "src" / "ArduinoJson.h").is_file()


def _payloads(work: Path) -> subprocess.CompletedProcess:
    library = work / "ArduinoJson"
    if not _fetch_arduinojson(library):
        return subprocess.CompletedProcess([], 77, "", "ArduinoJson could not be fetched")
    return subprocess.run([sys.executable, str(HARNESS / "build.py"), str(ROOT), str(library / "src"), str(work / "build")],
                          text=True, capture_output=True)


def _first_difference(expected: str, actual: str) -> str:
    for number, (a, b) in enumerate(zip(expected.splitlines(), actual.splitlines()), start=1):
        if a != b:
            column = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
            return (f"line {number}, column {column + 1}:\n  expected ...{a[max(0, column - 80):column + 80]}\n"
                    f"  actual   ...{b[max(0, column - 80):column + 80]}")
    return f"lengths differ: expected {len(expected)} bytes, actual {len(actual)} bytes"


class PayloadGolden(unittest.TestCase):
    def test_payloads_are_byte_identical(self) -> None:
        if not any(shutil.which(name) for name in ("clang++", "g++", "c++")):
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            result = _payloads(Path(tmp))
        if result.returncode == 77:
            if os.environ.get("CI"):
                self.fail(result.stderr)
            self.skipTest(result.stderr)
        self.assertEqual(result.returncode, 0, result.stderr[-4000:])
        expected = EXPECTED.read_text(encoding="utf-8")
        self.assertTrue(result.stdout == expected, _first_difference(expected, result.stdout))

    def test_expected_covers_every_payload(self) -> None:
        expected = EXPECTED.read_text(encoding="utf-8")
        sections = re.findall(r"^=== (.+)$", expected, re.MULTILINE)
        self.assertEqual(sections, ["GET /config (panel)", "GET /config (cloud)", "backup",
                                    "stored configuration", "Home Assistant discovery", "device topics",
                                    "staged restore (result 0)"])
        # One discovery message per feature and entity, all under homeassistant/.
        # OnOfre no longer discovers the PZEM or the radars, so this is lower
        # than the old general image (it was 50+ with those entities).
        configs = re.findall(r"^PUBLISH (homeassistant/\S+/config)$", expected, re.MULTILINE)
        self.assertGreaterEqual(len(configs), 30)
        # What OnOfre (ESP8266_RELEASE) still runs. The meter moved to ESP8266-PZEM;
        # the radars, TMF882x and TOFSense are not in this image.
        for driver in ("DHT_22", "DS18B20", "PIR", "LTR303", "SHT4X", "HCSR04", "LD2420", "LD2412", "LDC1612"):
            self.assertIn(f'"driver":"{driver}"', expected, driver)
        for driver in ("PZEM_004T_V03", "PZEM_004T_V01", "TMF882X", "LD2410", "TOFSENSE"):
            self.assertNotIn(f'"driver":"{driver}"', expected, driver)


if __name__ == "__main__":
    if sys.argv[1:] == ["--update"]:
        with tempfile.TemporaryDirectory() as tmp:
            outcome = _payloads(Path(tmp))
        if outcome.returncode != 0:
            sys.exit(outcome.stderr)
        EXPECTED.write_text(outcome.stdout, encoding="utf-8")
        print(f"wrote {EXPECTED.relative_to(ROOT)}")
    else:
        unittest.main()
