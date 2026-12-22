#!/usr/bin/env python3
"""Every sensor driver prepareNewFeature() accepts must also be created by it.

prepareNewFeature() (src/Templates.cpp) has two switches: the first whitelists
the drivers the panel may ask for, the second builds them. A driver in the first
and missing from the second passes every check and then falls to `default:
return 3`, which the panel shows as «tipo inválido» -- what happened to the
TOFSense up to 9.296.
"""

from __future__ import annotations

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parent.parent


def _function_body() -> str:
    source = (ROOT / "src" / "Templates.cpp").read_text(encoding="utf-8")
    start = source.index("int prepareNewFeature(String name")
    end = source.index("\n}\n", start)
    return source[start:end]


class NewFeatureDriversTest(unittest.TestCase):
    def test_every_accepted_driver_is_built(self) -> None:
        body = _function_body()
        first_start = body.index("switch (sensorDriver)")
        first_end = body.index("default:", first_start)
        accepted = set(re.findall(r"case SensorDriver::(\w+):", body[first_start:first_end]))
        second = body[body.index("switch (driverCode)"):]
        built = set(re.findall(r"case SensorDriver::(\w+):", second))
        self.assertIn("TOFSENSE", accepted)
        self.assertEqual(sorted(accepted - built), [], "accepted but never created")

    def test_tofsense_uses_the_pins_from_the_panel(self) -> None:
        body = _function_body()
        self.assertIn("case SensorDriver::TOFSENSE:\n            prepareTofSense(name, input1, input2);", body)


if __name__ == "__main__":
    unittest.main()
