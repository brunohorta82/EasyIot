// JSON API of the access-point setup portal. See include/SetupPortal.h for the
// contract and include/SetupPortalLogic.h for the pure rules it applies.
#include "SetupPortal.h"
#ifdef ONOFRE_SETUP_PORTAL_API

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <JustWifi.h>
#include "ConfigOnofre.h"
#include "Constants.h"
#include "CoreWiFi.h"
#include "SetupPortalLogic.h"
#include "Utils.hpp"
#include "WebServer.h"

#ifdef ESP32
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#endif
#ifdef ESP8266
#include <ESP8266WiFi.h>
#endif

extern ConfigOnofre config;

// On the ESP8266 every JSON key and fixed value is read from flash, so none of
// them costs RAM there. On ESP32 flash is memory-mapped: plain strings reuse
// the ArduinoJson code the firmware already links instead of adding the
// flash-string variants (worth ~1 KB on the nearly full C6 image).
#ifdef ESP8266
#define JSON_KEY(text) F(text)
#define JSON_PGM(pointer) FPSTR(pointer)
#else
#define JSON_KEY(text) (text)
#define JSON_PGM(pointer) (pointer)
#endif

using setupportal::AttemptEvidence;
using setupportal::RequestError;
using setupportal::ScannedNetwork;
using setupportal::WifiState;

namespace
{
// Same bound the captive handler uses for a person waiting on the lease.
constexpr uint32_t kLeaseWaitMs = 300;
// A scan list larger than this is noise on a phone screen; the weakest go.
constexpr size_t kMaxNetworks = 20;
// A finished scan is served again for this long before a new one is started,
// so the app's 1 s polling never triggers back-to-back scans.
constexpr uint32_t kScanFreshMs = 30000;
// An async scan that never reports back is abandoned (and reported empty).
constexpr uint32_t kScanTimeoutMs = 15000;
// An empty or failed sweep is swept again this many times before the page is told there is
// nothing: JustWifi's own scans can take the results first, and a sweep started while the
// soft AP is busy sometimes fails outright (Nuno Barradas: «nem sempre encontra»).
constexpr uint8_t kScanEmptyRetries = 2;
// Channel/BSSID from a scan older than this are not trusted to steer a join.
constexpr uint32_t kJoinHintMaxAgeMs = 120000;
// Waiting for JustWifi's own join or a running scan before ours may start.
constexpr uint32_t kStartWaitMs = 30000;
// Getting the feature lease to store a successful join.
constexpr uint32_t kCommitWaitMs = 10000;
// POST /api/wifi bodies are a few dozen bytes; anything larger is refused.
constexpr size_t kMaxBodyBytes = 512;

enum class Phase : uint8_t
{
  NONE,       // no join requested, or the last one has ended
  WAITING,    // accepted; waiting for JustWifi / a scan to leave the radio
  JOINING,    // WiFi.begin() issued, watching the station
  COMMITTING, // connected; storing the configuration under the lease
  HOLDING,    // stored (or failed to store): restart pending, lease held
  DONE        // restart requested
};

struct PendingJoin
{
  char ssid[sizeof(config.wifiSSID)] = {};
  char password[sizeof(config.wifiSecret)] = {};
  char name[sizeof(config.nodeId)] = {};
  int templateId = 0;
  bool hasName = false;
  bool hasTemplate = false;
};

struct Context
{
#ifdef ESP32
  // Handlers run on the AsyncTCP task, the join on the main loop and the
  // disconnect reasons on the Wi-Fi event task. A mutex, not a spinlock: the
  // scan list is serialized (allocating) while it is held.
  SemaphoreHandle_t mutex = nullptr;
#endif
  // Scan
  ScannedNetwork *networks = nullptr;
  uint8_t networkCount = 0;
  bool scanValid = false;
  bool scanRequested = false;
  bool scanRunning = false;
  uint8_t scanRetries = 0;
  uint32_t scanAt = 0;
  uint32_t scanStartedAt = 0;
  // Join
  PendingJoin pending;
  Phase phase = Phase::NONE;
  WifiState state = WifiState::IDLE;
  bool justWifiPaused = false;
  uint32_t phaseStartedAt = 0;
  AttemptEvidence evidence;
  uint32_t ip = 0;
  uint32_t connectedAt = 0;
  bool statusRead = false;
  uint32_t firstReadAt = 0;
#ifdef ESP8266
  WiFiEventHandler disconnectHandler;
#endif
};

Context *portal = nullptr;

class Lock
{
public:
  explicit Lock(Context *context) : context_(context)
  {
#ifdef ESP32
    xSemaphoreTake(context_->mutex, portMAX_DELAY);
#endif
  }
  ~Lock()
  {
#ifdef ESP32
    xSemaphoreGive(context_->mutex);
#endif
  }
  Lock(const Lock &) = delete;
  Lock &operator=(const Lock &) = delete;

private:
  Context *context_;
};

void recordReason(uint16_t reason)
{
  Context *context = portal;
  if (context == nullptr)
    return;
  Lock lock(context);
  if (context->phase == Phase::JOINING)
    setupportal::recordDisconnectReason(context->evidence, reason);
}

#ifdef ESP32
void onStationDisconnected(arduino_event_id_t, arduino_event_info_t info)
{
  recordReason(info.wifi_sta_disconnected.reason);
}
#endif

void secureWipe(char *buffer, size_t size)
{
  volatile char *cursor = buffer;
  while (size--)
    *cursor++ = 0;
}

// Display names, indexed by Template id. The first-setup choices match the
// <select> of the HTML portal (include/CaptivePortal.h); the rest name a board
// that already has one. A pointer table in flash: a switch would become a
// lookup table in .rodata, which the ESP8266 keeps in RAM.
const char kTemplateNone[] PROGMEM = "";
const char kTemplateDualLight[] PROGMEM = "Iluminação";
const char kTemplateDualSwitch[] PROGMEM = "Genérico";
const char kTemplateCover[] PROGMEM = "Estores";
const char kTemplateGarage[] PROGMEM = "Portão";
const char kTemplateHan[] PROGMEM = "Contador HAN";
const char kTemplateGarden[] PROGMEM = "Jardim";
const char kTemplateWaterMeter[] PROGMEM = "Contador de água";
const char kTemplateTofDistance[] PROGMEM = "Distância laser";
const char kTemplateBoiler[] PROGMEM = "Aquecimento Central";
const char kTemplateThermostat[] PROGMEM = "Termostato";
const char kTemplateLedStrip[] PROGMEM = "Fita LED";
const char kTemplateMotor[] PROGMEM = "Onofre Motor";
const char *const kTemplateNames[] PROGMEM = {
    kTemplateNone,       // NO_TEMPLATE
    kTemplateDualLight,  // DUAL_LIGHT
    kTemplateDualSwitch, // DUAL_SWITCH
    kTemplateCover,      // COVER
    kTemplateGarage,     // GARAGE
    kTemplateHan,        // HAN_MODULE
    kTemplateGarden,     // GARDEN
    kTemplateWaterMeter, // WATER_METER
    kTemplateTofDistance, // TOF_DISTANCE
    kTemplateBoiler,     // BOILER
    kTemplateThermostat, // THERMOSTAT
    kTemplateLedStrip,   // LED_STRIP_BOARD
    kTemplateMotor,      // MOTOR
};
static_assert(sizeof(kTemplateNames) / sizeof(kTemplateNames[0]) == Template::MOTOR + 1,
              "one display name per Template value");

// A flash pointer on the ESP8266: wrap it in JSON_PGM().
const char *templateName(int templateId)
{
  if (templateId < 0 || templateId > Template::MOTOR)
    return kTemplateNone;
  return static_cast<const char *>(pgm_read_ptr(&kTemplateNames[templateId]));
}

void sendJson(AsyncWebServerRequest *request, int code, JsonDocument &doc)
{
  String body;
  serializeJson(doc, body);
  AsyncWebServerResponse *response = request->beginResponse(code, "application/json", body);
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

void sendError(AsyncWebServerRequest *request, int code, const char *errorPgm)
{
  JsonDocument doc;
  doc[JSON_KEY("error")] = JSON_PGM(errorPgm);
  sendJson(request, code, doc);
}

void sendBusy(AsyncWebServerRequest *request)
{
  JsonDocument doc;
  doc[JSON_KEY("error")] = JSON_KEY("busy");
  sendJson(request, 409, doc);
}

void sendState(AsyncWebServerRequest *request, int code, WifiState state, uint32_t ip)
{
  JsonDocument doc;
  doc[JSON_KEY("state")] = JSON_PGM(setupportal::wifiStateName(state));
  if (state == WifiState::CONNECTED && ip != 0)
    doc[JSON_KEY("ip")] = IPAddress(ip).toString();
  sendJson(request, code, doc);
}

void handleInfo(AsyncWebServerRequest *request)
{
  if (!config.waitBeginFeatureAccess("setupApi", kLeaseWaitMs))
  {
    sendBusy(request);
    return;
  }
  char chipId[sizeof(config.chipId)];
  char nodeId[sizeof(config.nodeId)];
  strlcpy(chipId, config.chipId, sizeof(chipId));
  strlcpy(nodeId, config.nodeId, sizeof(nodeId));
  const int templateId = config.templateId;
  const uint8_t flavorUi = flavorUiMask();
  config.endFeatureAccess();

  JsonDocument doc;
  doc[JSON_KEY("chipId")] = chipId;
  doc[JSON_KEY("version")] = VERSION;
  doc[JSON_KEY("fw")] = VERSION;
  doc[JSON_KEY("flavor")] = firmwareFlavor();
  doc[JSON_KEY("flavorLabel")] = firmwareFlavorLabel();
  doc[JSON_KEY("chip")] = chipFamilyName();
  flavorUiJson(doc[JSON_KEY("flavorUi")].to<JsonArray>(), flavorUi);
  doc[JSON_KEY("model")] = JSON_PGM(templateName(templateId));
  doc[JSON_KEY("mac")] = WiFi.macAddress();
  doc[JSON_KEY("name")] = nodeId;
  doc[JSON_KEY("needsTemplate")] = templateId == Template::NO_TEMPLATE && setupAsksTemplate();
  JsonArray templates = doc[JSON_KEY("templates")].to<JsonArray>();
  // Exactly the ids the HTML portal accepts on first setup, so the app can
  // never offer one that POST /api/wifi would then refuse.
  for (int id = Template::NO_TEMPLATE + 1; id <= Template::MOTOR; id++)
  {
    if (!isCaptiveTemplateAllowed(id))
      continue;
    JsonObject entry = templates.add<JsonObject>();
    entry[JSON_KEY("id")] = id;
    entry[JSON_KEY("name")] = JSON_PGM(templateName(id));
  }
  sendJson(request, 200, doc);
}

void appendNetworks(JsonDocument &doc, const Context *context)
{
  JsonArray list = doc[JSON_KEY("networks")].to<JsonArray>();
  for (size_t i = 0; i < context->networkCount; i++)
  {
    JsonObject entry = list.add<JsonObject>();
    entry[JSON_KEY("ssid")] = String(context->networks[i].ssid);
    entry[JSON_KEY("rssi")] = context->networks[i].rssi;
    entry[JSON_KEY("secure")] = context->networks[i].secure;
  }
}

void handleScan(AsyncWebServerRequest *request)
{
  Context *context = portal;
  JsonDocument doc;
  int code = 202;
  {
    Lock lock(context);
    const bool joinBusy = context->phase != Phase::NONE;
    const bool fresh = context->scanValid && millis() - context->scanAt < kScanFreshMs;
    if (!context->scanRunning && !context->scanRequested && context->scanValid && (fresh || joinBusy))
    {
      // While a join holds the radio a new scan cannot start: an older list
      // is more useful than none.
      appendNetworks(doc, context);
      code = 200;
    }
    else
    {
      // The main loop starts it (once the radio is free); this only asks.
      if (!context->scanRunning)
        context->scanRequested = true;
      doc[JSON_KEY("scanning")] = true;
    }
  }
  sendJson(request, code, doc);
}

void handleStatus(AsyncWebServerRequest *request)
{
  Context *context = portal;
  WifiState state;
  uint32_t ip;
  {
    Lock lock(context);
    state = context->state;
    ip = context->ip;
    if (context->phase == Phase::HOLDING && !context->statusRead)
    {
      // The restart grace period starts with the first read of the final
      // answer, so a phone that had to rejoin the AP after it changed channel
      // still gets it.
      context->statusRead = true;
      context->firstReadAt = millis();
    }
  }
  sendState(request, 200, state, ip);
}

void handleWifi(AsyncWebServerRequest *request)
{
  Context *context = portal;
  const char *body = static_cast<const char *>(request->_tempObject);
  if (body == nullptr && request->contentLength() > kMaxBodyBytes)
  {
    sendError(request, 400, setupportal::requestErrorName(RequestError::TOO_LONG));
    return;
  }

  JsonDocument doc;
  if (body != nullptr)
  {
    // The reader type the rest of the firmware already instantiates on each
    // family (AsyncJson's on the ESP8266), so no second deserializer is linked.
#ifdef ESP8266
    deserializeJson(doc, reinterpret_cast<uint8_t *>(request->_tempObject));
#else
    deserializeJson(doc, body);
#endif
    // The document holds its own copies; the raw body (password included)
    // goes now, whatever this request answers.
    secureWipe(static_cast<char *>(request->_tempObject), strlen(body));
  }
  // A body that is not JSON, or has no SSID string, has no SSID.
  const char *ssid = doc[JSON_KEY("ssid")].is<const char *>() ? doc[JSON_KEY("ssid")].as<const char *>() : "";
  const char *password =
      doc[JSON_KEY("password")].is<const char *>() ? doc[JSON_KEY("password")].as<const char *>() : "";
  JsonVariantConst templateValue = doc[JSON_KEY("template")];
  const bool templateGiven = !templateValue.isNull();
  const bool templateIsInteger = templateValue.is<int>();
  const int templateId = templateIsInteger ? templateValue.as<int>() : 0;
  const bool templateAllowed =
      templateIsInteger && templateId != Template::NO_TEMPLATE && isCaptiveTemplateAllowed(templateId);

  String name;
  const bool hasName = doc[JSON_KEY("name")].is<const char *>();
  if (hasName)
  {
    name = doc[JSON_KEY("name")].as<const char *>();
    normalize(name);
  }

  // The lease answers "is configuration busy" and guards templateId, which
  // decides whether this board still needs a template.
  if (!config.waitBeginFeatureAccess("setupApi", kLeaseWaitMs))
  {
    sendBusy(request);
    return;
  }
  const bool needsTemplate = config.templateId == Template::NO_TEMPLATE && setupAsksTemplate();
  config.endFeatureAccess();

  const RequestError error = setupportal::validateRequest(
      strlen(ssid), strlen(password), needsTemplate, templateGiven, templateAllowed);
  if (error != RequestError::NONE)
  {
    sendError(request, 400, setupportal::requestErrorName(error));
    return;
  }

  bool accepted = false;
  {
    Lock lock(context);
    // Busy while a join is under way or holding for its restart, and while
    // JustWifi retrying a saved network owns the station (up to ~10 s).
    accepted = context->phase == Phase::NONE && !justWifiJoinInProgress();
    if (accepted)
    {
      PendingJoin &pending = context->pending;
      secureWipe(pending.password, sizeof(pending.password));
      strlcpy(pending.ssid, ssid, sizeof(pending.ssid));
      strlcpy(pending.password, password, sizeof(pending.password));
      pending.hasName = hasName && name.length() > 0;
      strlcpy(pending.name, pending.hasName ? name.c_str() : "", sizeof(pending.name));
      pending.hasTemplate = needsTemplate;
      pending.templateId = needsTemplate ? templateId : 0;
      context->phase = Phase::WAITING;
      context->state = WifiState::CONNECTING;
      context->phaseStartedAt = millis();
      context->justWifiPaused = false;
      context->evidence = AttemptEvidence();
      context->ip = 0;
      context->statusRead = false;
    }
  }
  if (!accepted)
  {
    sendBusy(request);
    return;
  }
#ifdef DEBUG_ONOFRE
  // Never the password itself: only whether there is one, and its length.
  Log.notice("%s Setup API: join requested ssid=%s password=%s(%u) template=%d" CR, tags::wifi,
             ssid, strlen(password) > 0 ? "***" : "<open>",
             static_cast<unsigned>(strlen(password)), templateId);
#endif
  sendState(request, 202, WifiState::CONNECTING, 0);
}

enum class Route : uint8_t
{
  NONE,
  INFO,
  SCAN,
  WIFI,
  STATUS
};

Route routeOf(const AsyncWebServerRequest *request)
{
  const char *url = request->url().c_str();
  if (strcmp_P(url, PSTR("/api/info")) == 0)
    return Route::INFO;
  if (strcmp_P(url, PSTR("/api/scan")) == 0)
    return Route::SCAN;
  if (strcmp_P(url, PSTR("/api/wifi")) == 0)
    return Route::WIFI;
  if (strcmp_P(url, PSTR("/api/wifi/status")) == 0)
    return Route::STATUS;
  return Route::NONE;
}

// ---------------------------------------------------------------------------
// Main-loop side
// ---------------------------------------------------------------------------

void harvestScan(Context *context, int16_t found)
{
  Lock lock(context);
  if (context->networks == nullptr)
    context->networks = static_cast<ScannedNetwork *>(calloc(kMaxNetworks, sizeof(ScannedNetwork)));
  size_t count = 0;
  if (context->networks != nullptr)
  {
    for (int16_t i = 0; i < found; i++)
    {
      String ssid;
      uint8_t encryption = 0;
      int32_t rssi = 0;
      uint8_t *bssid = nullptr;
      int32_t channel = 0;
#ifdef ESP8266
      bool hidden = false;
      if (!WiFi.getNetworkInfo(i, ssid, encryption, rssi, bssid, channel, hidden))
        continue;
      const bool secure = encryption != ENC_TYPE_NONE;
#else
      if (!WiFi.getNetworkInfo(i, ssid, encryption, rssi, bssid, channel))
        continue;
      const bool secure = encryption != WIFI_AUTH_OPEN;
#endif
      ScannedNetwork candidate = {};
      strlcpy(candidate.ssid, ssid.c_str(), sizeof(candidate.ssid));
      candidate.rssi = static_cast<int8_t>(constrain(rssi, -127, 0));
      candidate.secure = secure;
      candidate.channel = static_cast<uint8_t>(channel);
      if (bssid != nullptr)
        memcpy(candidate.bssid, bssid, sizeof(candidate.bssid));
      count = setupportal::mergeScannedNetwork(context->networks, count, kMaxNetworks, candidate);
    }
    setupportal::sortByRssi(context->networks, count);
  }
  context->networkCount = static_cast<uint8_t>(count);
  context->scanValid = true;
  context->scanRunning = false;
  context->scanAt = millis();
}

#ifdef PORTAL_SCAN_TRACE
#define SCAN_TRACE(...) Serial.printf(__VA_ARGS__)
#else
#define SCAN_TRACE(...)
#endif
void serviceScan(Context *context, uint32_t now)
{
#ifdef PORTAL_SCAN_TRACE
  static uint32_t lastTrace = 0;
  if (now - lastTrace > 2000)
  {
    lastTrace = now;
    Serial.printf("[scan] t=%lu req=%d run=%d phase=%d jwJoin=%d complete=%d mode=%d sta=%d retries=%d valid=%d n=%d\n",
                  (unsigned long)now, context->scanRequested, context->scanRunning, (int)context->phase,
                  justWifiJoinInProgress(), (int)WiFi.scanComplete(), (int)WiFi.getMode(), (int)WiFi.status(),
                  context->scanRetries, context->scanValid, context->networkCount);
  }
#endif
  bool start = false;
  bool running = false;
  uint32_t startedAt = 0;
  {
    Lock lock(context);
    // Never scan under a join: on one radio it would derail the attempt.
    if (context->scanRequested && !context->scanRunning && context->phase == Phase::NONE &&
        !justWifiJoinInProgress())
    {
      context->scanRequested = false;
      context->scanRunning = true;
      context->scanStartedAt = now;
      start = true;
    }
    running = context->scanRunning;
    startedAt = context->scanStartedAt;
  }
  if (start)
  {
    // setupCaptivePortal() starts a scan when the AP comes up: adopt it rather
    // than restarting it. Otherwise drop stale results and scan afresh (async,
    // hidden networks excluded: they have no SSID to show).
    const int16_t current = WiFi.scanComplete();
    bool unread = false;
    {
      Lock lock(context);
      unread = !context->scanValid;
    }
    if (current >= 0 && unread)
    {
      // The sweep started with the AP is done and nobody has read it yet: use it
      // instead of throwing it away and making the page wait for another one.
      SCAN_TRACE("[scan] START adopted finished results (%d)\n", (int)current);
    }
    else if (current != WIFI_SCAN_RUNNING)
    {
      WiFi.scanDelete();
      const int16_t started = WiFi.scanNetworks(true, false);
      SCAN_TRACE("[scan] START scanNetworks -> %d (mode=%d)\n", (int)started, (int)WiFi.getMode());
    }
    else
    {
      SCAN_TRACE("[scan] START adopted a running scan\n");
    }
    return;
  }
  if (!running)
    return;

  int16_t found = WiFi.scanComplete();
  if (found != WIFI_SCAN_RUNNING)
    SCAN_TRACE("[scan] DONE scanComplete -> %d after %lu ms\n", (int)found, (unsigned long)(now - startedAt));
#ifndef ESP8266
  // The ESP32 core gives up on a scan after 20 x its time per channel (6 s at the
  // default 300 ms) and reports WIFI_SCAN_FAILED, but with the setup AP up the
  // radio keeps going back to the AP's channel and a full sweep takes longer: the
  // driver still finishes and its results arrive a moment later. Starting another
  // scan meanwhile fails at once and leaves an empty list, so wait for it.
  const bool stillSweeping = found == WIFI_SCAN_RUNNING || found == WIFI_SCAN_FAILED;
#else
  const bool stillSweeping = found == WIFI_SCAN_RUNNING;
#endif
  if (stillSweeping)
  {
    if (now - startedAt <= kScanTimeoutMs)
      return;
    SCAN_TRACE("[scan] TIMEOUT\n");
    WiFi.scanDelete();
    found = 0;
  }
  if (found <= 0)
  {
    // WIFI_SCAN_FAILED, results taken by another owner, or a sweep that saw nothing:
    // sweep again before telling the page the list is empty.
    Lock lock(context);
    if (context->scanRetries < kScanEmptyRetries)
    {
      context->scanRetries++;
      context->scanRunning = false;
      context->scanRequested = true;
      WiFi.scanDelete();
      return;
    }
  }
  {
    Lock lock(context);
    context->scanRetries = 0;
  }
  harvestScan(context, found > 0 ? found : 0);
  WiFi.scanDelete();
}

// Give the radio back: stop the station, let JustWifi resume its own retries.
void endJoin(Context *context, WifiState result, bool dropStation)
{
  if (dropStation)
  {
    WiFi.disconnect();
    WiFi.enableSTA(false);
  }
#ifdef ESP32
  // Hand the station back to JustWifi with its strongest-AP scan.
  setStationScanStrongest(true);
#endif
  if (context->justWifiPaused)
    jw.enableSTA(true);
  Lock lock(context);
  secureWipe(context->pending.password, sizeof(context->pending.password));
  context->justWifiPaused = false;
  context->phase = Phase::NONE;
  context->state = result;
#ifdef DEBUG_ONOFRE
  Log.notice("%s Setup API: join ended: %s" CR, tags::wifi, String(JSON_PGM(setupportal::wifiStateName(result))).c_str());
#endif
}

void startJoin(Context *context, uint32_t now)
{
  int32_t channel = 0;
  uint8_t bssid[6] = {};
  bool hinted = false;
  {
    Lock lock(context);
    const int index = setupportal::findNetwork(context->networks, context->networkCount, context->pending.ssid);
    if (index >= 0 && context->scanValid && now - context->scanAt < kJoinHintMaxAgeMs)
    {
      // Channel and BSSID of the strongest sighting let the station go straight
      // there instead of sweeping every channel -- a sweep is what makes an
      // ESP8266 soft AP drop its clients while the station searches.
      channel = context->networks[index].channel;
      memcpy(bssid, context->networks[index].bssid, sizeof(bssid));
      hinted = channel > 0;
    }
    context->evidence = AttemptEvidence();
    context->phase = Phase::JOINING;
    context->phaseStartedAt = now;
  }
  // Nothing about a trial join may reach flash: only a confirmed join is
  // stored, by ConfigOnofre::persist().
  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
#ifdef ESP32
  // The trial join keeps the fast scan: with the hint it goes straight to the
  // strongest sighting, and a full sweep would take the soft AP the app is on
  // off its channel for longer. The board restarts after a confirmed join and
  // then reconnects with the strongest-AP scan.
  setStationScanStrongest(false);
#endif
  const char *password = context->pending.password[0] != '\0' ? context->pending.password : nullptr;
  if (hinted)
    WiFi.begin(context->pending.ssid, password, channel, bssid);
  else
    WiFi.begin(context->pending.ssid, password);
}

void serviceJoin(Context *context, uint32_t now)
{
  Phase phase;
  uint32_t phaseStartedAt;
  {
    Lock lock(context);
    phase = context->phase;
    phaseStartedAt = context->phaseStartedAt;
  }

  switch (phase)
  {
  case Phase::NONE:
  case Phase::DONE:
    return;

  case Phase::WAITING:
  {
    bool scanRunning;
    {
      Lock lock(context);
      scanRunning = context->scanRunning;
    }
    if (justWifiJoinInProgress() || scanRunning)
    {
      if (now - phaseStartedAt > kStartWaitMs)
        endJoin(context, WifiState::FAILED, false);
      return;
    }
    if (!context->justWifiPaused)
    {
      // Stop JustWifi from starting its own join, then let one jw.loop() pass
      // run: a join it had already scheduled shows up as busy on the next pass.
      jw.enableSTA(false);
      context->justWifiPaused = true;
      return;
    }
    if (WiFi.status() == WL_CONNECTED)
    {
      // JustWifi reconnected to the saved network meanwhile: the board is
      // online and leaving setup on its own. Do not tear that link down.
      endJoin(context, WifiState::FAILED, false);
      return;
    }
    startJoin(context, now);
    return;
  }

  case Phase::JOINING:
  {
    if (WiFi.status() == WL_CONNECTED && static_cast<uint32_t>(WiFi.localIP()) != 0)
    {
      Lock lock(context);
      context->phase = Phase::COMMITTING;
      context->phaseStartedAt = now;
      return;
    }
    AttemptEvidence evidence;
    {
      Lock lock(context);
#ifdef ESP8266
      // The SDK's own verdict, for reasons it reports only through status().
      const wl_status_t status = WiFi.status();
      if (status == WL_WRONG_PASSWORD)
        context->evidence.statusWrongPassword = true;
      else if (status == WL_NO_SSID_AVAIL)
        context->evidence.statusNoAp = true;
#endif
      evidence = context->evidence;
    }
    const WifiState decision = setupportal::decideAttempt(evidence, now - phaseStartedAt);
    if (decision != WifiState::CONNECTING)
    {
      endJoin(context, decision, true);
    }
    return;
  }

  case Phase::COMMITTING:
  {
    if (!config.tryBeginFeatureAccess("setupApi"))
    {
      if (now - phaseStartedAt > kCommitWaitMs)
        endJoin(context, WifiState::FAILED, true);
      return;
    }
    const PendingJoin &pending = context->pending;
    // loadTemplate() refuses before touching the feature graph, so a refusal
    // here leaves the live configuration exactly as it was.
    if (pending.hasTemplate && !config.loadTemplate(pending.templateId))
    {
      config.endFeatureAccess();
      endJoin(context, WifiState::FAILED, true);
      return;
    }
    if (pending.hasName)
      strlcpy(config.nodeId, pending.name, sizeof(config.nodeId));
    strlcpy(config.wifiSSID, pending.ssid, sizeof(config.wifiSSID));
    strlcpy(config.wifiSecret, pending.password, sizeof(config.wifiSecret));
    const bool stored = config.persist();
    // The lease stays held until the restart, as after the HTML form: the
    // in-memory configuration now differs from what the running features were
    // built from, and only a restart rebuilds them from the stored file. When
    // the write failed, the same restart rolls the draft back (the atomic
    // writer left the previous file intact).
    {
      Lock lock(context);
      secureWipe(context->pending.password, sizeof(context->pending.password));
      context->state = stored ? WifiState::CONNECTED : WifiState::FAILED;
      context->ip = stored ? static_cast<uint32_t>(WiFi.localIP()) : 0;
      context->connectedAt = now;
      context->phase = Phase::HOLDING;
    }
    if (!stored)
    {
      WiFi.disconnect();
      WiFi.enableSTA(false);
    }
    return;
  }

  case Phase::HOLDING:
  {
    bool restart;
    {
      Lock lock(context);
      restart = setupportal::shouldRestartAfterConnect(now - context->connectedAt, context->statusRead,
                                                       now - context->firstReadAt);
      if (restart)
        context->phase = Phase::DONE;
    }
    if (restart)
      config.requestRestart("configuracao inicial concluida");
    return;
  }
  }
}
} // namespace

void setupPortalBegin()
{
  if (portal != nullptr)
    return;
  Context *context = new Context();
#ifdef ESP32
  context->mutex = xSemaphoreCreateMutex();
  WiFi.onEvent(onStationDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
#endif
#ifdef ESP8266
  context->disconnectHandler = WiFi.onStationModeDisconnected(
      [](const WiFiEventStationModeDisconnected &event)
      { recordReason(static_cast<uint16_t>(event.reason)); });
#endif
  portal = context;
}

bool setupApiHandleRequest(AsyncWebServerRequest *request)
{
  const Route route = routeOf(request);
  if (route == Route::NONE)
    return false;
  if (portal == nullptr)
  {
    // Cannot happen on the AP (setupCaptivePortal() allocates the state when
    // the AP comes up), but never dereference a missing context.
    sendBusy(request);
    return true;
  }
  const bool get = request->method() == HTTP_GET;
  const bool post = request->method() == HTTP_POST;
  if (route == Route::INFO && get)
    handleInfo(request);
  else if (route == Route::SCAN && get)
    handleScan(request);
  else if (route == Route::WIFI && post)
    handleWifi(request);
  else if (route == Route::STATUS && get)
    handleStatus(request);
  else
  {
    JsonDocument doc;
    doc[JSON_KEY("error")] = JSON_KEY("method_not_allowed");
    sendJson(request, 405, doc);
  }
  return true;
}

void setupApiHandleBody(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index,
                        size_t total)
{
  if (total == 0 || total > kMaxBodyBytes || routeOf(request) != Route::WIFI)
    return;
  if (index == 0)
  {
    // Freed by the request's destructor (free()).
    request->_tempObject = calloc(total + 1, 1);
  }
  char *buffer = static_cast<char *>(request->_tempObject);
  if (buffer == nullptr || index + len > total)
    return;
  memcpy(buffer + index, data, len);
}

void setupPortalLoop()
{
  Context *context = portal;
  if (context == nullptr)
    return;
  const uint32_t now = millis();
  serviceScan(context, now);
  serviceJoin(context, now);
}

bool setupPortalOwnsStation()
{
  Context *context = portal;
  if (context == nullptr)
    return false;
  Lock lock(context);
  return context->phase == Phase::JOINING || context->phase == Phase::COMMITTING ||
         context->phase == Phase::HOLDING || context->phase == Phase::DONE;
}

#endif
