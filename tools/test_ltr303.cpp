// Host test of the LTR-303 lux formula and automatic gain (include/Ltr303Lux.h):
//   g++ -std=c++11 -Wall -Wextra -O1 -Iinclude tools/test_ltr303.cpp -o t && ./t
// tools/test_ltr303.py builds and runs it as part of the unittest suite.
//
// The expected values are worked out here from the datasheet's Appendix A
// formula, in double precision, not by the code under test.
#include "../include/Ltr303Lux.h"
#include <math.h>
#include <stdio.h>

using namespace ltr303;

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

/** The datasheet formula, written out again: gain and time as plain factors. */
static double datasheetLux(double ch0, double ch1, double gain, double int100ms)
{
  const double ratio = ch1 / (ch0 + ch1);
  double raw;
  if (ratio < 0.45)
    raw = 1.7743 * ch0 + 1.1059 * ch1;
  else if (ratio < 0.64)
    raw = 4.2785 * ch0 - 1.9548 * ch1;
  else if (ratio < 0.85)
    raw = 0.5926 * ch0 + 0.1185 * ch1;
  else
    raw = 0.0;
  return raw / gain / int100ms;
}

static void expectLux(uint16_t ch0, uint16_t ch1, uint8_t gain, uint8_t time, double gainF, double intF)
{
  float lux = -1.0f;
  const bool ok = computeLux(ch0, ch1, gain, time, lux);
  const double want = datasheetLux(ch0, ch1, gainF, intF);
  const double tolerance = fabs(want) * 1e-5 + 1e-4;
  if (!ok || fabs(lux - want) > tolerance)
  {
    printf("FAIL lux ch0=%u ch1=%u gain=%u time=%u: got %f (ok=%d), want %f\n", ch0, ch1, gain, time,
           (double)lux, ok, want);
    failures++;
  }
}

static bool near(float got, double want)
{
  return fabs(got - want) <= fabs(want) * 1e-5 + 1e-4;
}

static void testFormulaBands()
{
  // Ratio < 0.45 (daylight, fluorescent, white LED: CH1 is 15-35 % of the total).
  expectLux(10000, 2000, GAIN_48X, INT_100MS, 48, 1); // ~415.7 lx
  float lux;
  CHECK(computeLux(10000, 2000, GAIN_48X, INT_100MS, lux) && near(lux, (17743.0 + 2211.8) / 48.0));
  expectLux(1000, 600, GAIN_1X, INT_100MS, 1, 1);
  // 0.45 <= ratio < 0.64: the CH1 term is subtracted.
  expectLux(1000, 1000, GAIN_4X, INT_100MS, 4, 1);
  CHECK(computeLux(1000, 1000, GAIN_4X, INT_100MS, lux) && near(lux, (4278.5 - 1954.8) / 4.0));
  // 0.64 <= ratio < 0.85 (incandescent, IR-rich light).
  expectLux(1000, 2000, GAIN_8X, INT_200MS, 8, 2);
  CHECK(computeLux(1000, 2000, GAIN_8X, INT_200MS, lux) && near(lux, (592.6 + 237.0) / 8.0 / 2.0));
  // ratio >= 0.85: the datasheet gives 0.
  CHECK(computeLux(100, 900, GAIN_96X, INT_100MS, lux) && lux == 0.0f);
  // Band edges: exactly 0.45 is the second band, exactly 0.64 the third.
  expectLux(1100, 900, GAIN_2X, INT_100MS, 2, 1);
  expectLux(3600, 6400, GAIN_2X, INT_100MS, 2, 1);
  CHECK(computeLux(3600, 6400, GAIN_2X, INT_100MS, lux) && near(lux, (0.5926 * 3600 + 0.1185 * 6400) / 2.0));
  // Darkness is 0 lx, not a division by zero.
  CHECK(computeLux(0, 0, GAIN_96X, INT_100MS, lux) && lux == 0.0f);
}

static void testEveryGainAndTime()
{
  const uint8_t gains[] = {GAIN_1X, GAIN_2X, GAIN_4X, GAIN_8X, GAIN_48X, GAIN_96X};
  const double gainF[] = {1, 2, 4, 8, 48, 96};
  const double intF[] = {1.0, 0.5, 2.0, 4.0, 1.5, 2.5, 3.0, 3.5}; // 100, 50, 200, 400, 150, 250, 300, 350 ms
  const uint16_t samples[][2] = {{12000, 2400}, {5000, 2700}, {800, 1100}, {40000, 9000}, {3, 1}};
  for (unsigned g = 0; g < sizeof(gains); g++)
    for (uint8_t t = 0; t < 8; t++)
      for (unsigned s = 0; s < sizeof(samples) / sizeof(samples[0]); s++)
        expectLux(samples[s][0], samples[s][1], gains[g], t, gainF[g], intF[t]);
}

static void testSaturationAndReservedGain()
{
  float lux = 123.0f;
  CHECK(!computeLux(SATURATED, 20000, GAIN_1X, INT_100MS, lux) && lux == 0.0f);
  lux = 123.0f;
  CHECK(!computeLux(30000, SATURATED, GAIN_48X, INT_100MS, lux) && lux == 0.0f);
  // One count short of saturation is still a reading.
  CHECK(computeLux(65534, 13000, GAIN_1X, INT_100MS, lux) && lux > 100000.0f);
  // Gain codes 4 and 5 are reserved.
  CHECK(!computeLux(1000, 200, 4, INT_100MS, lux));
  CHECK(!computeLux(1000, 200, 5, INT_100MS, lux));
}

// The old library on the termostato-ambiente boards: the sensor ran at 1X and
// 50 ms (setPowerUp wiped the 48X), lux was divided by 48 and by 1 (100 ms).
static void testTheOldReadingWas96TimesTooLow()
{
  const uint16_t ch0 = 120, ch1 = 25; // a room at midday, as the sensor counted it
  const double old = (1.7743 * ch0 + 1.1059 * ch1) / 48.0 / 1.0;
  float lux;
  CHECK(computeLux(ch0, ch1, GAIN_1X, INT_50MS, lux));
  CHECK(near(lux, old * 96.0));
  CHECK(lux > 400.0f && lux < 500.0f);
}

static void testRegisterBytes()
{
  // ALS_CONTR: gain in bits 4:2, active mode bit 0, SW reset bit 1 left clear.
  CHECK(controlByte(GAIN_1X) == 0x01);
  CHECK(controlByte(GAIN_8X) == 0x0D);
  CHECK(controlByte(GAIN_48X) == 0x19);
  CHECK(controlByte(GAIN_96X) == 0x1D);
  // ALS_MEAS_RATE: 100 ms / 500 ms is the power-on default 0x03.
  CHECK(measRateByte(INTEGRATION, REPEAT_RATE) == 0x03);
  CHECK(measRateByte(INT_50MS, RATE_500MS) == 0x0B); // what the old code set
  // ALS_STATUS: valid bit 7 (0 = valid), data gain bits 6:4.
  CHECK(statusValid(0x64) && statusGain(0x64) == GAIN_48X);
  CHECK(!statusValid(0x80));
  CHECK(statusGain(0x74) == GAIN_96X);
  CHECK(integrationFactor(INTEGRATION) == 1.0f);
}

static void testAutomaticGain()
{
  // Too much light: one step down at a time, down to 1X and no further.
  CHECK(nextGain(SATURATED, 20000, GAIN_96X) == GAIN_48X);
  CHECK(nextGain(SATURATED, 20000, GAIN_48X) == GAIN_8X);
  CHECK(nextGain(30000, 5000, GAIN_8X) == GAIN_4X);
  CHECK(nextGain(40000, 5000, GAIN_4X) == GAIN_2X);
  CHECK(nextGain(40000, 5000, GAIN_2X) == GAIN_1X);
  CHECK(nextGain(SATURATED, SATURATED, GAIN_1X) == GAIN_1X);
  CHECK(nextGain(20000, 31000, GAIN_4X) == GAIN_2X); // CH1 full counts too
  // Too little: one step up at a time, up to 96X and no further.
  CHECK(nextGain(999, 100, GAIN_1X) == GAIN_2X);
  CHECK(nextGain(500, 100, GAIN_4X) == GAIN_8X);
  CHECK(nextGain(500, 100, GAIN_8X) == GAIN_48X);
  CHECK(nextGain(500, 100, GAIN_48X) == GAIN_96X);
  CHECK(nextGain(0, 0, GAIN_96X) == GAIN_96X);
  // In range: stays.
  CHECK(nextGain(1000, 200, GAIN_48X) == GAIN_48X);
  CHECK(nextGain(29999, 6000, GAIN_2X) == GAIN_2X);
  // A reserved code starts again from the start gain.
  CHECK(nextGain(5000, 1000, 4) == START_GAIN);
  CHECK(gainFactor(START_GAIN) > 0.0f);

  // No hunting: under steady light the gain settles and stays, from any start,
  // for light from total darkness to the 1X limit. Counts scale with the gain.
  const uint8_t gains[] = {GAIN_1X, GAIN_2X, GAIN_4X, GAIN_8X, GAIN_48X, GAIN_96X};
  for (double countsAt1x = 0.0; countsAt1x < 65535.0; countsAt1x = countsAt1x * 1.1 + 0.5)
  {
    for (unsigned start = 0; start < sizeof(gains); start++)
    {
      uint8_t gain = gains[start];
      uint8_t previous = 0xFF;
      int changes = 0;
      for (int sample = 0; sample < 20; sample++)
      {
        const double c0 = countsAt1x * gainFactor(gain);
        const uint16_t ch0 = c0 >= 65535.0 ? SATURATED : static_cast<uint16_t>(c0);
        const uint16_t ch1 = static_cast<uint16_t>(ch0 / 5);
        const uint8_t next = nextGain(ch0, ch1, gain);
        if (next != gain)
          changes++;
        previous = gain;
        gain = next;
      }
      // Settled: the last sample kept the gain, and at most 5 steps were taken.
      if (gain != previous || changes > 5)
      {
        printf("FAIL hunting at %.1f counts (1X), start gain %u: %d changes\n", countsAt1x, gains[start], changes);
        failures++;
      }
      // And the settled gain reads without saturating.
      const double c0 = countsAt1x * gainFactor(gain);
      CHECK(c0 < 65535.0);
    }
  }
}

int main()
{
  testFormulaBands();
  testEveryGainAndTime();
  testSaturationAndReservedGain();
  testTheOldReadingWas96TimesTooLow();
  testRegisterBytes();
  testAutomaticGain();
  if (failures)
  {
    printf("%d failure(s)\n", failures);
    return 1;
  }
  printf("ltr303: all checks passed\n");
  return 0;
}
