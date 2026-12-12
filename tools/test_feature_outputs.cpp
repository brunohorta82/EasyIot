// Host test of the relay outputs of a panel-made actuator (include/FeatureOutputs.h):
//   g++ -std=c++11 -Wall -Wextra -O1 -Iinclude tools/test_feature_outputs.cpp -o t && ./t
// tools/test_feature_outputs.py builds and runs it as part of the unittest suite.
#include "../include/FeatureOutputs.h"
#include <stdio.h>

using namespace featureoutputs;

// DefaultPins::noGPIO: 99 on the classic ESP32 and the C3, 999 on the ESP8266
// and the C6. Both are run.
static unsigned int kNone = 99u;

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

// A board whose outputs are GPIO 4, 5, 12, 13, 14; GPIO 12 is already used by
// another feature.
static bool validOutput(unsigned int pin)
{
  return pin == 4 || pin == 5 || pin == 12 || pin == 13 || pin == 14;
}
static bool inUse(unsigned int pin) { return pin == 12; }

static int light(unsigned int out1, unsigned int out2, unsigned int in1)
{
  return checkNew(kNone, out1, out2, false, in1, kNone, validOutput, inUse);
}
static int cover(unsigned int down, unsigned int up, unsigned int in1, unsigned int in2)
{
  return checkNew(kNone, down, up, true, in1, in2, validOutput, inUse);
}

static void checkAll()
{
  // No output at all is a virtual actuator, accepted as it always was.
  CHECK(light(kNone, kNone, 0) == 0);
  CHECK(cover(kNone, kNone, 0, 2) == 0);

  // A light with one relay output.
  CHECK(light(4, kNone, 0) == 0);
  // An output this board cannot drive (GPIO0 is an input here, 99 is "none").
  CHECK(light(0, kNone, 2) == 2);
  CHECK(light(kNone, 4, 0) == 2);
  // A second output for a light is the wrong count.
  CHECK(light(4, 5, 0) == 4);
  // On its own input, or on a pin another feature drives.
  CHECK(light(4, kNone, 4) == 5);
  CHECK(light(12, kNone, 0) == 5);

  // A cover takes both (down, up) or neither.
  CHECK(cover(4, 5, 0, 2) == 0);
  CHECK(cover(4, kNone, 0, 2) == 4);
  CHECK(cover(4, 0, 0, 2) == 4);
  // The two outputs must differ, and differ from both inputs.
  CHECK(cover(4, 4, 0, 2) == 5);
  CHECK(cover(4, 5, 5, 2) == 5);
  CHECK(cover(4, 5, 0, 4) == 5);
  CHECK(cover(4, 12, 0, 2) == 5);
  // A one-button cover passes no second input.
  CHECK(cover(4, 5, 0, kNone) == 0);

  CHECK(relayCount(false) == 1u);
  CHECK(relayCount(true) == 2u);

  // Saves: the same count, none (turns virtual), or from none the relays needed.
  CHECK(countChangeAllowed(1, 1, false));
  CHECK(countChangeAllowed(2, 2, true));
  CHECK(countChangeAllowed(1, 0, false));
  CHECK(countChangeAllowed(2, 0, true));
  CHECK(countChangeAllowed(0, 1, false));
  CHECK(countChangeAllowed(0, 2, true));
  CHECK(countChangeAllowed(0, 0, false));
  CHECK(!countChangeAllowed(0, 2, false));
  CHECK(!countChangeAllowed(0, 1, true));
  CHECK(!countChangeAllowed(2, 1, true));
  CHECK(!countChangeAllowed(2, 1, false)); // a template gate: both or none
  CHECK(!countChangeAllowed(1, 2, false));
}

int main()
{
  checkAll();
  kNone = 999u;
  checkAll();
  if (failures)
    return 1;
  printf("feature outputs: all checks passed\n");
  return 0;
}
