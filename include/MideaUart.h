#pragma once
/*
 * Midea UART protocol: what a Midea-built split (Midea, Junkers/Bosch Climate and
 * others) speaks on the plug of its Wi-Fi module. 9600 8N1, 5 V levels.
 *
 *   AA | length | AC | length^AC | 0 0 0 0 | protocol | type | payload | CRC8 | sum
 *
 * length counts everything but the AA; the sum makes all bytes after the AA add up
 * to zero. The module asks and the unit answers: nothing is heard without asking.
 * Pure code, no Arduino: tools/test_midea_uart.cpp runs it on the host.
 *
 * Written from the protocol as documented by dudanov/MideaUART,
 * pirsasha/esp32-midea-ac (Apache-2.0) and mill1000/midea-msmart (MIT).
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace midea
{
constexpr uint8_t kStart = 0xAA;
constexpr uint8_t kAirConditioner = 0xAC;
constexpr size_t kHeader = 10;
constexpr size_t kMaxFrame = 128;
constexpr int16_t kUnknownTemp = INT16_MIN;
constexpr int kMinTarget = 170; // tenths of a degree
constexpr int kMaxTarget = 300;

enum FrameType : uint8_t
{
  kTypeControl = 0x02,
  kTypeQuery = 0x03,
  kTypeNotify = 0x05, // the unit says something changed (its remote, for one)
  kTypeNetwork = 0x0D,
  kTypeNetworkQuery = 0x63,
};

inline uint8_t crc8(const uint8_t *data, size_t len)
{
  uint8_t crc = 0;
  for (size_t i = 0; i < len; i++)
  {
    crc ^= data[i];
    for (int b = 0; b < 8; b++)
      crc = (crc & 1) ? (crc >> 1) ^ 0x8C : crc >> 1;
  }
  return crc;
}

/** The byte that makes everything after the start byte add up to zero. */
inline uint8_t checksum(const uint8_t *data, size_t len)
{
  uint8_t sum = 0;
  for (size_t i = 0; i < len; i++)
    sum = static_cast<uint8_t>(sum - data[i]);
  return sum;
}

/** Wraps a payload (without its CRC). 0 when it does not fit. */
inline size_t buildFrame(uint8_t *out, size_t cap, uint8_t protocol, uint8_t type, const uint8_t *payload, size_t len)
{
  const size_t total = kHeader + len + 2;
  if (total > cap || total > kMaxFrame)
    return 0;
  memset(out, 0, kHeader);
  out[0] = kStart;
  out[1] = static_cast<uint8_t>(total - 1);
  out[2] = kAirConditioner;
  out[3] = out[1] ^ out[2];
  out[8] = protocol;
  out[9] = type;
  memcpy(out + kHeader, payload, len);
  out[kHeader + len] = crc8(payload, len);
  out[total - 1] = checksum(out + 1, total - 2);
  return total;
}

/** Cuts the byte stream into frames whose sum is right. */
class Framer
{
public:
  /** True when `b` completed a frame: data()/size() hold it until the next push. */
  bool push(uint8_t b)
  {
    if (done_)
    {
      done_ = false;
      len_ = 0;
    }
    buf_[len_++] = b;
    return resync();
  }

  /** The line went quiet in the middle of a frame: what is held is not one. */
  void quiet()
  {
    if (!done_ && len_)
    {
      dropped_ += len_;
      len_ = 0;
    }
  }

  const uint8_t *data() const { return buf_; }
  size_t size() const { return len_; }
  uint8_t type() const { return buf_[9]; }
  uint8_t protocol() const { return buf_[8]; }
  const uint8_t *payload() const { return buf_ + kHeader; }
  size_t payloadSize() const { return len_ - kHeader - 2; }
  /** Some units put another byte where the CRC goes; the sum is what counts. */
  bool crcOk() const { return crc8(payload(), payloadSize()) == buf_[len_ - 2]; }
  uint32_t dropped() const { return dropped_; }
  uint32_t badSums() const { return badSums_; }

private:
  void drop(size_t n)
  {
    dropped_ += n;
    len_ -= n;
    memmove(buf_, buf_ + n, len_);
  }

  bool resync()
  {
    for (;;)
    {
      size_t skip = 0;
      while (skip < len_ && buf_[skip] != kStart)
        skip++;
      if (skip)
        drop(skip);
      if (len_ < 3)
        return false;
      const size_t total = static_cast<size_t>(buf_[1]) + 1;
      if (total < kHeader + 3 || total > kMaxFrame || buf_[2] != kAirConditioner)
      {
        drop(1); // not a start: the real one may be further in
        continue;
      }
      if (len_ < total)
        return false;
      if (checksum(buf_ + 1, total - 1) != 0)
      {
        badSums_++;
        drop(1);
        continue;
      }
      done_ = true;
      return true;
    }
  }

  uint8_t buf_[kMaxFrame + 1];
  size_t len_ = 0;
  bool done_ = false;
  uint32_t dropped_ = 0;
  uint32_t badSums_ = 0;
};

// ---- what the unit says ----

constexpr const char *kModes[] = {"off", "auto", "cool", "dry", "heat", "fan_only"};
constexpr uint8_t kModeCount = 6;

inline const char *modeName(uint8_t mode) { return mode >= 1 && mode < kModeCount ? kModes[mode] : "auto"; }

/** 1-5 for a mode, 0 for "off", -1 for anything else. */
inline int modeValue(const char *name)
{
  for (int i = 0; i < kModeCount; i++)
    if (name && strcmp(name, kModes[i]) == 0)
      return i;
  return -1;
}

struct Fan
{
  const char *name;
  uint8_t value;
};
constexpr Fan kFans[] = {{"auto", 102}, {"silent", 20}, {"low", 40}, {"medium", 60}, {"high", 80}, {"turbo", 100}};
constexpr size_t kFanCount = sizeof(kFans) / sizeof(kFans[0]);

/** Units report the speed in per cent and not all use the same steps (30 for low,
 *  50 for medium): the nearest name. */
inline const char *fanName(uint8_t v)
{
  return v > 100 ? "auto" : v >= 90 ? "turbo" : v >= 70 ? "high" : v >= 50 ? "medium" : v >= 30 ? "low" : "silent";
}

/** The value to send, 0 for an unknown name. */
inline uint8_t fanValue(const char *name)
{
  for (size_t i = 0; i < kFanCount; i++)
    if (name && strcmp(name, kFans[i].name) == 0)
      return kFans[i].value;
  return 0;
}

/** The louvers: the low four bits of byte 7, up and down in the high pair, sideways in the low. */
inline const char *swingName(uint8_t v)
{
  const bool vertical = v & 0x0C, horizontal = v & 0x03;
  return vertical && horizontal ? "both" : vertical ? "vertical" : horizontal ? "horizontal" : "off";
}

/** The value to send, -1 for an unknown name. */
inline int8_t swingValue(const char *name)
{
  static const struct
  {
    const char *name;
    int8_t value;
  } all[] = {{"off", 0x00}, {"vertical", 0x0C}, {"horizontal", 0x03}, {"both", 0x0F}};
  for (const auto &s : all)
    if (name && strcmp(name, s.name) == 0)
      return s.value;
  return -1;
}

struct Status
{
  bool known = false;
  bool power = false;
  uint8_t mode = 1;
  uint8_t fan = 102;
  uint8_t swing = 0;
  int16_t target = kUnknownTemp; // tenths of a degree
  int16_t indoor = kUnknownTemp;
  int16_t outdoor = kUnknownTemp;
  bool eco = false;
  bool turbo = false;
  bool sleep = false;
  bool frostGuard = false;
  uint8_t raw[10] = {}; // payload bytes 1-10, which a command sends back changed

  bool sameAs(const Status &o) const
  {
    return known == o.known && power == o.power && mode == o.mode && fan == o.fan && swing == o.swing && target == o.target &&
           indoor == o.indoor && outdoor == o.outdoor;
  }
};

/** Half degrees from -25 C, and a decimal digit some units add. 0 and FF: no sensor. */
inline int16_t temperature(uint8_t halves, uint8_t tenths, bool fahrenheit)
{
  if (halves == 0x00 || halves == 0xFF)
    return kUnknownTemp;
  const int v = static_cast<int>(halves) - 50;
  if (!fahrenheit && tenths > 0 && tenths <= 9)
    return static_cast<int16_t>((v / 2) * 10 + (v >= 0 ? tenths : -static_cast<int>(tenths)));
  return static_cast<int16_t>(v * 5);
}

/** Reads a C0 status payload. False, and `out` untouched, when it is not one. */
inline bool parseStatus(const uint8_t *p, size_t len, Status &out)
{
  if (len < 13 || p[0] != 0xC0)
    return false;
  Status s;
  s.known = true;
  s.power = p[1] & 0x01;
  s.mode = p[2] >> 5;
  if (s.mode < 1 || s.mode >= kModeCount)
    s.mode = 1;
  s.fan = p[3] & 0x7F;
  s.swing = p[7] & 0x0F;
  // Newer units give the whole range in byte 13; the four bits of byte 2 start at 16.
  int whole = (p[2] & 0x0F) + 16;
  if (len > 13 && (p[13] & 0x1F))
    whole = (p[13] & 0x1F) + 12;
  s.target = static_cast<int16_t>(whole * 10 + ((p[2] & 0x10) ? 5 : 0));
  const bool fahrenheit = p[10] & 0x04;
  const uint8_t tenths = len > 15 ? p[15] : 0;
  s.indoor = temperature(p[11], tenths & 0x0F, fahrenheit);
  s.outdoor = temperature(p[12], tenths >> 4, fahrenheit);
  s.eco = p[9] & 0x10;
  s.turbo = (p[8] & 0x20) || (p[10] & 0x02);
  s.sleep = p[10] & 0x01;
  s.frostGuard = len > 21 && (p[21] & 0x80);
  memcpy(s.raw, p + 1, sizeof(s.raw));
  out = s;
  return true;
}

// ---- what is asked of it ----

/** What to change; whatever is not set stays as the unit last reported it. */
struct Change
{
  int8_t mode = -1; // 0 off, 1-5 a mode, 6 on in the mode it had
  int16_t target = kUnknownTemp;
  uint8_t fan = 0;
  int8_t swing = -1; // the four bits to send

  bool any() const { return mode >= 0 || target != kUnknownTemp || fan != 0 || swing >= 0; }
  /** A later change wins, field by field. */
  void merge(const Change &c)
  {
    if (c.mode >= 0)
      mode = c.mode;
    if (c.target != kUnknownTemp)
      target = c.target;
    if (c.fan)
      fan = c.fan;
    if (c.swing >= 0)
      swing = c.swing;
  }
};
constexpr int8_t kOnAsBefore = 6;

/** Rounds to the half degree the unit takes. False when out of range. */
inline bool setTarget(Change &c, float degrees)
{
  if (!(degrees >= kMinTarget / 10.0f && degrees <= kMaxTarget / 10.0f))
    return false;
  c.target = static_cast<int16_t>(static_cast<int>(degrees * 2.0f + 0.5f) * 5);
  return true;
}

constexpr size_t kControlSize = 24;

/** The payload of a command: the unit's own last status with the change on top. */
inline void controlPayload(uint8_t (&p)[kControlSize], const Status &now, const Change &c, bool beep)
{
  memset(p, 0, sizeof(p));
  p[0] = 0x40;
  memcpy(p + 1, now.raw, sizeof(now.raw));

  bool power = now.power;
  uint8_t mode = now.mode;
  if (c.mode == 0)
    power = false;
  else if (c.mode == kOnAsBefore)
    power = true;
  else if (c.mode > 0)
  {
    power = true;
    mode = static_cast<uint8_t>(c.mode);
  }
  // Eco, turbo, sleep and frost guard belong to a mode, and they rule the fan:
  // a new mode or a chosen fan speed ends them.
  const bool keep = power && mode == now.mode && c.fan == 0;

  p[1] = static_cast<uint8_t>((p[1] & ~0x41) | 0x02 | (power ? 0x01 : 0) | (beep ? 0x40 : 0));
  const int16_t target = c.target != kUnknownTemp ? c.target : now.target;
  const int whole = target / 10;
  const int nibble = whole - 16;
  p[2] = static_cast<uint8_t>((mode << 5) | (target % 10 ? 0x10 : 0) | (nibble < 1 || nibble > 14 ? 1 : nibble));
  p[18] = static_cast<uint8_t>(whole - 12);
  if (mode == 1)
    p[3] = 102; // the automatic mode chooses its own fan
  else if (c.fan)
    p[3] = c.fan;
  p[7] = static_cast<uint8_t>(0x30 | (c.swing >= 0 ? c.swing : p[7] & 0x0F)); // unasked, the swing stays as it was
  p[8] = static_cast<uint8_t>((p[8] & ~0x20) | (keep && now.turbo ? 0x20 : 0));
  p[9] = static_cast<uint8_t>((p[9] & ~0x90) | (keep && now.eco ? 0x80 : 0));
  p[10] = static_cast<uint8_t>((p[10] & ~0x03) | (keep && now.turbo ? 0x02 : 0) | (keep && now.sleep ? 0x01 : 0));
  p[21] = keep && now.frostGuard ? 0x80 : 0;
}

constexpr size_t kQuerySize = 22;

inline void queryPayload(uint8_t (&p)[kQuerySize], uint8_t id)
{
  static const uint8_t body[] = {0x41, 0x81, 0x00, 0xFF, 0x03, 0xFF, 0x00, 0x02};
  memset(p, 0, sizeof(p));
  memcpy(p, body, sizeof(body));
  p[20] = 0x03;
  p[21] = id;
}

constexpr size_t kNetworkSize = 20;

/** Tells the unit its module is on the network: some answer nothing before it, and
 *  it lights the Wi-Fi sign. `bars` 1-4; the address goes last byte first. */
inline void networkPayload(uint8_t (&p)[kNetworkSize], bool connected, uint8_t bars, const uint8_t (&ip)[4])
{
  memset(p, 0, sizeof(p));
  p[0] = 0x01;
  p[1] = 0x01;
  p[2] = bars;
  for (int i = 0; i < 4; i++)
    p[3 + i] = ip[3 - i];
  p[7] = 0xFF;
  p[8] = connected ? 0x00 : 0x01;
}
} // namespace midea
