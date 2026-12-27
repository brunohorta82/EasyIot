#!/usr/bin/env python3
"""Source-contract tests for safe, truthful configuration pin updates.

These tests deliberately inspect the production sources.  EasyIot does not yet
have a native Arduino/AsyncWebServer harness, so this suite protects the design
boundaries that firmware builds alone cannot make visible.  It does not pretend
to execute GPIO, LittleFS, HTTP, or FreeRTOS behavior.
"""

from __future__ import annotations

from pathlib import Path
import re
import unittest
import firmware_source
from panel_sources import panel_js


ROOT = Path(__file__).resolve().parents[1]
CONFIG_HEADER = ROOT / "include" / "ConfigOnofre.h"
CONFIG_SOURCE = ROOT / "src" / "ConfigOnofre.cpp"
CONSTANTS_HEADER = ROOT / "include" / "Constants.h"
CAPTIVE_PORTAL_HEADER = ROOT / "webpanel" / "captive" / "portal.html"
ACTUATOR_HEADER = ROOT / "include" / "Actuatores.h"
ACTUATOR_SOURCE = ROOT / "src" / "Actuatores.cpp"
SENSOR_HEADER = ROOT / "include" / "Sensors.h"
SENSOR_SOURCE = ROOT / "src" / "Sensors.cpp"
MAIN_SOURCE = ROOT / "src" / "main.cpp"
CORE_WIFI_SOURCE = ROOT / "src" / "CoreWiFi.cpp"
TEMPLATES_SOURCE = ROOT / "src" / "Templates.cpp"
WEB_SERVER = ROOT / "src" / "WebServer.cpp"
CLOUD_SOURCE = ROOT / "src" / "CloudIO.cpp"
WEB_PANEL = ROOT / "webpanel" / "js" / "index.js"
WEB_PANEL_HTML = ROOT / "webpanel" / "index.html"
PERSISTENCE_SOURCE = ROOT / "src" / "Persistence.cpp"
IRRIGATION_SOURCE = ROOT / "src" / "Irrigation.cpp"
SENSORS_SOURCE = ROOT / "src" / "Sensors.cpp"
HOME_ASSISTANT_SOURCE = ROOT / "src" / "HomeAssistantMqttDiscovery.cpp"
MQTT_SOURCE = ROOT / "src" / "Mqtt.cpp"
DEVICE_LOG_SOURCE = ROOT / "src" / "DeviceLog.cpp"


def block_after(source: str, pattern: str) -> str:
    """Return the balanced brace block following *pattern*.

    The scanner ignores comments and quoted strings so JSON examples, log text,
    and JavaScript strings cannot accidentally terminate a function early.
    """

    match = re.search(pattern, source, flags=re.MULTILINE)
    if match is None:
        raise AssertionError(f"source contract not found: {pattern}")
    opening = source.find("{", match.end())
    if opening < 0:
        raise AssertionError(f"opening brace not found after: {pattern}")

    depth = 0
    state = "code"
    quote = ""
    escaped = False
    index = opening
    while index < len(source):
        char = source[index]
        following = source[index + 1] if index + 1 < len(source) else ""

        if state == "line_comment":
            if char == "\n":
                state = "code"
        elif state == "block_comment":
            if char == "*" and following == "/":
                state = "code"
                index += 1
        elif state == "string":
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == quote:
                state = "code"
        elif char == "/" and following == "/":
            state = "line_comment"
            index += 1
        elif char == "/" and following == "*":
            state = "block_comment"
            index += 1
        elif char in ('"', "'", "`"):
            state = "string"
            quote = char
        elif char == "{":
            depth += 1
        elif char == "}":
            depth -= 1
            if depth == 0:
                return source[opening + 1 : index]
        index += 1

    raise AssertionError(f"closing brace not found after: {pattern}")


def esp32_branches(block: str) -> tuple[str, str]:
    """Return ESP32 and non-ESP32 branches from a simple conditional block."""

    match = re.search(
        r"#ifdef\s+ESP32\s*(.*?)#else\s*(.*?)#endif",
        block,
        flags=re.DOTALL,
    )
    if match is None:
        raise AssertionError("expected an ESP32/non-ESP32 conditional")
    return match.group(1), match.group(2)


class ConfigUpdateSourceContracts(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.header = firmware_source.read(CONFIG_HEADER)
        cls.config = firmware_source.read(CONFIG_SOURCE)
        cls.constants = firmware_source.read(CONSTANTS_HEADER)
        cls.actuator_header = firmware_source.read(ACTUATOR_HEADER)
        cls.actuator = firmware_source.read(ACTUATOR_SOURCE)
        cls.sensor_header = firmware_source.read(SENSOR_HEADER)
        cls.sensor = firmware_source.read(SENSOR_SOURCE)
        cls.main = firmware_source.read(MAIN_SOURCE)
        cls.wifi = firmware_source.read(CORE_WIFI_SOURCE)
        cls.templates = firmware_source.read(TEMPLATES_SOURCE)
        cls.server = firmware_source.read(WEB_SERVER)
        cls.cloud = firmware_source.read(CLOUD_SOURCE)
        cls.panel = panel_js()
        cls.panel_html = firmware_source.read(WEB_PANEL_HTML)
        cls.persistence = firmware_source.read(PERSISTENCE_SOURCE)
        cls.irrigation = firmware_source.read(IRRIGATION_SOURCE)
        cls.sensors = firmware_source.read(SENSORS_SOURCE)
        cls.homeassistant = firmware_source.read(HOME_ASSISTANT_SOURCE)
        cls.mqtt = firmware_source.read(MQTT_SOURCE)
        cls.device_log = firmware_source.read(DEVICE_LOG_SOURCE)

    def assertOrdered(self, source: str, *needles: str) -> None:  # noqa: N802
        cursor = -1
        for needle in needles:
            found = source.find(needle, cursor + 1)
            self.assertGreater(
                found,
                cursor,
                f"expected {needle!r} after offset {cursor}",
            )
            cursor = found

    def irrigationValidationPrefix(self) -> tuple[str, str]:  # noqa: N802
        """Return Irrigation::update and everything before its first mutation."""

        update = block_after(
            self.irrigation, r"bool\s+Irrigation::update\s*\("
        )
        mutation_patterns = (
            r"(?m)^\s*(?:this->)?enabled\s*=",
            r"(?m)^\s*(?:this->)?skipOnRain\s*=",
            r"(?m)^\s*if\s*\(\s*isRunning\(\)\s*\)",
            r"(?m)^\s*programs\s*=",
        )
        mutation_offsets = []
        for pattern in mutation_patterns:
            match = re.search(pattern, update)
            self.assertIsNotNone(match, f"missing irrigation commit step: {pattern}")
            assert match is not None
            mutation_offsets.append(match.start())
        return update, update[: min(mutation_offsets)]

    def test_result_codes_are_stable_and_update_can_report_failure(self) -> None:
        enum_body = block_after(
            self.header, r"enum\s+class\s+ConfigUpdateResult\s*:\s*uint8_t"
        )
        codes = {
            name: int(value)
            for name, value in re.findall(r"\b([A-Z_]+)\s*=\s*(\d+)", enum_body)
        }
        self.assertEqual(
            codes,
            {
                "OK": 0,
                "INVALID_REQUEST": 1,
                "INVALID_PIN": 2,
                "PIN_COUNT_MISMATCH": 3,
                "PIN_CONFLICT": 4,
                "BUSY": 5,
                "PERSISTENCE_FAILED": 6,
            },
        )
        self.assertIn(
            "ConfigUpdateResult update(JsonObject &root, JsonVariant &responseRoot);",
            self.header,
        )
        self.assertNotIn("ConfigOnofre &update(JsonObject &root);", self.header)

    def test_feature_access_lease_is_atomic_only_on_esp32(self) -> None:
        marker = self.header.index(
            "std::atomic<bool> featureAccessInProgress"
        )
        conditional_start = self.header.rfind("#ifdef ESP32", 0, marker)
        conditional_end = self.header.find("#endif", marker)
        self.assertGreaterEqual(conditional_start, 0)
        self.assertGreater(conditional_end, marker)
        conditional = self.header[
            conditional_start : conditional_end + len("#endif")
        ]
        esp32, esp8266 = esp32_branches(conditional)

        self.assertIn(
            "std::atomic<bool> featureAccessInProgress{false};", esp32
        )
        self.assertIn(
            "std::atomic<uint32_t> featureAccessYieldUntilMs{0};", esp32
        )
        self.assertNotIn("std::atomic", esp8266)
        self.assertRegex(
            esp8266,
            r"bool\s+featureAccessInProgress\s*(?:=\s*false|\{false\})\s*;",
        )
        self.assertRegex(
            esp8266,
            r"uint32_t\s+featureAccessYieldUntilMs\s*=\s*0\s*;",
        )

    def test_pin_capabilities_are_role_aware_and_portable(self) -> None:
        output_check = block_after(
            self.header, r"bool\s+validOutputPin\s*\(\s*unsigned\s+int\s+pin\s*\)\s+const"
        )
        input_check = block_after(
            self.header, r"bool\s+validInputPin\s*\(\s*unsigned\s+int\s+pin\s*\)\s+const"
        )
        compatibility_check = block_after(
            self.header, r"bool\s+validPin\s*\(\s*unsigned\s+int\s+pin\s*\)\s+const"
        )

        self.assertIn("DefaultPins::outputInputPins", output_check)
        self.assertNotIn("DefaultPins::intputOnlyPins", output_check)
        self.assertIn("validOutputPin(pin)", input_check)
        self.assertRegex(
            input_check,
            r"#if\s+defined\(ESP32\)\s*&&\s*!defined\(ESP32C6\)",
        )
        self.assertIn("DefaultPins::intputOnlyPins", input_check)
        self.assertIn("return validOutputPin(pin);", compatibility_check)

        classic_esp32 = self.constants[
            self.constants.index("#if defined(ESP32) && !defined(ESP32C6)") :
            self.constants.index("#ifdef ESP32C6")
        ]
        esp32c6 = self.constants[
            self.constants.index("#ifdef ESP32C6") :
            self.constants.index("#ifdef ESP8266")
        ]
        self.assertIn("intputOnlyPins[] = {34, 35, 36, 37, 38}", classic_esp32)
        self.assertNotIn("intputOnlyPins", esp32c6)
        c6_pins = re.search(
            r"outputInputPins\[\]\s*=\s*\{([^}]*)\}", esp32c6
        )
        self.assertIsNotNone(c6_pins)
        configurable_c6_pins = {
            int(pin.strip()) for pin in c6_pins.group(1).split(",") if pin.strip()
        }
        self.assertNotIn(6, configurable_c6_pins)
        self.assertNotIn(7, configurable_c6_pins)
        self.assertIn(4, configurable_c6_pins)
        self.assertIn(5, configurable_c6_pins)

    def test_stored_actuators_fail_closed_before_invalid_pins_are_driven(self) -> None:
        # An actuator on a pin this board cannot drive is kept in the file and
        # left out of the live graph before setup() could drive it.
        runs = block_after(self.config, r"bool\s+storedFeatureRuns\s*\(")
        actuator = runs[runs.index('strcmp(group, "ACTUATOR")') :]
        self.assertOrdered(
            actuator,
            "validOutputPin(output.as<unsigned int>())",
            "return false;",
            "validInputPin(input.as<unsigned int>())",
            "return false;",
            "return true;",
        )
        load = block_after(self.config, r"ConfigOnofre\s*&\s*ConfigOnofre::load\s*\(")
        self.assertOrdered(
            load,
            "if (!storedFeatureRuns(*this, d.as<JsonObjectConst>()))",
            "continue;",
            "actuator.setup();",
        )

    def test_new_template_features_validate_input_capable_pins(self) -> None:
        prepare = block_after(self.templates, r"int\s+prepareNewFeature\s*\(")
        virtual = block_after(self.templates, r"int\s+prepareNewActuator\s*\(")
        self.assertGreaterEqual(prepare.count("config.validSensorPin("), 2)
        self.assertGreaterEqual(virtual.count("config.validInputPin("), 2)
        self.assertNotIn("config.validPin(", prepare)
        self.assertNotIn("config.validPin(", virtual)

    def test_sensor_input_count_is_a_driver_contract(self) -> None:
        expected_count = block_after(
            self.sensor_header,
            r"static\s+size_t\s+expectedInputCount\s*\(",
        )
        self.assertRegex(
            expected_count,
            r"case\s+DHT_11\s*:\s*"
            r"case\s+DHT_21\s*:\s*"
            r"case\s+DHT_22\s*:\s*"
            r"case\s+PIR\s*:\s*"
            r"case\s+RAIN\s*:\s*"
            r"case\s+DOOR\s*:\s*"
            r"case\s+WINDOW\s*:\s*"
            r"case\s+DS18B20\s*:\s*"
            r"return\s+1\s*;",
        )
        self.assertRegex(
            expected_count,
            r"case\s+PZEM_004T_V03\s*:\s*"
            r"case\s+PZEM_004T_V01\s*:\s*"
            # A driver a build leaves out (Features.h) has no count there: unknown, refused.
            r"(?:#ifdef\s+WITH_HAN\s*)?case\s+HAN\s*:\s*(?:#endif\s*)?"
            r"case\s+LTR303X\s*:\s*"
            r"case\s+SHT4X\s*:\s*"
            r"(?:#ifdef\s+WITH_TMF882X\s*)?case\s+TMF882X\s*:\s*(?:#endif\s*)?"
            r"case\s+HCSR04\s*:\s*"
            r"(?:#ifdef\s+WITH_LD2410\s*)?case\s+LD2410\s*:\s*(?:#endif\s*)?"
            r"case\s+LD2420\s*:\s*"
            r"case\s+LD2412\s*:\s*"
            r"case\s+LDC1612\s*:\s*"
            r"case\s+TOFSENSE\s*:\s*"
            r"case\s+SEN0676\s*:\s*"
            r"return\s+2\s*;",
        )
        self.assertRegex(
            expected_count,
            r"case\s+INVALID_SENSOR\s*:\s*default\s*:\s*return\s+0\s*;",
        )
        # A network driver owns no GPIO. Its zero is not "unknown": callers that
        # reject a zero count must ask isPinless() first.
        self.assertRegex(
            expected_count,
            r"case\s+DEYE_SOLARMAN\s*:\s*return\s+0\s*;",
        )
        pinless = block_after(
            self.sensor_header, r"static\s+bool\s+isPinless\s*\("
        )
        self.assertIn(
            "return sensorDriver == DEYE_SOLARMAN || sensorDriver == DEYE_BLE;", pinless
        )

    def test_water_meter_totaliser_survives_a_configuration_save(self) -> None:
        # The coil counts turns of a target and knows nothing of the water that ran
        # before it was fitted, so the total is typed in from the meter's own dial.
        # That makes it one of the very few live values a config save may overwrite —
        # and it must be left alone when absent, or a panel that does not know the
        # field would reset somebody's meter reading to zero.
        update = block_after(self.config, r"ConfigUpdateResult ConfigOnofre::update\(JsonObject &root, JsonVariant &responseRoot\)")
        self.assertIn("if (sensor.driver == SensorDriver::LDC1612)", update)
        self.assertIn('JsonVariantConst liters = feature["waterLiters"];', update)
        self.assertIn("if (liters.is<double>() || liters.is<unsigned int>())", update)
        # And it has to be written to flash, or a reboot loses the count.
        self.assertIn('a["waterLiters"] = ss.waterLiters;', self.config)
        self.assertIn('sensor.waterLiters = d["waterLiters"] | 0.0;', self.config)

    def test_garage_sensor_can_be_inverted_without_touching_existing_gates(self) -> None:
        # Some gates have a normally closed contact, or the sensor at the open end,
        # so the app showed them open when closed. The fix is a per-gate option,
        # off unless set, and an app that does not know it must not clear it.
        self.assertIn("bool sensorInverted{false};", self.actuator_header)
        self.assertIn("return (high != sensorInverted) ? OFF_OPEN : ON_CLOSE;", self.actuator_header)
        actuator = firmware_source.read(ACTUATOR_SOURCE)
        self.assertIn("a.state = a.garageStateFromSensor(digitalRead(btn.getPin()));", actuator)
        self.assertIn("state = garageStateFromSensor(digitalRead(inputs[0]));", actuator)
        self.assertNotIn("? OFF_OPEN : ON_CLOSE", actuator)
        self.assertIn('actuator.sensorInverted = d["sensorInverted"] | false;', self.config)
        update = block_after(self.config, r"ConfigUpdateResult ConfigOnofre::update\(JsonObject &root, JsonVariant &responseRoot\)")
        self.assertIn("if (invertedValue.is<bool>())", update)
        self.assertIn("else if (inputsChanged || driverChanged || gateSensorFlipped)", update)
        panel = panel_js()
        self.assertIn('data-f="sensorInverted"', panel)

    def test_cloud_can_flip_a_gate_sensor_and_nothing_else(self) -> None:
        # The apps reach a board only through the cloud. The one remote config
        # command is a gate's sensor sense: never pins, never a whole config.
        cloud = firmware_source.read(CLOUD_SOURCE)
        self.assertIn('strncmp(command.payload, "SENSOR_INVERTED:", 16) == 0', cloud)
        self.assertIn("config.setGarageSensorInverted(command.payload + 16)", cloud)
        setter = block_after(self.config, r"ConfigUpdateResult ConfigOnofre::setGarageSensorInverted\(const char \*argument\)")
        self.assertIn("!a.isGarage()", setter)
        self.assertIn("(colon[1] != '0' && colon[1] != '1')", setter)
        self.assertIn("persist()", setter)
        self.assertNotIn("update(", setter)

    def test_water_meter_writes_off_the_feature_lease(self) -> None:
        persist_total = block_after(
            self.sensors, r"void\s+Sensor::persistWaterTotal\s*\(\s*\)",
        )
        # This runs inside loopSensors(), which holds the feature lease for as
        # long as it takes, and writing the configuration file is hundreds of
        # milliseconds of LittleFS. Doing it here answers every web request
        # "busy" for that whole window, so the main loop does it once the lease
        # is free. The contract this replaced asked for the opposite -- a
        # synchronous write that could report its own failure -- and was
        # written before the lease was introduced.
        self.assertIn("config.requestSaveConfiguration();", persist_total)
        self.assertNotIn("config.persist()", persist_total)
        self.assertEqual(persist_total.count("waterUnsavedTurns = 0;"), 1)

    def test_water_meter_reaches_home_assistant_as_water(self) -> None:
        # device_class water plus state_class total_increasing is what Home
        # Assistant's water dashboard looks for; with those two it appears there on
        # its own, with no template or helper for anybody to write.
        block = block_after(self.homeassistant, r"void addToHomeAssistant\(Sensor &s\)")
        self.assertIn('object["dev_cla"] = "water";', block)
        self.assertIn('object["stat_cla"] = "total_increasing";', block)
        self.assertIn('object["unit_of_meas"] = "L";', block)
        # And the flow as its own entity, which is a measurement rather than a total.
        self.assertIn('object["dev_cla"] = "volume_flow_rate";', block)
        self.assertIn('object["unit_of_meas"] = "L/min";', block)

    def test_water_meter_counts_on_the_residual_not_the_raw_value(self) -> None:
        # Measured against a real meter's register: comparing the raw value with the
        # slow average lost one turn in seven, because a shallow cycle riding on a
        # moving average never reached a fixed offset from it.
        block = block_after(self.sensors, r"case LDC1612:")
        # The high-pass is a fixed-point accumulator, not a plain average with a
        # divisor: the ten-minute time constant is 32,768 samples, and integer
        # `+= diff / 32768` truncates to zero and never moves the baseline.
        # Back to 5.1 s: shift 15 measured 5% against the dial where this
        # measures 65%, because a long constant leaves the residual with a slow
        # offset and the hysteresis never rearms.
        self.assertIn("kWaterSlowShift = 8;", block)
        self.assertIn("waterSlowScaled += value - (waterSlowScaled >> kWaterSlowShift);", block)
        # Two amplitude windows, and the detector takes the larger. A three-second
        # window measures a flush perfectly and a leak not at all: simulated
        # against three hours of real night samples, the old single window found
        # one litre where ten had passed, and this pair found eleven.
        # The long window is measured but must not feed the trigger: doing so
        # inflated how far the residual had to fall to rearm.
        self.assertIn("(void)longAmplitude;", block)
        self.assertIn("kWaterLongPeriodMs = 1200000ul;", block)
        # Eight seconds, measured: three saw 42% of a 12.7 s revolution and the
        # device counted 9 litres of 35, while eight recovers 11 turns of 12 in
        # simulation over real bursts. Fifteen counts fewer again, because a
        # larger amplitude means a larger trigger and a harder rearm.
        self.assertIn("millis() - waterWindowStart > 8000ul", block)
        # Fast attack: the amplitude has to rise the moment the signal does.
        # Recomputed only at window boundaries it still described the silence
        # before a draw — the first turn was judged with 605-850 where the
        # settled figure was 1800, against a floor of 600, and about one litre
        # per draw was lost.
        self.assertIn("const long liveSpan = waterResidualMax - waterResidualMin;", block)
        self.assertIn("if (liveSpan > waterAmplitude)", block)
        self.assertIn("const long residual = value - waterSlowAverage;", block)
        self.assertIn("const long trigger = waterAmplitude / 10;", block)
        # The guards that follow the comparison may grow; what must not change is
        # that the decision is the residual against its own amplitude.
        self.assertIn("const long trigger = waterAmplitude / 10;", block)
        self.assertRegex(block, r"if \(!waterAbove && residual > trigger")
        # The error flags are not data: a reading taken while the oscillator is
        # unhappy would be counted as a turn.
        clock = block_after(self.sensors, r"long Sensor::ldcWaterRead\(\)")
        self.assertIn("if (msb & 0xF000)", clock)
        self.assertIn("return -1;", clock)

    def test_ld2410_template_preserves_uart_rx_tx_slot_order(self) -> None:
        template = block_after(
            self.templates,
            r"void\s+prepareLD2410\s*\(\s*String\s+name\s*,\s*"
            r"unsigned\s+int\s+rx\s*,\s*unsigned\s+int\s+tx\s*\)",
        )
        creation = block_after(self.templates, r"int\s+prepareNewFeature\s*\(")
        sensor_loop = block_after(self.sensor, r"void\s+Sensor::loop\s*\(\s*\)")
        ld2410_loop = sensor_loop[
            sensor_loop.index("case LD2410:") : sensor_loop.index(
                "#endif", sensor_loop.index("case LD2410:")
            )
        ]

        self.assertIn("sensor.inputs = {rx, tx};", template)
        self.assertNotIn("sensor.inputs = {tx, rx};", template)
        self.assertIn("prepareLD2410(name, input1, input2);", creation)
        self.assertRegex(
            ld2410_loop,
            r"Serial1\.begin\(256000,\s*SERIAL_8N1,\s*inputs\[0\],\s*"
            r"inputs\[1\]\)",
        )

    def test_new_sensor_creation_rejects_unsupported_drivers(self) -> None:
        prepare = block_after(self.templates, r"int\s+prepareNewFeature\s*\(")
        validation_gate = prepare[: prepare.index("if (!config.validSensorPin")]
        for driver in (
            "DHT_11",
            "DHT_21",
            "DHT_22",
            "DS18B20",
            "DOOR",
            "WINDOW",
            "PIR",
            "HCSR04",
            "RAIN",
            "LD2410",
            "PZEM_004T_V03",
            "PZEM_004T_V01",
        ):
            self.assertIn(f"case SensorDriver::{driver}:", validation_gate)
        self.assertRegex(
            validation_gate,
            r"default\s*:\s*return\s+3\s*;\s*\}",
        )
        self.assertGreaterEqual(prepare.count("default:"), 2)
        self.assertGreaterEqual(prepare.count("return 3;"), 2)

    def test_hcsr04_case_cannot_fall_through_into_han(self) -> None:
        sensor_loop = block_after(self.sensor, r"void\s+Sensor::loop\s*\(\s*\)")
        hcsr04 = sensor_loop[
            sensor_loop.index("case HCSR04:") : sensor_loop.index("case HAN:")
        ]
        # Only the guards of the modules around it (Features.h) may follow.
        self.assertRegex(hcsr04, r"}\s*break\s*;\s*(?:#endif\s*)?(?:#ifdef\s+WITH_HAN\s*)?$")

    def test_sensor_runtime_topology_guards_fail_closed_before_pin_access(self) -> None:
        topology = block_after(
            self.sensor_header,
            r"bool\s+hasRuntimeInputTopology\s*\(\s*\)\s+const",
        )
        sensor_loop = block_after(self.sensor, r"void\s+Sensor::loop\s*\(\s*\)")

        self.assertRegex(
            topology,
            r"case\s+DHT_11\s*:[\s\S]*?case\s+HCSR04\s*:\s*"
            r"return\s+inputs\.size\(\)\s*==\s*expectedInputCount\(driver\)",
        )
        self.assertRegex(topology, r"default\s*:\s*return\s+false\s*;")
        self.assertOrdered(
            sensor_loop,
            "if (!ready)",
            "if (!hasRuntimeInputTopology())",
            "setError();",
            "return;",
            "if (!wifiConnected() && !accumulatesTotal(driver))",
            "switch (driver)",
        )

    def test_sensor_pin_validation_matches_the_electrical_role(self) -> None:
        validator = block_after(
            self.header,
            r"bool\s+validSensorPin\s*\(\s*SensorDriver\s+driver",
        )
        self.assertRegex(
            validator,
            r"case\s+SensorDriver::PIR\s*:\s*"
            r"return\s+slot\s*==\s*0\s*&&\s*validInputPin",
        )
        self.assertRegex(
            validator,
            r"case\s+SensorDriver::HCSR04\s*:\s*"
            r"return\s+slot\s*<\s*2\s*&&\s*\(slot\s*==\s*0\s*\?\s*"
            r"validOutputPin\(pin\)\s*:\s*validInputPin",
        )
        self.assertRegex(
            validator,
            r"case\s+SensorDriver::LD2410\s*:\s*"
            r"case\s+SensorDriver::LD2420\s*:\s*"
            r"case\s+SensorDriver::LD2412\s*:\s*"
            r"case\s+SensorDriver::TOFSENSE\s*:\s*"
            r"case\s+SensorDriver::SEN0676\s*:\s*"
            r"case\s+SensorDriver::PZEM_004T_V03\s*:\s*"
            r"case\s+SensorDriver::PZEM_004T_V01\s*:\s*"
            r"return\s+slot\s*<\s*2\s*&&\s*\(slot\s*==\s*0\s*\?\s*"
            r"validInputPin\(pin\)\s*:\s*validOutputPin",
        )
        han = validator[
            validator.index("case SensorDriver::HAN:") :
            validator.index("case SensorDriver::DHT_11:")
        ]
        esp32_han, esp8266_han = esp32_branches(han)
        self.assertRegex(
            esp32_han,
            r"slot\s*==\s*0\s*\?\s*validInputPin\(pin\)\s*:\s*"
            r"validOutputPin",
        )
        self.assertRegex(
            esp8266_han,
            r"slot\s*==\s*0\s*\?\s*validOutputPin\(pin\)\s*:\s*"
            r"validInputPin",
        )
        self.assertRegex(
            validator,
            r"case\s+SensorDriver::DHT_11\s*:\s*"
            r"case\s+SensorDriver::DHT_21\s*:\s*"
            r"case\s+SensorDriver::DHT_22\s*:\s*"
            r"case\s+SensorDriver::RAIN\s*:\s*"
            r"case\s+SensorDriver::DOOR\s*:\s*"
            r"case\s+SensorDriver::WINDOW\s*:\s*"
            r"case\s+SensorDriver::DS18B20\s*:\s*"
            r"return\s+slot\s*==\s*0\s*&&\s*validOutputPin",
        )
        self.assertRegex(
            validator,
            r"case\s+SensorDriver::LTR303X\s*:\s*"
            r"case\s+SensorDriver::SHT4X\s*:\s*"
            r"case\s+SensorDriver::TMF882X\s*:\s*"
            r"case\s+SensorDriver::LDC1612\s*:\s*"
            r"(//[^\n]*\n\s*)*"
            r"return\s+slot\s*<\s*2\s*&&\s*\(?validOutputPin",
        )
        self.assertRegex(
            validator,
            r"case\s+SensorDriver::INVALID_SENSOR\s*:\s*default\s*:"
            r"\s*return\s+false",
        )
        # The inverter driver has no pin slot at all.
        self.assertRegex(
            validator,
            r"case\s+SensorDriver::DEYE_SOLARMAN\s*:\s*return\s+false\s*;",
        )

        claim = block_after(self.config, r"struct\s+PinClaim")
        role_check = block_after(self.config, r"bool\s+validPinForRole\s*\(")
        self.assertIn("SensorDriver sensorDriver", claim)
        self.assertIn("cfg.validSensorPin(claim.sensorDriver", role_check)

    def test_fixed_runtime_sensors_claim_the_physical_bus_and_reject_fake_remaps(self) -> None:
        fixed = block_after(
            self.sensor_header,
            r"static\s+bool\s+fixedRuntimeInputs\s*\(",
        )
        self.assertRegex(
            fixed,
            r"case\s+LTR303X\s*:\s*case\s+SHT4X\s*:\s*"
            r"case\s+TMF882X\s*:[\s\S]*?DefaultPins::SDA[\s\S]*?"
            r"DefaultPins::SCL[\s\S]*?return\s+true",
        )
        self.assertRegex(
            fixed,
            r"case\s+HAN\s*:[\s\S]*?SensorRuntimePins::HAN_RX[\s\S]*?"
            r"SensorRuntimePins::HAN_TX[\s\S]*?return\s+true",
        )
        self.assertRegex(
            fixed,
            r"case\s+PZEM_004T_V01\s*:[\s\S]*?"
            r"SensorRuntimePins::PZEM_V01_RX[\s\S]*?"
            r"SensorRuntimePins::PZEM_V01_TX[\s\S]*?return\s+true",
        )

        in_use = block_after(
            self.header, r"bool\s+pinInUse\s*\(",
        )
        self.assertOrdered(
            in_use,
            "Sensor::fixedRuntimeInputs(s.driver, claimedInputs)",
            "claimedInputs = s.inputs;",
            "for (auto p : claimedInputs)",
        )

        preflight = block_after(
            self.config, r"ConfigUpdateResult\s+preparePinUpdate\s*\(",
        )
        sensor_plan = block_after(
            preflight,
            r"for\s*\(\s*const\s+auto\s*&sensor\s*:\s*cfg\.sensors\s*\)",
        )
        self.assertOrdered(
            sensor_plan,
            "Sensor::fixedRuntimeInputs(sensor.driver, plan.oldInputs)",
            "plan.oldInputs = sensor.inputs;",
            "plan.inputs = plan.oldInputs;",
        )
        # A different pair is still a remap and is refused. The pair already
        # stored (an older template wrote GPIO14/13 while the UART is 21/7)
        # is not: it is folded onto the pins the driver opens. plan.oldInputs
        # is that same pair, so the fold does not set restartRequired.
        self.assertOrdered(
            preflight,
            "const bool fixedPins =",
            "Sensor::fixedRuntimeInputs(plan->sensorDriver, fixedInputs);",
            "if (fixedPins && pins != fixedInputs)",
            "pins != stored->inputs",
            "return ConfigUpdateResult::INVALID_PIN;",
            "if (fixedPins)",
            "pins = fixedInputs;",
            "plan.restartRequired = plan.oldInputs != plan.inputs;",
        )

    def test_han_template_stores_the_uart_the_driver_opens(self) -> None:
        # ESP32C3_HAN inherits the classic table and must not switch to the
        # XIAO one: that table reserves GPIO7 as I2C SCL, and GPIO7 is the
        # meter's TX.
        ini = (ROOT / "platformio.ini").read_text(encoding="utf-8")
        han_env = ini.split("[env:ESP32C3_HAN]", 1)[1].split("\n[", 1)[0]
        self.assertNotIn("-D ESP32C3", han_env)
        led_env = ini.split("[env:ESP32C3_LED_DEBUG]", 1)[1].split("\n[", 1)[0]
        self.assertIn("-D ESP32C3", led_env)

        classic = self.constants.split(
            "#if defined(ESP32) && !defined(ESP32C6) && !defined(ESP32C3)", 1
        )[1].split("#endif", 1)[0]
        self.assertIn("constexpr int HAN_RX{21u};", classic)
        self.assertIn("constexpr int HAN_TX{7u};", classic)
        self.assertNotIn("HAN_RX{14u}", classic)
        self.assertNotIn("HAN_TX{13u}", classic)
        self.assertIn(
            "static_assert(static_cast<unsigned int>(DefaultPins::HAN_RX) == SensorRuntimePins::HAN_RX",
            self.sensor_header,
        )

        prepared = block_after(self.templates, r"void\s+prepareHAN\s*\(\s*\)")
        esp32_han, esp8266_han = esp32_branches(prepared)
        self.assertIn("SensorRuntimePins::HAN_RX", esp32_han)
        self.assertIn("SensorRuntimePins::HAN_TX", esp32_han)
        self.assertNotIn("DefaultPins::HAN_RX", esp32_han)
        self.assertIn("DefaultPins::HAN_RX", esp8266_han)
        self.assertIn("DefaultPins::HAN_TX", esp8266_han)
        self.assertIn("sensor.inputs = {hanRx, hanTx};", prepared)

        published = block_after(
            self.config, r"void\s+writePublishedSensorInputs\s*\("
        )
        self.assertOrdered(
            published,
            "Sensor::fixedRuntimeInputs(sensor.driver, pins)",
            "pins = sensor.inputs;",
        )
        for writer in (
            block_after(self.config, r"bool\s+ConfigOnofre::backup\s*\("),
            block_after(self.config, r"void\s+ConfigOnofre::json\s*\("),
        ):
            self.assertIn("writePublishedSensorInputs(inputs,", writer)

        restore = block_after(
            self.config, r"ConfigUpdateResult\s+ConfigOnofre::stageRestore\s*\("
        )
        sensor_restore = restore[
            restore.index('else if (group.equals("SENSOR"))') :
            restore.index('storedFeature["driver"] = plan.sensorDriver;')
        ]
        self.assertOrdered(
            sensor_restore,
            "Sensor::fixedRuntimeInputs(plan.sensorDriver, fixedInputs)",
            "plan.inputs != fixedInputs",
            "plan.inputs = fixedInputs;",
        )
        self.assertNotIn("return ConfigUpdateResult::INVALID_PIN;", sensor_restore)

    def test_sensor_target_capability_fails_closed_in_validation_and_runtime(self) -> None:
        capability = block_after(
            self.sensor_header,
            r"static\s+bool\s+isSupportedOnCurrentTarget\s*\(",
        )
        self.assertIn("case INVALID_SENSOR:", capability)
        self.assertRegex(capability, r"default\s*:\s*return\s+false")
        self.assertRegex(
            capability,
            r"#ifdef\s+ESP8266[\s\S]*?TMF882X[\s\S]*?LD2410[\s\S]*?"
            r"return\s+false",
        )
        self.assertRegex(
            capability,
            r"CONFIG_IDF_TARGET_ESP32C6[\s\S]*?CONFIG_IDF_TARGET_ESP32C3"
            r"[\s\S]*?PZEM_004T_V01[\s\S]*?return\s+false",
        )

        validator = block_after(
            self.header,
            r"bool\s+validSensorPin\s*\(",
        )
        topology = block_after(
            self.sensor_header,
            r"bool\s+hasRuntimeInputTopology\s*\(\s*\)\s+const",
        )
        preflight = block_after(
            self.config, r"ConfigUpdateResult\s+preparePinUpdate\s*\(",
        )
        self.assertIn("Sensor::isSupportedOnCurrentTarget", validator)
        self.assertIn("isSupportedOnCurrentTarget(driver)", topology)
        self.assertIn("Sensor::isSupportedOnCurrentTarget", preflight)

    def test_i2c_discovery_is_deferred_deduplicated_and_saved_once(self) -> None:
        sensor_loop = block_after(self.sensor, r"void\s+Sensor::loop\s*\(\s*\)")
        pzem = sensor_loop[
            sensor_loop.index("case PZEM_004T_V03:") :
            sensor_loop.index("case PZEM_004T_V01:")
        ]
        self.assertIn("config.requestI2cDiscovery();", pzem)
        self.assertNotIn("config.i2cDiscovery();", pzem)

        service = block_after(
            self.config,
            r"void\s+ConfigOnofre::serviceDeferredI2cDiscovery\s*\(\s*\)",
        )
        self.assertOrdered(
            service,
            "i2cDiscoveryRequested.exchange(false",
            'if (!tryBeginFeatureAccess("i2cDiscovery"))',
            "requestI2cDiscovery();",
            "i2cDiscovery();",
            "endFeatureAccess();",
        )
        features_task = block_after(self.main, r"void\s+featuresTask\s*\(")
        self.assertOrdered(
            features_task,
            "config.loopSensors();",
            "config.serviceDeferredI2cDiscovery();",
        )
        main_loop = block_after(self.main, r"void\s+loop\s*\(\s*\)")
        self.assertOrdered(
            main_loop,
            "config.loopSensors();",
            "config.serviceDeferredI2cDiscovery();",
        )

        discovery = block_after(
            self.config, r"void\s+ConfigOnofre::i2cDiscovery\s*\(\s*\)",
        )
        self.assertEqual(discovery.count("persist()"), 1)
        self.assertIn("if (!persist())", discovery)
        self.assertIn("bool needsSave = false;", discovery)
        tmf_start = discovery.index("Discovery::I2C_TMF880X_ADDRESS")
        tmf = discovery[tmf_start:]
        self.assertOrdered(
            tmf,
            "if (!isSensorExists(address))",
            "prepareTMF882X(address);",
            "needsSave = true;",
        )
        self.assertIn("if (display == nullptr)", discovery)
        self.assertIn("delete candidate;", discovery)

    def test_sensor_pin_changes_are_inert_until_controlled_restart(self) -> None:
        preflight = block_after(
            self.config, r"ConfigUpdateResult\s+preparePinUpdate\s*\("
        )
        self.assertRegex(
            preflight,
            r"for\s*\(\s*auto\s*&\s*plan\s*:\s*plans\s*\)\s*"
            r"if\s*\(\s*plan\.kind\s*==\s*FeatureKind::SENSOR\s*\)\s*"
            r"plan\.restartRequired\s*=\s*plan\.oldInputs\s*!=\s*plan\.inputs",
        )

        update = block_after(
            self.config, r"ConfigUpdateResult\s+ConfigOnofre::update\s*\("
        )
        self.assertOrdered(
            update,
            "sensor->deactivateForConfigUpdate();",
            "releaseChangedOutputs",
            "sensor.inputs = plan->inputs;",
            "restartRequired = true;",
        )
        self.assertIn("bool ready = true;", self.sensor_header)
        sensor_loop = block_after(self.sensor, r"void\s+Sensor::loop\s*\(\s*\)")
        # A totaliser keeps counting with the network down: the reading is the
        # state, nobody else counts the litres, and a skipped one is water that
        # disappears from the total. Three hours offline cost exactly that.
        self.assertOrdered(
            sensor_loop, "if (!ready)",
            "if (!wifiConnected() && !accumulatesTotal(driver))")
        self.assertIn(
            "static bool accumulatesTotal(SensorDriver driver)", self.sensor_header)
        self.assertIn("driver == SensorDriver::LDC1612", self.sensor_header)
        config_loop = block_after(
            self.config, r"void\s+ConfigOnofre::loopSensors\s*\(\s*\)"
        )
        self.assertOrdered(
            config_loop,
            'if (!tryBeginFeatureLoopAccess("loopSensors"))',
            "if (!sensor.ready)",
            "endFeatureAccess();",
            "return;",
            "s.loop();",
            "endFeatureAccess();",
        )

    def test_feature_access_lease_is_non_reentrant_and_non_blocking(self) -> None:
        begin = block_after(
            self.config, r"bool\s+ConfigOnofre::tryBeginFeatureAccess\s*\([^)]*\)"
        )
        esp32, esp8266 = esp32_branches(begin)
        self.assertOrdered(
            esp32,
            "bool expected = false;",
            "featureAccessInProgress.compare_exchange_strong",
            "return false;",
            "return true;",
        )
        self.assertIn("std::memory_order_acquire", esp32)
        self.assertIn("std::memory_order_relaxed", esp32)
        self.assertOrdered(
            esp8266,
            "if (featureAccessInProgress)",
            "return false;",
            "featureAccessInProgress = true;",
            "return true;",
        )
        for branch in (esp32, esp8266):
            self.assertNotRegex(branch, r"\bwhile\s*\(")
            self.assertNotRegex(branch, r"\b(?:delay|yield|vTaskDelay)\s*\(")

        end = block_after(
            self.config, r"void\s+ConfigOnofre::endFeatureAccess\s*\(\s*\)"
        )
        end_esp32, end_esp8266 = esp32_branches(end)
        self.assertIn(
            "featureAccessInProgress.store(false, std::memory_order_release)",
            end_esp32,
        )
        self.assertIn("featureAccessInProgress = false;", end_esp8266)

    def test_discovery_never_publishes_an_empty_state(self) -> None:
        # Observed on a live broker: a freshly booted device published a
        # zero-byte payload to its own state topic before any reading existed.
        # A value template over an empty payload fails, so the entity goes
        # unknown and Home Assistant logs an error on every reconnect — and a
        # zero-byte retained publish also deletes the retained state, leaving a
        # later-starting Home Assistant with no value at all.
        body = block_after(self.homeassistant, r"void\s+initHomeAssistantDiscovery\s*\(")
        self.assertIn("if (ss.state.length() > 0)", body)
        # The entity must claim the topic before its state is sent.
        self.assertLess(
            body.index("addToHomeAssistant(ss);"),
            body.index("publishOnMqtt(ss.readTopic"),
            "state is published before the entity that claims the topic exists",
        )

    def test_the_water_detector_refuses_impossible_and_unsettled_turns(self) -> None:
        # Measured on a bench board: the first amplitude window after boot read
        # 43,721,205 against a working signal of roughly 1,500, because the slow
        # average starts at the raw reading and needs three time constants to
        # catch up. Counting during that window invents turns out of nothing.
        sensors = self.sensors
        self.assertIn("kWaterWarmupMs", sensors)
        self.assertIn("waterPrimedAt = millis();", sensors)
        warmup = sensors[sensors.index("kWaterWarmupMs") :][:600]
        self.assertIn("waterAmplitude = 0;", warmup)
        self.assertIn("return;", warmup)

        # A DN15 meter turns once per litre and cannot exceed its overload flow,
        # so turns closer together than a second are not water.
        # The gate must come from the meter's rating: Q4 = 52 L/min is one turn
        # every 1.15 s, so a one-second gate admits an impossible 60 L/min — and
        # a bench board duly reported 58.88 L/min through it.
        # The first amplitude window after warm-up is half-filled and read 4,404
        # on a real board where the settled figure was about 170, inventing one
        # litre per restart. Wait for a whole window.
        # The threshold is measured by the device, not compiled in: this firmware
        # ships to meters, mounts and coil distances nobody here has seen, and a
        # constant chosen by hand was wrong twice — 800 (taken while the sensor
        # was being handled) cost a litre in seven on a real flush.
        self.assertNotIn("kWaterNoiseFloor", sensors)
        self.assertIn("updateWaterFloor();", sensors)
        self.assertIn("waterAmplitude > waterFloor", sensors)
        floor = block_after(sensors, r"void\s+Sensor::updateWaterFloor\s*\(")
        # Two buckets: a sliding window in constant memory.
        self.assertIn("waterQuietPrev = waterQuietNow;", floor)
        self.assertIn("long floor = quiet * 2;", floor)
        # The CEILING of the quiet amplitude, not its minimum. Twice the minimum
        # was tried on a real meter whose quiet level wanders between 125 and 266
        # counts: it put the threshold at 250, in the middle of the noise, left
        # the detector permanently armed and counted ten phantom litres in an
        # hour. The comparison must therefore keep the largest quiet sample.
        self.assertIn("waterAmplitude > waterQuietNow", floor)
        self.assertIn("waterAmplitude < waterFloor", floor)
        self.assertIn("waterQuietPrev > quiet", floor)
        # And it must start high: a threshold that begins low invents water,
        # while one that begins high only delays it until the ceiling is known.
        self.assertIn("long waterFloor = 600;", self.sensor_header)
        # The cap comes from the measured flowing amplitude (806), so the
        # threshold can never climb above a real signal — which is what keeps a
        # steady leak from teaching the minimum its own level and silencing it.
        # Since the guided calibration both bounds live in WaterCalibration.h,
        # where a calibrated meter replaces 600 with its own flowing amplitude.
        self.assertIn("watercal::floorFor(quiet, waterCalibrated() ? waterSignal : 0)", floor)
        calibration = (ROOT / "include" / "WaterCalibration.h").read_text(encoding="utf-8")
        self.assertIn("kFloorMaxUncalibrated = 600;", calibration)
        self.assertIn("kFloorMin = 300;", calibration)
        # The chosen threshold travels with the reading, so an installation can be
        # judged from its own numbers.
        self.assertIn('obj["floor"] = waterFloor;', sensors)

        self.assertIn("waterWindowsSettled < 2", sensors)
        self.assertIn("waterWindowsSettled = 0;", sensors)

        self.assertIn("kWaterMinTurnIntervalMs = 1200ul;", sensors)
        self.assertIn("!tooSoon", sensors)

        # The amplitude travels with the reading: the noise floor was calibrated
        # at one meter, and a count is only trustworthy if the signal behind it
        # can be seen. Bench idle noise measured 7,254 against a floor of 800.
        self.assertIn('obj["amplitude"] = waterAmplitude;', sensors)

        # A window far above anything water can produce is a glitch. Measured on
        # an installed meter, a real draw is about five times the quiet ceiling;
        # a window of 90,911 counts counted a litre that never flowed.
        # Division, not multiplication: while the filter settles the ceiling can
        # reach tens of millions, and 43e6 * 50 overflows a 32-bit long into a
        # negative value, which rejects every window instead of the absurd ones.
        self.assertIn("waterAmplitude / 50 > waterQuietNow", sensors)
        # And a reading of zero is not a reading: that is what the LDC1612
        # answers before its first conversion completes, and seeding the
        # baseline with it blinded the detector for an hour after each restart.
        self.assertIn("if (value <= 0)", sensors)

        # Whatever has not reached disk is lost on a restart, so the checkpoint
        # bounds how much water a power cut can erase. A hundred litres was too
        # generous: two litres vanished across one installation's power cycles.
        self.assertIn("if (waterUnsavedTurns >= 10)", sensors)

    def test_every_sensor_driver_is_named_in_the_topology_switch(self) -> None:
        # A driver missing from hasRuntimeInputTopology() falls through to
        # default:false, which marks the sensor permanently failed. Worse, the
        # log then blamed the pin count and printed "expected 2, found 2",
        # because a count mismatch was assumed to be the only way to get here.
        header = self.sensor_header
        members = re.search(r"enum\s+SensorDriver\s*\{(.*?)\}", header, re.S)
        self.assertIsNotNone(members)
        names = [
            entry.split("=")[0].strip()
            for entry in members.group(1).split(",")
            if entry.split("=")[0].strip()
        ]
        self.assertIn("LDC1612", names)

        start = header.index("bool hasRuntimeInputTopology() const")
        body = header[start : header.index("\n  }", start)]
        missing = [name for name in names if f"case {name}:" not in body]
        self.assertEqual(
            missing,
            [],
            f"drivers absent from hasRuntimeInputTopology(): {missing}",
        )

        # The rejection message must not name a count mismatch as the cause.
        self.assertIn("Rejected input topology", self.sensors)
        self.assertNotIn("Invalid input topology", self.sensors)

    def test_the_water_total_survives_every_round_trip(self) -> None:
        # The total is the one value a coil cannot rediscover: it counts turns
        # from the moment it was fitted. It was written to flash but exposed by
        # neither /config nor /backup, so the panel showed zero and a restore
        # dropped the reading without saying so.
        for name, source in (
            ("persist", self.config),
            ("json", self.config),
            ("backup", self.config),
        ):
            self.assertIn("waterLiters", source, name)
        for func in (
            r"bool\s+ConfigOnofre::persist\s*\(",
            r"void\s+ConfigOnofre::json\s*\(",
            r"bool\s+ConfigOnofre::backup\s*\(",
        ):
            body = block_after(self.config, func)
            self.assertIn(
                "waterLiters",
                body,
                f"{func} does not carry the meter total",
            )
            self.assertIn("litersPerTurn", body)

        # The dial has two registers in two colours; the panel must ask for them
        # the same way. A single m3 field with a note saying "copy the red digits
        # too" invited a thousandfold error.
        self.assertIn('data-f="waterCubicWhole"', self.panel)
        self.assertIn('data-f="waterLitresPart"', self.panel)
        self.assertNotIn('data-f="waterCubic"', self.panel)
        self.assertIn('readField("waterCubicWhole") * 1000', self.panel)

        # A meter with the tap shut produces no turns. Without a heartbeat the
        # panel and Home Assistant would show nothing until somebody drew water.
        sensors = self.sensors
        self.assertIn("kWaterPublishInterval", sensors)
        self.assertIn("waterLastPublish", sensors)
        self.assertIn("waterLastPublish = millis();", sensors)

    def test_every_template_upper_bound_tracks_the_last_enum_member(self) -> None:
        # Adding WATER_METER meant raising four separate upper bounds, spread
        # over three files, and missing any one of them rejected the template
        # with a message that named no reason. Every id now goes through one
        # check, templateAvailable(), which names each template and the builds
        # that offer it; the only numeric bound left (restore, before the id is
        # cast) must be the last enum member.
        members = [
            m.strip()
            for m in self.constants[
                self.constants.index("enum Template") : self.constants.index("};")
            ]
            .split("{")[1]
            .split(",")
            if m.strip()
        ]
        last = members[-1]
        self.assertEqual(members[members.index("BOILER"):], ["BOILER", "THERMOSTAT", "LED_STRIP_BOARD", "MOTOR"],
                         "a template was added at the end; decide which builds offer it "
                         "in templateAvailable() and update this test")

        available = self.templates[self.templates.index("bool templateAvailable(int templateId)"):]
        available = available[: available.index("\n}\n")]
        for member in members[1:]:
            self.assertIn(f"case Template::{member}:", available, f"templateAvailable() must name {member}")
        self.assertRegex(
            available,
            r"#if defined\(ESP32\) && defined\(BOILER_SUPPORT\)\s*\n\s*case Template::BOILER:\s*\n\s*case Template::THERMOSTAT:",
        )
        self.assertRegex(available, r"#ifdef LED_STRIP_TEMPLATE\s*\n\s*case Template::LED_STRIP_BOARD:")
        self.assertRegex(available, r"#if defined\(ESP32\) && defined\(ONOFRE_MOTOR\)\s*\n\s*case Template::MOTOR:")

        bound = re.compile(
            r">\s*(?:static_cast\s*<\s*unsigned int\s*>\s*\(\s*)?Template::(\w+)"
        )
        for name, source in (
            ("WebServer.cpp", self.server),
            ("ConfigOnofre.cpp", self.config),
            ("Templates.cpp", self.templates),
        ):
            for found in bound.findall(source):
                self.assertEqual(found, last, f"{name} bounds templates at Template::{found}, not at Template::{last}")
        select = self.templates[self.templates.index("bool templateSelect("):]
        self.assertIn("!templateAvailable(_template)", select[:600])
        self.assertIn("!templateAvailable(templateId)", self.server)
        self.assertIn("!templateAvailable(templateValue.as<int>())", self.config)

    def test_the_water_meter_template_is_offered_in_both_places(self) -> None:
        # A fresh board is configured from the captive portal, whose template
        # list is HTML in the firmware and entirely separate from the panel's.
        # Adding a template to only one of them leaves it unreachable exactly
        # where it is needed most.
        self.assertIn("WATER_METER,", self.constants)
        water_id = (
            self.constants[self.constants.index("enum Template") :]
            .split("};")[0]
            .replace("enum Template", "")
            .strip(" \n{")
            .split(",")
        )
        water_id = [x.strip() for x in water_id if x.strip()].index("WATER_METER")
        self.assertEqual(water_id, 7)

        portal = firmware_source.read(CAPTIVE_PORTAL_HEADER)
        self.assertIn(f'<option value="{water_id}">', portal)
        self.assertRegex(self.panel, r"\{\s*v:\s*7\s*,\s*(?:m:\s*\"water_meter\"\s*,\s*)?n:\s*\"Contador de água\"")

    def test_web_requests_wait_for_the_lease_instead_of_failing_once(self) -> None:
        # Measured on a C6: the feature loops hold the lease for 1-3ms at a
        # time, so a single attempt loses often enough that saving Wi-Fi from
        # the captive portal failed repeatedly. A browser never retries a 409,
        # so the wait has to happen on the device.
        wait = block_after(
            self.config,
            r"bool\s+ConfigOnofre::waitBeginFeatureAccess\s*\([^)]*\)",
        )
        esp32, esp8266 = esp32_branches(wait)
        self.assertIn("delay(2);", esp32)
        self.assertIn("tryBeginFeatureAccess(owner)", esp32)
        # ESP8266 shares one cooperative context with networking: waiting there
        # could never see the holder finish.
        self.assertNotIn("delay(", esp8266)
        self.assertNotIn("while", esp8266)

        # No web handler may keep the one-shot form: that is the bug.
        self.assertNotIn("config.tryBeginFeatureAccess(", self.server)
        self.assertIn("kRequestLeaseWaitMs", self.server)
        self.assertGreaterEqual(
            self.server.count("config.waitBeginFeatureAccess("), 11
        )

        # The main loop and feature loops must NOT wait: they run in the context
        # the waiters are waiting for.
        self.assertNotIn("waitBeginFeatureAccess", self.main)

    def test_a_refused_request_names_the_lease_owner(self) -> None:
        # A "busy" answer with nothing in the log cost a full debugging session:
        # both refusal paths returned before any log statement, so a debug build
        # was as silent as a release one. Keep the owner in the message.
        self.assertIn("void recordFeatureAccessOwner(const char *owner);", self.header)
        self.assertIn("const char *featureAccessOwnerName() const;", self.header)
        self.assertIn("uint32_t featureAccessHeldMs() const;", self.header)

        captive = block_after(self.server, r"void\s+handleRequest\s*\(")
        self.assertOrdered(
            captive,
            'config.waitBeginFeatureAccess("captive", kRequestLeaseWaitMs)',
            "config.featureAccessOwnerName()",
            "config.featureAccessHeldMs()",
            "request->beginResponse(409,",
        )

        busy = block_after(self.server, r"void\s+sendFeatureBusy\s*\(")
        self.assertIn("config.featureAccessOwnerName()", busy)
        self.assertIn("config.featureAccessHeldMs()", busy)

        # Every acquirer carries a name, so the log can never say "web" for work
        # that came from a feature loop or the Wi-Fi task.
        for owner in (
            '"loopSensors"',
            '"loopActuators"',
            '"i2cDiscovery"',
            '"saveConfiguration"',
            '"autoUpdate"',
            '"templateApply"',
        ):
            self.assertTrue(
                owner in self.config or owner in self.main,
                f"lease owner label missing: {owner}",
            )

    def test_single_feature_access_lease_replaces_the_old_nested_gate(self) -> None:
        public_api = self.header[: self.header.index("private:")]
        # The owner label is diagnostics carried by a default argument, so
        # every existing call site still acquires the one non-reentrant lease.
        self.assertIn(
            'bool tryBeginFeatureAccess(const char *owner = "web");', public_api
        )
        self.assertIn("void endFeatureAccess();", public_api)

        obsolete = (
            "pauseFeatureRequests",
            "activeFeatureLoops",
            "configUpdateInProgress",
            "pauseFeatures",
            "resumeFeatures",
            "isLoopFeaturesPaused",
            "beginFeatureLoop",
            "endFeatureLoop",
        )
        for name in obsolete:
            self.assertNotIn(name, self.header)
            self.assertNotIn(name, self.config)

    def test_config_update_writer_delegates_to_the_shared_lease(self) -> None:
        begin = block_after(
            self.config, r"bool\s+ConfigOnofre::tryBeginConfigUpdate\s*\(\s*\)"
        )
        # A save is a person waiting, so it waits for the lease like every other
        # request rather than failing on the first collision.
        self.assertEqual(begin.count("waitBeginFeatureAccess("), 1)
        self.assertRegex(
            begin, r'return\s+waitBeginFeatureAccess\s*\(\s*"configUpdate"'
        )
        self.assertNotIn("featureAccessInProgress", begin)
        self.assertNotIn("#ifdef", begin)

        end = block_after(
            self.config, r"void\s+ConfigOnofre::endConfigUpdate\s*\(\s*\)"
        )
        self.assertEqual(end.count("endFeatureAccess()"), 1)
        self.assertRegex(
            end, r"endFeatureAccess\s*\(\s*\)\s*;"
        )
        self.assertNotIn("featureAccessInProgress", end)
        self.assertNotIn("#ifdef", end)

    def test_pin_arrays_are_strict_and_preserve_absent_fields(self) -> None:
        reader = block_after(
            self.config, r"PinArrayRead\s+readPinArrayStrict\s*\("
        )
        self.assertOrdered(
            reader,
            "value.isUnbound()",
            "return PinArrayRead::ABSENT;",
            "value.is<JsonArrayConst>()",
            "return PinArrayRead::INVALID;",
            "pin.is<unsigned int>()",
            "return PinArrayRead::INVALID;",
            "pin.as<unsigned int>()",
            "return PinArrayRead::VALID;",
        )
        self.assertNotIn("| 0u", reader)

    def test_preflight_enforces_shape_cardinality_and_unique_feature_entries(self) -> None:
        preflight = block_after(
            self.config, r"ConfigUpdateResult\s+preparePinUpdate\s*\("
        )
        self.assertIn("removeValue.is<JsonArrayConst>()", preflight)
        self.assertIn("item.is<const char *>()", preflight)
        self.assertIn("featuresValue.is<JsonArrayConst>()", preflight)
        self.assertIn("feature.is<JsonObjectConst>()", preflight)
        self.assertIn("if (plan->seen)", preflight)
        self.assertOrdered(
            preflight,
            "if (kind != FeatureKind::SENSOR)",
            "pins.size() != plan->oldInputs.size()",
            "Sensor::expectedInputCount(plan->sensorDriver)",
            "if (expectedInputs == 0 && !Sensor::isPinless(plan->sensorDriver))",
            "pins.size() != expectedInputs",
        )
        self.assertIn("pins.size() != plan->oldOutputs.size()", preflight)
        self.assertGreaterEqual(
            preflight.count("return ConfigUpdateResult::PIN_COUNT_MISMATCH;"), 2
        )

    def test_stored_duplicate_ids_are_rejected_before_ambiguous_lookup(self) -> None:
        preflight = block_after(
            self.config, r"ConfigUpdateResult\s+preparePinUpdate\s*\("
        )
        actuator_loop = block_after(
            preflight, r"for\s*\(\s*const\s+auto\s*&actuator\s*:\s*cfg\.actuatores\s*\)"
        )
        sensor_loop = block_after(
            preflight, r"for\s*\(\s*const\s+auto\s*&sensor\s*:\s*cfg\.sensors\s*\)"
        )
        for loop in (actuator_loop, sensor_loop):
            before_push = loop[: loop.index("plans.push_back(plan);")]
            self.assertIn("plans", before_push)
            self.assertRegex(
                before_push,
                r"equals\s*\(|find_if|count_if|duplicate|unique|already",
            )
            self.assertIn(
                "return ConfigUpdateResult::INVALID_REQUEST;", before_push
            )

    def test_final_state_validation_ignores_removed_features(self) -> None:
        preflight = block_after(
            self.config, r"ConfigUpdateResult\s+preparePinUpdate\s*\("
        )
        self.assertIn("if (!plan.removed)", preflight)
        self.assertIn("addClaims(plan, true, after);", preflight)
        self.assertIn("for (size_t i = 0; i < after.size(); i++)", preflight)
        self.assertIn("validPinForRole(cfg, after[i])", preflight)
        self.assertIn("for (size_t j = 0; j < after.size(); j++)", preflight)
        self.assertIn("after[i].pin == after[j].pin", preflight)
        self.assertNotIn("pinsAvailable", self.config)

    def test_only_exact_unchanged_claims_are_grandfathered(self) -> None:
        same_claim = block_after(self.config, r"bool\s+sameClaim\s*\(")
        for identity_field in (
            "left.kind == right.kind",
            "left.role == right.role",
            "left.slot == right.slot",
            "left.pin == right.pin",
            "left.id->equals(*right.id)",
        ):
            self.assertIn(identity_field, same_claim)

        preflight = block_after(
            self.config, r"ConfigUpdateResult\s+preparePinUpdate\s*\("
        )
        self.assertOrdered(
            preflight,
            "if (containsClaim(before, after[i]))",
            "continue;",
            "if (!validPinForRole(cfg, after[i]))",
            "return ConfigUpdateResult::INVALID_PIN;",
            "after[i].pin == after[j].pin",
            "return ConfigUpdateResult::PIN_CONFLICT;",
        )

    def test_preflight_finishes_before_configuration_mutation(self) -> None:
        update = block_after(
            self.config, r"ConfigUpdateResult\s+ConfigOnofre::update\s*\("
        )
        self.assertOrdered(
            update,
            "if (!tryBeginConfigUpdate())",
            "return ConfigUpdateResult::BUSY;",
            "if (!restore)",
            "const ConfigUpdateResult result = preparePinUpdate",
            "if (result != ConfigUpdateResult::OK)",
            "endConfigUpdate();",
            "return result;",
            "releaseChangedOutputs(*this, pinPlans, oldClaims, newClaims);",
            'JsonVariantConst dhcpValue = root["dhcp"];',
            "if (!dhcpValue.isUnbound())",
            "dhcp = dhcpValue.as<bool>();",
        )
        self.assertOrdered(
            update,
            "setupMQTT(true);",
            "root.clear();",
            "if (!persist(&forget))",
            'responseRoot["restartRequired"] = true;',
            "return ConfigUpdateResult::PERSISTENCE_FAILED;",
            "json(responseRoot, true);",
            "endConfigUpdate();",
            "return ConfigUpdateResult::OK;",
        )

    def test_optional_scalars_are_validated_and_applied_as_a_patch(self) -> None:
        validator = block_after(
            self.config, r"bool\s+validateConfigScalarTypes\s*\("
        )
        self.assertIn('JsonVariantConst dhcpValue = root["dhcp"];', validator)
        self.assertIn("!dhcpValue.isUnbound()", validator)
        self.assertIn("!dhcpValue.is<bool>()", validator)
        self.assertIn('JsonVariantConst mqttPortValue = root["mqttPort"];', validator)
        self.assertIn("!mqttPortValue.is<unsigned int>()", validator)
        self.assertRegex(validator, r"port\s*==\s*0\s*\|\|\s*port\s*>\s*65535")

        update = block_after(
            self.config, r"ConfigUpdateResult\s+ConfigOnofre::update\s*\("
        )
        for field, target in (
            ("dhcp", "dhcp"),
            ("nodeId", "nodeId"),
            ("mqttPort", "mqttPort"),
            ("wifiSSID", "wifiSSID"),
        ):
            declaration = re.search(
                rf'JsonVariantConst\s+([A-Za-z_]\w*)\s*=\s*root\["{field}"\];',
                update,
            )
            self.assertIsNotNone(declaration, f"missing patch value for {field}")
            assert declaration is not None
            value_name = declaration.group(1)
            next_value = update.find("JsonVariantConst", declaration.end())
            field_apply = update[
                declaration.end() : next_value if next_value >= 0 else None
            ]
            self.assertOrdered(
                field_apply,
                f"if (!{value_name}.isUnbound())",
                target,
            )

    def test_legacy_backup_is_rejected_before_the_feature_lease(self) -> None:
        update = block_after(
            self.config, r"ConfigUpdateResult\s+ConfigOnofre::update\s*\("
        )
        self.assertOrdered(
            update,
            'JsonVariantConst backupValue = root["backup"];',
            "backupValue.as<bool>()",
            "return ConfigUpdateResult::INVALID_REQUEST;",
            "if (!tryBeginConfigUpdate())",
        )

    def test_atomic_json_persistence_never_deletes_the_known_good_target(self) -> None:
        persist = block_after(
            self.persistence, r"bool\s+persistJsonAtomically\s*\("
        )
        writer = block_after(
            self.persistence, r"bool\s+persistJsonValueAtomically\s*\("
        )
        self.assertNotIn("LittleFS.remove(targetPath)", writer)
        self.assertIn("if (document.overflowed())", persist)
        self.assertIn("persistJsonValueAtomically", persist)
        self.assertOrdered(
            writer,
            "LittleFS.remove(temporaryPath);",
            'LittleFS.open(temporaryPath, "w")',
            "measureJson(value)",
            "serializeJson(value, temporary)",
            "temporary.flush();",
            "temporary.close();",
            "writtenBytes != expectedBytes",
            'LittleFS.open(temporaryPath, "r")',
            "verification.size()",
            "storedBytes != expectedBytes",
            "LittleFS.rename(temporaryPath, targetPath)",
        )

    def test_config_persistence_cannot_hide_per_actuator_json_overflow(self) -> None:
        config_persist = block_after(
            self.config, r"bool\s+ConfigOnofre::persist\s*\("
        )
        actuator_loop = block_after(
            config_persist,
            r"for\s*\(\s*(?:const\s+)?auto\s*&?\s*s\s*:\s*actuatores\s*\)",
        )

        if re.search(r"JsonDocument\s+item\s*;", actuator_loop):
            # Streamed: each feature is its own document, and the writer
            # refuses an overflowed one, failing the whole file.
            self.assertIn("stored = writeFeature(item);", actuator_loop)
            writer_value = block_after(
                self.persistence, r"bool\s+AtomicJsonWriter::value\s*\("
            )
            self.assertOrdered(writer_value, "document.overflowed()", "return ok = false;")
        elif re.search(r"JsonDocument\s+a\s*;", actuator_loop):
            self.assertOrdered(
                actuator_loop,
                "a.overflowed()",
                "return false;",
                "features.add(a);",
            )
        else:
            self.assertRegex(
                actuator_loop,
                r"JsonObject\s+a\s*=\s*features\.add<JsonObject>\s*\(\s*\)\s*;",
            )

    def test_config_and_irrigation_use_separate_atomic_temp_files(self) -> None:
        config_persist = block_after(
            self.config, r"bool\s+ConfigOnofre::persist\s*\("
        )
        irrigation_save = block_after(
            self.irrigation, r"bool\s+Irrigation::save\s*\("
        )
        self.assertRegex(
            config_persist,
            r"AtomicJsonWriter\s+writer\s*\(\s*configFilenames::config\s*,\s*"
            r"configFilenames::configTemporary\s*\)",
        )
        self.assertRegex(
            irrigation_save,
            r"persistJsonAtomically\s*\(\s*configFilenames::irrigation\s*,\s*"
            r"configFilenames::irrigationTemporary\s*,\s*doc\s*\)",
        )

    def test_schedule_replacement_closes_the_old_active_zone_first(self) -> None:
        update = block_after(
            self.irrigation, r"bool\s+Irrigation::update\s*\("
        )
        self.assertOrdered(
            update,
            "if (isRunning())",
            "stop();",
            "programs = parsed;",
        )

    def test_irrigation_replacement_requires_complete_top_level_shape(self) -> None:
        _, validation = self.irrigationValidationPrefix()

        enabled = re.search(
            r'JsonVariantConst\s+(\w+)\s*=\s*root\["enabled"\]\s*;',
            validation,
        )
        skip_on_rain = re.search(
            r'JsonVariantConst\s+(\w+)\s*=\s*root\["skipOnRain"\]\s*;',
            validation,
        )
        programs = re.search(
            r'JsonVariantConst\s+(\w+)\s*=\s*root\["programs"\]\s*;',
            validation,
        )
        self.assertIsNotNone(enabled)
        self.assertIsNotNone(skip_on_rain)
        self.assertIsNotNone(programs)
        assert enabled is not None and skip_on_rain is not None and programs is not None

        self.assertRegex(validation, rf"{enabled.group(1)}\.is<bool>\s*\(\s*\)")
        self.assertRegex(validation, rf"{skip_on_rain.group(1)}\.is<bool>\s*\(\s*\)")
        self.assertRegex(
            validation,
            rf"{programs.group(1)}\.is<JsonArray(?:Const)?>\s*\(\s*\)",
        )
        program_list = re.search(
            rf"JsonArray(?:Const)?\s+(\w+)\s*=\s*{programs.group(1)}"
            rf"\.as<JsonArray(?:Const)?>\s*\(\s*\)\s*;",
            validation,
        )
        if program_list is None:
            size_source = programs.group(1)
        else:
            size_source = program_list.group(1)
        self.assertRegex(
            validation,
            rf"{size_source}\.size\s*\(\s*\)\s*>\s*maxPrograms",
        )
        self.assertIn("return false;", validation)

    def test_irrigation_programs_are_strict_and_ids_are_unique(self) -> None:
        _, validation = self.irrigationValidationPrefix()

        program_value = re.search(
            r"for\s*\(\s*JsonVariant(?:Const)?\s+(\w+)\s*:", validation
        )
        self.assertIsNotNone(program_value)
        assert program_value is not None
        item = program_value.group(1)
        self.assertRegex(validation, rf"{item}\.is<JsonObject(?:Const)?>\s*\(")
        program_object = re.search(
            rf"JsonObject(?:Const)?\s+(\w+)\s*=\s*{item}\.as<JsonObject(?:Const)?>\s*\(",
            validation,
        )
        self.assertIsNotNone(program_object)
        assert program_object is not None
        program = program_object.group(1)

        field_types = {
            "id": r"unsigned int",
            "enabled": r"bool",
            "startMinute": r"unsigned int",
            "weekdays": r"unsigned int",
            "zones": r"JsonArray(?:Const)?",
        }
        values: dict[str, str] = {}
        for field, expected_type in field_types.items():
            declaration = re.search(
                rf'JsonVariantConst\s+(\w+)\s*=\s*{program}\["{field}"\]\s*;',
                validation,
            )
            self.assertIsNotNone(declaration, f"missing required program field {field}")
            assert declaration is not None
            values[field] = declaration.group(1)
            self.assertRegex(
                validation,
                rf"{declaration.group(1)}\.is<{expected_type}>\s*\(\s*\)",
            )

        id_number = re.search(
            rf"(?:const\s+)?unsigned int\s+(\w+)\s*=\s*"
            rf"{values['id']}\.as<unsigned int>\s*\(\s*\)\s*;",
            validation,
        )
        self.assertIsNotNone(id_number)
        assert id_number is not None
        program_id = id_number.group(1)
        self.assertRegex(validation, rf"{program_id}\s*==\s*0")
        self.assertRegex(validation, rf"{program_id}\s*>\s*255")

        start_number = re.search(
            rf"(?:const\s+)?unsigned int\s+(\w+)\s*=\s*"
            rf"{values['startMinute']}\.as<unsigned int>\s*\(\s*\)\s*;",
            validation,
        )
        weekdays_number = re.search(
            rf"(?:const\s+)?unsigned int\s+(\w+)\s*=\s*"
            rf"{values['weekdays']}\.as<unsigned int>\s*\(\s*\)\s*;",
            validation,
        )
        self.assertIsNotNone(start_number)
        self.assertIsNotNone(weekdays_number)
        assert start_number is not None and weekdays_number is not None
        self.assertRegex(validation, rf"{start_number.group(1)}\s*>\s*1439")
        self.assertRegex(validation, rf"{weekdays_number.group(1)}\s*>\s*(?:127|0x7F)")

        self.assertRegex(
            validation,
            r"(?:std::find_if\s*\(\s*parsed\.begin\s*\(\s*\)\s*,\s*"
            r"parsed\.end\s*\(\s*\)|"
            r"for\s*\(\s*const\s+auto\s*&\s*\w+\s*:\s*parsed\s*\))",
        )
        self.assertRegex(
            validation,
            rf"if\s*\(\s*\w+\.id\s*==\s*{program_id}\s*\)\s*"
            rf"(?:\{{\s*)?return\s+false\s*;",
        )

    def test_irrigation_zones_are_strict_unique_and_bounded(self) -> None:
        _, validation = self.irrigationValidationPrefix()

        zones_value = re.search(
            r'JsonVariantConst\s+(\w+)\s*=\s*\w+\["zones"\]\s*;',
            validation,
        )
        self.assertIsNotNone(zones_value)
        assert zones_value is not None
        zones_array = re.search(
            rf"JsonArray(?:Const)?\s+(\w+)\s*=\s*{re.escape(zones_value.group(1))}"
            rf"\.as<JsonArray(?:Const)?>\s*\(\s*\)\s*;",
            validation,
        )
        if zones_array is None:
            zones_source = (
                rf"{re.escape(zones_value.group(1))}\.as<JsonArray(?:Const)?>"
                r"\s*\(\s*\)"
            )
        else:
            zones_source = re.escape(zones_array.group(1))
        zone_value = re.search(
            rf"for\s*\(\s*JsonVariant(?:Const)?\s+(\w+)\s*:\s*"
            rf"{zones_source}\s*\)",
            validation,
        )
        self.assertIsNotNone(zone_value)
        assert zone_value is not None
        item = zone_value.group(1)
        self.assertRegex(validation, rf"{item}\.is<JsonObject(?:Const)?>\s*\(")
        zone_object = re.search(
            rf"JsonObject(?:Const)?\s+(\w+)\s*=\s*{item}\.as<JsonObject(?:Const)?>\s*\(",
            validation,
        )
        self.assertIsNotNone(zone_object)
        assert zone_object is not None
        zone = zone_object.group(1)

        unique_id = re.search(
            rf'JsonVariantConst\s+(\w+)\s*=\s*{zone}\["uniqueId"\]\s*;',
            validation,
        )
        minutes = re.search(
            rf'JsonVariantConst\s+(\w+)\s*=\s*{zone}\["minutes"\]\s*;',
            validation,
        )
        self.assertIsNotNone(unique_id)
        self.assertIsNotNone(minutes)
        assert unique_id is not None and minutes is not None
        self.assertRegex(
            validation, rf"{unique_id.group(1)}\.is<const char\s*\*>\s*\(\s*\)"
        )
        self.assertRegex(
            validation, rf"{minutes.group(1)}\.is<unsigned int>\s*\(\s*\)"
        )

        id_string = re.search(
            rf"const char\s*\*\s*(\w+)\s*=\s*"
            rf"{unique_id.group(1)}\.as<const char\s*\*>\s*\(\s*\)\s*;",
            validation,
        )
        minute_number = re.search(
            rf"(?:const\s+)?unsigned int\s+(\w+)\s*=\s*"
            rf"{minutes.group(1)}\.as<unsigned int>\s*\(\s*\)\s*;",
            validation,
        )
        self.assertIsNotNone(id_string)
        self.assertIsNotNone(minute_number)
        assert id_string is not None and minute_number is not None
        zone_id = id_string.group(1)
        zone_minutes = minute_number.group(1)
        self.assertRegex(
            validation,
            rf"(?:!\s*{zone_id}\s*\[\s*0\s*\]|"
            rf"{zone_id}\s*\[\s*0\s*\]\s*==\s*'\\0')",
        )
        self.assertRegex(
            validation,
            rf"strlen\s*\(\s*{zone_id}\s*\)\s*>=\s*sizeof\s*\([^)]*uniqueId[^)]*\)",
        )
        self.assertRegex(validation, rf"{zone_minutes}\s*==\s*0")
        self.assertRegex(validation, rf"{zone_minutes}\s*>\s*maxZoneMinutes")

        self.assertRegex(
            validation,
            r"(?:std::find_if\s*\(\s*\w+\.zones\.begin\s*\(\s*\)\s*,\s*"
            r"\w+\.zones\.end\s*\(\s*\)|"
            rf"for\s*\(\s*JsonVariant(?:Const)?\s+\w+\s*:\s*{zones_source}\s*\))",
        )
        self.assertRegex(
            validation,
            rf"if\s*\(\s*strcmp\s*\([^,]+\s*,\s*{zone_id}\s*\)\s*"
            rf"==\s*0\s*\)\s*(?:\{{\s*)?return\s+false\s*;",
        )
        self.assertRegex(
            validation,
            rf"if\s*\(\s*!findZone\s*\(\s*{zone_id}\s*\)\s*\)\s*continue\s*;",
        )

        # Strict replacement rejects invalid numbers rather than silently
        # clamping or masking them into a different schedule.
        update, _ = self.irrigationValidationPrefix()
        self.assertNotRegex(update, r"\b(?:min|max)\s*\(")
        self.assertNotRegex(update, r"&\s*0x7F")

    def test_garden_valves_are_forced_off_at_boot_and_when_persisted(self) -> None:
        setup = block_after(self.actuator, r"void\s+Actuator::setup\s*\(\s*\)")
        self.assertOrdered(
            setup,
            "if (isGardenValve())",
            "state = ActuatorState::OFF_OPEN;",
            "configPIN(output, OUTPUT);",
            "writeToPIN(output, state);",
        )

        persist = block_after(self.config, r"bool\s+ConfigOnofre::persist\s*\(")
        self.assertIn(
            'a["state"] = s.isGardenValve() ? ActuatorState::OFF_OPEN : s.state;',
            persist,
        )

    def test_config_persistence_failure_hands_the_lease_to_restart(self) -> None:
        update = block_after(
            self.config, r"ConfigUpdateResult\s+ConfigOnofre::update\s*\("
        )
        failed = block_after(update, r"if\s*\(\s*!persist\(&forget\)\s*\)")
        self.assertIn('responseRoot["restartRequired"] = true;', failed)
        self.assertIn("return ConfigUpdateResult::PERSISTENCE_FAILED;", failed)
        self.assertNotIn("endConfigUpdate();", failed)

    def test_interactive_persistence_failures_return_507_and_restart(self) -> None:
        feature_start = self.server.index("/*CREATE NEW FEATURE*/")
        feature_end = self.server.index("/*CONTROL ACTUATOR*/", feature_start)
        feature_handler = self.server[feature_start:feature_end]
        feature_failure = block_after(
            feature_handler, r"if\s*\(\s*!config\.persist\(\)\s*\)"
        )
        self.assertIn("ConfigUpdateResult::PERSISTENCE_FAILED", feature_failure)
        self.assertIn("response->setCode(507);", feature_failure)
        self.assertIn('response->addHeader("Connection", "close");', feature_failure)
        self.assertIn("request->onDisconnect", feature_failure)
        self.assertIn("config.requestRestart(", feature_failure)
        self.assertNotIn("config.endFeatureAccess();", feature_failure)

        irrigation_start = self.server.index("/*IRRIGATION SCHEDULE*/")
        irrigation_end = self.server.index('"/irrigation-run"', irrigation_start)
        irrigation_handler = self.server[irrigation_start:irrigation_end]
        irrigation_failure = block_after(
            irrigation_handler, r"else\s+if\s*\(\s*!irrigation\.save\(\)\s*\)"
        )
        self.assertIn("response->setCode(507);", irrigation_failure)
        self.assertIn('response->addHeader("Connection", "close");', irrigation_failure)
        self.assertIn("request->onDisconnect", irrigation_failure)
        self.assertIn("config.requestRestart(", irrigation_failure)
        self.assertNotIn("config.endFeatureAccess();", irrigation_failure)

        captive_class = block_after(
            self.server, r"class\s+CaptiveRequestHandler\s*:\s*public\s+AsyncWebHandler"
        )
        captive = block_after(
            captive_class,
            r"void\s+handleRequest\s*\(\s*AsyncWebServerRequest\s*\*request\s*\)",
        )
        store = block_after(captive, r"else\s+if\s*\(\s*store\s*\)")
        self.assertIn("if (config.persist())", store)
        self.assertIn("code = 507;", store)
        self.assertNotIn("config.endFeatureAccess();", store)
        reply = captive.split("response->setCode(code);", 1)[1]
        restart = block_after(reply, r"if\s*\(\s*store\s*\)")
        self.assertIn('response->addHeader("Connection", "close");', restart)
        self.assertIn("request->onDisconnect", restart)
        self.assertIn("config.requestRestart(", restart)
        self.assertNotIn("config.endFeatureAccess();", restart)

    def test_full_backup_is_non_secret_and_restore_is_server_validated(self) -> None:
        export = block_after(self.panel, r"function\s+exportConfig\s*\(")
        restore = block_after(self.panel, r"function\s+restoreConfig\s*\(")
        firmware_export = block_after(
            self.config, r"bool\s+ConfigOnofre::backup\s*\("
        )
        firmware_restore = block_after(
            self.config, r"ConfigUpdateResult\s+ConfigOnofre::stageRestore\s*\("
        )
        self.assertIn('api("/backup"', export)
        self.assertIn('snapshot.format !== "easyiot-backup"', restore)
        self.assertIn("snapshot.target.mcu", restore)
        self.assertNotIn("chipId", restore)
        self.assertIn('api("/restore"', restore)
        self.assertIn('root["format"] = "easyiot-backup"', firmware_export)
        self.assertIn('root["version"] = 1', firmware_export)
        self.assertIn('stored["features"]', firmware_export)
        self.assertIn('stored["cloudIOUsername"]', firmware_export)
        self.assertIn("irrigation.jsonBody", firmware_export)
        for secret in (
            "mqttPassword", "wifiSecret", "accessPointPassword",
            "apiPassword", "cloudIOPassword",
        ):
            self.assertNotIn(f'"{secret}"', firmware_export)
            self.assertIn(f'"{secret}"', firmware_restore)
        self.assertIn("currentMcuName()", firmware_restore)
        self.assertIn("validPinForRole", firmware_restore)
        self.assertIn("PIN_CONFLICT", firmware_restore)
        self.assertIn("Sensor::expectedInputCount", firmware_restore)
        self.assertIn("maxRestoreZoneMinutes", firmware_restore)
        self.assertIn("configFilenames::restore", firmware_restore)
        self.assertNotRegex(self.panel_html, r'id="r-file"[^>]*\bdisabled\b')
        self.assertNotRegex(self.panel_html, r'id="r-send"[^>]*\bdisabled\b')

    def test_restore_transaction_is_applied_before_config_load(self) -> None:
        transaction = block_after(
            self.persistence, r"bool\s+applyPendingRestore\s*\("
        )
        self.assertIn('"easyiot-restore-transaction"', transaction)
        self.assertIn("configFilenames::configRollback", transaction)
        self.assertIn("configFilenames::irrigationRollback", transaction)
        self.assertIn('transaction["committed"] = true', transaction)
        self.assertOrdered(
            transaction,
            "configStored",
            "irrigationStored",
            'transaction["committed"] = true',
        )
        setup = block_after(self.main, r"void\s+setup\s*\(\s*\)")
        self.assertOrdered(setup, "startFileSystem();", "applyPendingRestore()", "config.load();")

    def test_changed_outputs_are_parked_without_driving_new_inputs(self) -> None:
        park = block_after(self.config, r"void\s+parkOutput\s*\(")
        low_block = block_after(park, r"if\s*\(\s*!remainsAnInput\s*\)")
        self.assertOrdered(
            low_block,
            "configPIN(pin, OUTPUT);",
            "writeToPIN(pin, 0);",
        )
        self.assertEqual(park.count("writeToPIN(pin, 0);"), 1)
        self.assertGreater(
            park.find("configPIN(pin, INPUT);"),
            park.find("writeToPIN(pin, 0);"),
        )

        release = block_after(
            self.config, r"void\s+releaseChangedOutputs\s*\("
        )
        unchanged_output = block_after(
            self.config, r"bool\s+pinHasUnchangedOutput\s*\("
        )
        self.assertIn("claim.role == PinRole::OUTPUT_PIN", unchanged_output)
        self.assertIn("containsClaim(before, claim)", unchanged_output)
        self.assertIn("return true;", unchanged_output)
        self.assertIn("plan.oldOutputs", release)
        self.assertNotIn("plan.oldInputs", release)
        self.assertIn("containsClaim(after, oldClaim)", release)
        # Only sameClaim(id, kind, role, slot, pin) may grandfather an output.
        # A different final output owner is a real transfer: it must be parked
        # before the new feature's setup claims the GPIO.
        self.assertNotIn(
            "pinHasRole(after, oldClaim.pin, PinRole::OUTPUT_PIN)", release
        )
        self.assertIn(
            "pinHasUnchangedOutput(before, after, oldClaim.pin)", release
        )
        # Grandfathered historical maps can contain pins this firmware would no
        # longer accept. Never touch such a GPIO during release.
        self.assertIn("!cfg.validOutputPin(oldClaim.pin)", release)
        self.assertIn("pinAlreadyReleased(released, oldClaim.pin)", release)
        self.assertIn("pinHasRole(after, oldClaim.pin, PinRole::INPUT_PIN)", release)
        self.assertIn("parkOutput(oldClaim.pin, remainsAnInput);", release)

    def test_config_api_maps_rejection_and_busy_to_http_errors(self) -> None:
        start = self.server.index("/*SAVE CONFIG*/")
        end = self.server.index("/*CREATE NEW FEATURE*/", start)
        handler = self.server[start:end]

        self.assertIn("json.is<JsonObject>()", handler)
        self.assertIn("ConfigUpdateResult::INVALID_REQUEST", handler)
        self.assertRegex(handler, r"(?:const\s+)?ConfigUpdateResult\s+result")
        self.assertRegex(
            handler,
            r"(?:result\s*=\s*|ConfigUpdateResult\s+result\s*=\s*)"
            r"config\.update\s*\(\s*configJson\s*,\s*root\s*\)",
        )
        self.assertIn("if (result != ConfigUpdateResult::OK)", handler)
        self.assertRegex(
            handler,
            r'root\["result"\]\s*=\s*static_cast<int>\s*\(\s*result\s*\)',
        )
        self.assertRegex(
            handler,
            r"ConfigUpdateResult::BUSY[\s\S]{0,240}(?:setCode\s*\(\s*409\s*\)|\?\s*409)",
        )
        self.assertRegex(
            handler,
            r"ConfigUpdateResult::PERSISTENCE_FAILED[\s\S]{0,160}setCode\s*\(\s*507\s*\)",
        )
        self.assertRegex(handler, r"setCode\s*\([^;]*400")
        self.assertOrdered(
            handler,
            'root["restartRequired"]',
            'response->addHeader("Connection", "close")',
            "request->onDisconnect",
            "config.requestRestart(",
            "request->send(response);",
        )
        self.assertIn("response->setLength();", handler)
        self.assertIn("request->send(response);", handler)
        # The transaction owns its quiescence. Pausing here would make its
        # zero-owner compare/exchange reject its own request as BUSY.
        self.assertNotIn("pauseFeatures", handler)
        self.assertNotIn("resumeFeatures", handler)

    def test_webui_explains_every_config_rejection_and_keeps_save_dirty(self) -> None:
        api = block_after(self.panel, r"async\s+function\s+api\s*\(")
        self.assertIn("err.body = body;", api)

        error_mapper = block_after(
            self.panel, r"function\s+configError\s*\(\s*e\s*\)"
        )
        mappings = {
            int(code): message
            for code, message in re.findall(
                r'if\s*\(\s*code\s*===\s*(\d+)\s*\)\s*return\s*"([^"]+)"\s*;',
                error_mapper,
            )
        }
        self.assertEqual(set(mappings), {1, 2, 3, 4, 5, 6})
        self.assertRegex(mappings[1].lower(), r"inválid|recus")
        self.assertRegex(mappings[2].lower(), r"gpio|pino")
        self.assertRegex(mappings[3].lower(), r"pino")
        self.assertRegex(mappings[4].lower(), r"usad|ocupad|conflit")
        self.assertRegex(mappings[5].lower(), r"curso|tenta|novamente|ocupad")
        self.assertRegex(mappings[6].lower(), r"memória|guard|configuração anterior")

        save = block_after(self.panel, r"async\s+function\s+save\s*\(\s*\)")
        self.assertIn('toast(configError(e), "err");', save)
        self.assertIn("saved.restartRequired === true", save)
        self.assertRegex(save, r'Guardado[^"\n]*reiniciar')
        self.assertEqual(save.count("clearDirty();"), 1)
        self.assertLess(save.find("clearDirty();"), save.find("catch (e)"))

    def test_webui_preserves_single_cover_input_topology(self) -> None:
        modes = block_after(self.panel, r"function\s+inputModes\s*\(\s*f\s*\)")
        self.assertIn('driver === "COVER_SINGLE_PUSH"', modes)
        self.assertIn("COVER_SINGLE_MODE", modes)
        self.assertIn('driver.indexOf("COVER_DUAL")', modes)
        self.assertIn("return INPUT_MODES;", modes)
        self.assertRegex(modes, r'GARAGE_PUSH[^\n]*GARDEN_VALVE')
        self.assertIn("return [];", modes)

        self.assertRegex(
            self.panel,
            r"COVER_SINGLE_MODE\s*=\s*\{[^}]*v\s*:\s*2",
        )

    def test_ota_acquires_the_feature_lease_only_for_the_first_upload_chunk(self) -> None:
        upload = block_after(
            self.server,
            r"\[\]\s*\(\s*AsyncWebServerRequest\s*\*request\s*,\s*String\s+filename\s*,\s*"
            r"size_t\s+index\s*,\s*uint8_t\s*\*data\s*,\s*size_t\s+len\s*,\s*bool\s+final\s*\)",
        )
        self.assertEqual(
            upload.count('config.waitBeginFeatureAccess("web", kRequestLeaseWaitMs)'),
            1,
        )
        first_chunk = block_after(upload, r"if\s*\(\s*!index\s*\)")
        self.assertIn(
            'config.waitBeginFeatureAccess("web", kRequestLeaseWaitMs)', first_chunk
        )
        self.assertIn("authorizeRequest(request, false, &authBusy)", first_chunk)
        self.assertIn("state->busy = true;", first_chunk)
        self.assertIn("state->ownsFeatureAccess = true;", first_chunk)
        self.assertNotIn("requestAuthentication", first_chunk)
        before_first_chunk = upload[: upload.index("if (!index)")]
        self.assertNotIn("config.waitBeginFeatureAccess(", before_first_chunk)
        self.assertNotIn("authorizeRequest(request)", before_first_chunk)
        self.assertNotIn("pauseFeatures", upload)
        self.assertNotIn("resumeFeatures", upload)

    def test_ota_network_error_never_claims_success(self) -> None:
        firmware = block_after(self.panel, r"function\s+uploadFirmware\s*\(")
        # onload may do more after reporting (9.249 reads the device's reason for a
        # 500), but the first thing it does is report success only for a 200.
        self.assertRegex(firmware, r"xhr\.onload = \(\) => (?:\{\s*)?done\(xhr\.status === 200\);")
        self.assertIn("xhr.onerror = () => done(false);", firmware)
        self.assertNotRegex(firmware, r"xhr\.onerror[^\n]*fill\.style\.width")

    def test_auto_update_starts_after_the_http_response_disconnects(self) -> None:
        handler = block_after(
            self.server,
            r"autoUpdateHandler\s*=\s*\[\]\s*\(\s*AsyncWebServerRequest\s*\*request",
        )
        self.assertOrdered(
            handler,
            'response->addHeader("Connection", "close");',
            "request->onDisconnect",
            "config.requestAutoUpdate();",
            "request->send(response);",
        )

    def test_auto_update_polling_never_treats_connection_loss_as_success(self) -> None:
        follow = block_after(self.panel, r"function\s+followUpdate\s*\(")

        self.assertIn('const startingVersion = String(config.firmware || "");', follow)
        self.assertIn('const startingBuildDate = String(config.buildDate || "");', follow)
        self.assertIn('const startingBootId = String(config.bootId || "");', follow)
        self.assertIn("String(snapshot.firmware) !== startingVersion", follow)
        self.assertIn("String(snapshot.buildDate) !== startingBuildDate", follow)
        self.assertIn("String(snapshot.bootId) !== startingBootId", follow)
        self.assertIn("Date.now() >= deadline", follow)
        self.assertIn('bar.classList.add("indeterminate")', follow)
        self.assertIn('bar.classList.remove("indeterminate")', follow)
        self.assertIn('bar.removeAttribute("aria-valuenow")', follow)
        self.assertIn('bar.setAttribute("aria-valuenow", String(value))', follow)
        self.assertIn('{ cache: "no-store" }', follow)
        self.assertIn('"/config?otaPoll=" + Date.now()', follow)
        self.assertIn('configResponse->addHeader("Cache-Control", "no-store")', self.server)
        self.assertNotRegex(follow, r"miss(?:es)?\s*>?=\s*\d+")
        catch = block_after(follow, r"catch\s*\(\s*e\s*\)")
        self.assertNotIn("finish(true", catch)

    def test_auto_update_reloads_only_after_new_firmware_answers(self) -> None:
        follow = block_after(self.panel, r"function\s+followUpdate\s*\(")
        confirmed = block_after(
            follow,
            r"if\s*\(\s*versionChanged\s*\|\|\s*buildChanged\s*\)",
        )
        self.assertIn("confirmAndReload(snapshot.firmware);", confirmed)
        self.assertNotIn("bootChanged", confirmed)

        failed = block_after(
            follow, r"if\s*\(\s*ota\.state\s*===\s*\"failed\"\s*\)"
        )
        rebooted = block_after(follow, r"else\s+if\s*\(\s*bootChanged\s*\)")
        self.assertIn("A atualização falhou:", failed)
        self.assertIn("continua na versão", rebooted)
        self.assertNotIn("confirmAndReload", rebooted)

        reload = block_after(follow, r"const\s+confirmAndReload\s*=\s*\(")
        self.assertOrdered(
            reload,
            'finish(true, "Atualização confirmada',
            "source.close();",
            'window.location.replace(baseUrl + "/")',
        )
        self.assertIn('$("a-update").disabled = true;', reload)

        done = block_after(follow, r"else\s+if\s*\(\s*ota\.state\s*===\s*\"done\"\s*\)")
        self.assertIn("setProgress(100);", done)
        self.assertIn("setTimeout(poll, 1500);", done)
        self.assertNotIn("finish(true", done)

        panel_route = block_after(self.server, r'server\.on\(\s*"/"\s*,\s*HTTP_GET')
        # The document is revalidated on every load (no-cache + ETag of its
        # gzip bytes, 304 while unchanged): a new firmware changes the tag, so
        # the browser cannot reopen the previous panel after an OTA.
        self.assertIn('sendStaticAsset(request, "text/html", index_html, sizeof(index_html), index_html_etag)', panel_route)
        self.assertNotIn("max-age", panel_route)
        static_asset = block_after(self.server, r"static\s+void\s+sendStaticAsset\s*\(")
        self.assertIn('const String cacheControl("Cache-Control");', static_asset)
        self.assertIn('const String noCache("no-cache");', static_asset)
        self.assertIn("addHeader(cacheControl, noCache)", static_asset)
        self.assertIn("addHeader(etagHeader, tag)", static_asset)
        self.assertIn("beginResponse(304)", static_asset)
        self.assertNotIn("max-age", static_asset)
        config_json = block_after(
            self.config, r"void\s+ConfigOnofre::json\s*\(\s*JsonVariant\s*&\s*root"
        )
        self.assertIn('root["bootId"] = kBootId;', config_json)

    def test_failed_auto_update_reboots_esp8266_with_preserved_error(self) -> None:
        observable = block_after(
            self.server, r"class\s+ObservableAsyncWebServer\s*:\s*public\s+AsyncWebServer"
        )
        self.assertIn("_server.status() != 0", observable)

        start = block_after(self.server, r"bool\s+startWebserver\s*\(\s*\)")
        self.assertOrdered(
            start,
            "server.begin();",
            "server.isListening()",
            "delay(50);",
            "millis() - startedAt < 2000U",
        )
        self.assertIn("WEBSERVER START FAILED", start)
        self.assertIn("return server.isListening();", start)

        routines = block_after(self.main, r"void\s+checkInternalRoutines\s*\(\s*\)")
        ota = block_after(
            routines,
            r"if\s*\(\s*config\.takeAutoUpdateRequest\s*\(\s*\)\s*\)",
        )
        # ESP32 family: the outcome is journaled (cleared on success) and the
        # board restarts under the update watchdog. Reopening the listener
        # instead left boards that had stopped their network clients for the
        # update with no way back but a power cut.
        self.assertOrdered(
            ota,
            "performUpdate();",
            "#ifndef ESP8266",
            "clearOtaFailureJournal();",
            'restartAfterUpdate("atualizacao concluida");',
            "storeOtaFailureForRestart()",
            'restartAfterUpdate("atualizacao falhou");',
            "#else",
            "config.endFeatureAccess();",
            "storeOtaFailureForRestart()",
            "config.requestRestart(",
        )
        self.assertNotIn("startWebserver()", ota)
        self.assertNotIn("config.requestReloadWifi();", ota)

    def test_esp8266_ota_closes_listener_and_journals_failure(self) -> None:
        stop = block_after(self.server, r"void\s+stopWebserver\s*\(\s*\)")
        self.assertOrdered(
            stop,
            "events.close();",
            "while (events.count() > 0",
            "server.end();",
        )

        store = block_after(self.server, r"static\s+bool\s+storeOtaFailureTextForRestart\s*\(")
        self.assertOrdered(
            store,
            'LittleFS.open(kOtaFailureTempPath, "w")',
            "file.write",
            "LittleFS.rename(kOtaFailureTempPath, kOtaFailurePath)",
        )
        restore = block_after(self.server, r"void\s+restoreOtaFailureStatus\s*\(")
        self.assertOrdered(
            restore,
            'LittleFS.open(kOtaFailurePath, "r")',
            "file.readBytes",
            "LittleFS.remove(kOtaFailurePath)",
            "otaStatus.state = OtaState::FAILED;",
        )
        setup = block_after(self.main, r"void\s+setup\s*\(")
        self.assertOrdered(setup, "startFileSystem();", "restoreOtaFailureStatus();")

    def test_web_handlers_are_installed_once_across_wifi_mode_changes(self) -> None:
        self.assertIn('AsyncEventSource events("/events");', self.server)
        self.assertNotIn("server.reset();", self.server)
        # The unauthenticated captive portal may only answer the device's own AP.
        # The library's ON_AP_FILTER calls every IPv6 connection an AP client,
        # which put the portal in front of the whole LAN once IPv6 was enabled.
        self.assertNotIn("setFilter(ON_AP_FILTER)", self.server)
        ap_only = self.server[self.server.index("bool onAccessPointOnly("):]
        ap_only = ap_only[: ap_only.index("\n}\n")]
        self.assertIn("WIFI_AP", ap_only)
        self.assertIn("request->client()->localIP() == WiFi.softAPIP()", ap_only)
        panel = block_after(self.server, r"void\s+setupWebPanel\s*\(")
        self.assertOrdered(
            panel,
            "if (panelHandlersConfigured)",
            "return;",
            "server.addHandler(&events);",
            "loadWebPanel();",
            "loadAPI();",
            "panelHandlersConfigured = true;",
        )
        self.assertIn("if (!captiveHandlerConfigured)", panel)
        self.assertIn(
            "server.addHandler(new CaptiveRequestHandler()).setFilter(onAccessPointOnly);",
            panel,
        )

        captive = block_after(self.server, r"void\s+setupCaptivePortal\s*\(")
        self.assertIn("if (!captiveHandlerConfigured)", captive)
        self.assertIn(
            "server.addHandler(new CaptiveRequestHandler()).setFilter(onAccessPointOnly);",
            captive,
        )
        self.assertNotIn("setupWebPanel();", captive)
        self.assertNotIn("loadWebPanel();", captive)
        self.assertNotIn("loadAPI();", captive)

    def test_esp8266_releases_captive_resources_before_station_services(self) -> None:
        connected = block_after(self.wifi, r"case\s+MESSAGE_CONNECTED\s*:")
        self.assertOrdered(
            connected,
            "stopCaptivePortal();",
            "dissableAP();",
            "setupWebPanel();",
            "startWebserver();",
            "config.requestCloudIOSync();",
            "config.startCloudIOWatchdog();",
        )

        stop_captive = block_after(self.server, r"void\s+stopCaptivePortal\s*\(")
        self.assertOrdered(stop_captive, "dnsServer.stop();", "WiFi.scanDelete();")

    def test_esp8266_https_uses_bounded_negotiated_tls_buffers(self) -> None:
        self.assertRegex(self.constants, r"cloudTlsReceiveBufferSize\s*\{\s*512\s*\}")
        self.assertRegex(self.constants, r"otaTlsReceiveBufferSize\s*\{\s*512\s*\}")
        self.assertRegex(self.constants, r"tlsTransmitBufferSize\s*\{\s*512\s*\}")
        self.assertRegex(self.constants, r"otaTlsMinimumFreeHeap\s*\{\s*15000\s*\}")
        self.assertRegex(self.constants, r"otaTlsMinimumMaxBlock\s*\{\s*11000\s*\}")
        self.assertIn("client.setBufferSizes(constanstsCloudIO::cloudTlsReceiveBufferSize", self.cloud)
        self.assertIn("client.setBufferSizes(constanstsCloudIO::otaTlsReceiveBufferSize", self.server)
        self.assertIn("ESP.getFreeHeap() >= constanstsCloudIO::cloudTlsMinimumFreeHeap", self.cloud)
        self.assertIn("ESP.getMaxFreeBlockSize() >= constanstsCloudIO::cloudTlsMinimumMaxBlock", self.cloud)
        self.assertIn("ESP.getFreeHeap() >= constanstsCloudIO::otaTlsMinimumFreeHeap", self.server)
        self.assertIn("ESP.getMaxFreeBlockSize() >= constanstsCloudIO::otaTlsMinimumMaxBlock", self.server)
        self.assertOrdered(
            self.cloud,
            "JsonDocument requestDoc;",
            "serializeJson(requestDoc, payload);",
            'String responsePayload = "";',
            "BearSSL::WiFiClientSecure client;",
        )
        self.assertIn("client.getLastSSLError(otaTlsError", self.server)

    def test_esp8266_ota_releases_live_network_transports_before_tls(self) -> None:
        routines = block_after(self.main, r"void\s+checkInternalRoutines\s*\(\s*\)")
        ota = block_after(
            routines,
            r"if\s*\(\s*config\.takeAutoUpdateRequest\s*\(\s*\)\s*\)",
        )
        self.assertOrdered(
            ota,
            "stopWebserver();",
            "disconnectMqttForUpdate();",
            "disconnectCloudIOForUpdate();",
            "delay(100);",
            "performUpdate();",
        )

        stop = block_after(self.server, r"void\s+stopWebserver\s*\(\s*\)")
        self.assertOrdered(stop, "events.close();", "while (events.count() > 0", "server.end();")
        self.assertIn("while (events.count() > 0", stop)
        self.assertIn("millis() - closeStartedAt < 2000U", stop)

        update = block_after(self.server, r"AutoUpdateResult\s+performUpdate\s*\(\s*\)")
        self.assertOrdered(
            update,
            'deviceLog("atualizacao pedida");',
            "deviceLogReleaseForUpdate();",
            "ESPhttpUpdate.update(client, otaUrl, String(VERSION));",
        )
        self.assertIn("calloc(kDeviceLogLines, kDeviceLogLineSize)", self.device_log)
        self.assertIn("free(buffer);", self.device_log)

        cloud_disconnect = block_after(
            self.cloud, r"void\s+disconnectCloudIOForUpdate\s*\(\s*\)"
        )
        self.assertOrdered(
            cloud_disconnect,
            "storeCloudMqttConnectedState(false);",
            "mqttClient.disconnect(true);",
            "mqttClient.clearQueue();",
            "cloudMqttReconnectPending = activeCloudMqttRuntimeValid;",
        )
    def test_firmware_header_badge_links_to_update_panel(self) -> None:
        # Painel v2: the firmware card in Sistema says which of the three states
        # the release server answered, and the install button appears only then.
        self.assertIn('id="fw-chip"', self.panel_html)
        self.assertIn('id="a-update"', self.panel_html)
        check = block_after(self.panel, r"async\s+function\s+checkForUpdate\s*\(")
        self.assertIn('"Atualização disponível"', check)
        self.assertIn('"Sem verificação"', check)
        self.assertIn('"Atualizado"', check)
        self.assertIn('btn.dataset.mode = "install";', check)
        self.assertIn('$("fw").classList.add("hot");', check)

    def test_irrigation_action_routes_match_between_firmware_and_panel(self) -> None:
        for route in ("/irrigation-run", "/irrigation-stop"):
            self.assertIn(f'"{route}"', self.server)
            self.assertIn(f'"{route}"', self.panel)

        # v9.186 keeps slash-path aliases for panels that were already open
        # during an OTA. They must be registered before the prefix-matching
        # schedule endpoint and share the same hardened callbacks.
        schedule = self.server.index(
            'new AsyncCallbackJsonWebHandler("/irrigation",'
        )
        legacy_run = self.server.index(
            'new AsyncCallbackJsonWebHandler("/irrigation/run", irrigationRunHandler)'
        )
        legacy_stop = self.server.index(
            'server.on("/irrigation/stop", HTTP_POST, irrigationStopHandler)'
        )
        self.assertLess(legacy_run, schedule)
        self.assertLess(legacy_stop, schedule)
        self.assertIn(
            'new AsyncCallbackJsonWebHandler("/irrigation-run", irrigationRunHandler)',
            self.server,
        )
        self.assertIn(
            'server.on("/irrigation-stop", HTTP_POST, irrigationStopHandler)',
            self.server,
        )
        self.assertNotIn('"/irrigation/run"', self.panel)
        self.assertNotIn('"/irrigation/stop"', self.panel)

    def test_absent_concurrency_setting_leaves_the_installation_alone(self) -> None:
        # A file written before the setting existed, or a panel/app that omits it,
        # must not silently reconfigure how many valves the water feeds.
        update = block_after(self.irrigation, r"bool Irrigation::update\(JsonObject &root\)")
        self.assertIn('JsonVariantConst maxZonesValue = root["maxConcurrentZones"]', update)
        self.assertIn("uint8_t parsedMaxZones = maxConcurrentZones;", update)
        self.assertIn("if (!maxZonesValue.isNull())", update)
        # Out-of-range input is refused rather than clamped: a caller asking for
        # eight zones has misunderstood something the device should not guess at.
        self.assertIn("wanted < 1u || wanted > kMaxConcurrentZones", update)
        # And it is only committed after every program has validated, like the
        # rest of the payload.
        self.assertLess(update.index("parsedMaxZones = static_cast<uint8_t>(wanted)"),
                        update.index("maxConcurrentZones = parsedMaxZones;"))
        self.assertIn('doc["maxConcurrentZones"] = maxConcurrentZones;', self.irrigation)

    def test_open_valve_reports_both_ends_of_its_clock(self) -> None:
        # A valve is never open without a deadline: the program's minutes inside a
        # cycle, its own autoOff outside one (the loop enforces both). Reporting
        # only the remainder would leave a panel unable to draw a proportion.
        # One implementation, asked by both readers: /config for the panel and the
        # retained cloud message for the apps. Two copies of this would drift.
        clock = block_after(
            self.actuator,
            r"bool Actuator::valveClock\(unsigned long &left, unsigned long &total\) const")
        self.assertIn("driver != ActuatorDriver::GARDEN_VALVE || state != ActuatorState::ON_CLOSE", clock)
        # The cycle wins: a zone the program is watering must not be measured
        # against a 30-minute autoOff that would cut it short on screen.
        self.assertLess(clock.index("irrigation.zoneCountdown"), clock.index("autoOff == 0ul"))
        self.assertIn("total = autoOff;", clock)

        block = block_after(self.config, r"void ConfigOnofre::json\(JsonVariant &root, bool allFields\)")
        self.assertIn("if (s.valveClock(valveLeft, valveTotal))", block)
        self.assertIn('a["secondsLeft"] = valveLeft;', block)
        self.assertIn('a["totalSeconds"] = valveTotal;', block)

    def test_irrigation_reaches_the_apps_over_its_own_topic(self) -> None:
        # Irrigation is device-wide: the cycle spans valves and the schedule
        # belongs to none of them, so it cannot travel on a feature topic.
        self.assertIn('PSTR("%s/%s/irrigation/status")', self.config)
        self.assertIn('PSTR("%s/%s/irrigation/set"), cloudIOUsername', self.config)
        publish = block_after(self.cloud, r"void notifyIrrigationToCloudIO\(\)")
        # Retained: an app opening after the cycle started must still see it.
        self.assertIn("mqttClient.publish(config.cloudIOIrrigationStatusTopic(), 0, true", publish)
        # One payload for both audiences, so the cloud and Home Assistant cannot
        # describe the same garden differently.
        self.assertIn("irrigation.statusJson(root)", publish)
        both = block_after(self.cloud, r"void notifyIrrigation\(\)")
        self.assertIn("notifyIrrigationToCloudIO();", both)
        self.assertIn("publishIrrigationHomeAssistantState();", both)
        # Every open valve, including one opened by hand on its own autoOff.
        status = block_after(self.irrigation, r"void Irrigation::statusJson\(JsonVariant &root\)")
        self.assertIn("sw.valveClock(left, total)", status)
        self.assertIn('item["closesAt"] = closesAt;', status)
        # Commands are RUN/STOP/MAX only. Editing the schedule over a channel where
        # the last message wins would make a lost message look like a deleted
        # program, so the parser has no branch for it.
        command = block_after(self.irrigation, r"bool Irrigation::command\(const char \*payload\)")
        self.assertIn('strncmp(payload, "RUN:", 4)', command)
        self.assertIn('strcmp(payload, "STOP")', command)
        self.assertIn('strncmp(payload, "MAX:", 4)', command)
        self.assertNotIn("update(", command)
        # A limit set from Home Assistant survives a reboot.
        self.assertIn("save();", command)

    def test_home_assistant_gets_the_irrigation_it_can_render(self) -> None:
        # A closing time, not a countdown in seconds: Home Assistant renders a
        # timestamp as live relative time, and a number would sit frozen between
        # the device's messages.
        block = block_after(self.homeassistant, r"void createHaIrrigation\(\)")
        self.assertIn('object["dev_cla"] = "timestamp"', block)
        self.assertIn("map(attribute='closesAt')", block)
        # Present only while the valve actually has a deadline — device up AND
        # valve open, both required.
        self.assertIn('object["avty_mode"] = "all"', block)
        self.assertIn("zoneClockAvailabilityTopic(sw.uniqueId)", block)
        # The buttons are the programs, so a deleted program's button is deleted
        # too: an empty config payload is how MQTT discovery removes an entity.
        self.assertIn('"/button/" + uniqueId + "/config")', block)
        self.assertIn('"", false);', block)
        self.assertIn('object["pl_prs"] = "RUN:" + String(id)', block)
        self.assertIn('object["cmd_tpl"] = "MAX:{{ value | int }}"', block)
        # A device with no valves publishes none of this.
        self.assertIn("if (!mqttConnected() || !deviceHasValves())", block)
        # Home Assistant composes "<device> <entity>", which is what makes the
        # entity_id predictable enough to write a dashboard against: two irrigation
        # controllers would otherwise give a_regar and a_regar_2, decided by
        # whichever was discovered first.
        self.assertEqual(block.count("haEntityNaming(object);"), 5)
        naming = block_after(self.homeassistant, r"void haEntityNaming\(JsonObject &object\)")
        self.assertIn('object["has_entity_name"] = true;', naming)
        # And the local broker is where Home Assistant listens, so the command
        # topic has to be subscribed there.
        self.assertIn("subscribeOnMqtt(config.irrigationWriteTopic())", self.mqtt)
        self.assertIn("irrigation.command(payload_as_string)", self.mqtt)
        # A valve moving republishes; so does a schedule save, which moves none.
        self.assertIn("if (isGardenValve())\n        notifyIrrigation();", self.actuator)
        self.assertIn("notifyIrrigation();", self.server)
        # The programs are the buttons, so a schedule change has to republish them.
        self.assertIn("createHaIrrigation();", self.server)

    def test_zone_dial_says_what_pressing_it_does(self) -> None:
        # The glyph is the action, not the state: a watering zone shows stop.
        self.assertIn('(on ? ICONS.stop : ICONS.play)', self.panel)
        self.assertIn('esc((on ? "Fechar " : "Regar ") + z.name)', self.panel)
        # The ring is driven by attribute, and the label by text, so the tick never
        # replaces the button someone is about to press.
        paint = block_after(self.panel, r"function paintZoneClocks\(\)")
        self.assertIn('ring.setAttribute("stroke-dashoffset"', paint)
        self.assertIn("sub.textContent", paint)
        self.assertNotIn("innerHTML", paint)

    def test_restore_carries_the_concurrency_limit_it_was_given(self) -> None:
        # The restore rebuilds the irrigation object field by field, so a field it
        # does not know about is a field it silently drops. Putting the pressure
        # back to one zone is not "restoring" anything.
        block = block_after(self.config, r"ConfigUpdateResult ConfigOnofre::stageRestore\(JsonObject &root\)")
        self.assertIn('submittedIrrigation["maxConcurrentZones"]', block)
        self.assertIn("uint8_t restoredMaxZones = irrigation.openZoneLimit();", block)
        self.assertIn("wantedMaxZones < 1u || wantedMaxZones > kMaxConcurrentZones", block)
        self.assertIn('restoredIrrigation["maxConcurrentZones"] = restoredMaxZones;', block)
        # And a backup has to contain it in the first place, which it does because
        # the snapshot is jsonBody's own output.
        backup = block_after(self.config, r"bool ConfigOnofre::backup\(JsonVariant &root\)")
        self.assertIn("irrigation.jsonBody(irrigationRoot)", backup)

    def test_valve_interlock_enforces_the_configured_limit_oldest_first(self) -> None:
        # The interlock lives in changeState because that is the single door every
        # command to a valve passes through: a wall button, MQTT, the cloud and
        # the panel all arrive here, so anywhere else it would be advisory.
        block = block_after(self.actuator, r"Actuator \*Actuator::changeState\(StateOrigin origin, int state\)")
        self.assertIn("open.size() + 1 > irrigation.openZoneLimit()", block)
        self.assertIn("lastChange", block)
        self.assertIn("ActuatorState::OFF_OPEN", block)
        # openZoneLimit never returns zero, or the loop above would erase from an
        # empty vector.
        limit = block_after(self.irrigation, r"uint8_t Irrigation::openZoneLimit\(\) const")
        self.assertIn("return 1;", limit)
        self.assertIn("kMaxConcurrentZones", limit)

    def test_panel_reads_every_open_zone_and_survives_older_firmware(self) -> None:
        # running.zones is the new shape; running.zone/secondsLeft stay for a panel
        # loaded from a device that has not been updated yet.
        self.assertIn("(run.zones && run.zones.length) ? run.zones", self.panel)
        self.assertIn("{ zone: run.zone, secondsLeft: run.secondsLeft }", self.panel)
        body = block_after(self.irrigation, r"void Irrigation::jsonBody\(JsonVariant &irr\)")
        self.assertIn('run["zone"] = p->zones[active[0].index].uniqueId;', body)
        self.assertIn('JsonArray list = run["zones"].to<JsonArray>();', body)
        # The countdown must not rebuild the card the select lives in: rebuilding
        # it once a second shuts the dropdown under the finger using it.
        self.assertIn("function refreshIrrRunning()", self.panel)
        refresh = block_after(self.panel, r"function refreshIrrRunning\(\)")
        self.assertNotIn("renderIrrStatus", refresh)
        # 9.195: the tick paints the rings and the labels; rebuilding the tiles
        # once a second would replace the dial mid-press.
        self.assertIn("if (ticked) paintZoneClocks();", self.panel)
        self.assertIn("maxConcurrentZones: parseInt($(\"irr-max\").value, 10) || 1", self.panel)

    def test_absent_input_mode_preserves_the_preflighted_driver(self) -> None:
        plan = block_after(self.config, r"struct\s+FeaturePinPlan")
        self.assertRegex(
            plan,
            r"ActuatorDriver\s+driver\s*=\s*(?:ActuatorDriver::)?INVALID\s*;",
        )

        preflight = block_after(
            self.config, r"ConfigUpdateResult\s+preparePinUpdate\s*\("
        )
        actuator_plan = block_after(
            preflight,
            r"for\s*\(\s*const\s+auto\s*&actuator\s*:\s*cfg\.actuatores\s*\)",
        )
        self.assertIn("plan.driver = actuator.driver;", actuator_plan)

        actuator_update = block_after(
            preflight, r"if\s*\(\s*kind\s*==\s*FeatureKind::ACTUATOR\s*\)"
        )
        self.assertIn('feature["inputMode"]', actuator_update)
        self.assertIn("isUnbound()", actuator_update)
        self.assertIn("is<unsigned int>()", actuator_update)
        self.assertIn("as<unsigned int>()", actuator_update)

        # The assignment must be inside the provided-value branch. Initialising
        # the plan from actuator.driver above is what makes an omitted field a
        # true partial update rather than an implicit switch to PUSH.
        provided = re.search(
            r"if\s*\(\s*!\s*([A-Za-z_]\w*)\.isUnbound\(\)\s*\)",
            actuator_update,
        )
        self.assertIsNotNone(provided)
        assert provided is not None
        provided_block = block_after(
            actuator_update,
            rf"if\s*\(\s*!\s*{re.escape(provided.group(1))}\.isUnbound\(\)\s*\)",
        )
        self.assertIn("plan->driver", provided_block)
        self.assertRegex(provided_block, r"findDriver\s*\(")

    def test_input_mode_is_family_validated_and_cover_cardinality_is_safe(self) -> None:
        preflight = block_after(
            self.config, r"ConfigUpdateResult\s+preparePinUpdate\s*\("
        )
        actuator_update = block_after(
            preflight, r"if\s*\(\s*kind\s*==\s*FeatureKind::ACTUATOR\s*\)"
        )

        # Strict means JSON strings, negative values, and unknown enum values
        # are rejected before any cast or findDriver() call.
        self.assertOrdered(
            actuator_update,
            "is<unsigned int>()",
            "return ConfigUpdateResult::INVALID_REQUEST;",
            "as<unsigned int>()",
        )
        self.assertRegex(
            actuator_update,
            r"(?:>|>=)\s*(?:static_cast<unsigned int>\s*\(\s*)?"
            r"ActuatorInputMode::ROTATE",
        )

        # Accept either a small named helper or an inline family guard, but it
        # must distinguish actuator families and reject unsupported modes.
        helper_match = re.search(
            r"bool\s+([A-Za-z_]\w*(?:(?:allow|support|valid)[A-Za-z_]*"
            r"InputMode|InputMode[A-Za-z_]*(?:allow|support|valid))[A-Za-z_]*)\s*\(",
            self.config,
            flags=re.IGNORECASE,
        )
        if helper_match is not None:
            helper_name = helper_match.group(1)
            helper = block_after(
                self.config, rf"bool\s+{re.escape(helper_name)}\s*\("
            )
            self.assertRegex(
                helper,
                r"isCover\s*\(|isLight\s*\(|isSwitch\s*\(|isGarage\s*\(|"
                r"isGardenValve\s*\(|COVER_|LIGHT_|SWITCH_|GARAGE_|GARDEN_",
            )
            self.assertIn(helper_name, actuator_update)
            guard_start = actuator_update.index(helper_name)
            self.assertIn(
                "return ConfigUpdateResult::INVALID_REQUEST;",
                actuator_update[guard_start:],
            )
        else:
            self.assertRegex(
                actuator_update,
                r"isCover\s*\(|isLight\s*\(|isSwitch\s*\(|isGarage\s*\(|"
                r"isGardenValve\s*\(|COVER_|LIGHT_|SWITCH_|GARAGE_|GARDEN_",
            )

        # Changing a cover between one-button and two-button drivers without
        # changing the input array shape must be refused before apply.
        cardinality_source = block_after(
            self.config,
            r"ConfigUpdateResult\s+validateActuatorTopology\s*\(",
        )
        self.assertIn("ActuatorDriver::COVER_SINGLE_PUSH", cardinality_source)
        self.assertIn("ActuatorDriver::COVER_DUAL_PUSH", cardinality_source)
        self.assertIn("ActuatorDriver::COVER_DUAL_LATCH", cardinality_source)
        self.assertRegex(
            cardinality_source,
            r"(?:inputs\.size\(\)|inputCount)\s*(?:!=|==)\s*1",
        )
        self.assertRegex(
            cardinality_source,
            r"(?:inputs\.size\(\)|inputCount)\s*(?:!=|==)\s*2",
        )
        self.assertIn(
            "return ConfigUpdateResult::PIN_COUNT_MISMATCH;",
            cardinality_source,
        )

    def test_apply_uses_the_driver_accepted_by_preflight(self) -> None:
        update = block_after(
            self.config, r"ConfigUpdateResult\s+ConfigOnofre::update\s*\("
        )
        feature_loop = block_after(
            update, r"for\s*\(\s*auto\s+feature\s*:\s*features\s*\)"
        )
        actuator_group = block_after(
            feature_loop, r"if\s*\(\s*String\(\"ACTUATOR\"\)\.equals"
        )
        normal_start = actuator_group.find("else", actuator_group.find("if (restore)"))
        self.assertGreaterEqual(normal_start, 0)
        normal_update = actuator_group[normal_start:]

        self.assertOrdered(
            normal_update,
            "FeaturePinPlan *plan = findPlan",
            "actuator.driver = plan->driver;",
        )
        self.assertNotRegex(
            normal_update,
            r"actuator\.findDriver\s*\(\s*feature\s*\[\s*\"inputMode\"\s*\]",
        )

    def test_input_handler_rebuild_does_not_touch_outputs_or_knx(self) -> None:
        self.assertIn("void rebuildInputHandlers();", self.actuator_header)
        rebuild = block_after(
            self.actuator, r"void\s+Actuator::rebuildInputHandlers\s*\(\s*\)"
        )
        self.assertIn("buttons.clear();", rebuild)
        self.assertNotIn("new Shutters", rebuild)
        self.assertNotIn("writeToPIN", rebuild)
        self.assertNotRegex(rebuild, r"configPIN\s*\([^,]+,\s*OUTPUT\s*\)")
        self.assertNotIn("knx.callback_assign", rebuild)

    def test_garden_valve_wall_button_uses_the_pressed_toggle_handler(self) -> None:
        rebuild = block_after(
            self.actuator, r"void\s+Actuator::rebuildInputHandlers\s*\(\s*\)"
        )
        self.assertRegex(
            rebuild,
            r"if\s*\(\s*isLight\(\)\s*\|\|\s*isSwitch\(\)\s*\|\|\s*"
            r"isGardenValve\(\)\s*\)",
        )
        driver_switch = block_after(rebuild, r"switch\s*\(\s*driver\s*\)")
        self.assertOrdered(
            driver_switch,
            "case ActuatorDriver::GARDEN_VALVE:",
            "button.setPressedHandler(toogle);",
            "break;",
        )

    def test_metadata_and_input_only_updates_avoid_full_actuator_setup(self) -> None:
        update = block_after(
            self.config, r"ConfigUpdateResult\s+ConfigOnofre::update\s*\("
        )
        preflight = block_after(
            self.config, r"ConfigUpdateResult\s+preparePinUpdate\s*\("
        )
        feature_loop = block_after(
            update, r"for\s*\(\s*auto\s+feature\s*:\s*features\s*\)"
        )
        actuator_group = block_after(
            feature_loop, r"if\s*\(\s*String\(\"ACTUATOR\"\)\.equals"
        )
        normal_start = actuator_group.find("else", actuator_group.find("if (restore)"))
        self.assertGreaterEqual(normal_start, 0)
        normal_update = actuator_group[normal_start:]

        def changed_flag(fragment: str) -> str:
            match = re.search(
                rf"const\s+bool\s+([A-Za-z_]\w*{fragment}[A-Za-z_]*Changed|"
                rf"[A-Za-z_]\w*Changed[A-Za-z_]*{fragment}[A-Za-z_]*|"
                rf"{fragment}s?Changed)\s*=",
                normal_update,
                flags=re.IGNORECASE,
            )
            self.assertIsNotNone(match, f"missing {fragment} changed flag")
            assert match is not None
            return match.group(1)

        inputs_changed = changed_flag("input")
        driver_changed = changed_flag("driver")

        # Hardware-level restart classification belongs in preflight so the
        # old actuator can be made inert and its outputs handed off before any
        # live configuration is mutated. Do not duplicate this policy with
        # apply-local output/course/KNX flags.
        planned_restart = re.search(
            r"plan->restartRequired\s*=\s*([^;]+);",
            preflight,
            flags=re.DOTALL,
        )
        self.assertIsNotNone(planned_restart, "missing preflight restart decision")
        assert planned_restart is not None
        planned_expr = planned_restart.group(1)
        for required in (
            "plan->oldOutputs != plan->outputs",
            "actuator->upCourseTime != nextUpCourseTime",
            "actuator->downCourseTime != nextDownCourseTime",
            "actuator->knxAddress[0] != nextKnxArea",
            "actuator->knxAddress[1] != nextKnxLine",
            "actuator->knxAddress[2] != nextKnxMember",
        ):
            self.assertIn(required, planned_expr)
        self.assertNotIn("oldInputs", planned_expr)
        self.assertNotIn("driver", planned_expr)

        restart = re.search(
            r"const\s+bool\s+((?=\w*restart)(?=\w*required)[A-Za-z_]\w*)"
            r"\s*=\s*([^;]+);",
            normal_update,
            flags=re.IGNORECASE,
        )
        self.assertIsNotNone(restart, "missing explicit controlled-restart decision")
        assert restart is not None
        restart_name, restart_expr = restart.groups()
        self.assertIn("plan->restartRequired", restart_expr)
        for forbidden in (inputs_changed, driver_changed):
            self.assertNotIn(forbidden, restart_expr)

        restart_branch = block_after(
            normal_update,
            rf"if\s*\(\s*{re.escape(restart_name)}\s*\)",
        )
        self.assertIn("restartRequired = true;", restart_branch)

        rebuild_call = normal_update.index("actuator.rebuildInputHandlers();")
        self.assertGreater(rebuild_call, normal_update.index(inputs_changed))
        self.assertGreater(rebuild_call, normal_update.index(driver_changed))

        rebuild_decision = re.search(
            rf"const\s+bool\s+([A-Za-z_]\w*)\s*=\s*([^;]*"
            rf"(?:{re.escape(inputs_changed)}[^;]*{re.escape(driver_changed)}|"
            rf"{re.escape(driver_changed)}[^;]*{re.escape(inputs_changed)})[^;]*);",
            normal_update,
        )
        if rebuild_decision is not None:
            rebuild_branch = block_after(
                normal_update,
                rf"(?:else\s+)?if\s*\(\s*"
                rf"{re.escape(rebuild_decision.group(1))}\s*\)",
            )
        else:
            rebuild_branch = block_after(
                normal_update,
                rf"(?:else\s+)?if\s*\([^)]*(?:"
                rf"{re.escape(inputs_changed)}[^)]*{re.escape(driver_changed)}|"
                rf"{re.escape(driver_changed)}[^)]*{re.escape(inputs_changed)})[^)]*\)",
            )
        self.assertIn("actuator.rebuildInputHandlers();", rebuild_branch)

        # Full setup is never safe inside this request: it can pulse outputs,
        # duplicate KNX callbacks, and recreate the shutter controller. A
        # hardware-level change is persisted and applied by controlled reboot.
        self.assertEqual(normal_update.count("actuator.setup();"), 0)
        self.assertEqual(normal_update.count("actuator.rebuildInputHandlers();"), 1)

        self.assertOrdered(
            update,
            "preparePinUpdate",
            "deactivateForConfigUpdate();",
            "releaseChangedOutputs",
        )
        self.assertIn('responseRoot["restartRequired"] = true;', update)
        self.assertNotIn("requestRestart(", update)

    def test_network_identity_changes_require_response_then_restart(self) -> None:
        update = block_after(
            self.config, r"ConfigUpdateResult\s+ConfigOnofre::update\s*\("
        )
        for snapshot in (
            "previousNodeId",
            "previousWifiSSID",
            "previousWifiSecret",
            "previousWifiIp",
            "previousWifiMask",
            "previousWifiGw",
            "previousAccessPointPassword",
            "previousApiUser",
            "previousApiPassword",
            "previousDhcp",
        ):
            self.assertIn(snapshot, update)
        network_change = re.search(
            r"const\s+bool\s+networkChanged\s*=\s*(.*?);",
            update,
            flags=re.DOTALL,
        )
        self.assertIsNotNone(network_change)
        expression = network_change.group(1)
        for live_value in (
            "nodeId",
            "wifiSSID",
            "wifiSecret",
            "wifiIp",
            "wifiMask",
            "wifiGw",
            "accessPointPassword",
            "dhcp",
        ):
            self.assertIn(live_value, expression)
        self.assertIn("apiCredentialsChanged", update)
        branch = block_after(
            update,
            r"if\s*\(\s*networkChanged\s*\|\|\s*apiCredentialsChanged\s*\)",
        )
        self.assertIn("restartRequired = true;", branch)

        route = self.server[self.server.index('"/config"') :]
        self.assertIn('root["restartRequired"]', route)
        self.assertIn('response->addHeader("Connection", "close")', route)
        self.assertIn("request->onDisconnect", route)
        self.assertIn("config.requestRestart(", route)

        api = block_after(self.panel, r"async\s+function\s+api\s*\(")
        self.assertIn("Date.now() + 2000", api)
        self.assertIn("res.status !== 409", api)
        self.assertIn("Date.now() >= busyDeadline", api)
        self.assertIn("setTimeout(resolve, 120)", api)

    def test_dhcp_metadata_save_does_not_turn_the_live_lease_into_static_config(self) -> None:
        save = block_after(self.panel, r"async\s+function\s+save\s*\(")
        self.assertOrdered(
            save,
            'body.dhcp = $("s-dhcp").getAttribute("aria-checked") === "true";',
            "if (body.dhcp)",
            "delete body.wifiIp;",
            "delete body.wifiMask;",
            "delete body.wifiGw;",
        )

        update = block_after(
            self.config, r"ConfigUpdateResult\s+ConfigOnofre::update\s*\("
        )
        for field, value_name in (
            ("wifiIp", "wifiIpValue"),
            ("wifiMask", "wifiMaskValue"),
            ("wifiGw", "wifiGwValue"),
        ):
            self.assertIn(f'JsonVariantConst {value_name} = root["{field}"];', update)
            self.assertRegex(
                update,
                rf"if\s*\(\s*!dhcp\s*&&\s*!{value_name}\.isUnbound\(\)\s*\)",
            )


if __name__ == "__main__":
    unittest.main(verbosity=2)
