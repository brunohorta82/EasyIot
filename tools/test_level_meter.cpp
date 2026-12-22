// Host test for include/LevelMeter.h (tank percentage from a distance).
#include "LevelMeter.h"
#include <cmath>
#include <cstdio>

static int failures = 0;
#define CHECK(cond)                                              \
  do                                                             \
  {                                                              \
    if (!(cond))                                                 \
    {                                                            \
      std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                \
    }                                                            \
  } while (0)

static bool near(float a, float b) { return std::fabs(a - b) < 0.051f; }

int main()
{
  using namespace levelmeter;
  // Not set, half set, too close, out of range.
  CHECK(!calibrated(0, 0));
  CHECK(!calibrated(200, 0));
  CHECK(!calibrated(0, 20));
  CHECK(!calibrated(100, 100));
  CHECK(!calibrated(100, 99.5f));
  CHECK(!calibrated(-5, 20));
  CHECK(!calibrated(6000, 20));
  CHECK(!calibrated(NAN, 20));
  CHECK(calibrated(200, 20));
  CHECK(calibrated(20, 200)); // mounted below, pointing up

  // Sensor above the tank: 200 cm to the bottom when empty, 20 cm when full.
  CHECK(near(percent(200, 200, 20), 0.0f));
  CHECK(near(percent(20, 200, 20), 100.0f));
  CHECK(near(percent(110, 200, 20), 50.0f));
  CHECK(near(percent(155, 200, 20), 25.0f));
  CHECK(near(percent(100, 200, 20), 55.6f)); // 55.555... -> 55.6
  // Clamped on both ends.
  CHECK(near(percent(250, 200, 20), 0.0f));
  CHECK(near(percent(5, 200, 20), 100.0f));
  // The other way round gives the same answers.
  CHECK(near(percent(110, 20, 200), 50.0f));
  CHECK(near(percent(250, 20, 200), 100.0f));
  CHECK(near(percent(NAN, 200, 20), 0.0f));

  CHECK(sanitize(-1) == 0.0f);
  CHECK(sanitize(0) == 0.0f);
  CHECK(sanitize(6000) == 0.0f);
  CHECK(sanitize(150.5f) == 150.5f);

  if (failures)
    return 1;
  std::printf("level meter: ok\n");
  return 0;
}
