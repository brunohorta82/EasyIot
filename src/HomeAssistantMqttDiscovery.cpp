#include "Features.h"
#include "SamsungNasaBus.h"
#include "MideaAc.h"
#include "HomeAssistantMqttDiscovery.h"
#include "Mqtt.h"
#include "ConfigOnofre.h"
#include "Irrigation.h"
#include "LedStrip.h"
#ifdef WITH_DEYE_SOLARMAN
#include "SolarmanV5.h"
#endif
#if defined(ESP32) && defined(BOILER_SUPPORT)
#include "Boiler.h"
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
#include "OnofreMotor.h"
#endif
extern ConfigOnofre config;

bool homeAssistantOnline(String topic, String payload)
{
  return (topic.compareTo(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/status"))) == 0 || topic.compareTo(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefixLegacy) + F("/status"))) == 0) && payload.compareTo(constantsMqtt::availablePayload) == 0;
}
#ifdef WITH_ACTUATORS
void createHaSwitch(Actuator &sw)
{
  if (!mqttConnected() || sw.isVirtual())
    return;
  String objectStr = "";
  String uniqueId = String(sw.uniqueId);
  JsonDocument doc;
  JsonObject object = doc.to<JsonObject>();
  object[F("name")] = sw.name;
  object[F("uniq_id")] = uniqueId;
  object[F("cmd_t")] = sw.writeTopic().c_str();
  JsonObject device = object[F("dev")].to<JsonObject>();
  device[F("ids")] = String(F("OnOfre-")) + String(config.chipId);
  device[F("name")] = config.nodeId;
#ifdef ESP32
  device["mdl"] = "V6 - " + String(config.chipId);
#endif
#ifdef ESP8266
  device[F("mdl")] = String(F("V5 - ")) + String(config.chipId);
#endif
  device[F("mf")] = F("OnOfre Portugal");
  device[F("sw")] = String(VERSION);
  object[F("avty_t")] = config.healthTopic;

  if (sw.isGarage())
  {
    object[F("stat_t")] = sw.readTopic().c_str();
    object[F("pl_open")] = ActuatorState::OFF_OPEN;
    object[F("pl_cls")] = ActuatorState::ON_CLOSE;
    object[F("pl_stop")] = ActuatorState::STOP;
    object[F("stat_open")] = ActuatorState::OFF_OPEN;
    object[F("stat_clsd")] = ActuatorState::ON_CLOSE;
    object[F("stat_stopped")] = ActuatorState::STOP;
    object[F("dev_cla")] = F("garage");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/cover/") + uniqueId + F("/config")).c_str(), objectStr.c_str(), false);
  }
  else if (sw.isCover())
  {
    object[F("pl_open")] = ActuatorState::OFF_OPEN;
    object[F("pl_cls")] = ActuatorState::ON_CLOSE;
    object[F("pl_stop")] = ActuatorState::STOP;
    object[F("dev_cla")] = F("shutter");
    object[F("pos_open")] = ActuatorState::OFF_OPEN;
    object[F("pos_clsd")] = ActuatorState::ON_CLOSE;
    object[F("pos_t")] = sw.readTopic().c_str();
    object[F("set_pos_t")] = sw.writeTopic().c_str();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/cover/") + uniqueId + F("/config")).c_str(), objectStr.c_str(), false);
  }
  else if (sw.isLight() || sw.isSwitch())
  {
    object[F("stat_t")] = sw.readTopic().c_str();
    object[F("pl_on")] = ActuatorState::ON_CLOSE;
    object[F("pl_off")] = ActuatorState::OFF_OPEN;
    String family = sw.familyToText();
    family.toLowerCase();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/") + family + F("/") + uniqueId + F("/config")).c_str(), objectStr.c_str(), false);
  }
  else if (sw.isGardenValve())
  {
    object[F("stat_t")] = sw.readTopic().c_str();
    object[F("ic")] = F("mdi:pipe-valve");
    object[F("pl_on")] = ActuatorState::ON_CLOSE;
    object[F("pl_off")] = ActuatorState::OFF_OPEN;
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/switch/") + uniqueId + F("/config")).c_str(), objectStr.c_str(), false);
  }
  doc.clear();
}
#endif

#ifdef WITH_DEYE_SOLARMAN
namespace
{
// Home Assistant entities of a Deye inverter feature (DEYE_SOLARMAN and
// DEYE_BLE), shared by discovery and removal.
struct DeyeEntity
{
  const char *id;   // unique-id prefix
  const char *path; // where the value sits in the payload
  const char *label;
  const char *unit;
  const char *deviceClass;
  const char *stateClass;
  uint8_t minPhases; // 3: three-phase map only (L3, internal CT, UPS)
  bool gen;          // GEN port: announced once the inverter shows it in use
};
const char *const kW = "W";
const char *const kWh = "kWh";
const char *const kV = "V";
const char *const kPower = "power";
const char *const kEnergy = "energy";
const char *const kVoltage = "voltage";
const char *const kMeasurement = "measurement";
const char *const kIncreasing = "total_increasing";
const DeyeEntity deyeEntities[] = {
    {"power", "power", "Load Power", kW, kPower, kMeasurement, 1},
    {"pv", "pv", "Total PV Power", kW, kPower, kMeasurement, 1},
    {"grid", "grid", "Grid", kW, kPower, kMeasurement, 1},
    {"batteryPower", "batteryPower", "Battery Power", kW, kPower, kMeasurement, 1},
    {"soc", "soc", "Battery SOC", "%", "battery", kMeasurement, 1},
    {"voltage", "voltage", "Grid L1 Voltage", kV, kVoltage, kMeasurement, 1},
    {"frequency", "frequency", "Grid Frequency", "Hz", "frequency", kMeasurement, 1},
    {"powerImport", "powerImport", "Total Energy Bought", kWh, kEnergy, kIncreasing, 1},
    {"powerExport", "powerExport", "Total Energy Sold", kWh, kEnergy, kIncreasing, 1},
    {"production", "production", "Total Production", kWh, kEnergy, kIncreasing, 1},
    // 0 standby, 1 self-check, 2 normal, 3 alarm, 4 fault. A plain number:
    // no unit, no device class.
    {"runState", "runState", "Run State", nullptr, nullptr, nullptr, 1},
    {"battery_voltage", "batteryVoltage", "Battery Voltage", kV, kVoltage, kMeasurement, 1},
    {"battery_current", "batteryCurrent", "Battery Current", "A", "current", kMeasurement, 1},
    {"daily_production", "detail.today[0]", "Daily Production", kWh, kEnergy, kIncreasing, 1},
    {"daily_load_consumption", "detail.today[1]", "Daily Load Consumption", kWh, kEnergy, kIncreasing, 1},
    {"daily_energy_bought", "detail.today[2]", "Daily Energy Bought", kWh, kEnergy, kIncreasing, 1},
    {"daily_energy_sold", "detail.today[3]", "Daily Energy Sold", kWh, kEnergy, kIncreasing, 1},
    {"daily_battery_charge", "detail.today[4]", "Daily Battery Charge", kWh, kEnergy, kIncreasing, 1},
    {"daily_battery_discharge", "detail.today[5]", "Daily Battery Discharge", kWh, kEnergy, kIncreasing, 1},
    {"total_load_consumption", "detail.total[1]", "Total Load Consumption", kWh, kEnergy, kIncreasing, 1},
    {"total_battery_charge", "detail.total[4]", "Total Battery Charge", kWh, kEnergy, kIncreasing, 1},
    {"total_battery_discharge", "detail.total[5]", "Total Battery Discharge", kWh, kEnergy, kIncreasing, 1},
    {"dc_temperature", "detail.temp[0]", "DC Temperature", "°C", "temperature", kMeasurement, 1},
    {"ac_temperature", "detail.temp[1]", "AC Temperature", "°C", "temperature", kMeasurement, 1},
    {"battery_temperature", "detail.temp[2]", "Battery Temperature", "°C", "temperature", kMeasurement, 1},
    {"grid_l2_voltage", "detail.gridV[1]", "Grid L2 Voltage", kV, kVoltage, kMeasurement, 2},
    {"grid_l3_voltage", "detail.gridV[2]", "Grid L3 Voltage", kV, kVoltage, kMeasurement, 3},
    {"grid_l1_power", "detail.gridP[0]", "Grid L1 Power", kW, kPower, kMeasurement, 1},
    {"grid_l2_power", "detail.gridP[1]", "Grid L2 Power", kW, kPower, kMeasurement, 2},
    {"grid_l3_power", "detail.gridP[2]", "Grid L3 Power", kW, kPower, kMeasurement, 3},
    {"grid_power", "detail.gridW", "Grid Power", kW, kPower, kMeasurement, 1},
    {"internal_ct_power", "detail.ctInt", "Internal CT Power", kW, kPower, kMeasurement, 3},
    {"external_ct_l1_power", "detail.ctP[0]", "External CT L1 Power", kW, kPower, kMeasurement, 1},
    {"external_ct_l2_power", "detail.ctP[1]", "External CT L2 Power", kW, kPower, kMeasurement, 2},
    {"external_ct_l3_power", "detail.ctP[2]", "External CT L3 Power", kW, kPower, kMeasurement, 3},
    {"external_ct_power", "detail.ctW", "External CT Power", kW, kPower, kMeasurement, 1},
    {"output_l1_voltage", "detail.outV[0]", "Output L1 Voltage", kV, kVoltage, kMeasurement, 1},
    {"output_l2_voltage", "detail.outV[1]", "Output L2 Voltage", kV, kVoltage, kMeasurement, 2},
    {"output_l3_voltage", "detail.outV[2]", "Output L3 Voltage", kV, kVoltage, kMeasurement, 3},
    {"inverter_l1_power", "detail.invP[0]", "Inverter L1 Power", kW, kPower, kMeasurement, 1},
    {"inverter_l2_power", "detail.invP[1]", "Inverter L2 Power", kW, kPower, kMeasurement, 2},
    {"inverter_l3_power", "detail.invP[2]", "Inverter L3 Power", kW, kPower, kMeasurement, 3},
    {"inverter_power", "detail.invW", "Inverter Power", kW, kPower, kMeasurement, 1},
    {"output_frequency", "detail.outHz", "Output Frequency", "Hz", "frequency", kMeasurement, 1},
    {"ups_power", "detail.ups", "UPS Power", kW, kPower, kMeasurement, 3},
    {"load_l1_voltage", "detail.loadV[0]", "Load L1 Voltage", kV, kVoltage, kMeasurement, 1},
    {"load_l2_voltage", "detail.loadV[1]", "Load L2 Voltage", kV, kVoltage, kMeasurement, 2},
    {"load_l3_voltage", "detail.loadV[2]", "Load L3 Voltage", kV, kVoltage, kMeasurement, 3},
    {"load_l1_power", "detail.loadP[0]", "Load L1 Power", kW, kPower, kMeasurement, 1},
    {"load_l2_power", "detail.loadP[1]", "Load L2 Power", kW, kPower, kMeasurement, 2},
    {"load_l3_power", "detail.loadP[2]", "Load L3 Power", kW, kPower, kMeasurement, 3},
    // The GEN port, only for an inverter that uses it (Sensor::deyeGenSeen).
    // A message without these keys (the optional read failed) reads unknown.
    {"daily_gen_energy", "detail.today[6]", "Daily Gen Energy", kWh, kEnergy, kIncreasing, 1, true},
    {"total_gen_energy", "detail.total[6]", "Total Gen Energy", kWh, kEnergy, kIncreasing, 1, true},
    {"gen_power", "detail.genW", "Gen Power", kW, kPower, kMeasurement, 1, true},
    {"gen_l1_voltage", "detail.genV[0]", "Gen L1 Voltage", kV, kVoltage, kMeasurement, 1, true},
    {"gen_l2_voltage", "detail.genV[1]", "Gen L2 Voltage", kV, kVoltage, kMeasurement, 3, true},
    {"gen_l3_voltage", "detail.genV[2]", "Gen L3 Voltage", kV, kVoltage, kMeasurement, 3, true},
    {"gen_l1_power", "detail.genP[0]", "Gen L1 Power", kW, kPower, kMeasurement, 3, true},
    {"gen_l2_power", "detail.genP[1]", "Gen L2 Power", kW, kPower, kMeasurement, 3, true},
    {"gen_l3_power", "detail.genP[2]", "Gen L3 Power", kW, kPower, kMeasurement, 3, true},
    {"pv1_power", "detail.pvP[0]", "PV1 Power", kW, kPower, kMeasurement, 1},
    {"pv2_power", "detail.pvP[1]", "PV2 Power", kW, kPower, kMeasurement, 1},
    {"pv3_power", "detail.pvP[2]", "PV3 Power", kW, kPower, kMeasurement, 1},
    {"pv4_power", "detail.pvP[3]", "PV4 Power", kW, kPower, kMeasurement, 1},
    {"pv1_voltage", "detail.pvV[0]", "PV1 Voltage", kV, kVoltage, kMeasurement, 1},
    {"pv1_current", "detail.pvI[0]", "PV1 Current", "A", "current", kMeasurement, 1},
    {"pv2_voltage", "detail.pvV[1]", "PV2 Voltage", kV, kVoltage, kMeasurement, 1},
    {"pv2_current", "detail.pvI[1]", "PV2 Current", "A", "current", kMeasurement, 1},
    {"pv3_voltage", "detail.pvV[2]", "PV3 Voltage", kV, kVoltage, kMeasurement, 1},
    {"pv3_current", "detail.pvI[2]", "PV3 Current", "A", "current", kMeasurement, 1},
    {"pv4_voltage", "detail.pvV[3]", "PV4 Voltage", kV, kVoltage, kMeasurement, 1},
    {"pv4_current", "detail.pvI[3]", "PV4 Current", "A", "current", kMeasurement, 1},
};
struct DeyeFlag
{
  const char *key;
  const char *label;
  const char *deviceClass;
  bool gen; // as DeyeEntity::gen
};
const DeyeFlag deyeFlags[] = {
    {"gridStop", "Grid Stop", "problem"},
    {"gridRelay", "Grid Relay", "power"},
    {"genRelay", "Gen Relay", "power", true},
};

uint8_t deyePhases(const Sensor &s)
{
  return s.deyeModel == static_cast<uint8_t>(solarman::DeyeModel::SINGLE_PHASE) ? 2 : 3;
}
} // namespace

void removeDeyeFromHomeAssistant(const Sensor &s)
{
  if (!mqttConnected())
    return;
  const String uniqueId(s.uniqueId);
  const String prefix = String(constantsMqtt::homeAssistantAutoDiscoveryPrefix);
  // Every entity whatever the model: the model may have changed since.
  for (const auto &entity : deyeEntities)
    publishOnMqtt((prefix + "/sensor/" + entity.id + uniqueId + "/config").c_str(), "", false);
  for (const auto &flag : deyeFlags)
    publishOnMqtt((prefix + "/binary_sensor/" + flag.key + uniqueId + "/config").c_str(), "", false);
}
#endif

#ifdef WITH_TANK_LEVEL
// The tank's fill in percent, beside a level meter's distance: announced while
// it is a TANK with both distances set, taken away (an empty config) otherwise.
// `object` is the distance entity just announced; it is changed here.
static void announceTankLevel(Sensor &s, JsonObject object, const String &uniqueId)
{
  const String topic = String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/level") + uniqueId + F("/config");
  if (!s.levelShown())
  {
    publishOnMqtt(topic.c_str(), "", false);
    return;
  }
  String objectStr;
  object[F("uniq_id")] = String(F("level")) + uniqueId;
  object[F("name")] = String(s.name) + F(" nivel");
  object[F("unit_of_meas")] = F("%");
  object.remove("dev_cla");
  object.remove("ent_cat");
  object[F("stat_cla")] = F("measurement");
  object[F("val_tpl")] = F("{{ value_json.level | round(1) }}");
  object[F("ic")] = F("mdi:storage-tank");
  serializeJson(object, objectStr);
  publishOnMqtt(topic.c_str(), objectStr.c_str(), false);
}
#endif

void addToHomeAssistant(Sensor &s)
{
  String chip = String(config.chipId);
  String objectStr = "";
  JsonDocument doc;
  JsonObject object = doc.to<JsonObject>();
  object[F("name")] = s.name;
  object[F("uniq_id")] = s.uniqueId;
  object[F("stat_t")] = s.readTopic().c_str();
  object[F("avty_t")] = config.healthTopic;
  JsonObject device = object[F("dev")].to<JsonObject>();
  device[F("ids")] = String(F("OnOfre-")) + String(config.chipId);
  device[F("name")] = config.nodeId;
#ifdef ESP32
  device["mdl"] = "V6 - " + String(config.chipId);
#endif
#ifdef ESP8266
  device[F("mdl")] = String(F("V5 - ")) + String(config.chipId);
#endif
  device[F("mf")] = F("OnOfre Portugal");
  device[F("sw")] = String(VERSION);
  String uniqueId = String(s.uniqueId);
  // Only the drivers this image has (Features.h): a feature of any other is
  // kept in the configuration and never loaded, so never announced.
  switch (s.driver)
  {
#if defined(WITH_SENSORS_BASIC) || defined(WITH_SENSORS_I2C)
#ifdef WITH_SENSORS_BASIC
  case DHT_11:
  case DHT_21:
  case DHT_22:
#endif
#ifdef WITH_SHT4X
  case SHT4X:
#endif
    object[F("uniq_id")] = "temperature" + uniqueId;
    object[F("unit_of_meas")] = F("°C");
    object[F("dev_cla")] = F("temperature");
    object[F("val_tpl")] = F("{{value_json.temperature | round(2)}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);

    objectStr = "";
    object[F("uniq_id")] = "humidity" + uniqueId;
    object[F("unit_of_meas")] = F("%");
    object[F("dev_cla")] = F("humidity");
    object[F("val_tpl")] = F("{{value_json.humidity | round(2) }}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);

    break;
#endif
#ifdef WITH_WATER_METER
  case LDC1612:
    // Two entities. The total carries device_class water and state_class
    // total_increasing, which is exactly what Home Assistant's water dashboard
    // looks for — with those two it appears there on its own, with daily and
    // monthly consumption, and no template or helper to write.
    object[F("uniq_id")] = "water" + uniqueId;
    object[F("name")] = String(s.name) + F(" total");
    object[F("unit_of_meas")] = F("L");
    object[F("dev_cla")] = F("water");
    object[F("stat_cla")] = F("total_increasing");
    object[F("val_tpl")] = F("{{ value_json.liters | round(0) }}");
    object[F("ic")] = F("mdi:water");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);

    objectStr = "";
    object[F("uniq_id")] = "waterflow" + uniqueId;
    object[F("name")] = String(s.name) + F(" caudal");
    object[F("unit_of_meas")] = F("L/min");
    object[F("dev_cla")] = F("volume_flow_rate");
    object[F("stat_cla")] = F("measurement");
    object[F("val_tpl")] = F("{{ value_json.flow | round(1) }}");
    object[F("ic")] = F("mdi:water-pump");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    break;
#endif
#ifdef WITH_SENSORS_I2C
  case LTR303X:
    object[F("uniq_id")] = uniqueId;
    object[F("unit_of_meas")] = F("lx");
    object[F("dev_cla")] = F("illuminance");
    object[F("val_tpl")] = F("{{value_json.lux  | round(2) }}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    break;
#endif
#ifdef WITH_SENSORS_BASIC
  case HCSR04:
    object[F("uniq_id")] = uniqueId;
    object[F("unit_of_meas")] = F("cm");
    object[F("dev_cla")] = F("distance");
    object[F("val_tpl")] = F("{{value_json.distance}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    break;
#endif
#ifdef WITH_TOFSENSE
  case TOFSENSE:
    // Two entities. The distance is the measurement; the signal strength is
    // what says whether to believe it, and without it a reading taken off a
    // dark or angled surface looks exactly like a good one.
    object[F("uniq_id")] = uniqueId;
    object[F("unit_of_meas")] = F("cm");
    object[F("dev_cla")] = F("distance");
    object[F("stat_cla")] = F("measurement");
    object[F("val_tpl")] = F("{{value_json.distance | round(1) }}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);

    objectStr = "";
    object[F("uniq_id")] = "strength" + uniqueId;
    object[F("name")] = String(s.name) + F(" sinal");
    object.remove("unit_of_meas");
    object.remove("dev_cla");
    object[F("stat_cla")] = F("measurement");
    object[F("val_tpl")] = F("{{ value_json.strength }}");
    object[F("ic")] = F("mdi:signal");
    object[F("ent_cat")] = F("diagnostic");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
#ifdef WITH_TANK_LEVEL
    object.remove("ic");
    announceTankLevel(s, object, uniqueId);
#endif
    break;
#endif
#ifdef WITH_SEN0676
  case SEN0676:
    // Same distance entity as the TOFSense: centimetres, one decimal.
    object[F("uniq_id")] = uniqueId;
    object[F("unit_of_meas")] = F("cm");
    object[F("dev_cla")] = F("distance");
    object[F("stat_cla")] = F("measurement");
    object[F("val_tpl")] = F("{{value_json.distance | round(1) }}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
#ifdef WITH_TANK_LEVEL
    announceTankLevel(s, object, uniqueId);
#endif
    break;
#endif
#ifdef WITH_TMF882X
  case TMF882X:
    object[F("uniq_id")] = uniqueId;
    object[F("unit_of_meas")] = F("mm");
    object[F("dev_cla")] = F("level");
    object[F("val_tpl")] = F("{{value_json.distance}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    break;
#endif
#if defined(WITH_LD2410) || defined(WITH_PRESENCE_LD)
#ifdef WITH_LD2410
  case LD2410:
#endif
  // The LD2412 publishes the LD2410's own keys, so it is announced the same way.
#ifdef WITH_PRESENCE_LD
  case LD2412:
#endif
    object[F("name")] = F("Movimento");
    object[F("uniq_id")] = uniqueId + F("motion");
    object[F("dev_cla")] = F("motion");
    object[F("pl_on")] = Payloads::motionOnPayload;
    object[F("pl_off")] = Payloads::motionOffPayload;
    object[F("val_tpl")] = F("{{value_json.motion}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/binary_sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    delay(1);
    object[F("name")] = F("Presença");
    object[F("uniq_id")] = uniqueId + F("occupancy");
    object[F("dev_cla")] = F("occupancy");
    object[F("pl_on")] = Payloads::motionOnPayload;
    object[F("pl_off")] = Payloads::motionOffPayload;
    object[F("val_tpl")] = F("{{value_json.occupancy}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/binary_sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    delay(1);

    object[F("name")] = F("Distancia alvo parado");
    object[F("uniq_id")] = uniqueId + F("stationaryTargetDistance");
    object[F("unit_of_meas")] = F("cm");
    object[F("dev_cla")] = F("distance");
    object[F("val_tpl")] = F("{{value_json.stationaryTargetDistance}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    delay(1);

    object[F("name")] = F("Energia alvo parado");
    object[F("uniq_id")] = uniqueId + F("stationaryTargetEnergy");
    object[F("unit_of_meas")] = F("%");
    object[F("dev_cla")] = F("power_factor");
    object[F("val_tpl")] = F("{{value_json.stationaryTargetEnergy}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    delay(1);

    object[F("name")] = F("Energia alvo em movimento");
    object[F("uniq_id")] = uniqueId + F("movingTargetEnergy");
    object[F("unit_of_meas")] = F("%");
    object[F("dev_cla")] = F("power_factor");
    object[F("val_tpl")] = F("{{value_json.movingTargetEnergy}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    delay(1);

    object[F("name")] = F("Distancia alvo em movimento");
    object[F("uniq_id")] = uniqueId + F("movingTargetDistance");
    object[F("unit_of_meas")] = F("cm");
    object[F("dev_cla")] = F("distance");
    object[F("val_tpl")] = F("{{value_json.movingTargetDistance}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    delay(1);
    break;
#endif
#ifdef WITH_PRESENCE_LD
  case LD2420:
    object[F("name")] = F("Movimento");
    object[F("uniq_id")] = uniqueId + F("motion");
    object[F("dev_cla")] = F("motion");
    object[F("pl_on")] = Payloads::motionOnPayload;
    object[F("pl_off")] = Payloads::motionOffPayload;
    object[F("val_tpl")] = F("{{value_json.motion}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/binary_sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    delay(1);

    object[F("name")] = F("Presença");
    object[F("uniq_id")] = uniqueId + F("occupancy");
    object[F("dev_cla")] = F("occupancy");
    object[F("pl_on")] = Payloads::presenceOnPayload;
    object[F("pl_off")] = Payloads::presenceOffPayload;
    object[F("val_tpl")] = F("{{value_json.occupancy}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/binary_sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    delay(1);

    object[F("name")] = F("Distancia alvo");
    object[F("uniq_id")] = uniqueId + F("distance");
    object[F("unit_of_meas")] = F("cm");
    object[F("dev_cla")] = F("distance");
    object[F("val_tpl")] = F("{{value_json.distance}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    delay(1);
    break;
#endif
#ifdef WITH_SENSORS_BASIC
  case RAIN:
    object[F("uniq_id")] = uniqueId;
    object[F("ic")] = F("mdi:weather-pouring");
    object[F("val_tpl")] = F("{{value_json.rain}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    break;
  case PIR:
    object[F("uniq_id")] = uniqueId;
    object[F("dev_cla")] = F("motion");
    object[F("pl_on")] = Payloads::motionOnPayload;
    object[F("pl_off")] = Payloads::motionOffPayload;
    object[F("val_tpl")] = F("{{value_json.motion}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/binary_sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    break;
  case DOOR:
    object[F("uniq_id")] = uniqueId;
    object[F("dev_cla")] = F("door");
    object[F("pl_on")] = Payloads::windowDoornOnPayload;
    object[F("pl_off")] = Payloads::windowDoornOffPayload;
    object[F("val_tpl")] = F("{{value_json.state}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/binary_sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    break;
  case WINDOW:
    object[F("uniq_id")] = uniqueId;
    object[F("dev_cla")] = F("window");
    object[F("pl_on")] = Payloads::windowDoornOnPayload;
    object[F("pl_off")] = Payloads::windowDoornOffPayload;
    object[F("val_tpl")] = F("{{value_json.state}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/binary_sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    break;
  case DS18B20:
    object[F("uniq_id")] = uniqueId;
    object[F("unit_of_meas")] = F("°C");
    object[F("dev_cla")] = F("temperature");
    object[F("val_tpl")] = F("{{value_json.temperature | round(2)}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    break;
#endif
#ifdef WITH_PZEM
  case PZEM_004T_V03:
    object[F("name")] = String(s.name) + F(" Power");
    object[F("uniq_id")] = "p" + uniqueId;
    object[F("unit_of_meas")] = F("W");
    object[F("dev_cla")] = F("power");
    object[F("stat_cla")] = F("measurement");
    object[F("val_tpl")] = F("{{value_json.power | round(2)}}");
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);

    object[F("name")] = String(s.name) + F(" Current");
    object[F("uniq_id")] = "c" + uniqueId;
    object[F("unit_of_meas")] = F("A");
    object[F("stat_cla")] = F("measurement");
    object[F("dev_cla")] = F("current");
    object[F("val_tpl")] = F("{{value_json.current | round(2)}}");
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);

    object[F("name")] = String(s.name) + F(" Voltage");
    object[F("uniq_id")] = "v" + uniqueId;
    object[F("unit_of_meas")] = F("V");
    object[F("dev_cla")] = F("voltage");
    object[F("stat_cla")] = F("measurement");
    object[F("val_tpl")] = F("{{value_json.voltage | round(2)}}");
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);

    object[F("name")] = String(s.name) + F(" Power Factor");
    object.remove("unit_of_meas");
    object[F("dev_cla")] = F("power_factor");
    object[F("stat_cla")] = F("measurement");
    object[F("uniq_id")] = "pf" + uniqueId;
    object[F("val_tpl")] = F("{{value_json.powerFactor | round(2)}}");
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);

    object[F("name")] = String(s.name) + F(" Frequency");
    object[F("uniq_id")] = "f" + uniqueId;
    object[F("unit_of_meas")] = F("Hz");
    object[F("dev_cla")] = F("frequency");
    object[F("stat_cla")] = F("measurement");
    object[F("val_tpl")] = F("{{value_json.frequency}}");
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);

    object[F("name")] = String(s.name) + F(" Energy");
    object[F("uniq_id")] = "e" + uniqueId;
    object[F("unit_of_meas")] = F("kWh");
    object[F("dev_cla")] = F("energy");
    object[F("stat_cla")] = F("total_increasing");
    object[F("val_tpl")] = F("{{value_json.energy | round(2)}}");
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/sensor/") + (object[F("uniq_id")] | "") + F("/config")).c_str(), objectStr.c_str(), false);
    break;
#endif
#ifdef WITH_HAN
  case HAN:
    // No HAN board has an SHT4x anymore, so the meter is not announced as a
    // temperature or humidity sensor.
    object[F("name")] = F("Contract");
    object["uniq_id"] = "demandControlT1" + chip;
    // The contracted power is apparent power: Home Assistant rejects kVA with
    // the "power" class and drops the whole entity. Literals stay in flash so
    // the ESP8266 HAN does not grow its static RAM.
    object[F("dev_cla")] = F("apparent_power");
    object[F("unit_of_meas")] = F("kVA");
    object[F("val_tpl")] = F("{{value_json.demandControlT1}}");
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    object["name"] = "Tarif";
    object["uniq_id"] = "tarif" + chip;
    object["dev_cla"] = "enum";
    object["unit_of_meas"] = "";
    object["val_tpl"] = "{{value_json.tarif}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    object.remove("unit_of_meas");
    object.remove("stat_cla");
    object["name"] = "Date";
    object["uniq_id"] = "dt" + chip;
    object["dev_cla"] = "enum";
    object["ic"] = "mdi:calendar";
    object["val_tpl"] = "{{value_json.dateTime}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    object["name"] = "LP Date";
    object["uniq_id"] = "lpdate" + chip;
    object["dev_cla"] = "enum";
    object["ic"] = "mdi:calendar";
    object["val_tpl"] = "{{value_json.lpDate}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    object.remove("ic");
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    object["name"] = "Power Import";
    object["uniq_id"] = "power" + chip;
    object["unit_of_meas"] = "W";
    object["dev_cla"] = "power";
    object["stat_cla"] = "measurement";
    object["val_tpl"] = "{{value_json.power}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    object["name"] = "Power Export";
    object["uniq_id"] = "export" + chip;
    object["unit_of_meas"] = "W";
    object["dev_cla"] = "power";
    object["stat_cla"] = "measurement";
    object["val_tpl"] = "{{value_json.export}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    object["name"] = "Current";
    object["uniq_id"] = "current" + chip;
    object["unit_of_meas"] = "A";
    object["stat_cla"] = "measurement";
    object["dev_cla"] = "current";
    object["val_tpl"] = "{{value_json.current}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    object["name"] = "Voltage";
    object["uniq_id"] = "voltage" + chip;
    object["unit_of_meas"] = "V";
    object["dev_cla"] = "voltage";
    object["stat_cla"] = "measurement";
    object["val_tpl"] = "{{value_json.voltage}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    object.remove("unit_of_meas");
    object["name"] = "Power Factor";
    object["dev_cla"] = "power_factor";
    object["stat_cla"] = "measurement";
    object["uniq_id"] = "powerFactor" + chip;
    object["val_tpl"] = "{{value_json.powerFactor}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    object["name"] = "Frequency";
    object["uniq_id"] = "frequency" + chip;
    object["unit_of_meas"] = "Hz";
    object["dev_cla"] = "frequency";
    object["stat_cla"] = "measurement";
    object["val_tpl"] = "{{value_json.frequency}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    object["name"] = "Energy Import";
    object["uniq_id"] = "powerImport" + chip;
    object["unit_of_meas"] = "kWh";
    object["dev_cla"] = "energy";
    object["stat_cla"] = "total_increasing";
    object["val_tpl"] = "{{value_json.powerImport}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    object["name"] = "Energy Export";
    object["uniq_id"] = "powerExport" + chip;
    object["unit_of_meas"] = "kWh";
    object["dev_cla"] = "energy";
    object["stat_cla"] = "total_increasing";
    object["val_tpl"] = "{{value_json.powerExport}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    object["name"] = "Off Peak";
    object["uniq_id"] = "rate1" + chip;
    object["unit_of_meas"] = "kWh";
    object["dev_cla"] = "energy";
    object["stat_cla"] = "total_increasing";
    object["val_tpl"] = "{{value_json.rate1}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    object["name"] = "Peak";
    object["uniq_id"] = "rate2" + chip;
    object["unit_of_meas"] = "kWh";
    object["dev_cla"] = "energy";
    object["stat_cla"] = "total_increasing";
    object["val_tpl"] = "{{value_json.rate2}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    object["name"] = "Middle";
    object["uniq_id"] = "rate3" + chip;
    object["unit_of_meas"] = "kWh";
    object["dev_cla"] = "energy";
    object["stat_cla"] = "total_increasing";
    object["val_tpl"] = "{{value_json.rate3}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);

    // 15-minute load-profile increments, in Wh (DEF-C44-509), not the kWh
    // totalizers above. device_class energy is only valid with total or
    // total_increasing, and these values are one interval, so they stay
    // measurements without that device class. The old entities (dtp, paei,
    // prerc, preri, paee) pointed at the fixed 32-bit layout; an empty config
    // drops them.
    {
      // Everything below lives in flash: on the ESP8266 a static table of
      // literals is static RAM, and this one cost 768 B (see CHANGELOG).
      // Each record is name, uniq_id prefix, unit, device class and the
      // payload key, NUL-terminated and in that order; an empty unit or
      // device class is left out of the entity. The template is always
      // "{{value_json.<key>}}", so it is built here instead of stored.
      static const char kRetiredIds[] PROGMEM = "dtp\0paei\0prerc\0preri\0paee\0";
      static const char kLpSensors[] PROGMEM =
          "LP Import\0lpimport\0Wh\0\0lpImport\0"
          "LP Export\0lpexport\0Wh\0\0lpExport\0"
          "LP Reactive +Ri\0lpri\0varh\0\0lpReactiveRi\0"
          "LP Reactive +Rc\0lprc\0varh\0\0lpReactiveRc\0"
          "LP Reactive -Ri\0lprineg\0varh\0\0lpReactiveRiNeg\0"
          "LP Reactive -Rc\0lprcneg\0varh\0\0lpReactiveRcNeg\0"
          "LP Voltage\0lpvoltage\0V\0voltage\0lpVoltage\0"
          "LP Voltage L1\0lpvoltagel1\0V\0voltage\0lpVoltageL1\0"
          "LP Voltage L2\0lpvoltagel2\0V\0voltage\0lpVoltageL2\0"
          "LP Voltage L3\0lpvoltagel3\0V\0voltage\0lpVoltageL3\0"
          "LP GMT\0lpgmt\0\0\0lpGmt\0"
          "LP AMR\0lpamr\0\0\0lpAmr\0";
      for (const char *id = kRetiredIds; pgm_read_byte(id) != 0; id += strlen_P(id) + 1)
        publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + FPSTR(id) + chip + "/config").c_str(), "", false);
      const char *cursor = kLpSensors;
      while (pgm_read_byte(cursor) != 0)
      {
        const String name = FPSTR(cursor);
        cursor += name.length() + 1;
        const String id = FPSTR(cursor);
        cursor += id.length() + 1;
        const String unit = FPSTR(cursor);
        cursor += unit.length() + 1;
        const String deviceClass = FPSTR(cursor);
        cursor += deviceClass.length() + 1;
        const String key = FPSTR(cursor);
        cursor += key.length() + 1;
        object["name"] = name;
        object["uniq_id"] = id + chip;
        if (unit.length() > 0)
        {
          object["unit_of_meas"] = unit;
          object["stat_cla"] = "measurement";
        }
        else
        {
          object.remove("unit_of_meas");
          object.remove("stat_cla");
        }
        if (deviceClass.length() > 0)
          object["dev_cla"] = deviceClass;
        else
          object.remove("dev_cla");
        object["val_tpl"] = "{{value_json." + key + "}}";
        objectStr.clear();
        serializeJson(object, objectStr);
        publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);
      }
    }

    object.remove("stat_cla");
    object["name"] = "Signal";
    object["uniq_id"] = "sg" + chip;
    object["dev_cla"] = "signal_strength";
    object["unit_of_meas"] = "dB";
    object["val_tpl"] = "{{value_json.signal}}";
    objectStr.clear();
    serializeJson(object, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);
#if defined(ESP32) && defined(HAN_METER_AUTODETECT)
    // A three-phase (EB3) meter also reports each phase. Published only once
    // the meter has said it is one (Sensors.cpp calls this again then), so a
    // single-phase meter gets no entities that would stay unknown.
    if (hanMeterPhases() == 3)
    {
      struct HanPhaseEntity
      {
        const char *key;
        const char *name;
        const char *unit;
        const char *deviceClass;
        const char *valueTemplate;
      };
      static const HanPhaseEntity phaseEntities[] = {
          {"voltageL2", "Voltage L2", "V", "voltage", "{{value_json.voltageL2}}"},
          {"voltageL3", "Voltage L3", "V", "voltage", "{{value_json.voltageL3}}"},
          {"currentL2", "Current L2", "A", "current", "{{value_json.currentL2}}"},
          {"currentL3", "Current L3", "A", "current", "{{value_json.currentL3}}"},
          {"currentTotal", "Current Total", "A", "current", "{{value_json.currentTotal}}"},
          {"powerL1", "Power Import L1", "W", "power", "{{value_json.powerL1}}"},
          {"powerL2", "Power Import L2", "W", "power", "{{value_json.powerL2}}"},
          {"powerL3", "Power Import L3", "W", "power", "{{value_json.powerL3}}"},
          {"exportL1", "Power Export L1", "W", "power", "{{value_json.exportL1}}"},
          {"exportL2", "Power Export L2", "W", "power", "{{value_json.exportL2}}"},
          {"exportL3", "Power Export L3", "W", "power", "{{value_json.exportL3}}"},
          {"powerFactorL1", "Power Factor L1", nullptr, "power_factor", "{{value_json.powerFactorL1}}"},
          {"powerFactorL2", "Power Factor L2", nullptr, "power_factor", "{{value_json.powerFactorL2}}"},
          {"powerFactorL3", "Power Factor L3", nullptr, "power_factor", "{{value_json.powerFactorL3}}"},
      };
      object["stat_cla"] = "measurement";
      for (const auto &entity : phaseEntities)
      {
        object["name"] = entity.name;
        object["uniq_id"] = String(entity.key) + chip;
        if (entity.unit)
          object["unit_of_meas"] = entity.unit;
        else
          object.remove("unit_of_meas");
        object["dev_cla"] = entity.deviceClass;
        object["val_tpl"] = entity.valueTemplate;
        objectStr.clear();
        serializeJson(object, objectStr);
        publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);
      }
    }
#endif
#if defined(ESP8266) && defined(HAN_METER_AUTODETECT)
    // The same fourteen entities the ESP32 builds keep in the table above. Here
    // that table would be about a kilobyte of static RAM, so every piece is a
    // flash string and the key, the name and the template are put together as
    // each one is published. Same keys, names and order as the ESP32 list.
    if (hanMeterPhases() == 3)
    {
      object["stat_cla"] = "measurement";
      for (uint8_t metric = 0; metric < 5; ++metric)
      {
        PGM_P key;
        PGM_P label;
        PGM_P unit = nullptr;
        PGM_P deviceClass;
        uint8_t phases; // bit 0 L1, bit 1 L2, bit 2 L3, bit 3 Total
        // An if chain, not a switch: the compiler makes a jump table of a dense
        // switch, and on the ESP8266 a table is static RAM.
        if (metric == 0)
          key = PSTR("voltage"), label = PSTR("Voltage"), unit = PSTR("V"), deviceClass = PSTR("voltage"), phases = 0x06;
        else if (metric == 1)
          key = PSTR("current"), label = PSTR("Current"), unit = PSTR("A"), deviceClass = PSTR("current"), phases = 0x0E;
        else if (metric == 2)
          key = PSTR("power"), label = PSTR("Power Import"), unit = PSTR("W"), deviceClass = PSTR("power"), phases = 0x07;
        else if (metric == 3)
          key = PSTR("export"), label = PSTR("Power Export"), unit = PSTR("W"), deviceClass = PSTR("power"), phases = 0x07;
        else
          key = PSTR("powerFactor"), label = PSTR("Power Factor"), deviceClass = PSTR("power_factor"), phases = 0x07;
        for (uint8_t phase = 0; phase < 4; ++phase)
        {
          if (!(phases & (1u << phase)))
            continue;
          PGM_P suffix = phase == 0 ? PSTR("L1") : phase == 1 ? PSTR("L2")
                                               : phase == 2   ? PSTR("L3")
                                                              : PSTR("Total");
          const String field = String(FPSTR(key)) + FPSTR(suffix);
          object["name"] = String(FPSTR(label)) + " " + FPSTR(suffix);
          object["uniq_id"] = field + chip;
          if (unit != nullptr)
            object["unit_of_meas"] = String(FPSTR(unit));
          else
            object.remove("unit_of_meas");
          object["dev_cla"] = String(FPSTR(deviceClass));
          object["val_tpl"] = String(F("{{value_json.")) + field + F("}}");
          objectStr.clear();
          serializeJson(object, objectStr);
          publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);
        }
      }
    }
#endif
    break;
#endif
#ifdef WITH_DEYE_SOLARMAN
#ifdef DEYE_BLE_SUPPORT
  case DEYE_BLE: // the same payload as the Wi-Fi reader
#endif
  case DEYE_SOLARMAN:
  {
    // One entity per figure of the inverter payload (see DeyeSolarman.cpp).
    // The labels are the ESPHome Deye bridge's sensor names, so a feature
    // named like that bridge ("Deye SUN-10K") gets the same entity ids
    // (sensor.deye_sun_10k_daily_production...) and replacing the bridge only
    // takes deleting its entities first. The first entities keep the unique
    // ids they had since 9.240; only their names changed, and Home Assistant
    // keeps an entity id once it is registered.
    //
    // grid and batteryPower keep the inverter's signs: grid > 0 buys from the
    // grid, batteryPower > 0 discharges into the house. Daily counters are
    // total_increasing like the bridge's (the midnight drop reads as a reset),
    // which keeps their long-term statistics continuous across the swap.
    const uint8_t phases = deyePhases(s);
    // Failed polls are not published here (see publishDeyeState), so a value
    // would otherwise stand forever while the logger is unreachable. Five
    // missed polls, never under five minutes, and it turns unknown.
    const unsigned long expireSeconds = s.delayRead * 5ul / 1000ul;
    object["exp_aft"] = expireSeconds < 300ul ? 300ul : expireSeconds;
    for (const auto &entity : deyeEntities)
    {
      if (entity.minPhases > phases || (entity.gen && !s.deyeGenSeen))
        continue;
      object["name"] = String(s.name) + " " + entity.label;
      object["uniq_id"] = String(entity.id) + uniqueId;
      object.remove("unit_of_meas");
      object.remove("dev_cla");
      object.remove("stat_cla");
      if (entity.unit != nullptr)
        object["unit_of_meas"] = entity.unit;
      if (entity.deviceClass != nullptr)
        object["dev_cla"] = entity.deviceClass;
      if (entity.stateClass != nullptr)
        object["stat_cla"] = entity.stateClass;
      if (entity.gen)
      {
        // A GEN key may be missing from a good message too (the optional read
        // failed, or the port stopped showing): unknown, never a template error.
        const String key(entity.path + 7);
        const int bracket = key.indexOf('[');
        if (bracket < 0)
          object["val_tpl"] = String("{{ (value_json.detail | default({})).") + key + " | default('None') }}";
        else
          object["val_tpl"] = String("{{ ((value_json.detail | default({})).") + key.substring(0, bracket) +
                              " | default([]))" + key.substring(bracket) + " | default('None') }}";
      }
      else if (strncmp(entity.path, "detail.", 7) == 0)
        // A failed poll carries no "detail": "None" makes the state unknown
        // instead of a template error on every such message.
        object["val_tpl"] = String("{{ value_json.") + entity.path +
                            " if value_json.detail is defined else 'None' }}";
      else
        object["val_tpl"] = String("{{value_json.") + entity.path + "}}";
      objectStr.clear();
      serializeJson(object, objectStr);
      publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);
    }

    // Two on/off entities. gridStop: the inverter is off grid on overvoltage
    // (run state stays "normal" through it). gridRelay: the inverter's own
    // grid relay. Either is unknown when the message does not carry it.
    object.remove("unit_of_meas");
    object.remove("stat_cla");
    for (const auto &flag : deyeFlags)
    {
      if (flag.gen && !s.deyeGenSeen)
        continue;
      object["name"] = String(s.name) + " " + flag.label;
      object["uniq_id"] = String(flag.key) + uniqueId;
      object["dev_cla"] = flag.deviceClass;
      object["pl_on"] = "ON";
      object["pl_off"] = "OFF";
      object["val_tpl"] = String("{% if value_json.") + flag.key + " is defined %}{{ 'ON' if value_json." +
                          flag.key + " else 'OFF' }}{% else %}None{% endif %}";
      objectStr.clear();
      serializeJson(object, objectStr);
      publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/binary_sensor/" + (object["uniq_id"] | "") + "/config").c_str(), objectStr.c_str(), false);
    }
  }
  break;
#endif
  default:
    break;
  }
  doc.clear();
}
#ifdef WITH_ACTUATORS
void addToHomeAssistant(Actuator &sw)
{
  if (!mqttConnected())
    return;
  if (strlen(config.mqttIpDns) == 0)
  {
#ifdef DEBUG_ONOFRE
    Log.warning("%s Setup required to publish discovery messages" CR, tags::mqtt);
#endif
    return;
  }
  if (strlen(config.mqttIpDns) == 0)
  {
#ifdef DEBUG_ONOFRE
    Log.warning("%s Mqtt not configured" CR, tags::discovery);
#endif
    return;
  }

  createHaSwitch(sw);

#ifdef DEBUG_ONOFRE
  Log.notice("%s RELOAD HA SWITCH DISCOVERY OK" CR, tags::discovery);
#endif
}
#endif

void removeFromHomeAssistant(String family, String uniqueId)
{

  if (!mqttConnected())
    return;
#ifdef DEBUG_ONOFRE
  Log.notice("%s REMOVE FROM HA %s" CR, tags::discovery, uniqueId.c_str());
#endif
  publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/") + family + F("/") + uniqueId + F("/config")).c_str(), "\0", false);
}
void initHomeAssistantDiscovery()
{
  if (!mqttConnected())
    return;
#ifdef DEBUG_ONOFRE
  Log.notice("%s Init HomeAssistant Discovery" CR, tags::homeassistant);
#endif
#ifdef WITH_ACTUATORS
  for (auto &sw : config.actuatores)
  {
    publishOnMqtt(sw.readTopic(), String(sw.state).c_str(), true);
    addToHomeAssistant(sw);
  }
#endif
  for (auto &ss : config.sensors)
  {
    // Config first, then state. The comment below is right and the old order
    // contradicted it: an entity has to claim the topic before its state means
    // anything.
    addToHomeAssistant(ss);
    // Never seed a state topic with nothing. A sensor that has not read yet has
    // an empty state, and publishing it put an empty payload on the wire: every
    // value template over it fails, which leaves the entity unknown and writes
    // an error into Home Assistant's log on every reconnect. Worse, a zero-byte
    // retained publish deletes the retained state, so a Home Assistant starting
    // afterwards finds no value at all until the next reading.
    if (ss.state.length() > 0)
      publishOnMqtt(ss.readTopic(), ss.state.c_str(), true);
  }
  // Last, and state before configs would be pointless: Home Assistant only
  // listens to a state topic once an entity claims it.
  createHaIrrigation();
  publishIrrigationHomeAssistantState();
  ledStripDiscovery();
#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)
  samsungNasaMqttReset();
#endif
#if defined(ESP32) && defined(MIDEA_AC)
  mideaAcMqttReset();
#endif
#if defined(ESP32) && defined(BOILER_SUPPORT)
  boilerDiscovery();
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
  onofreMotorDiscovery();
#endif
}

namespace
{
  /**
   * Lets Home Assistant compose "<device> <entity>" itself, which is what makes the
   * entity_id predictable: binary_sensor.quadro_geral_a_regar rather than
   * binary_sensor.a_regar, a_regar_2, a_regar_3 as soon as a second controller
   * exists. A dashboard cannot be written against names that depend on the order
   * devices were discovered in.
   */
  void haEntityNaming(JsonObject &object)
  {
    object[F("has_entity_name")] = true;
  }

  void haDevice(JsonObject &object)
  {
    JsonObject device = object[F("dev")].to<JsonObject>();
    device[F("ids")] = String(F("OnOfre-")) + String(config.chipId);
    device[F("name")] = config.nodeId;
#ifdef ESP32
    device["mdl"] = "V6 - " + String(config.chipId);
#endif
#ifdef ESP8266
    device[F("mdl")] = String(F("V5 - ")) + String(config.chipId);
#endif
    device[F("mf")] = F("OnOfre Portugal");
    device[F("sw")] = String(VERSION);
  }

  String zoneClockAvailabilityTopic(const char *uniqueId)
  {
    return String("onofre/") + config.chipId + F("/irrigation/") + uniqueId + F("/clock");
  }

  void publishHaConfig(const char *domain, const String &uniqueId, JsonDocument &doc)
  {
    String objectStr;
    serializeJson(doc, objectStr);
    publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + F("/") +
                         domain + F("/") + uniqueId + F("/config"))
                      .c_str(),
                  objectStr.c_str(), false);
  }

  bool deviceHasValves()
  {
    for (auto &sw : config.actuatores)
      if (sw.isGardenValve())
        return true;
    return false;
  }
}

void createHaIrrigation()
{
  if (!mqttConnected() || !deviceHasValves())
    return;

  const String chip = String(config.chipId);

  for (auto &sw : config.actuatores)
  {
    if (!sw.isGardenValve())
      continue;
    JsonDocument doc;
    JsonObject object = doc.to<JsonObject>();
    const String uniqueId = String(sw.uniqueId) + F("_closes");
    object[F("name")] = String(sw.name) + F(" fecha a");
    object[F("uniq_id")] = uniqueId;
    object[F("stat_t")] = config.irrigationStateTopic().c_str();
    object[F("val_tpl")] = String("{{ (value_json.clocks | selectattr('zone','eq','") +
                        sw.uniqueId + F("') | map(attribute='closesAt') | first | default('') }}");
    object[F("dev_cla")] = F("timestamp");
    object[F("ic")] = F("mdi:timer-sand");
    // Two conditions, both required: the device has to be there AND the valve has
    // to be open. A closed valve has no closing time, and inventing one — or
    // keeping the last — would be a dashboard that lies.
    JsonArray availability = object[F("avty")].to<JsonArray>();
    JsonObject deviceAvailable = availability.add<JsonObject>();
    deviceAvailable[F("t")] = config.healthTopic;
    JsonObject clockAvailable = availability.add<JsonObject>();
    clockAvailable[F("t")] = zoneClockAvailabilityTopic(sw.uniqueId);
    object[F("avty_mode")] = F("all");
    haEntityNaming(object);
    haDevice(object);
    publishHaConfig("sensor", uniqueId, doc);
  }

#ifndef WITH_IRRIGATION
  // No scheduler in this image (Irrigation.cpp): the valves and their closing
  // time stay, and the entities of the scheduler a previous image described go
  // away rather than linger as buttons that do nothing.
  // Formats in flash (PSTR): static RAM is what the ESP8266 is short of.
  char topic[96];
  const char *const prefix = constantsMqtt::homeAssistantAutoDiscoveryPrefix;
  snprintf_P(topic, sizeof(topic), PSTR("%s/binary_sensor/%s_irrigation_running/config"), prefix, config.chipId);
  publishOnMqtt(topic, "", false);
  snprintf_P(topic, sizeof(topic), PSTR("%s/button/%s_irrigation_stop/config"), prefix, config.chipId);
  publishOnMqtt(topic, "", false);
  snprintf_P(topic, sizeof(topic), PSTR("%s/number/%s_irrigation_max_zones/config"), prefix, config.chipId);
  publishOnMqtt(topic, "", false);
  for (uint8_t id = 1; id <= 8; id++)
  {
    snprintf_P(topic, sizeof(topic), PSTR("%s/button/%s_irrigation_run_%u/config"), prefix, config.chipId,
               (unsigned)id);
    publishOnMqtt(topic, "", false);
  }
#else
  {
    JsonDocument doc;
    JsonObject object = doc.to<JsonObject>();
    const String uniqueId = chip + "_irrigation_running";
    object["name"] = "A regar";
    object["uniq_id"] = uniqueId;
    object["stat_t"] = config.irrigationStateTopic().c_str();
    object["val_tpl"] = "{{ 'ON' if value_json.running else 'OFF' }}";
    object["dev_cla"] = "running";
    object["avty_t"] = config.healthTopic;
    haEntityNaming(object);
    haDevice(object);
    publishHaConfig("binary_sensor", uniqueId, doc);
  }

  {
    JsonDocument doc;
    JsonObject object = doc.to<JsonObject>();
    const String uniqueId = chip + "_irrigation_stop";
    object["name"] = "Parar rega";
    object["uniq_id"] = uniqueId;
    object["cmd_t"] = config.irrigationWriteTopic().c_str();
    object["pl_prs"] = "STOP";
    object["ic"] = "mdi:water-off";
    object["avty_t"] = config.healthTopic;
    haEntityNaming(object);
    haDevice(object);
    publishHaConfig("button", uniqueId, doc);
  }

  {
    JsonDocument doc;
    JsonObject object = doc.to<JsonObject>();
    const String uniqueId = chip + "_irrigation_max_zones";
    object["name"] = "Setores em simultâneo";
    object["uniq_id"] = uniqueId;
    object["cmd_t"] = config.irrigationWriteTopic().c_str();
    object["cmd_tpl"] = "MAX:{{ value | int }}";
    object["stat_t"] = config.irrigationStateTopic().c_str();
    object["val_tpl"] = "{{ value_json.maxConcurrentZones }}";
    object["min"] = 1;
    object["max"] = kMaxConcurrentZones;
    object["step"] = 1;
    object["mode"] = "box";
    object["ic"] = "mdi:water-pump";
    object["ent_cat"] = "config";
    object["avty_t"] = config.healthTopic;
    haEntityNaming(object);
    haDevice(object);
    publishHaConfig("number", uniqueId, doc);
  }

  // A button per program, and an empty config for the slots that hold none: the
  // buttons ARE the programs, so a deleted program must take its button with it
  // rather than leave one that waters nothing.
  for (uint8_t id = 1; id <= 8; id++)
  {
    const String uniqueId = chip + "_irrigation_run_" + String(id);
    const IrrigationProgram *program = nullptr;
    for (const auto &candidate : irrigation.programs)
      if (candidate.id == id)
        program = &candidate;

    if (program == nullptr)
    {
      publishOnMqtt(String(String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) +
                           "/button/" + uniqueId + "/config")
                        .c_str(),
                    "", false);
      continue;
    }
    JsonDocument doc;
    JsonObject object = doc.to<JsonObject>();
    object["name"] = "Regar programa " + String(id);
    object["uniq_id"] = uniqueId;
    object["cmd_t"] = config.irrigationWriteTopic().c_str();
    object["pl_prs"] = "RUN:" + String(id);
    object["ic"] = "mdi:sprinkler-variant";
    object["avty_t"] = config.healthTopic;
    haEntityNaming(object);
    haDevice(object);
    publishHaConfig("button", uniqueId, doc);
  }
#endif
}

void publishIrrigationHomeAssistantState()
{
  if (!mqttConnected() || !deviceHasValves())
    return;
  JsonDocument doc;
  JsonVariant root = doc.to<JsonObject>();
  irrigation.statusJson(root);
  String payload;
  serializeJson(doc, payload);
  publishOnMqtt(config.irrigationStateTopic(), payload.c_str(), true);

  // The per-zone availability that decides whether a closing time exists at all.
  for (auto &sw : config.actuatores)
  {
    if (!sw.isGardenValve())
      continue;
    unsigned long left = 0ul;
    unsigned long total = 0ul;
    const bool hasClock = sw.valveClock(left, total);
    publishOnMqtt(zoneClockAvailabilityTopic(sw.uniqueId).c_str(),
                  hasClock ? constantsMqtt::availablePayload : constantsMqtt::unavailablePayload,
                  true);
  }
}
