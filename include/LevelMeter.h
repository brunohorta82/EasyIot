#pragma once
// Tank percentage from a distance reading (TOFSense, SEN0676: the LEVEL_METER
// rangefinders). The user types two distances, each measured from the sensor
// to the surface: with the tank empty and with the tank full. Mounted above the
// tank the empty distance is the larger one, but the maths does not care which
// way round they are. Header-only so tools/test_level_meter.cpp checks it on
// the host.

#include <stddef.h>
#include <stdint.h>
#include <string.h>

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

/** What the user says the sensor is for. A TANK shows its fill in percent
 *  (once calibrated()); a DISTANCE shows only the distance, and keeps any
 *  calibration it had stored without using it. */
enum class Mode : uint8_t
{
  DISTANCE = 0,
  TANK = 1
};

/** The text stored in the configuration and sent to the cloud. */
inline const char *modeName(Mode mode)
{
  return mode == Mode::TANK ? "TANK" : "DISTANCE";
}

/** Exactly "TANK" or "DISTANCE"; anything else is refused and `out` is left
 *  alone. */
inline bool parseMode(const char *text, Mode &out)
{
  if (text == nullptr)
    return false;
  if (strcmp(text, "TANK") == 0)
  {
    out = Mode::TANK;
    return true;
  }
  if (strcmp(text, "DISTANCE") == 0)
  {
    out = Mode::DISTANCE;
    return true;
  }
  return false;
}

/** A configuration saved before the mode existed: a sensor someone had
 *  already calibrated was a tank, any other one a distance. */
inline Mode defaultMode(float emptyCm, float fullCm)
{
  return calibrated(emptyCm, fullCm) ? Mode::TANK : Mode::DISTANCE;
}

/** Whether the reading carries the percentage (state "level", the Home
 *  Assistant entity): a tank, and a calibrated one. */
inline bool showsPercent(Mode mode, float emptyCm, float fullCm)
{
  return mode == Mode::TANK && calibrated(emptyCm, fullCm);
}

/** A distance in a cloud command: digits, optionally a point and up to three
 *  more digits, read to one decimal. Signs, exponents and empty text are
 *  refused. A well-formed value out of range is kept as is: sanitize() turns
 *  it into "not set", the same as the panel does. */
inline bool parseCm(const char *text, size_t length, float &out)
{
  if (text == nullptr || length == 0)
    return false;
  uint32_t whole = 0;
  size_t i = 0;
  size_t wholeDigits = 0;
  while (i < length && text[i] >= '0' && text[i] <= '9')
  {
    if (++wholeDigits > 6)
      return false;
    whole = whole * 10u + static_cast<uint32_t>(text[i] - '0');
    i++;
  }
  if (wholeDigits == 0)
    return false;
  uint32_t fraction = 0; // thousandths
  if (i < length)
  {
    if (text[i] != '.')
      return false;
    i++;
    size_t fractionDigits = 0;
    uint32_t scale = 100;
    while (i < length && text[i] >= '0' && text[i] <= '9')
    {
      if (++fractionDigits > 3)
        return false;
      fraction += static_cast<uint32_t>(text[i] - '0') * scale;
      scale /= 10;
      i++;
    }
    if (fractionDigits == 0 || i != length)
      return false;
  }
  // Tenths, rounded half up.
  const uint32_t tenths = whole * 10u + (fraction + 50u) / 100u;
  out = static_cast<float>(tenths) / 10.0f;
  return true;
}

/** LEVEL_CONFIG:<uniqueId>:<TANK|DISTANCE>:<emptyCm>:<fullCm>, without the
 *  "LEVEL_CONFIG:" prefix. The id is everything before the last three
 *  colons; it points into the argument and is not terminated. */
struct ConfigCommand
{
  const char *id = nullptr;
  size_t idLength = 0;
  Mode mode = Mode::DISTANCE;
  float emptyCm = 0.0f;
  float fullCm = 0.0f;
};

inline bool parseConfigCommand(const char *argument, ConfigCommand &out)
{
  if (argument == nullptr)
    return false;
  const size_t length = strlen(argument);
  // The last three colons split off mode, empty and full.
  size_t colons[3];
  size_t found = 0;
  for (size_t i = length; i > 0 && found < 3; i--)
    if (argument[i - 1] == ':')
      colons[found++] = i - 1;
  if (found < 3)
    return false;
  const size_t fullAt = colons[0], emptyAt = colons[1], modeAt = colons[2];
  if (modeAt == 0)
    return false; // no id
  char modeText[9];
  const size_t modeLength = emptyAt - modeAt - 1;
  if (modeLength == 0 || modeLength >= sizeof(modeText))
    return false;
  memcpy(modeText, argument + modeAt + 1, modeLength);
  modeText[modeLength] = '\0';
  ConfigCommand parsed;
  if (!parseMode(modeText, parsed.mode))
    return false;
  if (!parseCm(argument + emptyAt + 1, fullAt - emptyAt - 1, parsed.emptyCm) ||
      !parseCm(argument + fullAt + 1, length - fullAt - 1, parsed.fullCm))
    return false;
  parsed.emptyCm = sanitize(parsed.emptyCm);
  parsed.fullCm = sanitize(parsed.fullCm);
  parsed.id = argument;
  parsed.idLength = modeAt;
  out = parsed;
  return true;
}
} // namespace levelmeter
