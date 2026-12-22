// Host test of the device id logic (include/ChipIdentity.h):
//   g++ -std=c++11 -Wall -Wextra -O1 -Iinclude tools/test_chip_identity.cpp -o t && ./t
// tools/test_chip_identity.py builds and runs it as part of the unittest suite.
#include "../include/ChipIdentity.h"
#include <stdio.h>

using namespace chipidentity;

static int failures = 0;
#define CHECK(cond)                                          \
  do                                                         \
  {                                                          \
    if (!(cond))                                             \
    {                                                        \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                            \
    }                                                        \
  } while (0)

// ESP.getEfuseMac() copies the MAC bytes into a little-endian uint64_t.
static uint64_t efuse(const uint8_t *bytes, int count)
{
  uint64_t value = 0;
  for (int i = 0; i < count; i++)
    value |= (uint64_t)bytes[i] << (8 * i);
  return value;
}

int main()
{
  // Classic ESP32 / C3: six bytes, the id is MAC[3..5]. Unchanged.
  {
    const uint8_t mac[6] = {0x24, 0x6F, 0x28, 0x12, 0x34, 0x56};
    const uint32_t legacy = legacyId(efuse(mac, 6));
    CHECK(legacy == 0x123456);
    CHECK(!legacyIdIsAmbiguous(legacy));
    CHECK(idFromMac(mac) == legacy);
    Choice c = choose(legacy, 0, false, idFromMac(mac));
    CHECK(c.id == 0x123456 && !c.store);
    c = choose(legacy, 777, true, idFromMac(mac)); // a stray stored value is ignored
    CHECK(c.id == 0x123456 && !c.store);
  }
  // ESP32-C6 bench Joy-IT (A0:F2:62:4F:4E:74): EUI-64 in the efuse value.
  const uint8_t joyMac[6] = {0xA0, 0xF2, 0x62, 0x4F, 0x4E, 0x74};
  const uint8_t joyEui[8] = {0xA0, 0xF2, 0x62, 0xFF, 0xFE, 0x4F, 0x4E, 0x74};
  // Unit C6L water meter (58:8c:81:4f:f5:e8).
  const uint8_t waterMac[6] = {0x58, 0x8C, 0x81, 0x4F, 0xF5, 0xE8};
  const uint8_t waterEui[8] = {0x58, 0x8C, 0x81, 0xFF, 0xFE, 0x4F, 0xF5, 0xE8};
  {
    const uint32_t joy = legacyId(efuse(joyEui, 8));
    const uint32_t water = legacyId(efuse(waterEui, 8));
    CHECK(joy == 16776783u);
    CHECK(water == 16776783u); // the collision seen in the field
    CHECK(legacyIdIsAmbiguous(joy));
    CHECK(idFromMac(joyMac) == 5197428u);
    CHECK(idFromMac(waterMac) == 0x4FF5E8u);
    CHECK(idFromMac(joyMac) != idFromMac(waterMac));
  }
  // The whole ambiguous range, and nothing outside it.
  CHECK(legacyIdIsAmbiguous(16776704u));
  CHECK(legacyIdIsAmbiguous(16776959u));
  CHECK(!legacyIdIsAmbiguous(16776703u));
  CHECK(!legacyIdIsAmbiguous(16776960u));
  CHECK(!legacyIdIsAmbiguous(0));
  // Migration on a C6.
  {
    const uint32_t legacy = 16776783u;
    const uint32_t macId = 5197428u;
    // Fresh board: no stored id, no configuration -> id from the MAC, stored.
    Choice c = choose(legacy, 0, false, macId);
    CHECK(c.id == macId && c.store);
    // Board already in use (configuration present) -> keeps its id, stored.
    c = choose(legacy, 0, true, macId);
    CHECK(c.id == legacy && c.store);
    // Stored id wins whatever the configuration says, and is not rewritten.
    c = choose(legacy, macId, true, macId);
    CHECK(c.id == macId && !c.store);
    c = choose(legacy, legacy, false, macId); // migrated board after a reset to defaults
    CHECK(c.id == legacy && !c.store);
    // MAC unreadable on a fresh board: no worse than before.
    c = choose(legacy, 0, false, 0);
    CHECK(c.id == legacy && c.store);
  }
  if (failures)
  {
    printf("%d failure(s)\n", failures);
    return 1;
  }
  printf("ok\n");
  return 0;
}
