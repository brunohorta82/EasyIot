#pragma once
// Pure logic of the ESP32 device id (config.chipId), kept free of Arduino so
// tools/test_chip_identity.cpp can check it on the host.
//
// The id has always been the low 24 bits of the base MAC, read from
// ESP.getEfuseMac(). On chips with an 802.15.4 radio (ESP32-C6, H2, C5) the
// Arduino 3.x core fills that value with the 8-byte EUI-64
// (MAC[0..2] FF FE MAC[3..5]), so the same bits give 0xFFFE00 | MAC[3]: only
// 256 possible ids, and two real boards already shared one. Boards in the
// field keep the id they have (it names them in the cloud, in MQTT topics, in
// Home Assistant and in the Bluetooth name); only boards that never had one
// get the id from the real 6-byte MAC.
#include <stdint.h>

namespace chipidentity
{
  // The computation every firmware up to 9.297 used.
  inline uint32_t legacyId(uint64_t efuseMac)
  {
    uint32_t id = 0;
    for (int i = 0; i < 17; i = i + 8)
    {
      id |= ((efuseMac >> (40 - i)) & 0xff) << i;
    }
    return id;
  }

  // The legacy id came out of the EUI-64 filler bytes (0xFFFExx).
  inline bool legacyIdIsAmbiguous(uint32_t legacy)
  {
    return (legacy >> 8) == 0xFFFE;
  }

  // Low 24 bits of a 6-byte MAC, the value a classic ESP32 has always used.
  inline uint32_t idFromMac(const uint8_t mac[6])
  {
    return ((uint32_t)mac[3] << 16) | ((uint32_t)mac[4] << 8) | (uint32_t)mac[5];
  }

  struct Choice
  {
    uint32_t id;
    bool store; // write id to the persistent slot
  };

  // legacy:     legacyId() of this chip
  // storedId:   id kept in the persistent slot, 0 when there is none
  // hasConfig:  the board has a stored configuration (it has been used)
  // macId:      idFromMac() of the base MAC
  inline Choice choose(uint32_t legacy, uint32_t storedId, bool hasConfig, uint32_t macId)
  {
    if (!legacyIdIsAmbiguous(legacy))
      return Choice{legacy, false}; // classic ESP32, C3, S3...: nothing changes
    if (storedId != 0)
      return Choice{storedId, false};
    if (hasConfig)
      return Choice{legacy, true}; // a board already in use keeps its identity
    if (macId == 0)
      return Choice{legacy, true}; // MAC unreadable: never worse than before
    return Choice{macId, true};
  }

#ifdef ESP32
  // The id of this board (decimal text goes to config.chipId). Reads and, the
  // first time, writes the NVS slot below; it only touches NVS on chips whose
  // legacy id is ambiguous.
  uint32_t resolve(bool hasConfig);
  // nvs_flash_erase() + nvs_flash_init() that puts the stored id back, so a
  // reset to defaults or a failed Wi-Fi provisioning keeps the board's id.
  void eraseNvsKeepingId();
#endif
}
