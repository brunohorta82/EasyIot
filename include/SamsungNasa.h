#pragma once
// Samsung NASA: the protocol Samsung air conditioners speak on the indoor/outdoor
// bus (F1/F2, RS485, 9600 baud, 8E1). Pure C++11 so the host tests build it.
//
// A packet:
//   0x32 | size (2, big-endian) | source (3) | destination (3) | info | type |
//   packet number | message count | messages... | CRC-16 (2) | 0x34
// size counts every byte but the start and end markers, so a packet is size + 2
// bytes long. The CRC is CRC-16/XMODEM over the bytes from the source address
// to the last message byte. An address is class, channel, address.
//
// A message is its number (2 bytes, big-endian) and a value whose size the
// number itself gives (bits 9-10): 1 byte (an enum), 2 bytes (a variable),
// 4 bytes (a long variable) or a structure that fills the rest of the packet
// (only when the packet carries a single message).
//
// This file parses packets. Building a request to send is
// include/SamsungNasaControl.h.

#include <stddef.h>
#include <stdint.h>

namespace nasa
{

constexpr uint8_t kStart = 0x32;
constexpr uint8_t kEnd = 0x34;
// The smallest packet: header (13 bytes), no message, CRC and end marker.
constexpr size_t kMinPacket = 16;
// Larger than any packet seen on a bus; anything bigger is noise.
constexpr size_t kMaxPacket = 512;
constexpr size_t kMaxMessages = 40;

inline uint16_t crc16(const uint8_t *data, size_t len)
{
  // CRC-16/XMODEM: polynomial 0x1021, initial value 0, no reflection.
  uint16_t crc = 0;
  for (size_t i = 0; i < len; i++)
  {
    crc ^= static_cast<uint16_t>(data[i]) << 8;
    for (int b = 0; b < 8; b++)
      crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021) : static_cast<uint16_t>(crc << 1);
  }
  return crc;
}

struct Address
{
  uint8_t cls = 0;
  uint8_t channel = 0;
  uint8_t addr = 0;
};

inline bool sameAddress(const Address &a, const Address &b)
{
  return a.cls == b.cls && a.channel == b.channel && a.addr == b.addr;
}

enum class MessageKind : uint8_t
{
  ENUM = 0,
  VARIABLE = 1,
  LONG_VARIABLE = 2,
  STRUCTURE = 3
};

inline MessageKind kindOf(uint16_t number) { return static_cast<MessageKind>((number >> 9) & 0x3); }

struct Message
{
  uint16_t number = 0;
  MessageKind kind = MessageKind::ENUM;
  uint8_t size = 0;   // bytes of the value
  int32_t value = 0;  // 0 for a structure
};

struct Packet
{
  Address source;
  Address destination;
  uint8_t info = 0;          // packet information, protocol version, retry count
  uint8_t packetType = 0;    // high nibble of the type byte
  uint8_t dataType = 0;      // low nibble of the type byte
  uint8_t packetNumber = 0;
  uint8_t declaredCount = 0; // what the packet says it carries
  uint8_t count = 0;         // what was kept (at most kMaxMessages)
  Message messages[kMaxMessages];
};

enum class Parse : uint8_t
{
  OK,
  TOO_SHORT,
  BAD_START,
  BAD_SIZE,
  BAD_END,
  BAD_CRC,
  BAD_MESSAGES
};

inline const char *parseName(Parse p)
{
  switch (p)
  {
  case Parse::OK: return "ok";
  case Parse::TOO_SHORT: return "curto";
  case Parse::BAD_START: return "inicio";
  case Parse::BAD_SIZE: return "tamanho";
  case Parse::BAD_END: return "fim";
  case Parse::BAD_CRC: return "crc";
  case Parse::BAD_MESSAGES: return "mensagens";
  }
  return "?";
}

/** Reads one whole packet (start marker to end marker). */
inline Parse parse(const uint8_t *data, size_t len, Packet &out)
{
  if (len < kMinPacket)
    return Parse::TOO_SHORT;
  if (data[0] != kStart)
    return Parse::BAD_START;
  const size_t size = (static_cast<size_t>(data[1]) << 8) | data[2];
  if (size + 2 != len)
    return Parse::BAD_SIZE;
  if (data[len - 1] != kEnd)
    return Parse::BAD_END;
  const uint16_t expected = static_cast<uint16_t>((data[len - 3] << 8) | data[len - 2]);
  if (crc16(data + 3, len - 6) != expected)
    return Parse::BAD_CRC;

  out = Packet();
  out.source.cls = data[3];
  out.source.channel = data[4];
  out.source.addr = data[5];
  out.destination.cls = data[6];
  out.destination.channel = data[7];
  out.destination.addr = data[8];
  out.info = data[9];
  out.packetType = data[10] >> 4;
  out.dataType = data[10] & 0x0F;
  out.packetNumber = data[11];
  out.declaredCount = data[12];

  const size_t endOfMessages = len - 3; // first CRC byte
  size_t i = 13;
  for (uint8_t n = 0; n < out.declaredCount; n++)
  {
    if (i + 2 > endOfMessages)
      return Parse::BAD_MESSAGES;
    Message m;
    m.number = static_cast<uint16_t>((data[i] << 8) | data[i + 1]);
    m.kind = kindOf(m.number);
    size_t valueSize;
    switch (m.kind)
    {
    case MessageKind::ENUM: valueSize = 1; break;
    case MessageKind::VARIABLE: valueSize = 2; break;
    case MessageKind::LONG_VARIABLE: valueSize = 4; break;
    default:
      // A structure fills what is left, so it must be the only message.
      if (out.declaredCount != 1)
        return Parse::BAD_MESSAGES;
      valueSize = endOfMessages - (i + 2);
      break;
    }
    if (i + 2 + valueSize > endOfMessages)
      return Parse::BAD_MESSAGES;
    const uint8_t *v = data + i + 2;
    switch (m.kind)
    {
    case MessageKind::ENUM: m.value = v[0]; break;
    case MessageKind::VARIABLE: m.value = static_cast<int16_t>((v[0] << 8) | v[1]); break;
    case MessageKind::LONG_VARIABLE:
      m.value = static_cast<int32_t>((static_cast<uint32_t>(v[0]) << 24) | (static_cast<uint32_t>(v[1]) << 16) |
                                     (static_cast<uint32_t>(v[2]) << 8) | v[3]);
      break;
    default: m.value = 0; break;
    }
    m.size = static_cast<uint8_t>(valueSize > 255 ? 255 : valueSize);
    if (out.count < kMaxMessages)
      out.messages[out.count++] = m;
    i += 2 + valueSize;
  }
  if (i != endOfMessages)
    return Parse::BAD_MESSAGES;
  return Parse::OK;
}

/**
 * Cuts the byte stream of the bus into packets. Bytes go in one at a time; when
 * a candidate packet is complete, ready() is true and packet()/packetLength()
 * give it until the next push(). A candidate that does not parse is dropped and
 * the search goes on from the byte after its start marker, so a 0x32 inside a
 * value never costs the real packet that follows it.
 */
class Framer
{
public:
  /** Returns true when a whole candidate packet (by its size field and end marker) is ready. */
  bool push(uint8_t byte)
  {
    ready_ = false;
    if (len_ >= sizeof(buf_))
      resyncFrom(1);
    buf_[len_++] = byte;
    return scan();
  }

  /** A candidate failed to parse: drop its start marker and look again. Returns true if
   *  another candidate is already complete in what was buffered. */
  bool reject()
  {
    resyncFrom(1);
    return scan();
  }

  /** The candidate was used: forget it. Returns true if another candidate is already
   *  complete in what was buffered. */
  bool accept()
  {
    resyncFrom(packetLen_);
    return scan();
  }

  bool ready() const { return ready_; }
  const uint8_t *packet() const { return buf_; }
  size_t packetLength() const { return packetLen_; }
  uint32_t droppedBytes() const { return dropped_; }

private:
  bool scan()
  {
    for (;;)
    {
      // Drop anything before a start marker.
      size_t s = 0;
      while (s < len_ && buf_[s] != kStart)
        s++;
      if (s > 0)
      {
        dropped_ += static_cast<uint32_t>(s);
        shift(s);
      }
      if (len_ < 3)
        return false;
      const size_t size = (static_cast<size_t>(buf_[1]) << 8) | buf_[2];
      const size_t total = size + 2;
      if (total < kMinPacket || total > kMaxPacket)
      {
        dropped_ += 1;
        shift(1);
        continue;
      }
      if (len_ < total)
        return false;
      if (buf_[total - 1] != kEnd)
      {
        dropped_ += 1;
        shift(1);
        continue;
      }
      packetLen_ = total;
      ready_ = true;
      return true;
    }
  }

  void resyncFrom(size_t n)
  {
    if (n > len_)
      n = len_;
    shift(n);
    packetLen_ = 0;
    ready_ = false;
  }

  void shift(size_t n)
  {
    for (size_t i = n; i < len_; i++)
      buf_[i - n] = buf_[i];
    len_ -= n;
  }

  uint8_t buf_[kMaxPacket * 2];
  size_t len_ = 0;
  size_t packetLen_ = 0;
  bool ready_ = false;
  uint32_t dropped_ = 0;
};

/** What an address class usually is. A hint for the people reading the log, not a decision. */
inline const char *addressClassName(uint8_t cls)
{
  switch (cls)
  {
  case 0x10: return "exterior";
  case 0x20: return "interior";
  case 0x50: return "comando com fio";
  case 0x62: return "kit wi-fi";
  case 0x65: return "controlador central";
  case 0xB0:
  case 0xB1:
  case 0xB2:
  case 0xB3:
  case 0xB4:
  case 0xB7:
  case 0xB8:
  case 0xBF: return "difusao";
  default: return nullptr;
  }
}

/** Message numbers that other projects name. Hints only, still to be confirmed on our units. */
inline const char *messageName(uint16_t number)
{
  switch (number)
  {
  case 0x4000: return "ligado";
  case 0x4001: return "modo";
  case 0x4006: return "ventilacao";
  case 0x4201: return "temperatura pretendida (x0,1 C)";
  case 0x4203: return "temperatura da divisao (x0,1 C)";
  case 0x8204: return "temperatura exterior (x0,1 C)";
  default: return nullptr;
  }
}

} // namespace nasa
