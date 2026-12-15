#include "Features.h"
#include "WebServer.h"
#include "CloudIO.h"
#include "HomeAssistantMqttDiscovery.h"
#include <cstdlib>
#include <memory>
#include <DNSServer.h>
#include "AsyncJson.h"
#include <ESPAsyncWebServer.h>

#include <ConfigOnofre.h>
#include "Templates.h"
#include "Irrigation.h"
#include "DeviceLog.h"
#include "BodySpool.h"
#ifndef ESP8266
#include "OtaWatchdog.h"
#endif
#include "LedStrip.h"
#include "SetupPortal.h"
#include "MqttBrokerDiscovery.h"
#if defined(ESP32) && defined(BOILER_SUPPORT)
#include "Boiler.h"
#include "RoomThermostat.h"
#endif
#include <LittleFS.h>
// STATIC WEBPANEL
#include "CaptivePortal.h"
#include "HtmlEscape.h"
#include "IndexHtml.h"
#include "StylesMinCss.h"
#include "IndexJs.h"

#ifdef ESP32
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <WiFiClientSecure.h>
#include "Update.h"
#endif
#ifdef ESP8266
#include <ESP8266httpUpdate.h>
#include <ESP8266mDNS.h>
#include <WiFiClientSecureBearSSL.h>
#include "OtaBootRetry.h"
#include "OtaImageCheck.h"
#endif
// Requests a person is waiting on wait for the feature lease instead of failing
// on the first collision. 300ms is far longer than any feature loop holds it,
// and short enough that a genuinely stuck lease still answers rather than
// hanging the connection.
static constexpr uint32_t kRequestLeaseWaitMs = 300;
extern ConfigOnofre config;

DNSServer dnsServer;
// AsyncWebServer::begin() returns void even when its underlying TCP listener
// cannot bind. OTA failure must reopen this same server, so expose only the
// listener state needed to retry instead of logging a false "started" message.
class ObservableAsyncWebServer : public AsyncWebServer
{
public:
  explicit ObservableAsyncWebServer(uint16_t port) : AsyncWebServer(port) {}
  bool isListening() { return _server.status() != 0; }
};

ObservableAsyncWebServer server(80);

// Keep the event endpoint in static storage on the ESP8266. Moving this object
// to the heap makes AP-to-STA transitions more fragmented exactly when MQTT and
// CloudIO allocate their transports. The server handlers are installed once
// and never reset, so AsyncWebServer never mistakes this object for deletable
// heap storage during the firmware lifetime.
AsyncEventSource events("/events");
static bool captiveHandlerConfigured = false;
static bool panelHandlersConfigured = false;

/**
 * Serve a PROGMEM blob (the gzipped web panel) through whichever
 * ESPAsyncWebServer is linked.
 *
 * The archived me-no-dev library only offers beginResponse_P; the maintained
 * ESP32Async fork dropped the _P variants, because on an ESP32 the flash is
 * memory-mapped and they no longer buy anything. Detecting the fork by its
 * version header keeps one source building against both, which matters while
 * the ESP8266 targets stay on the old one.
 */
static AsyncWebServerResponse *beginProgmemResponse(AsyncWebServerRequest *request, int code,
                                                   const char *contentType,
                                                   const uint8_t *content, size_t len)
{
#if defined(ASYNCWEBSERVER_VERSION_MAJOR)
  return request->beginResponse(code, contentType, content, len);
#else
  return request->beginResponse_P(code, contentType, content, len);
#endif
}

/* An over-the-air update used to be invisible: the panel asked for it, the reply
   came back immediately, and whatever happened next happened in the main loop with
   nobody watching. A failure looked exactly like a button that did nothing. This
   keeps enough state for the panel to show progress and, more importantly, to show
   the reason when it fails. */
OtaStatus otaStatus;

namespace
{
// Every target reboots after a failed update and journals the reason first, so
// the panel can still show it after the reboot.
constexpr const char *kOtaFailurePath = "/.ota-failure";
constexpr const char *kOtaFailureTempPath = "/.ota-failure.tmp";
}

static bool storeOtaFailureTextForRestart(const char *text)
{
  LittleFS.remove(kOtaFailureTempPath);
  File file = LittleFS.open(kOtaFailureTempPath, "w");
  if (!file)
    return false;
  const size_t length = strnlen(text, sizeof(otaStatus.error) - 1);
  const bool written = file.write(reinterpret_cast<const uint8_t *>(text), length) == length;
  file.close();
  if (!written)
  {
    LittleFS.remove(kOtaFailureTempPath);
    return false;
  }
  LittleFS.remove(kOtaFailurePath);
  if (!LittleFS.rename(kOtaFailureTempPath, kOtaFailurePath))
  {
    LittleFS.remove(kOtaFailureTempPath);
    return false;
  }
  return true;
}

bool storeOtaFailureForRestart()
{
  return storeOtaFailureTextForRestart(otaStatus.error);
}

#ifndef ESP8266
// Written before the download and replaced by the real outcome after it, so a
// board reset in the middle -- by the update watchdog or by its power -- tells
// the panel what happened instead of coming back with nothing to say.
bool journalOtaInterruption()
{
  return storeOtaFailureTextForRestart("Atualização interrompida: o equipamento reiniciou a meio");
}

void clearOtaFailureJournal()
{
  LittleFS.remove(kOtaFailureTempPath);
  LittleFS.remove(kOtaFailurePath);
}
#endif

void restoreOtaFailureStatus()
{
  File file = LittleFS.open(kOtaFailurePath, "r");
  if (!file)
    return;
  const size_t length = file.readBytes(otaStatus.error, sizeof(otaStatus.error) - 1);
  otaStatus.error[length] = '\0';
  file.close();
  LittleFS.remove(kOtaFailurePath);
  otaStatus.state = OtaState::FAILED;
  otaStatus.percent = 0;
}

void otaStatusJson(JsonVariant &root)
{
  JsonObject ota = root[F("ota")].to<JsonObject>();
  switch (otaStatus.state)
  {
  case OtaState::RUNNING:
    ota[F("state")] = F("running");
    break;
  case OtaState::FAILED:
    ota[F("state")] = F("failed");
    break;
  case OtaState::DONE:
    ota[F("state")] = F("done");
    break;
  default:
    ota[F("state")] = F("idle");
  }
  ota[F("percent")] = otaStatus.percent;
  if (otaStatus.error[0] != '\0')
    ota[F("error")] = otaStatus.error;
}

namespace
{
char webApiUser[sizeof(config.apiUser)] = {};
char webApiPassword[sizeof(config.apiPassword)] = {};

struct ManualUpdateState
{
  bool ownsUpdate;
  bool ownsFeatureAccess;
  bool authenticated;
  bool busy;
  bool failed;
  bool finalSeen;
  bool success;
};

AsyncWebServerRequest *manualUpdateOwner = nullptr;

ManualUpdateState *manualUpdateState(AsyncWebServerRequest *request)
{
  return static_cast<ManualUpdateState *>(request->_tempObject);
}

void abortManualUpdate()
{
#ifdef ESP8266
  // ESP8266's Updater has no public abort(). end(false) resets an incomplete,
  // failed or empty update and leaves the previous firmware bootable.
  (void)Update.end(false);
#else
  Update.abort();
#endif
}

} // namespace

// Also read by the setup JSON API (SetupPortal.cpp) for its template list.
bool isCaptiveTemplateAllowed(int templateId)
{
  // Keep this list aligned with the choices rendered by the non-HAN captive
  // form. A contiguous enum range would also admit HAN_MODULE, which is not a
  // valid user-selectable template on a general-purpose build.
  switch (static_cast<Template>(templateId))
  {
  case Template::NO_TEMPLATE:
  case Template::DUAL_LIGHT:
  case Template::DUAL_SWITCH:
  case Template::COVER:
  case Template::GARAGE:
  case Template::GARDEN:
  case Template::WATER_METER:
  case Template::TOF_DISTANCE:
    return true;
  default:
    return false;
  }
}

AutoUpdateResult performUpdate()
{
#ifdef DEBUG_ONOFRE
  Log.notice("%s Starting auto update make sure if this device is connected to the internet.", tags::system);
#endif
  otaStatus.state = OtaState::RUNNING;
  deviceLog("atualizacao pedida");
  otaStatus.percent = 0;
  otaStatus.error[0] = '\0';
#ifdef ESP8266
  // Device history is useful while the firmware runs, but its 3.5 KB buffer is
  // disposable across an update (success reboots; failure starts a fresh log).
  // Reclaim it before HTTPClient and BearSSL begin their allocation sequence.
  deviceLogReleaseForUpdate();
  // An image the ESP8266 cannot boot is refused before eboot is told to copy it.
  otaImageCheckInstall();
  ESPhttpUpdate.onProgress([](int done, int total)
                           { otaStatus.percent = total > 0 ? (int)((int64_t)done * 100 / total) : 0; });
#else
  // The restart is the caller's (main.cpp): it records why in the restart
  // report and runs under the update watchdog. The library's own restart did
  // neither, and a board that stalled there needed its power cut.
  httpUpdate.rebootOnUpdate(false);
  httpUpdate.onProgress([](int done, int total)
                        {
                          otawatchdog::feed();
                          otaStatus.percent = total > 0 ? (int)((int64_t)done * 100 / total) : 0; });
#endif
  const String otaUrl = String(constanstsCloudIO::otaUrl);
  const bool useHttps = otaUrl.startsWith("https://");
  t_httpUpdate_return ret;
#ifdef ESP8266
  int otaTlsErrorCode = 0;
  char otaTlsError[sizeof(otaStatus.error)] = {};
#endif
  if (useHttps)
  {
#ifdef ESP8266
#ifdef DEBUG_ONOFRE
    const uint32_t heapBeforeTls = ESP.getFreeHeap();
    const uint32_t maxBlockBeforeTls = ESP.getMaxFreeBlockSize();
    const uint8_t fragmentationBeforeTls = ESP.getHeapFragmentation();
    Log.notice("%s OTA TLS gate: heap=%u maxBlock=%u fragmentation=%u%% rssi=%d" CR,
               tags::system,
               heapBeforeTls,
               maxBlockBeforeTls,
               fragmentationBeforeTls,
               WiFi.RSSI());
#endif
    if (ESP.getFreeHeap() >= constanstsCloudIO::otaTlsMinimumFreeHeap &&
        ESP.getMaxFreeBlockSize() >= constanstsCloudIO::otaTlsMinimumMaxBlock)
    {
      BearSSL::WiFiClientSecure client;
      client.setInsecure();
      client.setBufferSizes(constanstsCloudIO::otaTlsReceiveBufferSize,
                            constanstsCloudIO::tlsTransmitBufferSize);
      ret = ESPhttpUpdate.update(client, otaUrl, String(VERSION));
      otaTlsErrorCode = client.getLastSSLError(otaTlsError, sizeof(otaTlsError));
#ifdef DEBUG_ONOFRE
      Log.notice("%s OTA TLS after: heap=%u maxBlock=%u fragmentation=%u%% sslError=%d detail=%s" CR,
                 tags::system,
                 ESP.getFreeHeap(),
                 ESP.getMaxFreeBlockSize(),
                 ESP.getHeapFragmentation(),
                 otaTlsErrorCode,
                 otaTlsError);
#endif
    }
    else
    {
      ret = HTTP_UPDATE_FAILED;
      otaTlsErrorCode = -1000;
      // Texts in flash: the ESP8266's static RAM is at its budget.
      char line[kDeviceLogLineSize];
      snprintf_P(line, sizeof(line), PSTR("atualizacao: heap %u B, bloco %u B"),
                 (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxFreeBlockSize());
      deviceLog("%s", line);
      if (!otabootretry::usedThisBoot())
      {
        // The device restarts after this failure anyway. A fresh boot has the
        // unfragmented heap this one lacks, so try once more there, before the
        // panel, MQTT, the cloud and the sensors take it (OtaBootRetry.h).
        otabootretry::request();
        strncpy_P(otaTlsError, PSTR("Pouca memória: a atualização continua após reiniciar"), sizeof(otaTlsError) - 1);
      }
      else
      {
        strncpy_P(otaTlsError, PSTR("Memória insuficiente para ligação TLS"), sizeof(otaTlsError) - 1);
      }
    }
#else
    WiFiClientSecure client;
    client.setInsecure();
#ifdef ESP32
    // Two minutes by default, longer than the update watchdog: a server that
    // accepts and then stalls must come back as an error the panel can show.
    client.setHandshakeTimeout(otawatchdog::kTlsHandshakeTimeoutSeconds);
    otawatchdog::feed();
    ret = httpUpdate.update(client, otaUrl, String(VERSION));
    otawatchdog::feed();
#endif
#endif
  }
  else
  {
    WiFiClient client;
#ifdef ESP8266
    ret = ESPhttpUpdate.update(client, otaUrl, String(VERSION));
#endif
#ifdef ESP32
    ret = httpUpdate.update(client, otaUrl, String(VERSION));
#endif
  }
  switch (ret)
  {
  case HTTP_UPDATE_FAILED:
    otaStatus.state = OtaState::FAILED;
    deviceLog("atualizacao falhou");
#ifdef ESP8266
    if (otaImageCheckRefused())
    {
      // Said before anything else: a TLS detail would hide that the server
      // handed over the wrong image.
      otaImageCheckReason(otaStatus.error, sizeof(otaStatus.error));
      deviceLog("%s", otaStatus.error);
    }
    else if (otaTlsErrorCode != 0 && otaTlsError[0] != '\0')
      strlcpy(otaStatus.error, otaTlsError, sizeof(otaStatus.error));
    else
      strlcpy(otaStatus.error, ESPhttpUpdate.getLastErrorString().c_str(), sizeof(otaStatus.error));
#else
    strlcpy(otaStatus.error, httpUpdate.getLastErrorString().c_str(), sizeof(otaStatus.error));
#endif
#ifdef DEBUG_ONOFRE
#ifdef ESP8266
    Log.notice("HTTP_UPDATE_FAILD Error (%d): %s\n", ESPhttpUpdate.getLastError(), ESPhttpUpdate.getLastErrorString().c_str());
#endif
#ifdef ESP32
    Log.notice("HTTP_UPDATE_FAILD Error (%d): %s\n", httpUpdate.getLastError(), httpUpdate.getLastErrorString().c_str());
#endif
#endif
    return AutoUpdateResult::FAILED;
  case HTTP_UPDATE_NO_UPDATES:
    otaStatus.state = OtaState::FAILED;
    strlcpy(otaStatus.error, "O servidor não ofereceu atualização", sizeof(otaStatus.error));
#ifdef DEBUG_ONOFRE
    Log.notice("HTTP_UPDATE_NO_UPDATES");
#endif
    return AutoUpdateResult::NO_UPDATE;
  case HTTP_UPDATE_OK:
    otaStatus.state = OtaState::DONE;
    otaStatus.percent = 100;
#ifndef ESP8266
    deviceLog("atualizacao gravada");
#endif
#ifdef DEBUG_ONOFRE
    Log.notice("HTTP_UPDATE_OK");
#endif
    return AutoUpdateResult::UPDATED;
  }
  otaStatus.state = OtaState::FAILED;
  strlcpy(otaStatus.error, "Resultado de atualização desconhecido", sizeof(otaStatus.error));
  return AutoUpdateResult::FAILED;
}

// The captive portal is unauthenticated, so it may only answer clients of the
// device's own access point. The library's ON_AP_FILTER does not check that: it
// calls any request whose local address is not the station's IPv4 an AP
// request. A connection over IPv6 never has that address, so with IPv6 enabled
// every neighbour on the LAN reached the portal -- the form that rewrites the
// Wi-Fi settings and restarts the board -- without a password. Match the AP's
// own address instead; an IPv6 address never equals an IPv4 one.
bool onAccessPointOnly(AsyncWebServerRequest *request)
{
  if ((WiFi.getMode() & WIFI_AP) == 0)
    return false;
  return request->client()->localIP() == WiFi.softAPIP();
}

class CaptiveRequestHandler : public AsyncWebHandler
{
public:
  CaptiveRequestHandler() {}
  virtual ~CaptiveRequestHandler() {}

  // Both generations again, and this one decides whether the handler runs at all:
  // in the archived fork canHandle() is non-const, in ESP32Async 3.x it is const.
  // With only the non-const version the C6 build overrides nothing, the base
  // returns false, and since setupCaptivePortal() resets the server and leaves
  // this handler alone on the AP, every request there answers 404 — the access
  // point comes up and the configuration page cannot be reached.
  bool canHandle(AsyncWebServerRequest *request)
  {
    return true;
  }
  bool canHandle(AsyncWebServerRequest *request) const
  {
    return true;
  }
  // AsyncWebServer 1.x uses a non-const virtual method, while the newer
  // ESP32Async API used by Arduino 3.x makes it const. Keep both overloads so
  // POST form bodies are parsed on every supported framework generation.
  bool isRequestHandlerTrivial()
  {
    return false;
  }
  bool isRequestHandlerTrivial() const
  {
    return false;
  }
  void restart()
  {
    config.requestRestart("pedido no painel local");
  }
#ifdef ONOFRE_SETUP_PORTAL_API
  // The setup JSON API for the apps shares this handler (and its AP-only
  // filter) instead of registering its own: one handler object less on the
  // heap and no extra vtable in the ESP8266's RAM.
  void handleBody(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total)
  {
    setupApiHandleBody(request, data, len, index, total);
  }
#endif
  void handleRequest(AsyncWebServerRequest *request)
  {
#ifdef ONOFRE_SETUP_PORTAL_API
    if (setupApiHandleRequest(request))
      return;
#endif
#ifdef ESP8266
    // A phone on the setup network probes it again and again. With the AP, a
    // scan and a station still retrying, the 4 KB below was not always there,
    // and the failed new[] aborted the board ("abort oom 4096B" in
    // AsyncResponseStream, 9.248): a device whose setup network kept
    // disappearing. A busy answer lets the phone ask again instead.
    if (ESP.getMaxFreeBlockSize() < 4096 + 1536)
    {
      request->send(503);
      return;
    }
#endif
    // One modest allocation avoids the repeated grow/copy cycle that could
    // silently truncate the ESP8266 response before the form was appended.
    AsyncResponseStream *response = request->beginResponseStream("text/html", 4096);
    response->addHeader("Cache-Control", "no-store");
    if (!config.waitBeginFeatureAccess("captive", kRequestLeaseWaitMs))
    {
#ifdef DEBUG_ONOFRE
      Log.error("%s Captive portal refused: lease held by %s for %ums" CR,
                tags::system, config.featureAccessOwnerName(),
                config.featureAccessHeldMs());
#endif
      response->setCode(409);
      response->print("Feature configuration is busy; retry shortly.");
      request->send(response);
      return;
    }

    bool store = false;
    const bool isSubmission = request->method() == HTTP_POST;
    const AsyncWebParameter *ssidParam = isSubmission ? request->getParam("s", true) : nullptr;
    const AsyncWebParameter *nameParam = isSubmission ? request->getParam("i", true) : nullptr;
    const AsyncWebParameter *passwordParam = isSubmission ? request->getParam("p", true) : nullptr;
    const AsyncWebParameter *templateParam = isSubmission ? request->getParam("t", true) : nullptr;
#ifdef DEBUG_ONOFRE
    if (isSubmission)
    {
      Log.notice("[CAPTIVE] POST fields: wifi=%d name=%d password=%d template=%d" CR,
                 ssidParam != nullptr, nameParam != nullptr,
                 passwordParam != nullptr, templateParam != nullptr);
    }
#endif
    response->print(FPSTR(HTTP_HEADER));
    response->print(FPSTR(HTTP_SCRIPT));
    response->print(FPSTR(HTTP_STYLE));
    response->print(FPSTR(HTTP_CAPTIVE_BODY_START));
    if (ssidParam != nullptr && nameParam != nullptr &&
        ssidParam->value().length() > 0 && nameParam->value().length() > 0)
    {
      String n_name = config.chipId;
      n_name = nameParam->value();
      normalize(n_name);
      if (n_name.isEmpty())
        n_name = config.chipId;

      // A configured device also enters captive mode when only its Wi-Fi is
      // unavailable. Its selector is hidden, but browsers still submit the
      // hidden field with value 0. Preserve the installed feature graph in that
      // recovery flow; templates are selectable only during first setup.
      bool invalidTemplate = false;
      if (config.templateId == Template::NO_TEMPLATE)
      {
        // A first-time setup must explicitly submit one of the choices shown by
        // the form. Configured devices skip this block and preserve their
        // installed feature graph even though browsers submit hidden t=0.
        invalidTemplate = templateParam == nullptr;
        if (!invalidTemplate)
        {
          String templateValue = templateParam->value();
          templateValue.trim();
          const int templateId = templateValue.toInt();
          invalidTemplate = templateValue != String(templateId) ||
                            !isCaptiveTemplateAllowed(templateId) ||
                            !config.loadTemplate(templateId);
        }
      }
      if (invalidTemplate)
      {
        config.endFeatureAccess();
        response->setCode(400);
        response->print(FPSTR(HTTP_CAPTIVE_INVALID));
        response->print(FPSTR(HTTP_END));
        request->send(response);
        return;
      }

      // Commit identity and Wi-Fi fields only after every submitted option has
      // validated. An invalid template must not leave a partial in-memory
      // configuration that a later, unrelated save could persist.
      strlcpy(config.nodeId, n_name.c_str(), sizeof(config.nodeId));
      strlcpy(config.wifiSSID, ssidParam->value().c_str(), sizeof(config.wifiSSID));

      if (passwordParam != nullptr)
      {
        strlcpy(config.wifiSecret, passwordParam->value().c_str(), sizeof(config.wifiSecret));
      }
      else
      {
        strlcpy(config.wifiSecret, "", sizeof(config.wifiSecret));
      }
      store = true;
    }

    if (!isSubmission && request->hasArg("sc"))
    {
      int n = WiFi.scanComplete();
      if (n == -2)
      {
        WiFi.scanNetworks(true);
      }
      else if (n)

      {
        int indices[n];
        for (int i = 0; i < n; i++)
        {
          indices[i] = i;
        }
        for (int i = 0; i < n; i++)
        {
          for (int j = i + 1; j < n; j++)
          {
            if (WiFi.RSSI(indices[j]) > WiFi.RSSI(indices[i]))
            {
              std::swap(indices[i], indices[j]);
            }
          }
        }

        // display networks in page
        String scan = "<div class=\"sc\">";
        for (int i = 0; i < n; i++)
        {
          if (indices[i] == -1)
            continue; // skip dups
          String item = FPSTR(HTTP_ITEM);
          String rssiQ;
          rssiQ += rssiToWiFiQuality(WiFi.RSSI(indices[i]));
          item.replace("{r}", rssiQ);

#ifdef ESP32
          uint8_t encType = WIFI_AUTH_OPEN;
#endif
#ifdef ESP8266
          uint8_t encType = ENC_TYPE_NONE;
#endif
          if (WiFi.encryptionType(indices[i]) != encType)
          {
            item.replace("{i}", "l");
          }
          else
          {
            item.replace("{i}", "");
          }
          // The SSID is chosen by whoever runs the network: escape it, and
          // substitute it last so a name like "{r}" stays literal text.
          String ssidHtml;
          htmlEscapeAppend(ssidHtml, WiFi.SSID(indices[i]).c_str());
          item.replace("{v}", ssidHtml);
          scan += item;
        }
        WiFi.scanDelete();
        if (WiFi.scanComplete() == -2)
        {
          WiFi.scanNetworks(true);
        }
        scan += "</div>";
        response->print(scan.c_str());
      }
    }
    if (!store)
    {
      if (isSubmission)
      {
        response->setCode(400);
        response->print(FPSTR(HTTP_CAPTIVE_INVALID));
      }
      String form = FPSTR(HTTP_FORM_START);
      String nameHtml;
      htmlEscapeAppend(nameHtml, config.nodeId);
      form.replace("{n}", nameHtml);
      if (config.templateId == 0)
      {
        form.replace("class='hide'", "");
      }
      response->print(form);
      response->print(FPSTR(HTTP_END));
    }
    if (store)
    {
      if (config.persist())
      {
        String storedR = FPSTR(HTTP_SAVED);
        String nameHtml;
        htmlEscapeAppend(nameHtml, config.nodeId);
        String address(F("http://"));
        address += nameHtml;
        address += F(".local");
        storedR.replace("{o}", address);
        response->print(storedR.c_str());
      }
      else
      {
        response->setCode(507);
        response->print(F("<p>Não foi possível guardar. A configuração anterior será reposta.</p>"));
      }
      response->print(FPSTR(HTTP_END));
      response->addHeader("Connection", "close");
      request->onDisconnect([]()
                            { config.requestRestart("pedido no painel local"); });
      // Keep ownership until the response closes and the requested restart
      // rebuilds every feature from the stored configuration.
    }
    else
    {
      config.endFeatureAccess();
    }
    request->send(response);
  }
};

// Route paths: the handler copies the path into its own String, so on the
// ESP8266 the literal can stay in flash and only that copy reaches RAM. A
// temporary lives until the end of the registering statement, long enough.
// SpooledJsonHandler keeps the pointer, so its two routes stay literals.
#ifdef ESP8266
#define ROUTE(path) String(F(path)).c_str()
#else
#define ROUTE(path) path
#endif

// The cause is a flash string: every caller passes a literal.
AsyncJsonResponse *errorResponse(const __FlashStringHelper *cause, int status = 400)
{
  AsyncJsonResponse *responseError = new AsyncJsonResponse();
  JsonVariant &root = responseError->getRoot();
  root[F("cause")] = cause;
  responseError->setCode(status);
  responseError->setLength();
  return responseError;
}

enum class ConfigPayload
{
  OK,
  NO_MEMORY,
  UNSTABLE
};

// Serializes a built document into payload, or reports why it cannot. A
// document that ran out of memory, or a String that could not grow to hold it,
// used to go out as an empty 200 the panel read as a null configuration.
// Pretty output is kept when it fits; compact is the fallback that needs less.
// A size that changes between measuring and writing means a value points at
// memory that moved underneath (a linked string): never send that as JSON.
// The document is emptied once written, whatever the outcome: the reply needs
// only the text. Kept alive until the handler returned, the two together left
// an ESP8266 with ten-odd features under 3 KB to send it with, and the library
// then sent a corrupted reply (a missing piece, or no status line at all).
ConfigPayload serializeConfigPayload(JsonDocument &document, String &payload)
{
  if (document.overflowed() || document.isNull())
  {
    document.clear();
    return ConfigPayload::NO_MEMORY;
  }
  // Compact, never pretty: the indentation made the payload about a third
  // larger, and on an ESP8266 that third is the difference between a panel
  // that loads and one that stalls. The panel formats the backup it saves.
  const size_t expected = measureJson(document);
  if (!payload.reserve(expected))
  {
    document.clear();
    return ConfigPayload::NO_MEMORY;
  }
  const size_t written = serializeJson(document, payload);
  document.clear();
  if (written == expected)
    return ConfigPayload::OK;
#ifdef DEBUG_ONOFRE
  Log.error("%s config payload: wrote %u of %u measured" CR, tags::system,
            static_cast<unsigned>(written), static_cast<unsigned>(expected));
#endif
  return ConfigPayload::UNSTABLE;
}

// The raw body of a JSON request stays allocated until the request is
// destroyed, but ArduinoJson 7 copied every string out of it while parsing, so
// once the handler runs it is dead weight: the whole configuration, held a
// second time through the most memory-hungry handler there is. Freed early,
// it leaves an ESP8266 that much more room to save.
static void releaseRequestBody(AsyncWebServerRequest *request)
{
  if (request->_tempObject != nullptr)
  {
    free(request->_tempObject);
    request->_tempObject = nullptr;
  }
}

// A JSON reply streamed from the one copy the caller built. beginResponse(code,
// type, String) copies the body into the response and again next to the
// headers; on an ESP8266 short of memory a failed copy went out as 200 with an
// empty body, which the panel could only show as a page that never loads.
static AsyncWebServerResponse *streamedJson(AsyncWebServerRequest *request, String &payload)
{
  auto body = std::make_shared<String>(std::move(payload));
  return request->beginResponse(
      "application/json", body->length(),
      [body](uint8_t *buffer, size_t maxLen, size_t index) -> size_t
      {
        const size_t left = index < body->length() ? body->length() - index : 0;
        const size_t chunk = left < maxLen ? left : maxLen;
        memcpy(buffer, body->c_str() + index, chunk);
        return chunk;
      });
}

static uint32_t largestFreeBlock()
{
#ifdef ESP32
  return ESP.getMaxAllocHeap();
#else
  return ESP.getMaxFreeBlockSize();
#endif
}

// 507 with the heap figures, so the panel can say why instead of going blank.
void sendOutOfMemory(AsyncWebServerRequest *request, const __FlashStringHelper *cause)
{
#ifdef DEBUG_ONOFRE
  Log.error("%s %s: %s (free %u, largest %u)" CR, tags::system, request->url().c_str(), String(cause).c_str(),
            static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(largestFreeBlock()));
#endif
  AsyncJsonResponse *response = errorResponse(cause, 507);
  JsonVariant &root = response->getRoot();
  root[F("result")] = F("noMemory");
  root[F("freeHeap")] = ESP.getFreeHeap();
  root[F("largestBlock")] = largestFreeBlock();
  response->setLength();
  request->send(response);
}

void sendFeatureBusy(AsyncWebServerRequest *request)
{
#ifdef DEBUG_ONOFRE
  Log.error("%s %s refused: lease held by %s for %ums" CR, tags::system,
            request->url().c_str(), config.featureAccessOwnerName(),
            config.featureAccessHeldMs());
#endif
  request->send(errorResponse(F("Feature configuration is busy; retry shortly"), 409));
}

bool authorizeRequest(AsyncWebServerRequest *request, bool sendFailure = true,
                      bool *featureBusy = nullptr)
{
#if WEB_SECURE_ON
  if (featureBusy != nullptr)
    *featureBusy = false;
  // These buffers are captured before feature tasks start and remain immutable
  // for the boot. API credential edits force a controlled restart, so static
  // Web assets never contend with sensor/actuator work merely to authenticate.
  if (!request->authenticate(webApiUser, webApiPassword, REALM))
  {
    if (sendFailure)
      request->requestAuthentication(REALM);
    return false;
  }
#else
  (void)request;
  (void)sendFailure;
  (void)featureBusy;
#endif
  return true;
}

void initializeWebAuthCredentials()
{
  strlcpy(webApiUser, config.apiUser, sizeof(webApiUser));
  strlcpy(webApiPassword, config.apiPassword, sizeof(webApiPassword));
}

namespace
{
// Where each spooled body is kept while it arrives. In flash, like every new
// text here: the ESP8266's static RAM is at its budget.
const char kConfigBodyPath[] PROGMEM = "/config.body";
const char kRestoreBodyPath[] PROGMEM = "/restore.body";
// What the library handler accepted, so nothing a client sent before is
// refused now.
constexpr size_t kMaxSpooledBody = 16384;

/**
 * POST /config and POST /restore: the whole configuration in one request.
 *
 * Unlike AsyncCallbackJsonWebHandler, nothing is kept for a request that is
 * not authorized, the body goes to a file as it arrives, and it is parsed from
 * that file once complete, so the body and its document are never in RAM at
 * the same time. See BodySpool.h for why: on an ESP8266 the library's way left
 * a full save from the panel and a restore without the memory to parse.
 */
class SpooledJsonHandler : public AsyncWebHandler
{
public:
  using Callback = void (*)(AsyncWebServerRequest *request, JsonVariant json);

  SpooledJsonHandler(const char *uri, PGM_P path, Callback onJson)
      : uri(uri), path(path), onJson(onJson) {}

  // Both library generations, as CaptiveRequestHandler: canHandle() and
  // isRequestHandlerTrivial() are non-const in the archived fork the ESP8266
  // builds use and const in ESP32Async 3.x (the C6 builds).
  bool canHandle(AsyncWebServerRequest *request) { return accepts(request); }
  bool canHandle(AsyncWebServerRequest *request) const { return accepts(request); }

  void handleBody(AsyncWebServerRequest *request, uint8_t *data, size_t len,
                  size_t index, size_t total) override
  {
    if (index == 0 &&
        spool.claim(request, authorizeRequest(request, false), total, kMaxSpooledBody, millis()))
    {
      char file[16];
      fileName(file);
      request->_tempFile = LittleFS.open(file, "w");
      if (!request->_tempFile)
        spool.stored(false, 0);
    }
    if (!spool.next(request, index, len))
      return;
    spool.stored(request->_tempFile.write(data, len) == len, len);
  }

  void handleRequest(AsyncWebServerRequest *request) override
  {
    const bodyspool::Verdict verdict =
        spool.finish(request, authorizeRequest(request, false), request->contentLength(),
                     kMaxSpooledBody);
    if (request->_tempFile)
      request->_tempFile.close();
    char file[16];
    fileName(file);
    if (verdict != bodyspool::Verdict::PARSE)
    {
      if (spool.owns(request))
      {
        LittleFS.remove(file);
        spool.release(request);
      }
      if (verdict == bodyspool::Verdict::CHALLENGE)
        authorizeRequest(request); // answers with the digest challenge
      else if (verdict == bodyspool::Verdict::BUSY)
        sendFeatureBusy(request);
      else
        request->send(bodyspool::statusOf(verdict));
      return;
    }

    JsonDocument document;
    DeserializationError error = DeserializationError::IncompleteInput;
    File body = LittleFS.open(file, "r");
    if (body)
    {
      error = deserializeJson(document, body);
      body.close();
    }
    // Hands back what the last pool did not use: the request is held through
    // the whole save, the most memory-hungry work there is.
    document.shrinkToFit();
    LittleFS.remove(file);
    spool.release(request);
    if (error == DeserializationError::NoMemory)
    {
      sendOutOfMemory(request, F("Not enough memory to read the configuration"));
      return;
    }
    if (error)
    {
      request->send(400);
      return;
    }
    onJson(request, document.as<JsonVariant>());
  }

  bool isRequestHandlerTrivial() { return false; }
  bool isRequestHandlerTrivial() const { return false; }

private:
  bool accepts(AsyncWebServerRequest *request) const
  {
    // The same requests the library handler took, so routing is unchanged.
    const auto method = request->method();
    if (!(method == HTTP_POST || method == HTTP_PUT || method == HTTP_PATCH))
      return false;
    const String &url = request->url();
    const size_t uriLength = strlen(uri);
    if (strncmp(url.c_str(), uri, uriLength) != 0 ||
        (url.length() != uriLength && url.charAt(uriLength) != '/'))
      return false;
    if (!request->contentType().equalsIgnoreCase("application/json"))
      return false;
    request->addInterestingHeader("ANY");
    return true;
  }

  void fileName(char (&out)[16]) const
  {
    strncpy_P(out, path, sizeof(out) - 1);
    out[sizeof(out) - 1] = '\0';
  }

  const char *uri;
  PGM_P path;
  Callback onJson;
  bodyspool::Spool spool;
};
} // namespace

void loadWebPanel()
{
  // HTML
  server.on(ROUTE("/"), HTTP_GET, [](AsyncWebServerRequest *request)
            {
              if (!authorizeRequest(request))
                return;
              AsyncWebServerResponse *response = beginProgmemResponse(request, 200, "text/html", index_html, sizeof(index_html));
              response->addHeader("Content-Encoding", "gzip");
              // After OTA the browser must fetch the document containing the
              // new versioned JS/CSS URLs. Caching this HTML could reopen the
              // previous panel even after the new firmware was confirmed.
              response->addHeader("Cache-Control", "no-store");
              request->send(response); });

  // JS
  server.on(ROUTE("/js/index.js"), HTTP_GET, [](AsyncWebServerRequest *request)
            {
    if (!authorizeRequest(request))
      return;
    AsyncWebServerResponse *response = beginProgmemResponse(request, 200, "application/javascript", index_js, sizeof(index_js));
    response->addHeader("Content-Encoding", "gzip");
    response->addHeader("Cache-Control", "no-store");
    request->send(response); });

  // CSS
  server.on(ROUTE("/css/styles.css"), HTTP_GET, [](AsyncWebServerRequest *request)
            {
    if (!authorizeRequest(request))
      return;
    AsyncWebServerResponse *response = beginProgmemResponse(request, 200, "text/css", styles_min_css, sizeof(styles_min_css));
    response->addHeader("Content-Encoding", "gzip");
    response->addHeader("Cache-Control", "max-age=600");
    request->send(response); });
}

void loadAPI()
{
  /*EXPORT FULL NON-SECRET BACKUP*/
  server.on(ROUTE("/backup"), HTTP_GET, [](AsyncWebServerRequest *request)
            {
    if (!authorizeRequest(request))
      return;
    if (!config.waitBeginFeatureAccess("web", kRequestLeaseWaitMs))
    {
      sendFeatureBusy(request);
      return;
    }
    JsonDocument document;
    JsonVariant root = document.to<JsonObject>();
    // A backup that could not read the kept features back from the stored
    // file is refused like one that ran out of memory: same answer, no new
    // string in the ESP8266's static RAM.
    const bool complete = config.backup(root);
    if (!complete || document.overflowed())
    {
      config.endFeatureAccess();
      request->send(errorResponse(F("Not enough memory to create backup"), 507));
      return;
    }
    String payload;
    const ConfigPayload built = serializeConfigPayload(document, payload);
    config.endFeatureAccess();
    if (built != ConfigPayload::OK)
    {
      request->send(errorResponse(F("Not enough memory to create backup"), 507));
      return;
    }
    AsyncWebServerResponse *response = streamedJson(request, payload);
    response->addHeader("Cache-Control", "no-store");
    response->addHeader("Content-Disposition",
                        "attachment; filename=easyiot-backup.json");
    request->send(response); });

  /*STAGE FULL RECOVERY*/
  server.addHandler(new SpooledJsonHandler(
      "/restore", kRestoreBodyPath, [](AsyncWebServerRequest *request, JsonVariant json)
      {
        if (!authorizeRequest(request))
          return;
        releaseRequestBody(request);
        if (!json.is<JsonObject>())
        {
          request->send(errorResponse(F("Restore request must be a JSON object")));
          return;
        }
        if (!config.waitBeginFeatureAccess("web", kRequestLeaseWaitMs))
        {
          sendFeatureBusy(request);
          return;
        }
        JsonObject restore = json.as<JsonObject>();
        const ConfigUpdateResult result = config.stageRestore(restore);
        // The reply after the work: staging a restore on an ESP8266 needs
        // every byte, and the reply needs none until now.
        AsyncJsonResponse *response = new AsyncJsonResponse();
        JsonVariant &responseRoot = response->getRoot();
        if (result != ConfigUpdateResult::OK)
        {
          responseRoot[F("result")] = static_cast<int>(result);
          response->setCode(result == ConfigUpdateResult::PERSISTENCE_FAILED
                                ? 507
                                : 400);
          config.endFeatureAccess();
        }
        else
        {
          responseRoot[F("restartRequired")] = true;
          response->addHeader("Connection", "close");
          request->onDisconnect([]()
                                { config.requestRestart("pedido no painel local"); });
          // Keep the lease until reboot applies the staged transaction before
          // any feature loop can observe the replacement graph.
        }
        response->setLength();
        request->send(response);
      }));

  /*GET CONFIG*/
  server
      .on(ROUTE("/config"), HTTP_GET, [](AsyncWebServerRequest *request)
          {
    if (!authorizeRequest(request))
      return;
    if (!config.waitBeginFeatureAccess("web", kRequestLeaseWaitMs))
    {
      sendFeatureBusy(request);
      return;
    }
    JsonDocument document;
    JsonVariant root = document.to<JsonObject>();
    config.json(root, true);
    String payload;
    const ConfigPayload built = serializeConfigPayload(document, payload);
    if (built != ConfigPayload::OK)
    {
      config.endFeatureAccess();
      if (built == ConfigPayload::NO_MEMORY)
        sendOutOfMemory(request, F("Not enough memory to read the configuration"));
      else
        request->send(errorResponse(F("Configuration could not be serialized"), 500));
      return;
    }
    config.endFeatureAccess();
    AsyncWebServerResponse *configResponse = streamedJson(request, payload);
    configResponse->addHeader("Cache-Control", "no-store");
    request->send(configResponse); });

  /*SAVE CONFIG*/
  server
      .addHandler(new SpooledJsonHandler("/config", kConfigBodyPath, [](AsyncWebServerRequest *request, JsonVariant json)
                                         {
    if (!authorizeRequest(request))
      return;
    releaseRequestBody(request);
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    ConfigUpdateResult result = ConfigUpdateResult::INVALID_REQUEST;
    if (json.is<JsonObject>())
    {
      JsonObject configJson = json.as<JsonObject>();
      result = config.update(configJson, root);
    }
    if (result != ConfigUpdateResult::OK)
    {
      root[F("result")] = static_cast<int>(result);
      if (result == ConfigUpdateResult::BUSY)
        response->setCode(409);
      else if (result == ConfigUpdateResult::PERSISTENCE_FAILED)
        response->setCode(507);
      else
        response->setCode(400);
    }
    // A failed write leaves the live features ahead of the file and the
    // feature lease held until a restart reloads the file, which is intact.
    // That restart follows from the result, not from a flag in the reply: the
    // reply's JSON is built with what memory the failure left, and in 9.250 it
    // came back with the result but without "restartRequired", so no restart
    // was queued and every request after it was refused as busy.
    const bool saveFailed = result == ConfigUpdateResult::PERSISTENCE_FAILED;
    const bool restartRequired = saveFailed || (root[F("restartRequired")] | false);
    response->setLength();
    if (restartRequired)
    {
      // Close this response explicitly and queue the restart only after the
      // asynchronous response has drained or the peer has disconnected.
      response->addHeader("Connection", "close");
      request->onDisconnect([]()
                            { config.requestRestart("pedido no painel local"); });
    }
    request->send(response);
    if (saveFailed)
    {
      // And without waiting for the client to go away, as /reboot does: the
      // main loop restarts a moment after the reply is on its way.
      char line[kDeviceLogLineSize];
      strncpy_P(line, PSTR("config: gravacao falhou, a reiniciar"), sizeof(line) - 1);
      line[sizeof(line) - 1] = '\0';
      deviceLog("%s", line);
      config.requestRestart("pedido no painel local");
    } }));

  /*CREATE NEW FEATURE*/
  server
      .addHandler(new AsyncCallbackJsonWebHandler(ROUTE("/features"), [](AsyncWebServerRequest *request, JsonVariant json)
                                                  {
    if (!authorizeRequest(request))
      return;
    if (!json.is<JsonObject>())
    {
      request->send(errorResponse(F("Feature request must be a JSON object")));
      return;
    }
    if (!config.waitBeginFeatureAccess("web", kRequestLeaseWaitMs))
    {
      sendFeatureBusy(request);
      return;
    }
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    JsonObject featureJson = json.as<JsonObject>();
    int result;
#if defined(ESP32) && defined(BOILER_SUPPORT)
    if ((featureJson["driver"] | 999) == 201)
      result = boilerCreate(featureJson);
    else
#endif
#ifdef WITH_DEYE_SOLARMAN
    // The inverter carries its logger settings instead of pins.
    if ((featureJson["driver"] | 999) == SensorDriver::DEYE_SOLARMAN)
      result = prepareDeyeSolarman(featureJson);
    else
#endif
#ifdef DEYE_BLE_SUPPORT
    // The Bluetooth reader likewise carries its logger instead of pins.
    if ((featureJson["driver"] | 999) == SensorDriver::DEYE_BLE)
      result = prepareDeyeBle(featureJson);
    else
#endif
#ifdef LED_STRIP
    if ((featureJson["driver"] | 999) == kLedStripDriverCode)
      result = ledStripCreate(featureJson["name"] | "", featureJson["input1"] | -1, featureJson["leds"] | 60);
    else
#endif
      result = prepareNewFeature(featureJson[F("name")] | "", featureJson[F("input1")] | DefaultPins::noGPIO, featureJson[F("input2")] | DefaultPins::noGPIO, featureJson[F("driver")] | 999,
                                 featureJson[F("output1")] | DefaultPins::noGPIO, featureJson[F("output2")] | DefaultPins::noGPIO);
    // An actuator given a relay output starts as a template's does, with a
    // restart (prepareNewActuator): it is the one left not ready. Without one
    // it is virtual and live at once, as is every sensor.
#ifdef WITH_ACTUATORS
    const bool relayCreated = result == 0 && !config.actuatores.empty() &&
                              config.actuatores.back().isRelay() && !config.actuatores.back().ready;
#else
    const bool relayCreated = false; // no actuators in this image (Features.h)
#endif
    if (result == 0)
    {
      if (!config.persist())
      {
        root[F("result")] = static_cast<int>(ConfigUpdateResult::PERSISTENCE_FAILED);
        response->setCode(507);
        response->addHeader("Connection", "close");
        request->onDisconnect([]()
                              { config.requestRestart("pedido no painel local"); });
        // Keep the lease until reboot restores the previous atomic file.
      }
      else if (relayCreated)
      {
        config.json(root, true);
        root[F("restartRequired")] = true;
        response->addHeader("Connection", "close");
        // As a /config save that changed outputs: the restart follows once the
        // reply has drained. Until then the new actuator is not ready and
        // ignores commands.
        request->onDisconnect([]()
                              { config.requestRestart("pedido no painel local"); });
        config.endFeatureAccess();
      }
      else
      {
        config.reloadFeatures().json(root, true);
        config.endFeatureAccess();
      }
    }
    else
    {
      response->setCode(400);
      root[F("result")] = result;
      config.endFeatureAccess();
    }
    response->setLength();
    request->send(response); }));

  /*CONTROL ACTUATOR*/
  server
      .addHandler(new AsyncCallbackJsonWebHandler(ROUTE("/actuators/control"), [](AsyncWebServerRequest *request, JsonVariant json)
                                                  {
    if (!authorizeRequest(request))
      return;
    if (!json.is<JsonObject>())
    {
      request->send(errorResponse(F("Actuator request must be a JSON object")));
      return;
    }
    if (!config.waitBeginFeatureAccess("web", kRequestLeaseWaitMs))
    {
      sendFeatureBusy(request);
      return;
    }
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    JsonObject action = json.as<JsonObject>();
    const ConfigUpdateResult result =
        config.controlFeature(StateOrigin::WEBPANEL, action, root);
    if (result == ConfigUpdateResult::PERSISTENCE_FAILED)
    {
      root[F("applied")] = true;
      response->setCode(507);
      config.reportControlPersistenceFailure(
          StateOrigin::WEBPANEL, action[F("id")] | "?");
    }
    else if (result != ConfigUpdateResult::OK)
    {
      response->setCode(404);
    }
    config.endFeatureAccess();
    response->setLength();
    request->send(response); }));

  /*RESET A METER'S ACCUMULATED ENERGY*/
  server
      .addHandler(new AsyncCallbackJsonWebHandler(ROUTE("/sensors/reset-energy"), [](AsyncWebServerRequest *request, JsonVariant json)
                                                  {
    if (!authorizeRequest(request))
      return;
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    const String id = json[F("id")] | "";
    bool found = false;

    if (id.length() == 0)
    {
      root[F("result")] = F("Meter id is required");
      response->setCode(400);
    }
    else
    {
      if (!config.waitBeginFeatureAccess("web", kRequestLeaseWaitMs))
      {
        delete response;
        sendFeatureBusy(request);
        return;
      }
      for (auto &sensor : config.sensors)
      {
        if (id.equals(sensor.uniqueId) && sensor.supportsEnergyReset())
        {
          // Queued, not performed here: the meter is on a serial bus the sensor
          // loop owns, and reaching for it from this context corrupts a read.
          sensor.requestEnergyReset();
          found = true;
          break;
        }
      }
      config.endFeatureAccess();
      root[F("result")] = found ? F("Energy reset queued") : F("Unknown or unsupported meter");
      response->setCode(found ? 202 : 404);
    }
    response->setLength();
    request->send(response); }));

  auto irrigationRunHandler = [](AsyncWebServerRequest *request, JsonVariant json)
  {
    if (!authorizeRequest(request))
      return;
    if (!config.waitBeginFeatureAccess("web", kRequestLeaseWaitMs))
    {
      sendFeatureBusy(request);
      return;
    }
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    const bool started = irrigation.runProgram((uint8_t)(json[F("programId")] | 0));
    irrigation.jsonBody(root);
    config.endFeatureAccess();
    if (!started)
      response->setCode(404);
    response->setLength();
    request->send(response);
  };

  auto irrigationStopHandler = [](AsyncWebServerRequest *request)
  {
    if (!authorizeRequest(request))
      return;
    if (!config.waitBeginFeatureAccess("web", kRequestLeaseWaitMs))
    {
      sendFeatureBusy(request);
      return;
    }
    irrigation.stop();
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    irrigation.jsonBody(root);
    config.endFeatureAccess();
    response->setLength();
    request->send(response);
  };

  /* A firmware update does not reload an open browser tab, so a device on a new
     build is routinely driven by the previous panel. Those panels call
     /irrigation/run and /irrigation/stop, which the schedule handler below would
     otherwise claim — deleting every program on a run and failing on a stop. The
     old paths are therefore registered here, ahead of it, pointing at the right
     code. Order is the mechanism: the server takes the first handler that accepts
     the request. */
  server.on(ROUTE("/irrigation/stop"), HTTP_POST, irrigationStopHandler);
  server.on(ROUTE("/irrigation/stop"), HTTP_GET, irrigationStopHandler);
  server.addHandler(new AsyncCallbackJsonWebHandler(ROUTE("/irrigation/run"), irrigationRunHandler));

  /*IRRIGATION SCHEDULE*/
  server
      // The action aliases are registered before this path on purpose.
      // AsyncWebServer matches a plain URI as "exact, or prefix with a trailing
      // slash", so registering this schedule handler first would make it answer
      // action requests as schedule replacements. A run request carries no
      // "programs" key, so the schedule used to parse as empty and be saved that
      // way: pressing "Regar agora" deleted every program, and stopping failed.
      .addHandler(new AsyncCallbackJsonWebHandler(ROUTE("/irrigation"), [](AsyncWebServerRequest *request, JsonVariant json)
                                                  {
    if (!authorizeRequest(request))
      return;
    if (!json.is<JsonObject>())
    {
      request->send(errorResponse(F("Irrigation request must be a JSON object")));
      return;
    }
    if (!config.waitBeginFeatureAccess("web", kRequestLeaseWaitMs))
    {
      sendFeatureBusy(request);
      return;
    }
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    JsonObject body = json.as<JsonObject>();
    if (!irrigation.update(body))
    {
      root[F("result")] = F("Invalid irrigation schedule");
      response->setCode(400);
      config.endFeatureAccess();
    }
    else if (!irrigation.save())
    {
      // The old atomic file is still valid, but RAM already contains the new
      // schedule. Keep the lease and reboot after this error response so boot
      // reloads the last durable schedule before any valve can use the draft.
      root[F("result")] = F("Failed to store irrigation schedule");
      response->setCode(507);
      response->addHeader("Connection", "close");
      request->onDisconnect([]()
                            { config.requestRestart("pedido no painel local"); });
    }
    else
    {
      // Answer with what was stored, not with what was sent: the panel shows
      // the schedule actually kept, including zones it dropped.
      irrigation.jsonBody(root);
      config.endFeatureAccess();
      // A schedule change moves no valve, so nothing else would tell the apps or
      // Home Assistant, and the programs it offers as buttons would go stale.
      notifyIrrigation();
      createHaIrrigation();
    }
    response->setLength();
    request->send(response); }));

  /*FORCE A PROGRAM NOW*/
  server.addHandler(new AsyncCallbackJsonWebHandler(ROUTE("/irrigation-run"), irrigationRunHandler));

  auto rebootHandler = [](AsyncWebServerRequest *request)
  {
    if (!authorizeRequest(request))
      return;
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    root[F("result")] = F("Reboot requested");
    response->setLength();
    request->send(response);
    config.requestRestart("pedido no painel local");
  };

  auto templateChangeHandler = [](AsyncWebServerRequest *request)
  {
    if (!authorizeRequest(request))
      return;
    const AsyncWebParameter *templateParam = nullptr;
    if (request->hasParam("t", true))
      templateParam = request->getParam("t", true);
    else if (request->hasParam("t"))
      templateParam = request->getParam("t");

    if (templateParam == nullptr)
    {
      request->send(errorResponse(F("Template id is missing")));
      return;
    }

    String templateValue = templateParam->value();
    templateValue.trim();
    const int templateId = templateValue.toInt();
    if (templateValue != String(templateId) || !templateAvailable(templateId))
    {
      request->send(errorResponse(F("Template id is invalid")));
      return;
    }

    // The async callback may run while a feature loop is active. Queue the
    // replacement for the main loop instead of mutating live vectors here.
    if (!config.requestTemplateChange(templateId))
    {
      sendFeatureBusy(request);
      return;
    }

    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    root[F("result")] = F("Template change queued");
    response->setCode(202);
    response->setLength();
    request->send(response);
  };

  auto loadDefaultsHandler = [](AsyncWebServerRequest *request)
  {
    if (!authorizeRequest(request))
      return;
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    root[F("result")] = F("Load defaults requested");
    response->setLength();
    request->send(response);
    config.requestLoadDefaults();
  };

  // POST is the preferred method for state-changing endpoints.
  // Keep GET temporarily for backward compatibility with old clients.
  /* Plain text, not JSON: this exists to be selected, copied and pasted into a
     message by whoever is holding the device. Wrapping it in JSON would make the
     one thing it is for harder. */
  server.on(ROUTE("/logs"), HTTP_GET, [](AsyncWebServerRequest *request)
            {
    // authorizeRequest(), not request->authenticate() with config.*: credentials
    // are snapshotted at boot so an async handler never reads mutable state, and
    // the test suite enforces it. It caught this line.
    if (!authorizeRequest(request))
      return;
    request->send(200, "text/plain; charset=utf-8", deviceLogText()); });

  // "Procurar" beside the local MQTT server in the panel. POST starts a search
  // (?sweep=1 also tries port 1883 on the whole /24, ESP32 family only) and
  // answers with its state; GET reads the state while the panel polls.
  // Nothing is saved here: the panel fills the field and the user saves.
  // The path from flash: the ESP8266's static RAM is at its budget, and the
  // handler keeps its own copy of the URI.
  const String mqttDiscoverPath = F("/mqtt/discover");
  server.on(mqttDiscoverPath.c_str(), HTTP_POST, [](AsyncWebServerRequest *request)
            {
    if (!authorizeRequest(request))
      return;
    mqttDiscoveryRequest(request->hasParam(F("sweep")));
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    mqttDiscoveryStateJson(root);
    response->setLength();
    request->send(response); });
  server.on(mqttDiscoverPath.c_str(), HTTP_GET, [](AsyncWebServerRequest *request)
            {
    if (!authorizeRequest(request))
      return;
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    mqttDiscoveryStateJson(root);
    response->setLength();
    request->send(response); });

#ifdef LED_STRIP
  // LED strip control: the page at /led, and the API at /ledstate (GET) plus /led/set and
  // /led/remove (POST). /ledstate cannot be /led/state: a handler on "/led" also catches
  // everything beginning with "/led/".
  server.on(ROUTE("/led"), HTTP_GET, [](AsyncWebServerRequest *request)
            {
    if (!authorizeRequest(request))
      return;
    AsyncWebServerResponse *response = beginProgmemResponse(request, 200, "text/html",
        (const uint8_t *)ledStripPageHtml(), ledStripPageSize());
    response->addHeader("Cache-Control", "no-store");
    request->send(response); });
  server.on(ROUTE("/ledstate"), HTTP_GET, [](AsyncWebServerRequest *request)
            {
    if (!authorizeRequest(request))
      return;
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    ledStripStateJson(root);
    if (request->hasParam("pal"))
      ledStripPaletteJson(root);
    response->setLength();
    request->send(response); });
  server.on(ROUTE("/led/remove"), HTTP_POST, [](AsyncWebServerRequest *request)
            {
    if (!authorizeRequest(request))
      return;
    ledStripRemove();
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    root["removed"] = true;
    response->setLength();
    request->send(response); });
  server.addHandler(new AsyncCallbackJsonWebHandler(ROUTE("/led/set"), [](AsyncWebServerRequest *request, JsonVariant json)
                                                    {
    if (!authorizeRequest(request))
      return;
    if (!ledStripQueueCommand(json))
    {
      request->send(errorResponse(F("LED strip busy or command too large"), 409));
      return;
    }
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    ledStripStateJson(root);
    response->setLength();
    request->send(response); }));
#endif


#if defined(ESP32) && defined(BOILER_SUPPORT)
  server.on(ROUTE("/boilerstate"), HTTP_GET, [](AsyncWebServerRequest *request)
            {
    if (!authorizeRequest(request))
      return;
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    boilerStateJson(root);
    response->setLength();
    request->send(response); });

  server.on(ROUTE("/boiler/scan"), HTTP_POST, [](AsyncWebServerRequest *request)
            {
    if (!authorizeRequest(request))
      return;
    boilerRequestScan();
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    boilerStateJson(root);
    response->setLength();
    request->send(response); });

  server.on(ROUTE("/boiler/remove"), HTTP_POST, [](AsyncWebServerRequest *request)
            {
    if (!authorizeRequest(request))
      return;
    boilerRemove();
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    root["removed"] = true;
    response->setLength();
    request->send(response); });

  server.addHandler(new AsyncCallbackJsonWebHandler(ROUTE("/boiler/set"), [](AsyncWebServerRequest *request, JsonVariant json)
                                                    {
    if (!authorizeRequest(request))
      return;
    if (!boilerQueueCommand(json))
    {
      request->send(errorResponse(F("Boiler busy or command too large"), 409));
      return;
    }
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    boilerStateJson(root);
    response->setLength();
    request->send(response); }));

  server.addHandler(new AsyncCallbackJsonWebHandler(ROUTE("/boiler/pins"), [](AsyncWebServerRequest *request, JsonVariant json)
                                                    {
    if (!authorizeRequest(request))
      return;
    if (!config.waitBeginFeatureAccess("web", kRequestLeaseWaitMs))
    {
      sendFeatureBusy(request);
      return;
    }
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    const int err = boilerUpdateHardware(json);
    if (err == 0)
    {
      config.json(root, true);
    }
    else
    {
      response->setCode(400);
      root["result"] = err;
    }
    config.endFeatureAccess();
    response->setLength();
    request->send(response); }));

  server.on(ROUTE("/thermostatstate"), HTTP_GET, [](AsyncWebServerRequest *request)
            {
    if (!authorizeRequest(request))
      return;
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    thermostatStateJson(root);
    response->setLength();
    request->send(response); });

  server.on(ROUTE("/thermostat/send"), HTTP_POST, [](AsyncWebServerRequest *request)
            {
    if (!authorizeRequest(request))
      return;
    thermostatRequestSend();
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    thermostatStateJson(root);
    response->setLength();
    request->send(response); });

  server.addHandler(new AsyncCallbackJsonWebHandler(ROUTE("/thermostat/set"), [](AsyncWebServerRequest *request, JsonVariant json)
                                                    {
    if (!authorizeRequest(request))
      return;
    if (!thermostatQueueCommand(json))
    {
      request->send(errorResponse(F("Thermostat busy or command too large"), 409));
      return;
    }
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonVariant &root = response->getRoot();
    thermostatStateJson(root);
    response->setLength();
    request->send(response); }));
#endif

  server.on(ROUTE("/reboot"), HTTP_POST, rebootHandler);
  server.on(ROUTE("/reboot"), HTTP_GET, rebootHandler);
  // GET as well as POST: stopping the watering is the one thing someone may need
  // to do from a phone browser bar, with a wet lawn and no app.
  server.on(ROUTE("/irrigation-stop"), HTTP_POST, irrigationStopHandler);
  server.on(ROUTE("/irrigation-stop"), HTTP_GET, irrigationStopHandler);

  server.on(ROUTE("/templates/change"), HTTP_POST, templateChangeHandler);
  server.on(ROUTE("/templates/change"), HTTP_GET, templateChangeHandler);

  server.on(ROUTE("/load-defaults"), HTTP_POST, loadDefaultsHandler);
  server.on(ROUTE("/load-defaults"), HTTP_GET, loadDefaultsHandler);

  // The only sibling without a GET: /reboot, /load-defaults and
  // /templates/change all accept both, so pasting this one into a browser
  // answered 404 — the obvious thing to try when talking someone through an
  // update over the phone.
  auto autoUpdateHandler = [](AsyncWebServerRequest *request)
  {
    if (!authorizeRequest(request))
      return;
    AsyncWebServerResponse *response = request->beginResponse(200, "text/html", REDIRECT_PAGE);
    response->addHeader("Connection", "close");
    request->onDisconnect([]()
                          { config.requestAutoUpdate(); });
    request->send(response);
  };
  server.on(ROUTE("/auto-update"), HTTP_POST, autoUpdateHandler);
  server.on(ROUTE("/auto-update"), HTTP_GET, autoUpdateHandler);

  server
      .on(
          "/update", HTTP_POST, [](AsyncWebServerRequest *request)
          {
#if WEB_SECURE_ON
            ManualUpdateState *authState = manualUpdateState(request);
            if ((authState == nullptr ||
                 (!authState->authenticated && !authState->busy)) &&
                !authorizeRequest(request))
              return;
#endif

            ManualUpdateState *state = manualUpdateState(request);
            const bool success = state != nullptr && state->finalSeen && state->success;
            const int status = success ? 200 : (state == nullptr ? 400 : (state->busy ? 409 : 500));
            AsyncWebServerResponse *response = request->beginResponse(status, "text/html", success ? REDIRECT_PAGE : UPDATE_FAILED);
            response->addHeader("Connection", "close");
            request->send(response); },
          [](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final)
          {
#if WEB_SECURE_ON
            // The upload callback receives the body before the request callback.
            // It records authentication without sending a response; the normal
            // request handler must be the only code that sends a challenge or
            // error after the multipart body has finished.
            if (manualUpdateState(request) == nullptr && index != 0)
              return;
#endif
            if (!index)
            {
              // Only the first file part belongs to this firmware request.
              // Ignore additional multipart files without replacing the state
              // whose disconnect callback owns the updater and access lease.
              if (manualUpdateState(request) != nullptr)
                return;

              ManualUpdateState *state = static_cast<ManualUpdateState *>(
                  std::calloc(1, sizeof(ManualUpdateState)));
              if (state == nullptr)
                return;

              request->_tempObject = state;
              request->onDisconnect([request, state]()
                                    {
                if (!state->ownsFeatureAccess)
                  return;

                if (state->ownsUpdate && manualUpdateOwner == request)
                  manualUpdateOwner = nullptr;
                if (state->success)
                {
                  config.requestRestart("pedido no painel local");
                  // Keep the lease until the restart. No old feature may run
                  // against an image that has just been replaced.
                  return;
                }

                if (state->ownsUpdate)
                  abortManualUpdate();
                if (state->ownsFeatureAccess)
                {
                  config.endFeatureAccess();
                  state->ownsFeatureAccess = false;
                } });

#if WEB_SECURE_ON
              bool authBusy = false;
              if (!authorizeRequest(request, false, &authBusy))
              {
                state->busy = authBusy;
                return;
              }
#endif
              state->authenticated = true;

              // The updater and the feature graph are process-global. A second
              // upload or any competing feature operation must retry instead
              // of waiting inside the AsyncWebServer callback.
              if (!config.waitBeginFeatureAccess("web", kRequestLeaseWaitMs))
              {
                state->busy = true;
                deviceLog("envio .bin: recusado, equipamento ocupado");
                return;
              }
              state->ownsFeatureAccess = true;

              if (manualUpdateOwner != nullptr)
              {
                state->busy = true;
                config.endFeatureAccess();
                state->ownsFeatureAccess = false;
                deviceLog("envio .bin: recusado, ja ha um envio em curso");
                return;
              }

              manualUpdateOwner = request;
              state->ownsUpdate = true;
              // The panel shows this after a refused upload; what an earlier
              // update left behind must not be read as this upload's reason.
              otaStatus.error[0] = '\0';
              if (otaStatus.state == OtaState::FAILED)
                otaStatus.state = OtaState::IDLE;
#ifdef DEBUG_ONOFRE
              Log.notice("%s Update Start: %s" CR, tags::system, filename.c_str());
#endif
#ifdef ESP8266
              Update.runAsync(true);
              // The panel checks only the first byte, which every ESP32-family
              // image shares; the firmware has to tell them apart itself.
              otaImageCheckInstall();
#endif
              if (!Update.begin((ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000))
              {
                state->failed = true;
                Update.printError(Serial);
                deviceLog("envio .bin: Update.begin falhou (erro %d, espaco %u)", (int)Update.getError(),
                          (unsigned)ESP.getFreeSketchSpace());
              }
            }

            ManualUpdateState *state = manualUpdateState(request);
#if WEB_SECURE_ON
            if (state != nullptr && !state->authenticated)
              return;
#endif
            if (state == nullptr || !state->ownsUpdate || state->finalSeen)
              return;

            if (!state->failed && !Update.hasError())
            {
              if (Update.write(data, len) != len)
              {
                state->failed = true;
                Update.printError(Serial);
                deviceLog("envio .bin: escrita falhou (erro %d) aos %u bytes", (int)Update.getError(),
                          (unsigned)(index + len));
              }
            }
            if (final)
            {
              state->finalSeen = true;
              state->success = !state->failed && Update.end(true);
              state->failed = !state->success;
              if (state->success)
              {
                deviceLog("envio .bin: gravado (%u bytes)", (unsigned)(index + len));
#ifdef DEBUG_ONOFRE
                Log.notice("%s Update Success: %d" CR, tags::system, index + len);
#endif
              }
              else
              {
                Update.printError(Serial);
                deviceLog("envio .bin: verificacao final falhou (erro %d) aos %u bytes", (int)Update.getError(),
                          (unsigned)(index + len));
#ifdef ESP8266
                if (otaImageCheckRefused())
                {
                  otaImageCheckReason(otaStatus.error, sizeof(otaStatus.error));
                  deviceLog("%s", otaStatus.error);
                }
#endif
              }
            }
          });
}

void setupCaptivePortal()
{
#ifdef ONOFRE_SETUP_PORTAL_API
  setupPortalBegin();
#endif
  WiFi.scanNetworks(true);
  dnsServer.start(53, "*", WiFi.softAPIP());
  // AP mode needs only the compact captive handler. Installing every panel and
  // API route here consumed the heap later needed by MQTT when a saved network
  // connected while the fallback AP was still alive.
  if (!captiveHandlerConfigured)
  {
    server.addHandler(new CaptiveRequestHandler()).setFilter(onAccessPointOnly);
    captiveHandlerConfigured = true;
  }
}
void stopCaptivePortal()
{
  // Release the DNS PCB and any retained scan results before the full panel,
  // CloudIO and MQTT allocate their runtime buffers on an AP-to-STA transition.
  dnsServer.stop();
  WiFi.scanDelete();
}
void stopWebserver()
{
#ifdef DEBUG_ONOFRE
  Log.notice("%s WEBSERVER STOP" CR, tags::system);
#endif
#ifdef ESP8266
  const size_t eventClientsBeforeClose = events.count();
#endif
  // server.end() stops accepting new requests but does not close an established
  // EventSource client. That live AsyncTCP connection kept scarce ESP8266 heap
  // pinned throughout OTA and also left the browser attached to a dead stream.
  events.close();
#ifdef ESP8266
  // AsyncEventSource closes gracefully: ESPAsyncTCP does not release its PCB
  // until the next TCP poll (normally within 500 ms). A fixed short delay made
  // OTA nondeterministic, so wait for the observed client to disappear while
  // retaining a hard bound if the network stack is unhealthy.
  const uint32_t closeStartedAt = millis();
  while (events.count() > 0 && millis() - closeStartedAt < 2000U)
  {
    delay(10);
  }
#ifdef DEBUG_ONOFRE
  Log.notice("%s OTA WebUI drain: clients=%u->%u waited=%ums" CR,
             tags::system,
             static_cast<unsigned>(eventClientsBeforeClose),
             static_cast<unsigned>(events.count()),
             millis() - closeStartedAt);
#endif
#endif
  // No listener may remain during ESP8266 BearSSL setup. Even a rejected HTTP
  // request allocates AsyncWebServerRequest before handlers run; hardware proved
  // that one status poll at this point can exhaust TLS heap and panic.
  server.end();
}
bool startWebserver()
{
  // Checking the underlying listener state avoids logging a false start and
  // gives lwIP a bounded retry when a stopped listener needs time to rebind.
  const uint32_t startedAt = millis();
  do
  {
    server.begin();
    if (server.isListening())
      break;
    delay(50);
  } while (millis() - startedAt < 2000U);
#ifdef DEBUG_ONOFRE
  if (server.isListening())
    Log.notice("%s WEBSERVER START (waited=%ums)" CR, tags::system, millis() - startedAt);
  else
    Log.error("%s WEBSERVER START FAILED after %ums" CR, tags::system, millis() - startedAt);
#endif
  return server.isListening();
}
void setupCors()
{
  DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");
  DefaultHeaders::Instance().addHeader(F("Access-Control-Allow-Methods"), F("POST,PUT,DELETE,GET"));
  DefaultHeaders::Instance().addHeader(F("Access-Control-Allow-Headers"), F("Authorization, Content-Type, Origin, Referer, User-Agent"));
}
// Requests that no route handled.
static void notFoundHandler(AsyncWebServerRequest *request)
{
  if (request->method() == HTTP_OPTIONS)
  {
    request->send(200);
  }
  else
  {
    request->send(404);
  }
}


void webServerRegisterNotFound() { server.onNotFound(notFoundHandler); }

void setupWebPanel()
{
  // Register each mode once. Captive mode deliberately postpones the much
  // larger panel/API route set until STA is connected and AP resources have
  // been released. Rebuilding this list on a live server fragments ESP8266
  // heap and can delete the statically allocated EventSource.
  if (panelHandlersConfigured)
    return;

  if (!captiveHandlerConfigured)
  {
    server.addHandler(new CaptiveRequestHandler()).setFilter(onAccessPointOnly);
    captiveHandlerConfigured = true;
  }
  server.addHandler(&events);
  loadWebPanel();
  loadAPI();
  webServerRegisterNotFound();
  panelHandlersConfigured = true;
}

void sendToServerEvents(String topic, String payload)
{
  if (events.count() > 0)
    events.send(payload.c_str(), topic.c_str(), millis());
}

void webserverServicesLoop()
{
#ifdef ESP32
  if (WiFi.getMode() == WIFI_MODE_APSTA || WiFi.getMode() == WIFI_MODE_AP)
#endif
#ifdef ESP8266
    if (WiFi.getMode() == WIFI_AP_STA || WiFi.getMode() == WIFI_AP)
#endif
      dnsServer.processNextRequest();
    else
      dnsServer.stop();
}
