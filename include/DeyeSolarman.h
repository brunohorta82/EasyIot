#pragma once
/**
 * Background poller for a Deye inverter behind a Solarman Wi-Fi logger.
 *
 * ESP32 family only. A poll is a TCP connection to the logger plus one request
 * per register block, and a slow or absent logger can hold it for seconds. The
 * sensor loop runs inside the feature lease that also guards the actuators and
 * the web handlers, so the socket work happens on a worker task of its own:
 * Sensor::loop() only hands over a copy of the settings and later collects the
 * decoded reading. A feature removed mid-poll leaves nothing dangling, because
 * the worker never touches the Sensor object.
 *
 * Left out of an image that says -D NO_DEYE_SOLARMAN (include/Features.h).
 */
#include "Features.h"
#ifdef WITH_DEYE_SOLARMAN
#include <stddef.h>
#include <stdint.h>
#include <ArduinoJson.h>
#include "SolarmanV5.h"

class Sensor;

namespace deye
{
// Connect and per-request read timeouts.
constexpr uint32_t kConnectTimeoutMs = 3000;
constexpr uint32_t kReadTimeoutMs = 3000;

struct PollRequest
{
  char host[solarman::kMaxHostLength + 1];
  uint32_t loggerSerial;
  solarman::DeyeModel model;
  uint8_t slaveId;
  bool readSerial; // also read the inverter's serial number (until one is known)
};

struct PollResult
{
  bool ok;
  char status[40]; // "OK" or a short reason, shown in the panel
  solarman::DeyeReading reading;
  // Run state and alarm/fault words, read after the figures as a best effort:
  // false when that second read failed, which never fails the poll.
  bool hasInverterState;
  solarman::DeyeStatus inverterState;
  // The inverter's serial number when the request asked for it and the read
  // succeeded (best effort, like the status); empty otherwise.
  char inverterSerial[solarman::kDeyeSerialSize];
  // How long the poll took, connection included.
  uint32_t durationMs;
#ifdef DEYE_BLE_SUPPORT
  // The Bluetooth address of the logger that answered (DEYE_BLE only), so a
  // logger found by scanning can be told apart and pinned in the panel.
  char logger[18];
#endif
};

enum class StartResult : uint8_t
{
  STARTED,
  BUSY,   // another feature's poll is queued or running; try again shortly
  FAILED, // the worker task could not be created
};

/**
 * A feature's configuration, as POST /features, POST /config and a restore
 * carry it: "deyeHost", "deyeSerial", "deyeModel" ("1P"/"3P"), "deyeSlaveId"
 * and the generic "delayRead" (ms).
 */
struct Settings
{
  char host[solarman::kMaxHostLength + 1];
  uint32_t loggerSerial;
  uint8_t model; // solarman::DeyeModel
  uint8_t slaveId;
  unsigned long delayRead;
};

/** Defaults for a new feature: no host or serial yet, 3P, slave 1, 30 s. */
void defaultSettings(Settings &settings);
void settingsOf(const Sensor &sensor, Settings &settings);
void applySettings(const Settings &settings, Sensor &sensor);
/**
 * Overlays the fields present in `json` on `settings`; absent (or null) fields
 * keep their value. Returns false when a present field is invalid or the
 * result still lacks a host or a serial.
 */
bool readSettings(JsonVariantConst json, Settings &settings);
/** Writes the Deye-specific fields (not delayRead, which every sensor has). */
void writeSettings(const Settings &settings, JsonObject out);

/** Queues a poll for `owner` (the feature's uniqueId). Never blocks. */
StartResult startPoll(const char *owner, const PollRequest &request);
/** True while the poll for `owner` is queued or running. */
bool pollInFlight(const char *owner);
/** Hands over the finished poll for `owner`, exactly once. */
bool takeResult(const char *owner, PollResult &result);
/**
 * Before an over-the-air update: refuse every new poll from now on (the board
 * restarts after an update whatever its result) and wait up to `waitMs` for
 * one already queued or running to finish, so no logger socket is open while
 * the image downloads or while the board restarts. Returns true when none is
 * left in flight.
 */
bool holdForUpdate(uint32_t waitMs);
} // namespace deye
#endif
