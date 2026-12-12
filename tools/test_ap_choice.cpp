// Host test for include/ApChoice.h: which BSSID of an SSID a join names.
//
// The scans below are the ones the house network gives: SSID IOTBH on five
// U7 access points, 2.4 GHz on channels 1, 6 and 11, plus other networks.
#include "ApChoice.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{
int failures = 0;

void expect(bool condition, const char *what)
{
  if (!condition)
  {
    std::printf("FAIL: %s\n", what);
    failures++;
  }
}

struct Result
{
  std::string ssid;
  uint8_t bssid[6];
  int32_t channel;
  int32_t rssi;
};

apchoice::Choice pickFrom(const std::vector<Result> &scan, const char *ssid)
{
  return apchoice::pick((int)scan.size(), [&](int i, apchoice::Sighting &sighting) {
    if (scan[i].ssid != ssid)
      return false;
    std::memcpy(sighting.bssid, scan[i].bssid, 6);
    sighting.channel = scan[i].channel;
    sighting.rssi = scan[i].rssi;
    return true;
  });
}

std::string bssidText(const uint8_t bssid[6])
{
  char text[18];
  apchoice::formatBssid(bssid, text, sizeof(text));
  return text;
}

// The wled (SP803E) in the lobby: channel 1 seen first, the lobby AP on
// channel 6 much stronger. The driver joined the channel 1 one.
const std::vector<Result> kLobby = {
    {"IOTBH", {0x90, 0x41, 0xb2, 0x52, 0x5b, 0xad}, 1, -75},
    {"AMIGOS", {0x26, 0x0b, 0x8b, 0x0e, 0xd1, 0x71}, 1, -60},
    {"IOTBH", {0x90, 0x41, 0xb2, 0xb0, 0xb5, 0x8d}, 6, -54},
    {"IOTBH", {0x1c, 0x0b, 0x8b, 0x0e, 0xd1, 0x71}, 11, -88},
    {"IOTBH", {0xa8, 0x9c, 0x6c, 0xa2, 0xbd, 0xf1}, 11, -81},
};

void strongestWinsWhereverItIs()
{
  const apchoice::Choice choice = pickFrom(kLobby, "IOTBH");
  expect(choice.count == 4, "four IOTBH sightings");
  expect(bssidText(choice.best.bssid) == "90:41:B2:B0:B5:8D", "best is the lobby AP");
  expect(choice.best.channel == 6 && choice.best.rssi == -54, "best channel and rssi");
  expect(bssidText(choice.runnerUp.bssid) == "90:41:B2:52:5B:AD", "runner-up is the channel 1 AP");
  expect(choice.runnerUp.channel == 1 && choice.runnerUp.rssi == -75, "runner-up channel and rssi");
}

void otherNetworksNeverCount()
{
  // AMIGOS at -60 is stronger than three IOTBH APs and must not be the
  // runner-up nor be counted.
  const apchoice::Choice choice = pickFrom(kLobby, "AMIGOS");
  expect(choice.count == 1, "one AMIGOS sighting");
  expect(choice.best.rssi == -60, "AMIGOS best");
}

void absentSsidPicksNothing()
{
  // A hidden network, or one out of range: the join goes by SSID only.
  expect(pickFrom(kLobby, "HIDDEN").count == 0, "absent SSID");
  expect(pickFrom({}, "IOTBH").count == 0, "empty scan");
  // SSIDs are compared whole, not by prefix.
  expect(pickFrom(kLobby, "IOT").count == 0, "prefix is not a match");
}

void runnerUpFollowsTheOrder()
{
  // Strongest last, weakest first, and a runner-up that arrives after the best.
  const std::vector<Result> scan = {
      {"IOTBH", {1, 0, 0, 0, 0, 1}, 1, -90},
      {"IOTBH", {1, 0, 0, 0, 0, 2}, 11, -70},
      {"IOTBH", {1, 0, 0, 0, 0, 3}, 6, -50},
      {"IOTBH", {1, 0, 0, 0, 0, 4}, 1, -60},
  };
  const apchoice::Choice choice = pickFrom(scan, "IOTBH");
  expect(choice.count == 4, "four sightings");
  expect(choice.best.bssid[5] == 3, "best is -50");
  expect(choice.runnerUp.bssid[5] == 4, "runner-up is -60");
}

void tieKeepsTheFirst()
{
  // As JustWifi's _populate(): equal RSSI keeps the earlier result.
  const std::vector<Result> scan = {
      {"IOTBH", {2, 0, 0, 0, 0, 1}, 1, -60},
      {"IOTBH", {2, 0, 0, 0, 0, 2}, 6, -60},
  };
  const apchoice::Choice choice = pickFrom(scan, "IOTBH");
  expect(choice.best.bssid[5] == 1, "tie keeps the first");
  expect(choice.runnerUp.bssid[5] == 2, "tie: second is the runner-up");
}

void singleSightingHasNoRunnerUp()
{
  const std::vector<Result> scan = {{"IOTBH", {3, 0, 0, 0, 0, 1}, 11, -40}};
  const apchoice::Choice choice = pickFrom(scan, "IOTBH");
  expect(choice.count == 1, "one sighting");
  expect(choice.best.channel == 11, "the only one is the best");
}

void logLinesFitTheDeviceLog()
{
  // kDeviceLogLineSize is 88 with an 8-byte «0:00:00 » stamp in front.
  char bssid[18];
  const uint8_t widest[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
  apchoice::formatBssid(widest, bssid, sizeof(bssid));
  expect(std::strlen(bssid) == 17, "bssid text is 17 characters");
  char line[128];
  std::snprintf(line, sizeof(line), "wifi escolhido %s ch%d %ddBm (melhor de %d)", bssid, 13, -100, 99);
  expect(std::strlen(line) + 8 < 88, "chosen line fits");
  std::snprintf(line, sizeof(line), "wifi seguinte %s ch%d %ddBm", bssid, 13, -100);
  expect(std::strlen(line) + 8 < 88, "runner-up line fits");
}
} // namespace

int main()
{
  strongestWinsWhereverItIs();
  otherNetworksNeverCount();
  absentSsidPicksNothing();
  runnerUpFollowsTheOrder();
  tieKeepsTheFirst();
  singleSightingHasNoRunnerUp();
  logLinesFitTheDeviceLog();
  if (failures == 0)
    std::printf("ok\n");
  return failures == 0 ? 0 : 1;
}
