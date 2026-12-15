// Host test for include/PinCaps.h, built by tools/test_api_pins.py.
#include "PinCaps.h"
#include <cstdio>
#include <cstring>

static int failures = 0;
#define CHECK(cond)                                                       \
  do                                                                      \
  {                                                                       \
    if (!(cond))                                                          \
    {                                                                     \
      std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
      failures++;                                                         \
    }                                                                     \
  } while (0)

using namespace pincaps;

int main()
{
  Caps c = describe(Target::ESP32, 12);
  CHECK(c.adc2 == 5 && c.touch == 5 && (c.flags & STRAP) && (c.flags & JTAG) && c.pwm);
  c = describe(Target::ESP32, 36);
  CHECK(c.adc1 == 0 && !c.pwm && c.flags == 0);
  c = describe(Target::ESP32, 25);
  CHECK(c.dac == 1 && c.adc2 == 8);
  c = describe(Target::ESP32, 7);
  CHECK(c.flags & FLASH);
  c = describe(Target::ESP32, 1);
  CHECK(c.flags & UART);
  c = describe(Target::ESP32C3, 9);
  CHECK((c.flags & STRAP) && c.adc1 < 0);
  c = describe(Target::ESP32C3, 18);
  CHECK(c.flags & USB);
  c = describe(Target::ESP32C3, 20, true);
  CHECK(c.pad && std::strcmp(c.pad, "D7") == 0 && (c.flags & UART));
  c = describe(Target::ESP32C3, 20, false);
  CHECK(c.pad == nullptr);
  c = describe(Target::ESP32C6, 26);
  CHECK(c.flags & FLASH);
  c = describe(Target::ESP32C6, 3);
  CHECK(c.adc1 == 3 && c.touch < 0 && c.dac < 0);
  c = describe(Target::ESP8266, 16);
  CHECK(!c.pwm && std::strcmp(c.pad, "D0") == 0);
  c = describe(Target::ESP8266, 15);
  CHECK((c.flags & STRAP) && std::strcmp(c.pad, "D8") == 0);
  return failures == 0 ? 0 : 1;
}
