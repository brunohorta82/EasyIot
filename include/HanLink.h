#pragma once
#include <stdint.h>

/**
 * What an E-Redes meter's HAN port does not say up front, worked out from its
 * own answers: the stop bits it wants and whether it is a single-phase (EB1)
 * or a three-phase (EB3) meter.
 *
 * Built with HAN_METER_AUTODETECT (the EasyHAN board) only; the other HAN
 * boards keep their fixed 8N1 single-phase reading. Pure logic, no Arduino,
 * so tools/test_han_link.cpp runs it on the host.
 *
 * The rules follow the EasyHAN Tasmota driver by nikito7
 * (github.com/nikito7/han-dev, tasmota/xdrv100, MIT licence): 9600 baud,
 * slave 1, 8N1 first and 8N2 if the meter stays silent (some Ziv meters), and
 * the L2 voltage register (0x006E) tells EB3 from EB1. No code was copied.
 */
namespace hanlink
{
  enum class StopBits : uint8_t
  {
    ONE = 1,
    TWO = 2
  };

  enum class Phases : uint8_t
  {
    UNKNOWN = 0,
    SINGLE = 1,
    THREE = 3
  };

  /** True when the meter itself replied, even to refuse: data (0x00), a Modbus
   *  exception (0x01-0x04) or E-Redes' "access denied" (0x81). 0xE0-0xE3 are
   *  ModbusMaster's own verdicts (wrong slave, wrong function, timeout, bad
   *  CRC) -- what a wrong line setting looks like from this side. */
  constexpr bool meterAnswered(uint8_t result)
  {
    return result < 0xE0;
  }

  /** The stop bits for the next pass: keep what the meter answered to, try the
   *  other setting when it did not. */
  constexpr StopBits nextStopBits(StopBits current, uint8_t result)
  {
    return meterAnswered(result)
               ? current
               : (current == StopBits::ONE ? StopBits::TWO : StopBits::ONE);
  }

  /** The meter type from reading one word at INSTANTANEOUS_VOLTAGE_L2 (0x006E).
   *  A voltage there is a three-phase meter. Zero, or the register refused as
   *  an illegal address (0x02) or a device failure (0x04), is a single-phase
   *  one. Anything else (timeout, CRC) leaves it unknown, to ask again. */
  constexpr Phases phasesFromVoltageL2(uint8_t result, uint16_t voltageL2)
  {
    return result == 0x00
               ? (voltageL2 > 0 ? Phases::THREE : Phases::SINGLE)
               : ((result == 0x02 || result == 0x04) ? Phases::SINGLE : Phases::UNKNOWN);
  }

  /** A 32-bit value as the meter sends it: high word first. */
  constexpr uint32_t u32(uint16_t high, uint16_t low)
  {
    return (static_cast<uint32_t>(high) << 16) | low;
  }
} // namespace hanlink
