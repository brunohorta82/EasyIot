#!/usr/bin/env python3
"""Builds and runs the OTA image host test (tools/test_ota_image.cpp), and
checks that every ESP8266 update path installs the image check.

The ESP8266 core's Updater accepts any image starting with 0xE9. ESP32, C3 and
C6 images start with it too, so one of them sent to an ESP8266 was written,
activated, and left a board that never booted again (include/OtaImage.h).
"""

from __future__ import annotations

from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


class OtaImageHostTest(unittest.TestCase):
    def test_check(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_ota_image"
            subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_ota_image.cpp"),
                 "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class OtaImageWiringTest(unittest.TestCase):
    def test_every_update_path_installs_the_check(self) -> None:
        web = _read("src", "WebServer.cpp")
        # performUpdate() (cloud and panel "Procurar atualização") and the
        # manual .bin upload both end in Update.end().
        self.assertEqual(web.count("otaImageCheckInstall();"), 2)
        perform = web[web.index("AutoUpdateResult performUpdate()"):]
        self.assertLess(perform.index("otaImageCheckInstall();"),
                        perform.index("ESPhttpUpdate.update(client, otaUrl"))
        upload = web[web.index("Update.runAsync(true);"):]
        self.assertLess(upload.index("otaImageCheckInstall();"), upload.index("Update.begin("))

    def test_refusal_is_reported(self) -> None:
        web = _read("src", "WebServer.cpp")
        self.assertIn("otaImageCheckRefused()", web)
        self.assertIn("otaImageCheckReason(otaStatus.error", web)

    def test_reasons_stay_in_flash(self) -> None:
        # The ESP8266 static-RAM budget has a few hundred bytes left.
        check = _read("src", "OtaImageCheck.cpp")
        self.assertIn("strncpy_P(out, text", check)
        for line in check.splitlines():
            if "text = " in line:
                self.assertIn("PSTR(", line)


class OtaBootRetryWiringTest(unittest.TestCase):
    def test_pzem_serial_released_before_tls(self) -> None:
        main = _read("src", "main.cpp")
        block = main[main.index("disconnectCloudIOForUpdate();"):main.index("performUpdate();")]
        self.assertIn("releaseSensorDriversForUpdate();", block)
        self.assertIn("stopMDNSForUpdate();", block)

    def test_retry_requested_only_once(self) -> None:
        web = _read("src", "WebServer.cpp")
        gate = web[web.index("otaTlsErrorCode = -1000;"):]
        gate = gate[:gate.index("#else")]
        self.assertIn("if (!otabootretry::usedThisBoot())", gate)
        self.assertIn("otabootretry::request();", gate)
        retry = _read("src", "OtaBootRetry.cpp")
        take = retry[retry.index("void takeAtBoot()"):retry.index("bool pending()")]
        # The mark is cleared before it is acted on: a retry can never loop.
        self.assertLess(take.index("writeMark(0);"), take.index("holding = true;"))

    def test_retry_holds_heavy_services(self) -> None:
        wifi = _read("src", "CoreWiFi.cpp")
        connected = wifi[wifi.index("case MESSAGE_CONNECTED:"):wifi.index("case MESSAGE_ACCESSPOINT_CREATED:")]
        hold = connected.index("if (otabootretry::pending())")
        self.assertLess(hold, connected.index("startWebserver();"))
        self.assertLess(hold, connected.index("config.requestCloudIOSync();"))
        main = _read("src", "main.cpp")
        self.assertIn("const bool holdForUpdate = otabootretry::pending();", main)

    def test_esp32_retries_a_connection_that_never_opened(self) -> None:
        web = _read("src", "WebServer.cpp")
        gate = web[web.index("const uint32_t heapBefore = ESP.getFreeHeap();"):]
        gate = gate[:gate.index("#endif")]
        self.assertIn("getLastError() == HTTPC_ERROR_CONNECTION_REFUSED", gate)
        self.assertIn("client.lastError(", gate)
        self.assertLess(gate.index("retryAtBoot = !otabootretry::usedThisBoot();"), gate.index("otabootretry::request();"))
        retry = _read("src", "OtaBootRetry.cpp")
        # A crash or the watchdog never starts an update by itself.
        self.assertIn("esp_reset_reason() == ESP_RST_SW", retry)
        self.assertIn("RTC_NOINIT_ATTR uint32_t rtcCells[2];", retry)

    def test_esp32_retry_keeps_boiler_and_motor_running(self) -> None:
        main = _read("src", "main.cpp")
        hold = main[main.index("if (!config.isAutoUpdateRequested() && holdForUpdate)"):main.index("else if (!config.isAutoUpdateRequested())")]
        for call in ("config.loopActuators();", "boilerLoop();", "thermostatLoop();", "onofreMotorLoop();"):
            self.assertIn(call, hold)
        for call in ("webserverServicesLoop();", "loopMqtt();"):
            self.assertNotIn(call, hold)
        task = main[main.index("void featuresTask("):main.index("void setup()")]
        self.assertLess(task.index("if (!otabootretry::pending())"), task.index("config.loopSensors();"))

    def test_mark_sits_after_restart_report(self) -> None:
        retry = _read("src", "OtaBootRetry.cpp")
        self.assertIn("kReportBlock + (sizeof(restartreport::Image) + 3) / 4", retry)
        self.assertIn("static_assert(kRtcBlock * 4 + 2 * sizeof(uint32_t) <= 512", retry)


if __name__ == "__main__":
    unittest.main()
