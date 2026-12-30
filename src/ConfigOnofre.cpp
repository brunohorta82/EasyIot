#include "Features.h"
#include "SamsungNasaBus.h"
#include "MideaAc.h"
#include "ConfigOnofre.h"
#include "ChipIdentity.h"
#ifdef UNIT_C6L
#include "UnitC6LDisplay.h"
#endif
#include "CoreWiFi.h"
#include "Mqtt.h"
#ifdef WITH_KNX
#include <esp-knx-ip.h>
#endif
#include "WebServer.h"
#include "Templates.h"
#include "LittleFS.h"
#include "Wire.h"
#ifdef WITH_OLED
#include "Images.hpp"
#endif
#ifdef WITH_PZEM
#include <PZEM004Tv30.h>
#endif
#include "HomeAssistantMqttDiscovery.h"
#include "CloudIO.h"
#include "DeviceClock.h"
#include "Irrigation.h"
#include "Persistence.h"
#include "DeviceLog.h"
#include "StoredFeatures.h"
#include "FeatureOutputs.h"
#ifdef WITH_DEYE_SOLARMAN
#include "DeyeSolarman.h"
#endif
#ifdef DEYE_BLE_SUPPORT
#include "DeyeBle.h"
#endif
#include "PanelAuth.h"
#include <algorithm>

/**
 * A presence sensor's own automation: which outputs of this device it switches,
 * and how long after the room empties it switches them off again.
 *
 * Both fields are optional everywhere. A configuration written before they
 * existed loads with no outputs, which is the old behaviour.
 */
static void readMotionOutputs(JsonVariantConst value, Sensor &sensor)
{
  memset(sensor.motionOutputs, 0, sizeof(sensor.motionOutputs));
  if (!value.is<JsonArrayConst>())
    return;
  uint8_t count = 0;
  for (JsonVariantConst item : value.as<JsonArrayConst>())
  {
    const char *id = item | "";
    if (id[0] == '\0' || strlen(id) >= sizeof(sensor.motionOutputs[0]))
      continue;
    bool repeated = false;
    for (uint8_t i = 0; i < count; i++)
      repeated = repeated || strcmp(sensor.motionOutputs[i], id) == 0;
    if (repeated || count >= motion::MAX_OUTPUTS)
      continue;
    strlcpy(sensor.motionOutputs[count++], id, sizeof(sensor.motionOutputs[0]));
  }
}

static unsigned long readMotionOffDelay(JsonVariantConst value, unsigned long fallback)
{
  if (!value.is<unsigned long>())
    return fallback;
  const unsigned long seconds = value.as<unsigned long>();
  return seconds > motion::MAX_OFF_DELAY_SECONDS ? motion::MAX_OFF_DELAY_SECONDS : seconds;
}

static void writeMotionOutputs(const Sensor &sensor, JsonObject out)
{
  if (!sensor.isPresenceDriver())
    return;
  out[F("motionOffDelay")] = sensor.motionOffDelay;
  JsonArray ids = out[F("motionOutputs")].to<JsonArray>();
  for (const auto &id : sensor.motionOutputs)
  {
    // As a pointer, so ArduinoJson copies the text: the array form is linked,
    // and the callers hand in copies of the sensor that die before the
    // document is serialised.
    if (id[0] != '\0')
      ids.add(static_cast<const char *>(id));
  }
}

#ifdef ESP32
/**
 * The LD2410 / LD2412's own tuning (include/Ld24Config.h). Every field is
 * optional and "leave the radar alone" when absent, so a configuration written
 * before they existed changes nothing. A present field replaces the stored one;
 * a maximum gate of 0 or a duration below 0 sets it back to "leave alone".
 * Returns true when something changed.
 */
static bool readRadarSettings(JsonVariantConst value, Sensor &sensor)
{
  if (!sensor.isTunableRadar() || !value.is<JsonObjectConst>())
    return false;
  const ld24::Model model = sensor.radarModel();
  ld24::Settings next = sensor.radarSettings;
  JsonVariantConst gate = value["radarMaxGate"];
  if (gate.is<int>())
    next.maxGate = static_cast<int16_t>(constrain(gate.as<int>(), -1, 255));
  JsonVariantConst idle = value["radarIdle"];
  if (idle.is<long>())
    next.idleSeconds = static_cast<int32_t>(constrain(idle.as<long>(), -1L, 65535L));
  JsonVariantConst preset = value["radarPreset"];
  if (preset.is<const char *>())
    next.preset = ld24::presetFromText(preset.as<const char *>());
  JsonVariantConst advanced = value["radarAdvanced"];
  if (advanced.is<bool>())
    next.advanced = advanced.as<bool>();
  const char *keys[2] = {"radarMove", "radarStill"};
  uint8_t *targets[2] = {next.move, next.still};
  for (uint8_t k = 0; k < 2; k++)
  {
    JsonVariantConst list = value[keys[k]];
    if (!list.is<JsonArrayConst>())
      continue;
    uint8_t gateIndex = 0;
    for (JsonVariantConst item : list.as<JsonArrayConst>())
    {
      if (gateIndex >= ld24::gateCount(model))
        break;
      targets[k][gateIndex++] = static_cast<uint8_t>(constrain(item.as<int>(), 0, 100));
    }
  }
  ld24::sanitize(model, next);
  if (ld24::sameSettings(next, sensor.radarSettings))
    return false;
  sensor.radarSettings = next;
  return true;
}

/** Only the fields the user set: an untouched radar stores nothing. */
static void writeRadarSettings(const Sensor &sensor, JsonObject out)
{
  if (!sensor.isTunableRadar())
    return;
  const ld24::Settings &settings = sensor.radarSettings;
  if (settings.maxGate > 0)
    out["radarMaxGate"] = settings.maxGate;
  if (settings.idleSeconds >= 0)
    out["radarIdle"] = settings.idleSeconds;
  if (settings.preset != ld24::Preset::NONE)
    out["radarPreset"] = ld24::presetText(settings.preset);
  if (settings.advanced)
  {
    out["radarAdvanced"] = true;
    JsonArray move = out["radarMove"].to<JsonArray>();
    JsonArray still = out["radarStill"].to<JsonArray>();
    for (uint8_t i = 0; i < ld24::gateCount(sensor.radarModel()); i++)
    {
      move.add(settings.move[i]);
      still.add(settings.still[i]);
    }
  }
}

/** What the radar said it has, for the panel; read-only. */
static void writeRadarReported(const Sensor &sensor, JsonObject out)
{
  if (!sensor.isTunableRadar())
    return;
  const ld24::Model model = sensor.radarModel();
  const ld24::Reported &reported = sensor.radarReported;
  JsonObject radar = out["radarReported"].to<JsonObject>();
  radar["read"] = reported.read;
  radar["gates"] = ld24::gateCount(model);
  radar["gateCm"] = ld24::gateCentimetres(model, reported.resolution);
  radar["minMaxGate"] = ld24::minMaxGate(model);
  radar["maxMaxGate"] = ld24::maxMaxGate(model);
  if (!reported.read)
    return;
  radar["maxMovingGate"] = reported.maxMovingGate;
  radar["maxStillGate"] = reported.maxStillGate;
  radar["idle"] = reported.idleSeconds;
  JsonArray move = radar["move"].to<JsonArray>();
  JsonArray still = radar["still"].to<JsonArray>();
  for (uint8_t i = 0; i < ld24::gateCount(model); i++)
  {
    move.add(reported.move[i]);
    still.add(reported.still[i]);
  }
}
#endif

static constexpr const char *kFirmwareBuildDate = __DATE__ " " __TIME__;
static constexpr uint32_t kFeatureAccessYieldMs = 100;
// A hardware-random boot identity lets the WebUI distinguish a restarted
// device from the pre-update process. It is deliberately RAM-only and changes
// again on every boot; firmware/build metadata still decides OTA success.
static const uint32_t kBootId = static_cast<uint32_t>(random(1L, 0x7FFFFFFFL));

static const char *currentMcuName()
{
#ifdef ESP32
#ifdef ESP32C6
  return "ESP32-C6";
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
  return "ESP32-C3";
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
  return "ESP32-S3";
#else
  return "ESP32";
#endif
#else
#ifdef HAN_MODE
  return "ESP8266-HAN";
#else
  return "ESP8266";
#endif
#endif
}

// The image this build updates from, as the update server names it. Reported
// as "mcu" so the panel and the cloud look for updates in the same folder the
// device itself updates from. currentMcuName() stays the chip family: backups
// are checked against it, and a backup has to restore across the builds of
// one chip.
static const char *otaVariantName()
{
#ifdef ONOFRE_OTA_VARIANT
  return ONOFRE_OTA_VARIANT;
#else
  return currentMcuName();
#endif
}

// The firmware flavor, shown by the captive portal and the panel so a person
// can tell which image a board runs before choosing a file to update it with.
// The id is the OTA variant (what the update server and the file upload
// check); the label is human text set per build env (ONOFRE_FLAVOR_LABEL in
// platformio.ini), the id itself when an env sets none.
const char *firmwareFlavor()
{
  return otaVariantName();
}

const char *firmwareFlavorLabel()
{
#ifdef ONOFRE_FLAVOR_LABEL
  return ONOFRE_FLAVOR_LABEL;
#else
  return otaVariantName();
#endif
}

// The chip family alone (an ESP8266 HAN meter is still an ESP8266).
const char *chipFamilyName()
{
#ifdef ESP32
  return currentMcuName();
#else
  return "ESP8266";
#endif
}

static bool featureAccessYieldActive(uint32_t deadline)
{
  return deadline != 0 &&
         static_cast<int32_t>(deadline - millis()) > 0;
}

#ifdef WITH_KNX
void actuatoresCallback(message_t const &msg, void *arg);
#endif

// Kept out of any debug guard: the web panel shows this in release builds, where it
// is the first thing worth knowing when a device has been misbehaving.
String deviceResetReason()
{
#ifdef ESP8266
  return ESP.getResetReason();
#else
  switch (esp_reset_reason())
  {
  case ESP_RST_POWERON:   return "Power-on";
  case ESP_RST_EXT:       return "External reset";
  case ESP_RST_SW:        return "Software reset";
  case ESP_RST_PANIC:     return "Exception/Panic";
  case ESP_RST_INT_WDT:   return "Interrupt watchdog";
  case ESP_RST_TASK_WDT:  return "Task watchdog";
  case ESP_RST_WDT:       return "Other watchdog";
  case ESP_RST_DEEPSLEEP: return "Deep sleep wake";
  case ESP_RST_BROWNOUT:  return "Brownout";
  case ESP_RST_SDIO:      return "SDIO reset";
  default:                return "Unknown";
  }
#endif
}

void ConfigOnofre::generateId(String &id, const String &name, int familyCode, int io, size_t maxSize)
{
  id.reserve(maxSize);
  id.concat(chipId);
  id.concat(name);
  id.concat(familyCode);
  id.concat(io);
  id.toLowerCase();
  normalize(id);
}
ConfigOnofre &ConfigOnofre::init()
{
#ifdef ESP8266
  strlcpy(chipId, String(ESP.getChipId()).c_str(), sizeof(chipId));
#endif
#ifdef ESP32
  // init() runs when there is no readable configuration; a file that exists
  // but failed to parse still means the board has been used.
  strlcpy(chipId, String(chipidentity::resolve(LittleFS.exists(configFilenames::config))).c_str(),
          sizeof(chipId));
  // The Bluetooth name the apps look for (prefix "ONOFRE"). load() sets it
  // only after reading a stored file, so a board on its very first boot (or
  // after a reset to defaults) advertised an empty name and no app found it.
  snprintf(provisionId, sizeof(provisionId), "ONOFRE%s", chipId);
#endif
  strlcpy(nodeId, chipId, sizeof(nodeId));
  mqttPort = constantsMqtt::defaultPort;
  dhcp = true;
  wifiAntenna = 0;
  strlcpy(accessPointPassword, constantsConfig::apSecret, sizeof(accessPointPassword));
  strlcpy(apiUser, constantsConfig::apiUser, sizeof(apiUser));
  strlcpy(apiPassword, constantsConfig::apiPassword, sizeof(apiPassword));
#ifdef WIFI_SSID
  strlcpy(wifiSSID, WIFI_SSID, sizeof(wifiSSID));
#endif
#ifdef WIFI_SECRET
  strlcpy(wifiSecret, WIFI_SECRET, sizeof(wifiSecret));
#endif
#ifdef DEBUG_ONOFRE
  Log.notice("%s Default config loaded." CR, tags::config);
#endif
#ifdef TEST_TEMPLATE
  templateSelect(Template::DUAL_LIGHT);
#endif
#ifdef HAN_MODE
  // loadTemplate(), not templateSelect(): the latter builds the meter feature but
  // leaves templateId at NO_TEMPLATE, and the HAN portal form has no template
  // field to answer the "first setup needs a template" check with. Every save from
  // that form came back 400 with an empty page (since 9.234).
  loadTemplate(Template::HAN_MODULE);
#endif
#ifdef TOFSENSE_MODE
  // A bench board for bringing the rangefinder up: it comes back configured
  // after every flash, so the driver can be read over USB without a network
  // and without anyone picking a template in the panel first.
  templateSelect(Template::TOF_DISTANCE);
#endif
#ifdef SEN0676_MODE
  // Bench board for the radar level meter: it comes back with the sensor
  // configured after every flash, on the pins the bench env names, so the
  // driver can be read over USB with no network and nobody using the panel.
  prepareSen0676(I18N::TOF_SENSOR_NAME, SEN0676_BENCH_RX, SEN0676_BENCH_TX);
#endif
#ifdef WATER_METER_MODE
  // A board sold as a water meter comes up as one: the sensor on its Grove
  // port, no relays. Its Wi-Fi is set up from the app, so nobody is in the
  // panel to pick a template first.
  templateSelect(Template::WATER_METER);
#endif
#ifdef IRRIGATION_MODE
  // A dedicated irrigation board should come up as one, the same way HAN_MODE
  // works: five zones and the rain sensor, without anyone picking a template.
  templateSelect(Template::GARDEN);
#endif
#ifdef LED_STRIP_MODE
  // A strip controller (the SP803E) comes up as one: its strip on the board's
  // pin and the template set, so first setup asks only for Wi-Fi and a name.
  // The panel's wizard then offers the strip type, LED count and colour order.
  loadTemplate(Template::LED_STRIP_BOARD);
#endif
  if (!persist())
    deviceLog("configuracao inicial nao guardada");
  return *this;
}
bool ConfigOnofre::isSensorExists(int hwAddress)
{
  for (auto f : sensors)
  {
    if (f.hwAddress == hwAddress)
      return true;
  }
  return false;
}
#if defined(ESP32) && defined(WITH_PZEM)
void ConfigOnofre::pzemDiscovery()
{

  bool found = false;
  bool needsSave = false;
  for (int i = 0; i < 3; i++)
  {
    PZEM004Tv30 pzem(Serial1, DefaultPins::PZEM_TX, DefaultPins::PZEM_RX, Discovery::MODBUS_PZEM_ADDRESS_START + i);
    delay(200);
    float voltageOne = pzem.voltage();
    if (!isnan(voltageOne))
    {
#ifdef DEBUG_ONOFRE
      Log.info("%sPzem found with address: 0x%x " CR, tags::discovery, pzem.getAddress());
#endif
      found = voltageOne > 0;
      if (found && !isSensorExists(pzem.getAddress()))
      {
        preparePzem(String(I18N::ENERGY) + String(pzem.getAddress()), DefaultPins::PZEM_TX, DefaultPins::PZEM_RX, pzem.getAddress(), SensorDriver::PZEM_004T_V03);
        needsSave = true;
      }
    }
  }

  if (!found)
  {
    PZEM004Tv30 pzem(Serial1, DefaultPins::PZEM_TX, DefaultPins::PZEM_RX);

    delay(200);
    float voltageOne = pzem.voltage();
    if (!isnan(voltageOne))
    {
      found = voltageOne > 0;
      if (found && !isSensorExists(pzem.getAddress()))
      {
        preparePzem(String(I18N::ENERGY) + String(pzem.getAddress()), DefaultPins::PZEM_TX, DefaultPins::PZEM_RX, pzem.getAddress(), SensorDriver::PZEM_004T_V03);
        needsSave = true;
      }
    }
  }

  if (needsSave)
  {
    if (!persist())
      deviceLog("descoberta PZEM nao guardada");
  }
}
#endif
// The ESP32 core's per-transaction I2C timeout is long; probing 126 addresses on a
// held bus with it kept a cold boot in discovery for about two minutes.
static constexpr uint16_t I2C_DISCOVERY_PROBE_TIMEOUT_MS = 20;
static constexpr uint8_t I2C_DISCOVERY_MAX_BUS_ERRORS = 3;

// Free an I2C bus that a device holds after a cold power-up.
//
// A sensor powered up together with the board can come up mid-transfer and keep
// SDA low until it is clocked out. Up to nine SCL pulses let it finish the byte it
// thinks it is sending, then a STOP returns the bus to idle. Harmless on a free
// bus: it only toggles the lines before Wire takes them.
static void i2cRecoverBus(uint8_t sda, uint8_t scl)
{
  pinMode(sda, INPUT_PULLUP);
  pinMode(scl, INPUT_PULLUP);
  delayMicroseconds(10);
  if (digitalRead(sda) == HIGH && digitalRead(scl) == HIGH)
    return;
  pinMode(scl, OUTPUT_OPEN_DRAIN);
  for (uint8_t pulse = 0; pulse < 9 && digitalRead(sda) == LOW; pulse++)
  {
    digitalWrite(scl, LOW);
    delayMicroseconds(5);
    digitalWrite(scl, HIGH);
    delayMicroseconds(5);
  }
  // STOP: SDA rises while SCL is high.
  pinMode(sda, OUTPUT_OPEN_DRAIN);
  digitalWrite(sda, LOW);
  delayMicroseconds(5);
  digitalWrite(scl, HIGH);
  delayMicroseconds(5);
  digitalWrite(sda, HIGH);
  delayMicroseconds(5);
  pinMode(sda, INPUT_PULLUP);
  pinMode(scl, INPUT_PULLUP);
  deviceLogP(PSTR("i2c barramento recuperado (sda=%d scl=%d)"), digitalRead(sda), digitalRead(scl));
}

void ConfigOnofre::i2cDiscovery()
{
#if defined(ESP32) && defined(ONOFRE_MOTOR)
  // The motor took the I2C pins for its driver: no bus to scan.
  if (onofreMotorUsesPin(DefaultPins::SDA) || onofreMotorUsesPin(DefaultPins::SCL))
    return;
#endif
#ifdef DEBUG_ONOFRE
  Log.notice("%s Smart Bus Started." CR, tags::config);
#endif
  i2cRecoverBus(DefaultPins::SDA, DefaultPins::SCL);
  Wire.begin(DefaultPins::SDA, DefaultPins::SCL);
#ifdef ESP32
  // A probe that gets no answer must not hold the boot: the core's default is
  // long enough that a stuck bus made this scan take about two minutes, with
  // the Wi-Fi only starting afterwards.
  const uint16_t previousTimeout = Wire.getTimeOut();
  Wire.setTimeOut(I2C_DISCOVERY_PROBE_TIMEOUT_MS);
#endif

  bool needsSave = false;
  byte error, address;
  uint8_t busErrors = 0;
  for (address = 1; address < 127; address++)
  {
    Wire.beginTransmission(address);
    error = Wire.endTransmission();
    // 4 is a bus error (line busy on the ESP8266), 5 a timeout on the ESP32. A NACK
    // (2) is the normal "nobody at this address". Several bus errors in a row mean
    // the bus is still held: stop rather than wait on every address.
    if (error == 4 || error == 5)
    {
      if (++busErrors >= I2C_DISCOVERY_MAX_BUS_ERRORS)
      {
        deviceLogP(PSTR("i2c barramento preso: descoberta interrompida em 0x%x"), address);
        break;
      }
      continue;
    }
    busErrors = 0;
    if (error == 0)
    {
#ifdef DEBUG_ONOFRE
      Log.notice("%s Device Found. 0x%x" CR, tags::config, address);
#endif
      // Each branch only where its module is in the image (Features.h).
      if (false)
      {
      }
#ifdef WITH_SHT4X
      else if (address == Discovery::I2C_SHT4X_ADDRESS)
      {
        if (!isSensorExists(address))
        {
          prepareSHT4X(address);
          needsSave = true;
        }
      }
#endif
#ifdef WITH_OLED
      else if (address == Discovery::I2C_SSD1306_ADDRESS)
      {
        // Discovery can be requested again by more than one PZEM sensor. Keep
        // the one live display instance rather than leaking a new allocation
        // on every scan.
        if (display == nullptr)
        {
          Adafruit_SSD1306 *candidate = new Adafruit_SSD1306(128, 64, &Wire, -1);
          if (candidate != nullptr &&
              candidate->begin(SSD1306_SWITCHCAPVCC,
                               Discovery::I2C_SSD1306_ADDRESS))
          {
            display = candidate;
            display->clearDisplay();
            display->drawBitmap(
                (display->width() - LOGO_WIDTH) / 2,
                0,
                logo_bmp, LOGO_WIDTH, LOGO_HEIGHT, 1);
            display->setTextSize(2);
            display->setTextColor(SSD1306_WHITE);
            display->setCursor(30, LOGO_HEIGHT);
            display->println(F("ONOFRE"));
            display->display();
          }
          else
          {
            delete candidate;
          }
        }
      }
#endif
#ifdef WITH_SENSORS_I2C
      else if (address == Discovery::I2C_LTR303_ADDRESS)
      {
        if (!isSensorExists(address))
        {
          prepareLTR303(address);
          needsSave = true;
        }
      }
#endif
#ifdef WITH_TMF882X
      else if (address == Discovery::I2C_TMF880X_ADDRESS)
      {
        if (!isSensorExists(address))
        {
          prepareTMF882X(address);
          needsSave = true;
        }
      }
#endif
    }
  }
  if (needsSave)
  {
    if (!persist())
      deviceLog("descoberta I2C nao guardada");
  }
#ifdef ESP32
  Wire.setTimeOut(previousTimeout);
#endif
#ifdef DEBUG_ONOFRE
  Log.notice("%s Smart Bus Done." CR, tags::config);
#endif
}
void ConfigOnofre::requestI2cDiscovery()
{
#ifdef ESP32
  i2cDiscoveryRequested.store(true, std::memory_order_release);
#else
  i2cDiscoveryRequested = true;
#endif
}
void ConfigOnofre::serviceDeferredI2cDiscovery()
{
#ifdef ESP32
  if (!i2cDiscoveryRequested.exchange(false, std::memory_order_acq_rel))
    return;
#else
  if (!i2cDiscoveryRequested)
    return;
  i2cDiscoveryRequested = false;
#endif

  // This method is called only after loopSensors() has released its lease.
  // Reacquire it for the scan because discovery may append sensors and save the
  // complete vectors. If another owner won the lease, coalesce another retry.
  if (!tryBeginFeatureAccess("i2cDiscovery"))
  {
    requestI2cDiscovery();
    return;
  }
  i2cDiscovery();
  endFeatureAccess();
}
bool ConfigOnofre::tryBeginFeatureAccess(const char *owner)
{
#ifdef ESP32
  bool expected = false;
  if (!featureAccessInProgress.compare_exchange_strong(
          expected, true, std::memory_order_acquire, std::memory_order_relaxed))
  {
    uint32_t deadline = millis() + kFeatureAccessYieldMs;
    if (deadline == 0)
      deadline = 1;
    featureAccessYieldUntilMs.store(deadline, std::memory_order_release);
    return false;
  }
  featureAccessYieldUntilMs.store(0, std::memory_order_release);
  recordFeatureAccessOwner(owner);
  return true;
#else
  // Do not wait or yield here: ESP8266 networking and feature work share the
  // same cooperative execution context.
  if (featureAccessInProgress)
  {
    featureAccessYieldUntilMs = millis() + kFeatureAccessYieldMs;
    if (featureAccessYieldUntilMs == 0)
      featureAccessYieldUntilMs = 1;
    return false;
  }
  featureAccessInProgress = true;
  featureAccessYieldUntilMs = 0;
  recordFeatureAccessOwner(owner);
  return true;
#endif
}
bool ConfigOnofre::tryBeginFeatureLoopAccess(const char *owner)
{
#ifdef ESP32
  if (featureAccessYieldActive(
          featureAccessYieldUntilMs.load(std::memory_order_acquire)))
    return false;
  bool expected = false;
  if (!featureAccessInProgress.compare_exchange_strong(
          expected, true, std::memory_order_acquire, std::memory_order_relaxed))
    return false;
  // Close the race where a foreground waiter arrived between the first check
  // and this loop acquiring the lease.
  if (featureAccessYieldActive(
          featureAccessYieldUntilMs.load(std::memory_order_acquire)))
  {
    featureAccessInProgress.store(false, std::memory_order_release);
    return false;
  }
  recordFeatureAccessOwner(owner);
  return true;
#else
  if (featureAccessInProgress ||
      featureAccessYieldActive(featureAccessYieldUntilMs))
    return false;
  featureAccessInProgress = true;
  if (featureAccessYieldActive(featureAccessYieldUntilMs))
  {
    featureAccessInProgress = false;
    return false;
  }
  recordFeatureAccessOwner(owner);
  return true;
#endif
}
bool ConfigOnofre::waitBeginFeatureAccess(const char *owner, uint32_t timeoutMs)
{
  if (tryBeginFeatureAccess(owner))
    return true;
#ifdef ESP32
  // The first failure above opened the yield window, so the feature loops are
  // now standing aside. Poll rather than sleep the whole window: the holder
  // typically leaves within a couple of milliseconds.
  const uint32_t deadline = millis() + timeoutMs;
  while (static_cast<int32_t>(deadline - millis()) > 0)
  {
    delay(2);
    if (tryBeginFeatureAccess(owner))
      return true;
  }
#else
  (void)timeoutMs;
#endif
  return false;
}
void ConfigOnofre::recordFeatureAccessOwner(const char *owner)
{
#ifdef DEBUG_ONOFRE
  featureAccessOwner = owner;
  featureAccessSinceMs = millis();
#else
  (void)owner;
#endif
}
void ConfigOnofre::endFeatureAccess()
{
#ifdef DEBUG_ONOFRE
  // Cleared before the lease itself: a reader that sees the lease free must
  // never be handed the name of the owner that has already left.
  featureAccessOwner = nullptr;
#endif
#ifdef ESP32
  featureAccessInProgress.store(false, std::memory_order_release);
#else
  featureAccessInProgress = false;
#endif
}
#ifdef DEBUG_ONOFRE
const char *ConfigOnofre::featureAccessOwnerName() const
{
  return featureAccessOwner != nullptr ? featureAccessOwner : "none";
}
uint32_t ConfigOnofre::featureAccessHeldMs() const
{
  return featureAccessSinceMs == 0 ? 0 : millis() - featureAccessSinceMs;
}
#endif
bool ConfigOnofre::tryBeginConfigUpdate()
{
  // Saving the configuration is the longest-running request a person makes, and
  // update() is only ever reached from the /config handler, which holds no lease
  // of its own. Losing a whole save to a two-millisecond collision with a
  // feature loop is the same defect the captive portal had.
  return waitBeginFeatureAccess("configUpdate", 300u);
}
void ConfigOnofre::endConfigUpdate()
{
  endFeatureAccess();
}
bool ConfigOnofre::requestTemplateChange(int templateId)
{
#ifdef ESP32
  int expected = Template::NO_TEMPLATE;
  return requestedTemplateId.compare_exchange_strong(
      expected, templateId, std::memory_order_release, std::memory_order_relaxed);
#else
  if (requestedTemplateId != Template::NO_TEMPLATE)
    return false;
  requestedTemplateId = templateId;
  return true;
#endif
}
int ConfigOnofre::peekTemplateChangeRequest() const
{
#ifdef ESP32
  return requestedTemplateId.load(std::memory_order_acquire);
#else
  return requestedTemplateId;
#endif
}
void ConfigOnofre::clearTemplateChangeRequest(int templateId)
{
#ifdef ESP32
  int expected = templateId;
  requestedTemplateId.compare_exchange_strong(
      expected, Template::NO_TEMPLATE,
      std::memory_order_acq_rel, std::memory_order_acquire);
#else
  if (requestedTemplateId == templateId)
    requestedTemplateId = Template::NO_TEMPLATE;
#endif
}
namespace
{
bool supportedActuatorDriver(ActuatorDriver driver)
{
#ifndef WITH_ACTUATORS
  // An image without actuators (Features.h): a stored one is kept as it was
  // and never run, and a new one is refused.
  (void)driver;
  return false;
#else
  switch (driver)
  {
  case ActuatorDriver::SWITCH_PUSH:
  case ActuatorDriver::SWITCH_LATCH:
  case ActuatorDriver::COVER_SINGLE_PUSH:
  case ActuatorDriver::COVER_DUAL_PUSH:
  case ActuatorDriver::COVER_DUAL_LATCH:
  case ActuatorDriver::LIGHT_PUSH:
  case ActuatorDriver::LIGHT_LATCH:
  case ActuatorDriver::GARAGE_PUSH:
    return true;
  case ActuatorDriver::GARDEN_VALVE:
#ifdef WITH_GARDEN_VALVES
    return true;
#else
    return false;
#endif
  case ActuatorDriver::INVALID:
  default:
    return false;
  }
#endif
}

// Whether this build can run a stored feature. load() leaves out every feature
// for which this is false, and persist() writes those back as they were read:
// one test for both, so a feature is always either loaded or kept, never lost.
bool storedFeatureRuns(const ConfigOnofre &cfg, JsonObjectConst feature)
{
  const char *group = feature[F("group")] | "";
  if (strcmp(group, "SENSOR") == 0)
    return Sensor::isSupportedOnCurrentTarget(
        static_cast<SensorDriver>(feature[F("driver")] | static_cast<int>(SensorDriver::INVALID_SENSOR)));
  if (strcmp(group, "ACTUATOR") != 0)
    return false; // a group this build does not know, written by another one
  if (!supportedActuatorDriver(
          static_cast<ActuatorDriver>(feature[F("driver")] | static_cast<int>(ActuatorDriver::INVALID))))
    return false;
  // Stored configurations predate the live-update validator. Fail closed
  // before setup() can drive a pin that is reserved on the current target
  // (for example the ESP32-C6 Smart Bus on GPIO6/7).
  for (JsonVariantConst output : feature[F("outputs")].as<JsonArrayConst>())
    if (!cfg.validOutputPin(output.as<unsigned int>()))
      return false;
  for (JsonVariantConst input : feature[F("inputs")].as<JsonArrayConst>())
    if (!cfg.validInputPin(input.as<unsigned int>()))
      return false;
  return true;
}

/** Hands `each(text, parsed)` every feature in the stored file that this build
 *  cannot run, with the exact text it was stored with. True only when the whole
 *  features array was read and every one of them parsed: a caller about to
 *  replace the file must not go ahead on less, or a feature would be lost. */
template <class Each>
bool forEachKeptFeature(const ConfigOnofre &cfg, Each &&each)
{
  File stored = LittleFS.open(configFilenames::config, "r");
  if (!stored)
    return false;
  uint8_t chunk[64];
  size_t have = 0;
  size_t at = 0;
  auto next = [&]() -> int
  {
    if (at == have)
    {
      have = stored.read(chunk, sizeof(chunk));
      at = 0;
      if (have == 0)
        return -1;
    }
    return chunk[at++];
  };
  bool parsed = true;
  String text;
  text.reserve(192);
  const bool complete = storedfeatures::forEachStoredFeature(
      next, text, [&](String &raw)
      {
        JsonDocument item;
        if (deserializeJson(item, raw) || !item.is<JsonObject>())
        {
          parsed = false;
          return false;
        }
        JsonObjectConst feature = item.as<JsonObjectConst>();
        return storedFeatureRuns(cfg, feature) || each(raw, feature); });
  stored.close();
  return complete && parsed;
}
} // namespace

ConfigOnofre &ConfigOnofre::load()
{
// Not on the S3: its pins are a bare header, nothing of the board's hangs on them.
#if defined(ESP32) && !defined(CONFIG_IDF_TARGET_ESP32S3)
  pinMode(DefaultPins::OUTPUT_TWO, OUTPUT);
#endif
#ifdef WITH_KNX
  knxIdRegister = knx.callback_register("Actuatores", actuatoresCallback);
#endif
  if (!LittleFS.exists(configFilenames::config))
  {
    return init();
  }

  File file = LittleFS.open(configFilenames::config, "r+");
  JsonDocument doc;

  DeserializationError error = deserializeJson(doc, file);
  file.close();
  if (error)
  {
#ifdef DEBUG_ONOFRE
    Log.notice("%s Failed to read file, using default configuration." CR, tags::config);
    serializeJson(doc, Serial);
#endif
    doc.clear();
    return init();
  }

#ifdef ESP8266
  strlcpy(chipId, String(ESP.getChipId()).c_str(), sizeof(chipId));
#endif
#ifdef ESP32
  strlcpy(chipId, String(chipidentity::resolve(true)).c_str(), sizeof(chipId));
  sprintf(provisionId, "ONOFRE%s", chipId);

#endif
  templateId = doc[F("templateId")] | 0;
  strlcpy(nodeId,
          doc[F("nodeId")] | chipId,
          sizeof(nodeId));
  // CLOUDIO
  strlcpy(cloudIOUsername, doc[F("cloudIOUsername")] | "", sizeof(cloudIOUsername));
  strlcpy(cloudIOPassword, doc[F("cloudIOPassword")] | "", sizeof(cloudIOPassword));

  // MQTT
  strlcpy(mqttIpDns, doc[F("mqttIpDns")] | "", sizeof(mqttIpDns));
  mqttPort = doc[F("mqttPort")] | 1883;
  strlcpy(mqttUsername, doc[F("mqttUsername")] | "", sizeof(mqttUsername));
  strlcpy(mqttPassword, doc[F("mqttPassword")] | "", sizeof(mqttPassword));
  sprintf(healthTopic, "onofre/%s/available", chipId);

  // WIFI
  strlcpy(wifiSSID, doc[F("wifiSSID")] | "", sizeof(wifiSSID));
  strlcpy(wifiSecret, doc[F("wifiSecret")] | "", sizeof(wifiSecret));
  dhcp = doc[F("dhcp")] | true;
  wifiAntenna = doc[F("wifiAntenna")] | 0;
  if (wifiAntenna > 2)
    wifiAntenna = 0;
  strlcpy(wifiIp, doc[F("wifiIp")] | "", sizeof(wifiIp));
  strlcpy(wifiMask, doc[F("wifiMask")] | "", sizeof(wifiMask));
  strlcpy(wifiGw, doc[F("wifiGw")] | "", sizeof(wifiGw));
  // ACCESS POINT AND PANNEL ADMIN
  strlcpy(accessPointPassword, doc[F("accessPointPassword")] | constantsConfig::apSecret, sizeof(accessPointPassword));
  strlcpy(apiUser, doc[F("apiUser")] | constantsConfig::apiUser, sizeof(apiUser));
  // admin / xpto, the pair every board had until 9.274, loads as no password
  // (PanelAuth.h); a password the user chose is kept.
  strlcpy(apiPassword, panelauth::fromStored(doc[F("apiPassword")].as<const char *>()), sizeof(apiPassword));
  JsonArray features = doc[F("features")];

  keptFeatures = false;
  for (auto d : features)
  {
    // A feature this build cannot run stays in the file, untouched, and out of
    // the live graph: no pins claimed, nothing started, nothing announced to
    // Home Assistant or the cloud. persist() writes it back as it was read, so
    // the same file on a build that has its code runs it again.
    if (!storedFeatureRuns(*this, d.as<JsonObjectConst>()))
    {
      keptFeatures = true;
#ifdef DEBUG_ONOFRE
      Log.notice("%s Stored feature %s cannot run on this firmware; kept as stored." CR,
                 tags::config, d["id"] | "");
#endif
      continue;
    }
#ifdef WITH_ACTUATORS
    if (strcmp(d[F("group")] | "", "ACTUATOR") == 0)
    {
      Actuator actuator;
      strlcpy(actuator.uniqueId, d[F("id")] | "", sizeof(actuator.uniqueId));
      strlcpy(actuator.name, d[F("name")] | "", sizeof(actuator.name));
      actuator.driver = d[F("driver")];
      actuator.typeControl = d[F("typeControl")];
      actuator.knxAddress[0] = d[F("area")] | 0;
      actuator.knxAddress[1] = d[F("line")] | 0;
      actuator.knxAddress[2] = d[F("member")] | 0;
      actuator.upCourseTime = d[F("upCourseTime")] | constantsConfig::SHUTTER_DEFAULT_COURSE_TIME_SECONS;
      actuator.downCourseTime = d[F("downCourseTime")] | constantsConfig::SHUTTER_DEFAULT_COURSE_TIME_SECONS;
      actuator.state = d[F("state")] | 0;
      actuator.autoOff = d[F("autoOff")] | 0ul;
      actuator.sensorInverted = d[F("sensorInverted")] | false;
      JsonArray outputs = d[F("outputs")];
      for (auto out : outputs)
      {
        actuator.outputs.push_back(out);
      }
      JsonArray inputs = d[F("inputs")];
      for (auto in : inputs)
      {
        actuator.inputs.push_back(in);
      }

      actuator.setup();
      actuatores.push_back(actuator);
    }
    else
#endif
        if (strcmp(d[F("group")] | "", "SENSOR") == 0)
    {
      Sensor sensor;
      strlcpy(sensor.uniqueId, d[F("id")] | "", sizeof(sensor.uniqueId));
      strlcpy(sensor.name, d[F("name")] | "", sizeof(sensor.name));
      sensor.delayRead = d[F("delayRead")];
      sensor.driver = d[F("driver")];
      sensor.hwAddress = d[F("hwAddress")] | 0x10;
      // A water totaliser has to come back with the same reading it went down with:
      // the coil counts turns of a target and knows nothing of the water that ran
      // before it. Both values are seeded by hand from the meter's own dial.
      sensor.waterLiters = d[F("waterLiters")] | 0.0;
      sensor.litersPerTurn = d[F("litersPerTurn")] | 1.0;
      if (sensor.litersPerTurn <= 0.0)
        sensor.litersPerTurn = 1.0;
#ifdef WITH_WATER_CALIBRATION
      // Absent on every configuration saved before the guided calibration.
      sensor.waterNoise = d[F("waterNoise")] | 0L;
      sensor.waterSignal = d[F("waterSignal")] | 0L;
      if (sensor.waterCalibrated())
        sensor.applyWaterCalibration();
#endif
#ifdef WITH_TANK_LEVEL
      // Absent on every configuration saved before 9.297: "not set".
      sensor.levelEmptyCm = levelmeter::sanitize(d[F("levelEmptyCm")] | 0.0f);
      sensor.levelFullCm = levelmeter::sanitize(d[F("levelFullCm")] | 0.0f);
      // Absent before the mode existed: a sensor already calibrated was a tank.
      if (!levelmeter::parseMode(d[F("levelMode")] | "", sensor.levelMode))
        sensor.levelMode = levelmeter::defaultMode(sensor.levelEmptyCm, sensor.levelFullCm);
#endif
      if (sensor.isPresenceDriver())
      {
        readMotionOutputs(d[F("motionOutputs")], sensor);
        sensor.motionOffDelay = readMotionOffDelay(d[F("motionOffDelay")], 0ul);
      }
#ifdef ESP32
      readRadarSettings(d, sensor);
#endif
#ifdef WITH_DEYE_SOLARMAN
      if (sensor.driver == SensorDriver::DEYE_SOLARMAN)
      {
        // Every field falls back to its default, so a configuration written
        // before a field existed still loads. A record that fails validation
        // keeps the defaults and simply gets no answer from a logger.
        deye::Settings deyeSettings;
        deye::defaultSettings(deyeSettings);
        JsonVariantConst stored = d;
        if (deye::readSettings(stored, deyeSettings))
          deye::applySettings(deyeSettings, sensor);
      }
#endif
#ifdef DEYE_BLE_SUPPORT
      if (sensor.driver == SensorDriver::DEYE_BLE)
      {
        // Same rule: every field has a default, so older records still load.
        deyeble::Settings bleSettings;
        deyeble::defaultSettings(bleSettings);
        JsonVariantConst stored = d;
        if (deyeble::readSettings(stored, bleSettings))
          deyeble::applySettings(bleSettings, sensor);
      }
#endif
      sensor.id = featureIds++;
      sensor.state = "";
      JsonArray inputs = d[F("inputs")];
      for (auto in : inputs)
      {
        sensor.inputs.push_back(in);
      }
      sensors.push_back(sensor);
    }
  }
  doc.clear();
  // After the features, never before: a program naming a valve this device does
  // not have is dropped, which can only be decided once the valves are known.
  irrigation.load();
#ifdef TOFSENSE_MODE
  // Bench board: make sure the rangefinder exists even on a configuration that
  // was saved before it did. templateSelect() only runs on a default config and
  // refuses once a template has been picked, so a board that has already been
  // through Wi-Fi setup would otherwise come back with no features at all and
  // nothing to read.
  {
    bool hasTof = false;
    for (auto &snsr : sensors)
      if (snsr.driver == SensorDriver::TOFSENSE)
        hasTof = true;
    if (!hasTof)
    {
      prepareTofSense();
      persist();
      deviceLog("tofsense: funcao criada pelo firmware (bancada)");
    }
  }
#endif
#ifdef SEN0676_MODE
  // Bench board: the radar exists even on a configuration saved before it did.
  {
    bool hasRadar = false;
    for (auto &snsr : sensors)
      if (snsr.driver == SensorDriver::SEN0676)
        hasRadar = true;
    if (!hasRadar)
    {
      prepareSen0676(I18N::TOF_SENSOR_NAME, SEN0676_BENCH_RX, SEN0676_BENCH_TX);
      persist();
      deviceLog("sen0676: funcao criada pelo firmware (bancada)");
    }
  }
#endif
#ifdef HAN_MODE
  // A configuration stored by an image that never recorded the template (every
  // HAN image before this one, or the generic ESP8266) still reads NO_TEMPLATE.
  // The HAN form has no template field, so setup would refuse every save. This
  // image has one template and no choice: a board with nothing configured gets
  // the meter, any other keeps exactly the features it has and only gets the id.
  if (templateId == Template::NO_TEMPLATE)
  {
    if (actuatores.empty() && sensors.empty() && !keptFeatures)
    {
      if (loadTemplate(Template::HAN_MODULE) && !persist())
        deviceLogP(PSTR("HAN: funcao criada mas nao guardada"));
    }
    else
    {
      templateId = Template::HAN_MODULE;
      if (!persist())
        deviceLogP(PSTR("HAN: modelo nao guardado"));
    }
  }
#endif
#ifdef LED_STRIP_MODE
  // A strip controller saved before LED_STRIP_MODE (first setup asked it for a
  // template) and never given a feature: it takes its strip now. Only a board
  // with nothing configured; anything else keeps exactly what it has.
  if (templateId == Template::NO_TEMPLATE && actuatores.empty() && sensors.empty() && !keptFeatures)
  {
    if (loadTemplate(Template::LED_STRIP_BOARD) && !persist())
      deviceLog("fita de fabrica nao guardada");
  }
#endif
#ifdef DEBUG_ONOFRE
  Log.notice("%s Stored config loaded." CR, tags::config);

#endif
  return *this;
}
bool ConfigOnofre::loadTemplate(int templateId)
{
  if (!templateSelect((Template)templateId))
    return false;
  this->templateId = templateId;
  return true;
}
DeviceTopic ConfigOnofre::cloudIOhealthTopic() const
{
  return DeviceTopic(PSTR("%s/%s/available"), cloudIOUsername, chipId);
}
DeviceTopic ConfigOnofre::cloudIOwriteTopic() const
{
  return DeviceTopic(PSTR("%s/%s/config/set"), cloudIOUsername, chipId);
}
DeviceTopic ConfigOnofre::cloudIOIrrigationStatusTopic() const
{
  return DeviceTopic(PSTR("%s/%s/irrigation/status"), cloudIOUsername, chipId);
}
DeviceTopic ConfigOnofre::cloudIOIrrigationWriteTopic() const
{
  return DeviceTopic(PSTR("%s/%s/irrigation/set"), cloudIOUsername, chipId);
}
DeviceTopic ConfigOnofre::irrigationStateTopic() const
{
  return DeviceTopic(PSTR("%s/%s/irrigation/state"), "onofre", chipId);
}
DeviceTopic ConfigOnofre::irrigationWriteTopic() const
{
  return DeviceTopic(PSTR("%s/%s/irrigation/set"), "onofre", chipId);
}

bool ConfigOnofre::persist(const std::vector<String> *forget)
{
  JsonDocument doc;
  doc[F("templateId")] = templateId;
  if (!String(nodeId).isEmpty())
    doc[F("nodeId")] = nodeId;
  // MQTT
  if (!String(mqttIpDns).isEmpty())
    doc[F("mqttIpDns")] = mqttIpDns;
  doc[F("mqttPort")] = mqttPort;
  if (!String(mqttUsername).isEmpty())
    doc[F("mqttUsername")] = mqttUsername;
  if (!String(mqttPassword).isEmpty())
    doc[F("mqttPassword")] = mqttPassword;
  // CLOUDIO
  if (!String(cloudIOUsername).isEmpty())
    doc[F("cloudIOUsername")] = cloudIOUsername;
  if (!String(cloudIOPassword).isEmpty())
    doc[F("cloudIOPassword")] = cloudIOPassword;
  // WIFI
  if (!String(wifiSSID).isEmpty())
    doc[F("wifiSSID")] = wifiSSID;
  if (!String(wifiSecret).isEmpty())
    doc[F("wifiSecret")] = wifiSecret;
  doc[F("dhcp")] = dhcp;
  doc[F("wifiAntenna")] = wifiAntenna;
  if (!String(wifiIp).isEmpty())
    doc[F("wifiIp")] = wifiIp;
  if (!String(wifiMask).isEmpty())
    doc[F("wifiMask")] = wifiMask;
  if (!String(wifiGw).isEmpty())
    doc[F("wifiGw")] = wifiGw;
  // ACCESS POINT AND PANNEL ADMIN
  doc[F("accessPointPassword")] = accessPointPassword;
  doc[F("apiUser")] = apiUser;
  // Only when the panel asks for one: a file without it loads as no password,
  // and firmware before 9.275 reads its absence as the old admin / xpto.
  if (panelauth::required(apiPassword))
    doc[F("apiPassword")] = apiPassword;

  // The file is written one feature at a time: the settings above, then each
  // feature from its own small document. Building it all in one document
  // first needed the whole configuration in memory a second time, which an
  // ESP8266 saving from the web panel no longer had with ten-odd features.
  // The bytes on flash are the same as before.
  AtomicJsonWriter writer(configFilenames::config, configFilenames::configTemporary);
  String head;
  if (doc.overflowed() || serializeJson(doc, head) == 0 || head.length() < 2 ||
      head.charAt(head.length() - 1) != '}')
  {
#ifdef DEBUG_ONOFRE
    Log.error("%s Failed to store configuration atomically." CR, tags::config);
#endif
    return false;
  }
  head.remove(head.length() - 1); // reopened: the features go inside
  doc.clear();
  bool first = true;
  // An overflowed item fails value(), and with it the whole file.
  auto writeFeature = [&](JsonDocument &item)
  {
    const bool written = writer.text(first ? "" : ",") && writer.value(item);
    first = false;
    return written;
  };
  bool stored = writer.begin() && writer.text(head.c_str()) && writer.text(",\"features\":[");
  head = String();
  for (auto &s : actuatores)
  {
    if (!stored)
      break;
    JsonDocument item;
    JsonObject a = item.to<JsonObject>();
    a[F("group")] = F("ACTUATOR");
    a[F("driver")] = s.driver;
    a[F("id")] = s.uniqueId;
    a[F("name")] = s.name;
    a[F("typeControl")] = s.typeControl;
    a[F("upCourseTime")] = s.upCourseTime;
    a[F("downCourseTime")] = s.downCourseTime;
    a[F("area")] = s.knxAddress[0];
    a[F("line")] = s.knxAddress[1];
    a[F("member")] = s.knxAddress[2];
    a[F("autoOff")] = s.autoOff;
    // Only written when set: a config without it reads as not inverted.
    if (s.sensorInverted)
      a[F("sensorInverted")] = true;
    // A garden valve's live state is never a boot command. Persisting ON here
    // can reopen water after an unrelated save and power cycle.
    a[F("state")] = s.isGardenValve() ? ActuatorState::OFF_OPEN : s.state;
    JsonArray outputs = a[F("outputs")].to<JsonArray>();
    for (auto out : s.outputs)
    {
      outputs.add(out);
    }
    JsonArray inputs = a[F("inputs")].to<JsonArray>();
    for (auto in : s.inputs)
    {
      inputs.add(in);
    }
    stored = writeFeature(item);
  }
  for (auto &ss : sensors)
  {
    if (!stored)
      break;
    JsonDocument item;
    JsonObject a = item.to<JsonObject>();
    a[F("group")] = F("SENSOR");
    a[F("id")] = ss.uniqueId;
    a[F("name")] = ss.name;
    a[F("driver")] = ss.driver;
    a[F("hwAddress")] = ss.hwAddress;
    a[F("delayRead")] = ss.delayRead;
    if (ss.driver == SensorDriver::LDC1612)
    {
      a[F("waterLiters")] = ss.waterLiters;
      a[F("litersPerTurn")] = ss.litersPerTurn;
#ifdef WITH_WATER_CALIBRATION
      a[F("waterNoise")] = ss.waterNoise;
      a[F("waterSignal")] = ss.waterSignal;
#endif
    }
#ifdef WITH_TANK_LEVEL
    if (ss.isLevelMeter())
    {
      a[F("levelMode")] = levelmeter::modeName(ss.levelMode);
      a[F("levelEmptyCm")] = ss.levelEmptyCm;
      a[F("levelFullCm")] = ss.levelFullCm;
    }
#endif
    writeMotionOutputs(ss, a);
#ifdef ESP32
    writeRadarSettings(ss, a);
#endif
#ifdef WITH_DEYE_SOLARMAN
    if (ss.driver == SensorDriver::DEYE_SOLARMAN)
    {
      deye::Settings deyeSettings;
      deye::settingsOf(ss, deyeSettings);
      deye::writeSettings(deyeSettings, a);
    }
#endif
#ifdef DEYE_BLE_SUPPORT
    if (ss.driver == SensorDriver::DEYE_BLE)
    {
      deyeble::Settings bleSettings;
      deyeble::settingsOf(ss, bleSettings);
      deyeble::writeSettings(bleSettings, a);
    }
#endif
    JsonArray inputs = a[F("inputs")].to<JsonArray>();
    for (auto in : ss.inputs)
    {
      inputs.add(in);
    }
    stored = writeFeature(item);
  }

  // Last, the features this build cannot run, copied byte for byte from the
  // file this one replaces (it stays untouched until commit()). A file that
  // cannot be read through to the end fails the save: the old one then stays
  // authoritative, rather than a new one quietly losing a feature.
  bool stillKept = false;
  if (stored && keptFeatures)
    stored = forEachKeptFeature(
        *this, [&](const String &raw, JsonObjectConst feature)
        {
          const char *id = feature[F("id")] | "";
          if (forget != nullptr)
            for (const auto &gone : *forget)
              if (gone.equals(id))
                return true; // removed on request: the one way it goes
          stillKept = true;
          const bool written = writer.text(first ? "" : ",") && writer.text(raw.c_str());
          first = false;
          return written; });

  if (!stored || !writer.text("]}") || !writer.commit())
  {
#ifdef DEBUG_ONOFRE
    Log.error("%s Failed to store configuration atomically." CR, tags::config);
#endif
    return false;
  }
  keptFeatures = stillKept;
#ifdef DEBUG_ONOFRE
  Log.notice("%s Config Onofre stored." CR, tags::config);
#endif
  return true;
}

// Pins a client should see and send back. Fixed-bus drivers ignore the stored
// array (I2C on SDA/SCL, ESP32 HAN and PZEM v1 on SensorRuntimePins). Publishing
// the stored array makes the panel echo pins the driver never opened, and
// preparePinUpdate then rejects the save — including a Wi-Fi-only one.
static void writePublishedSensorInputs(JsonArray inputs, const Sensor &sensor)
{
  std::vector<unsigned int> pins;
  if (!Sensor::fixedRuntimeInputs(sensor.driver, pins))
    pins = sensor.inputs;
  for (auto pin : pins)
    inputs.add(pin);
}

bool ConfigOnofre::backup(JsonVariant &root)
{
  root[F("format")] = F("easyiot-backup");
  root[F("version")] = 1;
  JsonObject target = root[F("target")].to<JsonObject>();
  target[F("mcu")] = currentMcuName();
  target[F("firmware")] = String(VERSION);

  JsonObject stored = root[F("configuration")].to<JsonObject>();
  stored[F("templateId")] = templateId;
  stored[F("nodeId")] = nodeId;
  stored[F("mqttIpDns")] = mqttIpDns;
  stored[F("mqttPort")] = mqttPort;
  stored[F("mqttUsername")] = mqttUsername;
  stored[F("cloudIOUsername")] = cloudIOUsername;
  stored[F("wifiSSID")] = wifiSSID;
  stored[F("dhcp")] = dhcp;
  stored[F("wifiAntenna")] = wifiAntenna;
  stored[F("wifiIp")] = wifiIp;
  stored[F("wifiMask")] = wifiMask;
  stored[F("wifiGw")] = wifiGw;
  stored[F("apiUser")] = apiUser;

  JsonArray features = stored[F("features")].to<JsonArray>();
  for (const auto &actuator : actuatores)
  {
    JsonObject item = features.add<JsonObject>();
    item[F("group")] = F("ACTUATOR");
    item[F("id")] = actuator.uniqueId;
    item[F("name")] = actuator.name;
    item[F("driver")] = actuator.driver;
    item[F("typeControl")] = actuator.typeControl;
    item[F("upCourseTime")] = actuator.upCourseTime;
    item[F("downCourseTime")] = actuator.downCourseTime;
    item[F("area")] = actuator.knxAddress[0];
    item[F("line")] = actuator.knxAddress[1];
    item[F("member")] = actuator.knxAddress[2];
    item[F("autoOff")] = actuator.autoOff;
    if (actuator.sensorInverted)
      item[F("sensorInverted")] = true;
    item[F("state")] = actuator.driver == ActuatorDriver::GARDEN_VALVE
                        ? ActuatorState::OFF_OPEN
                        : actuator.state;
    JsonArray outputs = item[F("outputs")].to<JsonArray>();
    for (auto pin : actuator.outputs)
      outputs.add(pin);
    JsonArray inputs = item[F("inputs")].to<JsonArray>();
    for (auto pin : actuator.inputs)
      inputs.add(pin);
  }
  for (const auto &sensor : sensors)
  {
    JsonObject item = features.add<JsonObject>();
    item[F("group")] = F("SENSOR");
    item[F("id")] = sensor.uniqueId;
    item[F("name")] = sensor.name;
    item[F("driver")] = sensor.driver;
    item[F("hwAddress")] = sensor.hwAddress;
    item[F("delayRead")] = sensor.delayRead;
    if (sensor.driver == SensorDriver::LDC1612)
    {
      // A coil counts turns from the moment it was fitted; the total is the only
      // part of this sensor that cannot be reconstructed from the hardware.
      item[F("waterLiters")] = sensor.waterLiters;
      item[F("litersPerTurn")] = sensor.litersPerTurn;
#ifdef WITH_WATER_CALIBRATION
      item[F("waterNoise")] = sensor.waterNoise;
      item[F("waterSignal")] = sensor.waterSignal;
#endif
    }
#ifdef WITH_TANK_LEVEL
    if (sensor.isLevelMeter())
    {
      item[F("levelMode")] = levelmeter::modeName(sensor.levelMode);
      item[F("levelEmptyCm")] = sensor.levelEmptyCm;
      item[F("levelFullCm")] = sensor.levelFullCm;
    }
#endif
    writeMotionOutputs(sensor, item);
#ifdef ESP32
    writeRadarSettings(sensor, item);
#endif
#ifdef WITH_DEYE_SOLARMAN
    if (sensor.driver == SensorDriver::DEYE_SOLARMAN)
    {
      // No secret here: the logger answers anyone on the LAN who knows its serial.
      deye::Settings deyeSettings;
      deye::settingsOf(sensor, deyeSettings);
      deye::writeSettings(deyeSettings, item);
    }
#endif
#ifdef DEYE_BLE_SUPPORT
    if (sensor.driver == SensorDriver::DEYE_BLE)
    {
      // No secret either: the stick takes any Bluetooth client in range.
      deyeble::Settings bleSettings;
      deyeble::settingsOf(sensor, bleSettings);
      deyeble::writeSettings(bleSettings, item);
    }
#endif
    JsonArray inputs = item[F("inputs")].to<JsonArray>();
    writePublishedSensorInputs(inputs, sensor);
  }
  // Last, the features this build cannot run (load() left them out of the
  // live graph), as the exact text they are stored with and without the
  // "unsupported" flag GET /config adds: restored on a build that has their
  // module they run, restored on one that does not they are kept again. A
  // file that cannot be read through to the end fails the backup rather than
  // hand out a copy that quietly lacks a feature.
  bool complete = true;
  if (keptFeatures)
    complete = forEachKeptFeature(*this, [&](const String &raw, JsonObjectConst)
                                  { return features.add(serialized(raw)); });

  JsonVariant irrigationRoot = root[F("irrigation")].to<JsonObject>();
  irrigation.jsonBody(irrigationRoot);
  irrigationRoot.remove("running");
  // An image without the scheduler hands out the stored programs as stored.
  irrigation.keptSchedule(irrigationRoot);
  return complete;
}

ConfigOnofre &ConfigOnofre::reloadFeatures()
{
  for (auto &sensor : sensors)
    sensor.state = "";
  initHomeAssistantDiscovery();
  return *this;
}
ConfigUpdateResult ConfigOnofre::controlFeature(StateOrigin origin, JsonObject &action, JsonVariant &result)
{
  const ConfigUpdateResult controlResult =
      controlFeature(origin, action[F("id")] | "0", action[F("state")] | 0);
  result[F("result")] = static_cast<uint8_t>(controlResult);
  return controlResult;
}
ConfigUpdateResult ConfigOnofre::controlFeature(StateOrigin origin, String topic, String payload)
{
  for (auto &a : actuatores)
  {
    if (strcmp(a.writeTopic(), topic.c_str()) == 0 || strcmp(a.cloudIOwriteTopic(), topic.c_str()) == 0)
    {
      return controlFeature(origin, a.uniqueId, payload.toInt());
    }
  }
  return ConfigUpdateResult::INVALID_REQUEST;
}
ConfigUpdateResult ConfigOnofre::controlFeature(StateOrigin origin, String uniqueId, int state)
{
  for (auto &a : actuatores)
  {
    if (a.ready && uniqueId.equals(a.uniqueId))
    {
      if (state == ActuatorState::TOGGLE)
      {
        state = a.state == ActuatorState::ON_CLOSE ? ActuatorState::OFF_OPEN : ActuatorState::ON_CLOSE;
      }
      a.changeState(origin, state);
      return persist() ? ConfigUpdateResult::OK
                       : ConfigUpdateResult::PERSISTENCE_FAILED;
    }
  }
  return ConfigUpdateResult::INVALID_REQUEST;
}

ConfigUpdateResult ConfigOnofre::setGarageSensorInverted(const char *argument)
{
  // The apps only reach a board through the cloud, and the cloud may change
  // this one setting and nothing else: no pins, no driver. Anything that is not
  // exactly "<uniqueId>:0" or "<uniqueId>:1" for a gate is refused.
  if (argument == nullptr)
    return ConfigUpdateResult::INVALID_REQUEST;
  const char *colon = strrchr(argument, ':');
  if (colon == nullptr || colon == argument || strlen(colon + 1) != 1 ||
      (colon[1] != '0' && colon[1] != '1'))
    return ConfigUpdateResult::INVALID_REQUEST;
  const size_t idLength = static_cast<size_t>(colon - argument);
  const bool inverted = colon[1] == '1';
  for (auto &a : actuatores)
  {
    if (!a.ready || !a.isGarage() || strlen(a.uniqueId) != idLength ||
        strncmp(a.uniqueId, argument, idLength) != 0)
      continue;
    if (a.sensorInverted != inverted)
    {
      a.sensorInverted = inverted;
      a.rebuildInputHandlers();
    }
    // Reported even when unchanged, so an app waiting on it sees the state.
    a.notifyState(StateOrigin::INTERNAL);
    return persist() ? ConfigUpdateResult::OK
                     : ConfigUpdateResult::PERSISTENCE_FAILED;
  }
  return ConfigUpdateResult::INVALID_REQUEST;
}

#ifdef WITH_TANK_LEVEL
ConfigUpdateResult ConfigOnofre::setLevelConfig(const char *argument)
{
  // Like SENSOR_INVERTED: the cloud may change these three values of a level
  // meter and nothing else. Anything malformed, or an id that is not a level
  // meter, is refused whole.
  levelmeter::ConfigCommand command;
  if (!levelmeter::parseConfigCommand(argument, command))
    return ConfigUpdateResult::INVALID_REQUEST;
  for (auto &sensor : sensors)
  {
    if (!sensor.isLevelMeter() || strlen(sensor.uniqueId) != command.idLength ||
        strncmp(sensor.uniqueId, command.id, command.idLength) != 0)
      continue;
    const bool changed = sensor.levelMode != command.mode ||
                         sensor.levelEmptyCm != command.emptyCm ||
                         sensor.levelFullCm != command.fullCm;
    sensor.levelMode = command.mode;
    sensor.levelEmptyCm = command.emptyCm;
    sensor.levelFullCm = command.fullCm;
    // Home Assistant gains or loses the percentage entity at once; the
    // state's "level" follows at the sensor's next reading.
    if (changed)
      addToHomeAssistant(sensor);
    // Synced back even when unchanged, so an app waiting on it sees the
    // values the board actually kept (sanitized).
    requestCloudIOSync();
    if (!changed)
      return ConfigUpdateResult::OK;
    return persist() ? ConfigUpdateResult::OK
                     : ConfigUpdateResult::PERSISTENCE_FAILED;
  }
  return ConfigUpdateResult::INVALID_REQUEST;
}
#endif

void ConfigOnofre::reportControlPersistenceFailure(StateOrigin origin,
                                                    const char *featureId)
{
  const char *safeFeatureId = featureId == nullptr ? "?" : featureId;
  deviceLog("estado aplicado mas nao guardado origem=%u funcao=%s",
            static_cast<unsigned int>(origin), safeFeatureId);
#ifdef DEBUG_ONOFRE
  Log.error("%s State applied but not persisted. origin=%u feature=%s" CR,
            tags::config, static_cast<unsigned int>(origin), safeFeatureId);
#endif
}

namespace
{
constexpr size_t maxRestoreFeatures{32};
constexpr size_t maxRestorePrograms{8};
constexpr uint16_t maxRestoreZoneMinutes{240};

enum class FeatureKind : uint8_t
{
  ACTUATOR,
  SENSOR
};

enum class PinRole : uint8_t
{
  INPUT_PIN,
  OUTPUT_PIN
};

enum class PinArrayRead : uint8_t
{
  ABSENT,
  VALID,
  INVALID
};

struct FeaturePinPlan
{
  String id;
  FeatureKind kind = FeatureKind::SENSOR;
  ActuatorDriver driver = ActuatorDriver::INVALID;
  SensorDriver sensorDriver = SensorDriver::INVALID_SENSOR;
  std::vector<unsigned int> oldInputs;
  std::vector<unsigned int> oldOutputs;
  std::vector<unsigned int> inputs;
  std::vector<unsigned int> outputs;
  bool inputsProvided = false;
  bool outputsProvided = false;
  bool removed = false;
  bool seen = false;
  bool restartRequired = false;
};

struct PinClaim
{
  // The plan's own id, not a copy: claims never outlive the plans they are
  // made from, and on an ESP8266 a copy per pin was some 600 bytes of a save
  // that had none to spare.
  const String *id = nullptr;
  FeatureKind kind = FeatureKind::SENSOR;
  SensorDriver sensorDriver = SensorDriver::INVALID_SENSOR;
  PinRole role = PinRole::INPUT_PIN;
  size_t slot = 0;
  unsigned int pin = 0;

  // Every field given: a default-built claim is copied from a constant that
  // the ESP8266 keeps in static RAM.
  PinClaim(const String *id, FeatureKind kind, SensorDriver sensorDriver,
           PinRole role, size_t slot, unsigned int pin)
      : id(id), kind(kind), sensorDriver(sensorDriver), role(role), slot(slot),
        pin(pin) {}
};

FeaturePinPlan *findPlan(std::vector<FeaturePinPlan> &plans, const String &id,
                        FeatureKind kind)
{
  for (auto &plan : plans)
    if (plan.kind == kind && plan.id.equals(id))
      return &plan;
  return nullptr;
}

bool planIdExists(const std::vector<FeaturePinPlan> &plans, const String &id)
{
  for (const auto &plan : plans)
    if (plan.id.equals(id))
      return true;
  return false;
}

bool boundedString(JsonObjectConst object, const char *key, size_t capacity,
                   const char *&value)
{
  JsonVariantConst field = object[key];
  if (!field.is<const char *>())
    return false;
  value = field.as<const char *>();
  return value != nullptr && strlen(value) < capacity;
}

bool isI2cRestoreDriver(SensorDriver driver)
{
  return driver == SensorDriver::LTR303X || driver == SensorDriver::SHT4X ||
         driver == SensorDriver::TMF882X;
}

bool restoreClaimsMayShare(const PinClaim &left, const PinClaim &right)
{
  return left.kind == FeatureKind::SENSOR && right.kind == FeatureKind::SENSOR &&
         isI2cRestoreDriver(left.sensorDriver) &&
         isI2cRestoreDriver(right.sensorDriver) && left.role == right.role &&
         left.slot == right.slot;
}

#ifdef WITH_ACTUATORS
bool isInputModeSupported(Actuator &actuator, unsigned int mode)
{
  if (actuator.isLight() || actuator.isSwitch())
    return mode == static_cast<unsigned int>(ActuatorInputMode::PUSH) ||
           mode == static_cast<unsigned int>(ActuatorInputMode::LATCH);
  if (actuator.isCover())
    return mode <= static_cast<unsigned int>(ActuatorInputMode::ROTATE);
  if (actuator.isGarage() || actuator.isGardenValve())
    return mode == static_cast<unsigned int>(ActuatorInputMode::PUSH);
  return false;
}

bool isCoverDriver(ActuatorDriver driver)
{
  return driver == ActuatorDriver::COVER_SINGLE_PUSH ||
         driver == ActuatorDriver::COVER_DUAL_PUSH ||
         driver == ActuatorDriver::COVER_DUAL_LATCH;
}

// What drives the actuator once the save is applied: a change of outputs makes
// it relay-backed (some outputs) or virtual (none); otherwise it stays as is.
ActuatorControlType nextControlType(const Actuator &actuator,
                                    const FeaturePinPlan &plan)
{
  if (plan.outputs == plan.oldOutputs)
    return actuator.typeControl;
  return plan.outputs.empty() ? ActuatorControlType::VIRTUAL
                              : ActuatorControlType::GPIO_OUTPUT;
}

ConfigUpdateResult validateActuatorTopology(const Actuator &actuator,
                                            const FeaturePinPlan &plan)
{
  if (plan.driver == ActuatorDriver::COVER_SINGLE_PUSH &&
      plan.inputs.size() != 1)
    return ConfigUpdateResult::PIN_COUNT_MISMATCH;
  if ((plan.driver == ActuatorDriver::COVER_DUAL_PUSH ||
       plan.driver == ActuatorDriver::COVER_DUAL_LATCH) &&
      plan.inputs.size() != 2)
    return ConfigUpdateResult::PIN_COUNT_MISMATCH;

  if (nextControlType(actuator, plan) == ActuatorControlType::GPIO_OUTPUT)
  {
    if ((plan.driver == ActuatorDriver::COVER_SINGLE_PUSH ||
         plan.driver == ActuatorDriver::COVER_DUAL_PUSH ||
         plan.driver == ActuatorDriver::COVER_DUAL_LATCH) &&
        plan.outputs.size() != 2)
      return ConfigUpdateResult::PIN_COUNT_MISMATCH;
    if (plan.driver == ActuatorDriver::GARAGE_PUSH && plan.inputs.empty())
      return ConfigUpdateResult::PIN_COUNT_MISMATCH;
  }
  return ConfigUpdateResult::OK;
}
#endif

PinArrayRead readPinArrayStrict(JsonVariantConst feature, const char *key,
                                std::vector<unsigned int> &out)
{
  JsonVariantConst value = feature[key];
  if (value.isUnbound())
    return PinArrayRead::ABSENT;
  if (!value.is<JsonArrayConst>())
    return PinArrayRead::INVALID;

  out.clear();
  for (JsonVariantConst pin : value.as<JsonArrayConst>())
  {
    // Do not let strings, null, negative, fractional, or overflowing values
    // silently coerce to GPIO0.
    if (!pin.is<unsigned int>())
      return PinArrayRead::INVALID;
    out.push_back(pin.as<unsigned int>());
  }
  return PinArrayRead::VALID;
}

bool validateConfigScalarTypes(JsonObjectConst root)
{
  static constexpr const char *stringFields[] = {
      "nodeId", "mqttIpDns", "mqttUsername", "mqttPassword",
      "wifiSSID", "wifiSecret", "wifiIp", "wifiMask", "wifiGw",
      "accessPointPassword", "apiUser", "apiPassword"};
  for (const char *field : stringFields)
  {
    JsonVariantConst value = root[field];
    if (!value.isUnbound() && !value.is<const char *>())
      return false;
  }

  JsonVariantConst dhcpValue = root[F("dhcp")];
  if (!dhcpValue.isUnbound() && !dhcpValue.is<bool>())
    return false;

  JsonVariantConst antennaValue = root[F("wifiAntenna")];
  if (!antennaValue.isUnbound() &&
      (!antennaValue.is<unsigned int>() || antennaValue.as<unsigned int>() > 2u))
    return false;

  JsonVariantConst mqttPortValue = root[F("mqttPort")];
  if (!mqttPortValue.isUnbound())
  {
    if (!mqttPortValue.is<unsigned int>())
      return false;
    const unsigned int port = mqttPortValue.as<unsigned int>();
    if (port == 0 || port > 65535)
      return false;
  }

  JsonVariantConst backupValue = root[F("backup")];
  if (!backupValue.isUnbound() && !backupValue.is<bool>())
    return false;

  JsonVariantConst apiAuthValue = root[F("apiAuth")];
  if (!apiAuthValue.isUnbound() && !apiAuthValue.is<bool>())
    return false;
  return true;
}

void addClaims(const FeaturePinPlan &plan, bool proposed,
               std::vector<PinClaim> &claims)
{
  const std::vector<unsigned int> &inputs = proposed ? plan.inputs : plan.oldInputs;
  const std::vector<unsigned int> &outputs = proposed ? plan.outputs : plan.oldOutputs;
  for (size_t slot = 0; slot < inputs.size(); slot++)
    claims.push_back(PinClaim{&plan.id, plan.kind, plan.sensorDriver,
                              PinRole::INPUT_PIN, slot, inputs[slot]});
  for (size_t slot = 0; slot < outputs.size(); slot++)
    claims.push_back(PinClaim{&plan.id, plan.kind, plan.sensorDriver,
                              PinRole::OUTPUT_PIN, slot, outputs[slot]});
}

bool sameClaim(const PinClaim &left, const PinClaim &right)
{
  return left.kind == right.kind && left.role == right.role &&
         left.slot == right.slot && left.pin == right.pin &&
         left.id != nullptr && right.id != nullptr && left.id->equals(*right.id);
}

bool containsClaim(const std::vector<PinClaim> &claims, const PinClaim &wanted)
{
  for (const auto &claim : claims)
    if (sameClaim(claim, wanted))
      return true;
  return false;
}

bool pinHasUnchangedOutput(const std::vector<PinClaim> &before,
                           const std::vector<PinClaim> &after,
                           unsigned int pin)
{
  for (const auto &claim : after)
    if (claim.pin == pin && claim.role == PinRole::OUTPUT_PIN &&
        containsClaim(before, claim))
      return true;
  return false;
}

bool validPinForRole(const ConfigOnofre &cfg, const PinClaim &claim)
{
  if (claim.kind == FeatureKind::SENSOR)
    return cfg.validSensorPin(claim.sensorDriver, claim.slot, claim.pin);
  if (claim.role == PinRole::INPUT_PIN)
    return cfg.validInputPin(claim.pin);
  return cfg.validOutputPin(claim.pin);
}

ConfigUpdateResult preparePinUpdate(ConfigOnofre &cfg, JsonObject &root,
                                    std::vector<FeaturePinPlan> &plans,
                                    std::vector<PinClaim> &before,
                                    std::vector<PinClaim> &after)
{
  plans.reserve(cfg.actuatores.size() + cfg.sensors.size());
  for (const auto &actuator : cfg.actuatores)
  {
    FeaturePinPlan plan;
    plan.id = actuator.uniqueId;
    plan.kind = FeatureKind::ACTUATOR;
    plan.driver = actuator.driver;
    plan.oldInputs = actuator.inputs;
    plan.oldOutputs = actuator.outputs;
    plan.inputs = actuator.inputs;
    plan.outputs = actuator.outputs;
    if (plan.id.length() == 0 || planIdExists(plans, plan.id))
      return ConfigUpdateResult::INVALID_REQUEST;
    plans.push_back(plan);
  }
  for (const auto &sensor : cfg.sensors)
  {
    FeaturePinPlan plan;
    plan.id = sensor.uniqueId;
    plan.kind = FeatureKind::SENSOR;
    plan.sensorDriver = sensor.driver;
    // I2C and fixed-UART drivers ignore their stored JSON array at runtime.
    // Validate the physical map they really open, otherwise another feature
    // could be accepted on top of an already-owned bus pin.
    if (!Sensor::fixedRuntimeInputs(sensor.driver, plan.oldInputs))
      plan.oldInputs = sensor.inputs;
    plan.inputs = plan.oldInputs;
    if (plan.id.length() == 0 || planIdExists(plans, plan.id))
      return ConfigUpdateResult::INVALID_REQUEST;
    plans.push_back(plan);
  }

  JsonVariantConst removeValue = root[F("featuresToRemove")];
  if (!removeValue.isUnbound())
  {
    if (!removeValue.is<JsonArrayConst>())
      return ConfigUpdateResult::INVALID_REQUEST;
    for (JsonVariantConst item : removeValue.as<JsonArrayConst>())
    {
      if (!item.is<const char *>())
        return ConfigUpdateResult::INVALID_REQUEST;
      const String id = item.as<const char *>();

      // Match the mutation below exactly: remove the first actuator with this
      // ID, or a sensor only when no actuator matches. Repeated IDs therefore
      // remove the same sequence that the apply phase will remove.
      FeaturePinPlan *removedPlan = nullptr;
      for (auto &plan : plans)
        if (!plan.removed && plan.kind == FeatureKind::ACTUATOR &&
            plan.id.equals(id))
        {
          removedPlan = &plan;
          break;
        }
      if (removedPlan == nullptr)
        for (auto &plan : plans)
          if (!plan.removed && plan.kind == FeatureKind::SENSOR &&
              plan.id.equals(id))
          {
            removedPlan = &plan;
            break;
          }
      if (removedPlan != nullptr)
        removedPlan->removed = true;
    }
  }

  // load() keeps a sensor this build cannot run out of memory (it stays in
  // the file only), so none should reach this point. Should one ever be added
  // to the live graph some other way, it still cannot block its own removal:
  // reject it only after processing removals, while every surviving driver is
  // still validated before any GPIO or vector mutation.
  for (const auto &plan : plans)
    if (!plan.removed && plan.kind == FeatureKind::SENSOR &&
        !Sensor::isSupportedOnCurrentTarget(plan.sensorDriver))
      return ConfigUpdateResult::INVALID_REQUEST;

  JsonVariantConst featuresValue = root[F("features")];
  if (!featuresValue.isUnbound())
  {
    if (!featuresValue.is<JsonArrayConst>())
      return ConfigUpdateResult::INVALID_REQUEST;
    for (JsonVariantConst feature : featuresValue.as<JsonArrayConst>())
    {
      if (!feature.is<JsonObjectConst>())
        return ConfigUpdateResult::INVALID_REQUEST;

      const String group = feature[F("group")] | "";
      FeatureKind kind;
      if (group.equals("ACTUATOR"))
        kind = FeatureKind::ACTUATOR;
      else if (group.equals("SENSOR"))
        kind = FeatureKind::SENSOR;
      else
        continue; // Preserve compatibility with fields/groups this build ignores.

      const String id = feature[F("id")] | "";
      if (id.length() == 0)
        return ConfigUpdateResult::INVALID_REQUEST;
      FeaturePinPlan *plan = findPlan(plans, id, kind);
      if (plan == nullptr || plan->removed)
        continue; // Unknown and explicitly removed IDs were historically ignored.
      if (plan->seen)
        return ConfigUpdateResult::INVALID_REQUEST;
      plan->seen = true;

      std::vector<unsigned int> pins;
      const PinArrayRead inputs = readPinArrayStrict(feature, "inputs", pins);
      if (inputs == PinArrayRead::INVALID)
        return ConfigUpdateResult::INVALID_REQUEST;
      if (inputs == PinArrayRead::VALID)
      {
        if (kind != FeatureKind::SENSOR)
        {
          if (pins.size() != plan->oldInputs.size())
            return ConfigUpdateResult::PIN_COUNT_MISMATCH;
        }
        else
        {
          const size_t expectedInputs =
              Sensor::expectedInputCount(plan->sensorDriver);
          if (expectedInputs == 0 && !Sensor::isPinless(plan->sensorDriver))
            return ConfigUpdateResult::INVALID_REQUEST;
          if (pins.size() != expectedInputs)
            return ConfigUpdateResult::PIN_COUNT_MISMATCH;

          std::vector<unsigned int> fixedInputs;
          const bool fixedPins =
              Sensor::fixedRuntimeInputs(plan->sensorDriver, fixedInputs);
          if (fixedPins && pins != fixedInputs)
          {
            // The panel echoes the array currently stored. On a meter
            // provisioned before the template matched the UART that array is
            // GPIO14/13 (or another descriptive pair) while the driver has
            // always opened the fixed pair. Leaving it unchanged is not a
            // remap. Any other pair would claim pins the driver will not move
            // to, and stays refused.
            const Sensor *stored = nullptr;
            for (const auto &sensor : cfg.sensors)
              if (plan->id.equals(sensor.uniqueId))
              {
                stored = &sensor;
                break;
              }
            if (stored == nullptr || pins != stored->inputs)
              return ConfigUpdateResult::INVALID_PIN;
          }
          // plan.oldInputs was set from this same pair, so folding a legacy
          // array does not mark the sensor for restart or deactivate it.
          if (fixedPins)
            pins = fixedInputs;
        }
        plan->inputs = pins;
        plan->inputsProvided = true;
      }

#if defined(WITH_DEYE_SOLARMAN) || defined(DEYE_BLE_SUPPORT)
      if (kind == FeatureKind::SENSOR)
      {
        // Validate an inverter's logger settings with the pins, before any
        // part of the configuration changes. Absent fields mean "unchanged".
        auto sensor = std::find_if(cfg.sensors.begin(), cfg.sensors.end(),
                                   [&id](const Sensor &item)
                                   { return id.equals(item.uniqueId); });
#ifdef WITH_DEYE_SOLARMAN
        if (sensor != cfg.sensors.end() &&
            sensor->driver == SensorDriver::DEYE_SOLARMAN)
        {
          deye::Settings next;
          deye::settingsOf(*sensor, next);
          if (!deye::readSettings(feature, next))
            return ConfigUpdateResult::INVALID_REQUEST;
        }
#endif
#ifdef DEYE_BLE_SUPPORT
        if (sensor != cfg.sensors.end() &&
            sensor->driver == SensorDriver::DEYE_BLE)
        {
          deyeble::Settings next;
          deyeble::settingsOf(*sensor, next);
          if (!deyeble::readSettings(feature, next))
            return ConfigUpdateResult::INVALID_REQUEST;
        }
#endif
      }
#endif
      if (kind == FeatureKind::ACTUATOR)
      {
#ifndef WITH_ACTUATORS
        // No actuators in this image (Features.h): none to edit.
        return ConfigUpdateResult::INVALID_REQUEST;
#else
        auto actuator = std::find_if(cfg.actuatores.begin(), cfg.actuatores.end(),
                                     [id](const Actuator &item)
                                     { return id.equals(item.uniqueId); });
        if (actuator == cfg.actuatores.end())
          return ConfigUpdateResult::INVALID_REQUEST;

        JsonVariantConst inputModeValue = feature["inputMode"];
        if (!inputModeValue.isUnbound())
        {
          if (!inputModeValue.is<unsigned int>())
            return ConfigUpdateResult::INVALID_REQUEST;
          const unsigned int inputMode = inputModeValue.as<unsigned int>();
          if (inputMode > static_cast<unsigned int>(ActuatorInputMode::ROTATE) ||
              !isInputModeSupported(*actuator, inputMode))
            return ConfigUpdateResult::INVALID_REQUEST;
          plan->driver = actuator->findDriver(static_cast<ActuatorInputMode>(inputMode));
          if (plan->driver == ActuatorDriver::INVALID)
            return ConfigUpdateResult::INVALID_REQUEST;
        }

        const PinArrayRead outputs = readPinArrayStrict(feature, "outputs", pins);
        if (outputs == PinArrayRead::INVALID)
          return ConfigUpdateResult::INVALID_REQUEST;
        if (outputs == PinArrayRead::VALID)
        {
          // The same number as before, or none (the actuator turns virtual),
          // or, for one that had none, the relays it needs (it stops being
          // virtual). New pins are checked as claims below.
          if (pins.size() != plan->oldOutputs.size() &&
              !featureoutputs::countChangeAllowed(plan->oldOutputs.size(), pins.size(),
                                                  isCoverDriver(plan->driver)))
            return ConfigUpdateResult::PIN_COUNT_MISMATCH;
          plan->outputs = pins;
          plan->outputsProvided = true;
        }

        const ConfigUpdateResult topology = validateActuatorTopology(*actuator, *plan);
        if (topology != ConfigUpdateResult::OK)
          return topology;

        const unsigned long nextUpCourseTime =
            feature["upCourseTime"] | actuator->upCourseTime;
        const unsigned long nextDownCourseTime =
            feature["downCourseTime"] | actuator->downCourseTime;
        const uint8_t nextKnxArea = feature["area"] | actuator->knxAddress[0];
        const uint8_t nextKnxLine = feature["line"] | actuator->knxAddress[1];
        const uint8_t nextKnxMember = feature["member"] | actuator->knxAddress[2];
        plan->restartRequired = plan->oldOutputs != plan->outputs ||
                                actuator->upCourseTime != nextUpCourseTime ||
                                actuator->downCourseTime != nextDownCourseTime ||
                                actuator->knxAddress[0] != nextKnxArea ||
                                actuator->knxAddress[1] != nextKnxLine ||
                                actuator->knxAddress[2] != nextKnxMember;
#endif
      }
    }

    for (auto &plan : plans)
      if (plan.kind == FeatureKind::SENSOR)
        plan.restartRequired = plan.oldInputs != plan.inputs;
  }

  for (const auto &plan : plans)
  {
    addClaims(plan, false, before);
    if (!plan.removed)
      addClaims(plan, true, after);
  }

  // A historical configuration may contain several logical owners for the
  // same output. Grandfather it only while every owner remains unchanged. If
  // one owner is removed or remapped, there is no safe physical level that can
  // be handed to the survivor without knowing the external wiring.
  for (const auto &oldClaim : before)
    if (oldClaim.role == PinRole::OUTPUT_PIN &&
        !containsClaim(after, oldClaim) &&
        pinHasUnchangedOutput(before, after, oldClaim.pin))
      return ConfigUpdateResult::PIN_CONFLICT;

  // Grandfather exact unchanged claims. Field devices legitimately share I2C
  // or addressed serial bus pins, and older firmware also allowed some maps we
  // would reject today. Only a newly introduced claim must be valid and unique
  // in the final configuration.
  for (size_t i = 0; i < after.size(); i++)
  {
    if (containsClaim(before, after[i]))
      continue;
    if (!validPinForRole(cfg, after[i]))
      return ConfigUpdateResult::INVALID_PIN;
    for (size_t j = 0; j < after.size(); j++)
      if (i != j && after[i].pin == after[j].pin)
        return ConfigUpdateResult::PIN_CONFLICT;
  }
  return ConfigUpdateResult::OK;
}

bool pinHasRole(const std::vector<PinClaim> &claims, unsigned int pin, PinRole role)
{
  for (const auto &claim : claims)
    if (claim.pin == pin && claim.role == role)
      return true;
  return false;
}

bool pinAlreadyReleased(const std::vector<unsigned int> &released, unsigned int pin)
{
  for (auto item : released)
    if (item == pin)
      return true;
  return false;
}

void parkOutput(unsigned int pin, bool remainsAnInput)
{
  if (!remainsAnInput)
  {
    configPIN(pin, OUTPUT);
    writeToPIN(pin, 0);
  }
  configPIN(pin, INPUT);
}

void releaseChangedOutputs(ConfigOnofre &cfg,
                           const std::vector<FeaturePinPlan> &plans,
                           const std::vector<PinClaim> &before,
                           const std::vector<PinClaim> &after)
{
  std::vector<unsigned int> released;
  for (const auto &plan : plans)
  {
    if (plan.kind != FeatureKind::ACTUATOR)
      continue;
    for (size_t slot = 0; slot < plan.oldOutputs.size(); slot++)
    {
      const PinClaim oldClaim{&plan.id, plan.kind, SensorDriver::INVALID_SENSOR,
                              PinRole::OUTPUT_PIN, slot, plan.oldOutputs[slot]};
      if (containsClaim(after, oldClaim) ||
          pinHasUnchangedOutput(before, after, oldClaim.pin) ||
          !cfg.validOutputPin(oldClaim.pin) ||
          pinAlreadyReleased(released, oldClaim.pin))
        continue;
      const bool remainsAnInput = pinHasRole(after, oldClaim.pin, PinRole::INPUT_PIN);
      parkOutput(oldClaim.pin, remainsAnInput);
      released.push_back(oldClaim.pin);
    }
  }
}
} // namespace

ConfigUpdateResult ConfigOnofre::stageRestore(JsonObject &root)
{
  if (strcmp(root[F("format")] | "", "easyiot-backup") != 0 ||
      (root[F("version")] | 0u) != 1u ||
      !root[F("target")].is<JsonObject>() ||
      !root[F("configuration")].is<JsonObject>() ||
      !root[F("irrigation")].is<JsonObject>())
    return ConfigUpdateResult::INVALID_REQUEST;

  JsonObjectConst target = root[F("target")].as<JsonObjectConst>();
  if (strcmp(target[F("mcu")] | "", currentMcuName()) != 0)
    return ConfigUpdateResult::INVALID_REQUEST;

  JsonObjectConst submitted = root[F("configuration")].as<JsonObjectConst>();
  static constexpr const char *forbiddenCredentialFields[] = {
      "mqttPassword", "wifiSecret", "accessPointPassword", "apiPassword",
      "cloudIOPassword"};
  for (const char *field : forbiddenCredentialFields)
    if (!submitted[field].isUnbound())
      return ConfigUpdateResult::INVALID_REQUEST;

  const char *restoredNodeId = nullptr;
  const char *restoredMqttHost = nullptr;
  const char *restoredMqttUsername = nullptr;
  const char *restoredCloudIOUsername = nullptr;
  const char *restoredWifiSsid = nullptr;
  const char *restoredWifiIp = nullptr;
  const char *restoredWifiMask = nullptr;
  const char *restoredWifiGw = nullptr;
  const char *restoredApiUser = nullptr;
  if (!boundedString(submitted, "nodeId", sizeof(nodeId), restoredNodeId) ||
      !boundedString(submitted, "mqttIpDns", sizeof(mqttIpDns), restoredMqttHost) ||
      !boundedString(submitted, "mqttUsername", sizeof(mqttUsername), restoredMqttUsername) ||
      !boundedString(submitted, "cloudIOUsername", sizeof(cloudIOUsername),
                     restoredCloudIOUsername) ||
      !boundedString(submitted, "wifiSSID", sizeof(wifiSSID), restoredWifiSsid) ||
      !boundedString(submitted, "wifiIp", sizeof(wifiIp), restoredWifiIp) ||
      !boundedString(submitted, "wifiMask", sizeof(wifiMask), restoredWifiMask) ||
      !boundedString(submitted, "wifiGw", sizeof(wifiGw), restoredWifiGw) ||
      !boundedString(submitted, "apiUser", sizeof(apiUser), restoredApiUser))
    return ConfigUpdateResult::INVALID_REQUEST;

  JsonVariantConst templateValue = submitted[F("templateId")];
  JsonVariantConst mqttPortValue = submitted[F("mqttPort")];
  JsonVariantConst dhcpValue = submitted[F("dhcp")];
  JsonVariantConst featuresValue = submitted[F("features")];
  if (!templateValue.is<unsigned int>() ||
      (templateValue.as<unsigned int>() != static_cast<unsigned int>(Template::NO_TEMPLATE) &&
       (templateValue.as<unsigned int>() > static_cast<unsigned int>(Template::MOTOR) ||
        !templateAvailable(templateValue.as<int>()))) ||
      !mqttPortValue.is<unsigned int>() || mqttPortValue.as<unsigned int>() == 0 ||
      mqttPortValue.as<unsigned int>() > 65535u || !dhcpValue.is<bool>() ||
      !featuresValue.is<JsonArrayConst>() ||
      featuresValue.as<JsonArrayConst>().size() > maxRestoreFeatures)
    return ConfigUpdateResult::INVALID_REQUEST;

  JsonDocument transaction;
  transaction[F("format")] = F("easyiot-restore-transaction");
  transaction[F("version")] = 1;
  transaction[F("committed")] = false;
  transaction[F("hadConfig")] = LittleFS.exists(configFilenames::config);
  transaction[F("hadIrrigation")] = LittleFS.exists(configFilenames::irrigation);
  JsonObject restoredConfig = transaction[F("config")].to<JsonObject>();
  restoredConfig[F("templateId")] = templateValue.as<unsigned int>();
  restoredConfig[F("nodeId")] = restoredNodeId;
  restoredConfig[F("mqttIpDns")] = restoredMqttHost;
  restoredConfig[F("mqttPort")] = mqttPortValue.as<unsigned int>();
  restoredConfig[F("mqttUsername")] = restoredMqttUsername;
  if (mqttPassword[0])
    restoredConfig[F("mqttPassword")] = mqttPassword;
  restoredConfig[F("cloudIOUsername")] = restoredCloudIOUsername;
  if (cloudIOPassword[0])
    restoredConfig[F("cloudIOPassword")] = cloudIOPassword;
  restoredConfig[F("wifiSSID")] = restoredWifiSsid;
  if (wifiSecret[0])
    restoredConfig[F("wifiSecret")] = wifiSecret;
  restoredConfig[F("dhcp")] = dhcpValue.as<bool>();
  JsonVariantConst antennaValue = submitted[F("wifiAntenna")];
  if (!antennaValue.isUnbound())
  {
    if (!antennaValue.is<unsigned int>() || antennaValue.as<unsigned int>() > 2u)
      return ConfigUpdateResult::INVALID_REQUEST;
    restoredConfig[F("wifiAntenna")] = antennaValue.as<unsigned int>();
  }
  restoredConfig[F("wifiIp")] = restoredWifiIp;
  restoredConfig[F("wifiMask")] = restoredWifiMask;
  restoredConfig[F("wifiGw")] = restoredWifiGw;
  restoredConfig[F("accessPointPassword")] = accessPointPassword;
  restoredConfig[F("apiUser")] = restoredApiUser;
  if (panelauth::required(apiPassword))
    restoredConfig[F("apiPassword")] = apiPassword;

  // The transaction is written as it is built, one feature at a time, as
  // persist() writes the configuration: the backup being restored is already
  // in memory once, parsed, and a second whole copy of it did not fit an
  // ESP8266 with ten features. The bytes are those the whole document would
  // have serialized to. Nothing counts until commit(), so any refusal below
  // leaves no transaction behind and the configuration untouched.
  if (transaction.overflowed())
    return ConfigUpdateResult::PERSISTENCE_FAILED;
  AtomicJsonWriter writer(configFilenames::restore, configFilenames::restoreTemporary);
  {
    String head;
    if (serializeJson(transaction, head) == 0 || head.length() < 4 ||
        head.charAt(head.length() - 1) != '}' || head.charAt(head.length() - 2) != '}')
      return ConfigUpdateResult::PERSISTENCE_FAILED;
    // Reopened twice: the configuration's features go inside it, and the
    // irrigation after it, inside the transaction.
    head.remove(head.length() - 2);
    transaction.clear();
    if (!writer.begin() || !writer.text(head.c_str()) || !writer.text(",\"features\":["))
      return ConfigUpdateResult::PERSISTENCE_FAILED;
  }
  bool first = true;

  std::vector<FeaturePinPlan> plans;
  // Reserved: growing it doubles through a copy, and on an ESP8266 the copy of
  // the plans for ten features was the allocation that aborted a restore.
  plans.reserve(featuresValue.as<JsonArrayConst>().size());
  std::vector<String> keptIds;
  std::vector<String> valveIds;
  for (JsonVariantConst featureValue : featuresValue.as<JsonArrayConst>())
  {
    if (!featureValue.is<JsonObjectConst>())
      return ConfigUpdateResult::INVALID_REQUEST;
    JsonObjectConst feature = featureValue.as<JsonObjectConst>();
    const char *id = nullptr;
    const char *name = nullptr;
    if (!boundedString(feature, "id", sizeof(Actuator{}.uniqueId), id) || !id[0] ||
        !boundedString(feature, "name", sizeof(Actuator{}.name), name) || !name[0])
      return ConfigUpdateResult::INVALID_REQUEST;
    for (const auto &plan : plans)
      if (plan.id.equals(id))
        return ConfigUpdateResult::INVALID_REQUEST;
    for (const auto &keptId : keptIds)
      if (keptId.equals(id))
        return ConfigUpdateResult::INVALID_REQUEST;

    const String group = feature[F("group")] | "";
    JsonVariantConst driverValue = feature[F("driver")];
    const bool knownGroup = group.equals("ACTUATOR") || group.equals("SENSOR");
    if (group.isEmpty() || (knownGroup && !driverValue.is<unsigned int>()))
      return ConfigUpdateResult::INVALID_REQUEST;

    // A feature this build cannot run (a module left out of this image, a pin
    // this board lacks, a group a newer firmware wrote) is written back as it
    // was backed up, by the same test load() applies: it claims no pin and is
    // not validated here, load() keeps it out of the live graph and every save
    // carries it over, as with any stored feature. The same backup restored on
    // a build that has its module goes through the checks below and runs.
    if (!storedFeatureRuns(*this, feature))
    {
      if (!writer.text(first ? "" : ",") || !writer.value(feature))
        return ConfigUpdateResult::PERSISTENCE_FAILED;
      first = false;
      keptIds.push_back(id);
      continue;
    }

    FeaturePinPlan plan;
    plan.id = id;
    std::vector<unsigned int> pins;
    if (readPinArrayStrict(feature, "inputs", pins) != PinArrayRead::VALID ||
        pins.size() > 4)
      return ConfigUpdateResult::INVALID_REQUEST;
    plan.inputs = pins;

    JsonDocument item;
    JsonObject storedFeature = item.to<JsonObject>();
    storedFeature[F("group")] = group;
    storedFeature[F("id")] = id;
    storedFeature[F("name")] = name;

    if (group.equals("ACTUATOR"))
    {
      plan.kind = FeatureKind::ACTUATOR;
      plan.driver = static_cast<ActuatorDriver>(driverValue.as<unsigned int>());
      JsonVariantConst controlValue = feature[F("typeControl")];
      if (!supportedActuatorDriver(plan.driver) ||
          !controlValue.is<unsigned int>() ||
          (controlValue.as<unsigned int>() != ActuatorControlType::GPIO_OUTPUT &&
           controlValue.as<unsigned int>() != ActuatorControlType::VIRTUAL) ||
          readPinArrayStrict(feature, "outputs", pins) != PinArrayRead::VALID ||
          pins.size() > 2)
        return ConfigUpdateResult::INVALID_REQUEST;
      plan.outputs = pins;

      const bool dualCover = plan.driver == ActuatorDriver::COVER_DUAL_PUSH ||
                             plan.driver == ActuatorDriver::COVER_DUAL_LATCH;
      const bool singleCover = plan.driver == ActuatorDriver::COVER_SINGLE_PUSH;
      const bool garage = plan.driver == ActuatorDriver::GARAGE_PUSH;
      const bool virtualControl =
          controlValue.as<unsigned int>() == ActuatorControlType::VIRTUAL;
      const size_t expectedInputs = dualCover ? 2u : singleCover ? 1u : garage ? 2u : 1u;
      // A gate made in the panel's «Nova função» has one input (its sensor)
      // and, with a relay, one output; the template's has two of each.
      const bool panelGarage = garage && plan.inputs.size() == 1u &&
                               plan.outputs.size() == (virtualControl ? 0u : 1u);
      if ((!virtualControl && plan.outputs.size() != (dualCover || singleCover || garage ? 2u : 1u) && !panelGarage) ||
          (virtualControl && !plan.outputs.empty()) ||
          (plan.driver == ActuatorDriver::GARDEN_VALVE && plan.inputs.size() > 1) ||
          (plan.driver != ActuatorDriver::GARDEN_VALVE && plan.inputs.size() != expectedInputs && !panelGarage))
        return ConfigUpdateResult::PIN_COUNT_MISMATCH;

      JsonVariantConst upValue = feature[F("upCourseTime")];
      JsonVariantConst downValue = feature[F("downCourseTime")];
      JsonVariantConst autoOffValue = feature[F("autoOff")];
      JsonVariantConst stateValue = feature[F("state")];
      JsonVariantConst areaValue = feature[F("area")];
      JsonVariantConst lineValue = feature[F("line")];
      JsonVariantConst memberValue = feature[F("member")];
      JsonVariantConst invertedValue = feature[F("sensorInverted")];
      if (!invertedValue.isNull() && !invertedValue.is<bool>())
        return ConfigUpdateResult::INVALID_REQUEST;
      if (!upValue.is<unsigned long>() || !downValue.is<unsigned long>() ||
          !autoOffValue.is<unsigned long>() || !stateValue.is<unsigned int>() ||
          stateValue.as<unsigned int>() > ActuatorState::STOP ||
          !areaValue.is<unsigned int>() || areaValue.as<unsigned int>() > 255u ||
          !lineValue.is<unsigned int>() || lineValue.as<unsigned int>() > 255u ||
          !memberValue.is<unsigned int>() || memberValue.as<unsigned int>() > 255u)
        return ConfigUpdateResult::INVALID_REQUEST;

      storedFeature[F("driver")] = plan.driver;
      storedFeature[F("typeControl")] = controlValue.as<unsigned int>();
      storedFeature[F("upCourseTime")] = upValue.as<unsigned long>();
      storedFeature[F("downCourseTime")] = downValue.as<unsigned long>();
      storedFeature[F("area")] = areaValue.as<unsigned int>();
      storedFeature[F("line")] = lineValue.as<unsigned int>();
      storedFeature[F("member")] = memberValue.as<unsigned int>();
      storedFeature[F("autoOff")] = autoOffValue.as<unsigned long>();
      if (invertedValue.as<bool>())
        storedFeature[F("sensorInverted")] = true;
      storedFeature[F("state")] = plan.driver == ActuatorDriver::GARDEN_VALVE
                                   ? ActuatorState::OFF_OPEN
                                   : stateValue.as<unsigned int>();
      if (plan.driver == ActuatorDriver::GARDEN_VALVE)
        valveIds.push_back(id);
    }
    else if (group.equals("SENSOR"))
    {
      plan.kind = FeatureKind::SENSOR;
      plan.sensorDriver = static_cast<SensorDriver>(driverValue.as<unsigned int>());
      if (!Sensor::isSupportedOnCurrentTarget(plan.sensorDriver) ||
          plan.inputs.size() != Sensor::expectedInputCount(plan.sensorDriver))
        return ConfigUpdateResult::PIN_COUNT_MISMATCH;
      std::vector<unsigned int> fixedInputs;
      if (Sensor::fixedRuntimeInputs(plan.sensorDriver, fixedInputs) &&
          plan.inputs != fixedInputs)
      {
        // Same fold as a live save: the backup's array is descriptive. The
        // driver opens the fixed pair, and validPinForRole below checks that
        // pair, not the pins an older template wrote down.
        plan.inputs = fixedInputs;
      }
      JsonVariantConst addressValue = feature[F("hwAddress")];
      JsonVariantConst delayValue = feature[F("delayRead")];
      if (!addressValue.is<unsigned int>() || addressValue.as<unsigned int>() > 255u ||
          !delayValue.is<unsigned long>() || delayValue.as<unsigned long>() == 0)
        return ConfigUpdateResult::INVALID_REQUEST;
      storedFeature[F("driver")] = plan.sensorDriver;
      storedFeature[F("hwAddress")] = addressValue.as<unsigned int>();
      storedFeature[F("delayRead")] = delayValue.as<unsigned long>();
      if (plan.sensorDriver == SensorDriver::PIR || plan.sensorDriver == SensorDriver::LD2410 ||
          plan.sensorDriver == SensorDriver::LD2420 || plan.sensorDriver == SensorDriver::LD2412)
      {
        // Through a scratch sensor, so a restored backup is cleaned by the same
        // rules as a stored configuration: four ids at most, none repeated.
        Sensor scratch;
        scratch.driver = plan.sensorDriver;
        readMotionOutputs(feature[F("motionOutputs")], scratch);
        scratch.motionOffDelay = readMotionOffDelay(feature[F("motionOffDelay")], 0ul);
        writeMotionOutputs(scratch, storedFeature);
#ifdef ESP32
        // Same cleaning as a stored configuration; nothing written means untouched.
        readRadarSettings(feature, scratch);
        writeRadarSettings(scratch, storedFeature);
#endif
      }
#ifdef WITH_DEYE_SOLARMAN
      if (plan.sensorDriver == SensorDriver::DEYE_SOLARMAN)
      {
        // A backup always carries the logger; without a valid one the
        // restored feature could never read anything.
        deye::Settings deyeSettings;
        deye::defaultSettings(deyeSettings);
        if (!deye::readSettings(feature, deyeSettings))
          return ConfigUpdateResult::INVALID_REQUEST;
        deye::writeSettings(deyeSettings, storedFeature);
      }
#endif
#ifdef DEYE_BLE_SUPPORT
      if (plan.sensorDriver == SensorDriver::DEYE_BLE)
      {
        // Nothing is mandatory (no address means "scan"), but a present
        // field must be valid.
        deyeble::Settings bleSettings;
        deyeble::defaultSettings(bleSettings);
        if (!deyeble::readSettings(feature, bleSettings))
          return ConfigUpdateResult::INVALID_REQUEST;
        deyeble::writeSettings(bleSettings, storedFeature);
      }
#endif
    }
    else
    {
      return ConfigUpdateResult::INVALID_REQUEST;
    }

    JsonArray storedInputs = storedFeature[F("inputs")].to<JsonArray>();
    for (auto pin : plan.inputs)
      storedInputs.add(pin);
    if (plan.kind == FeatureKind::ACTUATOR)
    {
      JsonArray storedOutputs = storedFeature[F("outputs")].to<JsonArray>();
      for (auto pin : plan.outputs)
        storedOutputs.add(pin);
    }
    // An overflowed item fails value(), and with it the whole transaction.
    if (!writer.text(first ? "" : ",") || !writer.value(item))
      return ConfigUpdateResult::PERSISTENCE_FAILED;
    first = false;
    plans.push_back(plan);
  }

  {
    std::vector<PinClaim> claims;
    for (const auto &plan : plans)
      addClaims(plan, true, claims);
    for (size_t i = 0; i < claims.size(); i++)
    {
      if (!validPinForRole(*this, claims[i]))
        return ConfigUpdateResult::INVALID_PIN;
      for (size_t j = i + 1; j < claims.size(); j++)
        if (claims[i].pin == claims[j].pin &&
            !restoreClaimsMayShare(claims[i], claims[j]))
          return ConfigUpdateResult::PIN_CONFLICT;
    }
  }
  // The pins are checked and the features written: the plans are done with,
  // and the irrigation below needs the memory more on an ESP8266.
  std::vector<FeaturePinPlan>().swap(plans);
  std::vector<String>().swap(keptIds);

  JsonObjectConst submittedIrrigation = root[F("irrigation")].as<JsonObjectConst>();
  JsonVariantConst irrEnabled = submittedIrrigation[F("enabled")];
  JsonVariantConst skipOnRain = submittedIrrigation[F("skipOnRain")];
  JsonVariantConst programsValue = submittedIrrigation[F("programs")];
  if (!irrEnabled.is<bool>() || !skipOnRain.is<bool>() ||
      !programsValue.is<JsonArrayConst>() ||
      programsValue.as<JsonArrayConst>().size() > maxRestorePrograms)
    return ConfigUpdateResult::INVALID_REQUEST;

  // A backup carries the concurrency limit; one taken before the setting existed
  // does not. Restoring must not quietly put the installation back to one zone —
  // the whole point of a restore is that nothing else changes — so an absent
  // value keeps what this device is set to.
  JsonVariantConst submittedMaxZones = submittedIrrigation[F("maxConcurrentZones")];
  uint8_t restoredMaxZones = irrigation.openZoneLimit();
  if (!submittedMaxZones.isNull())
  {
    if (!submittedMaxZones.is<unsigned int>())
      return ConfigUpdateResult::INVALID_REQUEST;
    const unsigned int wantedMaxZones = submittedMaxZones.as<unsigned int>();
    if (wantedMaxZones < 1u || wantedMaxZones > kMaxConcurrentZones)
      return ConfigUpdateResult::INVALID_REQUEST;
    restoredMaxZones = static_cast<uint8_t>(wantedMaxZones);
  }

  JsonDocument irrigationDocument;
  JsonObject restoredIrrigation = irrigationDocument.to<JsonObject>();
  restoredIrrigation[F("enabled")] = irrEnabled.as<bool>();
  restoredIrrigation[F("skipOnRain")] = skipOnRain.as<bool>();
  restoredIrrigation[F("maxConcurrentZones")] = restoredMaxZones;
  JsonArray storedPrograms = restoredIrrigation[F("programs")].to<JsonArray>();
  std::vector<unsigned int> programIds;
  for (JsonVariantConst programValue : programsValue.as<JsonArrayConst>())
  {
    if (!programValue.is<JsonObjectConst>())
      return ConfigUpdateResult::INVALID_REQUEST;
    JsonObjectConst program = programValue.as<JsonObjectConst>();
    JsonVariantConst idValue = program[F("id")];
    JsonVariantConst enabledValue = program[F("enabled")];
    JsonVariantConst startValue = program[F("startMinute")];
    JsonVariantConst weekdaysValue = program[F("weekdays")];
    JsonVariantConst zonesValue = program[F("zones")];
    if (!idValue.is<unsigned int>() || idValue.as<unsigned int>() == 0 ||
        idValue.as<unsigned int>() > 255u || !enabledValue.is<bool>() ||
        !startValue.is<unsigned int>() || startValue.as<unsigned int>() > 1439u ||
        !weekdaysValue.is<unsigned int>() || weekdaysValue.as<unsigned int>() > 0x7fu ||
        !zonesValue.is<JsonArrayConst>())
      return ConfigUpdateResult::INVALID_REQUEST;
    for (auto priorId : programIds)
      if (priorId == idValue.as<unsigned int>())
        return ConfigUpdateResult::INVALID_REQUEST;
    programIds.push_back(idValue.as<unsigned int>());

    JsonObject storedProgram = storedPrograms.add<JsonObject>();
    storedProgram[F("id")] = idValue.as<unsigned int>();
    storedProgram[F("enabled")] = enabledValue.as<bool>();
    storedProgram[F("startMinute")] = startValue.as<unsigned int>();
    storedProgram[F("weekdays")] = weekdaysValue.as<unsigned int>();
    JsonArray storedZones = storedProgram[F("zones")].to<JsonArray>();
    std::vector<String> seenZones;
    for (JsonVariantConst zoneValue : zonesValue.as<JsonArrayConst>())
    {
      if (!zoneValue.is<JsonObjectConst>())
        return ConfigUpdateResult::INVALID_REQUEST;
      JsonObjectConst zone = zoneValue.as<JsonObjectConst>();
      const char *zoneId = nullptr;
      JsonVariantConst minutesValue = zone[F("minutes")];
      if (!boundedString(zone, "uniqueId", sizeof(IrrigationZone{}.uniqueId), zoneId) ||
          !zoneId[0] || !minutesValue.is<unsigned int>() ||
          minutesValue.as<unsigned int>() == 0 ||
          minutesValue.as<unsigned int>() > maxRestoreZoneMinutes)
        return ConfigUpdateResult::INVALID_REQUEST;
      bool knownValve = false;
      for (const auto &valveId : valveIds)
        knownValve = knownValve || valveId.equals(zoneId);
      for (const auto &seen : seenZones)
        if (seen.equals(zoneId))
          return ConfigUpdateResult::INVALID_REQUEST;
      if (!knownValve)
        return ConfigUpdateResult::INVALID_REQUEST;
      seenZones.push_back(zoneId);
      JsonObject storedZone = storedZones.add<JsonObject>();
      storedZone[F("uniqueId")] = zoneId;
      storedZone[F("minutes")] = minutesValue.as<unsigned int>();
    }
  }

  // The features close, then the configuration; the irrigation follows it
  // inside the transaction, which closes last.
  char irrigationKey[16];
  strncpy_P(irrigationKey, PSTR(",\"irrigation\":"), sizeof(irrigationKey) - 1);
  irrigationKey[sizeof(irrigationKey) - 1] = '\0';
  if (!writer.text("]}") || !writer.text(irrigationKey) ||
      !writer.value(irrigationDocument) || !writer.text("}") || !writer.commit())
    return ConfigUpdateResult::PERSISTENCE_FAILED;
  return ConfigUpdateResult::OK;
}

ConfigUpdateResult ConfigOnofre::update(JsonObject &root, JsonVariant &responseRoot)
{
  if (root.isNull() || !validateConfigScalarTypes(root))
    return ConfigUpdateResult::INVALID_REQUEST;

  // The legacy restore path is intentionally unreachable. It bypasses the pin
  // preflight, drops sensors, regenerates IDs and cannot restore the credentials
  // omitted by GET /config. Keep the old parser only as migration reference
  // until a versioned candidate/rollback design replaces it.
  JsonVariantConst backupValue = root[F("backup")];
  if (!backupValue.isUnbound() && backupValue.as<bool>())
    return ConfigUpdateResult::INVALID_REQUEST;
  // Protecting the panel needs a password to ask for: refused before anything
  // changes, not saved as a protection that asks for nothing.
  {
    JsonVariantConst apiAuthValue = root[F("apiAuth")];
    JsonVariantConst apiPasswordValue = root[F("apiPassword")];
    if (!panelauth::updateAcceptable(
            apiPassword, !apiAuthValue.isUnbound(), apiAuthValue.as<bool>(),
            apiPasswordValue.isUnbound() ? nullptr : apiPasswordValue.as<const char *>(),
            constantsConfig::PW_HIDE))
      return ConfigUpdateResult::INVALID_REQUEST;
  }
  if (!tryBeginConfigUpdate())
    return ConfigUpdateResult::BUSY;

  // PubSubClient keeps a pointer to the configured broker string and an
  // established session does not automatically reconnect when credentials
  // change. Remember the previous values while this exclusive lease is held;
  // if any differ after the validated apply, disconnect and reconfigure the
  // synchronous client before releasing the lease.
  char previousMqttHost[sizeof(mqttIpDns)] = {};
  char previousMqttUsername[sizeof(mqttUsername)] = {};
  char previousMqttPassword[sizeof(mqttPassword)] = {};
  strlcpy(previousMqttHost, mqttIpDns, sizeof(previousMqttHost));
  strlcpy(previousMqttUsername, mqttUsername, sizeof(previousMqttUsername));
  strlcpy(previousMqttPassword, mqttPassword, sizeof(previousMqttPassword));
  const int previousMqttPort = mqttPort;

  // Network identity and addressing are consumed by Wi-Fi, mDNS and MQTT
  // outside this request. Reboot after the response whenever those persisted
  // values change so the live services cannot keep using an old snapshot.
  char previousNodeId[sizeof(nodeId)] = {};
  char previousWifiSSID[sizeof(wifiSSID)] = {};
  char previousWifiSecret[sizeof(wifiSecret)] = {};
  char previousWifiIp[sizeof(wifiIp)] = {};
  char previousWifiMask[sizeof(wifiMask)] = {};
  char previousWifiGw[sizeof(wifiGw)] = {};
  char previousAccessPointPassword[sizeof(accessPointPassword)] = {};
  char previousApiUser[sizeof(apiUser)] = {};
  char previousApiPassword[sizeof(apiPassword)] = {};
  strlcpy(previousNodeId, nodeId, sizeof(previousNodeId));
  strlcpy(previousWifiSSID, wifiSSID, sizeof(previousWifiSSID));
  strlcpy(previousWifiSecret, wifiSecret, sizeof(previousWifiSecret));
  strlcpy(previousWifiIp, wifiIp, sizeof(previousWifiIp));
  strlcpy(previousWifiMask, wifiMask, sizeof(previousWifiMask));
  strlcpy(previousWifiGw, wifiGw, sizeof(previousWifiGw));
  strlcpy(previousAccessPointPassword, accessPointPassword,
          sizeof(previousAccessPointPassword));
  strlcpy(previousApiUser, apiUser, sizeof(previousApiUser));
  strlcpy(previousApiPassword, apiPassword, sizeof(previousApiPassword));
  const bool previousDhcp = dhcp;
  const uint8_t previousAntenna = wifiAntenna;

  const bool restore = false;
  std::vector<FeaturePinPlan> pinPlans;
  std::vector<PinClaim> oldClaims;
  std::vector<PinClaim> newClaims;
  if (!restore)
  {
    const ConfigUpdateResult result = preparePinUpdate(*this, root, pinPlans,
                                                       oldClaims, newClaims);
    if (result != ConfigUpdateResult::OK)
    {
      endConfigUpdate();
      return result;
    }
#ifdef ESP32C6
    // Turning the antenna on takes GPIO3/14 from whatever feature holds them:
    // refuse it rather than drive a relay or sensor line as an RF switch.
    JsonVariantConst requestedAntenna = root["wifiAntenna"];
    const unsigned int nextAntenna = requestedAntenna.isUnbound()
                                         ? wifiAntenna
                                         : requestedAntenna.as<unsigned int>();
    if (nextAntenna != 0)
      for (const auto &claim : newClaims)
        if (claim.pin == XiaoC6Antenna::RF_SWITCH_ENABLE ||
            claim.pin == XiaoC6Antenna::ANTENNA_SELECT)
        {
          endConfigUpdate();
          return ConfigUpdateResult::PIN_CONFLICT;
        }
#endif


    bool deactivateActuators = false;
    for (const auto &plan : pinPlans)
      if (plan.kind == FeatureKind::ACTUATOR &&
          (plan.removed || plan.restartRequired))
      {
        deactivateActuators = true;
        break;
      }

    // A running irrigation cycle must close its valve while the old actuator
    // map is still live. Then make removed/restart-pending actuators inert;
    // covers synchronously halt both relays before any GPIO ownership changes.
    if (deactivateActuators && irrigation.isRunning())
      irrigation.stop();
#ifdef WITH_ACTUATORS
    for (const auto &plan : pinPlans)
    {
      if (plan.kind != FeatureKind::ACTUATOR ||
          (!plan.removed && !plan.restartRequired))
        continue;
      auto actuator = std::find_if(actuatores.begin(), actuatores.end(),
                                   [&plan](const Actuator &item)
                                   { return plan.id.equals(item.uniqueId); });
      if (actuator != actuatores.end())
        actuator->deactivateForConfigUpdate();
    }
#endif
    for (const auto &plan : pinPlans)
    {
      if (plan.kind != FeatureKind::SENSOR || plan.removed ||
          !plan.restartRequired)
        continue;
      auto sensor = std::find_if(sensors.begin(), sensors.end(),
                                 [&plan](const Sensor &item)
                                 { return plan.id.equals(item.uniqueId); });
      if (sensor != sensors.end())
        sensor->deactivateForConfigUpdate();
    }

    // Finish every hand-off before any feature is erased or configured on its
    // new pins. Inputs and shared buses are never driven LOW here.
    releaseChangedOutputs(*this, pinPlans, oldClaims, newClaims);
  }

  if (restore)
  {
    actuatores.clear();
    sensors.clear();
  }
  JsonVariantConst dhcpValue = root[F("dhcp")];
  if (!dhcpValue.isUnbound())
    dhcp = dhcpValue.as<bool>();
  JsonVariantConst antennaValue = root[F("wifiAntenna")];
  if (!antennaValue.isUnbound())
    wifiAntenna = static_cast<uint8_t>(antennaValue.as<unsigned int>());

  JsonVariantConst mqttPasswordValue = root[F("mqttPassword")];
  if (!mqttPasswordValue.isUnbound() &&
      strcmp(mqttPasswordValue.as<const char *>(), constantsConfig::PW_HIDE) != 0)
  {
    strlcpy(mqttPassword, mqttPasswordValue.as<const char *>(), sizeof(mqttPassword));
#ifdef DEBUG_ONOFRE
    Log.notice("%s Mqtt Password changed." CR, tags::config);
#endif
  }

  JsonVariantConst wifiSecretValue = root[F("wifiSecret")];
  if (!wifiSecretValue.isUnbound() &&
      strcmp(wifiSecretValue.as<const char *>(), constantsConfig::PW_HIDE) != 0)
  {
    strlcpy(wifiSecret, wifiSecretValue.as<const char *>(), sizeof(wifiSecret));
#ifdef DEBUG_ONOFRE
    Log.notice("%s Wifi Password changed." CR, tags::config);
#endif
  }

  JsonVariantConst accessPointPasswordValue = root[F("accessPointPassword")];
  if (!accessPointPasswordValue.isUnbound() &&
      strcmp(accessPointPasswordValue.as<const char *>(), constantsConfig::PW_HIDE) != 0)
  {
    strlcpy(accessPointPassword, accessPointPasswordValue.as<const char *>(),
            sizeof(accessPointPassword));
#ifdef DEBUG_ONOFRE
    Log.notice("%s Access Point Password changed." CR, tags::config);
#endif
  }

  JsonVariantConst apiPasswordValue = root[F("apiPassword")];
  JsonVariantConst apiAuthValue = root[F("apiAuth")];
  {
    // apiAuth false opens the panel; a new password protects it (PanelAuth.h).
    const char *nextApiPassword = panelauth::afterUpdate(
        apiPassword, !apiAuthValue.isUnbound(), apiAuthValue.as<bool>(),
        apiPasswordValue.isUnbound() ? nullptr : apiPasswordValue.as<const char *>(),
        constantsConfig::PW_HIDE);
    if (nextApiPassword != apiPassword)
    {
      strlcpy(apiPassword, nextApiPassword, sizeof(apiPassword));
#ifdef DEBUG_ONOFRE
      Log.notice("%s Api Password changed." CR, tags::config);
#endif
    }
  }

  JsonVariantConst nodeIdValue = root[F("nodeId")];
  if (!nodeIdValue.isUnbound())
  {
    String normalizedName = nodeIdValue.as<const char *>();
    normalize(normalizedName);
    if (normalizedName.isEmpty())
      normalizedName = chipId;
    strlcpy(nodeId, normalizedName.c_str(), sizeof(nodeId));
  }
  JsonVariantConst mqttHostValue = root[F("mqttIpDns")];
  if (!mqttHostValue.isUnbound())
    strlcpy(mqttIpDns, mqttHostValue.as<const char *>(), sizeof(mqttIpDns));
  JsonVariantConst mqttPortValue = root[F("mqttPort")];
  if (!mqttPortValue.isUnbound())
    mqttPort = mqttPortValue.as<unsigned int>();
  JsonVariantConst mqttUsernameValue = root[F("mqttUsername")];
  if (!mqttUsernameValue.isUnbound())
    strlcpy(mqttUsername, mqttUsernameValue.as<const char *>(), sizeof(mqttUsername));
  JsonVariantConst wifiSsidValue = root[F("wifiSSID")];
  if (!wifiSsidValue.isUnbound())
    strlcpy(wifiSSID, wifiSsidValue.as<const char *>(), sizeof(wifiSSID));
  JsonVariantConst wifiIpValue = root[F("wifiIp")];
  if (!dhcp && !wifiIpValue.isUnbound())
    strlcpy(wifiIp, wifiIpValue.as<const char *>(), sizeof(wifiIp));
  JsonVariantConst wifiMaskValue = root[F("wifiMask")];
  if (!dhcp && !wifiMaskValue.isUnbound())
    strlcpy(wifiMask, wifiMaskValue.as<const char *>(), sizeof(wifiMask));
  JsonVariantConst wifiGwValue = root[F("wifiGw")];
  if (!dhcp && !wifiGwValue.isUnbound())
    strlcpy(wifiGw, wifiGwValue.as<const char *>(), sizeof(wifiGw));
  JsonVariantConst apiUserValue = root[F("apiUser")];
  if (!apiUserValue.isUnbound())
    strlcpy(apiUser, apiUserValue.as<const char *>(), sizeof(apiUser));
  JsonArray featuresToRemove = root[F("featuresToRemove")];
  // Ids for persist() too: a feature this build cannot run is not in memory,
  // only in the file, and this is the one request allowed to drop it.
  std::vector<String> forget;
  for (String id : featuresToRemove)
  {
    forget.push_back(id);
#ifdef WITH_ACTUATORS
    auto match = std::find_if(actuatores.begin(), actuatores.end(), [id](const Actuator &item)
                              { return id.equals(item.uniqueId); });
    if (match != actuatores.end())
    {
      removeFromHomeAssistant("light", id);
      removeFromHomeAssistant("switch", id);
      removeFromHomeAssistant("cover", id);
      actuatores.erase(match);
    }
    else
#endif
    {
      auto match = std::find_if(sensors.begin(), sensors.end(), [id](const Sensor &item)
                                { return id.equals(item.uniqueId); });
      if (match != sensors.end())
      {
        removeFromHomeAssistant("binary_sensor", id.c_str());
        removeFromHomeAssistant("sensor", id.c_str());
#ifdef WITH_TANK_LEVEL
        if (match->isLevelMeter())
          removeFromHomeAssistant("sensor", String(F("level")) + id);
#endif
#ifdef WITH_DEYE_SOLARMAN
        if (match->driver == SensorDriver::DEYE_SOLARMAN
#ifdef DEYE_BLE_SUPPORT
            || match->driver == SensorDriver::DEYE_BLE
#endif
        )
          removeDeyeFromHomeAssistant(*match);
#endif
        sensors.erase(match);
      }
    }
  }
  JsonArray features = root[F("features")];
  int counter = 0;
  bool restartRequired = false;
  for (auto feature : features)
  {
    counter++;
    String id = feature[F("id")] | "";
    if (String("ACTUATOR").equals(feature[F("group")] | ""))
    {
      if (restore)
      {
#ifdef WITH_ACTUATORS
        Actuator actuator;
        if (strlen(feature[F("name")] | I18N::NO_NAME) > 0)
          strlcpy(actuator.name, feature[F("name")] | I18N::NO_NAME, sizeof(actuator.name));
        actuator.driver = actuator.findDriverFromName(feature[F("driver")] | "INVALID");
        String idStr;
        generateId(idStr, actuator.name, actuator.driver, counter, sizeof(actuator.uniqueId));
        strlcpy(actuator.uniqueId, idStr.c_str(), sizeof(actuator.uniqueId));
        actuator.upCourseTime = feature[F("upCourseTime")] | constantsConfig::SHUTTER_DEFAULT_COURSE_TIME_SECONS;
        actuator.downCourseTime = feature[F("downCourseTime")] | constantsConfig::SHUTTER_DEFAULT_COURSE_TIME_SECONS;
        actuator.typeControl = feature[F("typeControl")] | ActuatorControlType::VIRTUAL;
        actuator.knxAddress[0] = feature[F("area")] | 0;
        actuator.knxAddress[1] = feature[F("line")] | 0;
        actuator.knxAddress[2] = feature[F("member")] | 0;
        actuator.autoOff = feature[F("autoOff")] | 0ul;
        actuator.sensorInverted = feature[F("sensorInverted")] | false;
        actuator.state = feature[F("state")] | 0;
        JsonArray inputsJson = feature[F("inputs")];
        for (auto in : inputsJson)
        {
          actuator.inputs.push_back(in | 0u);
        }
        JsonArray outputsJson = feature[F("outputs")];
        for (auto out : outputsJson)
        {
          actuator.outputs.push_back(out | 0u);
        }
        actuator.setup();
        actuatores.push_back(actuator);
#endif
      }
      else
      {
#ifdef WITH_ACTUATORS
        auto match = std::find_if(actuatores.begin(), actuatores.end(), [id](const Actuator &item)
                                  { return id.equals(item.uniqueId); });
        if (match != actuatores.end())
        {
          Actuator &actuator = *match;
          FeaturePinPlan *plan = findPlan(pinPlans, id, FeatureKind::ACTUATOR);
          if (plan == nullptr)
            continue;

          const ActuatorDriver oldDriver = actuator.driver;
          const std::vector<unsigned int> oldInputs = actuator.inputs;
          const unsigned long nextUpCourseTime = feature[F("upCourseTime")] | actuator.upCourseTime;
          const unsigned long nextDownCourseTime = feature[F("downCourseTime")] | actuator.downCourseTime;
          const uint8_t nextKnxArea = feature[F("area")] | actuator.knxAddress[0];
          const uint8_t nextKnxLine = feature[F("line")] | actuator.knxAddress[1];
          const uint8_t nextKnxMember = feature[F("member")] | actuator.knxAddress[2];

          const bool driverChanged = oldDriver != plan->driver;
          const bool inputsChanged = oldInputs != plan->inputs;
          const bool restartRequiredForActuator = plan->restartRequired;

          if (strlen(feature[F("name")] | I18N::NO_NAME) > 0)
            strlcpy(actuator.name, feature[F("name")] | I18N::NO_NAME, sizeof(actuator.name));
          actuator.driver = plan->driver;
          actuator.upCourseTime = nextUpCourseTime;
          actuator.downCourseTime = nextDownCourseTime;
          actuator.knxAddress[0] = nextKnxArea;
          actuator.knxAddress[1] = nextKnxLine;
          actuator.knxAddress[2] = nextKnxMember;
          actuator.autoOff = feature[F("autoOff")] | actuator.autoOff;
          // Absent means "leave it alone": an app that does not know the field
          // must not turn a gate's inversion off.
          const bool oldInverted = actuator.sensorInverted;
          JsonVariantConst invertedValue = feature[F("sensorInverted")];
          if (invertedValue.is<bool>())
            actuator.sensorInverted = invertedValue.as<bool>();
          const bool gateSensorFlipped = actuator.isGarage() && oldInverted != actuator.sensorInverted;
          if (plan->inputsProvided)
            actuator.inputs = plan->inputs;
          if (plan->outputsProvided)
          {
            const ActuatorControlType nextControl = nextControlType(actuator, *plan);
            // A relay feature turned virtual is no longer offered to Home
            // Assistant (createHaSwitch() skips virtual ones): take it away.
            if (actuator.typeControl == ActuatorControlType::GPIO_OUTPUT &&
                nextControl == ActuatorControlType::VIRTUAL)
            {
              removeFromHomeAssistant("light", id);
              removeFromHomeAssistant("switch", id);
              removeFromHomeAssistant("cover", id);
            }
            actuator.typeControl = nextControl;
            actuator.outputs = plan->outputs;
          }

          if (restartRequiredForActuator)
          {
            // Output, shutter-course and KNX changes need full hardware setup.
            // Re-running setup inside the request can pulse relays, duplicate
            // KNX callbacks and leak the current shutter controller. Keep the
            // feature inert until the controlled restart rebuilds everything.
            restartRequired = true;
          }
          else if (inputsChanged || driverChanged || gateSensorFlipped)
          {
            actuator.rebuildInputHandlers();
            // A gate read the other way round is re-read at once and reported,
            // so the apps and Home Assistant flip now, not at its next move.
            if (gateSensorFlipped)
              actuator.notifyState(StateOrigin::INTERNAL);
          }
        }
#endif
      }
    }
    if (String("SENSOR").equals(feature[F("group")] | ""))
    {
      if (restore)
      {
      }
      else
      {
        auto match = std::find_if(sensors.begin(), sensors.end(), [id](const Sensor &item)
                                  { return id.equals(item.uniqueId); });
        if (match != sensors.end())
        {
          Sensor &sensor = *match;
          if (strlen(feature[F("name")] | I18N::NO_NAME) > 0)
            strlcpy(sensor.name, feature[F("name")] | I18N::NO_NAME, sizeof(sensor.name));

          // Absent means "leave it alone", as for every optional field: an app
          // that does not know the automation must not wipe it on a rename.
          if (sensor.isPresenceDriver())
          {
            JsonVariantConst outputs = feature[F("motionOutputs")];
            if (outputs.is<JsonArrayConst>())
            {
              readMotionOutputs(outputs, sensor);
              // A new list starts from scratch: what the old one had switched on
              // is no longer this automation's to switch off.
              sensor.motionHold = motion::Hold();
            }
            sensor.motionOffDelay = readMotionOffDelay(feature[F("motionOffDelay")], sensor.motionOffDelay);
          }
#ifdef ESP32
          // Absent fields leave the radar's settings alone; a change is applied
          // by the loop, which writes only what the radar does not already have.
          if (readRadarSettings(feature, sensor))
            sensor.requestRadarSync();
#endif

          // A water totaliser is set by hand from the meter's own dial, so it is one
          // of the very few live values a configuration save is allowed to overwrite.
          // Absent means "leave it alone": a panel or app that does not know the
          // field must not reset somebody's meter reading to zero.
          if (sensor.driver == SensorDriver::LDC1612)
          {
            JsonVariantConst liters = feature[F("waterLiters")];
            if (liters.is<double>() || liters.is<unsigned int>())
            {
              const double value = liters.as<double>();
              if (value >= 0.0)
                sensor.waterLiters = value;
            }
            JsonVariantConst perTurn = feature[F("litersPerTurn")];
            if (perTurn.is<double>() || perTurn.is<unsigned int>())
            {
              const double value = perTurn.as<double>();
              if (value > 0.0)
                sensor.litersPerTurn = value;
            }
          }

#ifdef WITH_TANK_LEVEL
          // The tank's two distances and whether it is a tank at all. Absent
          // leaves them alone (an app that does not know them must not wipe
          // them); 0 or anything out of range clears a distance, which takes
          // the percentage away; a mode other than TANK or DISTANCE is ignored.
          if (sensor.isLevelMeter())
          {
            const bool wasShown = sensor.levelShown();
            const levelmeter::Mode modeBefore = sensor.levelMode;
            const float emptyBefore = sensor.levelEmptyCm;
            const float fullBefore = sensor.levelFullCm;
            levelmeter::parseMode(feature[F("levelMode")] | "", sensor.levelMode);
            JsonVariantConst emptyCm = feature[F("levelEmptyCm")];
            if (emptyCm.is<float>() || emptyCm.is<int>())
              sensor.levelEmptyCm = levelmeter::sanitize(emptyCm.as<float>());
            JsonVariantConst fullCm = feature[F("levelFullCm")];
            if (fullCm.is<float>() || fullCm.is<int>())
              sensor.levelFullCm = levelmeter::sanitize(fullCm.as<float>());
            // Home Assistant gets the percentage entity when the tank is set up
            // and loses it when it no longer is.
            if (wasShown != sensor.levelShown() || modeBefore != sensor.levelMode ||
                emptyBefore != sensor.levelEmptyCm || fullBefore != sensor.levelFullCm)
            {
              addToHomeAssistant(sensor);
              // The cloud and the apps show the sensor by its mode: tell them.
              requestCloudIOSync();
            }
          }
#endif

#ifdef WITH_DEYE_SOLARMAN
          if (sensor.driver == SensorDriver::DEYE_SOLARMAN)
          {
            // Already validated in preparePinUpdate(). A changed logger is
            // polled right away instead of after the old interval or backoff.
            deye::Settings before;
            deye::settingsOf(sensor, before);
            deye::Settings next = before;
            if (deye::readSettings(feature, next) &&
                (strcmp(before.host, next.host) != 0 ||
                 before.loggerSerial != next.loggerSerial ||
                 before.model != next.model || before.slaveId != next.slaveId ||
                 before.delayRead != next.delayRead))
            {
              deye::applySettings(next, sensor);
              sensor.clearError();
              sensor.lastRead = 0;
            }
          }
#endif
#ifdef DEYE_BLE_SUPPORT
          if (sensor.driver == SensorDriver::DEYE_BLE)
          {
            // Validated in preparePinUpdate(); a change is polled right away.
            deyeble::Settings before;
            deyeble::settingsOf(sensor, before);
            deyeble::Settings next = before;
            if (deyeble::readSettings(feature, next) &&
                !deyeble::sameSettings(before, next))
            {
              deyeble::applySettings(next, sensor);
              sensor.clearError();
              sensor.lastRead = 0;
            }
          }
#endif
          FeaturePinPlan *plan = findPlan(pinPlans, id, FeatureKind::SENSOR);
          if (plan != nullptr && plan->inputsProvided)
          {
            sensor.inputs = plan->inputs;
            if (plan->restartRequired)
              restartRequired = true;
          }
        }
      }
    }
  }
  const bool mqttChanged = previousMqttPort != mqttPort ||
                           strcmp(previousMqttHost, mqttIpDns) != 0 ||
                           strcmp(previousMqttUsername, mqttUsername) != 0 ||
                           strcmp(previousMqttPassword, mqttPassword) != 0;
  if (mqttChanged)
    setupMQTT(true);
  // The antenna is set before the radio starts, so switching it is a network
  // change like any other: it takes a restart.
  const bool networkChanged = previousDhcp != dhcp ||
                              previousAntenna != wifiAntenna ||
                              strcmp(previousNodeId, nodeId) != 0 ||
                              strcmp(previousWifiSSID, wifiSSID) != 0 ||
                              strcmp(previousWifiSecret, wifiSecret) != 0 ||
                              strcmp(previousWifiIp, wifiIp) != 0 ||
                              strcmp(previousWifiMask, wifiMask) != 0 ||
                              strcmp(previousWifiGw, wifiGw) != 0 ||
                              strcmp(previousAccessPointPassword,
                                     accessPointPassword) != 0;
  const bool apiCredentialsChanged =
      strcmp(previousApiUser, apiUser) != 0 ||
      strcmp(previousApiPassword, apiPassword) != 0;
  if (networkChanged || apiCredentialsChanged)
  {
    restartRequired = true;
  }
  // Every plan has been applied. persist() needs the memory more than anything
  // still in scope: on an ESP8266 with ten features the plans and claims held
  // about 3 KB through the whole write, which then failed for want of it.
  std::vector<FeaturePinPlan>().swap(pinPlans);
  std::vector<PinClaim>().swap(oldClaims);
  std::vector<PinClaim>().swap(newClaims);
  root.clear();
  if (!persist(&forget))
  {
    // The previous atomic file is still authoritative, but the live graph has
    // already changed. Transfer ownership of the feature lease to a controlled
    // response-after-disconnect restart so no loop can act on an undurable map.
    responseRoot[F("restartRequired")] = true;
    return ConfigUpdateResult::PERSISTENCE_FAILED;
  }
#ifdef ESP32
  json(responseRoot, true);
#else
  // An ESP8266 cannot hold the saved configuration twice — once in the request
  // still being handled, once in the reply — with a dozen features. The panel
  // reads it back with GET /config once this request has released its memory.
  responseRoot[F("result")] = static_cast<int>(ConfigUpdateResult::OK);
#endif
  if (restartRequired)
    responseRoot[F("restartRequired")] = true;
  endConfigUpdate();
  return ConfigUpdateResult::OK;
}

void ConfigOnofre::json(JsonVariant &root, bool allFields)
{
  root[F("templateId")] = templateId;
  root[F("nodeId")] = nodeId;
  root[F("chipId")] = chipId;
  root[F("mqttIpDns")] = mqttIpDns;
  root[F("mqttPort")] = mqttPort;
  root[F("mqttUsername")] = mqttUsername;
  root[F("apiUser")] = apiUser;
  root[F("wifiSSID")] = wifiSSID;
  root[F("dhcp")] = dhcp;
  // DYNAMIC VALUES
  if (allFields)
  {
    // Recovery needs an exact hardware family. The historical `mcu` field is
    // also an OTA folder selector and reports C3 as ESP32, so do not overload it.
    root[F("backupVariant")] = currentMcuName();
    // Whether the panel asks for a password; never the password itself. The
    // panel only: the cloud sync (allFields false) is unchanged.
    root[F("apiAuth")] = panelauth::required(apiPassword);
#if defined(ESP32C6) && !defined(UNIT_C6L)
    // Only C6 builds can drive the XIAO's RF switch, so only they offer it.
    // Not the Unit C6L: its GPIO3 is the I/O expander's interrupt line.
    root["antennaSwitch"] = true;
    root["wifiAntenna"] = wifiAntenna;
#endif
    root[F("mqttConnected")] = mqttConnected();
    // Expose configuration state without returning CloudIO credentials to the
    // browser. The panel cannot inspect the deliberately omitted username.
    root[F("cloudConfigured")] = cloudIOUsername[0] != '\0';
    // Credentials present is not the same as a working link: a device can be
    // adopted and still be offline. The panel needs to tell those apart.
    root[F("cloudConnected")] = cloudIOConnected();
    // Shown so the panel can say why a schedule is not running: without a clock
    // the device deliberately refuses to water rather than guess the hour.
    root[F("clockSynced")] = clockSynced();
    root[F("clockNow")] = clockNowIso();
    // So the panel can follow an update it asked for instead of guessing.
    otaStatusJson(root);
    // Diagnostics for the local panel. Deliberately not sent to the cloud sync,
    // which has no use for them and is posted far more often.
    root[F("freeHeap")] = ESP.getFreeHeap();
#ifdef ESP32
    // Bytes of the features task's stack never used, and panel events dropped
    // (queue full, or no memory to send them) since boot.
    root[F("featStack")] = featuresTaskStackLeft();
    root[F("sseDropped")] = serverEventsDropped();
#endif
#ifdef ESP8266
    root[F("heapFrag")] = ESP.getHeapFragmentation();
    root[F("maxFreeBlock")] = ESP.getMaxFreeBlockSize();
#endif
    root[F("uptime")] = millis() / 1000;
    root[F("bootId")] = kBootId;
    root[F("resetReason")] = deviceResetReason();
    root[F("sketchSize")] = ESP.getSketchSize();
    root[F("freeSketchSpace")] = ESP.getFreeSketchSpace();
    // The board's usable GPIOs, so the panel draws its pin map from what the
    // firmware actually accepts instead of keeping a copy that drifts.
    JsonArray usable = root[F("usablePins")].to<JsonArray>();
    for (auto pin : DefaultPins::outputInputPins)
      usable.add(pin);
    ledStripConfigJson(root); // the LED strip feature, when one exists
    root[F("ledSupport")] = ledStripSupported(); // the panel offers the strip only when the firmware carries it
    if (ledStripBoardPin() >= 0)
      root[F("ledStripPin")] = ledStripBoardPin(); // the board's own strip output, offered for the strip only
#if defined(ESP32) && defined(BOILER_SUPPORT)
    boilerConfigJson(root);
    root["boilerSupport"] = true;
#else
    root[F("boilerSupport")] = false;
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
    onofreMotorConfigJson(root);
#endif
#ifdef WITH_DEYE_SOLARMAN
    // The panel offers the Deye inverter only where the driver can run; the
    // ESP8266 and the images that leave it out (NO_DEYE_SOLARMAN) omit the key,
    // which the panel reads as "not supported".
    root["deyeSupport"] = true;
#endif
#ifdef DEYE_BLE_SUPPORT
    // Only the builds that carry the Bluetooth stack offer the BLE reader.
    root["deyeBleSupport"] = true;
#endif
    // The optional modules this image carries (include/Features.h), so the
    // panel offers only their features and templates. A firmware without the
    // key carries them all. Flash strings: no static RAM on the ESP8266.
    JsonArray modules = root[F("modules")].to<JsonArray>();
#ifdef WITH_ACTUATORS
    modules.add(F("actuators"));
#endif
#ifdef WITH_GARDEN_VALVES
    // Separate from "actuators": relays stay where the valves do not.
    modules.add(F("valves"));
#endif
#ifdef WITH_KNX
    modules.add(F("knx"));
#endif
#ifdef WITH_HAN
    modules.add(F("han"));
#endif
#ifdef WITH_IRRIGATION
    modules.add(F("irrigation"));
#endif
#ifdef WITH_OLED
    modules.add(F("oled"));
#endif
#ifdef WITH_PZEM
    modules.add(F("pzem"));
#endif
#ifdef WITH_SENSORS_BASIC
    modules.add(F("sensors_basic"));
#endif
#ifdef WITH_SENSORS_I2C
    modules.add(F("sensors_i2c"));
#endif
#ifdef WITH_PRESENCE_LD
    modules.add(F("presence_ld"));
#endif
#ifdef WITH_LD2410
    modules.add(F("ld2410"));
#endif
#ifdef WITH_TMF882X
    modules.add(F("tmf882x"));
#endif
#ifdef WITH_WATER_METER
    modules.add(F("water_meter"));
#endif
#ifdef WITH_TOFSENSE
    modules.add(F("tofsense"));
#endif
#ifdef ESP32
    JsonArray inputOnly = root["inputOnlyPins"].to<JsonArray>();
#if !defined(ESP32C6) && !defined(ESP32C3) && !defined(CONFIG_IDF_TARGET_ESP32S3)
    for (auto pin : DefaultPins::intputOnlyPins)
      inputOnly.add(pin);
#endif
#endif
  }
  root[F("wifiIp")] = WiFi.localIP().toString();
  root[F("wifiMask")] = WiFi.subnetMask().toString();
  root[F("wifiGw")] = WiFi.gatewayIP().toString();
  root[F("firmware")] = String(VERSION);
  root[F("buildDate")] = kFirmwareBuildDate;
  // This string picks the OTA folder, so it has to name this build's image, not
  // just its chip: reporting "ESP32-C6" from a NanoC6 water meter sent the panel
  // and the cloud to the irrigation folder. It used to be worked out here a
  // second time, which is how a C3 once called itself "ESP32"; it now comes
  // from the one place the device's own update URL comes from.
  root[F("mcu")] = otaVariantName();
  root[F("flavor")] = firmwareFlavor();
  root[F("flavorLabel")] = firmwareFlavorLabel();
  root[F("chip")] = chipFamilyName();
  flavorUiJson(root[F("flavorUi")].to<JsonArray>(), flavorUiMask());
  root[F("mac")] = WiFi.macAddress();
  if (allFields)
    root[F("signal")] = WiFi.RSSI();
  JsonArray outInPins = root[F("outInPins")].to<JsonArray>();
#ifdef ESP32
  JsonVariant inPins = root["inPins"].to<JsonArray>();

#if !defined(ESP32C6) && !defined(ESP32C3) && !defined(CONFIG_IDF_TARGET_ESP32S3)
  for (auto p : DefaultPins::intputOnlyPins)
  {
    inPins.add(p);
  }
#endif
#endif
  for (auto p : DefaultPins::outputInputPins)
  {
    if (!antennaReservesPin(p))
      outInPins.add(p);
  }

  // The schedule travels with the features it commands, so the panel gets both
  // in one read. Only on the full payload: the cloud sync does not schedule.
  if (allFields)
  {
    for (auto &a : actuatores)
    {
      if (a.isGardenValve())
      {
        irrigation.json(root);
        break;
      }
    }
  }

  JsonArray features = root[F("features")].to<JsonArray>();
  for (auto s : actuatores)
  {
    JsonObject a = features.add<JsonObject>();
    if (allFields)
      a[F("group")] = F("ACTUATOR");
    a[F("id")] = s.uniqueId;
    a[F("name")] = s.name;
    a[F("typeControl")] = s.typeControl;
    if (s.typeControl == ActuatorControlType::GPIO_OUTPUT)
    {
      if (allFields)
        a[F("upCourseTime")] = s.upCourseTime;
      if (allFields)
        a[F("downCourseTime")] = s.downCourseTime;
      JsonArray outputs = a[F("outputs")].to<JsonArray>();
      for (auto out : s.outputs)
      {
        outputs.add(out);
      }
    }
    if (allFields)
      a[F("inputMode")] = s.driverToInputMode();
    a[F("family")] = s.familyToText();
    a[F("driver")] = s.driverToText();
    a[F("state")] = s.state;
    a[F("autoOff")] = s.autoOff;
    if (s.isGarage())
      a[F("sensorInverted")] = s.sensorInverted;
    // An open valve is always on a clock: the program's minutes while a cycle is
    // watering it, its own autoOff otherwise (the loop enforces both). Reporting
    // where it is between the two ends is what lets a panel show the time
    // draining away rather than a number that only moves when it is re-read.
    unsigned long valveLeft = 0ul;
    unsigned long valveTotal = 0ul;
    if (s.valveClock(valveLeft, valveTotal))
    {
      a[F("secondsLeft")] = valveLeft;
      a[F("totalSeconds")] = valveTotal;
    }
    a[F("area")] = s.knxAddress[0];
    a[F("line")] = s.knxAddress[1];
    a[F("member")] = s.knxAddress[2];
    // Only when it happened, and only for the panel: the KNX library had no
    // slot left for this feature's group addresses (knxBindFeature).
    if (allFields && s.knxUnbound)
      a[F("knxFull")] = true;
    JsonArray inputs = a[F("inputs")].to<JsonArray>();
    for (auto in : s.inputs)
    {
      inputs.add(in);
    }
  }
  for (auto s : sensors)
  {
    JsonObject a = features.add<JsonObject>();
    if (allFields)
      a[F("group")] = F("SENSOR");
    a[F("id")] = s.uniqueId;
    a[F("name")] = s.name;
    a[F("family")] = s.familyToText();
    if (s.lastBinaryState >= 0)
    {
      if (allFields)
        a[F("state")] = s.state;
    }
    a[F("driver")] = s.driverToText();
    if (s.driver == SensorDriver::LDC1612)
    {
      a[F("waterLiters")] = s.waterLiters;
      a[F("litersPerTurn")] = s.litersPerTurn;
#ifdef WITH_WATER_CALIBRATION
      // For the panel, which shows the calibration. The cloud sync is not
      // sent a field it does not know.
      if (allFields)
      {
        a[F("waterNoise")] = s.waterNoise;
        a[F("waterSignal")] = s.waterSignal;
      }
#endif
    }
#ifdef WITH_TANK_LEVEL
    // For the panel, which edits them, and the cloud sync, which shows the
    // sensor as a tank or a distance and edits them through LEVEL_CONFIG.
    if (s.isLevelMeter())
    {
      a[F("levelMode")] = levelmeter::modeName(s.levelMode);
      a[F("levelEmptyCm")] = s.levelEmptyCm;
      a[F("levelFullCm")] = s.levelFullCm;
    }
#endif
    // For the panel, which edits it. The cloud has no use for it and its sync
    // is not sent a field it does not know.
    if (allFields)
      writeMotionOutputs(s, a);
#ifdef ESP32
    if (allFields)
    {
      writeRadarSettings(s, a);
      writeRadarReported(s, a);
    }
#endif
#ifdef WITH_DEYE_SOLARMAN
    if (allFields && s.driver == SensorDriver::DEYE_SOLARMAN)
    {
      // The panel edits these; the cloud payload has no use for them.
      deye::Settings deyeSettings;
      deye::settingsOf(s, deyeSettings);
      deye::writeSettings(deyeSettings, a);
      a["delayRead"] = s.delayRead;
    }
#endif
#ifdef DEYE_BLE_SUPPORT
    if (allFields && s.driver == SensorDriver::DEYE_BLE)
    {
      deyeble::Settings bleSettings;
      deyeble::settingsOf(s, bleSettings);
      deyeble::writeSettings(bleSettings, a);
      a["delayRead"] = s.delayRead;
    }
#endif
    JsonArray inputs = a[F("inputs")].to<JsonArray>();
    writePublishedSensorInputs(inputs, s);
  }
  // Features this build cannot run, as stored, flagged for the panel to show
  // as unavailable and offer to remove. Only on the full payload: the cloud
  // sync must not list them as working features.
  if (allFields && keptFeatures)
    forEachKeptFeature(*this, [&](const String &, JsonObjectConst feature)
                       {
                         JsonObject entry = features.add<JsonObject>();
                         entry.set(feature);
                         entry[F("unsupported")] = true;
                         return true; });
  // The strip lives outside actuatores and sensors, so it would otherwise never
  // reach the cloud and could not be adopted as a feature. Only on the cloud
  // payload: the panel draws its own strip tile from the "ledStrip" key, and
  // listing it here as well showed it twice -- the second one a plain on/off
  // accessory with no colour, and editable as if it owned a GPIO output.
  if (!allFields)
    ledStripFeatureJson(features);
#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)
  if (!allFields)
    samsungNasaFeatureJson(features); // the air conditioner's indoor units
#endif
#if defined(ESP32) && defined(MIDEA_AC)
  if (!allFields)
    mideaAcFeatureJson(features);
#endif
}

void ConfigOnofre::requestWifiScan()
{
#ifdef ESP32
  wifiScan.store(true, std::memory_order_release);
#else
  wifiScan = true;
#endif
}

bool ConfigOnofre::isWifiScanRequested()
{
#ifdef ESP32
  return wifiScan.exchange(false, std::memory_order_acq_rel);
#else
  if (wifiScan)
  {
    wifiScan = false;
    return true;
  }
  return false;
#endif
}

void ConfigOnofre::requestCloudIOSync()
{
#ifdef ESP32
  cloudIOSync.store(true, std::memory_order_release);
#else
  cloudIOSync = true;
#endif
}

bool ConfigOnofre::isCloudIOSyncRequested()
{
#ifdef ESP32
  return cloudIOSync.exchange(false, std::memory_order_acq_rel);
#else
  if (cloudIOSync)
  {
    cloudIOSync = false;
    return true;
  }
  return false;
#endif
}

void ConfigOnofre::requestReloadWifi()
{
#ifdef ESP32
  wifiReload.store(true, std::memory_order_release);
#else
  wifiReload = true;
#endif
}
bool ConfigOnofre::isReloadWifiRequested()
{
#ifdef ESP32
  return wifiReload.exchange(false, std::memory_order_acq_rel);
#else
  if (wifiReload)
  {
    wifiReload = false;
    return true;
  }
  return false;
#endif
}
void ConfigOnofre::loopActuators()
{
  if (!tryBeginFeatureLoopAccess("loopActuators"))
    return;

  // A restart-pending actuator has already released or halted hardware. Keep
  // the complete actuator/irrigation loop inert until the controlled restart;
  // otherwise irrigation could command a half-reconfigured output map.
  for (const auto &sw : actuatores)
    if (!sw.ready)
    {
      endFeatureAccess();
      return;
    }

  for (auto &sw : actuatores)
  {
    // A valve opened by a program answers to the program's timer, not to its own
    // autoOff: the default 30 minutes would otherwise cut a longer zone short and
    // the cycle would read that as someone closing the valve by hand.
    if (sw.state == 100 && sw.autoOff > 0 && sw.lastChange > 0 && sw.lastChange + (sw.autoOff * 1000) < millis() &&
        !irrigation.isRunningZone(sw.uniqueId))
    {
      sw.changeState(StateOrigin::AUTO, 0);
    }
    if (sw.typeControl == ActuatorControlType::GPIO_OUTPUT && sw.isCover() &&
        sw.shutter != nullptr)
    {
      sw.shutter->loop();
    }
    for (auto &button : sw.buttons)
    {
      button.loop();
    }
#ifdef WITH_KNX
    if (wifiConnected() && sw.isKnxSupport())
    {
      knx.loop();
      if (sw.knxSync == 3)
      {
#ifdef DEBUG_ONOFRE
        Log.notice("%s KNX Request Sync for: %s" CR, tags::actuatores, sw.name);
#endif
        knx.send_1byte_int(knx.GA_to_address(sw.knxAddress[0], sw.knxAddress[1], sw.knxAddress[2]), KNX_CT_READ, 0);
      }
      if (sw.knxSync < 4)
      {
        sw.knxSync++;
      }
    }
#endif
  }
  irrigation.loop();
  endFeatureAccess();
}
void ConfigOnofre::requestRestart(const char *reason)
{
  if (restartReasonText[0] == '\0' && reason != nullptr)
    strlcpy(restartReasonText, reason, sizeof(restartReasonText));
#ifdef ESP32
  reboot.store(true, std::memory_order_release);
#else
  reboot = true;
#endif
}
void ConfigOnofre::loopSensors()
{
  if (!tryBeginFeatureLoopAccess("loopSensors"))
    return;
  for (const auto &sensor : sensors)
    if (!sensor.ready)
    {
      endFeatureAccess();
      return;
    }
  for (auto &s : sensors)
  {
    s.loop();
  }
#ifdef UNIT_C6L
  // Under the same lease, so the display reads the meter while nothing can
  // change the sensor list.
  unitc6l::displayLoop(sensors);
#endif
  endFeatureAccess();
}

bool ConfigOnofre::isRestartRequested()
{
#ifdef ESP32
  return reboot.exchange(false, std::memory_order_acq_rel);
#else
  if (reboot)
  {
    reboot = false;
    return true;
  }
  return false;
#endif
}

void ConfigOnofre::requestSaveConfiguration()
{
#ifdef ESP32
  saveConfiguration.store(true, std::memory_order_release);
#else
  saveConfiguration = true;
#endif
}

bool ConfigOnofre::takeSaveConfigurationRequest()
{
#ifdef ESP32
  return saveConfiguration.exchange(false, std::memory_order_acq_rel);
#else
  const bool requested = saveConfiguration;
  saveConfiguration = false;
  return requested;
#endif
}

void ConfigOnofre::requestAutoUpdate()
{
#ifdef ESP32
  autoUpdate.store(true, std::memory_order_release);
#else
  autoUpdate = true;
#endif
}
// Asking must not consume: loop() calls this only to decide whether to skip its
// normal work, and it used to clear the flag doing so. When the MQTT command
// landed after checkInternalRoutines() had already run — loopWiFi() yields in
// between — that guard ate the request and no update ever happened.
bool ConfigOnofre::isAutoUpdateRequested()
{
#ifdef ESP32
  return autoUpdate.load(std::memory_order_acquire);
#else
  return autoUpdate;
#endif
}
// Taken once, by whoever actually performs the update.
bool ConfigOnofre::takeAutoUpdateRequest()
{
#ifdef ESP32
  return autoUpdate.exchange(false, std::memory_order_acq_rel);
#else
  if (autoUpdate)
  {
    autoUpdate = false;
    return true;
  }
  return false;
#endif
}

void ConfigOnofre::requestLoadDefaults()
{
#ifdef ESP32
  loadDefaults.store(true, std::memory_order_release);
#else
  loadDefaults = true;
#endif
}
bool ConfigOnofre::isLoadDefaultsRequested()
{
#ifdef ESP32
  return loadDefaults.exchange(false, std::memory_order_acq_rel);
#else
  if (loadDefaults)
  {
    loadDefaults = false;
    return true;
  }
  return false;
#endif
}

void ConfigOnofre::applyAntenna() const
{
#if defined(ESP32C6) && !defined(UNIT_C6L)
  if (wifiAntenna == 0)
    return;
  pinMode(XiaoC6Antenna::RF_SWITCH_ENABLE, OUTPUT);
  digitalWrite(XiaoC6Antenna::RF_SWITCH_ENABLE, LOW);
  // Seeed's own example lets the switch power up before selecting a path.
  delay(100);
  pinMode(XiaoC6Antenna::ANTENNA_SELECT, OUTPUT);
  digitalWrite(XiaoC6Antenna::ANTENNA_SELECT, wifiAntenna == 2 ? HIGH : LOW);
#endif
}

// Which pins this build offers, for GET /api/pins. Lives here, beside the one
// copy of the DefaultPins tables this file already has: reading the tables from
// PinsApi.cpp would put a second copy in the ESP8266's static RAM.
extern ConfigOnofre config;
bool offeredPin(unsigned gpio, bool *inputOnly)
{
  for (auto p : DefaultPins::outputInputPins)
    if (p == gpio)
    {
      *inputOnly = false;
      return !config.antennaReservesPin(p); // same filter as outInPins in /config
    }
#if defined(ESP32) && !defined(ESP32C6) && !defined(ESP32C3) && !defined(CONFIG_IDF_TARGET_ESP32S3)
  for (auto p : DefaultPins::intputOnlyPins)
    if (p == gpio)
    {
      *inputOnly = true;
      return true;
    }
#endif
  return false;
}

// The flavor screens panel v2 puts in its tab bar (one tab each, the first in
// place of «Início»). A build that exists for one flavor shows it even before
// it is set up, so its empty state can offer the first step: the SP803E (strip
// pin fixed by the build), the irrigation controller, the Deye BLE bridge. On a
// general build a flavor appears once configured. The panel only fetches the
// flavor files named here, and the device only serves the ones it carries.
uint8_t flavorUiMask()
{
  uint8_t mask = 0;
#ifdef LED_STRIP
  if (ledStripCreated() || ledStripBoardPin() >= 0)
    mask |= kFlavorUiLed;
#endif
#ifdef WITH_PANEL_HEAT
  // Only where the image carries the screen (Features.h): without it the boiler
  // and the thermostat show on the generic Início.
  if (boilerIsCreated())
    mask |= kFlavorUiBoiler;
  if (config.templateId == Template::THERMOSTAT)
    mask |= kFlavorUiThermostat;
#endif
#ifdef WITH_IRRIGATION
  mask |= kFlavorUiIrrigation;
#endif
#ifdef WITH_DEYE_SOLARMAN
#if defined(DEYE_BLE_SUPPORT) && defined(DEYE_BRIDGE_BUILD)
  // Only the Deye bridge build exists for the inverter: its screen shows before one is set
  // up. A general image that merely carries the Bluetooth reader (OnOfre 32, OnOfre C6) shows
  // it once an inverter exists (below), or the generic Início would be replaced by an empty
  // «Inversor Deye» page on every device, a gate or a PZEM board included.
  mask |= kFlavorUiDeye;
#endif
  for (const auto &s : config.sensors)
    if (Sensor::isPinless(s.driver))
      mask |= kFlavorUiDeye;
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
  // The Onofre Motor build exists for the motor: its screen shows even before
  // the motor is set up, so the empty state offers the first step.
  mask |= kFlavorUiMotor;
#endif
#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)
  if (samsungNasaHasScreen())
    mask |= kFlavorUiAc;
#endif
#if defined(ESP32) && defined(MIDEA_AC)
  if (mideaAcEnabled())
    mask |= kFlavorUiAc;
#endif
  return mask;
}

void flavorUiJson(JsonArray out, uint8_t mask)
{
  if (mask & kFlavorUiLed)
    out.add(F("led"));
  if (mask & kFlavorUiBoiler)
    out.add(F("boiler"));
  if (mask & kFlavorUiThermostat)
    out.add(F("thermostat"));
  if (mask & kFlavorUiIrrigation)
    out.add(F("irrigation"));
  if (mask & kFlavorUiDeye)
    out.add(F("deye"));
#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)
  if (mask & kFlavorUiAc)
    out.add(F("ac"));
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
  if (mask & kFlavorUiMotor)
    out.add(F("motor"));
#endif
}
