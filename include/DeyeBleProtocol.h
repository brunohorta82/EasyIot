#pragma once
/**
 * The Deye WiBLE logger's Bluetooth LE protocol, as pure functions.
 *
 * A WiBLE stick (the Bluetooth-only logger of recent Deye hybrids) has no Wi-Fi
 * port to poll: it talks to the Deye cloud on its own and exposes the inverter
 * over one GATT service instead. A client writes an AT command that wraps a
 * Modbus RTU frame and receives the inverter's reply as hexadecimal text in one
 * or more notifications:
 *
 *   write  0xFEC7  "AT+INVDATA=8,01030202000C<crc>\r\n"
 *   notify 0xFED8  "+ok=010318...<crc>\r\n"
 *
 * The "8" is the byte length of the Modbus frame that follows (a read request
 * is always 8 bytes). Proven against a SUN-10K-SG05LP3 by the ESPHome config
 * this driver replaces. Nothing in here touches Bluetooth, the clock or
 * Arduino, so it is unit-tested on the host (tools/test_deye_ble.cpp); the
 * radio side lives in DeyeBle.cpp.
 */
#include <stddef.h>
#include <stdint.h>

namespace deyeble
{
// GATT layout of the WiBLE stick (16-bit UUIDs on the Bluetooth base UUID).
constexpr uint16_t kServiceUuid = 0x0922;
constexpr uint16_t kWriteUuid = 0xFEC7;
constexpr uint16_t kNotifyUuid = 0xFED8;

// The stick answers reliably up to 14 registers per request (a 33-byte Modbus
// reply, 72 characters of text); larger reads are split by the caller.
constexpr uint16_t kMaxRegistersPerRead = 14;

// "AT+INVDATA=8," + 16 hex digits + "\r\n" and the terminator.
constexpr size_t kCommandCapacity = 32;

/**
 * Writes "AT+INVDATA=8,<slave 03 start count crc>\r\n" (uppercase hex, CRC low
 * byte first as on the wire) into `out`. Returns the length without the
 * terminator, or 0 when `capacity` is too small or `count` is outside
 * 1..kMaxRegistersPerRead.
 */
size_t buildReadCommand(char *out, size_t capacity, uint8_t slaveId,
                        uint16_t start, uint16_t count);

enum class ReplyStatus : uint8_t
{
  NEED_MORE, // nothing complete yet: wait for the next notification
  OK,        // a whole "+ok=" Modbus frame is in bytes()
  REFUSED,   // the stick answered something else (an error line)
  BAD_HEX,   // "+ok=" followed by a character that is not hex
  TRUNCATED, // the line ended before the Modbus frame did
  TOO_LONG,  // more text than any valid reply carries
};

/**
 * Joins the notifications of one reply. The stick may split a reply across
 * several notifications (the text is longer than a small ATT MTU), and the
 * line terminator may come in a notification of its own. The Modbus frame is
 * complete when its own byte count says so, so a missing "\r\n" is not needed.
 */
class ReplyAssembler
{
public:
  // Longest frame: 3 + 2 * 125 registers + CRC.
  static constexpr size_t kMaxFrame = 255;
  static constexpr size_t kMaxText = 4 + 2 * kMaxFrame + 2;

  ReplyAssembler() { reset(); }
  void reset();
  /** Feeds one notification. Once a status other than NEED_MORE is returned,
   *  further input is ignored until reset(). */
  ReplyStatus feed(const uint8_t *data, size_t length);
  const uint8_t *bytes() const { return frame_; }
  size_t length() const { return frameLength_; }

private:
  ReplyStatus scan();

  char text_[kMaxText];
  size_t textLength_;
  uint8_t frame_[kMaxFrame];
  size_t frameLength_;
  ReplyStatus done_;
};

enum class ModbusStatus : uint8_t
{
  OK,
  OTHER_SIZE, // a well-formed reply for a different register count: a late
              // answer to an earlier request; drop it and keep waiting
  BAD_FRAME,  // wrong slave or function, or a frame shorter than it says
  BAD_CRC,
  EXCEPTION,  // the inverter refused the read (function 0x83)
};

/**
 * Checks a Modbus RTU "read holding registers" reply and, on OK, copies
 * `count` big-endian registers into `registers`. Bytes after the CRC are
 * ignored. `exceptionCode` is set on EXCEPTION.
 */
ModbusStatus parseReadReply(const uint8_t *frame, size_t length, uint8_t slaveId,
                            uint16_t count, uint16_t *registers,
                            uint8_t &exceptionCode);

// "AA:BB:CC:DD:EE:FF" plus the terminator.
constexpr size_t kAddressTextSize = 18;
// Longest advertised-name filter the configuration stores.
constexpr size_t kMaxNameLength = 31;

/**
 * Accepts a MAC address as six hex pairs separated by ':' or '-', any case,
 * and writes it normalised ("AA:BB:CC:DD:EE:FF") into `out`. An empty string
 * is valid and normalises to "" (the logger is then found by scanning).
 */
bool normaliseAddress(const char *text, char out[kAddressTextSize]);

/** True for 0..kMaxNameLength printable ASCII characters other than '"' and '\\'. */
bool validNameFilter(const char *text);

/** Case-insensitive comparison of two addresses in any accepted spelling. */
bool sameAddress(const char *a, const char *b);

/**
 * Whether a device seen while scanning is the logger to connect to.
 * `filter` is the configured name (usually the stick's serial, which the
 * stick advertises as its name): when set, the advertised name must contain
 * it. Without one, a device advertising the Deye service is taken, or one
 * whose name starts with "DEYE".
 */
bool advertisementMatches(const char *advertisedName, bool advertisesService,
                          const char *filter);
} // namespace deyeble
