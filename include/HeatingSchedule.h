#pragma once
// Mode and weekly schedule for the boiler (Caldeira) and the room thermostat
// (Clima), as panel v2 draws them (BRIEF §13.10–13.11) with Bruno's decisions
// of 2026-12-15. Header-only and free of Arduino types: the host test
// tools/test_heating_schedule.cpp checks every rule here.
//
//   off     nothing heats. NO frost protection (the panel warns and offers frost).
//   manual  a fixed target (spMan, the old spRoom).
//   auto    the weekly schedule: 7 days x up to 6 periods, each [start minute,
//           target]; starts on 15 min steps, targets on 0.5 °C steps. A day
//           begins with the previous day's last period (circular). An override
//           ("só por agora") lasts until the next period starts; RAM only.
//           Without a clock the schedule freezes on the last target it gave.
//           With no periods at all, the manual target.
//   away    spAway until awayUntil (Unix s, 0 = no date; the panel sends 00:00
//           of the return date), then back to auto (the schedule).
//   frost   heats only below spFrost.
//
// Days are Monday first (days[0] = Monday), as the panel draws them;
// clockWeekday() counts from Sunday, dayIndex() converts.
#include <stdint.h>
#include <string.h>

namespace heating
{
enum class Mode : uint8_t
{
  Off = 0,
  Manual = 1,
  Auto = 2,
  Away = 3,
  Frost = 4,
};

enum class Source : uint8_t
{
  Off = 0,
  Manual = 1,
  Schedule = 2,
  Override = 3,
  NoClock = 4,    // auto without a clock: last scheduled target held
  NoSchedule = 5, // auto with no periods: the manual target
  Away = 6,
  Frost = 7,
  Remote = 8,     // a follower using the target its owner sends
};

constexpr uint8_t kMaxPeriods = 6;  // per day
constexpr uint16_t kStepMin = 15;   // period starts
constexpr int16_t kStepTenths = 5;  // 0.5 °C
constexpr int16_t kSchedMin = 160;  // tenths of °C, schedule and manual (room)
constexpr int16_t kSchedMax = 300;
constexpr int16_t kAwayMin = 100;
constexpr int16_t kAwayMax = 250;
constexpr int16_t kAwayDefault = 160;
constexpr int16_t kFrostMin = 50;
constexpr int16_t kFrostMax = 120;
constexpr int16_t kFrostDefault = 70;

inline const char *modeName(Mode m)
{
  static const char *const names[] = {"off", "manual", "auto", "away", "frost"};
  return (uint8_t)m <= 4 ? names[(uint8_t)m] : "manual";
}

inline bool parseMode(const char *s, Mode &out)
{
  if (s == nullptr)
    return false;
  for (uint8_t i = 0; i <= 4; i++)
    if (strcmp(s, modeName((Mode)i)) == 0)
    {
      out = (Mode)i;
      return true;
    }
  return false;
}

inline Mode modeFromIndex(int v) { return v >= 0 && v <= 4 ? (Mode)v : Mode::Manual; }

inline const char *sourceName(Source s)
{
  static const char *const names[] = {"off", "manual", "schedule", "override", "noClock",
                                      "noSchedule", "away", "frost", "remote"};
  return (uint8_t)s <= 8 ? names[(uint8_t)s] : "manual";
}

inline int dayIndex(int weekdayFromSunday)
{
  return weekdayFromSunday < 0 || weekdayFromSunday > 6 ? -1 : (weekdayFromSunday + 6) % 7;
}

// °C to tenths on the 0.5 °C grid, clamped; fallback for NaN.
inline int16_t toTenths(float v, int16_t lo, int16_t hi, int16_t fallback)
{
  if (!(v == v))
    return fallback;
  long halves = (long)(v * 2.0f + (v >= 0 ? 0.5f : -0.5f));
  long t = halves * 5;
  return (int16_t)(t < lo ? lo : t > hi ? hi : t);
}

struct Period
{
  uint16_t start = 0;  // minute of the day, multiple of kStepMin
  int16_t tenths = 0;  // target
};

struct Day
{
  uint8_t count = 0;
  Period p[kMaxPeriods];
};

// Why a day is refused, for the 422 text: 0 ok, 1 too many periods, 2 bad start
// (range, step or order), 3 bad target.
inline uint8_t checkDay(const Period *p, uint8_t n, uint8_t *badIndex)
{
  if (n > kMaxPeriods)
  {
    *badIndex = kMaxPeriods;
    return 1;
  }
  for (uint8_t i = 0; i < n; i++)
  {
    *badIndex = i;
    if (p[i].start > 1439 || p[i].start % kStepMin || (i > 0 && p[i].start <= p[i - 1].start))
      return 2;
    if (p[i].tenths < kSchedMin || p[i].tenths > kSchedMax || p[i].tenths % kStepTenths)
      return 3;
  }
  return 0;
}

// Where an override was made (state "ov.src"): this device's panel, the boiler's
// LCD, or the other device's panel (seen on the follower).
enum class OvSrc : uint8_t
{
  Panel = 0,
  Lcd = 1,
  Peer = 2,
};

inline const char *ovSrcName(OvSrc s)
{
  return s == OvSrc::Lcd ? "lcd" : s == OvSrc::Peer ? "peer" : "panel";
}

struct Target
{
  bool heat = true;
  int16_t tenths = 0;
  Source src = Source::Manual;
};

struct Schedule
{
  Mode mode = Mode::Manual;
  int16_t spAway = kAwayDefault;
  int16_t spFrost = kFrostDefault;
  uint32_t awayUntil = 0;
  uint16_t rev = 0;
  Day days[7];
  // Runtime only
  bool ov = false;
  int16_t ovTenths = 0;
  int32_t ovKey = -1;     // the period in force when the override was set
  OvSrc ovSrc = OvSrc::Panel;
  int16_t lastAuto = -1;  // last scheduled target, held while the clock is lost

  bool empty() const
  {
    for (const Day &d : days)
      if (d.count)
        return false;
    return true;
  }

  // The period in force at (day, minute): its target and key (day*1440+start).
  bool scheduled(int day, int minute, int16_t &tenths, int32_t &key) const
  {
    if (day < 0 || day > 6)
      return false;
    for (int back = 0; back < 8; back++)
    {
      const int d = (day - back + 14) % 7;
      const Day &dd = days[d];
      for (int i = dd.count - 1; i >= 0; i--)
      {
        if (back == 0 && dd.p[i].start > minute)
          continue;
        tenths = dd.p[i].tenths;
        key = d * 1440 + dd.p[i].start;
        return true;
      }
    }
    return false;
  }

  // Minutes from (day, minute) to the next period start, and its target. False
  // with no periods.
  bool next(int day, int minute, uint32_t &inMinutes, int16_t &tenths) const
  {
    if (day < 0 || day > 6)
      return false;
    for (int k = 0; k < 8; k++)
    {
      const Day &dd = days[(day + k) % 7];
      for (uint8_t i = 0; i < dd.count; i++)
      {
        if (k == 0 && dd.p[i].start <= minute)
          continue;
        inMinutes = (uint32_t)k * 1440u + dd.p[i].start - minute;
        tenths = dd.p[i].tenths;
        return true;
      }
    }
    return false;
  }

  void clearOverride()
  {
    ov = false;
    ovKey = -1;
  }

  // "Só por agora": auto, with a clock and periods. Until the next period.
  bool setOverride(int16_t tenths, bool clockOk, int day, int minute, OvSrc src = OvSrc::Panel)
  {
    int16_t cur;
    int32_t key;
    if (mode != Mode::Auto || !clockOk || !scheduled(day, minute, cur, key))
      return false;
    ov = true;
    ovTenths = tenths < kSchedMin ? kSchedMin : tenths > kSchedMax ? kSchedMax : tenths;
    ovKey = key;
    ovSrc = src;
    return true;
  }

  void setMode(Mode m)
  {
    if (m != Mode::Away)
      awayUntil = 0;
    if (m != Mode::Auto)
      clearOverride();
    mode = m;
  }

  // Housekeeping every few seconds: ends an override at the next period, ends
  // away at its date (back to the schedule) and remembers the last scheduled
  // target for a lost clock. True when the mode changed (save it).
  bool tick(bool clockOk, int day, int minute, uint32_t now)
  {
    bool changed = false;
    if (mode == Mode::Away && awayUntil != 0 && clockOk && now >= awayUntil)
    {
      setMode(Mode::Auto);
      changed = true;
    }
    int16_t cur;
    int32_t key;
    const bool have = clockOk && scheduled(day, minute, cur, key);
    if (have)
      lastAuto = cur;
    if (ov && (mode != Mode::Auto || !have || key != ovKey))
      clearOverride();
    return changed;
  }

  Target target(int16_t spMan, bool clockOk, int day, int minute) const
  {
    Target r;
    switch (mode)
    {
    case Mode::Off:
      r.heat = false;
      r.src = Source::Off;
      return r;
    case Mode::Away:
      r.tenths = spAway;
      r.src = Source::Away;
      return r;
    case Mode::Frost:
      r.tenths = spFrost;
      r.src = Source::Frost;
      return r;
    case Mode::Auto:
    {
      if (empty())
      {
        r.tenths = spMan;
        r.src = Source::NoSchedule;
        return r;
      }
      int16_t t;
      int32_t key;
      if (!clockOk || !scheduled(day, minute, t, key))
      {
        r.tenths = lastAuto >= 0 ? lastAuto : spMan;
        r.src = Source::NoClock;
        return r;
      }
      if (ov && key == ovKey)
      {
        r.tenths = ovTenths;
        r.src = Source::Override;
        return r;
      }
      r.tenths = t;
      r.src = Source::Schedule;
      return r;
    }
    default:
      r.tenths = spMan;
      r.src = Source::Manual;
      return r;
    }
  }
};

// The room setpoint of the boiler (spRoom, Home Assistant "Setpoint Sala") is the
// manual target of whoever owns mode and schedule. The follower only holds a
// read-only copy that the owner's next HEAT_SYNC overwrites, so a write to it is
// refused instead of being saved and shown until then.
inline bool acceptsRoomSetpoint(bool followsPeer) { return !followsPeer; }

} // namespace heating
