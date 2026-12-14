#pragma once
#include <stdint.h>

/**
 * When the ESP8266's mDNS responder may run, and how often it may be rebuilt.
 *
 * No Arduino in here, so tools/test_mdns_guard.cpp runs it on the host. The
 * responder itself is driven from src/CoreWiFi.cpp.
 *
 * Why: a 9.264 board (ESP8266-HAN) died of the soft watchdog inside
 * MDNS.update(), reached from loopWiFi(), right after its Wi-Fi link dropped.
 * The responder went on probing and announcing with no link (it was only ever
 * started on a connection, never stopped on a disconnection), and every
 * multicast send busy-waits up to 50 ms per interface without yielding. A link
 * that flaps also rebuilt the responder (close, begin, three probes, eight
 * announcements) on every reconnection.
 */
namespace mdnsguard
{
  /** The shortest time between two rebuilds of the responder. */
  constexpr uint32_t MIN_REFRESH_MS = 10000;

  /** True while the station has an address: Wi-Fi up and an IP that is not 0.0.0.0. */
  inline bool linkUp(bool wifiConnected, bool ipSet)
  {
    return wifiConnected && ipSet;
  }

  /** MDNS.update() runs only for a responder that was started, on a live link. */
  inline bool shouldUpdate(bool running, bool linkIsUp)
  {
    return running && linkIsUp;
  }

  /** A started responder on a dead link is stopped (goodbye, UDP context freed). */
  inline bool shouldStop(bool running, bool linkIsUp)
  {
    return running && !linkIsUp;
  }

  /** May the responder be rebuilt now? The first rebuild after boot always may.
   *  Unsigned subtraction, so a millis() wrap does not matter. */
  inline bool refreshDue(bool refreshedBefore, uint32_t now, uint32_t lastRefresh)
  {
    return !refreshedBefore || (uint32_t)(now - lastRefresh) >= MIN_REFRESH_MS;
  }
} // namespace mdnsguard
