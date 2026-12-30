#pragma once
// Samsung NASA control: builds the requests a controller sends to an indoor unit,
// and keeps what each indoor unit says about itself. Pure C++11 so the host tests
// build it. Frame layout and values follow the MIT licensed
// esphome_samsung_hvac_bus project (originally by lanwin).

#include "SamsungNasa.h"
#include <string.h>

namespace nasa
{

constexpr uint8_t kClassOutdoor = 0x10;
constexpr uint8_t kClassIndoor = 0x20;
constexpr uint8_t kClassController = 0x80; // the address a third party controller uses
constexpr uint8_t kUnassigned = 0xFF;      // a channel or address nobody has: «everyone», or a unit not numbered yet

/** An indoor unit that can be shown and commanded. 20.FF.FF is what the bus calls a unit before
 *  it has a number, and what a message to all of them carries: kept as one, it was an «AC 256»
 *  that never said anything and could not be removed. */
inline bool isIndoorUnit(const Address &a)
{
  return a.cls == kClassIndoor && a.channel != kUnassigned && a.addr != kUnassigned;
}

constexpr uint8_t kDataRequest = 3;
constexpr uint8_t kDataAck = 6;

constexpr uint16_t kMsgPower = 0x4000;
constexpr uint16_t kMsgMode = 0x4001;
constexpr uint16_t kMsgFan = 0x4006;
constexpr uint16_t kMsgSwingV = 0x4011; // the louvers move up and down
constexpr uint16_t kMsgSwingH = 0x407E; // and from side to side
constexpr uint16_t kMsgTarget = 0x4201; // x0.1 C
constexpr uint16_t kMsgRoom = 0x4203;   // x0.1 C
constexpr uint16_t kMsgOutdoorPower = 0x8413;  // W
constexpr uint16_t kMsgOutdoorEnergy = 0x8414; // Wh, running total

constexpr int kMinTarget = 160;
constexpr int kMaxTarget = 300;
constexpr size_t kMaxRequestMessages = 6; // power, mode, target, fan, both swings
constexpr size_t kMaxRequest = 16 + kMaxRequestMessages * 4;

struct Command
{
  uint16_t number = 0;
  int16_t value = 0;
};

inline Address controllerAddress()
{
  Address a;
  a.cls = kClassController;
  a.channel = 0xFF;
  a.addr = 0;
  return a;
}

/** Writes one request packet. Returns its length, or 0 when it cannot be built. */
inline size_t buildRequest(uint8_t *out, size_t cap, const Address &to, uint8_t packetNumber,
                           const Command *commands, size_t count)
{
  if (count == 0 || count > kMaxRequestMessages || cap < kMaxRequest)
    return 0;
  const Address from = controllerAddress();
  size_t i = 0;
  out[i++] = kStart;
  i += 2; // size, filled below
  out[i++] = from.cls;
  out[i++] = from.channel;
  out[i++] = from.addr;
  out[i++] = to.cls;
  out[i++] = to.channel;
  out[i++] = to.addr;
  out[i++] = 0xC0;                       // packet information, protocol version 2, no retry
  out[i++] = (1 << 4) | kDataRequest;    // normal packet, request
  out[i++] = packetNumber;
  out[i++] = static_cast<uint8_t>(count);
  for (size_t n = 0; n < count; n++)
  {
    const MessageKind kind = kindOf(commands[n].number);
    if (kind != MessageKind::ENUM && kind != MessageKind::VARIABLE)
      return 0;
    out[i++] = static_cast<uint8_t>(commands[n].number >> 8);
    out[i++] = static_cast<uint8_t>(commands[n].number & 0xFF);
    if (kind == MessageKind::VARIABLE)
      out[i++] = static_cast<uint8_t>((commands[n].value >> 8) & 0xFF);
    out[i++] = static_cast<uint8_t>(commands[n].value & 0xFF);
  }
  const uint16_t crc = crc16(out + 3, i - 3);
  out[i++] = static_cast<uint8_t>(crc >> 8);
  out[i++] = static_cast<uint8_t>(crc & 0xFF);
  out[i++] = kEnd;
  const size_t size = i - 2;
  out[1] = static_cast<uint8_t>(size >> 8);
  out[2] = static_cast<uint8_t>(size & 0xFF);
  return i;
}

/** What one indoor unit last said. -1 / kUnknownTemp until it has said it. */
constexpr int16_t kUnknownTemp = -32000;

/** What the outdoor unit says the whole system draws; the bus has no figure per indoor unit. */
struct Meter
{
  int32_t power = -1;  // W, -1 until heard
  int32_t energy = -1; // Wh since the unit's counter started, -1 until heard

  void apply(uint16_t number, int32_t value)
  {
    if (value < 0)
      return;
    if (number == kMsgOutdoorPower)
      power = value;
    else if (number == kMsgOutdoorEnergy)
      energy = value;
  }
};

struct Climate
{
  int8_t power = -1;
  int8_t mode = -1;
  int8_t fan = -1;
  int8_t swingV = -1;
  int8_t swingH = -1;
  int16_t target = kUnknownTemp; // x0.1 C
  int16_t room = kUnknownTemp;   // x0.1 C

  /** True when the message changed what is known. */
  bool apply(uint16_t number, int32_t value)
  {
    switch (number)
    {
    case kMsgPower: return set(power, static_cast<int8_t>(value != 0));
    case kMsgMode: return value >= 0 && value <= 127 && set(mode, static_cast<int8_t>(value));
    case kMsgFan: return value >= 0 && value <= 127 && set(fan, static_cast<int8_t>(value));
    case kMsgSwingV: return set(swingV, static_cast<int8_t>(value == 1));
    case kMsgSwingH: return set(swingH, static_cast<int8_t>(value == 1));
    case kMsgTarget: return set(target, static_cast<int16_t>(value));
    case kMsgRoom: return set(room, static_cast<int16_t>(value));
    default: return false;
    }
  }

  /** Enough to show the unit as a thermostat. */
  bool known() const { return power >= 0 && mode >= 0; }

  /** 0 still, 1 up and down, 2 side to side, 3 both; -1 when the unit says nothing about it. */
  int swing() const { return swingV < 0 && swingH < 0 ? -1 : (swingV == 1 ? 1 : 0) | (swingH == 1 ? 2 : 0); }

private:
  template <typename T> static bool set(T &field, T value)
  {
    if (field == value)
      return false;
    field = value;
    return true;
  }
};

// Home Assistant's names, in the order of the values on the bus.
inline const char *modeName(int mode)
{
  static const char *const names[] = {"auto", "cool", "dry", "fan_only", "heat"};
  return mode >= 0 && mode <= 4 ? names[mode] : "auto";
}

inline const char *fanName(int fan)
{
  static const char *const names[] = {"auto", "low", "medium", "high", "turbo"};
  return fan >= 0 && fan <= 4 ? names[fan] : "auto";
}

inline const char *swingName(int swing)
{
  static const char *const names[] = {"off", "vertical", "horizontal", "both"};
  return swing >= 0 && swing <= 3 ? names[swing] : "off";
}

/** Both directions in one request; a unit without one of them ignores it. */
inline size_t swingCommands(const char *name, Command *out)
{
  for (int s = 0; s <= 3; s++)
    if (strcmp(name, swingName(s)) == 0)
    {
      out[0].number = kMsgSwingV;
      out[0].value = static_cast<int16_t>(s & 1);
      out[1].number = kMsgSwingH;
      out[1].value = static_cast<int16_t>(s >> 1);
      return 2;
    }
  return 0;
}

/** "off" or a mode name to commands. Returns how many were written (0: unknown name). */
inline size_t modeCommands(const char *name, Command *out)
{
  if (strcmp(name, "off") == 0)
  {
    out[0].number = kMsgPower;
    out[0].value = 0;
    return 1;
  }
  if (strcmp(name, "on") == 0) // back on in the mode it was left in
  {
    out[0].number = kMsgPower;
    out[0].value = 1;
    return 1;
  }
  for (int m = 0; m <= 4; m++)
    if (strcmp(name, modeName(m)) == 0)
    {
      out[0].number = kMsgPower;
      out[0].value = 1;
      out[1].number = kMsgMode;
      out[1].value = static_cast<int16_t>(m);
      return 2;
    }
  return 0;
}

inline size_t fanCommands(const char *name, Command *out)
{
  for (int f = 0; f <= 4; f++)
    if (strcmp(name, fanName(f)) == 0)
    {
      out[0].number = kMsgFan;
      out[0].value = static_cast<int16_t>(f);
      return 1;
    }
  return 0;
}

/** Degrees to a command; refused outside what the units accept. */
inline size_t targetCommands(float degrees, Command *out)
{
  if (!(degrees >= kMinTarget / 10.0f && degrees <= kMaxTarget / 10.0f))
    return 0;
  out[0].number = kMsgTarget;
  out[0].value = static_cast<int16_t>(degrees * 10.0f + 0.5f);
  return 1;
}

} // namespace nasa
