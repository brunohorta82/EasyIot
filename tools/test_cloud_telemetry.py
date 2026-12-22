#!/usr/bin/env python3
"""Builds and runs the cloud telemetry host test (tools/test_cloud_telemetry.cpp),
and checks how the telemetry is wired into the cloud link.

A board's presence renewals stopped reaching the cloud while the board went on
believing it was connected (22 Dec 2026): QoS 0 cannot tell. The telemetry goes
at QoS 1, and a PUBACK that does not come back closes the session so the usual
reconnect announces the presence again.
"""

from __future__ import annotations

from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
import firmware_source

ROOT = Path(__file__).resolve().parent.parent


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _read(*parts: str) -> str:
    return firmware_source.read(ROOT.joinpath(*parts))


def _block_after(source: str, marker: str) -> str:
    start = source.index("{", source.index(marker))
    depth = 0
    for i in range(start, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start:i + 1]
    raise AssertionError(f"unbalanced block after: {marker}")


class CloudTelemetryHostTest(unittest.TestCase):
    def test_format_and_ack_watch(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_cloud_telemetry"
            base = [compiler, "-std=c++14", "-Wall", "-Wextra", "-Werror", "-O1",
                    "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_cloud_telemetry.cpp"),
                    "-o", str(binary)]
            build = subprocess.run(base[:1] + ["-fsanitize=address,undefined"] + base[1:],
                                   capture_output=True, text=True)
            if build.returncode != 0:
                build = subprocess.run(base, capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


class CloudTelemetryWiringTest(unittest.TestCase):
    def setUp(self) -> None:
        self.cloud = _read("src", "CloudIO.cpp")

    def test_topic_sits_next_to_the_presence(self) -> None:
        config = _read("src", "ConfigOnofre.cpp")
        self.assertIn('DeviceTopic(PSTR("%s/%s/available"), cloudIOUsername, chipId)', config)
        self.assertIn('DeviceTopic(PSTR("%s/%s/telemetry"), cloudIOUsername, chipId)', config)

    def test_presence_is_unchanged(self) -> None:
        # The apps subscribe to the retained "1"/"0": same topic, QoS 0, retained.
        self.assertIn('mqttClient.setWill(runtime.healthTopic, 0, true, "0");', self.cloud)
        self.assertEqual(self.cloud.count('mqttClient.publish(config.cloudIOhealthTopic(), 0, true, "1")'), 2)

    def test_telemetry_is_qos1_and_not_retained(self) -> None:
        body = _block_after(self.cloud, "static void publishCloudTelemetry(int features)")
        self.assertIn("mqttClient.publish(config.cloudIOtelemetryTopic(), 1, false, payload, length)", body)
        self.assertIn("cloudTelemetryAck.sent(packetId, millis());", body)

    def test_sent_once_after_connect_and_with_every_renewal(self) -> None:
        subscriptions = _block_after(self.cloud, "void serviceCloudMqttSubscriptions()")
        self.assertIn("publishCloudTelemetry(cloudFeatureCountLocked());", subscriptions)
        watchdog = _block_after(self.cloud, "void serviceCloudIOWatchdog()")
        renewal = watchdog.index('mqttClient.publish(config.cloudIOhealthTopic(), 0, true, "1")')
        self.assertGreater(watchdog.index("publishCloudTelemetry(features);"), renewal)

    def test_a_missing_puback_reconnects(self) -> None:
        self.assertIn("mqttClient.onPublish(onMqttPublishAck);", self.cloud)
        watchdog = _block_after(self.cloud, "void serviceCloudIOWatchdog()")
        self.assertIn("cloudTelemetryAck.acked(takeCloudPublishAckId());", watchdog)
        self.assertIn("cloudTelemetryAck.overdue(millis())", watchdog)
        self.assertIn("forceCloudMqttReconnect()", watchdog)
        force = _block_after(self.cloud, "static bool forceCloudMqttReconnect()")
        # The same order as a runtime change: gate, mark down, then close outside the lease.
        self.assertLess(force.index("storeCloudMqttConnectedState(false);"), force.index("config.endFeatureAccess();"))
        self.assertLess(force.index("config.endFeatureAccess();"), force.index("mqttClient.disconnect(true);"))

    def test_callback_does_no_work(self) -> None:
        callback = _block_after(self.cloud, "void onMqttPublishAck(uint16_t packetId)")
        for forbidden in ("deviceLog", "publish", "config.", "disconnect"):
            self.assertNotIn(forbidden, callback, forbidden)


if __name__ == "__main__":
    unittest.main()
