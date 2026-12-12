#!/usr/bin/env python3
"""An ESP32 (and, since 9.263, an ESP8266) joins the strongest AP of its SSID, by naming it.

9.260 left the choice to the Wi-Fi driver (WIFI_ALL_CHANNEL_SCAN sorted by
signal) and a real board, an SP803E, still joined an AP on channel 1 at
-75 dBm with one of the same SSID at -54 dBm on channel 6. Since 9.261 every
station join on an ESP32 names its AP: a scan of our own, the strongest BSSID
of the SSID (include/ApChoice.h, host test tools/test_ap_choice.cpp), and a
join to that BSSID on its channel. A hidden SSID, or a failed join to the
chosen BSSID, ends in one join by SSID only.

- JustWifi builds (every ESP8266, and the ESP32 with LEGACY_PROVISON): JustWifi's scan mode, which scans before
  every join and calls WiFi.begin(ssid, pass, channel, bssid); CoreWiFi turns
  its two dead ends (SSID not seen, BSSID join failed) into a plain join.
- Bluetooth builds (WiFiProv): a blocking scan at boot pins the station config
  before WiFiProv's WiFi.begin(); after that loopStationJoin() makes every
  join, after an async scan, with the core's auto-reconnect off. The pin is
  kept in RAM only.

There is no host harness for the radio: these are source contracts, and the
pick itself is tested on the host.
"""

from __future__ import annotations

from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import firmware_source  # noqa: E402

CORE_WIFI = ROOT / "src" / "CoreWiFi.cpp"
CORE_WIFI_H = ROOT / "include" / "CoreWiFi.h"
SETUP_PORTAL = ROOT / "src" / "SetupPortal.cpp"
AP_CHOICE = ROOT / "include" / "ApChoice.h"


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


def _esp32_only(text: str, needle: str) -> bool:
    """True when the last `#ifdef ESP32` before `needle` is still open there."""
    at = text.index(needle)
    try:
        guard = text.rindex("#ifdef ESP32", 0, at)
    except ValueError:
        return False
    return "#endif" not in text[guard:at] and "#else" not in text[guard:at]


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


class ApChoiceHostTest(unittest.TestCase):
    def test_pick(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_ap_choice"
            # C++11: the ESP32 and ESP32-C3 builds compile this header as gnu++11.
            subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_ap_choice.cpp"),
                 "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_header_is_free_of_arduino(self) -> None:
        header = AP_CHOICE.read_text(encoding="utf-8")
        for name in ("Arduino.h", "WiFi", "String"):
            self.assertNotIn(name, header)


class SharedPieces(unittest.TestCase):
    def setUp(self) -> None:
        self.source = CORE_WIFI.read_text(encoding="utf-8")

    def test_choice_reads_the_finished_scan_for_one_ssid(self) -> None:
        body = _block(self.source, "apchoice::Choice chooseFromScan(const char *ssid)")
        self.assertIn("WiFi.scanComplete()", body)
        self.assertIn("WiFi.SSID(i) != ssid", body)
        for field in ("WiFi.BSSID(i)", "WiFi.channel(i)", "WiFi.RSSI(i)"):
            self.assertIn(field, body)

    def test_log_names_the_pick_and_the_runner_up(self) -> None:
        body = _block(self.source, "void logChoice(const apchoice::Choice &choice, const char *ssid)")
        self.assertIn('"wifi escolhido %s ch%d %ddBm (melhor de %d)"', body)
        self.assertIn('"wifi seguinte %s ch%d %ddBm"', body)
        self.assertIn('"wifi %s nao visto no scan: liga sem bssid"', body)

    def test_driver_sweep_is_esp32_only(self) -> None:
        self.assertTrue(_esp32_only(self.source, "void setStationScanStrongest(bool strongest)"))

    def test_choice_and_log_serve_the_esp8266_too(self) -> None:
        for signature in ("apchoice::Choice chooseFromScan(", "void logChoice("):
            self.assertFalse(_esp32_only(self.source, signature), signature)
        header = CORE_WIFI_H.read_text(encoding="utf-8")
        declaration = header.index("void setStationScanStrongest(bool strongest);")
        guard = header.rindex("#ifdef ESP32", 0, declaration)
        self.assertNotIn("#endif", header[guard:declaration])


class JustWifiPathTest(unittest.TestCase):
    """Every ESP8266, and the ESP32 builds with LEGACY_PROVISON."""

    def setUp(self) -> None:
        self.source = CORE_WIFI.read_text(encoding="utf-8")
        self.reload = _block(self.source, "void reloadWiFiConfig()")

    def test_reload_turns_scan_mode_on_before_the_network(self) -> None:
        self.assertTrue(_before(self.reload, "setScanJoin(scanJoin != nullptr);", "addSavedNetwork(snapshot);"))
        self.assertTrue(_before(self.reload, "scanJoin->savedNetwork = snapshot;", "addSavedNetwork(snapshot);"))
        self.assertIn("scanJoin->plain = plainjoin::NONE;", self.reload)
        # The driver's sweep still serves a join by SSID only, on the ESP32.
        self.assertTrue(_esp32_only(self.reload, "setStationScanStrongest(true);"))
        # The scan join itself runs on the ESP8266 too.
        self.assertFalse(_esp32_only(self.reload, "setScanJoin(scanJoin != nullptr);"))

    def test_state_lives_on_the_heap(self) -> None:
        # Static RAM is what the ESP8266 lacks: only a pointer stays static.
        self.assertIn("static ScanJoinState *scanJoin = nullptr;", self.source)
        self.assertNotIn("State state = NONE;", self.source)
        self.assertIn("scanJoin = new (std::nothrow) ScanJoinState();", self.reload)
        self.assertNotIn("static WiFiConfigSnapshot savedNetwork;", self.source)
        body = _block(self.source, "static void trackScanJoin(justwifi_messages_t code, const char *parameter)")
        self.assertTrue(_before(body, "if (scanJoin == nullptr)", "switch (code)"))

    def test_scan_mode_and_fallback_move_together(self) -> None:
        body = _block(self.source, "static void setScanJoin(bool scan)")
        self.assertIn("jw.enableScan(scan);", body)
        self.assertIn("jw.enableAPFallback(scan);", body)
        self.assertIn("jw.setReconnectTimeout();", body)
        self.assertIn("jw.setReconnectTimeout(plainjoin::kDelayMs);", body)
        self.assertIn("constexpr unsigned long kDelayMs = 100;", self.source)

    def test_dead_ends_request_a_plain_join(self) -> None:
        body = _block(self.source, "static void trackScanJoin(justwifi_messages_t code, const char *parameter)")
        not_seen = body[body.index("case MESSAGE_NO_NETWORKS:"):body.index("case MESSAGE_CONNECTING:")]
        self.assertIn("case MESSAGE_NO_KNOWN_NETWORKS:", not_seen)
        self.assertIn("join.plain = plainjoin::REQUESTED;", not_seen)
        failed = body[body.index("case MESSAGE_CONNECT_FAILED:"):body.index("default:")]
        self.assertTrue(_before(failed, "if (join.lastJoinPinned)", "join.plain = plainjoin::REQUESTED;"))
        self.assertIn("join.plain = plainjoin::ENDING;", failed)
        connected = body[body.index("if (code == MESSAGE_CONNECTED && join.plain == plainjoin::ACTIVE)"):]
        self.assertIn("join.plain = plainjoin::ENDING;", connected)

    def test_pinned_join_is_recognised_by_justwifi_text(self) -> None:
        body = _block(self.source, "static void trackScanJoin(justwifi_messages_t code, const char *parameter)")
        self.assertIn('strncmp_P(parameter, PSTR("BSSID"), 5) == 0', body)
        self.assertIn("logChoice(join.lastScan, join.savedNetwork.wifiSSID);", body)
        # Read while the results exist: on the first FOUND_NETWORK of a scan.
        found = body[body.index("case MESSAGE_FOUND_NETWORK:"):body.index("case MESSAGE_NO_NETWORKS:")]
        self.assertIn("join.lastScan = chooseFromScan(join.savedNetwork.wifiSSID);", found)

    def test_plain_join_drops_the_scanned_bssid(self) -> None:
        body = _block(self.source, "static void applyPlainJoin()")
        requested = body[:body.index("plainjoin::ENDING")]
        self.assertTrue(_before(requested, "setScanJoin(false);", "jw.cleanNetworks();"))
        self.assertTrue(_before(requested, "jw.cleanNetworks();", "addSavedNetwork(join.savedNetwork);"))
        self.assertIn("setScanJoin(true);", body[body.index("plainjoin::ENDING"):])

    def test_switch_runs_right_after_justwifi(self) -> None:
        body = _block(self.source, "void loopWiFi()")
        self.assertTrue(_before(body, "jw.loop();", "applyPlainJoin();"))
        self.assertFalse(_esp32_only(body, "applyPlainJoin();"))

    def test_callbacks_feed_the_tracker(self) -> None:
        body = _block(self.source, "void infoCallback(justwifi_messages_t code, char *parameter)")
        self.assertTrue(_before(body, "trackScanJoin(code, parameter);", "switch (code)"))
        self.assertFalse(_esp32_only(body, "trackScanJoin(code, parameter);"))

    def test_setup_api_waits_for_the_scan_and_the_plain_join(self) -> None:
        body = _block(self.source, "bool justWifiJoinInProgress()")
        self.assertIn("scanJoin->plain != plainjoin::NONE", body)
        self.assertNotIn("#ifdef ESP32", body)
        callback = _block(self.source, "void infoCallback(justwifi_messages_t code, char *parameter)")
        self.assertIn("if (code == MESSAGE_SCANNING)", callback)

    def test_setup_runs_reload(self) -> None:
        self.assertIn("reloadWiFiConfig();", _block(self.source, "void setupWiFi()"))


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
    """ESP32 builds without LEGACY_PROVISON (WiFiProv)."""

    def setUp(self) -> None:
        self.source = CORE_WIFI.read_text(encoding="utf-8")

    def test_boot_scans_and_pins_before_wifiprov_joins(self) -> None:
        body = _block(self.source, "static bool chooseStationApAtBoot()")
        self.assertIn("if (!readStationConfig(conf))", body)
        # Flash keeps the SSID-only config; the pin goes to RAM.
        self.assertTrue(_before(body, "pinStation(conf, nullptr);", "esp_wifi_set_storage(WIFI_STORAGE_RAM);"))
        self.assertTrue(_before(body, "esp_wifi_set_storage(WIFI_STORAGE_RAM);", "WiFi.scanNetworks(false,"))
        # Directed at the SSID, so a hidden network answers.
        self.assertIn("kScanMsPerChannel, 0, ssid);", body)
        self.assertTrue(_before(body, "logChoice(choice, ssid);", "pinStation(conf, &choice);"))
        self.assertIn("esp_wifi_set_config(WIFI_IF_STA, &conf);", body[body.index("pinStation(conf, &choice);"):])
        begin = _block(self.source, "void beginBleProvison()")
        self.assertTrue(_before(begin, "chooseStationApAtBoot();", "WiFiProv.beginProvision("))
        self.assertTrue(_before(begin, "esp_bt_controller_enable(", "chooseStationApAtBoot();"))

    def test_init_matches_the_core(self) -> None:
        body = _block(self.source, "static bool chooseStationApAtBoot()")
        self.assertIn("WiFiProv.initProvision(WIFI_PROV_SCHEME_BLE, ONOFRE_PROV_SCHEME_HANDLER, false);", body)
        self.assertIn("wifiLowLevelInit(true)", body)
        self.assertTrue(_before(body, "wifiLowLevelInit(true)", "readStationConfig(conf)"))

    def test_loop_owns_the_reconnects(self) -> None:
        begin = _block(self.source, "void beginBleProvison()")
        provisioned = begin[begin.index("if (provisioned)"):]
        self.assertIn("WiFi.setAutoReconnect(false);", provisioned)
        self.assertIn("stajoin::state = stajoin::JOINING;", provisioned)
        self.assertIn("loopStationJoin();", _block(self.source, "void loopWiFi()"))

    def test_pin_or_ssid_only(self) -> None:
        body = _block(self.source, "static void pinStation(wifi_config_t &conf, const apchoice::Choice *choice)")
        self.assertIn("conf.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;", body)
        self.assertIn("conf.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;", body)
        self.assertIn("conf.sta.bssid_set = 1;", body)
        self.assertIn("conf.sta.channel = (uint8_t)choice->best.channel;", body)
        self.assertIn("conf.sta.bssid_set = 0;", body)
        self.assertIn("conf.sta.channel = 0;", body)

    def test_every_join_after_boot_follows_a_scan(self) -> None:
        body = _block(self.source, "static void loopStationJoin()")
        # A dropped link chooses again.
        connected = body[body.index("case CONNECTED:"):body.index("case WAITING:")]
        self.assertIn("waitStation(1000);", connected)
        waiting = body[body.index("case WAITING:"):body.index("case SCANNING:")]
        self.assertIn("WiFi.scanNetworks(true, false, false, kScanMsPerChannel, 0, ssid);", waiting)
        scanning = body[body.index("case SCANNING:"):]
        self.assertTrue(_before(scanning, "chooseFromScan(ssid)", "startStationJoin(&choice);"))
        self.assertIn("logChoice(choice, ssid);", scanning)

    def test_failed_pinned_join_falls_back_to_ssid_only(self) -> None:
        body = _block(self.source, "static void loopStationJoin()")
        joining = body[body.index("case JOINING:"):body.index("case CONNECTED:")]
        self.assertTrue(_before(joining, "if (pinned)", "plainNext = true;"))
        waiting = body[body.index("case WAITING:"):body.index("case SCANNING:")]
        self.assertTrue(_before(waiting, "if (plainNext)", "startStationJoin(nullptr);"))

    def test_connected_line_is_logged_on_this_path_too(self) -> None:
        body = firmware_source.plain(_block(self.source, "static void loopStationJoin()"))
        self.assertIn('deviceLog("wifi ligado %s ch%d %ddBm ip %s bssid %s"', body)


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
