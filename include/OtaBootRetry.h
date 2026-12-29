#pragma once
// ESP8266: an update that found too little heap for TLS is tried again right
// after the next boot, before the heap fills up.
//
// With the panel, MQTT, the cloud link and a PZEM's serial port all alive, a
// configured ESP8266 rarely has the 15 KB free / 11 KB contiguous that the
// HTTPS download needs, even after they are closed: what they leave behind is
// scattered. "Atualizar para a 9.248" then failed with «Memória insuficiente
// para ligação TLS» (pzem-geral, 5 Dec 2026) and could never succeed on that
// device. A restart is the only way to get an unfragmented heap back, so the
// failed attempt leaves a mark in RTC memory and restarts (it restarts after a
// failed update anyway). The next boot sees the mark, clears it -- one retry,
// never a loop -- and holds back everything that would take heap (the panel,
// local MQTT, the cloud sync and its MQTT, sensor drivers) until Wi-Fi is up and
// the update has been tried. If Wi-Fi does not come up in time the device just
// carries on as a normal boot. RTC memory does not survive a power cut, which
// is the right lifetime: unplugging cancels the retry.
//
// The ESP32 family does the same when the connection to the update server never
// opens (HTTPClient's "connection refused", which is also what a TLS handshake
// without memory looks like). A board with a Deye reader failed every time from
// a running state (9.304, 29 Dec 2026) while its own boot reached the same
// server over TLS seconds after each restart. There the boiler and the motor
// keep running while the retry holds the rest back.
#include <stdint.h>

namespace otabootretry
{
  /** Leave the mark for the next boot. */
  void request();
  /** At boot, before anything else reads RTC memory past the restart report:
   *  take (and clear) the mark. */
  void takeAtBoot();
  /** This boot is holding services back for the update retry. */
  bool pending();
  /** Wi-Fi is up: start the retry (requests the update once). */
  void onWifiConnected();
  /** Called every loop pass: gives up after the Wi-Fi deadline. */
  void loop();
  /** The retry ran (successfully or not) or was abandoned. */
  void finish();
  /** This boot already used its retry. */
  bool usedThisBoot();
} // namespace otabootretry
