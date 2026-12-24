// Host test for include/LevelMeter.h (tank percentage from a distance).
#include "LevelMeter.h"
#include <cmath>
#include <cstdio>
#include <cstring>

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

  // Mode names round-trip; anything else is refused and leaves the value.
  Mode mode = Mode::DISTANCE;
  CHECK(parseMode("TANK", mode) && mode == Mode::TANK);
  CHECK(parseMode("DISTANCE", mode) && mode == Mode::DISTANCE);
  mode = Mode::TANK;
  CHECK(!parseMode("tank", mode) && mode == Mode::TANK);
  CHECK(!parseMode("", mode) && mode == Mode::TANK);
  CHECK(!parseMode("LITERS", mode) && mode == Mode::TANK);
  CHECK(!parseMode(nullptr, mode) && mode == Mode::TANK);
  CHECK(std::strcmp(modeName(Mode::TANK), "TANK") == 0);
  CHECK(std::strcmp(modeName(Mode::DISTANCE), "DISTANCE") == 0);

  // Migration: a config without the mode is a tank only if calibrated.
  CHECK(defaultMode(200, 20) == Mode::TANK);
  CHECK(defaultMode(0, 0) == Mode::DISTANCE);
  CHECK(defaultMode(200, 0) == Mode::DISTANCE);
  CHECK(defaultMode(100, 100) == Mode::DISTANCE);

  // The percentage only for a calibrated TANK.
  CHECK(showsPercent(Mode::TANK, 200, 20));
  CHECK(!showsPercent(Mode::TANK, 200, 0));
  CHECK(!showsPercent(Mode::DISTANCE, 200, 20));
  CHECK(!showsPercent(Mode::DISTANCE, 0, 0));

  // LEVEL_CONFIG:<uniqueId>:<TANK|DISTANCE>:<emptyCm>:<fullCm>
  ConfigCommand c;
  CHECK(parseConfigCommand("tank1:TANK:200:20", c));
  CHECK(c.idLength == 5 && std::strncmp(c.id, "tank1", 5) == 0);
  CHECK(c.mode == Mode::TANK && near(c.emptyCm, 200) && near(c.fullCm, 20));
  CHECK(parseConfigCommand("a:b:DISTANCE:150.5:0", c)); // ids may hold colons
  CHECK(c.idLength == 3 && std::strncmp(c.id, "a:b", 3) == 0);
  CHECK(c.mode == Mode::DISTANCE && near(c.emptyCm, 150.5f) && c.fullCm == 0.0f);
  CHECK(parseConfigCommand("x:TANK:150.25:20.0", c) && near(c.emptyCm, 150.3f));
  CHECK(parseConfigCommand("x:TANK:6000:20", c) && c.emptyCm == 0.0f); // out of range = unset
  CHECK(parseConfigCommand("x:TANK:0:0", c) && c.emptyCm == 0.0f && c.fullCm == 0.0f);
  ConfigCommand untouched;
  CHECK(!parseConfigCommand("x:LITERS:200:20", untouched));
  CHECK(!parseConfigCommand("x:tank:200:20", untouched));
  CHECK(!parseConfigCommand(":TANK:200:20", untouched));
  CHECK(!parseConfigCommand("x:TANK:200", untouched));
  CHECK(!parseConfigCommand("x:TANK:-5:20", untouched));
  CHECK(!parseConfigCommand("x:TANK:200:", untouched));
  CHECK(!parseConfigCommand("x:TANK:2e2:20", untouched));
  CHECK(!parseConfigCommand("x:TANK:200.:20", untouched));
  CHECK(!parseConfigCommand("x:TANK:200,5:20", untouched));
  CHECK(!parseConfigCommand("x:TANK:20.1234:20", untouched));
  CHECK(!parseConfigCommand(nullptr, untouched));
  CHECK(untouched.id == nullptr);

  if (failures)
    return 1;
  std::printf("level meter: ok\n");
  return 0;
}
