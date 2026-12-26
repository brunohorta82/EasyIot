#include "Features.h"
#include "ProvMode.h"
#include "CoreWiFi.h"
#include "ChipIdentity.h"
#include "DeviceClock.h"
#include "DeviceLog.h"
#include "Constants.h"
#if defined(ONOFRE_WIFI_AP)
#include <JustWifi.h>
#endif

#if defined(ONOFRE_WIFI_AP)
// Modem sleep is off on the access-point images: it is what a weak, slow link
// looks like. An image that also reads over Bluetooth (DEYE_BLE_SUPPORT) has
// one radio for both, and the Bluetooth side only gets its share of it while
// the station sleeps between beacons: with sleep off, connections to the
// logger time out about half the time (OnOfre Bridge, 9.278 to 9.302).
#if defined(ESP32) && defined(DEYE_BLE_SUPPORT)
constexpr bool kStationModemSleep = true;
#else
constexpr bool kStationModemSleep = false;
#endif
#endif
#if defined(ONOFRE_WIFI_BLE)
#include "nvs_flash.h"
#include "esp_wifi.h"
#ifdef ONOFRE_PROV_STARTS_BT_CONTROLLER
#include "esp_bt.h"
#endif
#ifdef ONOFRE_BLE_PROV_DEBUG
void bleProvDebugStart();
#endif
// Arduino 3.x renamed the provisioning constants and, on chips whose core
// brings its own Bluetooth host, offers a handler that keeps the radio's
// memory: this firmware starts another Bluetooth user after provisioning.
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
#define WIFI_PROV_SCHEME_BLE NETWORK_PROV_SCHEME_BLE
#define WIFI_PROV_SECURITY_1 NETWORK_PROV_SECURITY_1
#define ONOFRE_PROV_SCHEME_HANDLER NETWORK_PROV_SCHEME_HANDLER_NONE
#define WIFI_PROV_STA_AUTH_ERROR NETWORK_PROV_WIFI_STA_AUTH_ERROR
#else
#define ONOFRE_PROV_SCHEME_HANDLER WIFI_PROV_SCHEME_HANDLER_FREE_BTDM
#endif
#endif
#include "ConfigOnofre.h"
#include "WebServer.h"
#include "SetupPortal.h"
#include "ApChoice.h"
#include "MdnsGuard.h"
#include "RestartReport.h"
#include <new>
#ifdef ESP8266
#include "OtaBootRetry.h"
#endif
#ifdef WITH_KNX
#include <esp-knx-ip.h>
#endif
int retryCount = 0;
unsigned long connectedOn = 0ul;
extern ConfigOnofre config;

namespace
{
struct WiFiConfigSnapshot
{
  char nodeId[sizeof(config.nodeId)];
  char chipId[sizeof(config.chipId)];
  char provisionId[sizeof(config.provisionId)];
  char wifiSSID[sizeof(config.wifiSSID)];
  char wifiSecret[sizeof(config.wifiSecret)];
  bool dhcp;
  char wifiIp[sizeof(config.wifiIp)];
  char wifiMask[sizeof(config.wifiMask)];
  char wifiGw[sizeof(config.wifiGw)];
  char accessPointPassword[sizeof(config.accessPointPassword)];
};

// Config scalars can be replaced by an AsyncWebServer callback while the Wi-Fi
// event task or main loop is reading them. Copy the complete Wi-Fi view under a
// short lease, then release it before any potentially blocking network call.
bool takeWiFiConfigSnapshot(WiFiConfigSnapshot &snapshot)
{
  if (!config.tryBeginFeatureAccess("wifiSnapshot"))
    return false;

  strlcpy(snapshot.nodeId, config.nodeId, sizeof(snapshot.nodeId));
  strlcpy(snapshot.chipId, config.chipId, sizeof(snapshot.chipId));
  strlcpy(snapshot.provisionId, config.provisionId, sizeof(snapshot.provisionId));
  strlcpy(snapshot.wifiSSID, config.wifiSSID, sizeof(snapshot.wifiSSID));
  strlcpy(snapshot.wifiSecret, config.wifiSecret, sizeof(snapshot.wifiSecret));
  snapshot.dhcp = config.dhcp;
  strlcpy(snapshot.wifiIp, config.wifiIp, sizeof(snapshot.wifiIp));
  strlcpy(snapshot.wifiMask, config.wifiMask, sizeof(snapshot.wifiMask));
  strlcpy(snapshot.wifiGw, config.wifiGw, sizeof(snapshot.wifiGw));
  strlcpy(snapshot.accessPointPassword, config.accessPointPassword, sizeof(snapshot.accessPointPassword));
  config.endFeatureAccess();
  return true;
}

String getApName(const WiFiConfigSnapshot &snapshot)
{
  String version = String(VERSION);
  version.replace(".", "x");
  if (strcmp(snapshot.nodeId, snapshot.chipId) == 0)
    return "OnOfre-" + String(snapshot.chipId) + "-" + version;
  return String(snapshot.nodeId) + "-" + version;
}

struct PendingWiFiCredentials
{
  char ssid[sizeof(config.wifiSSID)] = {};
  char secret[sizeof(config.wifiSecret)] = {};
  bool credentialsPending = false;
  bool savePending = false;
};

PendingWiFiCredentials pendingWiFiCredentials;

#ifdef ESP32
portMUX_TYPE pendingWiFiMux = portMUX_INITIALIZER_UNLOCKED;
#endif

void lockPendingWiFi()
{
#ifdef ESP32
  portENTER_CRITICAL(&pendingWiFiMux);
#endif
}

void unlockPendingWiFi()
{
#ifdef ESP32
  portEXIT_CRITICAL(&pendingWiFiMux);
#endif
}

// The caller-owned strings may point into an event payload. Copy them before
// entering the critical section so the protected interval remains bounded.
void queuePendingWiFiCredentials(const char *ssid, const char *secret)
{
  char ssidCopy[sizeof(pendingWiFiCredentials.ssid)] = {};
  char secretCopy[sizeof(pendingWiFiCredentials.secret)] = {};
  strlcpy(ssidCopy, ssid ? ssid : "", sizeof(ssidCopy));
  strlcpy(secretCopy, secret ? secret : "", sizeof(secretCopy));

  lockPendingWiFi();
  memcpy(pendingWiFiCredentials.ssid, ssidCopy, sizeof(pendingWiFiCredentials.ssid));
  memcpy(pendingWiFiCredentials.secret, secretCopy, sizeof(pendingWiFiCredentials.secret));
  pendingWiFiCredentials.credentialsPending = true;
  unlockPendingWiFi();
}

#if defined(ONOFRE_WIFI_BLE)
void queuePendingWiFiSave()
{
  lockPendingWiFi();
  pendingWiFiCredentials.savePending = true;
  unlockPendingWiFi();
}
#endif

bool hasPendingWiFiWork()
{
  lockPendingWiFi();
  const bool pending = pendingWiFiCredentials.credentialsPending || pendingWiFiCredentials.savePending;
  unlockPendingWiFi();
  return pending;
}

PendingWiFiCredentials takePendingWiFiWork()
{
  PendingWiFiCredentials pending;
  lockPendingWiFi();
  pending = pendingWiFiCredentials;
  pendingWiFiCredentials.credentialsPending = false;
  pendingWiFiCredentials.savePending = false;
  unlockPendingWiFi();
  return pending;
}

#ifdef ESP32
std::atomic<bool> mdnsRefreshPending{false};
#else
bool mdnsRefreshPending = false;
#endif

void requestMDNSRefresh()
{
#ifdef ESP32
  mdnsRefreshPending.store(true, std::memory_order_release);
#else
  mdnsRefreshPending = true;
#endif
}

bool takeMDNSRefreshRequest()
{
#ifdef ESP32
  return mdnsRefreshPending.exchange(false, std::memory_order_acq_rel);
#else
  if (!mdnsRefreshPending)
    return false;
  mdnsRefreshPending = false;
  return true;
#endif
}

#ifdef ESP8266
// The ESP8266's responder is started by refreshMDNS() on a connection and must
// not outlive the link (MdnsGuard.h says why).
bool mdnsRunning = false;
bool mdnsRefreshedBefore = false;
uint32_t mdnsRefreshedAt = 0;

bool mdnsLinkUp()
{
  return mdnsguard::linkUp(WiFi.status() == WL_CONNECTED, WiFi.localIP().isSet());
}

void stopMDNSResponder()
{
  if (!mdnsRunning)
    return;
  MDNS.close(); // goodbye, then the UDP context and the services are freed
  mdnsRunning = false;
}
#endif
} // namespace

#ifdef ESP32
void setStationScanStrongest(bool strongest)
{
  // The core's default is WIFI_FAST_SCAN: the driver sweeps up from channel 1
  // and joins the first AP whose SSID matches, so its sort-by-signal never
  // runs. A board that way joined an AP on channel 1 at -76 dBm with a much
  // closer one of the same SSID on channel 6. A full sweep costs about one to
  // two seconds per join and no memory; these are static members of the core
  // that JustWifi never touches, so they hold for its WiFi.begin() calls.
  WiFi.setScanMethod(strongest ? WIFI_ALL_CHANNEL_SCAN : WIFI_FAST_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
}
#endif

// Leaving the choice of AP to the driver was not enough on a real board: an
// SP803E on 9.260, with the sweep above, still joined an AP on channel 1 at
// -75 dBm while one of the same SSID answered at -54 dBm on channel 6. So
// every join now names its AP: a scan of our own, the strongest BSSID of the
// SSID, and a join to that BSSID on its channel. These two are shared by the
// JustWifi path and the Bluetooth (WiFiProv) path below, and since 9.263 the
// ESP8266 too, which joined by SSID only and kept the first AP that answered.
namespace
{
// The strongest sighting of `ssid` in the scan that just finished.
apchoice::Choice chooseFromScan(const char *ssid)
{
  const int16_t total = WiFi.scanComplete();
  return apchoice::pick(total > 0 ? total : 0, [ssid](int i, apchoice::Sighting &sighting) {
    if (WiFi.SSID(i) != ssid)
      return false;
    const uint8_t *bssid = WiFi.BSSID(i);
    if (bssid == nullptr)
      return false;
    memcpy(sighting.bssid, bssid, sizeof(sighting.bssid));
    sighting.channel = WiFi.channel(i);
    sighting.rssi = WiFi.RSSI(i);
    return true;
  });
}

// «wifi escolhido AA:BB:CC:DD:EE:FF ch6 -54dBm (melhor de 3)» and the best of
// the others, so the cloud's device log shows which AP was picked and what it
// beat. Two lines: one would not fit the log's 88-byte line.
void logChoice(const apchoice::Choice &choice, const char *ssid)
{
  // Formats in flash: on the ESP8266 a literal would sit in RAM for good.
  if (choice.count == 0)
  {
    deviceLogP(PSTR("wifi %s nao visto no scan: liga sem bssid"), ssid);
    return;
  }
  char bssid[18];
  apchoice::formatBssid(choice.best.bssid, bssid, sizeof(bssid));
  deviceLogP(PSTR("wifi escolhido %s ch%d %ddBm (melhor de %d)"), bssid, (int)choice.best.channel,
             (int)choice.best.rssi, choice.count);
  if (choice.count < 2)
    return;
  apchoice::formatBssid(choice.runnerUp.bssid, bssid, sizeof(bssid));
  deviceLogP(PSTR("wifi seguinte %s ch%d %ddBm"), bssid, (int)choice.runnerUp.channel, (int)choice.runnerUp.rssi);
}
} // namespace

#if defined(ONOFRE_WIFI_BLE)

// Provisioning callbacks run on the ESP event task. Always stage credentials
// in CoreWiFi-owned storage; a failed lease acquisition is retried by
// loopWiFi(), rather than silently losing the event.
static void drainPendingProvisioningCredentials()
{
  if (!hasPendingWiFiWork() || !config.tryBeginFeatureAccess("wifiProvisioning"))
    return;

  const PendingWiFiCredentials pending = takePendingWiFiWork();
  if (pending.credentialsPending)
  {
    strlcpy(config.wifiSSID, pending.ssid, sizeof(config.wifiSSID));
    strlcpy(config.wifiSecret, pending.secret, sizeof(config.wifiSecret));
  }
  bool stored = true;
  if (pending.savePending && !config.persist())
  {
    // Keep retrying from the main loop. The atomic writer left the previous
    // file intact, and provisioning credentials must not be acknowledged only
    // in RAM and then disappear on the next power loss.
    queuePendingWiFiSave();
    stored = false;
  }
  config.endFeatureAccess();
#if defined(ONOFRE_PROV_BOTH)
  // JustWifi owns the station on this image. A network learned over Bluetooth
  // is only joined once JustWifi reloads the configuration that was just stored.
  if (stored && pending.savePending)
    config.requestReloadWifi();
#endif
}

void SysProvEvent(arduino_event_t *sys_event)
{
  switch (sys_event->event_id)
  {
  case ARDUINO_EVENT_WIFI_STA_GOT_IP:
#ifdef DEBUG_ONOFRE
    Log.notice("%s Wi-Fi IP:  %s" CR, tags::wifi, IPAddress(sys_event->event_info.got_ip.ip_info.ip.addr).toString());
#endif
    setupWebPanel();
    startWebserver();
#ifdef WITH_KNX
    knx.start();
#endif
    config.requestCloudIOSync();
    requestMDNSRefresh();
    break;
  case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
#ifdef DEBUG_ONOFRE
    Log.notice("%s Disconnected. Connecting to the AP again... " CR, tags::wifi);
#endif
    break;
  case ARDUINO_EVENT_PROV_START:
#ifdef DEBUG_ONOFRE
    Log.notice("%s Provisioning started\nGive Credentials of your access point using smartphone app" CR, tags::wifi);
#endif
    break;
  case ARDUINO_EVENT_PROV_CRED_RECV:
  {
#ifdef DEBUG_ONOFRE
    Log.notice("%s Received Wi-Fi credentials." CR, tags::wifi);
#endif
    queuePendingWiFiCredentials((const char *)sys_event->event_info.prov_cred_recv.ssid,
                                (const char *)sys_event->event_info.prov_cred_recv.password);
    break;
  }
  case ARDUINO_EVENT_PROV_CRED_FAIL:
  {
#ifdef DEBUG_ONOFRE
    Log.warning("%s Provisioning failed! Please reset to factory and retry provisioning" CR, tags::wifi);
#endif
    if (sys_event->event_info.prov_fail_reason == WIFI_PROV_STA_AUTH_ERROR)
    {
#ifdef DEBUG_ONOFRE
      Log.notice("%s Wi-Fi AP password incorrect" CR, tags::wifi);
#endif
    }
    else
    {
#ifdef DEBUG_ONOFRE
      Log.notice("%s Wi-Fi AP not found....Add API \" nvs_flash_erase() \" before beginProvision()" CR, tags::wifi);
#endif
    }

    chipidentity::eraseNvsKeepingId();
    vTaskDelay(pdMS_TO_TICKS(2000));
    WiFi.disconnect(true, true);
    config.requestRestart("provisionamento wifi falhou");
    break;
  }
  case ARDUINO_EVENT_PROV_CRED_SUCCESS:
#ifdef DEBUG_ONOFRE
    Log.notice("%s Provisioning Successful" CR, tags::wifi);
#endif
    queuePendingWiFiSave();
    break;
  case ARDUINO_EVENT_PROV_END:
#ifdef DEBUG_ONOFRE
    Log.notice("%s Provisioning Ends" CR, tags::wifi);
#endif
    break;
  default:
    break;
  }
}
#endif
void scanNewWifiNetworks()
{

  unsigned char result = WiFi.scanNetworks();
  if (result == WIFI_SCAN_FAILED)
  {
#ifdef DEBUG_ONOFRE
    Log.notice("%s Scan Failed" CR, tags::wifi);
#endif
  }
  else if (result == 0)
  {
#ifdef DEBUG_ONOFRE
    Log.notice("%s No networks found " CR, tags::wifi);
#endif
  }
  else
  {

    JsonDocument doc;
    JsonArray object = doc.to<JsonArray>();
    for (int8_t i = 0; i < result; ++i)
    {
      String ssid_scan;
      int32_t rssi_scan;
      uint8_t sec_scan;
      uint8_t *BSSID_scan;
      int32_t chan_scan;
      bool hidden_scan;
#ifdef ESP32
      WiFi.getNetworkInfo(i, ssid_scan, sec_scan, rssi_scan, BSSID_scan, chan_scan);
#endif
#ifdef ESP8266
      WiFi.getNetworkInfo(i, ssid_scan, sec_scan, rssi_scan, BSSID_scan, chan_scan, hidden_scan);
#endif
      object.add(ssid_scan);
#ifdef DEBUG_ONOFRE
      Log.notice("%s Network found %s" CR, tags::wifi, ssid_scan.c_str());
#endif
    }
    String networks = "";
    serializeJson(doc, networks);
    sendToServerEvents("wifi-networks", networks.c_str());
  }
  WiFi.scanDelete();
}

#if defined(ONOFRE_WIFI_AP)
static void drainPendingLegacyCredentials()
{
  if (!hasPendingWiFiWork() || !config.tryBeginFeatureAccess("wifiProvisioning"))
    return;

  const PendingWiFiCredentials pending = takePendingWiFiWork();
  // Preserve the legacy behavior: credentials learned by JustWifi only fill an
  // empty configuration. Explicitly configured credentials still win.
  if (pending.credentialsPending && config.wifiSSID[0] == '\0')
  {
    strlcpy(config.wifiSSID, pending.ssid, sizeof(config.wifiSSID));
    strlcpy(config.wifiSecret, pending.secret, sizeof(config.wifiSecret));
  }
  config.endFeatureAccess();
}

static void addSavedNetwork(const WiFiConfigSnapshot &snapshot)
{
  if (strlen(snapshot.wifiSecret) > 0)
  {
    if (snapshot.dhcp)
    {
      jw.addNetwork(snapshot.wifiSSID, snapshot.wifiSecret);
    }
    else
    {
      jw.addNetwork(snapshot.wifiSSID, snapshot.wifiSecret, snapshot.wifiIp, snapshot.wifiGw, snapshot.wifiMask, snapshot.wifiGw, true);
    }
  }
  else
  {
    jw.addNetwork(snapshot.wifiSSID);
  }
}

// JustWifi's scan mode makes the explicit join on these builds: before every
// join, the reconnects after a dropped link included, it scans without
// blocking the loop, keeps the strongest BSSID of the saved SSID
// (JustWifi::_populate) and calls WiFi.begin(ssid, pass, channel, bssid)
// (JustWifi::_doSTA). Nothing is pinned for longer than that one join.
//
// Two cases end in one plain join by SSID, as before 9.261: the scan did not
// see the SSID (a hidden network, or one out of range) and the join to the
// chosen BSSID failed. Left to JustWifi, both would open the setup AP and
// wait a minute instead. The callbacks run inside jw.loop(); the switch is
// made by applyPlainJoin() right after it, on the same task.
namespace plainjoin
{
enum State : uint8_t
{
  NONE,
  REQUESTED, // a scan or a join to a BSSID failed; switch on the next pass
  ACTIVE,    // the plain join is queued or running
  ENDING,    // it finished either way; back to scan mode
};
// How long JustWifi idles before the plain join: just past its fallback step.
constexpr unsigned long kDelayMs = 100;
} // namespace plainjoin

// What the scan mode needs between JustWifi callbacks: the saved network (to
// add it again without the BSSID of the scan) and the last scan's pick. On the
// heap, made by the first reloadWiFiConfig(): on the ESP8266 static RAM is the
// scarcest thing on the board and the snapshot alone is a few hundred bytes.
// Without it (the allocation failed) the board joins by SSID only, as before.
struct ScanJoinState
{
  WiFiConfigSnapshot savedNetwork;
  apchoice::Choice lastScan;
  bool lastScanRead = false;
  // Here rather than static, like the rest: the ESP8266 build may not grow
  // its static RAM by a byte.
  plainjoin::State plain = plainjoin::NONE;
  bool lastJoinPinned = false;
};
static ScanJoinState *scanJoin = nullptr;

static void setScanJoin(bool scan)
{
  jw.enableScan(scan);
  jw.enableAPFallback(scan);
  if (scan)
    jw.setReconnectTimeout();
  else
    jw.setReconnectTimeout(plainjoin::kDelayMs);
}

static void applyPlainJoin()
{
  if (scanJoin == nullptr)
    return;
  ScanJoinState &join = *scanJoin;
  if (join.plain == plainjoin::REQUESTED)
  {
    // JustWifi goes through its fallback step next: with the fallback off it
    // opens no AP and is back for the join kDelayMs later, scan off.
    setScanJoin(false);
    // Added again, the network loses the channel and BSSID the scan stored in
    // it: with them JustWifi would join that same BSSID again.
    jw.cleanNetworks();
    addSavedNetwork(join.savedNetwork);
    join.plain = plainjoin::ACTIVE;
  }
  else if (join.plain == plainjoin::ENDING)
  {
    // Before JustWifi's next step: after a failed plain join it then opens the
    // setup AP and retries in a minute, as it always did.
    setScanJoin(true);
    join.plain = plainjoin::NONE;
  }
}

static void trackScanJoin(justwifi_messages_t code, const char *parameter)
{
  if (scanJoin == nullptr)
    return;
  ScanJoinState &join = *scanJoin;
  switch (code)
  {
  case MESSAGE_SCANNING:
    join.lastScanRead = false;
    break;
  case MESSAGE_FOUND_NETWORK:
    // Sent once per network while the results still exist; read them all on
    // the first one.
    if (!join.lastScanRead)
    {
      join.lastScan = chooseFromScan(join.savedNetwork.wifiSSID);
      join.lastScanRead = true;
    }
    break;
  case MESSAGE_NO_NETWORKS:
  case MESSAGE_NO_KNOWN_NETWORKS:
    deviceLogP(PSTR("wifi %s nao visto no scan: liga sem bssid"), join.savedNetwork.wifiSSID);
    join.plain = plainjoin::REQUESTED;
    break;
  case MESSAGE_CONNECTING:
    // JustWifi's text starts with «BSSID:» when it joins a scanned BSSID and
    // with «SSID:» when it joins by name only.
    join.lastJoinPinned = parameter != nullptr && strncmp_P(parameter, PSTR("BSSID"), 5) == 0;
    if (join.lastJoinPinned && join.lastScanRead)
      logChoice(join.lastScan, join.savedNetwork.wifiSSID);
    break;
  case MESSAGE_CONNECT_FAILED:
    if (join.lastJoinPinned)
    {
      deviceLogP(PSTR("wifi falhou no AP escolhido: liga sem bssid"));
      join.plain = plainjoin::REQUESTED;
    }
    else if (join.plain == plainjoin::ACTIVE)
      join.plain = plainjoin::ENDING;
    break;
  default:
    break;
  }
  // Kept out of the switch: the source contracts take infoCallback()'s case
  // for this message as the first one in the file.
  if (code == MESSAGE_CONNECTED && join.plain == plainjoin::ACTIVE)
    join.plain = plainjoin::ENDING;
}

void reloadWiFiConfig()
{
  WiFiConfigSnapshot snapshot;
  if (!takeWiFiConfigSnapshot(snapshot))
  {
    config.requestReloadWifi();
    return;
  }

  jw.disconnect();
#ifdef ESP32
  // A join by SSID only (a hidden network, or a BSSID that failed) still gets
  // the driver's sweep sorted by signal.
  setStationScanStrongest(true);
#endif
  if (scanJoin == nullptr)
    scanJoin = new (std::nothrow) ScanJoinState();
  if (scanJoin != nullptr)
  {
    scanJoin->savedNetwork = snapshot;
    scanJoin->lastScanRead = false;
    scanJoin->plain = plainjoin::NONE;
  }
  setScanJoin(scanJoin != nullptr);
  jw.setHostname(snapshot.nodeId);
  jw.cleanNetworks();
  jw.setSoftAP(getApName(snapshot).c_str(), snapshot.accessPointPassword);
  addSavedNetwork(snapshot);
}
void infoWifi()
{

  if (WiFi.isConnected())
  {
    connectedOn = millis();
#ifdef DEBUG_ONOFRE
    Log.notice("%s MODE STA" CR, tags::wifi);
    Log.notice("%s SSID  %s  " CR, tags::wifi, WiFi.SSID().c_str());
    Log.notice("%s CH    %d   " CR, tags::wifi, WiFi.channel());
    Log.notice("%s RSSI  %d " CR, tags::wifi, WiFi.RSSI());
    Log.notice("%s IP    %s  " CR, tags::wifi, WiFi.localIP().toString().c_str());
    Log.notice("%s MAC   %s  " CR, tags::wifi, WiFi.macAddress().c_str());
    Log.notice("%s GW    %s " CR, tags::wifi, WiFi.gatewayIP().toString().c_str());
    Log.notice("%s MASK  %s " CR, tags::wifi, WiFi.subnetMask().toString().c_str());
    Log.notice("%s DNS   %s " CR, tags::wifi, WiFi.dnsIP().toString().c_str());
    Log.notice("%s HOST  %s " CR, tags::wifi, WiFi.getHostname());
    Log.notice("----------------------------------------------" CR);
#endif
  }

  if (WiFi.getMode() & WIFI_AP)
  {
#ifdef DEBUG_ONOFRE
    Log.notice("%s MODE AP" CR, tags::wifi);
    Log.notice("%s SSID %s " CR, tags::wifi, jw.getAPSSID().c_str());
    Log.notice("%s IP  %s  " CR, tags::wifi, WiFi.softAPIP().toString().c_str());
    Log.notice("%s MAC  %s " CR, tags::wifi, WiFi.softAPmacAddress().c_str());
    Log.notice("----------------------------------------------" CR);
#endif
  }
}

void enableScan()
{
  jw.enableScan(true);
}

void dissableAP()
{
  jw.enableAP(false);
}

// JustWifi retrying a saved network owns the station for up to its connect
// timeout. The setup API must neither scan nor start its own join meanwhile.
static bool justWifiJoinActive = false;

bool justWifiJoinInProgress()
{
  // The scan before the join, and the gap before a plain join, belong to it.
  return justWifiJoinActive || (scanJoin != nullptr && scanJoin->plain != plainjoin::NONE);
}

void infoCallback(justwifi_messages_t code, char *parameter)
{
  if (code == MESSAGE_CONNECTING)
    justWifiJoinActive = true;
  else if (code == MESSAGE_CONNECTED || code == MESSAGE_CONNECT_FAILED || code == MESSAGE_DISCONNECTED)
    justWifiJoinActive = false;
  if (code == MESSAGE_SCANNING)
    justWifiJoinActive = true;
  else if (code == MESSAGE_NO_NETWORKS || code == MESSAGE_NO_KNOWN_NETWORKS)
    justWifiJoinActive = false;
  trackScanJoin(code, parameter);

  switch (code)
  {
  case MESSAGE_ACCESSPOINT_FAILED:
  case MESSAGE_WPS_START:
  case MESSAGE_WPS_SUCCESS:
  case MESSAGE_WPS_ERROR:
  case MESSAGE_SMARTCONFIG_START:
  case MESSAGE_SMARTCONFIG_SUCCESS:
  case MESSAGE_SMARTCONFIG_ERROR:
  case MESSAGE_HOSTNAME_ERROR:
  case MESSAGE_DISCONNECTED:
    deviceLogP(PSTR("wifi desligado"));
  case MESSAGE_TURNING_OFF:
  case MESSAGE_TURNING_ON:
  case MESSAGE_SCANNING:
  case MESSAGE_SCAN_FAILED:
  case MESSAGE_NO_NETWORKS:
  case MESSAGE_NO_KNOWN_NETWORKS:
  case MESSAGE_FOUND_NETWORK:
  case MESSAGE_CONNECTING:
  case MESSAGE_CONNECT_WAITING:
  case MESSAGE_CONNECT_FAILED:
  case MESSAGE_ACCESSPOINT_DESTROYED:
  case MESSAGE_ACCESSPOINT_CREATING:
    break;

  case MESSAGE_CONNECTED:
    // JustWifi's disconnect() drops STA, and coming back up can restore the
    // default sleep setting, so this is asserted again where the link is real.
    WiFi.setSleep(kStationModemSleep);
    // RSSI and channel are the two numbers every signal complaint needs, and the
    // only place they exist is the moment the link comes up.
    // The BSSID says which access point of the SSID was picked. The format is
    // in flash, so the longer line costs the ESP8266 no RAM.
    deviceLogP(PSTR("wifi ligado %s ch%d %ddBm ip %s bssid %s"), WiFi.SSID().c_str(), WiFi.channel(),
               WiFi.RSSI(), WiFi.localIP().toString().c_str(), WiFi.BSSIDstr().c_str());
  {
    // WiFi.SSID()/psk() return temporary Strings. Capture them before staging
    // so the pending buffers never retain framework-owned pointers.
    const String connectedSsid = WiFi.SSID();
    const String connectedSecret = WiFi.psk();
    queuePendingWiFiCredentials(connectedSsid.c_str(), connectedSecret.c_str());
    drainPendingLegacyCredentials();
    // A fallback AP can still be alive when a saved network finally connects.
    // Tear its DNS/scan/radio resources down before the full WebUI, CloudIO and
    // MQTT compete for the ESP8266's small heap. Waiting sixty seconds here was
    // observed to leave only ~6.5 KB free and trigger an MQTT-side OOM reboot.
#ifdef ESP8266
    if (WiFi.getMode() & WIFI_AP)
    {
      stopCaptivePortal();
      dissableAP();
      delay(20);
    }
    // A boot that retries an update which found too little heap goes straight
    // to it: the panel, KNX, the cloud sync and its watchdog would take back
    // the heap the restart freed. The update ends in a restart either way, and
    // the next boot starts them as usual.
    if (otabootretry::pending())
    {
      otabootretry::onWifiConnected();
      break;
    }
#endif
    // The clock can only sync once there is a network, and anything scheduled
    // on the device depends on it.
    setupDeviceClock();
    setupWebPanel();
    startWebserver();
#ifdef WITH_KNX
    knx.start();
#endif
    config.requestCloudIOSync();
    config.startCloudIOWatchdog();
#ifdef DEBUG_ONOFRE
    Log.notice("----------------------------------------------" CR);
#endif
    infoWifi();
    break;
  }

  case MESSAGE_ACCESSPOINT_CREATED:
    deviceLogP(PSTR("rede de configuracao criada"));
    config.stopCloudIOWatchdog();
#ifdef DEBUG_ONOFRE
    Log.notice("----------------------------------------------" CR);
#endif
    infoWifi();
    setupCaptivePortal();
    startWebserver();
    break;
  }
}
void mdnsCallback(justwifi_messages_t code, char *parameter)
{

  if (code == MESSAGE_CONNECTED)
  {
    requestMDNSRefresh();
  }
#ifdef ESP8266
  else if (code == MESSAGE_DISCONNECTED)
  {
    // Nothing to probe or announce on without a link; the next connection asks
    // for a new responder (above).
    stopMDNSResponder();
  }
#endif
}
#endif
bool wifiConnected()
{
#ifdef ONOFRE_SETUP_PORTAL_API
  // A trial join from the setup API is not the board's network yet: MQTT,
  // CloudIO and the rest must not start on it while the AP is still serving.
  if (setupPortalOwnsStation())
    return false;
#endif
  return WiFi.status() == WL_CONNECTED;
}
void refreshMDNS()
{
  WiFiConfigSnapshot snapshot;
  if (!takeWiFiConfigSnapshot(snapshot))
  {
    requestMDNSRefresh();
    return;
  }

  bool success = false;
#if defined(ESP32) && ESP_ARDUINO_VERSION_MAJOR >= 3
  // A Mac asks mDNS for the IPv4 and the IPv6 address of "<name>.local" at
  // once, and waits for both. With no IPv6 address the responder answered the
  // AAAA question with the A record, so every lookup stalled five seconds: the
  // panel took that long to open by name and opened at once by IP. A
  // link-local address is enough for the responder to answer properly.
  //
  // Asked for here, on a live connection, where the core creates it at once.
  // Asked for in setupWiFi() it never appeared: the provisioning library
  // restarts the station interface afterwards and the request is lost with it.
  // The web server already listens on both families (AsyncTCP binds
  // IPADDR_TYPE_ANY). Arduino 3.x only: on 2.x that stack binds IPv4 alone.
  WiFi.enableIPv6();
#endif
#ifdef ESP32
  MDNS.end();
  success = MDNS.begin(snapshot.nodeId);
#endif
#ifdef ESP8266
  MDNS.removeService(snapshot.nodeId, "bhonofre", "tcp");
  MDNS.close();
  mdnsRunning = false;
  success = MDNS.begin(String(snapshot.nodeId), INADDR_ANY, 10);
  mdnsRunning = success;
#endif

  if (success)
  {
    MDNS.addService("bhonofre", "tcp", 80);
    MDNS.addServiceTxt("bhonofre", "tcp", "hardwareId", String(snapshot.chipId));
    MDNS.addServiceTxt("bhonofre", "tcp", "firmware", String(VERSION));
    MDNS.addServiceTxt("bhonofre", "tcp", "wifi", String(snapshot.wifiSSID));
#ifdef ESP32
    MDNS.addServiceTxt("bhonofre", "tcp", "mcu", "ESP32");
#endif
#ifdef ESP8266
    // Was published under "wifi", which added a second "wifi" record and left
    // ESP8266 boards without an "mcu" one; the apps read both.
    MDNS.addServiceTxt("bhonofre", "tcp", "mcu", "ESP8266");
#endif
  }
  else
  {
#ifdef DEBUG_ONOFRE
    Log.error("%s MDNS Error" CR, tags::wifi);
#endif
  }
}

#if defined(ONOFRE_WIFI_BLE)
#if !(defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3)
// WiFiGeneric.cpp; Arduino 2.x WiFiProv.cpp declares it the same way.
bool wifiLowLevelInit(bool persistent);
#endif

// A provisioned board joins through WiFiProv, which calls WiFi.begin() with no
// arguments: the driver joins with the station config it holds. Here that
// config names the AP: before every join (the first one at boot, and each one
// after a dropped link) the board scans for its SSID, picks the strongest
// BSSID and puts it, with its channel, in the config. The scan asks for the
// SSID by name, so a hidden network answers too; one the scan did not find is
// joined by SSID only, and so is the next try after a join to a BSSID failed.
// The core's own reconnect is turned off: it would rejoin the pinned BSSID.
//
// The pin lives in RAM only (WIFI_STORAGE_RAM after boot): the copy in flash
// stays SSID-only, with the sweep sorted by signal, so a rollback to an older
// image never inherits a BSSID it would hold on to after that AP is gone.
// A board that is not provisioned yet has no SSID and is left alone; its
// first join is the provisioning manager's.
namespace stajoin
{
enum State : uint8_t
{
  OFF,       // not provisioned at boot: WiFiProv and the core own the station
  JOINING,   // WiFi.begin() issued
  CONNECTED, // has an IP
  WAITING,   // before the next scan or plain join
  SCANNING,  // async scan for the SSID running
};
State state = OFF;
uint32_t since = 0;
uint32_t waitMs = 0;
bool pinned = false;
bool plainNext = false;
uint8_t failures = 0;
// A join, as long as JustWifi gives one on the other builds.
constexpr uint32_t kJoinTimeoutMs = 20000;
constexpr uint32_t kScanTimeoutMs = 15000;
// The core's default dwell; an active scan stays at least 100 ms a channel.
constexpr uint32_t kScanMsPerChannel = 300;
} // namespace stajoin

static bool readStationConfig(wifi_config_t &conf)
{
  return esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK && conf.sta.ssid[0] != '\0';
}

static void stationSsid(const wifi_config_t &conf, char (&ssid)[33])
{
  memcpy(ssid, conf.sta.ssid, 32);
  ssid[32] = '\0';
}

// The station config with the chosen AP, or with none (SSID only).
static void pinStation(wifi_config_t &conf, const apchoice::Choice *choice)
{
  conf.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
  conf.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
  if (choice != nullptr && choice->count > 0)
  {
    conf.sta.bssid_set = 1;
    memcpy(conf.sta.bssid, choice->best.bssid, sizeof(conf.sta.bssid));
    conf.sta.channel = (uint8_t)choice->best.channel;
  }
  else
  {
    conf.sta.bssid_set = 0;
    memset(conf.sta.bssid, 0, sizeof(conf.sta.bssid));
    conf.sta.channel = 0;
  }
  stajoin::pinned = choice != nullptr && choice->count > 0;
}

static void startStationJoin(const apchoice::Choice *choice)
{
  wifi_config_t conf;
  if (readStationConfig(conf))
  {
    pinStation(conf, choice);
    esp_wifi_set_config(WIFI_IF_STA, &conf);
    WiFi.begin();
  }
  stajoin::state = stajoin::JOINING;
  stajoin::since = millis();
}

static void waitStation(uint32_t ms)
{
  stajoin::state = stajoin::WAITING;
  stajoin::since = millis();
  stajoin::waitMs = ms;
}

// Boot: the same scan and pick, blocking (about 1.3-4 s, before anything else
// runs), so WiFiProv's WiFi.begin() already joins the chosen AP. Returns
// whether the board is provisioned.
static bool chooseStationApAtBoot()
{
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  // What beginProvision() does first anyway; it skips it once done. It also
  // starts the station, which the scan needs.
  WiFiProv.initProvision(WIFI_PROV_SCHEME_BLE, ONOFRE_PROV_SCHEME_HANDLER, false);
#else
  // What beginProvision() does first anyway; a second call does nothing.
  if (!wifiLowLevelInit(true))
    return false;
#endif
  wifi_config_t conf;
  if (!readStationConfig(conf))
    return false;
  // The copy in flash: SSID only, swept and sorted by signal (as 9.260 wrote
  // it). Everything below stays in RAM.
  if (conf.sta.scan_method != WIFI_ALL_CHANNEL_SCAN || conf.sta.sort_method != WIFI_CONNECT_AP_BY_SIGNAL ||
      conf.sta.bssid_set || conf.sta.channel != 0)
  {
    pinStation(conf, nullptr);
    esp_wifi_set_config(WIFI_IF_STA, &conf);
  }
  esp_wifi_set_storage(WIFI_STORAGE_RAM);

  char ssid[33];
  stationSsid(conf, ssid);
  const int16_t found = WiFi.scanNetworks(false, false, false, stajoin::kScanMsPerChannel, 0, ssid);
  const apchoice::Choice choice = found > 0 ? chooseFromScan(ssid) : apchoice::Choice();
  WiFi.scanDelete();
  logChoice(choice, ssid);
  pinStation(conf, &choice);
  esp_wifi_set_config(WIFI_IF_STA, &conf);
  return true;
}

static void loopStationJoin()
{
  using namespace stajoin;
  const uint32_t elapsed = millis() - since;
  switch (state)
  {
  case OFF:
    return;
  case JOINING:
    if (WiFi.isConnected())
    {
      state = CONNECTED;
      failures = 0;
      deviceLogP(PSTR("wifi ligado %s ch%d %ddBm ip %s bssid %s"), WiFi.SSID().c_str(), WiFi.channel(), WiFi.RSSI(),
                 WiFi.localIP().toString().c_str(), WiFi.BSSIDstr().c_str());
    }
    else if (elapsed > kJoinTimeoutMs)
    {
      WiFi.disconnect();
      if (pinned)
      {
        deviceLogP(PSTR("wifi falhou no AP escolhido: liga sem bssid"));
        plainNext = true;
        waitStation(0);
      }
      else
      {
        // 5 s, 10 s, 20 s, 40 s, then a minute between rounds.
        const uint32_t backoff = failures >= 4 ? 60000UL : 5000UL << failures;
        if (failures < 255)
          failures++;
        waitStation(backoff);
      }
    }
    break;
  case CONNECTED:
    if (!WiFi.isConnected())
    {
      deviceLogP(PSTR("wifi desligado"));
      // The link dropped: choose again, the AP it was on may be gone.
      waitStation(1000);
    }
    break;
  case WAITING:
    if (elapsed < waitMs)
      break;
    if (plainNext)
    {
      plainNext = false;
      startStationJoin(nullptr);
      break;
    }
    {
      wifi_config_t conf;
      if (!readStationConfig(conf))
      {
        waitStation(5000);
        break;
      }
      char ssid[33];
      stationSsid(conf, ssid);
      const int16_t started = WiFi.scanNetworks(true, false, false, kScanMsPerChannel, 0, ssid);
      if (started == WIFI_SCAN_FAILED)
      {
        // The driver is busy (a join of its own): join by SSID instead.
        startStationJoin(nullptr);
        break;
      }
      state = SCANNING;
      since = millis();
    }
    break;
  case SCANNING:
  {
    const int16_t found = WiFi.scanComplete();
    if (found == WIFI_SCAN_RUNNING && elapsed < kScanTimeoutMs)
      break;
    wifi_config_t conf;
    char ssid[33] = {};
    if (readStationConfig(conf))
      stationSsid(conf, ssid);
    const apchoice::Choice choice = found > 0 ? chooseFromScan(ssid) : apchoice::Choice();
    WiFi.scanDelete();
    logChoice(choice, ssid);
    startStationJoin(&choice);
    break;
  }
  }
}

void beginBleProvison()
{
  WiFiConfigSnapshot snapshot;
  if (!takeWiFiConfigSnapshot(snapshot))
    return;

  WiFi.setSleep(true);
  WiFi.onEvent(SysProvEvent);
  // Only the SoftAP scheme uses a key; BLE ignores it.
  const char *service_key = nullptr;
  uint8_t uuid[16] = {0xb4, 0xdf, 0x5a, 0x1c, 0x3f, 0x6b, 0xf4, 0xbf,
                      0xea, 0x4a, 0x82, 0x03, 0x04, 0x90, 0x1a, 0x02};
#ifdef ONOFRE_PROV_STARTS_BT_CONTROLLER
  // With NimBLE-Arduino linked in, protocomm's nimble_port_init() resolves to
  // the library's copy, which leaves the controller to NimBLEDevice::init().
  // Bring it up here, or the host faults inside the HCI transport setup.
  if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_IDLE)
  {
    esp_bt_controller_config_t btConfig = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&btConfig) != ESP_OK || esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK)
      return;
  }
#endif
  const bool provisioned = chooseStationApAtBoot();
  WiFiProv.beginProvision(WIFI_PROV_SCHEME_BLE, ONOFRE_PROV_SCHEME_HANDLER, WIFI_PROV_SECURITY_1, Provision::pop, snapshot.provisionId, service_key, uuid, false);
  if (provisioned)
  {
    // From here every join is loopStationJoin()'s, after a scan.
    WiFi.setAutoReconnect(false);
    stajoin::state = stajoin::JOINING;
    stajoin::since = millis();
  }
  WiFiProv.printQR(snapshot.provisionId, Provision::pop, "ble");
#ifdef ONOFRE_BLE_PROV_DEBUG
  bleProvDebugStart();
#endif
#ifdef DEBUG_ONOFRE
  Log.info("%s Begin Provisioning using BLE" CR, tags::wifi);
#endif
}
#endif
void setupWiFi()
{
#if defined(ONOFRE_WIFI_BLE)
  // On the Bridge this runs first, so the controller is up before JustWifi
  // takes the station and raises the access point. An image with only one of
  // the two never compiles the other call.
  beginBleProvison();
#endif
#if defined(ONOFRE_WIFI_AP)
  // Bring the radio up before touching it. setSleep() was the first WiFi call in
  // this function, so the driver did not exist yet and it did nothing — modem
  // sleep stayed on, which is what a weak, slowly-improving signal looks like.
  // The boot log said so out loud a few lines later: reloadWiFiConfig() calls
  // jw.disconnect(), and that came back ESP_ERR_WIFI_NOT_INIT at 75 ms.
  // jw.enableSTA() only sets a flag of its own, so it cannot be relied on here.
  // On the Bridge, beginBleProvison() already started the radio; this still
  // turns modem sleep off and subscribes JustWifi before the access point.
  WiFi.enableSTA(true);
  WiFi.setSleep(kStationModemSleep);
  jw.subscribe(infoCallback);
  jw.subscribe(mdnsCallback);
#endif
#if defined(ONOFRE_WIFI_AP)
#if JUSTWIFI_ENABLE_SMARTCONFIG
  WiFiConfigSnapshot snapshot;
  if (takeWiFiConfigSnapshot(snapshot) && snapshot.wifiSSID[0] == '\0')
    jw.startSmartConfig();
#endif
  jw.enableAP(false);
  jw.enableAPFallback(true);
  jw.enableSTA(true);
  reloadWiFiConfig();
#endif
}

void loopWiFi()
{

#if defined(ONOFRE_WIFI_BLE)
  // Complete any provisioning write/save that could not acquire from the ESP
  // event callback. This path is fail-fast too and simply retries next loop.
  drainPendingProvisioningCredentials();
  // The Bridge's station and access point belong to JustWifi. WiFiProv still
  // advertises, and a credential it receives is reloaded onto JustWifi below.
#if !defined(ONOFRE_PROV_BOTH)
  loopStationJoin();
#endif
#endif

#if defined(ONOFRE_WIFI_AP)
  // The setup API keeps the AP up after its own join until the app has read
  // the result; the board restarts then, so it never needs this teardown.
  if ((WiFi.getMode() & WIFI_AP) && WiFi.isConnected() && connectedOn + 60000 < millis() &&
      !setupPortalOwnsStation())
  {
    dissableAP();
  }
  // Before jw.loop(): a join it would start is held off in the same pass.
  setupPortalLoop();
#if defined(ESP8266)
  restartreport::enterPhase(restartreport::PHASE_WIFI);
#endif
  jw.loop();
  applyPlainJoin();
  drainPendingLegacyCredentials();
#if defined(ESP8266)
  // Only for a responder that was started, on a live link. On a dead one it is
  // stopped: it kept probing and announcing there, and the multicast sends
  // wait for the radio without yielding (9.264: soft watchdog in the mDNS update).
  restartreport::enterPhase(restartreport::PHASE_MDNS_UPDATE);
  const bool link = mdnsLinkUp();
  if (mdnsguard::shouldUpdate(mdnsRunning, link))
    MDNS.update();
  else if (mdnsguard::shouldStop(mdnsRunning, link))
    stopMDNSResponder();
#endif
#endif

#ifdef ESP8266
  // An update retry at boot wants the heap mDNS would take; the request stays
  // queued, and the device restarts after the update either way.
  if (otabootretry::pending())
    return;
#endif
  if (takeMDNSRefreshRequest())
  {
#ifdef ESP8266
    // A link that flaps asks for a new responder at every connection, and each
    // one probes three times and announces eight. At most one per interval; a
    // request that comes too soon waits for it.
    const uint32_t now = millis();
    if (mdnsguard::refreshDue(mdnsRefreshedBefore, now, mdnsRefreshedAt))
    {
      mdnsRefreshedBefore = true;
      mdnsRefreshedAt = now;
      restartreport::enterPhase(restartreport::PHASE_MDNS_REFRESH);
      refreshMDNS();
    }
    else
      requestMDNSRefresh();
#else
    refreshMDNS();
#endif
  }
}

#ifdef ESP8266
void stopMDNSForUpdate()
{
  MDNS.end();
  mdnsRunning = false;
}
#endif
