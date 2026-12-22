#pragma once
// DFRobot SEN0676, an 80 GHz radar level meter (0.15-40 m, +/-5 mm). It speaks
// Modbus RTU over a 3.3 V UART, 115200 8N1, address 1, and never sends anything
// on its own: every reading is a request and its answer.
//
//   read one holding register (function 0x03):
//     request  01 03 RH RL 00 01 CL CH
//     answer   01 03 02 VH VL CL CH          (value big-endian)
//   CRC-16/Modbus (poly 0xA001, init 0xFFFF), low byte first.
//
// Registers (verified on the bench, 22 Dec 2026):
//   0x0001  distance from the sensor to the surface, mm (filtered)
//   0x0003  liquid level, mm (65535 until the installation height is right)
//   0x0005  installation height, cm (R/W, factory 10000)
//   0x07D4  range, m (R/W, reads 20)
//   0x03F4  address, 0x03F6 baud / 100 (reads 1152)
//
// Pure: bytes in, a value out. The host test is tools/test_sen0676.cpp.
#include <stddef.h>
#include <stdint.h>

namespace sen0676
{
  constexpr uint8_t kAddress = 0x01;
  constexpr uint8_t kReadHolding = 0x03;
  constexpr uint16_t kRegDistance = 0x0001;
  constexpr size_t kRequestLen = 8;
  constexpr size_t kReplyLen = 7;
  // The documented range tops out at 40 m. Anything above it (65535 included,
  // which the sensor uses for "no value") is not a distance.
  constexpr uint16_t kMaxDistanceMm = 40000;

  inline uint16_t crc16(const uint8_t *data, size_t len)
  {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++)
    {
      crc ^= data[i];
      for (int bit = 0; bit < 8; bit++)
        crc = (crc & 1u) ? static_cast<uint16_t>((crc >> 1) ^ 0xA001u)
                         : static_cast<uint16_t>(crc >> 1);
    }
    return crc;
  }

  /** Fills `out` with the request for one holding register. */
  inline void readRequest(uint8_t address, uint16_t reg, uint8_t out[kRequestLen])
  {
    out[0] = address;
    out[1] = kReadHolding;
    out[2] = static_cast<uint8_t>(reg >> 8);
    out[3] = static_cast<uint8_t>(reg & 0xFF);
    out[4] = 0x00;
    out[5] = 0x01;
    const uint16_t crc = crc16(out, 6);
    out[6] = static_cast<uint8_t>(crc & 0xFF);
    out[7] = static_cast<uint8_t>(crc >> 8);
  }

  enum class Parse : uint8_t
  {
    INCOMPLETE, // keep reading
    OK,         // `value` holds the register
    BAD_CRC,    // a frame of the right shape whose CRC does not match
    EXCEPTION,  // the sensor answered with a Modbus exception (fn | 0x80)
  };

  /**
   * Looks for the answer to a one-register read from `address` in the bytes
   * received so far. Leading bytes that cannot start that answer (line noise,
   * a stale byte from an earlier exchange) are skipped, and `consumed` says how
   * many bytes the caller may drop. A frame with a bad CRC is reported, never
   * returned as a value.
   */
  inline Parse parseReadReply(const uint8_t *buf, size_t len, uint8_t address,
                              uint16_t &value, size_t &consumed)
  {
    consumed = 0;
    for (size_t start = 0; start < len; start++)
    {
      const uint8_t *f = buf + start;
      const size_t avail = len - start;
      if (f[0] != address)
        continue;
      if (avail < 2)
        return Parse::INCOMPLETE;
      if (f[1] == (kReadHolding | 0x80))
      {
        // Exception answer: address, fn|0x80, code, CRC (5 bytes).
        if (avail < 5)
          return Parse::INCOMPLETE;
        consumed = start + 5;
        if (crc16(f, 3) == static_cast<uint16_t>(f[3] | (f[4] << 8)))
          return Parse::EXCEPTION;
        return Parse::BAD_CRC;
      }
      if (f[1] != kReadHolding)
        continue;
      if (avail < 3)
        return Parse::INCOMPLETE;
      if (f[2] != 2)
        continue; // byte count must be 2 for one register
      if (avail < kReplyLen)
        return Parse::INCOMPLETE;
      consumed = start + kReplyLen;
      if (crc16(f, 5) != static_cast<uint16_t>(f[5] | (f[6] << 8)))
        return Parse::BAD_CRC;
      value = static_cast<uint16_t>((f[3] << 8) | f[4]);
      return Parse::OK;
    }
    consumed = len; // nothing here can start an answer
    return Parse::INCOMPLETE;
  }

  /** True when a distance register value is a real measurement. */
  inline bool validDistance(uint16_t mm) { return mm <= kMaxDistanceMm; }
} // namespace sen0676
