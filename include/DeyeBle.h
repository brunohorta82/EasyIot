#pragma once
/**
 * Background poller for a Deye inverter behind a WiBLE (Bluetooth LE) logger.
 *
 * Built only with DEYE_BLE_SUPPORT, which platformio.ini sets on the targets
 * that have room for a Bluetooth stack (NimBLE). The same shape as the Wi-Fi
 * driver (DeyeSolarman.h): Sensor::loop() hands a copy of the settings to a
 * worker task and later collects the reading, so the feature lease is never
 * held across a scan, a connection or a reply timeout. The reading is the
 * very one the Wi-Fi driver publishes (deye::PollResult, decoded with the
 * shared register map), so the cloud and the apps cannot tell them apart.
 *
 * The stick serves one Bluetooth client at a time, and while one stays
 * connected the Deye app and cloud stop updating. By default every poll
 * therefore connects, reads and disconnects; "deyeBleKeep" keeps the link up
 * between polls for whoever prefers faster reconnection-free reads.
 */
#ifdef DEYE_BLE_SUPPORT
#include <stddef.h>
#include <stdint.h>
#include <ArduinoJson.h>
#include "DeyeBleProtocol.h"
#include "DeyeSolarman.h"

class Sensor;

namespace deyeble
{
// How long one scan for the logger lasts when its address is not known yet.
constexpr uint32_t kScanMs = 6000;
constexpr uint32_t kConnectTimeoutMs = 10000;
// The ESPHome bridge waits this long after connecting before the first
// request; the stick answers erratically without it.
constexpr uint32_t kSettleMs = 2000;
constexpr uint32_t kReplyTimeoutMs = 3000;

struct PollRequest
{
  char address[kAddressTextSize]; // "" = scan
  char name[kMaxNameLength + 1];  // advertised-name filter, "" = any Deye logger
  solarman::DeyeModel model;
  uint8_t slaveId;
  bool keepConnected;
  // A kept link that sees no poll for this long is dropped: the feature was
  // removed or switched to read-and-disconnect, and nobody else may connect
  // while it lingers.
  uint32_t idleDisconnectMs;
  bool readSerial; // also read the inverter's serial number (until one is known)
};

/**
 * A feature's configuration, as POST /features, POST /config and a restore
 * carry it: "deyeBleAddress", "deyeBleName", "deyeBleKeep", the shared
 * "deyeModel" ("1P"/"3P") and "deyeSlaveId", and the generic "delayRead" (ms).
 */
struct Settings
{
  char address[kAddressTextSize];
  char name[kMaxNameLength + 1];
  uint8_t model; // solarman::DeyeModel
  uint8_t slaveId;
  bool keepConnected;
  unsigned long delayRead;
};

/** Defaults for a new feature: scan, 3P, slave 1, read and disconnect, 30 s. */
void defaultSettings(Settings &settings);
void settingsOf(const Sensor &sensor, Settings &settings);
void applySettings(const Settings &settings, Sensor &sensor);
bool sameSettings(const Settings &a, const Settings &b);
/**
 * Overlays the fields present in `json` on `settings`; absent (or null) fields
 * keep their value. Returns false when a present field is invalid. Unlike the
 * Wi-Fi logger nothing is mandatory: with no address the stick is scanned for.
 */
bool readSettings(JsonVariantConst json, Settings &settings);
/** Writes the driver's own fields (not delayRead, which every sensor has). */
void writeSettings(const Settings &settings, JsonObject out);

/** Queues a poll for `owner` (the feature's uniqueId). Never blocks. */
deye::StartResult startPoll(const char *owner, const PollRequest &request);
/** True while the poll for `owner` is queued or running. */
bool pollInFlight(const char *owner);
/** Hands over the finished poll for `owner`, exactly once. */
bool takeResult(const char *owner, deye::PollResult &result);
/** As deye::holdForUpdate(), for the Bluetooth reader. */
bool holdForUpdate(uint32_t waitMs);
} // namespace deyeble
#endif
