#!/usr/bin/env python3
"""flavorUi: which flavor screens panel v2 shows (and which flavor files it fetches).

GET /config and GET /api/info carry "flavorUi", names in tab order
(led, boiler, thermostat, irrigation, deye), from flavorUiMask(): a build made for
one flavor shows it from the first boot (empty state), a general build once the
flavor is configured.
"""

from __future__ import annotations

from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parent.parent
CONFIG = (ROOT / "src" / "ConfigOnofre.cpp").read_text(encoding="utf-8")
SETUP = (ROOT / "src" / "SetupPortal.cpp").read_text(encoding="utf-8")


class FlavorUiContract(unittest.TestCase):
    def test_in_config_and_info(self) -> None:
        self.assertIn('flavorUiJson(root[F("flavorUi")].to<JsonArray>(), flavorUiMask());', CONFIG)
        self.assertIn('flavorUiJson(doc[JSON_KEY("flavorUi")].to<JsonArray>(), flavorUi);', SETUP)
        # /api/info reads the features under the lease, like the rest of its fields.
        lease = SETUP.split("const uint8_t flavorUi = flavorUiMask();", 1)
        self.assertEqual(len(lease), 2)
        self.assertIn("config.endFeatureAccess();", lease[1].split("JsonDocument doc;", 1)[0])

    def test_order_and_sources(self) -> None:
        body = CONFIG.split("void flavorUiJson(JsonArray out, uint8_t mask)", 1)[1]
        names = ["led", "boiler", "thermostat", "irrigation", "deye"]
        positions = [body.index(f'F("{n}")') for n in names]
        self.assertEqual(positions, sorted(positions))
        mask = CONFIG.split("uint8_t flavorUiMask()", 1)[1].split("\n}\n", 1)[0]
        for needle in ("ledStripCreated() || ledStripBoardPin() >= 0", "boilerIsCreated()",
                       "Template::THERMOSTAT", "WITH_IRRIGATION", "Sensor::isPinless(s.driver)"):
            self.assertIn(needle, mask)


if __name__ == "__main__":
    unittest.main()
