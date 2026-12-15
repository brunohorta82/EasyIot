#!/usr/bin/env python3
"""Mode and weekly schedule for the boiler (Caldeira) and the room thermostat (Clima).

BRIEF §13.11 with Bruno's decisions of 2026-12-15:
* tools/test_heating_schedule.cpp, built with the host compiler against
  include/HeatingSchedule.h: the five modes, day rules (6 periods, 15 min,
  0.5 °C), targets carried across midnight and days, overrides until the next
  period, away until a date then the schedule, a lost clock freezing the target.
* Source contracts: state fields and /set keys, GET/POST /schedule with
  409/422/403, HEAT_SYNC between the pair, owner = thermostat by default, a boiler
  without a thermostat on water temperatures, the LCD as a temporary change.
"""

from __future__ import annotations

from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent
BOILER = (ROOT / "src" / "Boiler.cpp").read_text(encoding="utf-8")
THERMO = (ROOT / "src" / "RoomThermostat.cpp").read_text(encoding="utf-8")
SERVER = (ROOT / "src" / "WebServer.cpp").read_text(encoding="utf-8")
JSONH = (ROOT / "include" / "HeatingScheduleJson.h").read_text(encoding="utf-8")
JSONC = (ROOT / "src" / "HeatingScheduleJson.cpp").read_text(encoding="utf-8")
LINK = (ROOT / "include" / "EspNowBoilerLink.h").read_text(encoding="utf-8")


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


class HeatingScheduleHostTest(unittest.TestCase):
    def test_rules(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_heating_schedule"
            subprocess.run(
                [compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_heating_schedule.cpp"),
                 "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class StateContract(unittest.TestCase):
    def test_state_fields(self) -> None:
        for key in ("mode", "sp", "spMan", "spAway", "spFrost", "awayUntil", "owner", "cur", "next", "ov",
                    "schRev", "schPeerRev", "schSyncAgoSec", "clockOk", "now", "schErr", "spBasis", "modes",
                    "schAvail", "schWhy", "lim"):
            self.assertIn('root["%s"]' % key, JSONC, key)
        self.assertIn('"save"', JSONC)
        self.assertIn('"apply"', JSONC)
        self.assertIn('"clock"', JSONC)
        self.assertIn('ov["src"] = ovSrcName(s.ovSrc);', JSONC)
        for key in ("spManW", "spAwayW", "spFrostW"):
            self.assertIn('root["%s"]' % key, BOILER)
            self.assertIn('"%s"' % key, JSONC)

    def test_set_keys_and_codes(self) -> None:
        for key in ("mode", "spMan", "spAway", "spFrost", "awayUntil", "ov"):
            self.assertIn('"%s"' % key, JSONC.split("kEditKeys[]", 1)[1].split(";", 1)[0])
        check = JSONC.split("int checkCommand", 1)[1].split("bool applyCommand", 1)[0]
        for code in ("return 400;", "return 403;", "return 422;"):
            self.assertIn(code, check)

    def test_schedule_route(self) -> None:
        self.assertIn('server.on(ROUTE("/schedule"), HTTP_GET', SERVER)
        self.assertIn('AsyncCallbackJsonWebHandler(ROUTE("/schedule")', SERVER)
        post = SERVER.split('AsyncCallbackJsonWebHandler(ROUTE("/schedule")', 1)[1].split("}));", 1)[0]
        for piece in ("403", "scheduleReply(request, 422", "scheduleReply(request, 409", "scheduleReply(request, 200"):
            self.assertIn(piece, post)
        self.assertIn('root["step"] = kStepMin;', JSONC)

    def test_away_returns_at_midnight(self) -> None:
        self.assertIn("localMidnight((uint32_t)v)", JSONC)


class PairContract(unittest.TestCase):
    def test_heat_sync_packet(self) -> None:
        self.assertIn("kEspNowMsgHeatSync = 3", LINK)
        self.assertIn("uint8_t sched[7 * (1 + 2 * 6)];", LINK)
        self.assertIn("boilerOnHeatSync(mac, sync);", THERMO)

    def test_thermostat_owns_by_default(self) -> None:
        self.assertIn("uint8_t owner = kHeatOwnerThermostat; // decided", JSONH)
        self.assertIn("bool syncSetpoint = true;", THERMO)

    def test_follower_does_not_edit(self) -> None:
        self.assertIn("heatSetAllowed(request, json, boilerHeatOwner()", SERVER)
        self.assertIn("heatSetAllowed(request, json, thermostatHeatOwner()", SERVER)


class BoilerContract(unittest.TestCase):
    def test_off_stops_everything(self) -> None:
        self.assertIn("if (!cfg.masterOn || isnan(tempWater) || !eff.heat)", BOILER)

    def test_without_thermostat_water_targets(self) -> None:
        self.assertIn("bool waterControl() { return !hasThermostat(); }", BOILER)
        self.assertIn("constexpr Ranges kWaterRanges{400, 600, 200, 600, 50, 200, 10};", JSONH)
        self.assertIn("constexpr float kWaterPumpOnC = 30.0f;", BOILER)
        self.assertIn("constexpr float kWaterPumpOffC = 27.0f;", BOILER)
        self.assertIn("hl.s.setMode(heating::Mode::Manual);", BOILER)
        self.assertIn("const float w = eff.tenths / 10.0f;", BOILER)

    def test_lcd_is_a_temporary_change(self) -> None:
        self.assertIn("lcdAdjustTarget(plus);", BOILER)
        self.assertIn("hl.s.setOverride(cur.tenths + step, c.ok, c.day, c.minute, heating::OvSrc::Lcd)", BOILER)
        self.assertIn("lcdOv = false; // the thermostat moved on", BOILER)

    def test_follower_does_not_keep_a_room_setpoint_write(self) -> None:
        # "Setpoint Sala" (HA sp_sala, /boiler/set spRoom) is the thermostat's
        # manual target while it owns: refused and re-published, not saved and
        # shown until the next HEAT_SYNC overwrites it.
        sched = (ROOT / "include" / "HeatingSchedule.h").read_text(encoding="utf-8")
        self.assertIn("inline bool acceptsRoomSetpoint(bool followsPeer)", sched)
        self.assertEqual(BOILER.count("heating::acceptsRoomSetpoint(followsThermostat())"), 2)
        json_branch = BOILER.split('if (doc["spRoom"].is<float>()', 1)[1].split('if (doc["diffHeater"]', 1)[0]
        self.assertIn("if (heating::acceptsRoomSetpoint(followsThermostat()))", json_branch)
        self.assertIn("needsPublish = true;", json_branch.split("else", 1)[1])
        mqtt_branch = BOILER.split('strncmp(key, "sp_sala/", 8) == 0', 1)[1].split('"dif_res/"', 1)[0]
        self.assertIn("publishBoilerState();", mqtt_branch)
        self.assertIn("return true;", mqtt_branch)

    def test_mqtt_and_home_assistant(self) -> None:
        self.assertIn('"onofre/%s/boiler/mode/set"', BOILER)
        self.assertIn("subscribeOnMqtt(tModeSet);", BOILER)
        self.assertIn('publishCfg("select", chip + "_boiler_mode", doc);', BOILER)
        self.assertIn('{"off", "manual", "auto", "away", "frost"}', BOILER)
        self.assertIn('"_boiler_mode", "_boiler_sa", "_boiler_sf", "_boiler_st"', BOILER)
        for key in ('doc["mode"]', 'doc["sa"]', 'doc["sf"]', 'doc["st"]', 'doc["src"]', 'doc["own"]'):
            self.assertIn(key, BOILER)


if __name__ == "__main__":
    unittest.main()
