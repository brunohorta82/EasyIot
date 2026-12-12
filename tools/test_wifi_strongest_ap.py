#!/usr/bin/env python3
"""Source contracts: an ESP32 reconnects to the strongest AP of its SSID.

The choice of AP is made by the Wi-Fi driver, not by code of ours: the station
config's scan_method/sort_method decide it. With the core's default,
WIFI_FAST_SCAN, the driver sweeps up from channel 1 and joins the first AP
whose SSID matches, so a board joined an AP on channel 1 at -76 dBm with a much
closer one on channel 6. There is no host harness for the radio, so these
check that every path which starts the station sets the full sweep sorted by
signal before the join, and that the setup API's hinted trial join keeps the
fast scan.
"""

from __future__ import annotations

from pathlib import Path
import re
import sys
import unittest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import firmware_source  # noqa: E402

CORE_WIFI = ROOT / "src" / "CoreWiFi.cpp"
CORE_WIFI_H = ROOT / "include" / "CoreWiFi.h"
SETUP_PORTAL = ROOT / "src" / "SetupPortal.cpp"


def _block(source: str, signature: str) -> str:
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 0
    for index in range(opening, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[opening + 1:index]
    raise AssertionError(f"unbalanced block after {signature}")


def _before(body: str, first: str, second: str) -> bool:
    return first in body and second in body and body.index(first) < body.index(second)


class StationScanHelperTest(unittest.TestCase):
    def test_strongest_means_full_sweep_sorted_by_signal(self) -> None:
        body = _block(CORE_WIFI.read_text(encoding="utf-8"), "void setStationScanStrongest(bool strongest)")
        self.assertIn("WiFi.setScanMethod(strongest ? WIFI_ALL_CHANNEL_SCAN : WIFI_FAST_SCAN)", body)
        self.assertIn("WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL)", body)

    def test_helper_is_esp32_only(self) -> None:
        header = CORE_WIFI_H.read_text(encoding="utf-8")
        declaration = header.index("void setStationScanStrongest(bool strongest);")
        guard = header.rindex("#ifdef ESP32", 0, declaration)
        self.assertNotIn("#endif", header[guard:declaration])


class JustWifiPathTest(unittest.TestCase):
    """ESP32 builds with LEGACY_PROVISON: JustWifi calls WiFi.begin(ssid, pass)."""

    def setUp(self) -> None:
        self.source = CORE_WIFI.read_text(encoding="utf-8")
        self.reload = _block(self.source, "void reloadWiFiConfig()")

    def test_reload_sets_the_strongest_scan_before_any_network(self) -> None:
        self.assertIn("setStationScanStrongest(true);", self.reload)
        for network in re.findall(r"jw\.addNetwork\([^;]*\);", self.reload):
            self.assertTrue(_before(self.reload, "setStationScanStrongest(true);", network), network)

    def test_reload_scan_is_esp32_only(self) -> None:
        call = self.reload.index("setStationScanStrongest(true);")
        self.assertIn("#ifdef ESP32", self.reload[:call])
        self.assertIn("#endif", self.reload[call:])

    def test_setup_runs_reload(self) -> None:
        self.assertIn("reloadWiFiConfig();", _block(self.source, "void setupWiFi()"))

    def test_justwifi_scan_mode_stays_off(self) -> None:
        # Its own scan cannot see a hidden SSID and would fall back to the
        # access point instead of joining; the driver's sweep can.
        calls = [m.start() for m in re.finditer(r"\benableScan\(\)\s*;", self.source)]
        self.assertEqual(calls, [])


class SetupPortalJoinTest(unittest.TestCase):
    def setUp(self) -> None:
        self.source = SETUP_PORTAL.read_text(encoding="utf-8")

    def test_trial_join_keeps_the_fast_scan(self) -> None:
        body = _block(self.source, "void startJoin(Context *context, uint32_t now)")
        self.assertTrue(_before(body, "setStationScanStrongest(false);", "WiFi.begin("))

    def test_ending_the_join_restores_the_strongest_scan_for_justwifi(self) -> None:
        body = _block(self.source, "void endJoin(Context *context, WifiState result, bool dropStation)")
        self.assertTrue(_before(body, "setStationScanStrongest(true);", "jw.enableSTA(true);"))


class BleProvisioningPathTest(unittest.TestCase):
    """ESP32 builds without LEGACY_PROVISON: WiFiProv calls WiFi.begin() with
    the stored config, so the stored config is what has to change."""

    def setUp(self) -> None:
        self.source = CORE_WIFI.read_text(encoding="utf-8")

    def test_stored_config_is_switched_to_strongest(self) -> None:
        body = _block(self.source, "static void preferStrongestStoredAp()")
        self.assertIn("esp_wifi_get_config(WIFI_IF_STA, &conf)", body)
        self.assertIn("conf.sta.ssid[0] == '\\0'", body)
        self.assertIn("conf.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;", body)
        self.assertIn("conf.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;", body)
        self.assertIn("conf.sta.bssid_set = 0;", body)
        self.assertTrue(_before(body, "conf.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;", "esp_wifi_set_config(WIFI_IF_STA, &conf)"))

    def test_wifi_is_initialised_the_way_wifiprov_does_it(self) -> None:
        body = _block(self.source, "static void preferStrongestStoredAp()")
        self.assertIn("WiFiProv.initProvision(WIFI_PROV_SCHEME_BLE, ONOFRE_PROV_SCHEME_HANDLER, false);", body)
        self.assertIn("wifiLowLevelInit(true)", body)
        self.assertTrue(_before(body, "wifiLowLevelInit(true)", "esp_wifi_get_config("))

    def test_patched_before_wifiprov_joins_and_after_the_controller(self) -> None:
        body = _block(self.source, "void beginBleProvison()")
        self.assertTrue(_before(body, "preferStrongestStoredAp();", "WiFiProv.beginProvision("))
        self.assertTrue(_before(body, "esp_bt_controller_enable(", "preferStrongestStoredAp();"))


class ConnectedLogLineTest(unittest.TestCase):
    def test_line_keeps_its_fields_and_adds_the_bssid(self) -> None:
        source = firmware_source.read(CORE_WIFI)
        self.assertIn('deviceLog("wifi ligado %s ch%d %ddBm ip %s bssid %s"', source)
        self.assertIn("WiFi.BSSIDstr().c_str()", source)

    def test_format_is_in_flash(self) -> None:
        raw = CORE_WIFI.read_text(encoding="utf-8")
        self.assertIn('deviceLogP(PSTR("wifi ligado ', raw)


if __name__ == "__main__":
    unittest.main()
