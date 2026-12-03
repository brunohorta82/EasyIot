#pragma once
// Hi-Link HLK-LD2412, a 24 GHz presence radar. It reports by itself over UART
// (115200 8N1) in frames of the same family as the LD2410's:
//
//   F4 F3 F2 F1 | length (2, LE) | payload | F8 F7 F6 F5
//   payload: type (0x02 normal, 0x01 engineering) | 0xAA | target state |
//            moving distance (2, LE, cm) | moving energy | still distance
//            (2, LE, cm) | still energy | ... | 0x55 | 0x00
//
// Only the fields up to the still energy are read. What follows differs between
// firmware revisions and between normal and engineering mode (a detection
// distance, per-gate energies, a light level), so the parser goes by the length
// the frame declares rather than by a fixed size, and checks the two tail bytes
// where that length says they are.
//
// Pure: bytes in, a report out. The host test is tools/test_ld2412.cpp.
#include <stddef.h>
#include <stdint.h>

namespace ld2412
{
  /** One report. Distances in centimetres, energies 0-100. */
  struct Report
  {
    bool moving = false;
    bool still = false;
    uint16_t movingDistance = 0;
    uint8_t movingEnergy = 0;
    uint16_t stillDistance = 0;
    uint8_t stillEnergy = 0;
  };

  class Parser
  {
  public:
    /** Feed one byte from the UART. True when it completed a valid report,
     *  which is then in report(). Garbage and broken frames are skipped. */
    bool feed(uint8_t byte)
    {
      switch (stage)
      {
      case Stage::HEADER:
        if (byte == headerByte(matched))
        {
          if (++matched == 4)
          {
            stage = Stage::LENGTH;
            matched = 0;
          }
        }
        else
        {
          matched = byte == headerByte(0) ? 1 : 0;
        }
        return false;
      case Stage::LENGTH:
        if (matched++ == 0)
        {
          length = byte;
          return false;
        }
        length |= static_cast<uint16_t>(byte) << 8;
        matched = 0;
        // Up to the still energy, plus the two tail bytes.
        if (length < MIN_PAYLOAD || length > MAX_PAYLOAD)
        {
          stage = Stage::HEADER;
          return false;
        }
        received = 0;
        stage = Stage::PAYLOAD;
        return false;
      case Stage::PAYLOAD:
        payload[received++] = byte;
        if (received == length)
          stage = Stage::FOOTER;
        return false;
      case Stage::FOOTER:
        if (byte != footerByte(matched))
        {
          stage = Stage::HEADER;
          matched = byte == headerByte(0) ? 1 : 0;
          return false;
        }
        if (++matched < 4)
          return false;
        stage = Stage::HEADER;
        matched = 0;
        return decode();
      }
      return false;
    }

    const Report &report() const { return last; }

  private:
    enum class Stage : uint8_t
    {
      HEADER,
      LENGTH,
      PAYLOAD,
      FOOTER
    };
    static constexpr uint16_t MIN_PAYLOAD = 11;
    /** An engineering frame is under fifty bytes; anything longer is noise that
     *  happened to look like a header. */
    static constexpr uint16_t MAX_PAYLOAD = 64;

    static uint8_t headerByte(uint8_t i) { return static_cast<uint8_t>(0xF4 - i); }
    static uint8_t footerByte(uint8_t i) { return static_cast<uint8_t>(0xF8 - i); }

    bool decode()
    {
      if ((payload[0] != 0x02 && payload[0] != 0x01) || payload[1] != 0xAA)
        return false;
      if (payload[length - 2] != 0x55 || payload[length - 1] != 0x00)
        return false;
      const uint8_t state = payload[2];
      last.moving = (state & 0x01) != 0;
      last.still = (state & 0x02) != 0;
      last.movingDistance = static_cast<uint16_t>(payload[3] | (payload[4] << 8));
      last.movingEnergy = payload[5];
      last.stillDistance = static_cast<uint16_t>(payload[6] | (payload[7] << 8));
      last.stillEnergy = payload[8];
      return true;
    }

    Stage stage = Stage::HEADER;
    uint8_t matched = 0;
    uint16_t length = 0;
    uint16_t received = 0;
    uint8_t payload[MAX_PAYLOAD] = {0};
    Report last;
  };
} // namespace ld2412
