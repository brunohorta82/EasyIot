#!/usr/bin/env python3
"""Tests for tools/size_report.py: the PR size budgets."""

from __future__ import annotations

import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import size_report  # noqa: E402


def entry(env: str, image: int, slot: int, kind: str, ram: int = 50_000) -> dict:
    return {"env": env, "image": image, "slot": slot, "slot_kind": kind, "ram": ram}


class SizeReportBudgets(unittest.TestCase):
    def test_matrix_follows_the_release_workflow_and_keeps_both_esp8266(self) -> None:
        workflow = (ROOT / ".github" / "workflows" / "firmware-ota.yml").read_text()
        released = re.findall(r"-\s*\{\s*env:\s*([\w.-]+)", workflow)
        envs = [item["env"] for item in size_report.release_matrix()]
        self.assertEqual(envs[: len(released)], released)
        self.assertIn("ESP8266_RELEASE", envs)
        self.assertIn("ESP8266-HAN_RELEASE", envs)

    def test_ota_slot_fails_below_32k_and_warns_below_64k(self) -> None:
        slot = 1_835_008
        fail, _ = size_report.evaluate(entry("ESP32C6_WATER", slot - 30 * 1024, slot, "ota"), None)
        self.assertTrue(fail)
        fail, warn = size_report.evaluate(entry("ESP32C6_WATER", slot - 50 * 1024, slot, "ota"), None)
        self.assertEqual(fail, [])
        self.assertTrue(warn)
        fail, warn = size_report.evaluate(entry("ESP32C6_WATER", slot - 200 * 1024, slot, "ota"), None)
        self.assertEqual((fail, warn), ([], []))

    def test_an_image_larger_than_its_slot_fails(self) -> None:
        fail, _ = size_report.evaluate(entry("ESP32C6_IRRIGATION", 1_835_700, 1_835_008, "ota"), None)
        self.assertIn("larger than its slot", fail[0])

    def test_large_slots_use_their_own_budget(self) -> None:
        slot = 3_342_336
        fail, _ = size_report.evaluate(entry("ESP32_RELEASE", slot - 200 * 1024, slot, "large"), None)
        self.assertTrue(fail)

    def test_esp8266_ram_must_not_grow_but_tight_headroom_only_warns(self) -> None:
        base = entry("ESP8266_RELEASE", 812_000, 1_044_464, "esp8266", ram=49_792)
        fail, warn = size_report.evaluate(dict(base), base)
        self.assertEqual(fail, [])
        self.assertTrue(any("RAM headroom" in w for w in warn))
        grown = dict(base, ram=49_800)
        fail, _ = size_report.evaluate(grown, base)
        self.assertTrue(any("must not grow" in f for f in fail))
        shrunk = dict(base, ram=49_700)
        fail, _ = size_report.evaluate(shrunk, base)
        self.assertEqual(fail, [])

    def test_esp8266_ram_over_the_limit_fails_even_without_a_base(self) -> None:
        fail, _ = size_report.evaluate(entry("ESP8266_RELEASE", 812_000, 1_044_464, "esp8266", 50_001), None)
        self.assertTrue(any("over the" in f for f in fail))

    def test_a_missing_head_build_fails_the_report(self) -> None:
        _, failed = size_report.build_report(["ESP32_RELEASE"], {}, {}, "master")
        self.assertTrue(failed)

    def test_measure_reads_pio_ram_and_esp8266_sketch_limit(self) -> None:
        log = (
            "RAM:   [======    ]  60.8% (used 49792 bytes from 81920 bytes)\n"
            "Flash: [========  ]  77.4% (used 807937 bytes from 1044464 bytes)\n"
        )
        self.assertEqual(size_report.RAM_LINE.findall(log), [("49792", "81920")])
        self.assertEqual(size_report.FLASH_LINE.findall(log)[0][1], "1044464")


if __name__ == "__main__":
    unittest.main()
