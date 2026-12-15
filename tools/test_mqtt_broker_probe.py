#!/usr/bin/env python3
"""MQTT broker search ("Procurar servidores" in the panel's local MQTT card):
host test of include/MqttBrokerProbe.h and the source contracts around it.

The device finds brokers over mDNS (_mqtt._tcp), on every Home Assistant it
finds (_home-assistant._tcp, port 1883), and, only when asked and only on the
ESP32 family, by trying port 1883 across its own /24. Every candidate must
answer an MQTT CONNECT with a CONNACK before it is offered. Nothing is saved
by the search.
"""

from __future__ import annotations

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parent.parent


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


class MqttBrokerProbeHostTest(unittest.TestCase):
    def test_logic(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_mqtt_broker_probe"
            # C++11: the ESP32 builds compile this header as gnu++11.
            subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_mqtt_broker_probe.cpp"),
                 "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class MqttBrokerSearchContracts(unittest.TestCase):
    def test_routes_are_authorized(self) -> None:
        web = _read("src", "WebServer.cpp")
        start = web.index('const String mqttDiscoverPath = F("/mqtt/discover");')
        block = web[start:web.index("#ifdef LED_STRIP", start)]
        self.assertEqual(block.count("server.on(mqttDiscoverPath.c_str()"), 2)
        self.assertEqual(block.count("if (!authorizeRequest(request))"), 2)

    def test_search_never_saves(self) -> None:
        src = _read("src", "MqttBrokerDiscovery.cpp")
        for call in ("requestSaveConfiguration", "saveConfiguration", "mqttIpDns", "LittleFS"):
            self.assertNotIn(call, src)

    def test_the_sweep_is_esp32_only_and_on_request(self) -> None:
        src = _read("src", "MqttBrokerDiscovery.cpp")
        esp8266 = src.split("#ifdef ESP8266\n  void queryService", 1)[1].split("#endif", 1)[0]
        self.assertNotIn("socket(", esp8266)
        request = src.split("void mqttDiscoveryRequest(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("sweepRequested = false;", request)
        self.assertIn("sweepRequested = sweepAsked;", request)

    def test_no_static_tables_on_the_esp8266(self) -> None:
        # GCC turns dense switches into .rodata tables, which are RAM on the
        # ESP8266, where static RAM must not grow (tools/size_report.py).
        src = _read("src", "MqttBrokerDiscovery.cpp")
        self.assertNotIn("switch (answer.reply)", src)
        self.assertNotIn("const char kProbeClientId[] =", src)
        self.assertIn("Search *search = nullptr;", src)

    def test_esp8266_runs_from_loop(self) -> None:
        main = _read("src", "main.cpp")
        self.assertIn("mqttDiscoveryLoop();", main)

    def test_panel_has_the_button(self) -> None:
        html = _read("webpanel", "index.html")
        js = panel_js()
        self.assertIn('id="s-mqttFind"', html)
        self.assertIn('id="s-mqttFound"', html)
        self.assertIn('"/mqtt/discover"', js)
        # Picking a broker only fills the form; the user saves.
        pick = js.split('closest("[data-mqtt-pick]")', 1)[1].split("\n});", 1)[0]
        self.assertIn("markDirty(", pick)
        self.assertNotIn('api("/config"', pick)


if __name__ == "__main__":
    unittest.main()
