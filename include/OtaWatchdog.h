#pragma once
/**
 * A deadline on the over-the-air update of the ESP32 family.
 *
 * The update runs in loop(), and nothing watched loop(): the task watchdog the
 * framework starts only covers the idle task of the first core. A board that
 * stalled after writing the new image (9.249 -> 9.255 -> 9.256 on a thermostat
 * with a Deye Solarman reader, December 2026) sat there with the web server
 * stopped until someone cut its power. While an update runs, loop() is
 * subscribed to the task watchdog with a long timeout and a panic on expiry:
 * a stall anywhere -- the download, the flash write, the restart itself --
 * ends in a reset, which boots the new image when it was written and the old
 * one otherwise.
 *
 * Nothing disarms it: every outcome of an update ends in a restart.
 */
#include <stdint.h>

namespace otawatchdog
{
// Download and write: generous, a slow link takes about a minute for 2 MB.
// What it bounds is the time between two progress callbacks, plus the
// connection and the TLS handshake before the first one.
constexpr uint32_t kUpdateTimeoutSeconds = 90;
// The restart after the update, success or failure: it takes well under a
// second when nothing is wrong.
constexpr uint32_t kRestartTimeoutSeconds = 10;
// The TLS handshake with the update server. The client's default is two
// minutes, longer than the watchdog above.
constexpr uint32_t kTlsHandshakeTimeoutSeconds = 30;

static_assert(kTlsHandshakeTimeoutSeconds < kUpdateTimeoutSeconds,
              "a slow handshake must fail as an error, not as a watchdog reset");
static_assert(kRestartTimeoutSeconds < kUpdateTimeoutSeconds,
              "the restart deadline is the shorter one");

/**
 * Subscribes the calling task to the task watchdog, which resets the board
 * when `timeoutSeconds` pass without feed(). Calling it again only changes the
 * timeout. Returns false when the watchdog could not be configured.
 */
bool arm(uint32_t timeoutSeconds);
/** Restarts the count for the calling task. */
void feed();
} // namespace otawatchdog
