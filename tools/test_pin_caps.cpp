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
  Caps c = describe(Target::Classic, 12);
  CHECK(c.adc2 == 5 && c.touch == 5 && (c.flags & kFlagStrap) && (c.flags & kFlagJtag) && c.pwm);
  c = describe(Target::Classic, 36);
  CHECK(c.adc1 == 0 && !c.pwm && c.flags == 0);
  c = describe(Target::Classic, 25);
  CHECK(c.dac == 1 && c.adc2 == 8);
  c = describe(Target::Classic, 7);
  CHECK(c.flags & kFlagFlash);
  c = describe(Target::Classic, 1);
  CHECK(c.flags & kFlagUart);
  c = describe(Target::C3, 9);
  CHECK((c.flags & kFlagStrap) && c.adc1 < 0);
  c = describe(Target::C3, 18);
  CHECK(c.flags & kFlagUsb);
  c = describe(Target::C3, 20, true);
  CHECK(std::strcmp(c.pad, "D7") == 0 && (c.flags & kFlagUart));
  c = describe(Target::C3, 20, false);
  CHECK(c.pad[0] == 0);
  c = describe(Target::S3, 1);
  CHECK(c.adc1 == 0 && c.touch == 1 && c.flags == 0 && c.pwm);
  c = describe(Target::S3, 30);
  CHECK(c.flags & kFlagFlash);
  c = describe(Target::S3, 19);
  CHECK((c.flags & kFlagUsb) && c.adc2 == 8);
  c = describe(Target::S3, 39);
  CHECK(c.flags & kFlagJtag);
  c = describe(Target::C6, 26);
  CHECK(c.flags & kFlagFlash);
  c = describe(Target::C6, 3);
  CHECK(c.adc1 == 3 && c.touch < 0 && c.dac < 0);
  c = describe(Target::Esp8266, 16);
  CHECK(!c.pwm && std::strcmp(c.pad, "D0") == 0);
  for (unsigned g = 2; g <= 7; g++)
    CHECK(describe(Target::C3, g, true).pad[1] == static_cast<char>('0' + g - 2));
  CHECK(std::strcmp(describe(Target::C3, 21, true).pad, "D6") == 0);
  CHECK(std::strcmp(describe(Target::C3, 9, true).pad, "D9") == 0);
  CHECK(std::strcmp(describe(Target::C3, 10, true).pad, "D10") == 0);
  CHECK(std::strcmp(describe(Target::Esp8266, 3).pad, "RX") == 0);
  CHECK(std::strcmp(describe(Target::Esp8266, 1).pad, "TX") == 0);
  c = describe(Target::Esp8266, 15);
  CHECK((c.flags & kFlagStrap) && std::strcmp(c.pad, "D8") == 0);
  return failures == 0 ? 0 : 1;
}
