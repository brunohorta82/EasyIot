// Host test of the presence -> outputs decision (include/MotionOutputs.h):
//   g++ -std=c++11 -Wall -Wextra -O1 -Iinclude tools/test_motion_outputs.cpp -o t && ./t
// tools/test_motion_outputs.py builds and runs it as part of the unittest suite.
#include "../include/MotionOutputs.h"
#include <stdint.h>
#include <stdio.h>

using namespace motion;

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

int main()
{
  // Switches on once when presence starts, not on every pass it lasts.
  {
    Hold h;
    CHECK(step(h, false, 0, 60) == Step::NONE);
    CHECK(step(h, true, 1000, 60) == Step::SWITCH_ON);
    CHECK(step(h, true, 1010, 60) == Step::NONE);
    CHECK(step(h, true, 90000, 60) == Step::NONE);
  }
  // Switches off only after the delay has run with nobody there.
  {
    Hold h;
    CHECK(step(h, true, 1000, 60) == Step::SWITCH_ON);
    CHECK(step(h, false, 5000, 60) == Step::NONE); // delay starts here
    CHECK(step(h, false, 64999, 60) == Step::NONE);
    CHECK(step(h, false, 65000, 60) == Step::SWITCH_OFF);
    CHECK(step(h, false, 65010, 60) == Step::NONE); // and only once
    CHECK(step(h, true, 70000, 60) == Step::SWITCH_ON);
  }
  // Somebody coming back during the delay cancels it, without switching again.
  {
    Hold h;
    CHECK(step(h, true, 0, 60) == Step::SWITCH_ON);
    CHECK(step(h, false, 10000, 60) == Step::NONE);
    CHECK(step(h, true, 40000, 60) == Step::NONE);
    CHECK(step(h, false, 50000, 60) == Step::NONE); // a fresh delay from here
    CHECK(step(h, false, 109999, 60) == Step::NONE);
    CHECK(step(h, false, 110000, 60) == Step::SWITCH_OFF);
  }
  // A delay of zero never switches off, and every new detection switches on.
  {
    Hold h;
    h.owned = 0x3;
    CHECK(step(h, true, 0, 0) == Step::SWITCH_ON);
    CHECK(step(h, false, 1000, 0) == Step::NONE);
    CHECK(h.owned == 0); // nothing left to undo
    CHECK(step(h, false, 999999, 0) == Step::NONE);
    CHECK(step(h, true, 1000000, 0) == Step::SWITCH_ON);
  }
  // millis() wrapping during the delay does not cut it short or stretch it.
  {
    Hold h;
    const uint32_t nearWrap = 0xFFFFFFFFu - 10000u;
    CHECK(step(h, true, nearWrap, 30) == Step::SWITCH_ON);
    CHECK(step(h, false, static_cast<uint32_t>(nearWrap + 5000u), 30) == Step::NONE);
    CHECK(step(h, false, static_cast<uint32_t>(nearWrap + 20000u), 30) == Step::NONE); // wrapped, 15 s in
    CHECK(step(h, false, static_cast<uint32_t>(nearWrap + 35000u), 30) == Step::SWITCH_OFF);
  }
  // A delay beyond a day is read as a day rather than overflowing.
  {
    Hold h;
    CHECK(step(h, true, 0, 5000000ul) == Step::SWITCH_ON);
    CHECK(step(h, false, 1000, 5000000ul) == Step::NONE);
    CHECK(step(h, false, 1000u + 86399u * 1000u, 5000000ul) == Step::NONE);
    CHECK(step(h, false, 1000u + 86400u * 1000u, 5000000ul) == Step::SWITCH_OFF);
  }
  if (failures == 0)
    printf("OK\n");
  return failures == 0 ? 0 : 1;
}
