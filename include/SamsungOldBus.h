#pragma once
/*
 * The older Samsung F1/F2 protocol ("non-NASA"), spoken by units from before
 * NASA. Pure: no Arduino, tested on the host. Listening only; nothing here
 * builds a request.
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
  int target = 0;
  int room = 0;
  bool on = false;
  uint8_t mode = 0; // as sent; the names are not confirmed on a real unit yet
};

inline bool state(const Frame &f, State &out)
{
  if (f.command != kCommandState || !isIndoor(f.source))
    return false;
  out.target = static_cast<int>(f.data[0]) - 55;
  out.room = static_cast<int>(f.data[1]) - 55;
  out.on = (f.data[4] & 0x80) != 0;
  out.mode = f.data[4] & 0x7F;
  return true;
}
} // namespace samsungold
