#!/usr/bin/env python3
"""The HAN reading's JSON keys must be the ones Home Assistant is told to read.

Two keys went out as "reactiveEnergyRI)" and "activeEnergyExport)" while the
discovery templates read value_json.reactiveEnergyRI and
value_json.activeEnergyExport, so those two entities never got a value.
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
PUBLISHED = set(re.findall(r'obj\["([^"]+)"\]', case_block(SENSORS, "HAN") + PACE))
READ_BY_HA = set(re.findall(r"value_json\.(\w+)", case_block(DISCOVERY, "HAN")))


class HanMetricsKeysTests(unittest.TestCase):
    def test_every_key_is_a_plain_identifier(self) -> None:
        bad = sorted(k for k in PUBLISHED if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", k))
        self.assertEqual(bad, [], "HAN keys that templates cannot address")

    def test_home_assistant_reads_only_published_keys(self) -> None:
        self.assertTrue(READ_BY_HA, "no HAN discovery templates found")
        missing = sorted(READ_BY_HA - PUBLISHED)
        self.assertEqual(missing, [], "HA entities that would never get a value")

    def test_the_two_energy_registers_are_published(self) -> None:
        self.assertIn("reactiveEnergyRI", PUBLISHED)
        self.assertIn("activeEnergyExport", PUBLISHED)


if __name__ == "__main__":
    unittest.main()
