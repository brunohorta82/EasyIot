// Prints, for a fixed configuration, every payload the ESP8266 image builds
// from it: GET /config (panel and cloud), the backup, the stored configuration
// file, a staged restore, and the Home Assistant discovery messages. Built on the host by tools/payload_golden.py from the
// real sources; tools/payload_golden/expected.txt is its output on master.
// Moving strings to flash (F(), PSTR, FPSTR) must leave it byte-identical.
#include "Features.h"
#include "ConfigOnofre.h"
#include "HomeAssistantMqttDiscovery.h"
#include "Irrigation.h"
#include "WebServer.h"
#include "Mqtt.h"
#include "Persistence.h"
#include <map>
#include <ArduinoJson.h>
#include <ArduinoLog.h>
#include <ESP8266WiFi.h>
#include <LittleFS.h>
#include <Wire.h>
#include <esp-knx-ip.h>
#include <cstdio>
#include <string>

// What main.cpp and the core would own.
ConfigOnofre config;
HardwareSerial Serial;
HardwareSerial Serial1;
HostEsp ESP;
HostWiFi WiFi;
TwoWire Wire;
fs::FS LittleFS;
HostLog Log;
OtaStatus otaStatus;
ESPKNXIP knx;

unsigned long millis() { return 3723000ul; }
unsigned long micros() { return 0ul; }
void delay(unsigned long) {}
void yield() {}
void pinMode(uint8_t, uint8_t) {}
void digitalWrite(uint8_t, uint8_t) {}
int digitalRead(uint8_t) { return 0; }
int analogRead(uint8_t) { return 0; }
void analogWrite(uint8_t, int) {}
long random(long) { return 0; }
long random(long, long b) { return b; }

// The network side: a connected local broker that records what it is given.
namespace
{
std::string published;
}
bool mqttConnected() { return true; }
bool publishOnMqtt(const char *topic, const char *payload, bool retain)
{
  published += std::string("PUBLISH ") + topic + (retain ? " retained" : "") + "\n" + payload + "\n";
  return true;
}
void subscribeOnMqtt(const char *) {}
void unsubscribeOnMqtt(const char *) {}
bool cloudIOConnected() { return false; }

// The flash: what the configuration code writes, by path, as written.
namespace
{
std::map<std::string, std::string> files;
}
AtomicJsonWriter::AtomicJsonWriter(const char *targetPath, const char *temporaryPath)
    : target(targetPath), temporary(temporaryPath) {}
AtomicJsonWriter::~AtomicJsonWriter() {}
bool AtomicJsonWriter::begin()
{
  files[target].clear();
  return ok = true;
}
bool AtomicJsonWriter::text(const char *json)
{
  files[target] += json;
  return ok;
}
bool AtomicJsonWriter::value(JsonDocument &document)
{
  std::string out;
  serializeJson(document, out);
  files[target] += out;
  return ok;
}
bool AtomicJsonWriter::value(JsonVariantConst value)
{
  std::string out;
  serializeJson(value, out);
  files[target] += out;
  return ok;
}
bool AtomicJsonWriter::commit() { return committed = ok; }
bool persistJsonAtomically(const char *targetPath, const char *, JsonDocument &document)
{
  std::string out;
  serializeJson(document, out);
  files[targetPath] = out;
  return true;
}
bool clockSynced() { return true; }
String clockNowIso() { return String("2026-12-11T10:00:00"); }

namespace
{
Actuator actuator(const char *id, const char *name, ActuatorDriver driver, ActuatorControlType control,
                  std::vector<unsigned int> outputs, std::vector<unsigned int> inputs,
                  uint8_t area, uint8_t line, uint8_t member, int state)
{
  Actuator a;
  strlcpy(a.uniqueId, id, sizeof(a.uniqueId));
  strlcpy(a.name, name, sizeof(a.name));
  a.driver = driver;
  a.typeControl = control;
  a.outputs = outputs;
  a.inputs = inputs;
  a.knxAddress[0] = area;
  a.knxAddress[1] = line;
  a.knxAddress[2] = member;
  a.state = state;
  a.ready = true;
  return a;
}

Sensor sensor(const char *id, const char *name, SensorDriver driver, std::vector<unsigned int> inputs,
              const char *state)
{
  Sensor s;
  strlcpy(s.uniqueId, id, sizeof(s.uniqueId));
  strlcpy(s.name, name, sizeof(s.name));
  s.driver = driver;
  s.inputs = inputs;
  s.state = state;
  return s;
}

// load() used to write the local irrigation topics into 128-byte fields;
// they are now built when read. Fill the fields where they still exist, so
// both generations of the firmware print what a loaded device prints.
template <typename C>
auto setLoadedTopics(C &c, int) -> decltype(c.irrigationStateTopic[0], void())
{
  snprintf(c.irrigationStateTopic, sizeof(c.irrigationStateTopic), "onofre/%s/irrigation/state", c.chipId);
  snprintf(c.irrigationWriteTopic, sizeof(c.irrigationWriteTopic), "onofre/%s/irrigation/set", c.chipId);
  snprintf(c.cloudIOhealthTopic, sizeof(c.cloudIOhealthTopic), "%s/%s/available", c.cloudIOUsername, c.chipId);
}
template <typename C>
void setLoadedTopics(C &, long) {}

// The CloudIO topics, as connectToCloudIO() wrote them into the fields once
// the cloud answered (master), or as the methods build them (now).
template <typename C>
auto deviceTopics(C &c, int) -> decltype(c.cloudIOwriteTopic[0], std::string())
{
  snprintf(c.cloudIOhealthTopic, sizeof(c.cloudIOhealthTopic), "%s/%s/available", c.cloudIOUsername, c.chipId);
  snprintf(c.cloudIOwriteTopic, sizeof(c.cloudIOwriteTopic), "%s/%s/config/set", c.cloudIOUsername, c.chipId);
  snprintf(c.cloudIOIrrigationStatusTopic, sizeof(c.cloudIOIrrigationStatusTopic), "%s/%s/irrigation/status", c.cloudIOUsername, c.chipId);
  snprintf(c.cloudIOIrrigationWriteTopic, sizeof(c.cloudIOIrrigationWriteTopic), "%s/%s/irrigation/set", c.cloudIOUsername, c.chipId);
  return std::string(c.cloudIOhealthTopic) + "\n" + c.cloudIOwriteTopic + "\n" + c.cloudIOIrrigationStatusTopic + "\n" +
         c.cloudIOIrrigationWriteTopic + "\n" + c.irrigationStateTopic + "\n" + c.irrigationWriteTopic;
}
template <typename C>
std::string deviceTopics(C &c, long)
{
  return std::string(c.cloudIOhealthTopic().c_str()) + "\n" + c.cloudIOwriteTopic().c_str() + "\n" +
         c.cloudIOIrrigationStatusTopic().c_str() + "\n" + c.cloudIOIrrigationWriteTopic().c_str() + "\n" +
         c.irrigationStateTopic().c_str() + "\n" + c.irrigationWriteTopic().c_str();
}

void fixture()
{
  config.templateId = 0;
  strlcpy(config.nodeId, "Quadro Geral", sizeof(config.nodeId));
  strlcpy(config.chipId, "1193046", sizeof(config.chipId));
  strlcpy(config.mqttIpDns, "192.168.1.10", sizeof(config.mqttIpDns));
  config.mqttPort = 1883;
  strlcpy(config.mqttUsername, "ha", sizeof(config.mqttUsername));
  strlcpy(config.mqttPassword, "secret", sizeof(config.mqttPassword));
  snprintf(config.healthTopic, sizeof(config.healthTopic), "onofre/%s/available", config.chipId);
  strlcpy(config.cloudIOUsername, "user1", sizeof(config.cloudIOUsername));
  setLoadedTopics(config, 0);
  strlcpy(config.wifiSSID, "casa", sizeof(config.wifiSSID));
  config.dhcp = true;
  strlcpy(config.wifiIp, "", sizeof(config.wifiIp));
  strlcpy(config.wifiMask, "", sizeof(config.wifiMask));
  strlcpy(config.wifiGw, "", sizeof(config.wifiGw));
  strlcpy(config.apiUser, "admin", sizeof(config.apiUser));

  using C = ActuatorControlType;
  config.actuatores.push_back(actuator("sw1", "Luz Sala", LIGHT_PUSH, C::GPIO_OUTPUT, {4}, {12}, 1, 1, 1, 100));
  config.actuatores.push_back(actuator("sw2", "Candeeiro", LIGHT_LATCH, C::GPIO_OUTPUT, {5}, {13}, 1, 1, 2, 0));
  config.actuatores.push_back(actuator("sw3", "Tomada", SWITCH_PUSH, C::GPIO_OUTPUT, {14}, {}, 0, 0, 0, 0));
  config.actuatores.push_back(actuator("sw4", "Bomba", SWITCH_LATCH, C::GPIO_OUTPUT, {16}, {3}, 2, 0, 0, 100));
  config.actuatores.push_back(actuator("cv1", "Estore", COVER_DUAL_PUSH, C::GPIO_OUTPUT, {4, 5}, {12, 13}, 1, 2, 3, 40));
  config.actuatores.push_back(actuator("cv2", "Toldo", COVER_DUAL_LATCH, C::GPIO_OUTPUT, {14, 16}, {0, 2}, 0, 0, 0, 0));
  config.actuatores.push_back(actuator("cv3", "Janela", COVER_SINGLE_PUSH, C::GPIO_OUTPUT, {1}, {3}, 0, 0, 0, 100));
  config.actuatores.push_back(actuator("gt1", "Portao", GARAGE_PUSH, C::GPIO_OUTPUT, {12}, {13}, 0, 0, 0, 0));
  config.actuatores.back().sensorInverted = true;
  config.actuatores.push_back(actuator("vl1", "Relva", GARDEN_VALVE, C::GPIO_OUTPUT, {13}, {}, 0, 0, 0, 0));
  config.actuatores.back().autoOff = 600;
  config.actuatores.push_back(actuator("vt1", "Virtual", SWITCH_PUSH, C::VIRTUAL, {}, {}, 3, 1, 7, 0));

  config.sensors.push_back(sensor("dh1", "Sala", DHT_22, {2}, "{\"temperature\":21.5,\"humidity\":48}"));
  config.sensors.push_back(sensor("dh2", "Cave", DHT_11, {0}, ""));
  config.sensors.push_back(sensor("ds1", "Agua", DS18B20, {14}, "{\"temperature\":45.2}"));
  config.sensors.push_back(sensor("pr1", "Movimento", PIR, {12}, "{\"binary_state\":1}"));
  config.sensors.push_back(sensor("rn1", "Chuva", RAIN, {13}, ""));
  config.sensors.push_back(sensor("dr1", "Porta", DOOR, {5}, ""));
  config.sensors.push_back(sensor("wn1", "Janela", WINDOW, {4}, ""));
  config.sensors.push_back(sensor("pz1", "Energia", PZEM_004T_V03, {3, 1}, "{\"power\":120}"));
  config.sensors.push_back(sensor("pz2", "Energia Antiga", PZEM_004T_V01, {3, 1}, ""));
  config.sensors.push_back(sensor("lt1", "Luz", LTR303X, {2, 13}, ""));
  config.sensors.push_back(sensor("sh1", "Clima", SHT4X, {2, 13}, ""));
  config.sensors.push_back(sensor("tm1", "Distancia", TMF882X, {2, 13}, ""));
  config.sensors.push_back(sensor("hc1", "Nivel", HCSR04, {14, 12}, ""));
  config.sensors.push_back(sensor("ld1", "Radar", LD2410, {3, 1}, ""));
  config.sensors.push_back(sensor("ld2", "Radar 2420", LD2420, {3, 1}, ""));
  config.sensors.push_back(sensor("ld3", "Radar 2412", LD2412, {3, 1}, ""));
  config.sensors.push_back(sensor("wm1", "Contador", LDC1612, {2, 13}, ""));
  config.sensors.back().waterLiters = 1234.5;
  config.sensors.back().litersPerTurn = 1.0;
  config.sensors.push_back(sensor("tf1", "Cisterna", TOFSENSE, {3, 1}, ""));
  strlcpy(config.sensors[3].motionOutputs[0], "sw1", sizeof(config.sensors[3].motionOutputs[0]));
  config.sensors[3].motionOffDelay = 90;
}

void section(const char *name, const std::string &body)
{
  std::printf("=== %s\n%s\n", name, body.c_str());
}

std::string configJson(bool allFields)
{
  JsonDocument doc;
  JsonVariant root = doc.to<JsonVariant>();
  config.json(root, allFields);
  std::string out;
  serializeJson(doc, out);
  return out;
}
} // namespace

int main()
{
  fixture();
  section("GET /config (panel)", configJson(true));
  section("GET /config (cloud)", configJson(false));
  {
    JsonDocument doc;
    JsonVariant root = doc.to<JsonVariant>();
    const bool complete = config.backup(root);
    std::string out;
    serializeJson(doc, out);
    section(complete ? "backup" : "backup (incomplete)", out);
  }
  {
    const bool stored = config.persist();
    section(stored ? "stored configuration" : "stored configuration (failed)", files[configFilenames::config]);
  }
  initHomeAssistantDiscovery();
  section("Home Assistant discovery", published);
  section("device topics", deviceTopics(config, 0));

  // A restore: the backup of a configuration whose pins do not clash (the one
  // above shares pins on purpose, to list every kind), staged as POST /config
  // with backup:true would stage it.
  {
    std::vector<Actuator> keep = config.actuatores;
    config.actuatores.clear();
    config.sensors.clear();
    using C = ActuatorControlType;
    config.actuatores.push_back(actuator("sw1", "Luz Sala", LIGHT_PUSH, C::GPIO_OUTPUT, {4}, {12}, 1, 1, 1, 100));
    config.actuatores.push_back(actuator("cv1", "Estore", COVER_DUAL_PUSH, C::GPIO_OUTPUT, {5, 14}, {13, 0}, 1, 2, 3, 40));
    config.actuatores.push_back(actuator("vl1", "Relva", GARDEN_VALVE, C::GPIO_OUTPUT, {16}, {}, 0, 0, 0, 0));
    config.actuatores.push_back(actuator("vt1", "Virtual", SWITCH_PUSH, C::VIRTUAL, {}, {1}, 3, 1, 7, 0));
    config.sensors.push_back(sensor("dh1", "Sala", DHT_22, {2}, ""));
    config.sensors.push_back(sensor("pr1", "Movimento", PIR, {3}, ""));
    strlcpy(config.sensors[1].motionOutputs[0], "sw1", sizeof(config.sensors[1].motionOutputs[0]));
    JsonDocument backup;
    JsonVariant root = backup.to<JsonVariant>();
    config.backup(root);
    std::string text;
    serializeJson(backup, text);
    JsonDocument request;
    deserializeJson(request, text);
    JsonObject object = request.as<JsonObject>();
    const ConfigUpdateResult result = config.stageRestore(object);
    char title[64];
    snprintf(title, sizeof(title), "staged restore (result %d)", static_cast<int>(result));
    section(title, files[configFilenames::restore]);
    config.actuatores = keep;
  }
  return 0;
}
