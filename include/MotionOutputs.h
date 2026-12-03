#pragma once
// A presence sensor that switches outputs of its own device, with no network in
// between: a PIR or a radar turns the lights of the room on, and optionally off
// again some time after the room is empty.
//
// Only the decision lives here, free of the sensor and actuator classes, so the
// host test (tools/test_motion_outputs.cpp) can run it against a clock it owns.
#include <stddef.h>
#include <stdint.h>

namespace motion
{
  /** Outputs one sensor may drive. A bit per output is kept in Hold::owned. */
  constexpr uint8_t MAX_OUTPUTS = 4;
  /** A day: beyond it the delay is a mistake, and the product below would
   *  overflow 32 bits long before the limit mattered. */
  constexpr uint32_t MAX_OFF_DELAY_SECONDS = 86400u;

  enum class Step : uint8_t
  {
    NONE,
    SWITCH_ON,
    SWITCH_OFF
  };

  struct Hold
  {
    /** Somebody is there, or was until the delay below runs out. */
    bool active = false;
    /** Nobody is there any more and the delay is counting. */
    bool waiting = false;
    /** millis() when presence ended. 32 bits on purpose, whatever the host's
     *  unsigned long is: the test has to wrap where the device wraps. */
    uint32_t clearedAt = 0;
    /** The outputs this sensor switched on itself. One that was already on when
     *  somebody walked in is somebody else's, and is not switched off here. */
    uint8_t owned = 0;
  };

  /**
   * What to do on this pass. Called on every pass with what the sensor sees now.
   *
   * SWITCH_ON once when presence starts, not on every pass it lasts: a light
   * switched off by hand while the room is occupied stays off. With a delay of
   * zero nothing is ever switched off, and each new detection switches on again.
   * A detection during the delay cancels it without switching anything.
   */
  inline Step step(Hold &hold, bool detected, uint32_t now, uint32_t offDelaySeconds)
  {
    if (detected)
    {
      hold.waiting = false;
      if (hold.active)
        return Step::NONE;
      hold.active = true;
      return Step::SWITCH_ON;
    }
    if (!hold.active)
      return Step::NONE;
    if (offDelaySeconds == 0)
    {
      hold.active = false;
      hold.owned = 0;
      return Step::NONE;
    }
    if (!hold.waiting)
    {
      hold.waiting = true;
      hold.clearedAt = now;
      return Step::NONE;
    }
    if (offDelaySeconds > MAX_OFF_DELAY_SECONDS)
      offDelaySeconds = MAX_OFF_DELAY_SECONDS;
    // Unsigned subtraction: still right when millis() wraps after 49 days.
    if (static_cast<uint32_t>(now - hold.clearedAt) < offDelaySeconds * 1000u)
      return Step::NONE;
    hold.active = false;
    hold.waiting = false;
    return Step::SWITCH_OFF;
  }
} // namespace motion
