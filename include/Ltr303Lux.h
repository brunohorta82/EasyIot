#pragma once
// LTR-303ALS-01 ambient light sensor: register values, the lux formula and the
// automatic gain choice. No Arduino and no I2C here, so the host test
// (tools/test_ltr303.cpp) checks exactly what the firmware runs; the register
// reads and writes are in src/Sensors.cpp.
//
// Replaces the calculation of the LTR303 library (brunohorta82/LTR303), which
// read lux about 96 times too low on every board:
//   * its setPowerUp() writes 0x01 to ALS_CONTR, which wipes the gain that
//     setControl() had just set: the sensor ran at 1X while lux was divided by 48;
//   * the integration time was set to 50 ms while lux was divided as if 100 ms;
//   * the channel ratio was an integer division (always 0), so the first
//     formula was used for every light source;
//   * the second formula added 1.9548 * CH1 where the datasheet subtracts it;
//   * it read CH0 before CH1, against the datasheet's read order (0x88..0x8B),
//     which is what keeps both channels from the same measurement.
//
// Sources: Lite-On LTR-303ALS-01 datasheet v1.1 (ALS_CONTR 0x80, ALS_MEAS_RATE
// 0x85, ALS_DATA 0x88..0x8B, ALS_STATUS 0x8C) and its Appendix A lux formula,
// the one ESPHome's ltr_als_ps component implements:
//   ratio = CH1 / (CH0 + CH1)
//   ratio < 0.45          lux = (1.7743 * CH0 + 1.1059 * CH1) / GAIN / INT
//   0.45 <= ratio < 0.64  lux = (4.2785 * CH0 - 1.9548 * CH1) / GAIN / INT
//   0.64 <= ratio < 0.85  lux = (0.5926 * CH0 + 0.1185 * CH1) / GAIN / INT
//   ratio >= 0.85         lux = 0
// GAIN is the gain factor (1, 2, 4, 8, 48, 96) and INT the integration time in
// units of 100 ms (0.5 for 50 ms, 1 for 100 ms, ...).
#include <stdint.h>

namespace ltr303
{
  constexpr uint8_t REG_CONTR = 0x80;
  constexpr uint8_t REG_MEAS_RATE = 0x85;
  constexpr uint8_t REG_DATA_CH1_0 = 0x88; // CH1 low, CH1 high, CH0 low, CH0 high
  constexpr uint8_t REG_STATUS = 0x8C;

  // ALS_CONTR bits 4:2. 4 and 5 are reserved.
  constexpr uint8_t GAIN_1X = 0;
  constexpr uint8_t GAIN_2X = 1;
  constexpr uint8_t GAIN_4X = 2;
  constexpr uint8_t GAIN_8X = 3;
  constexpr uint8_t GAIN_48X = 6;
  constexpr uint8_t GAIN_96X = 7;

  // ALS_MEAS_RATE bits 5:3 (integration time) and 2:0 (repeat rate).
  constexpr uint8_t INT_100MS = 0;
  constexpr uint8_t INT_50MS = 1;
  constexpr uint8_t INT_200MS = 2;
  constexpr uint8_t INT_400MS = 3;
  constexpr uint8_t RATE_500MS = 3;

  // The firmware's settings: 100 ms integration, a new sample every 500 ms (the
  // power-on defaults, so a sensor that resets itself keeps them). Only the gain
  // moves; at 1X and 100 ms the sensor reads up to about 64k lux.
  constexpr uint8_t INTEGRATION = INT_100MS;
  constexpr uint8_t REPEAT_RATE = RATE_500MS;
  constexpr uint8_t START_GAIN = GAIN_8X;

  constexpr uint16_t SATURATED = 0xFFFF;
  // Automatic gain: one step down when the larger channel reaches HIGH_COUNTS,
  // one step up when CH0 is under LOW_COUNTS. The largest step (8X <-> 48X) is
  // 6 times, so a step never lands past the opposite threshold: no hunting.
  constexpr uint16_t LOW_COUNTS = 1000;
  constexpr uint16_t HIGH_COUNTS = 30000;

  /** The gain factor of an ALS_CONTR gain code, 0 for a reserved code. */
  inline float gainFactor(uint8_t gain)
  {
    // Ifs, not a switch: with six dense cases GCC built this switch as a
    // 32-byte lookup table in .rodata, which is RAM on the ESP8266.
    if (gain == GAIN_1X)
      return 1.0f;
    if (gain == GAIN_2X)
      return 2.0f;
    if (gain == GAIN_4X)
      return 4.0f;
    if (gain == GAIN_8X)
      return 8.0f;
    if (gain == GAIN_48X)
      return 48.0f;
    if (gain == GAIN_96X)
      return 96.0f;
    return 0.0f;
  }

  /** The integration time of an ALS_MEAS_RATE code, in units of 100 ms. */
  // Switches rather than tables, here and below: on the ESP8266 a constant
  // table is .rodata, which is RAM.
  inline float integrationFactor(uint8_t time)
  {
    switch (time & 0x07)
    {
    case INT_50MS:
      return 0.5f;
    case INT_200MS:
      return 2.0f;
    case INT_400MS:
      return 4.0f;
    case 4:
      return 1.5f;
    case 5:
      return 2.5f;
    case 6:
      return 3.0f;
    case 7:
      return 3.5f;
    default:
      return 1.0f; // INT_100MS
    }
  }

  /** ALS_CONTR for a gain: active mode, no software reset, reserved bits 0. */
  inline uint8_t controlByte(uint8_t gain)
  {
    return static_cast<uint8_t>(((gain & 0x07) << 2) | 0x01);
  }

  inline uint8_t measRateByte(uint8_t time, uint8_t rate)
  {
    return static_cast<uint8_t>(((time & 0x07) << 3) | (rate & 0x07));
  }

  /** ALS_STATUS: the gain the data in ALS_DATA was measured with. */
  inline uint8_t statusGain(uint8_t status)
  {
    return static_cast<uint8_t>((status >> 4) & 0x07);
  }

  /** ALS_STATUS bit 7 is set while the data is invalid. */
  inline bool statusValid(uint8_t status)
  {
    return (status & 0x80) == 0;
  }

  /**
   * Lux from the two channels by the datasheet formula. False, with lux 0, when
   * a channel is saturated or the gain code is reserved: there is no lux to give.
   */
  inline bool computeLux(uint16_t ch0, uint16_t ch1, uint8_t gain, uint8_t time, float &lux)
  {
    lux = 0.0f;
    const float gainF = gainFactor(gain);
    if (gainF == 0.0f || ch0 == SATURATED || ch1 == SATURATED)
      return false;
    if (ch0 == 0 && ch1 == 0)
      return true; // darkness
    const float c0 = static_cast<float>(ch0);
    const float c1 = static_cast<float>(ch1);
    const float ratio = c1 / (c0 + c1);
    float raw;
    if (ratio < 0.45f)
      raw = 1.7743f * c0 + 1.1059f * c1;
    else if (ratio < 0.64f)
      raw = 4.2785f * c0 - 1.9548f * c1;
    else if (ratio < 0.85f)
      raw = 0.5926f * c0 + 0.1185f * c1;
    else
      raw = 0.0f;
    lux = raw / gainF / integrationFactor(time);
    return true;
  }

  /**
   * The gain for the next sample, from this one: a step down when the light
   * fills the channels, a step up when CH0 has few counts, else the same.
   */
  inline uint8_t nextGain(uint16_t ch0, uint16_t ch1, uint8_t gain)
  {
    if (gainFactor(gain) == 0.0f)
      return START_GAIN; // a reserved code: start again
    const uint16_t larger = ch0 > ch1 ? ch0 : ch1;
    if (larger >= HIGH_COUNTS)
    {
      switch (gain)
      {
      case GAIN_96X:
        return GAIN_48X;
      case GAIN_48X:
        return GAIN_8X;
      case GAIN_1X:
        return GAIN_1X; // the least sensitive there is
      default:
        return static_cast<uint8_t>(gain - 1); // 8X -> 4X -> 2X -> 1X
      }
    }
    if (ch0 < LOW_COUNTS)
    {
      switch (gain)
      {
      case GAIN_8X:
        return GAIN_48X;
      case GAIN_48X:
      case GAIN_96X:
        return GAIN_96X; // the most sensitive there is
      default:
        return static_cast<uint8_t>(gain + 1); // 1X -> 2X -> 4X -> 8X
      }
    }
    return gain;
  }
} // namespace ltr303
