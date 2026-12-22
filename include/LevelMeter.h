#pragma once
// Tank percentage from a distance reading (TOFSense, SEN0676: the LEVEL_METER
// rangefinders). The user types two distances, each measured from the sensor
// to the surface: with the tank empty and with the tank full. Mounted above the
// tank the empty distance is the larger one, but the maths does not care which
// way round they are. Header-only so tools/test_level_meter.cpp checks it on
// the host.

namespace levelmeter
{
// Distances closer than this are not a tank: two typos, or a sensor that was
// never measured against one.
constexpr float kMinSpanCm = 1.0f;
// The sensors here read to 40 m (SEN0676); anything past that is a typo.
constexpr float kMaxCm = 5000.0f;

/** Both distances given (above zero, within range) and far enough apart. */
inline bool calibrated(float emptyCm, float fullCm)
{
  if (!(emptyCm > 0.0f) || !(fullCm > 0.0f) || emptyCm > kMaxCm || fullCm > kMaxCm)
    return false;
  const float span = emptyCm > fullCm ? emptyCm - fullCm : fullCm - emptyCm;
  return span >= kMinSpanCm;
}

/** 0-100 %, one decimal, clamped: a surface above the "full" mark is 100 %,
 *  below the "empty" one 0 %. Only meaningful when calibrated(). */
inline float percent(float distanceCm, float emptyCm, float fullCm)
{
  float p = (emptyCm - distanceCm) / (emptyCm - fullCm) * 100.0f;
  if (!(p > 0.0f)) // also catches NaN
    p = 0.0f;
  if (p > 100.0f)
    p = 100.0f;
  // One decimal, rounded half up (p is never negative here).
  return static_cast<float>(static_cast<long>(p * 10.0f + 0.5f)) / 10.0f;
}

/** A typed value as it is stored: a number out of range means "not set" (0). */
inline float sanitize(float cm)
{
  return (cm > 0.0f && cm <= kMaxCm) ? cm : 0.0f;
}
} // namespace levelmeter
