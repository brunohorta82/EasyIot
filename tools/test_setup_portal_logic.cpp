// Host test of the setup JSON API rules (src/SetupPortalLogic.cpp). Run through
// tools/test_setup_portal.py, or by hand:
//   g++ -std=c++11 -Wall -Wextra -Iinclude tools/test_setup_portal_logic.cpp src/SetupPortalLogic.cpp -o t && ./t
#include "SetupPortalLogic.h"
#include <stdio.h>
#include <string.h>

using namespace setupportal;

static int failures = 0;

#define CHECK(condition)                                               \
  do                                                                   \
  {                                                                    \
    if (!(condition))                                                  \
    {                                                                  \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);      \
      failures++;                                                      \
    }                                                                  \
  } while (0)

static ScannedNetwork network(const char *ssid, int rssi, uint8_t channel = 1)
{
  ScannedNetwork entry;
  memset(&entry, 0, sizeof(entry));
  strncpy(entry.ssid, ssid, sizeof(entry.ssid) - 1);
  entry.rssi = static_cast<int8_t>(rssi);
  entry.secure = true;
  entry.channel = channel;
  entry.bssid[5] = static_cast<uint8_t>(channel);
  return entry;
}

static void scanListIsDedupedAndSorted()
{
  ScannedNetwork list[8];
  size_t count = 0;
  count = mergeScannedNetwork(list, count, 8, network("CasaHorta", -70, 1));
  count = mergeScannedNetwork(list, count, 8, network("", -30, 2)); // hidden: skipped
  count = mergeScannedNetwork(list, count, 8, network("Vizinho", -80, 6));
  count = mergeScannedNetwork(list, count, 8, network("CasaHorta", -52, 11)); // stronger repeat
  count = mergeScannedNetwork(list, count, 8, network("CasaHorta", -90, 3));  // weaker repeat
  count = mergeScannedNetwork(list, count, 8, network("Cafe", -60, 4));
  sortByRssi(list, count);

  CHECK(count == 3);
  CHECK(strcmp(list[0].ssid, "CasaHorta") == 0);
  CHECK(list[0].rssi == -52);
  // The join hint is the strongest sighting's channel and BSSID.
  CHECK(list[0].channel == 11);
  CHECK(list[0].bssid[5] == 11);
  CHECK(strcmp(list[1].ssid, "Cafe") == 0);
  CHECK(strcmp(list[2].ssid, "Vizinho") == 0);
  CHECK(findNetwork(list, count, "Vizinho") == 2);
  CHECK(findNetwork(list, count, "Nope") == -1);
}

static void fullListKeepsTheStrongest()
{
  ScannedNetwork list[2];
  size_t count = 0;
  count = mergeScannedNetwork(list, count, 2, network("A", -80));
  count = mergeScannedNetwork(list, count, 2, network("B", -60));
  count = mergeScannedNetwork(list, count, 2, network("C", -90)); // weaker than all: dropped
  count = mergeScannedNetwork(list, count, 2, network("D", -50)); // replaces A
  sortByRssi(list, count);
  CHECK(count == 2);
  CHECK(strcmp(list[0].ssid, "D") == 0);
  CHECK(strcmp(list[1].ssid, "B") == 0);
}

static void sortIsStable()
{
  ScannedNetwork list[3] = {network("first", -60), network("second", -60), network("loud", -40)};
  sortByRssi(list, 3);
  CHECK(strcmp(list[0].ssid, "loud") == 0);
  CHECK(strcmp(list[1].ssid, "first") == 0);
  CHECK(strcmp(list[2].ssid, "second") == 0);
}

static void reasonsMapToStates()
{
  CHECK(classifyDisconnectReason(reason::AUTH_FAIL) == WifiState::WRONG_PASSWORD);
  CHECK(classifyDisconnectReason(reason::FOUR_WAY_HANDSHAKE_TIMEOUT) == WifiState::WRONG_PASSWORD);
  CHECK(classifyDisconnectReason(reason::HANDSHAKE_TIMEOUT) == WifiState::WRONG_PASSWORD);
  CHECK(classifyDisconnectReason(reason::MIC_FAILURE) == WifiState::WRONG_PASSWORD);
  CHECK(classifyDisconnectReason(reason::NO_AP_FOUND) == WifiState::NO_AP);
  CHECK(classifyDisconnectReason(reason::NO_AP_FOUND_W_COMPATIBLE_SECURITY) == WifiState::NO_AP);
  CHECK(classifyDisconnectReason(reason::NO_AP_FOUND_IN_RSSI_THRESHOLD) == WifiState::NO_AP);
  // Weak-link noise proves nothing.
  CHECK(classifyDisconnectReason(reason::AUTH_EXPIRE) == WifiState::CONNECTING);
  CHECK(classifyDisconnectReason(8) == WifiState::CONNECTING);   // ASSOC_LEAVE (our own disconnect)
  CHECK(classifyDisconnectReason(200) == WifiState::CONNECTING); // BEACON_TIMEOUT
}

static void attemptDecisions()
{
  AttemptEvidence evidence;
  CHECK(decideAttempt(evidence, 0) == WifiState::CONNECTING);
  CHECK(decideAttempt(evidence, kAttemptTimeoutMs - 1) == WifiState::CONNECTING);
  CHECK(decideAttempt(evidence, kAttemptTimeoutMs) == WifiState::FAILED);

  // A wrong password ends the attempt at once.
  recordDisconnectReason(evidence, reason::AUTH_EXPIRE);
  CHECK(decideAttempt(evidence, 1000) == WifiState::CONNECTING);
  recordDisconnectReason(evidence, reason::FOUR_WAY_HANDSHAKE_TIMEOUT);
  CHECK(decideAttempt(evidence, 1000) == WifiState::WRONG_PASSWORD);

  // One "not found" is not proof; two are; at the timeout one is enough.
  AttemptEvidence missing;
  recordDisconnectReason(missing, reason::NO_AP_FOUND);
  CHECK(decideAttempt(missing, 3000) == WifiState::CONNECTING);
  CHECK(decideAttempt(missing, kAttemptTimeoutMs) == WifiState::NO_AP);
  recordDisconnectReason(missing, reason::NO_AP_FOUND);
  CHECK(decideAttempt(missing, 6000) == WifiState::NO_AP);

  // The ESP8266 status verdicts.
  AttemptEvidence status;
  status.statusWrongPassword = true;
  CHECK(decideAttempt(status, 100) == WifiState::WRONG_PASSWORD);
  AttemptEvidence statusMissing;
  statusMissing.statusNoAp = true;
  CHECK(decideAttempt(statusMissing, 100) == WifiState::CONNECTING);
  CHECK(decideAttempt(statusMissing, kAttemptTimeoutMs) == WifiState::NO_AP);
}

static void restartTiming()
{
  // Unread: wait up to the ceiling.
  CHECK(!shouldRestartAfterConnect(10000, false, 0));
  CHECK(shouldRestartAfterConnect(kRestartUnreadCeilingMs, false, 0));
  // Read: the grace period counts from the first read.
  CHECK(!shouldRestartAfterConnect(12000, true, 4999));
  CHECK(shouldRestartAfterConnect(12000, true, 5000));
}

static void requestValidation()
{
  CHECK(validateRequest(0, 8, false, false, false) == RequestError::MISSING_SSID);
  CHECK(validateRequest(31, 63, false, false, false) == RequestError::NONE);
  CHECK(validateRequest(32, 8, false, false, false) == RequestError::TOO_LONG);
  CHECK(validateRequest(5, 64, false, false, false) == RequestError::TOO_LONG);
  CHECK(validateRequest(5, 0, false, false, false) == RequestError::NONE); // open network
  CHECK(validateRequest(5, 1, false, false, false) == RequestError::INVALID_PASSWORD);
  CHECK(validateRequest(5, 7, false, false, false) == RequestError::INVALID_PASSWORD);
  CHECK(validateRequest(5, 8, false, false, false) == RequestError::NONE);
  // First setup: a template is required and must be one of the choices.
  CHECK(validateRequest(5, 8, true, false, false) == RequestError::MISSING_TEMPLATE);
  CHECK(validateRequest(5, 8, true, true, false) == RequestError::INVALID_TEMPLATE);
  CHECK(validateRequest(5, 8, true, true, true) == RequestError::NONE);
  // A configured board ignores a template, like the HTML form's hidden field.
  CHECK(validateRequest(5, 8, false, true, false) == RequestError::NONE);
}

static void jsonSpellings()
{
  CHECK(strcmp(wifiStateName(WifiState::IDLE), "idle") == 0);
  CHECK(strcmp(wifiStateName(WifiState::CONNECTING), "connecting") == 0);
  CHECK(strcmp(wifiStateName(WifiState::CONNECTED), "connected") == 0);
  CHECK(strcmp(wifiStateName(WifiState::WRONG_PASSWORD), "wrong_password") == 0);
  CHECK(strcmp(wifiStateName(WifiState::NO_AP), "no_ap") == 0);
  CHECK(strcmp(wifiStateName(WifiState::FAILED), "failed") == 0);
  CHECK(strcmp(requestErrorName(RequestError::MISSING_SSID), "missing_ssid") == 0);
  CHECK(strcmp(requestErrorName(RequestError::TOO_LONG), "too_long") == 0);
  CHECK(strcmp(requestErrorName(RequestError::INVALID_PASSWORD), "invalid_password") == 0);
  CHECK(strcmp(requestErrorName(RequestError::MISSING_TEMPLATE), "missing_template") == 0);
  CHECK(strcmp(requestErrorName(RequestError::INVALID_TEMPLATE), "invalid_template") == 0);
}

int main()
{
  scanListIsDedupedAndSorted();
  fullListKeepsTheStrongest();
  sortIsStable();
  reasonsMapToStates();
  attemptDecisions();
  restartTiming();
  requestValidation();
  jsonSpellings();
  if (failures != 0)
  {
    printf("%d check(s) failed\n", failures);
    return 1;
  }
  printf("all checks passed\n");
  return 0;
}
