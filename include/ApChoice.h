#pragma once
// Which access point of an SSID to join, from a finished Wi-Fi scan.
//
// Header-only and free of Arduino types so the host test
// (tools/test_ap_choice.cpp) builds the same code the firmware runs. C++11:
// the ESP32 and ESP32-C3 builds compile it as gnu++11.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace apchoice
{

struct Sighting
{
  uint8_t bssid[6];
  int32_t channel;
  int32_t rssi;
};

struct Choice
{
  /** How many sightings of the SSID the scan had (one per BSSID). */
  int count;
  /** The strongest one. Meaningless when count is 0. */
  Sighting best;
  /** The strongest of the others. Meaningless when count < 2. */
  Sighting runnerUp;
};

inline bool better(const Sighting &a, const Sighting &b)
{
  return a.rssi > b.rssi;
}

/**
 * Picks the strongest BSSID of `ssid` among `total` scan results.
 * `at(i, sighting)` fills the i-th result and returns true when its SSID is
 * `ssid`; results of other networks return false and are skipped. A tie keeps
 * the earlier result, as JustWifi's own pick does.
 */
template <typename At>
Choice pick(int total, At at)
{
  Choice choice;
  memset(&choice, 0, sizeof(choice));
  for (int i = 0; i < total; i++)
  {
    Sighting sighting;
    memset(&sighting, 0, sizeof(sighting));
    if (!at(i, sighting))
      continue;
    if (choice.count == 0)
      choice.best = sighting;
    else if (better(sighting, choice.best))
    {
      choice.runnerUp = choice.best;
      choice.best = sighting;
    }
    else if (choice.count == 1 || better(sighting, choice.runnerUp))
      choice.runnerUp = sighting;
    choice.count++;
  }
  return choice;
}

/** «AA:BB:CC:DD:EE:FF» into `out` (at least 18 bytes). */
inline void formatBssid(const uint8_t bssid[6], char *out, size_t size)
{
  snprintf(out, size, "%02X:%02X:%02X:%02X:%02X:%02X", bssid[0], bssid[1], bssid[2], bssid[3], bssid[4],
           bssid[5]);
}

} // namespace apchoice
