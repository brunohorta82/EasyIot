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
# The per-phase keys go through HAN_KEY("...") so the ESP8266 keeps them in flash.
PUBLISHED.update(re.findall(r'obj\[HAN_KEY\("([^"]+)"\)\]', PACE))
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

    def test_esp8266_phase_entities_match_the_esp32_table(self) -> None:
        """The ESP8266 builds the per-phase entities from flash pieces; they must
        come out as the same keys the ESP32 table lists, and all must be published."""
        han = case_block(DISCOVERY, "HAN")
        table = set(re.findall(r'\{"((?:voltage|current|power|export|powerFactor)(?:L[123]|Total))"', han))
        self.assertEqual(len(table), 14, "the ESP32 table lists fourteen phase entities")
        block = han[han.index("hanMeterPhases() == 3", han.index("defined(ESP8266)")):]
        suffixes = {0: "L1", 1: "L2", 2: "L3", 3: "Total"}
        built = set()
        for key, mask in re.findall(r'key = PSTR\("(\w+)"\).*?phases = (0x[0-9A-Fa-f]+);', block):
            for bit, suffix in suffixes.items():
                if int(mask, 16) & (1 << bit):
                    built.add(key + suffix)
        self.assertEqual(built, table)
        self.assertTrue(built <= PUBLISHED, sorted(built - PUBLISHED))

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
        # The sensors are a flash table (name, id, unit, device class, key),
        # NUL separated; the template is built from the key.
        blob = han[han.index("kLpSensors[] PROGMEM"):]
        blob = blob[blob.index("=") + 1:blob.index(";")]
        fields = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', blob)).split("\\0")
        self.assertEqual(fields.pop(), "", "the table must end in a NUL")
        self.assertEqual(len(fields) % 5, 0, "each record is five fields")
        records = [fields[i:i + 5] for i in range(0, len(fields), 5)]
        self.assertEqual(len(records), 12)
        for name, uid, unit, device_class, key in records:
            self.assertTrue(name.startswith("LP "), name)
            self.assertRegex(uid, r"^lp[a-z0-9]+$")
            self.assertIn(unit, {"Wh", "varh", "V", ""})
            self.assertIn(device_class, {"voltage", ""})
            self.assertEqual(device_class == "voltage", unit == "V", name)
            self.assertIn(key, PUBLISHED, name)
        self.assertEqual(len({r[1] for r in records}), 12, "uniq_id prefixes must differ")
        self.assertNotIn("kWh", blob)
        self.assertNotIn("energy", blob)
        loop = han[han.index("while (pgm_read_byte(cursor)"):han.index('object["name"] = "Signal"')]
        self.assertIn('object["stat_cla"] = "measurement"', loop)
        self.assertIn('object.remove("dev_cla")', loop)
        self.assertIn('"{{value_json." + key + "}}"', loop)
        self.assertIn("lpImport", blob)
        self.assertIn("lpVoltage", blob)


if __name__ == "__main__":
    unittest.main()
