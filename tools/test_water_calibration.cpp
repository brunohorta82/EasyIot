// Host test for include/WaterCalibration.h (guided calibration of the water meter).
#include "WaterCalibration.h"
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

int main()
{
  using namespace watercal;

  // Uncalibrated: the behaviour the detector had before, 300 to 600.
  CHECK(floorCap(0) == 600);
  CHECK(floorFor(100, 0) == 300);
  CHECK(floorFor(266, 0) == 532);
  CHECK(floorFor(2000, 0) == 600);

  // Calibrated: twice the silence, never past three quarters of the signal.
  CHECK(floorCap(8000) == 6000);
  CHECK(floorFor(1000, 8000) == 2000);
  CHECK(floorFor(3500, 8000) == 6000);
  CHECK(floorFor(100, 8000) == 300);
  CHECK(provisionalFloor(100) == 300);
  CHECK(provisionalFloor(2100) == 4200);

  // Quality: the signal against the noise.
  CHECK(quality(0, 1000) == Quality::NONE);
  CHECK(quality(200, 0) == Quality::NONE);
  CHECK(quality(180, 1450) == Quality::GOOD);
  CHECK(quality(300, 1000) == Quality::WEAK);
  CHECK(quality(2100, 2500) == Quality::BAD);
  CHECK(quality(50, 300) == Quality::BAD); // the threshold cannot go below 300
  CHECK(usable(180, 1450) && usable(300, 1000) && !usable(2100, 2500) && !usable(0, 0));
  CHECK(std::strcmp(qualityText(Quality::WEAK), "weak") == 0);
  CHECK(std::strcmp(phaseText(Phase::FLOW), "flow") == 0);

  // A whole run on a noisy mount.
  Session s;
  CHECK(!s.active() && !s.holdsCount());
  s.start(1000);
  CHECK(s.phase == Phase::QUIET && s.holdsCount());
  s.turn(9000); // a turn while the water is declared shut is not a turn
  CHECK(s.turns == 0);
  s.window(5000, 4000); // straddles the tap closing: not counted
  CHECK(s.noise == 0 && s.phase == Phase::QUIET);
  s.window(1800, 12000);
  s.window(2100, 20000);
  CHECK(s.noise == 2100 && s.phase == Phase::FLOW && !s.holdsCount());
  s.window(1900, 28000); // no turn yet: still silence, not signal
  CHECK(s.signal == 0);
  s.turn(9000);
  s.window(7000, 36000); // the window the first turn came in: part silence
  CHECK(s.signal == 0);
  s.turn(9000);
  s.window(9500, 44000);
  s.turn(9000);
  s.window(9100, 52000);
  CHECK(s.signal == 9100 && s.phase == Phase::FLOW);
  s.turn(9000);
  s.turn(9000);
  CHECK(s.phase == Phase::DONE && s.turns == kTurns && s.signal == 9100);
  CHECK(quality(s.noise, s.signal) == Quality::GOOD);
  s.turn(9000); // nothing moves once it is done
  CHECK(s.turns == kTurns);

  // Turns faster than a window: the live amplitude stands in.
  Session f;
  f.start(0);
  f.window(100, 8000);
  f.window(150, 16000);
  f.window(140, 24000);
  for (int i = 0; i < kTurns; i++)
    f.turn(1200);
  CHECK(f.phase == Phase::DONE && f.noise == 150 && f.signal == 1200);

  // No water came.
  Session n;
  n.start(0);
  n.window(1, 8000);
  n.window(200, 16000);
  n.window(200, 24000);
  n.tick(24000 + kFlowTimeoutMs - 1);
  CHECK(n.phase == Phase::FLOW);
  n.tick(24000 + kFlowTimeoutMs);
  CHECK(n.phase == Phase::FAILED && !n.active());
  n.cancel();
  CHECK(n.phase == Phase::IDLE && n.noise == 0);

  if (failures == 0)
    std::printf("ok\n");
  return failures == 0 ? 0 : 1;
}
