// Compiled only where the Bluetooth driver exists, and on the host for its
// unit test: every other build stays exactly as it was.
#if defined(DEYE_BLE_SUPPORT) || !defined(ARDUINO)
#include "DeyeBleProtocol.h"
#include "SolarmanV5.h" // modbusCrc16, shared with the Wi-Fi driver
#include <stdio.h>
#include <string.h>

namespace deyeble
{
namespace
{
const char kHexDigits[] = "0123456789ABCDEF";

int hexValue(char c)
{
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  return -1;
}

char lower(char c)
{
  return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool isLineEnd(char c)
{
  return c == '\r' || c == '\n';
}

void putHex(char *out, uint8_t value)
{
  out[0] = kHexDigits[value >> 4];
  out[1] = kHexDigits[value & 0x0F];
}

bool containsIgnoringCase(const char *haystack, const char *needle)
{
  const size_t n = strlen(needle);
  if (n == 0)
    return true;
  for (const char *h = haystack; *h; h++)
  {
    size_t i = 0;
    while (i < n && h[i] && lower(h[i]) == lower(needle[i]))
      i++;
    if (i == n)
      return true;
  }
  return false;
}
} // namespace

size_t buildReadCommand(char *out, size_t capacity, uint8_t slaveId,
                        uint16_t start, uint16_t count)
{
  static const char kPrefix[] = "AT+INVDATA=8,";
  const size_t prefixLength = sizeof(kPrefix) - 1;
  const size_t total = prefixLength + 16 + 2;
  if (out == nullptr || capacity < total + 1 || count == 0 ||
      count > kMaxRegistersPerRead)
    return 0;
  uint8_t frame[8] = {slaveId, 0x03, static_cast<uint8_t>(start >> 8),
                      static_cast<uint8_t>(start & 0xFF),
                      static_cast<uint8_t>(count >> 8),
                      static_cast<uint8_t>(count & 0xFF), 0, 0};
  const uint16_t crc = solarman::modbusCrc16(frame, 6);
  frame[6] = crc & 0xFF;
  frame[7] = crc >> 8;
  memcpy(out, kPrefix, prefixLength);
  for (size_t i = 0; i < sizeof(frame); i++)
    putHex(out + prefixLength + 2 * i, frame[i]);
  out[total - 2] = '\r';
  out[total - 1] = '\n';
  out[total] = 0;
  return total;
}

void ReplyAssembler::reset()
{
  textLength_ = 0;
  frameLength_ = 0;
  done_ = ReplyStatus::NEED_MORE;
}

ReplyStatus ReplyAssembler::feed(const uint8_t *data, size_t length)
{
  if (done_ != ReplyStatus::NEED_MORE)
    return done_;
  for (size_t i = 0; i < length; i++)
  {
    if (textLength_ == sizeof(text_))
    {
      done_ = ReplyStatus::TOO_LONG;
      return done_;
    }
    text_[textLength_++] = static_cast<char>(data[i]);
  }
  done_ = scan();
  return done_;
}

ReplyStatus ReplyAssembler::scan()
{
  // Blank lines (a terminator left over from the previous reply) come first.
  size_t pos = 0;
  while (pos < textLength_ && isLineEnd(text_[pos]))
    pos++;
  static const char kOk[] = "+ok=";
  size_t matched = 0;
  while (matched < 4 && pos + matched < textLength_ &&
         lower(text_[pos + matched]) == kOk[matched])
    matched++;
  if (matched < 4)
  {
    if (pos + matched == textLength_)
      return ReplyStatus::NEED_MORE; // a prefix of "+ok=" so far
    // Something else: an error line. Wait for its end, then report it.
    for (size_t i = pos; i < textLength_; i++)
      if (isLineEnd(text_[i]))
        return ReplyStatus::REFUSED;
    return ReplyStatus::NEED_MORE;
  }

  // Decode the hex pairs received so far.
  frameLength_ = 0;
  size_t i = pos + 4;
  while (i + 1 < textLength_ && !isLineEnd(text_[i]))
  {
    const int hi = hexValue(text_[i]);
    const int lo = hexValue(text_[i + 1]);
    if (hi < 0 || lo < 0)
      return isLineEnd(text_[i + 1]) && hi >= 0 ? ReplyStatus::TRUNCATED
                                                : ReplyStatus::BAD_HEX;
    if (frameLength_ == sizeof(frame_))
      return ReplyStatus::TOO_LONG;
    frame_[frameLength_++] = static_cast<uint8_t>((hi << 4) | lo);
    i += 2;
  }
  if (i < textLength_ && !isLineEnd(text_[i]) && hexValue(text_[i]) < 0)
    return ReplyStatus::BAD_HEX;

  // The frame's own header says how long it is: slave, function, then either
  // an exception code or a byte count, and the CRC.
  if (frameLength_ >= 3)
  {
    const size_t wanted = (frame_[1] & 0x80) ? 5u : 5u + frame_[2];
    if (frameLength_ >= wanted)
    {
      frameLength_ = wanted;
      return ReplyStatus::OK;
    }
  }
  // A line end before the frame is whole means it never will be.
  for (size_t k = pos + 4; k < textLength_; k++)
    if (isLineEnd(text_[k]))
      return ReplyStatus::TRUNCATED;
  return ReplyStatus::NEED_MORE;
}

ModbusStatus parseReadReply(const uint8_t *frame, size_t length, uint8_t slaveId,
                            uint16_t count, uint16_t *registers,
                            uint8_t &exceptionCode)
{
  exceptionCode = 0;
  if (frame == nullptr || length < 5 || frame[0] != slaveId)
    return ModbusStatus::BAD_FRAME;
  if (frame[1] == 0x83)
  {
    const uint16_t crc = solarman::modbusCrc16(frame, 3);
    if (frame[3] != (crc & 0xFF) || frame[4] != (crc >> 8))
      return ModbusStatus::BAD_CRC;
    exceptionCode = frame[2];
    return ModbusStatus::EXCEPTION;
  }
  if (frame[1] != 0x03)
    return ModbusStatus::BAD_FRAME;
  const size_t byteCount = frame[2];
  if (length < 5 + byteCount)
    return ModbusStatus::BAD_FRAME;
  const uint16_t crc = solarman::modbusCrc16(frame, 3 + byteCount);
  if (frame[3 + byteCount] != (crc & 0xFF) || frame[4 + byteCount] != (crc >> 8))
    return ModbusStatus::BAD_CRC;
  if (byteCount != 2u * count)
    return ModbusStatus::OTHER_SIZE;
  if (registers != nullptr)
    for (size_t r = 0; r < count; r++)
      registers[r] = static_cast<uint16_t>((frame[3 + 2 * r] << 8) | frame[4 + 2 * r]);
  return ModbusStatus::OK;
}

bool normaliseAddress(const char *text, char out[kAddressTextSize])
{
  if (text == nullptr)
    return false;
  if (text[0] == 0)
  {
    out[0] = 0;
    return true;
  }
  if (strlen(text) != 17)
    return false;
  char result[kAddressTextSize];
  for (size_t octet = 0; octet < 6; octet++)
  {
    const char *p = text + 3 * octet;
    if (hexValue(p[0]) < 0 || hexValue(p[1]) < 0)
      return false;
    if (octet < 5 && p[2] != ':' && p[2] != '-')
      return false;
    putHex(result + 3 * octet, static_cast<uint8_t>((hexValue(p[0]) << 4) | hexValue(p[1])));
    if (octet < 5)
      result[3 * octet + 2] = ':';
  }
  // The separators must agree: "AA:BB-CC..." is a typo, not an address.
  for (size_t k = 2; k < 17; k += 3)
    if (text[k] != text[2])
      return false;
  result[17] = 0;
  memcpy(out, result, kAddressTextSize);
  return true;
}

bool validNameFilter(const char *text)
{
  if (text == nullptr)
    return false;
  size_t n = 0;
  for (const char *p = text; *p; p++, n++)
  {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (c < 0x20 || c > 0x7E || c == '"' || c == '\\' || n >= kMaxNameLength)
      return false;
  }
  return true;
}

bool sameAddress(const char *a, const char *b)
{
  char na[kAddressTextSize];
  char nb[kAddressTextSize];
  return normaliseAddress(a, na) && normaliseAddress(b, nb) && na[0] != 0 &&
         strcmp(na, nb) == 0;
}

bool advertisementMatches(const char *advertisedName, bool advertisesService,
                          const char *filter)
{
  const char *name = advertisedName ? advertisedName : "";
  if (filter != nullptr && filter[0] != 0)
    return name[0] != 0 && containsIgnoringCase(name, filter);
  if (advertisesService)
    return true;
  return lower(name[0]) == 'd' && lower(name[1]) == 'e' && lower(name[2]) == 'y' &&
         lower(name[3]) == 'e';
}
} // namespace deyeble
#endif
