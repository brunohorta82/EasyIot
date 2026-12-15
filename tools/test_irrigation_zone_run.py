#!/usr/bin/env python3
"""«Regar agora» with a duration: POST /irrigation/zone and MQTT ZONE:<id>:<min>.

A one-zone cycle of its own (Irrigation::runZone): it reuses the cycle machinery,
so the valve closes when the time is up, Stop and closing the valve by hand
cancel it, the valve's autoOff waits (isRunningZone) and the panel gets the
countdown (zoneCountdown). Images without the scheduler refuse it.
"""

from __future__ import annotations

from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parent.parent
HEADER = (ROOT / "include" / "Irrigation.h").read_text(encoding="utf-8")
IRR = (ROOT / "src" / "Irrigation.cpp").read_text(encoding="utf-8")
SERVER = (ROOT / "src" / "WebServer.cpp").read_text(encoding="utf-8")


class ZoneRunContract(unittest.TestCase):
    def test_api(self) -> None:
        self.assertIn("bool runZone(const char *uniqueId, uint16_t minutes);", HEADER)
        self.assertIn("constexpr uint16_t kMaxZoneRunMinutes{240};", HEADER)
        self.assertIn("bool isRunning() const { return runningProgram != -1; }", HEADER)

    def test_cycle_machinery(self) -> None:
        body = IRR.split("bool Irrigation::runZone(const char *uniqueId, uint16_t minutes)", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("findZone(uniqueId) == nullptr", body)
        self.assertIn("stop();", body)
        self.assertIn("runningProgram = kManualRun;", body)
        self.assertIn("startPendingZones();", body)
        self.assertIn("if (runningProgram == kManualRun)\n    return &manualRun;", IRR)
        self.assertIn('run["manual"] = true;', IRR)

    def test_refused_without_scheduler(self) -> None:
        self.assertIn("bool Irrigation::runZone(const char *, uint16_t) { return false; }", IRR)

    def test_mqtt_command(self) -> None:
        self.assertIn('strncmp(payload, "ZONE:", 5) == 0', IRR)

    def test_route(self) -> None:
        route = SERVER.split('ROUTE("/irrigation/zone")', 1)[1].split("request->send(response); }));", 1)[0]
        self.assertIn("authorizeRequest(request)", route)
        self.assertIn("minutes < 1 || minutes > kMaxZoneRunMinutes", route)
        self.assertIn("irrigation.runZone(zone, (uint16_t)minutes)", route)
        self.assertIn("response->setCode(404);", route)
        # Registered before the schedule handler, whose /irrigation prefix would take it.
        self.assertLess(SERVER.index('ROUTE("/irrigation/zone")'), SERVER.index('AsyncCallbackJsonWebHandler(ROUTE("/irrigation"),'))


if __name__ == "__main__":
    unittest.main()
