// Host test for include/HeatingSchedule.h (built by tools/test_heating_mode_schedule.py).
#include "HeatingSchedule.h"
#include <cstdio>
#include <initializer_list>
#include <string>

using namespace heating;

static int failures = 0;
#define CHECK(cond)                                                   \
  do                                                                  \
  {                                                                   \
    if (!(cond))                                                      \
    {                                                                 \
      std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);      \
      failures++;                                                     \
    }                                                                 \
  } while (0)

static void setDay(Schedule &s, int d, std::initializer_list<Period> ps)
{
  s.days[d].count = 0;
  for (const Period &p : ps)
    s.days[d].p[s.days[d].count++] = p;
  uint8_t bad;
  CHECK(checkDay(s.days[d].p, s.days[d].count, &bad) == 0);
}

int main()
{
  Mode m;
  CHECK(parseMode("off", m) && m == Mode::Off);
  CHECK(parseMode("frost", m) && m == Mode::Frost);
  CHECK(parseMode("auto", m) && m == Mode::Auto);
  CHECK(!parseMode("AUTO", m) && !parseMode("", m) && !parseMode(nullptr, m));
  CHECK(modeFromIndex(9) == Mode::Manual && modeFromIndex(0) == Mode::Off);
  CHECK(dayIndex(0) == 6 && dayIndex(1) == 0 && dayIndex(-1) == -1);
  CHECK(toTenths(17.3f, kSchedMin, kSchedMax, 0) == 175);
  CHECK(toTenths(40.0f, kSchedMin, kSchedMax, 0) == kSchedMax);
  CHECK(toTenths(0.0f / 0.0f, kSchedMin, kSchedMax, 123) == 123);

  // Day rules: <= 6 periods, starts on 15 min and increasing, 16–30 °C on 0.5.
  {
    uint8_t bad = 0;
    Period ok[] = {{0, 180}, {390, 210}, {1425, 170}};
    CHECK(checkDay(ok, 3, &bad) == 0);
    Period step[] = {{0, 180}, {400, 210}};
    CHECK(checkDay(step, 2, &bad) == 2 && bad == 1);
    Period order[] = {{600, 180}, {600, 210}};
    CHECK(checkDay(order, 2, &bad) == 2);
    Period late[] = {{1440, 180}};
    CHECK(checkDay(late, 1, &bad) == 2);
    Period cold[] = {{0, 150}};
    CHECK(checkDay(cold, 1, &bad) == 3);
    Period half[] = {{0, 213}};
    CHECK(checkDay(half, 1, &bad) == 3);
    Period seven[7];
    for (int i = 0; i < 7; i++)
      seven[i] = {(uint16_t)(i * 15), 200};
    CHECK(checkDay(seven, 7, &bad) == 1);
  }

  Schedule s;
  for (int d = 0; d < 5; d++)
    setDay(s, d, {{390, 210}, {510, 170}, {1050, 210}, {1350, 170}});
  setDay(s, 5, {{540, 210}});
  // Sunday empty: carries Saturday's 21.

  Target r = s.target(200, true, 0, 300);
  CHECK(r.heat && r.tenths == 200 && r.src == Source::Manual);

  s.setMode(Mode::Auto);
  r = s.target(200, true, 0, 400);
  CHECK(r.tenths == 210 && r.src == Source::Schedule);
  r = s.target(200, true, 0, 600);
  CHECK(r.tenths == 170);
  r = s.target(200, true, 6, 720); // Sunday: Saturday 09:00 carries on
  CHECK(r.tenths == 210);
  r = s.target(200, true, 0, 100); // Monday 01:40: Sunday carries Saturday
  CHECK(r.tenths == 210);
  r = s.target(200, true, 1, 100); // Tuesday 01:40: Monday 22:30
  CHECK(r.tenths == 170);

  uint32_t in = 0;
  int16_t nt = 0;
  CHECK(s.next(0, 600, in, nt) && in == 450 && nt == 210);
  CHECK(s.next(5, 600, in, nt) && in == 1440 - 600 + 1440 + 390 && nt == 210); // Sat -> Mon 06:30

  // Lost clock: freezes on the last scheduled target.
  CHECK(!s.tick(true, 0, 600, 1000));
  r = s.target(200, false, -1, -1);
  CHECK(r.tenths == 170 && r.src == Source::NoClock);

  // Override until the next period.
  CHECK(!s.setOverride(230, false, 0, 600));
  CHECK(s.setOverride(230, true, 0, 600));
  r = s.target(200, true, 0, 700);
  CHECK(r.tenths == 230 && r.src == Source::Override && s.ovSrc == OvSrc::Panel);
  CHECK(std::string(ovSrcName(OvSrc::Lcd)) == "lcd");
  s.tick(true, 0, 1000, 0);
  CHECK(s.ov);
  s.tick(true, 0, 1050, 0);
  CHECK(!s.ov);
  CHECK(s.target(200, true, 0, 1050).tenths == 210);

  // Off: nothing heats. Frost.
  s.setMode(Mode::Off);
  r = s.target(200, true, 0, 600);
  CHECK(!r.heat && r.src == Source::Off);
  s.setMode(Mode::Frost);
  r = s.target(200, true, 0, 600);
  CHECK(r.heat && r.tenths == kFrostDefault && r.src == Source::Frost);

  // Away until 00:00 of the return date, then the schedule.
  s.setMode(Mode::Away);
  s.awayUntil = 5000;
  CHECK(s.target(200, true, 0, 600).tenths == kAwayDefault);
  CHECK(!s.tick(true, 0, 600, 4999) && s.mode == Mode::Away);
  CHECK(!s.tick(false, 0, 600, 9999) && s.mode == Mode::Away);
  CHECK(s.tick(true, 0, 600, 5000) && s.mode == Mode::Auto && s.awayUntil == 0);
  s.setMode(Mode::Away);
  CHECK(!s.tick(true, 0, 600, 999999) && s.mode == Mode::Away); // no date: stays

  // Auto with no periods: the manual target.
  Schedule e;
  e.setMode(Mode::Auto);
  r = e.target(195, true, 3, 600);
  CHECK(r.tenths == 195 && r.src == Source::NoSchedule);
  CHECK(!e.next(3, 600, in, nt));
  CHECK(!e.setOverride(220, true, 3, 600));

  // A follower's room setpoint is a copy of the owner's manual target: a write
  // to it is refused, the owner (or a boiler with no thermostat) takes it.
  CHECK(!acceptsRoomSetpoint(true));
  CHECK(acceptsRoomSetpoint(false));

  if (failures == 0)
    std::printf("heating schedule: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
