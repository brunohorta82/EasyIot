#pragma once
// The relay outputs of an actuator created or edited from the panel. Pure, so
// the host test (tools/test_feature_outputs.cpp) runs it as the firmware does.
//
// An actuator with no outputs is virtual (a wall button that only commands
// other devices); one with outputs drives relays, as the templates build them:
// one for a light, a socket, a gate or a valve, two (down, up) for a cover.
#include <stddef.h>

namespace featureoutputs
{
/** Outputs a relay-backed actuator drives: two for a cover, one otherwise. */
constexpr size_t relayCount(bool cover) { return cover ? 2u : 1u; }

/** The outputs asked for a new actuator (POST /features output1/output2),
 *  checked against the board and what it already drives. Returns 0 when they
 *  are fine, none given included (a virtual actuator, as before), or the
 *  result code of prepareNewFeature(): 2 for an output this board cannot
 *  drive, 4 for the wrong number of them, 5 for a pin already in use (by
 *  another feature, by this one's inputs, or by its other output).
 *  `none` is the target's "no pin given" (DefaultPins::noGPIO, which is not
 *  the same on every chip); `in2` is `none` when the actuator has one input. */
template <class ValidOutput, class InUse>
int checkNew(unsigned int none, unsigned int out1, unsigned int out2, bool cover,
             unsigned int in1, unsigned int in2, ValidOutput validOutput, InUse inUse)
{
  if (out1 == none && out2 == none)
    return 0;
  if (out1 == none || !validOutput(out1))
    return 2;
  if (cover ? (out2 == none || !validOutput(out2)) : out2 != none)
    return 4;
  if (out1 == in1 || out1 == in2 || inUse(out1))
    return 5;
  if (cover && (out2 == out1 || out2 == in1 || out2 == in2 || inUse(out2)))
    return 5;
  return 0;
}

/** Whether a save may change how many outputs an actuator has: none (it turns
 *  virtual) or, from none, the number its relays need (it stops being
 *  virtual). Any other change is a count mismatch, as it always was. */
constexpr bool countChangeAllowed(size_t before, size_t after, bool cover)
{
  return after == before || after == 0u ||
         (before == 0u && after == relayCount(cover));
}
} // namespace featureoutputs
