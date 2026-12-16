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

import re

ROOT = Path(__file__).resolve().parent.parent
PLATFORMIO = (ROOT / "platformio.ini").read_text(encoding="utf-8")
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


    def test_deye_screen_is_always_on_only_in_the_bridge_builds(self) -> None:
        """OnOfre 32 and OnOfre C6 carry the Bluetooth reader but are not inverter boards:
        showing «Inversor Deye» on them replaced Início on every gate and PZEM board."""
        mask = CONFIG.split("uint8_t flavorUiMask()", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("defined(DEYE_BLE_SUPPORT) && defined(DEYE_BRIDGE_BUILD)", mask)
        # The screen still shows once an inverter exists on any image.
        self.assertIn("Sensor::isPinless(s.driver)", mask)

        def section(env: str) -> str:
            body = re.split(r"\n(?=\[)", PLATFORMIO)
            return next(b for b in body if b.startswith(f"[env:{env}]"))

        for env in ("ESP32C6_DEYE_8M", "ESP32C6_DEYE_BLE_BENCH"):
            self.assertIn("-D DEYE_BRIDGE_BUILD", section(env), env)
        for env in ("ESP32_RELEASE", "ESP32_TEST", "ESP32_DEBUG", "ESP32C6_RELEASE"):
            self.assertNotIn("DEYE_BRIDGE_BUILD", section(env), env)


if __name__ == "__main__":
    unittest.main()
