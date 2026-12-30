#pragma once
#include "Features.h"
#include "LedStrip.h"
#if defined(ESP32) && defined(BOILER_SUPPORT)
#include "Boiler.h"
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
#include "OnofreMotor.h"
#endif
#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)
#include "SamsungNasaBus.h"
#endif
#if defined(ESP32) && defined(MIDEA_AC)
#include "MideaAc.h"
#endif
#include "Constants.h"
#include "Utils.hpp"
#include <ArduinoJson.h>
#include "Actuatores.h"
#include "Sensors.h"
#include <vector>
#ifdef ESP32
#include <atomic>
#endif
#ifdef DEBUG_ONOFRE
#include <ArduinoLog.h>
#endif
// Without WITH_OLED (Features.h), the build drops the PZEM status display for boards with no flash to spare.
#ifdef WITH_OLED
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#endif
#ifndef WITH_ACTUATORS
/** The actuator list of an image built without actuators: always empty, known
 *  to be empty by the compiler. It has the read side of std::vector only: nothing can be added. */
struct NoActuators
{
  Actuator *begin() const { return nullptr; }
  Actuator *end() const { return nullptr; }
  size_t size() const { return 0; }
  bool empty() const { return true; }
  void clear() {}
  // Only ever handed end(): nothing is found in an empty list.
  void erase(Actuator *) {}
};
#endif
/** Why the device last restarted, in plain text. Available in release builds too. */
String deviceResetReason();

// Stable API result codes for POST /config. Keep the numeric values in sync
// with webpanel/js/index.js so the panel can explain a rejected wiring change.
enum class ConfigUpdateResult : uint8_t
{
  OK = 0,
  INVALID_REQUEST = 1,
  INVALID_PIN = 2,
  PIN_COUNT_MISMATCH = 3,
  PIN_CONFLICT = 4,
  BUSY = 5,
  PERSISTENCE_FAILED = 6
};

/** A device-wide topic, "<user or onofre>/<chip>/<suffix>", built on demand.
 *  Pass it where a const char * is read during the call (publish, subscribe,
 *  strcmp); for a JSON value use c_str(), which ArduinoJson copies. */
struct DeviceTopic
{
  char text[128];
  DeviceTopic(PGM_P format, const char *first, const char *chipId)
  {
    snprintf_P(text, sizeof(text), format, first, chipId);
  }
  const char *c_str() const { return text; }
  operator const char *() const { return text; }
};

class ConfigOnofre
{
public:
  int templateId = {0};
  char nodeId[32] = {};
  char chipId[32] = {};
  char provisionId[32] = {};
  // MQTT
  char mqttIpDns[40];
  int mqttPort = 1883;
  char mqttUsername[32];
  char mqttPassword[64];
  char healthTopic[64];
  // KNX
  uint8_t knxIdRegister = 0;
  // CLOUDIO
  char cloudIOUsername[40];
  char cloudIOPassword[64];
  bool cloudIOReady{false};
  // The device-wide topics are built when used, from cloudIOUsername and
  // chipId, as the feature topics are: six 128-byte copies kept for the whole
  // uptime were RAM an ESP8266 could not spare. The cloud MQTT session only
  // starts after the cloud configuration is applied, so every cloud use sees
  // the topic the copies used to hold.
  DeviceTopic cloudIOhealthTopic() const;
  DeviceTopic cloudIOwriteTopic() const;
  // Irrigation is a device-wide thing, not a feature: the cycle spans several
  // valves and the schedule belongs to none of them. So it gets its own pair.
  DeviceTopic cloudIOIrrigationStatusTopic() const;
  DeviceTopic cloudIOIrrigationWriteTopic() const;
  // The same pair on the local broker, which is where Home Assistant listens.
  DeviceTopic irrigationStateTopic() const;
  DeviceTopic irrigationWriteTopic() const;
  // WIFI
  char wifiSSID[32];
  char wifiSecret[64];
  bool dhcp = 1;
  char wifiIp[24];
  char wifiMask[24];
  char wifiGw[24];
  // XIAO ESP32-C6 RF switch: 0 leaves GPIO3/14 alone (every other board), 1 the
  // on-board antenna, 2 the external one. Applied at boot, before Wi-Fi starts.
  uint8_t wifiAntenna = 0;
  // ACCESS POINT AND PANNEL ADMIN
  char accessPointPassword[64];
  char apiUser[32];
  char apiPassword[64];
#ifdef WITH_ACTUATORS
  std::vector<Actuator> actuatores;
#else
  // An image without actuators (Features.h): the list is empty at compile time,
  // so every loop over it, and every Actuator method only those loops call,
  // drops out of the image. Nothing can add to it: a stored actuator is kept
  // in the file as it was (StoredFeatures.h) and never loaded.
  NoActuators actuatores;
#endif
  std::vector<Sensor> sensors;
#ifdef WITH_OLED
  Adafruit_SSD1306 *display = NULL;
#endif

  // CONTROL VARIABLES
  int featureIds = 0;
  void json(JsonVariant &root, bool allFields);
  /** The non-secret backup, kept features included as stored. False when the
   *  stored file could not be read for them: the copy would be incomplete. */
  bool backup(JsonVariant &root);
  ConfigUpdateResult update(JsonObject &root, JsonVariant &responseRoot);
  ConfigUpdateResult stageRestore(JsonObject &root);
  /** Writes the configuration. A stored feature this build cannot run (see
   *  StoredFeatures.h) is not in memory: it is copied from the file being
   *  replaced exactly as it was stored, unless its id is in `forget`, which is
   *  how a person removes one. */
  bool persist(const std::vector<String> *forget = nullptr);
  /** A template replaces every feature, including the ones this build cannot
   *  run: the next save no longer carries them over. */
  void dropKeptFeatures() { keptFeatures = false; }
  ConfigOnofre &init();
  ConfigOnofre &load();
  bool tryBeginFeatureAccess(const char *owner = "web");
  /** Acquire the feature lease, retrying for up to timeoutMs.
   *
   *  A single attempt is the wrong contract for a request a person is waiting
   *  on: the periodic feature loops hold the lease for a millisecond or two at
   *  a time, so a one-shot caller loses often, and the yield window that a
   *  failed attempt opens is wasted because a browser never retries a 409.
   *  Waiting turns that collision into a brief pause instead of a failure.
   *
   *  ESP32 only waits. On ESP8266 networking and feature work share one
   *  cooperative context, so waiting could never see the holder finish; there
   *  this behaves exactly like tryBeginFeatureAccess(). */
  bool waitBeginFeatureAccess(const char *owner, uint32_t timeoutMs);
  void endFeatureAccess();
#ifdef DEBUG_ONOFRE
  /** Who owns the feature lease right now, and since when. Read by the refusal
   *  paths so a "busy" answer says what it lost to instead of nothing at all. */
  const char *featureAccessOwnerName() const;
  uint32_t featureAccessHeldMs() const;
#endif
  ConfigOnofre &reloadFeatures();
  void i2cDiscovery();
  void requestI2cDiscovery();
  void serviceDeferredI2cDiscovery();
#ifdef ESP32
  void pzemDiscovery();
#endif
  bool isSensorExists(int hwAddress);
  void generateId(String &id, const String &name, int familyCode, int io, size_t maxSize);
  bool loadTemplate(int templateId);
  void loopActuators();
  void loopSensors();

  // CLOUDIO
  void requestCloudIOSync();
  bool isCloudIOSyncRequested();
  void startCloudIOWatchdog();
  void stopCloudIOWatchdog();

  void requestWifiScan();
  bool isWifiScanRequested();

  /** Restarts on the next pass of the main loop. The reason travels to the next
   *  boot and on to the cloud (RestartReport); the first one asked for wins. */
  void requestRestart(const char *reason = nullptr);
  const char *restartReason() const { return restartReasonText; }
  bool isRestartRequested();

  void requestAutoUpdate();
  bool isAutoUpdateRequested();
  bool takeAutoUpdateRequest();
  void requestSaveConfiguration();
  bool takeSaveConfigurationRequest();

  void requestLoadDefaults();
  bool isLoadDefaultsRequested();

  bool requestTemplateChange(int templateId);
  int peekTemplateChangeRequest() const;
  void clearTemplateChangeRequest(int templateId);

  // The RF switch pins belong to the antenna while it is managed.
  bool antennaReservesPin(unsigned int pin) const
  {
#ifdef ESP32C6
    return wifiAntenna != 0 && (pin == XiaoC6Antenna::RF_SWITCH_ENABLE ||
                                pin == XiaoC6Antenna::ANTENNA_SELECT);
#else
    (void)pin;
    return false;
#endif
  }
  void applyAntenna() const;
  bool validOutputPin(unsigned int pin) const
  {
    if (antennaReservesPin(pin))
      return false;
    for (auto p : DefaultPins::outputInputPins)
    {
      if (p == pin)
        return true;
    }
    return false;
  }
  bool validInputPin(unsigned int pin) const
  {
    if (validOutputPin(pin))
      return true;
#if defined(ESP32) && !defined(ESP32C6) && !defined(ESP32C3) && !defined(CONFIG_IDF_TARGET_ESP32S3)
    for (auto p : DefaultPins::intputOnlyPins)
    {
      if (p == pin)
        return true;
    }
#endif
    return false;
  }
  // Sensor wiring is not uniformly input-only. Data buses and UART TX pins
  // must be safe to drive, while a few receive/echo pins may use an ESP32
  // input-only GPIO. Keep this separate from PinRole: sensor claims must never
  // enter the actuator output-release path.
  bool validSensorPin(SensorDriver driver, size_t slot, unsigned int pin) const
  {
    if (!Sensor::isSupportedOnCurrentTarget(driver))
      return false;
    switch (driver)
    {
    case SensorDriver::PIR:
      return slot == 0 && validInputPin(pin);
    case SensorDriver::HCSR04:
      return slot < 2 && (slot == 0 ? validOutputPin(pin) : validInputPin(pin));
    case SensorDriver::LD2410:
    case SensorDriver::LD2420:
    case SensorDriver::LD2412:
    case SensorDriver::TOFSENSE:
    case SensorDriver::SEN0676:
    case SensorDriver::PZEM_004T_V03:
    case SensorDriver::PZEM_004T_V01:
      return slot < 2 && (slot == 0 ? validInputPin(pin) : validOutputPin(pin));
    case SensorDriver::HAN:
#ifdef ESP32
      // ESP32's canonical fixed array is RX, TX.
      return slot < 2 && (slot == 0 ? validInputPin(pin) : validOutputPin(pin));
#else
      // The legacy ESP8266 implementation constructs SoftwareSerial from
      // inputs[1], inputs[0], so its effective order remains TX, RX.
      return slot < 2 && (slot == 0 ? validOutputPin(pin) : validInputPin(pin));
#endif
    case SensorDriver::DHT_11:
    case SensorDriver::DHT_21:
    case SensorDriver::DHT_22:
    case SensorDriver::RAIN:
    case SensorDriver::DOOR:
    case SensorDriver::WINDOW:
    case SensorDriver::DS18B20:
      return slot == 0 && validOutputPin(pin);
    case SensorDriver::LTR303X:
    case SensorDriver::SHT4X:
    case SensorDriver::TMF882X:
    case SensorDriver::LDC1612:
      // I2C: Smart Bus pins (DefaultPins::SDA/SCL) may not be in outputInputPins (e.g. classic ESP32 GPIO32/33).
      return slot < 2 && (validOutputPin(pin) || pin == static_cast<unsigned int>(DefaultPins::SDA) || pin == static_cast<unsigned int>(DefaultPins::SCL));
#ifdef ESP32
    case SensorDriver::DEYE_SOLARMAN:
      return false; // pinless: there is no slot to validate
#endif
#ifdef DEYE_BLE_SUPPORT
    case SensorDriver::DEYE_BLE:
      return false; // pinless: there is no slot to validate
#endif
    case SensorDriver::INVALID_SENSOR:
    default:
      return false;
    }
  }
  // Compatibility for older call sites: a generic valid pin must be safe to
  // drive. Input-only GPIOs require the explicit validInputPin() check.
  bool validPin(unsigned int pin) const
  {
    return validOutputPin(pin);
  }
  // True when a feature already drives this pin. Without this a second feature
  // could be created on top of the first, leaving two drivers on one GPIO.
  bool pinInUse(unsigned int pin)
  {
    for (auto &a : actuatores)
    {
      for (auto p : a.inputs)
        if (p == pin)
          return true;
      for (auto p : a.outputs)
        if (p == pin)
          return true;
    }
    for (const auto &s : sensors)
    {
      std::vector<unsigned int> claimedInputs;
      if (!Sensor::fixedRuntimeInputs(s.driver, claimedInputs))
        claimedInputs = s.inputs;
      for (auto p : claimedInputs)
        if (p == pin)
          return true;
    }
    if (ledStripUsesPin(pin))
      return true;
#if defined(ESP32) && defined(BOILER_SUPPORT)
    if (boilerUsesPin(pin))
      return true;
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
    if (onofreMotorUsesPin(pin))
      return true;
#endif
#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)
    if (samsungNasaUsesPin(pin))
      return true;
#endif
#if defined(ESP32) && defined(MIDEA_AC)
    if (mideaAcUsesPin(pin))
      return true;
#endif
    return false;
  }
  void requestReloadWifi();
  bool isReloadWifiRequested();
  ConfigUpdateResult controlFeature(StateOrigin origin, JsonObject &action, JsonVariant &result);
  ConfigUpdateResult controlFeature(StateOrigin origin, String topic, String payload);
  ConfigUpdateResult controlFeature(StateOrigin origin, String uniqueId, int state);
  /** "<uniqueId>:<0|1>" from the cloud: read a gate's sensor the other way round. */
  ConfigUpdateResult setGarageSensorInverted(const char *argument);
#ifdef WITH_TANK_LEVEL
  /** "<uniqueId>:<TANK|DISTANCE>:<emptyCm>:<fullCm>" from the cloud: a level
   *  meter's mode and tank distances (0 = not set). */
  ConfigUpdateResult setLevelConfig(const char *argument);
#endif
  void reportControlPersistenceFailure(StateOrigin origin, const char *featureId);

private:
  bool tryBeginFeatureLoopAccess(const char *owner = "loop");
  /** Notes who won the lease. A no-op in release builds, and called outside any
   *  target conditional so the acquire paths stay free of nested #ifdefs. */
  void recordFeatureAccessOwner(const char *owner);
  // Why the pending restart was asked for; the first request wins. Written from
  // any task, read once by the main loop just before it restarts.
  char restartReasonText[48]{};
  // The stored file holds features this build cannot run (load() left them
  // out). Saves copy them over and GET /config lists them; when false, neither
  // reads the file. Next to the text above it fits in padding: the ESP8266 has
  // no static RAM to spare.
  bool keptFeatures = false;
  bool tryBeginConfigUpdate();
  void endConfigUpdate();
#ifdef ESP32
  // These requests cross AsyncTCP/MQTT and main-loop task boundaries on ESP32.
  // They intentionally coalesce: each flag represents pending work, not a queue.
  std::atomic<bool> reboot{false};
  std::atomic<bool> loadDefaults{false};
  std::atomic<bool> autoUpdate{false};
  std::atomic<bool> wifiReload{false};
  std::atomic<bool> cloudIOSync{false};
  std::atomic<bool> wifiScan{false};
  std::atomic<bool> i2cDiscoveryRequested{false};
  /** A water totaliser asked for its running count to be written. Coalesces: the
   *  value lives in the sensor, so a second request before the first is served
   *  saves the same number once. */
  std::atomic<bool> saveConfiguration{false};
  // One non-reentrant lease serializes every top-level reader or writer of the
  // live feature vectors. Callers must fail fast instead of waiting while an
  // AsyncTCP/MQTT callback or another task owns it.
  std::atomic<bool> featureAccessInProgress{false};
  // A failed foreground acquisition asks periodic feature loops to step aside
  // for a bounded handoff window. The deadline cannot latch the loops off when
  // a caller reports BUSY but does not retry.
  std::atomic<uint32_t> featureAccessYieldUntilMs{0};
  std::atomic<int> requestedTemplateId{Template::NO_TEMPLATE};
#else
  // ESP8266 callbacks run cooperatively; plain flags avoid unsupported atomic
  // helpers and no path below waits for a feature loop to finish.
  bool reboot = false;
  bool loadDefaults = false;
  bool autoUpdate = false;
  bool wifiReload = false;
  bool cloudIOSync = false;
  bool wifiScan = false;
  bool i2cDiscoveryRequested = false;
  /** A water totaliser asked for its running count to be written. Coalesces: the
   *  value lives in the sensor, so a second request before the first is served
   *  saves the same number once. */
  bool saveConfiguration = false;
  // ESP8266 runs cooperatively. Never wait or yield for this lease: nested or
  // competing access is rejected and retried by the top-level caller.
  bool featureAccessInProgress = false;
  uint32_t featureAccessYieldUntilMs = 0;
  int requestedTemplateId = Template::NO_TEMPLATE;
#endif
#ifdef DEBUG_ONOFRE
  // Diagnostics only, and deliberately outside the atomic/plain split above:
  // these two are never read to make a decision, only to name in a log the
  // owner that a refused request lost to. A torn read would misname a line of
  // text; it cannot affect the lease itself.
  const char *featureAccessOwner = nullptr;
  uint32_t featureAccessSinceMs = 0;
#endif
};

// Firmware flavor (ConfigOnofre.cpp): the OTA variant id, its human label
// (ONOFRE_FLAVOR_LABEL) and the chip family. /config, /api/info and the
// captive portal report them.
const char *firmwareFlavor();
const char *firmwareFlavorLabel();
const char *chipFamilyName();
/** Which flavor screens this device shows (panel v2, "flavorUi" in /config and
    /api/info): bit per flavor, read under the feature lease. */
enum FlavorUiBit : uint8_t
{
  kFlavorUiLed = 1,
  kFlavorUiBoiler = 2,
  kFlavorUiThermostat = 4,
  kFlavorUiIrrigation = 8,
  kFlavorUiDeye = 16,
  kFlavorUiMotor = 32, // Onofre Motor build only (ONOFRE_MOTOR)
  kFlavorUiAc = 64, // Samsung bus with commands on (SAMSUNG_NASA_BUS)
};
uint8_t flavorUiMask();
/** The mask as names, in tab order: led, boiler, thermostat, irrigation, deye, motor. */
void flavorUiJson(JsonArray out, uint8_t mask);
/** True when this build offers the GPIO; inputOnly tells an input-only pin. */
bool offeredPin(unsigned gpio, bool *inputOnly);
