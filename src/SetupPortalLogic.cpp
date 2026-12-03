// Pure rules of the access-point setup JSON API. See include/SetupPortalLogic.h.
#include "SetupPortalLogic.h"
#include <string.h>

namespace setupportal
{
WifiState classifyDisconnectReason(uint16_t code)
{
  switch (code)
  {
  // The access point answered and refused the key: WPA2 reports a 4-way
  // handshake that never completes (15/204), WPA3/SAE an authentication
  // failure (202), a bad MIC is a wrong key by definition (14).
  case reason::MIC_FAILURE:
  case reason::FOUR_WAY_HANDSHAKE_TIMEOUT:
  case reason::AUTH_FAIL:
  case reason::HANDSHAKE_TIMEOUT:
    return WifiState::WRONG_PASSWORD;
  case reason::NO_AP_FOUND:
  case reason::NO_AP_FOUND_W_COMPATIBLE_SECURITY:
  case reason::NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
  case reason::NO_AP_FOUND_IN_RSSI_THRESHOLD:
    return WifiState::NO_AP;
  default:
    // AUTH_EXPIRE, ASSOC_LEAVE, BEACON_TIMEOUT, ... happen on a weak or busy
    // link too; they prove nothing about the password.
    return WifiState::CONNECTING;
  }
}

void recordDisconnectReason(AttemptEvidence &evidence, uint16_t code)
{
  switch (classifyDisconnectReason(code))
  {
  case WifiState::WRONG_PASSWORD:
    if (evidence.wrongPasswordEvents < 0xFF)
      evidence.wrongPasswordEvents++;
    break;
  case WifiState::NO_AP:
    if (evidence.noApEvents < 0xFF)
      evidence.noApEvents++;
    break;
  default:
    break;
  }
}

WifiState decideAttempt(const AttemptEvidence &evidence, uint32_t elapsedMs, uint32_t timeoutMs)
{
  if (evidence.wrongPasswordEvents > 0 || evidence.statusWrongPassword)
    return WifiState::WRONG_PASSWORD;
  if (evidence.noApEvents >= kNoApEventsToGiveUp)
    return WifiState::NO_AP;
  if (elapsedMs < timeoutMs)
    return WifiState::CONNECTING;
  if (evidence.noApEvents > 0 || evidence.statusNoAp)
    return WifiState::NO_AP;
  return WifiState::FAILED;
}

bool shouldRestartAfterConnect(uint32_t sinceConnectedMs, bool statusRead, uint32_t sinceFirstReadMs)
{
  if (statusRead && sinceFirstReadMs >= kRestartGraceAfterReadMs)
    return true;
  return sinceConnectedMs >= kRestartUnreadCeilingMs;
}

RequestError validateRequest(size_t ssidLength, size_t passwordLength, bool needsTemplate,
                             bool templateGiven, bool templateAllowed)
{
  if (ssidLength == 0)
    return RequestError::MISSING_SSID;
  if (ssidLength > kMaxSsidBytes || passwordLength > kMaxPasswordBytes)
    return RequestError::TOO_LONG;
  if (passwordLength > 0 && passwordLength < kMinPasswordBytes)
    return RequestError::INVALID_PASSWORD;
  // A configured board keeps its feature graph, exactly as the HTML form does
  // when it submits the hidden selector: a template is only read on first setup.
  if (needsTemplate)
  {
    if (!templateGiven)
      return RequestError::MISSING_TEMPLATE;
    if (!templateAllowed)
      return RequestError::INVALID_TEMPLATE;
  }
  return RequestError::NONE;
}

int findNetwork(const ScannedNetwork *list, size_t count, const char *ssid)
{
  for (size_t i = 0; i < count; i++)
  {
    if (strcmp(list[i].ssid, ssid) == 0)
      return static_cast<int>(i);
  }
  return -1;
}

size_t mergeScannedNetwork(ScannedNetwork *list, size_t count, size_t capacity,
                           const ScannedNetwork &candidate)
{
  if (candidate.ssid[0] == '\0' || capacity == 0)
    return count;
  const int existing = findNetwork(list, count, candidate.ssid);
  if (existing >= 0)
  {
    // Mesh systems and repeaters show one SSID several times; the strongest
    // sighting is the one worth listing and joining.
    if (candidate.rssi > list[existing].rssi)
      list[existing] = candidate;
    return count;
  }
  if (count < capacity)
  {
    list[count] = candidate;
    return count + 1;
  }
  size_t weakest = 0;
  for (size_t i = 1; i < count; i++)
  {
    if (list[i].rssi < list[weakest].rssi)
      weakest = i;
  }
  if (candidate.rssi > list[weakest].rssi)
    list[weakest] = candidate;
  return count;
}

void sortByRssi(ScannedNetwork *list, size_t count)
{
  // Insertion sort: a scan rarely holds more than a couple of dozen entries,
  // and it is stable without needing any scratch memory.
  for (size_t i = 1; i < count; i++)
  {
    const ScannedNetwork current = list[i];
    size_t j = i;
    while (j > 0 && list[j - 1].rssi < current.rssi)
    {
      list[j] = list[j - 1];
      j--;
    }
    list[j] = current;
  }
}

namespace
{
const char kIdle[] PROGMEM = "idle";
const char kConnecting[] PROGMEM = "connecting";
const char kConnected[] PROGMEM = "connected";
const char kWrongPassword[] PROGMEM = "wrong_password";
const char kNoAp[] PROGMEM = "no_ap";
const char kFailed[] PROGMEM = "failed";
const char kNone[] PROGMEM = "";
const char kMissingSsid[] PROGMEM = "missing_ssid";
const char kTooLong[] PROGMEM = "too_long";
const char kInvalidPassword[] PROGMEM = "invalid_password";
const char kMissingTemplate[] PROGMEM = "missing_template";
const char kInvalidTemplate[] PROGMEM = "invalid_template";

// Indexed by the enum value. Pointer tables rather than switches: GCC turns a
// switch returning pointers into a lookup table in .rodata, which the ESP8266
// keeps in RAM; these stay in flash.
const char *const kStateNames[] PROGMEM = {kIdle, kConnecting, kConnected,
                                           kWrongPassword, kNoAp, kFailed};
const char *const kErrorNames[] PROGMEM = {kNone, kMissingSsid, kTooLong,
                                           kInvalidPassword, kMissingTemplate, kInvalidTemplate};
} // namespace

const char *wifiStateName(WifiState state)
{
  const size_t index = static_cast<size_t>(state);
  if (index >= sizeof(kStateNames) / sizeof(kStateNames[0]))
    return kFailed;
  return static_cast<const char *>(pgm_read_ptr(&kStateNames[index]));
}

const char *requestErrorName(RequestError error)
{
  const size_t index = static_cast<size_t>(error);
  if (index >= sizeof(kErrorNames) / sizeof(kErrorNames[0]))
    return kNone;
  return static_cast<const char *>(pgm_read_ptr(&kErrorNames[index]));
}
} // namespace setupportal
