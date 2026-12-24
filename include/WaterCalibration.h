#pragma once

#include <stdint.h>

/**
 * Guided calibration of the water meter pickup.
 *
 * The detector learns its own noise from below a ceiling of 600 counts, which
 * was measured on one meter. A mount whose silence is louder than that can
 * never be learnt: every window looks like water and the meter counts litres
 * nobody drew. The calibration measures the two things the constant stood in
 * for, with the installer saying which is which: the amplitude with all water
 * shut, and the amplitude with a tap open.
 *
 * Pure arithmetic and a small state machine, with no Arduino types, so the
 * host tests run this file as it is.
 */
namespace watercal
{
  enum class Phase : uint8_t
  {
    IDLE,
    QUIET, // water shut: measuring the noise
    FLOW,  // tap open: counting turns and measuring the signal
    DONE,  // measured, waiting to be saved or discarded
    FAILED // no turn was seen with the tap open
  };

  enum class Quality : uint8_t
  {
    NONE,
    GOOD,
    WEAK,
    BAD
  };

  /** The lowest threshold ever used: a very still sensor must not end up
   *  counting its own breathing. */
  constexpr long kFloorMin = 300;
  /** The ceiling of an uncalibrated meter, from the one installation measured. */
  constexpr long kFloorMaxUncalibrated = 600;
  /** Amplitude windows of silence measured. The first one began before the
   *  installer confirmed the water was shut, so it is not counted. */
  constexpr uint8_t kQuietWindows = 2;
  /** Turns of the dial that end the flowing phase. */
  constexpr uint8_t kTurns = 5;
  /** How long the flowing phase waits for those turns. */
  constexpr unsigned long kFlowTimeoutMs = 180000ul;
  /** A signal below this many times the noise cannot be told from it. */
  constexpr long kRatioUsable = 3;
  constexpr long kRatioGood = 4;

  /** The highest the threshold may climb: three quarters of the flowing
   *  amplitude, so that a steady leak can never teach the detector its own
   *  level. Without a calibration, the measured constant. */
  inline long floorCap(long signal)
  {
    return signal > 0 ? signal * 3 / 4 : kFloorMaxUncalibrated;
  }

  /** The threshold for a quiet ceiling: twice the silence, held between the
   *  minimum and the cap for this installation. */
  inline long floorFor(long quiet, long signal)
  {
    long floor = quiet * 2;
    const long cap = floorCap(signal);
    if (floor > cap)
      floor = cap;
    if (floor < kFloorMin)
      floor = kFloorMin;
    return floor;
  }

  /** The threshold while the tap is open during a calibration: twice the
   *  silence just measured, with no cap, because the signal is not known yet. */
  inline long provisionalFloor(long noise)
  {
    const long floor = noise * 2;
    return floor < kFloorMin ? kFloorMin : floor;
  }

  inline Quality quality(long noise, long signal)
  {
    if (noise <= 0 || signal <= 0)
      return Quality::NONE;
    // The threshold has to fit between the two with room on both sides, and
    // it can never be below kFloorMin.
    if (signal < noise * kRatioUsable || signal * 3 / 4 < kFloorMin)
      return Quality::BAD;
    return signal >= noise * kRatioGood ? Quality::GOOD : Quality::WEAK;
  }

  /** A measurement worth keeping. */
  inline bool usable(long noise, long signal)
  {
    const Quality q = quality(noise, signal);
    return q == Quality::GOOD || q == Quality::WEAK;
  }

  inline const char *phaseText(Phase phase)
  {
    switch (phase)
    {
    case Phase::QUIET:
      return "quiet";
    case Phase::FLOW:
      return "flow";
    case Phase::DONE:
      return "done";
    case Phase::FAILED:
      return "failed";
    default:
      return "idle";
    }
  }

  inline const char *qualityText(Quality q)
  {
    switch (q)
    {
    case Quality::GOOD:
      return "good";
    case Quality::WEAK:
      return "weak";
    case Quality::BAD:
      return "bad";
    default:
      return "none";
    }
  }

  /** One run of the calibration. The detector feeds it every completed
   *  amplitude window and every turn it counts. */
  struct Session
  {
    Phase phase = Phase::IDLE;
    unsigned long phaseStart = 0ul;
    long noise = 0;
    long signal = 0;
    uint8_t windows = 0;
    uint8_t turns = 0;
    /** The window in progress when the first turn came also holds silence. */
    bool skipWindow = false;

    bool active() const { return phase == Phase::QUIET || phase == Phase::FLOW; }
    /** Turns are not counted while the installer says the water is shut. */
    bool holdsCount() const { return phase == Phase::QUIET; }

    void start(unsigned long now)
    {
      *this = Session();
      phase = Phase::QUIET;
      phaseStart = now;
    }

    void cancel() { *this = Session(); }

    /** A completed amplitude window. */
    void window(long amplitude, unsigned long now)
    {
      if (phase == Phase::QUIET)
      {
        // The first window straddles the moment the last tap was shut.
        if (windows > 0 && amplitude > noise)
          noise = amplitude;
        if (windows < 255)
          windows++;
        if (windows > kQuietWindows)
        {
          phase = Phase::FLOW;
          phaseStart = now;
          windows = 0;
          skipWindow = false;
        }
        return;
      }
      if (phase != Phase::FLOW || turns == 0)
        return;
      if (skipWindow)
      {
        skipWindow = false;
        return;
      }
      // The smallest whole window of flow: the figure the threshold has to
      // stay under, so the cautious one.
      if (signal == 0 || amplitude < signal)
        signal = amplitude;
    }

    /** A turn counted by the detector; `amplitude` is the live figure, used
     *  only when the turns came faster than a whole window. */
    void turn(long amplitude)
    {
      if (phase != Phase::FLOW)
        return;
      if (turns == 0)
        skipWindow = true;
      if (turns < 255)
        turns++;
      if (turns >= kTurns)
      {
        if (signal == 0)
          signal = amplitude;
        phase = Phase::DONE;
      }
    }

    /** Ends the flowing phase when no water came. */
    void tick(unsigned long now)
    {
      if (phase == Phase::FLOW && now - phaseStart >= kFlowTimeoutMs)
        phase = Phase::FAILED;
    }
  };
} // namespace watercal
