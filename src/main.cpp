#include "Features.h"
#include "OtaBootRetry.h"
#include "RestartReport.h"
#include <Arduino.h>
#include "ConfigOnofre.h"
#include "ChipIdentity.h"
#include "CloudIO.h"
#include "WebServer.h"
#include "DeviceLog.h"
#include "CoreWiFi.h"
#include "Mqtt.h"
#include "MqttBrokerDiscovery.h"
#include "Persistence.h"
#include "LedStrip.h"
#ifdef ESP8266
#include "Sensors.h"
#endif
#ifdef UNIT_C6L
#include "UnitC6L.h"
#endif
#if defined(ESP32) && defined(BOILER_SUPPORT)
#include "Boiler.h"
#include "RoomThermostat.h"
#include "EspNowBoilerLink.h"
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
#include "OnofreMotor.h"
#endif
#include "SamsungNasaBus.h"
#include "MideaAc.h"
#ifdef ESP32
#include "OtaWatchdog.h"
#ifdef WITH_DEYE_SOLARMAN
#include "DeyeSolarman.h"
#endif
#ifdef DEYE_BLE_SUPPORT
#include "DeyeBle.h"
#endif
#endif
#ifdef WITH_KNX
#include <esp-knx-ip.h>
#endif
#include "LittleFS.h"
#ifdef ESP32
#include "nvs_flash.h"
#include "driver/adc.h"
#include "esp_system.h"
#endif
ConfigOnofre config;

namespace
{
/** Every restart the firmware asks for goes through here. */
void restartWithReport(const char *reason)
{
  // Last thing before the restart: why, and what led to it, for the next boot
  // to send to the cloud (RestartReport).
  restartreport::arm(reason);
  delay(100);
  ESP.restart();
}

/**
 * The device's own record of this boot, in every build. It used to live in the
 * debug banner, so release firmware -- everything in the field -- never wrote
 * the "arranque" line and never read the restart report (RestartReport): it was
 * written before each restart and crash, and nobody ever took it (9.243, 9.244).
 */
void recordBoot()
{
  const String resetReason = deviceResetReason();
  // First line of the buffer, always: without it a log is a set of events with no
  // idea which boot they belong to.
  deviceLog("arranque fw %s motivo %s", VERSION, resetReason.c_str());
  // The previous boot's own account of why it restarted: a restart it asked for,
  // or (ESP8266) a crash.
  restartreport::takeAtBoot();
  if (restartreport::previous()[0] != '\0')
  {
    char first[64];
    strlcpy(first, restartreport::previous(), sizeof(first));
    char *newline = strchr(first, '\n');
    if (newline != nullptr)
      *newline = '\0';
    deviceLog("reinicio anterior: %s", first);
  }
}
} // namespace

#ifdef DEBUG_ONOFRE
namespace
{
const char *webSecureState()
{
#if defined(WEB_SECURE_ON)
  return "on";
#else
  return "off";
#endif
}

const char *langDefault()
{
#if defined(CONFIG_LANG_PT)
  return "pt";
#else
  return "en";
#endif
}

void logBootBanner()
{
  const String firmwareVersion = String(VERSION);
  const String firmwareBuildDate = String(__DATE__ " " __TIME__);
  const String resetReason = deviceResetReason();

  Log.info("----------------------------------------------" CR);
  Log.info("%s Reset reason: %s" CR, tags::system, resetReason.c_str());
  Log.info("%s Firmware Version: %s" CR, tags::system, firmwareVersion.c_str());
  Log.info("----------------------------------------------" CR);
  Log.info("%s Device: %s (chipId %s)" CR, tags::build, config.nodeId, config.chipId);
  Log.info("%s Version: %s" CR, tags::build, firmwareVersion.c_str());
  Log.info("%s buildDate: %s" CR, tags::build, firmwareBuildDate.c_str());
#ifdef ESP8266
  Log.info("%s MCU: ESP8266" CR, tags::build);
#else
  Log.info("%s MCU: ESP32" CR, tags::build);
#endif
  Log.info("%s Mode: DEBUG" CR, tags::build);
  Log.info("%s WEB_SECURE_ON: %s" CR, tags::build, webSecureState());
  Log.info("%s Lang default: %s" CR, tags::build, langDefault());
  Log.info("----------------------------------------------" CR);
}
} // namespace
#endif

#ifdef ESP32
namespace
{
// An inverter poll is one connection with a 3 s connect and a 3 s read per
// block; this lets one in flight finish rather than cut it.
constexpr uint32_t kDeyeUpdateHoldMs = 8000;

/**
 * Everything that talks to the network on its own, stopped before the update
 * downloads: the device restarts after it whatever its result, so nothing here
 * has to come back. Up to 9.256 the ESP32 family stopped only the web server,
 * and a board with a Deye reader and the ESP-NOW thermostat link stalled after
 * writing the new image, every time, until its power was cut.
 */
void quiesceForUpdate()
{
  disconnectMqttForUpdate();
  disconnectCloudIOForUpdate();
#ifdef WITH_DEYE_SOLARMAN
  if (!deye::holdForUpdate(kDeyeUpdateHoldMs))
    deviceLog("atualizacao: leitura do Deye ainda em curso");
#endif
#ifdef DEYE_BLE_SUPPORT
  if (!deyeble::holdForUpdate(kDeyeUpdateHoldMs))
    deviceLog("atualizacao: leitura do Deye BLE ainda em curso");
#endif
#ifdef BOILER_SUPPORT
  espNowShutdownForUpdate();
#endif
}

/**
 * The end of every update on the ESP32 family, whatever its result. Under a
 * short watchdog deadline: if the restart itself stalls, the watchdog resets
 * the board, which then boots whichever image is active.
 */
[[noreturn]] void restartAfterUpdate(const char *reason)
{
  otawatchdog::arm(otawatchdog::kRestartTimeoutSeconds);
  restartWithReport(reason);
  for (;;)
    delay(1000); // the watchdog ends this
}
} // namespace
#endif

void checkInternalRoutines()
{
  // Async Cloud callbacks only publish bounded events or copy commands. Keep
  // all connection, watchdog, and feature work in the main execution context.
  serviceCloudIOMqtt();
  serviceCloudIOWatchdog();

  // Async Cloud MQTT callbacks only copy commands into a bounded queue. Apply
  // one from the main context before consuming restart/update requests so a
  // queued system command can take effect in this same loop pass.
  drainCloudIOCommands();

  const int requestedTemplateId = config.peekTemplateChangeRequest();
  if (requestedTemplateId != Template::NO_TEMPLATE)
  {
#ifdef DEBUG_ONOFRE
    Log.notice("%s Applying template: %d" CR, tags::system, requestedTemplateId);
#endif
    if (!config.tryBeginFeatureAccess("templateApply"))
    {
      // Leave the occupied request slot untouched. A later pass retries it,
      // while concurrent requests receive BUSY instead of overwriting it.
    }
    else
    {
      config.templateId = Template::NO_TEMPLATE;
      if (config.loadTemplate(requestedTemplateId))
      {
        if (!config.persist())
        {
#ifdef DEBUG_ONOFRE
          Log.error("%s Template storage failed; restoring previous configuration" CR,
                    tags::system);
#endif
        }
        // Retain the lease until the next pass services this restart request.
        // On storage failure the old atomic file is still authoritative, so the
        // same restart also rolls the live draft back.
        config.requestRestart("modelo aplicado");
      }
      else
      {
#ifdef DEBUG_ONOFRE
        Log.error("%s Template change failed: %d" CR, tags::system, requestedTemplateId);
#endif
        config.clearTemplateChangeRequest(requestedTemplateId);
        config.endFeatureAccess();
      }
    }
  }

  if (config.isCloudIOSyncRequested())
  {
#ifdef DEBUG_ONOFRE
    Log.notice("%s CloudIO requested." CR, tags::system);
    Log.info("----------------------------------------------" CR);
#endif
#ifdef ESP32
    // Off this loop where there is a scheduler to put it on: the sync blocks
    // for as long as the server takes to answer, and everything local --
    // panel, local MQTT, actuators -- waits behind it otherwise.
    if (!dispatchCloudIOSync())
      connectToCloudIO();
#else
    connectToCloudIO();
#endif
  }

  if (config.isWifiScanRequested())
  {
#ifdef DEBUG_ONOFRE
    Log.notice("%s Scan Network." CR, tags::system);
#endif
    scanNewWifiNetworks();
  }

  if (config.isRestartRequested())
  {
#ifdef DEBUG_ONOFRE
    Log.notice("%s Restart requested." CR, tags::system);
#endif
    restartWithReport(config.restartReason());
  }

  if (config.isLoadDefaultsRequested())
  {
#ifdef DEBUG_ONOFRE
    Log.notice("%s Load Defaults requested." CR, tags::system);
#endif
    if (!config.tryBeginFeatureAccess("loadDefaults"))
    {
      config.requestLoadDefaults();
    }
    else
    {
#if defined(ONOFRE_WIFI_BLE)
      // The device id stays: it names the board in the cloud and in the apps.
      chipidentity::eraseNvsKeepingId();
#endif
      LittleFS.format();
      // Reset completion is the terminal operation. Keep all feature access
      // blocked until the restart request is serviced.
      config.requestRestart("repor de fabrica");
    }
  }

  // Written here rather than where it is counted: the sensor loop holds the feature
  // lease, and a LittleFS write under it answers every web request with "busy".
  if (config.takeSaveConfigurationRequest())
  {
    if (config.tryBeginFeatureAccess("saveConfiguration"))
    {
      // persist() replaced the save wrapper that threw its result away. This is
      // the deferred write, so there is nobody left to answer with an error --
      // ask again next time round and say so, rather than losing the count to a
      // failed filesystem write in silence.
      if (!config.persist())
      {
        deviceLog("configuracao: gravacao falhou, nova tentativa");
        config.requestSaveConfiguration();
      }
      config.endFeatureAccess();
    }
    else
    {
      // Somebody else has the lease; ask again next time round rather than
      // dropping the count.
      config.requestSaveConfiguration();
    }
  }

  if (config.takeAutoUpdateRequest())
  {
#ifdef DEBUG_ONOFRE
    Log.notice("%s Auto Update Request." CR, tags::system);
#endif
    if (!config.tryBeginFeatureAccess("autoUpdate"))
    {
      config.requestAutoUpdate();
    }
    else
    {
      stopWebserver();
#ifdef ESP8266
      disconnectMqttForUpdate();
      disconnectCloudIOForUpdate();
      // The device restarts after the update whatever its result, so anything
      // that only holds heap can go: a PZEM's serial port (since 9.246 kept for
      // the whole boot, in the middle of the heap) and the mDNS responder.
      releaseSensorDriversForUpdate();
      stopMDNSForUpdate();
      // AsyncTCP releases its PCB/buffers from deferred callbacks. Yield briefly
      // before measuring the OTA gate; otherwise the log can say the services
      // stopped while their heap is still owned by the network stack.
      delay(100);
#ifdef DEBUG_ONOFRE
      Log.notice("%s OTA services stopped: heap=%u maxBlock=%u fragmentation=%u%%" CR,
                 tags::system,
                 ESP.getFreeHeap(),
                 ESP.getMaxFreeBlockSize(),
                 ESP.getHeapFragmentation());
#endif
#endif
#ifndef ESP8266
      quiesceForUpdate();
      // Journal first, so a reset in the middle still explains itself; the
      // watchdog after, so a stall anywhere from here on ends in a reset.
      (void)journalOtaInterruption();
      if (!otawatchdog::arm(otawatchdog::kUpdateTimeoutSeconds))
        deviceLog("atualizacao: watchdog indisponivel");
#endif
      const AutoUpdateResult updateResult = performUpdate();
#ifndef ESP8266
      // Network clients, ESP-NOW and the inverter reader are down and nothing
      // restarts them: every outcome ends in a restart, a failure with its
      // reason journaled for the panel (as on the ESP8266).
      if (updateResult == AutoUpdateResult::UPDATED)
      {
        clearOtaFailureJournal();
        restartAfterUpdate("atualizacao concluida");
      }
      if (!storeOtaFailureForRestart())
        deviceLog("atualizacao: motivo da falha nao gravado");
      restartAfterUpdate("atualizacao falhou");
#else
      otabootretry::finish();
      if (updateResult == AutoUpdateResult::UPDATED)
      {
        // The updater normally reboots on success. Keep an explicit fallback
        // request so a future framework setting cannot leave the web server
        // stopped and the feature lease held forever.
        config.requestRestart("atualizacao concluida");
      }
      else
      {
        // ESP8266 cannot safely reopen the same port-80 listener while old TCP
        // connections drain. Preserve the actual failure, then reboot into a
        // fresh listener; the old browser page will read the journaled error.
        config.endFeatureAccess();
        if (!storeOtaFailureForRestart())
        {
#ifdef DEBUG_ONOFRE
          Log.error("%s OTA failure status could not be preserved" CR, tags::system);
#endif
        }
        config.requestRestart("atualizacao falhou");
      }
#endif
    }
  }

  if (config.isReloadWifiRequested())
  {
#ifdef DEBUG_ONOFRE
    Log.notice("%s Loading wifi configuration..." CR, tags::system);
#endif
#if defined(ONOFRE_WIFI_AP)
    reloadWiFiConfig();
#endif
  }
}

void startFileSystem()
{
  if (!LittleFS.begin())
  {
#ifdef DEBUG_ONOFRE
    Log.error("%s File storage can't start" CR, tags::config);
#endif
    // Mount again after formatting: without it a blank partition (a new board,
    // or a new partition table) stayed unmounted for the whole first boot, and
    // nothing could be saved, Wi-Fi set up over Bluetooth included.
    if (!LittleFS.format() || !LittleFS.begin())
    {
#ifdef DEBUG_ONOFRE
      Log.error("%s Unable to format Filesystem, please ensure you built firmware with filesystem support." CR, tags::config);
#endif
    }
  }
}

#ifdef ESP32
// Kept so the panel's diagnostics can report how much of its stack was never
// used (featuresTaskStackLeft).
static TaskHandle_t featuresTaskHandle = nullptr;
// 8192 since the Deye GEN port work: a contributor's ESP32 restarted (Panic)
// with the 4048 this task had, publishing the larger inverter message.
static constexpr uint32_t kFeaturesTaskStack = 8192;

uint32_t featuresTaskStackLeft()
{
  return featuresTaskHandle == nullptr ? 0 : uxTaskGetStackHighWaterMark(featuresTaskHandle);
}

void featuresTask(void *pvParameters)
{
  for (;;)
  {
    // A boot that retries an update keeps the heap for it: no sensor, and no
    // inverter reading to cut short.
    if (!otabootretry::pending())
    {
      config.loopSensors();
      config.serviceDeferredI2cDiscovery();
    }
    vTaskDelay(1);
  }
}
#endif
void setup()
{
#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)
  samsungNasaPowerOn();
#endif
  restartreport::enterPhase(restartreport::PHASE_SETUP);
#ifdef DEBUG_ONOFRE
#ifndef DEBUG_SERIAL_BAUD
#define DEBUG_SERIAL_BAUD 115200
#endif
  Serial.begin(DEBUG_SERIAL_BAUD);
  Serial.println();
  Log.begin(LOG_LEVEL_VERBOSE, &Serial);
#endif

  startFileSystem();
  restoreOtaFailureStatus();
  if (!applyPendingRestore())
  {
    deviceLog("recuperacao pendente falhou");
#ifdef DEBUG_ONOFRE
    Log.error("%s Pending recovery failed; retained the previous configuration where possible." CR,
              tags::config);
#endif
  }
#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)
  samsungNasaLoadConfig(); // before the Wi-Fi: the bus must not wait for it
#endif
#if defined(ESP32) && defined(MIDEA_AC)
  mideaAcLoadConfig(); // before the Wi-Fi: the panel asks which air conditioner this is
#endif
#ifdef UNIT_C6L
  // Before config.load(): the sensors start Wire on the Grove port, and the
  // expander that holds the LoRa radio's lines is on other pins of the same
  // I2C controller. This build does not use the radio; it is put to sleep.
  switch (unitc6l::parkAtBoot())
  {
  case unitc6l::Parked::Asleep:
    break;
  case unitc6l::Parked::HeldInReset:
    deviceLog("radio LoRa sem resposta, fica em reset");
    break;
  case unitc6l::Parked::NoExpander:
    deviceLog("expansor da placa sem resposta, radio LoRa por desligar");
    break;
  }
#endif
  config.load();
  // Before setupWiFi(): the radio must start on the antenna it will use.
  config.applyAntenna();
  // Authentication credentials stay immutable for this boot. Credential edits
  // request a controlled restart before the new snapshot becomes active.
  initializeWebAuthCredentials();
  recordBoot();
  // After recordBoot(): on the ESP8266 the restart report is read first, the
  // retry mark lives just after it in RTC memory.
  otabootretry::takeAtBoot();
#ifdef DEBUG_ONOFRE
  logBootBanner();
#endif
  setupWiFi();
  setupCors();
#ifdef ESP32
#ifndef HAN_MODE
  config.i2cDiscovery();
#if defined(PZEM_DISCOVERY) && defined(WITH_PZEM)
  // Only the OnOfre PZEM PICO image: look for the PZEM v3 by its Modbus address and add it.
  config.pzemDiscovery();
#endif
#endif
#endif
  setupMQTT(false);
  ledStripSetup();
#if defined(ESP32) && defined(BOILER_SUPPORT)
  boilerSetup();
  thermostatSetup();
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
  onofreMotorSetup();
#endif
#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)
  samsungNasaSetup();
#endif
#if defined(ESP32) && defined(MIDEA_AC)
  mideaAcSetup(); // after the Samsung bus: whichever is on takes UART1
#endif
#ifdef ESP32
// Priority 100 is above configMAX_PRIORITIES, so FreeRTOS clamped it to the top of
// the range — putting sensor polling above the WiFi and TCP/IP tasks, which then
// only ran when this one happened to yield. Sensor reads are background work; keep
// them below the network stack. Arduino's own loop runs at 1.
#define FEATURES_TASK_PRIORITY 2
  // Pin to the second core only where there is one. The C6 and C3 are single-core
  // (CONFIG_FREERTOS_UNICORE), and asking FreeRTOS for core 1 there trips
  // configASSERT(xCoreID < configNUMBER_OF_CORES) — the board panics at the end of
  // setup() and reboots, which looks exactly like a device that never brings its
  // access point up. HAN_MODE keeps the unpinned task it always had.
#if defined(CONFIG_FREERTOS_UNICORE) || defined(HAN_MODE)
  xTaskCreate(featuresTask, "Features-Task", kFeaturesTaskStack, NULL, FEATURES_TASK_PRIORITY, &featuresTaskHandle);
#else
  xTaskCreatePinnedToCore(featuresTask, "Features-Task", kFeaturesTaskStack, NULL, FEATURES_TASK_PRIORITY, &featuresTaskHandle, 1);
#endif
#endif
}

void loop()
{
  // Where the ESP8266 is, for the crash report (RestartReport.h); a no-op elsewhere.
  restartreport::enterPhase(restartreport::PHASE_ROUTINES);
  checkInternalRoutines();
  loopWiFi();
  restartreport::enterPhase(restartreport::PHASE_OTA_RETRY);
  otabootretry::loop();
  // While a boot retries an update, buttons and relays keep working; what takes
  // heap -- the panel's services, local MQTT, sensor drivers -- waits for it.
  const bool holdForUpdate = otabootretry::pending();
  if (!config.isAutoUpdateRequested() && holdForUpdate)
  {
    restartreport::enterPhase(restartreport::PHASE_ACTUATORS);
    config.loopActuators();
    // A boiler or a gate in the middle of something is never left alone.
#if defined(ESP32) && defined(BOILER_SUPPORT)
    boilerLoop();
    thermostatLoop();
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
    onofreMotorLoop();
#endif
  }
  else if (!config.isAutoUpdateRequested())
  {
    restartreport::enterPhase(restartreport::PHASE_WEB);
    webserverServicesLoop();
    restartreport::enterPhase(restartreport::PHASE_MQTT);
    loopMqtt();
    restartreport::enterPhase(restartreport::PHASE_MQTT_DISCOVERY);
    mqttDiscoveryLoop();
    restartreport::enterPhase(restartreport::PHASE_ACTUATORS);
    config.loopActuators();
    restartreport::enterPhase(restartreport::PHASE_LED);
    ledStripLoop();
#if defined(ESP32) && defined(BOILER_SUPPORT)
    boilerLoop();
    thermostatLoop();
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
    onofreMotorLoop();
#endif
#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)
    samsungNasaLoop();
#endif
#if defined(ESP32) && defined(MIDEA_AC)
    mideaAcLoop();
#endif
#ifdef ESP8266
    restartreport::enterPhase(restartreport::PHASE_SENSORS);
    config.loopSensors();
    restartreport::enterPhase(restartreport::PHASE_I2C_DISCOVERY);
    config.serviceDeferredI2cDiscovery();
#endif
  }
  // Back in the SDK: its timers and network callbacks are not a loop() step.
  restartreport::enterPhase(restartreport::PHASE_NONE);
}
