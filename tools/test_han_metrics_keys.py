#!/usr/bin/env python3
"""The HAN reading's JSON keys must be the ones Home Assistant is told to read.

Load-profile columns are published as lp* (Wh or varh). The old fixed-layout
keys are not published, and discovery must not ask for them.
"""

from __future__ import annotations

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parent.parent
SENSORS = (ROOT / "src" / "Sensors.cpp").read_text()
DISCOVERY = (ROOT / "src" / "HomeAssistantMqttDiscovery.cpp").read_text()


def case_block(source: str, label: str) -> str:
    """The text of one top-level `case` of a driver switch, up to the next one."""
    start = source.index(f"\n  case {label}:")
    following = re.search(r"\n {2,3}(case \w+:|default:)", source[start + 1:])
    return source[start:start + 1 + following.start()] if following else source[start:]


# The meter's fields are written by hanpace::render() (include/HanPace.h); the
# board's own (status, errorCount, signal, comm...) by the reader in Sensors.cpp.
PACE = (ROOT / "include" / "HanPace.h").read_text()
PROFILE = (ROOT / "include" / "HanLoadProfile.h").read_text()
# Column names are chosen in key(), not written as obj["lpImport"].
PUBLISHED = set(re.findall(r'obj\["([^"]+)"\]', case_block(SENSORS, "HAN") + PACE))
PUBLISHED.update(re.findall(r'return "([^"]+)"', PROFILE[PROFILE.index("inline const char *key("):]))
READ_BY_HA = set(re.findall(r"value_json\.(\w+)", case_block(DISCOVERY, "HAN")))


class HanMetricsKeysTests(unittest.TestCase):
    def test_every_key_is_a_plain_identifier(self) -> None:
        bad = sorted(k for k in PUBLISHED if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", k))
        self.assertEqual(bad, [], "HAN keys that templates cannot address")

    def test_home_assistant_reads_only_published_keys(self) -> None:
        self.assertTrue(READ_BY_HA, "no HAN discovery templates found")
        missing = sorted(READ_BY_HA - PUBLISHED)
        self.assertEqual(missing, [], "HA entities that would never get a value")

    def test_load_profile_keys_are_prefixed_and_discoverable(self) -> None:
        for key in ("lpDate", "lpGmt", "lpAmr", "lpImport", "lpExport", "lpReactiveRi", "lpReactiveRc",
                    "lpReactiveRiNeg", "lpReactiveRcNeg", "lpVoltage", "lpVoltageL1", "lpIds"):
            self.assertIn(key, PUBLISHED)
        retired = {"dateProfile", "amr", "activeEnergyImport", "reactiveEnergyRC", "reactiveEnergyRI",
                   "activeEnergyExport"}
        self.assertTrue(retired.isdisjoint(PUBLISHED))
        han = case_block(DISCOVERY, "HAN")
        for key in retired:
            self.assertNotIn(f"value_json.{key}", han)
        table = han[han.index("static const LpSensor"):han.index("for (const LpSensor")]
        self.assertIn('"Wh"', table)
        self.assertIn('"varh"', table)
        self.assertIn('"V"', table)
        self.assertNotIn("kWh", table)
        self.assertNotIn("energy", table)
        loop = han[han.index("for (const LpSensor"):han.index('object["name"] = "Signal"')]
        self.assertIn('object["stat_cla"] = "measurement"', loop)
        self.assertIn('object.remove("dev_cla")', loop)
        self.assertIn("value_json.lpImport", han)
        self.assertIn("value_json.lpVoltage", han)


if __name__ == "__main__":
    unittest.main()
