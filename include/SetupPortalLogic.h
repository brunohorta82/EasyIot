#pragma once
/**
 * Pure decisions behind the access-point setup JSON API (/api/info, /api/scan,
 * /api/wifi, /api/wifi/status).
 *
 * Nothing here touches the radio, the clock or Arduino: scan entries, station
 * disconnect reasons and request fields go in, plain values come out. That keeps
 * the rules the OnOfre apps depend on -- which networks are listed and in what
 * order, when a failed join counts as a wrong password, which requests are
 * refused and why -- testable on the host (tools/test_setup_portal_logic.cpp).
 * The radio side lives in src/SetupPortal.cpp.
 */
#include <stddef.h>
#include <stdint.h>

#ifdef ARDUINO
#include <Arduino.h>
#else
#ifndef PROGMEM
#define PROGMEM
#endif
#ifndef pgm_read_ptr
#define pgm_read_ptr(address) (*(address))
#endif
#endif

namespace setupportal
{
// What one station join attempt is doing, as GET /api/wifi/status reports it.
enum class WifiState : uint8_t
{
  IDLE,
  CONNECTING,
  CONNECTED,
  WRONG_PASSWORD,
  NO_AP,
  FAILED
};

// Why POST /api/wifi refused a request before touching the radio.
enum class RequestError : uint8_t
{
  NONE,
  MISSING_SSID,
  TOO_LONG,
  INVALID_PASSWORD,
  MISSING_TEMPLATE,
  INVALID_TEMPLATE
};

// The stored SSID is char[32] and every JustWifi build refuses an SSID longer
// than 31 bytes in addNetwork(), so a 32-byte SSID would be saved and then never
// joined. Refuse it up front instead.
constexpr size_t kMaxSsidBytes = 31;
// WPA2 passphrase: 8..63 characters; empty means an open network.
constexpr size_t kMinPasswordBytes = 8;
constexpr size_t kMaxPasswordBytes = 63;

// Station disconnect reasons. ESP-IDF (wifi_err_reason_t) and the ESP8266 SDK
// (WiFiDisconnectReason) share this numbering for the codes used here.
namespace reason
{
constexpr uint16_t AUTH_EXPIRE = 2;
constexpr uint16_t MIC_FAILURE = 14;
constexpr uint16_t FOUR_WAY_HANDSHAKE_TIMEOUT = 15;
constexpr uint16_t NO_AP_FOUND = 201;
constexpr uint16_t AUTH_FAIL = 202;
constexpr uint16_t HANDSHAKE_TIMEOUT = 204;
// ESP-IDF 5.x only: an AP with that SSID exists but not with a usable
// security mode / above the RSSI threshold. For the app it is "not found".
constexpr uint16_t NO_AP_FOUND_W_COMPATIBLE_SECURITY = 210;
constexpr uint16_t NO_AP_FOUND_IN_AUTHMODE_THRESHOLD = 211;
constexpr uint16_t NO_AP_FOUND_IN_RSSI_THRESHOLD = 212;
} // namespace reason

/** WRONG_PASSWORD, NO_AP, or CONNECTING when the reason proves nothing yet. */
WifiState classifyDisconnectReason(uint16_t reason);

// What the station has told us since the attempt began.
struct AttemptEvidence
{
  uint8_t wrongPasswordEvents = 0;
  uint8_t noApEvents = 0;
  // ESP8266 only: WiFi.status() said WL_WRONG_PASSWORD / WL_NO_SSID_AVAIL.
  bool statusWrongPassword = false;
  bool statusNoAp = false;
};

void recordDisconnectReason(AttemptEvidence &evidence, uint16_t reason);

// A wrong password ends the attempt at once: the app should ask again without
// making the person wait. "Not found" needs a second sighting, because one
// missed probe on a weak network is not proof. Anything else waits for the
// timeout, which then reports what was seen (no_ap) or failed.
constexpr uint32_t kAttemptTimeoutMs = 20000;
constexpr uint8_t kNoApEventsToGiveUp = 2;
WifiState decideAttempt(const AttemptEvidence &evidence, uint32_t elapsedMs,
                        uint32_t timeoutMs = kAttemptTimeoutMs);

// Restart timing once a join succeeded and the config is stored: give the app
// time to read "connected" before the AP disappears. When the AP moved channel
// with the station the phone may need a few seconds to rejoin, so wait for the
// first read and only then count the grace period; never wait forever.
constexpr uint32_t kRestartGraceAfterReadMs = 5000;
constexpr uint32_t kRestartUnreadCeilingMs = 30000;
bool shouldRestartAfterConnect(uint32_t sinceConnectedMs, bool statusRead,
                               uint32_t sinceFirstReadMs);

/** The one rule POST /api/wifi applies before anything else. Lengths are bytes. */
RequestError validateRequest(size_t ssidLength, size_t passwordLength, bool needsTemplate,
                             bool templateGiven, bool templateAllowed);

// Scan results as /api/scan lists them, plus what a join needs to skip its own
// all-channel search (channel and BSSID of the strongest access point).
struct ScannedNetwork
{
  char ssid[33];
  int8_t rssi;
  bool secure;
  uint8_t channel;
  uint8_t bssid[6];
};

/**
 * Fold one scan entry into list[0..count): hidden (empty) SSIDs are skipped, a
 * repeated SSID keeps its strongest sighting, and a full list drops its weakest
 * entry for a stronger newcomer. Returns the new count.
 */
size_t mergeScannedNetwork(ScannedNetwork *list, size_t count, size_t capacity,
                           const ScannedNetwork &candidate);
/** Strongest first. Stable, so equal RSSI keeps the scan order. */
void sortByRssi(ScannedNetwork *list, size_t count);
/** Index of ssid in list, or -1. */
int findNetwork(const ScannedNetwork *list, size_t count, const char *ssid);

// JSON spellings. On the ESP8266 they live in flash (PROGMEM): read them with
// FPSTR()/strcpy_P, never as plain char pointers.
const char *wifiStateName(WifiState state);
const char *requestErrorName(RequestError error);
} // namespace setupportal
