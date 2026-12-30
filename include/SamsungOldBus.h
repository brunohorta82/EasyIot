#pragma once
/*
 * The older Samsung F1/F2 protocol ("non-NASA"), spoken by units from before
 * NASA. Pure: no Arduino, tested on the host. The commands are in
 * SamsungOldControl.h.
 *
 * Every message has 14 bytes at 9600 8E1: 0x32, source, destination, command,
 * eight data bytes, the XOR of bytes 1 to 11, 0x34. Seen addresses: 0xC8 the
 * outdoor unit, 0x00 up the indoor units.
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace samsungold
{
constexpr size_t kFrame = 14;
constexpr size_t kData = 8;
constexpr uint8_t kStart = 0x32;
constexpr uint8_t kEnd = 0x34;
constexpr uint8_t kOutdoor = 0xC8;
constexpr uint8_t kCommandState = 0x20; // an indoor unit's state, about every second
constexpr uint8_t kCommandTemps = 0x2F; // its temperatures, in tenths
constexpr uint8_t kCommandEnergy = 0xC5; // single splits count here; others send zeros
constexpr uint8_t kCommandDrive = 0xF3; // the outdoor unit's compressor drive
constexpr int kNoTemp = -32000;

struct Frame
{
  uint8_t source = 0;
  uint8_t destination = 0;
  uint8_t command = 0;
  uint8_t data[kData] = {};
};

/** Finds the messages in the stream, whatever comes between them. */
class Framer
{
public:
  /** True when this byte completes a message whose checksum is right. */
  bool push(uint8_t byte, Frame &out)
  {
    memmove(buf_, buf_ + 1, kFrame - 1);
    buf_[kFrame - 1] = byte;
    if (len_ < kFrame)
      len_++;
    if (len_ < kFrame || buf_[0] != kStart || buf_[kFrame - 1] != kEnd)
      return false;
    uint8_t sum = 0;
    for (size_t i = 1; i <= 11; i++)
      sum ^= buf_[i];
    if (sum != buf_[12])
      return false;
    out.source = buf_[1];
    out.destination = buf_[2];
    out.command = buf_[3];
    memcpy(out.data, buf_ + 4, kData);
    len_ = 0;
    return true;
  }

  void reset() { len_ = 0; }

private:
  uint8_t buf_[kFrame] = {};
  size_t len_ = 0;
};

inline bool isIndoor(uint8_t address) { return address < 0x40; }

/** What an indoor unit says in its state message. */
struct State
{
  int target = kNoTemp; // C; a unit that is off may send none (0x37)
  int room = 0;         // C
  bool on = false;
  uint8_t mode = 0; // as sent
  uint8_t fan = 0;  // as sent
  uint8_t swing = 0; // as sent
};

inline bool state(const Frame &f, State &out)
{
  if (f.command != kCommandState || !isIndoor(f.source))
    return false;
  const int target = static_cast<int>(f.data[0]) - 55;
  out.target = target >= 8 && target <= 35 ? target : kNoTemp;
  out.room = static_cast<int>(f.data[1]) - 55;
  out.on = (f.data[4] & 0x80) != 0;
  out.mode = f.data[4] & 0x3F;
  out.fan = f.data[3] & 0x07;
  out.swing = f.data[3] >> 3;
  return true;
}

/** The mode in NASA's numbers (auto, cool, dry, fan, heat), -1 when it is none of them. */
inline int nasaMode(uint8_t mode)
{
  switch (mode)
  {
  case 0x01: return 4;
  case 0x02: return 1;
  case 0x04: return 2;
  case 0x08: return 3;
  case 0x21: // auto, heating now
  case 0x22: return 0;
  default: return -1;
  }
}

/** The fan in NASA's numbers (auto, low, medium, high, turbo), -1 when it is none of them. */
inline int nasaFan(uint8_t fan)
{
  switch (fan)
  {
  case 0: return 0;
  case 2: return 1;
  case 4: return 2;
  case 5: return 3;
  case 7: return 4;
  default: return -1;
  }
}

/** 0 still, 1 up and down, 2 side to side, 3 both; -1 when it is none of them (a unit that is off). */
inline int nasaSwing(uint8_t swing)
{
  switch (swing)
  {
  case 0x1F: return 0;
  case 0x1A: return 1;
  case 0x1B: return 2;
  case 0x1C: return 3;
  default: return -1;
  }
}

/** The room's temperature in tenths of a degree, from an indoor unit's temperatures. */
inline bool roomTenths(const Frame &f, int &tenths)
{
  if (f.command != kCommandTemps || !isIndoor(f.source))
    return false;
  const int16_t v = static_cast<int16_t>((f.data[2] << 8) | f.data[3]);
  if (v < -400 || v > 1000)
    return false;
  tenths = v;
  return true;
}

/** Tenths of an ampere the outdoor unit draws from the mains. */
inline bool mainsCurrent(const Frame &f, int &tenths)
{
  if (f.command != kCommandDrive || f.source != kOutdoor)
    return false;
  tenths = f.data[4];
  return true;
}

/** Tenths of a kWh used since the unit was turned on; it goes back to zero when turned off. */
inline bool energySinceOn(const Frame &f, int &tenths)
{
  if (f.command != kCommandEnergy || f.source != kOutdoor)
    return false;
  tenths = f.data[2];
  return true;
}
} // namespace samsungold
