#!/usr/bin/env python3
"""Source contracts for the strip's preset slots and length commands.

The apps clear a preset slot with {"clearPreset": N} and set the length with
{"leds": N} (or {"ledCount": N}). These pin what applyCommand does with them.
"""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CPP = (ROOT / "src/LedStrip.cpp").read_text(encoding="utf-8")


def function(name: str) -> str:
    start = CPP.index(name)
    body = CPP[start:]
    depth = 0
    for i, ch in enumerate(body):
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return body[: i + 1]
    raise AssertionError(name + " has no body")


class ClearPreset(unittest.TestCase):
    def test_slot_goes_back_to_free_with_its_default_name(self) -> None:
        body = function("void clearPreset(uint8_t slot)")
        self.assertIn("if (slot < 1 || slot > kPresetCount) return;", body)
        self.assertIn("p.occupied = false;", body)
        self.assertIn('snprintf(p.name, sizeof(p.name), "Preset %u", (unsigned)slot);', body)
        # The factory look of a free slot, as in kPresets[].
        for field in ("p.brightness = 220;", "p.effect = 0;", "p.palette = 0;",
                      "p.color = led::RGB(255, 160, 60);", "p.speed = 128;", "p.intensity = 128;"):
            self.assertIn(field, body)

    def test_active_and_boot_slot_are_forgotten_and_state_published(self) -> None:
        body = function("void clearPreset(uint8_t slot)")
        self.assertIn("if (activePresetSlot == slot) activePresetSlot = 0;", body)
        self.assertIn("if (st.bootPreset == slot) st.bootPreset = 0;", body)
        self.assertIn("savePresets();", body)
        self.assertIn("needsPublish = true;", body)
        self.assertIn("needsDiscovery = true;", body)

    def test_command_is_parsed_and_range_checked(self) -> None:
        apply = function("void applyCommand(const char *payload)")
        self.assertIn('doc["clearPreset"].is<int>()', apply)
        block = apply.split('doc["clearPreset"].is<int>()', 1)[1][:400]
        self.assertIn("slot >= 1 && slot <= kPresetCount", block)
        self.assertIn("clearPreset((uint8_t)slot);", block)

    def test_free_slot_reads_empty_in_the_state(self) -> None:
        # presets[] carries "" for a slot that is not occupied: that is what the apps show as free.
        self.assertIn('names.add(kPresets[i].occupied ? kPresets[i].name : "");', CPP)


class StripLength(unittest.TestCase):
    def test_led_count_alias_feeds_leds(self) -> None:
        apply = function("void applyCommand(const char *payload)")
        alias = apply.index('doc["ledCount"].is<int>()')
        self.assertLess(alias, apply.index('doc["setupDone"].is<bool>()'))
        self.assertIn('doc["leds"] = (int)doc["ledCount"];', apply)

    def test_leds_is_clamped_saved_and_refits_segments(self) -> None:
        apply = function("void applyCommand(const char *payload)")
        self.assertIn('applyCount((uint16_t)constrain((int)doc["leds"], 1, LED_STRIP_MAX));', apply)
        self.assertRegex(apply, r'if \(doc\["leds"\]\.is<int>\(\) \|\| doc\["segments"\]')
        count = function("void applyCount(uint16_t n)")
        self.assertIn("rebuildBus();", count)
        self.assertIn("fitSegments();", count)
        self.assertIn("rebuildEngines();", count)
        self.assertIn('doc["leds"] = st.count;', CPP)


if __name__ == "__main__":
    unittest.main()
