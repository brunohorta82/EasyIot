#pragma once
/**
 * Solarman V5 framing and the Deye register maps, as pure functions.
 *
 * A Solarman Wi-Fi stick (the logger plugged into a Deye inverter) listens on
 * TCP 8899 and tunnels Modbus RTU inside its own "V5" frame. Nothing in here
 * touches the network, the clock or Arduino: every function takes and returns
 * byte buffers, so the whole protocol is unit-tested on the host
 * (tools/test_solarman_v5.cpp). The socket side lives in DeyeSolarman.cpp.
 */
#include <stddef.h>
#include <stdint.h>

namespace solarman
{
constexpr uint16_t kLoggerPort = 8899;

// Fixed parts of a V5 frame. A frame is start(1) + length(2) + control(2) +
// sequence(2) + serial(4) = 11 header bytes, the payload, then checksum(1) and
// end(1). The length field counts the payload only.
constexpr uint8_t kFrameStart = 0xA5;
constexpr uint8_t kFrameEnd = 0x15;
constexpr size_t kHeaderSize = 11;
constexpr size_t kFrameOverhead = 13;
// Control codes, as they appear on the wire (little endian 0x4510 -> 10 45).
constexpr uint16_t kControlRequest = 0x4510;
constexpr uint16_t kControlResponse = 0x1510;
// Request payload: frame type, sensor type(2) and three 4-byte timers ahead of
// the Modbus RTU frame.
constexpr size_t kRequestPayloadPrefix = 15;
// Response payload: frame type, status and the same three timers; the Modbus
// RTU response starts right after them, at absolute offset 25.
constexpr size_t kResponsePayloadPrefix = 14;
constexpr size_t kResponseModbusOffset = kHeaderSize + kResponsePayloadPrefix;
// A Modbus "read holding registers" request is always 8 bytes.
constexpr size_t kModbusReadRequestSize = 8;
constexpr size_t kRequestFrameSize =
    kFrameOverhead + kRequestPayloadPrefix + kModbusReadRequestSize; // 36
// Largest response frame the client accepts. 3P blocks are at most 14
// registers (a 33-byte Modbus reply), 1P reads 23 in one go; 125 registers is
// the Modbus ceiling and still fits.
constexpr size_t kMaxFrameSize = 300;
constexpr uint16_t kMaxRegistersPerRead = 125;

/** CRC-16/MODBUS (poly 0xA001 reflected, init 0xFFFF). */
uint16_t modbusCrc16(const uint8_t *data, size_t length);

/** V5 checksum: sum of every byte from index 1 up to the byte before it. */
uint8_t frameChecksum(const uint8_t *frame, size_t length);

/**
 * Builds a V5 frame carrying a Modbus "read holding registers" (0x03) request.
 * Returns the frame length (kRequestFrameSize), or 0 when `capacity` is too
 * small or `count` is outside 1..kMaxRegistersPerRead.
 */
size_t buildReadRequest(uint8_t *out, size_t capacity, uint32_t loggerSerial,
                        uint8_t sequence, uint8_t slaveId, uint16_t start,
                        uint16_t count);

enum class FrameStatus : uint8_t
{
  OK,               // registers decoded, `consumed` bytes used
  NEED_MORE,        // the frame is not complete yet; read more bytes
  SKIPPED,          // a valid frame of another kind (heartbeat...): drop `consumed`
  RESYNC,           // not a frame start: drop `consumed` bytes and look again
  STALE_SEQUENCE,   // a reply to an older request: drop `consumed`, keep reading
  BAD_LENGTH,       // the length field exceeds what the client accepts
  BAD_CHECKSUM,     // V5 checksum mismatch
  BAD_SERIAL,       // the frame names another logger serial
  NO_MODBUS,        // the logger answered but carried no inverter reply
  BAD_MODBUS_CRC,   // Modbus CRC mismatch
  BAD_MODBUS_FRAME, // wrong slave, function, byte count or length
  MODBUS_EXCEPTION, // the inverter refused the read (function 0x83)
};

struct ExpectedReply
{
  uint32_t loggerSerial;
  uint8_t sequence; // byte 5 of the request; byte 6 is not compared
  uint8_t slaveId;
  uint16_t count; // registers requested
};

struct ParseResult
{
  FrameStatus status;
  // Bytes the caller should drop from the front of its buffer. For SKIPPED
  // this is the whole frame length and may exceed what is buffered: the rest
  // is still on its way and must be discarded as it arrives.
  size_t consumed;
  uint8_t exceptionCode; // MODBUS_EXCEPTION only
};

/**
 * Parses the first frame in `buffer`. On OK, `registers` receives `count`
 * big-endian words from the Modbus reply. Tolerates the two extra `00 00`
 * bytes some Deye loggers append after the Modbus CRC.
 */
ParseResult parseReadResponse(const uint8_t *buffer, size_t length,
                              const ExpectedReply &expected,
                              uint16_t *registers);

/** True when a status ends the request as failed rather than "keep reading". */
bool isFatal(FrameStatus status);

// Longest logger host the configuration stores (IPv4 or a DNS name).
constexpr size_t kMaxHostLength = 63;

/**
 * Accepts an IPv4 address or a hostname: 1..63 characters of letters, digits,
 * '.' and '-', not starting or ending with '.' or '-'. Rejects anything that
 * could smuggle a port, a path or whitespace into the connect call.
 */
bool validLoggerHost(const char *host);

// ---------------------------------------------------------------------------
// Deye hybrid inverters
// ---------------------------------------------------------------------------

enum class DeyeModel : uint8_t
{
  SINGLE_PHASE = 1, // "1P", e.g. SUN-5K-SG04LP1
  THREE_PHASE = 3,  // "3P", low-voltage three-phase, e.g. SUN-10K-SG05LP3
};

/** "1P"/"3P" <-> model. Returns false for anything else. */
bool deyeModelFromText(const char *text, DeyeModel &model);
const char *deyeModelText(DeyeModel model);

struct RegisterBlock
{
  uint16_t start;
  uint8_t count;
};

/** The holding-register blocks one poll reads, in order. */
const RegisterBlock *deyeBlocks(DeyeModel model, size_t &blockCount);
/** Sum of the block sizes for a model (the register buffer the poll needs). */
size_t deyeRegisterCount(DeyeModel model);
constexpr size_t kMaxDeyeRegisters = 96;

/** The inverter's own energy counters, in the order DeyeDetail keeps them. */
enum DeyeCounter : uint8_t
{
  COUNTER_PRODUCTION,
  COUNTER_LOAD,
  COUNTER_BOUGHT,
  COUNTER_SOLD,
  COUNTER_BATTERY_CHARGE,
  COUNTER_BATTERY_DISCHARGE,
  COUNTER_GEN, // energy through the GEN port; published only when it is in use
  kDeyeCounters,
};

/** Phase arrays hold L1, L2, L3; `phases` says how many are filled. */
constexpr uint8_t kMaxDeyePhases = 3;
constexpr uint8_t kDeyeMppts = 4;

/**
 * Every other figure of the same poll: what the ESPHome bridge gave Home
 * Assistant. The three-phase map fills all three phases. The single-phase map
 * (split-phase L1/L2) fills two and has no internal CT or UPS figure.
 */
struct DeyeDetail
{
  uint8_t phases;
  double today[kDeyeCounters]; // kWh, the inverter resets them at midnight
  double total[kDeyeCounters]; // kWh, lifetime
  double dcTemperature;        // °C
  double acTemperature;        // °C
  double batteryTemperature;   // °C
  double gridVoltage[kMaxDeyePhases];
  int32_t gridPower[kMaxDeyePhases];
  int32_t gridPowerTotal;
  bool hasInternalCt;
  int32_t internalCtPower;
  int32_t externalCtPower[kMaxDeyePhases];
  int32_t externalCtPowerTotal;
  double outputVoltage[kMaxDeyePhases];
  int32_t inverterPower[kMaxDeyePhases];
  int32_t inverterPowerTotal;
  double outputFrequency; // Hz
  bool hasUps;
  int32_t upsPower;
  double loadVoltage[kMaxDeyePhases];
  int32_t loadPower[kMaxDeyePhases];
  // The GEN port (generator, smart load or micro-inverter input). hasGen: it
  // has carried energy, or its relay is closed; an inverter that never used
  // the port publishes none of this. hasGenExtras: deyeGenBlocks were read on
  // this poll (3P: the live voltages and powers; 1P: today's energy).
  bool hasGen;
  bool hasGenExtras;
  uint8_t genPhases;                 // 3 on 3P, 1 on 1P
  double genVoltage[kMaxDeyePhases]; // V
  int32_t genPower[kMaxDeyePhases];  // W, 3P only
  int32_t genPowerTotal;             // W
  int32_t pvPower[kDeyeMppts];
  double pvVoltage[kDeyeMppts];
  double pvCurrent[kDeyeMppts];
};

/** One poll, already scaled. Signs follow the inverter: grid > 0 is buying,
 *  batteryPower > 0 is discharging into the house. */
struct DeyeReading
{
  int32_t load;         // W
  int32_t pv;           // W, all MPPTs
  int32_t grid;         // W, signed
  int32_t batteryPower; // W, signed
  uint16_t soc;         // %
  double batteryVoltage;
  double batteryCurrent; // A, signed like batteryPower
  double gridVoltage;    // V, L1
  double frequency;      // Hz
  double energyImport;   // kWh, lifetime
  double energyExport;   // kWh, lifetime
  double production;     // kWh, lifetime
  DeyeDetail detail;
};

/**
 * Decodes the registers of one poll. `registers` holds the blocks of
 * deyeBlocks(model) back to back. Returns false when the buffer is short.
 */
bool decodeDeye(DeyeModel model, const uint16_t *registers, size_t count,
                DeyeReading &out);

/**
 * Grid voltage at or above which the inverter is taken to have left the grid
 * on overvoltage. A SUN-10K-SG05LP3 disconnects for a few minutes whenever a
 * phase passes ~253 V (the EN 50160 ten-minute limit is 253 V), and while it
 * is off grid it reads grid 0 with run state still "normal".
 */
constexpr double kGridStopVoltage = 253.0;

struct DeyeStatus;

/**
 * Whether the inverter has stopped on grid overvoltage: a grid phase at or
 * above kGridStopVoltage and, when `status` is given (the status read worked),
 * the grid relay open (DeyeStatus::gridRelay false). Without a status it falls
 * back to the readings: grid power, load, UPS and inverter output all 0. Load
 * on its own is not trusted, it reads 0 on some models while the house draws
 * power. Returns false when it cannot tell (no per-phase grid voltage in the
 * reading); `stopped` is then left alone.
 */
bool deyeGridStop(const DeyeReading &reading, const DeyeStatus *status,
                  bool &stopped);

// ---------------------------------------------------------------------------
// Inverter serial number
// ---------------------------------------------------------------------------

/** Holding registers 3..7, ten ASCII characters (two per register, high byte
 *  first), on both maps. */
constexpr RegisterBlock kDeyeSerialBlock{3, 5};
constexpr size_t kDeyeSerialSize = 11; // ten characters and the terminator

/**
 * Decodes the serial number from the kDeyeSerialBlock registers. Trailing NULs
 * and spaces are dropped. Returns false (and an empty `out`) unless what is
 * left is 1..10 letters and digits.
 */
bool decodeDeyeSerial(const uint16_t *registers, size_t count,
                      char out[kDeyeSerialSize]);

// ---------------------------------------------------------------------------
// The GEN port
// ---------------------------------------------------------------------------
//
// Most inverters have nothing on the GEN port, so what only it needs is kept
// out of deyeBlocks: one more request per poll matters on a Bluetooth stick.
// The poll reads the main blocks, decodes them, and reads these blocks only
// when deyeWantsGen() says the port is in use. A failed read costs the GEN
// figures of that poll, never the poll. Addresses from ha-solarman
// (deye_p3.yaml / deye_hybrid.yaml), NOT verified on hardware.

struct DeyeStatus;

/** The GEN-only blocks, in order: 3P the live voltages and powers
 *  (0x0295..0x029B); 1P today's energy (62) and the relay word (195). */
const RegisterBlock *deyeGenBlocks(DeyeModel model, size_t &blockCount);
size_t deyeGenRegisterCount(DeyeModel model);
constexpr size_t kMaxDeyeGenRegisters = 8;

/** Whether this poll should read deyeGenBlocks: the main blocks already show
 *  the port in use, or (3P) the status word says its relay is closed.
 *  `status` may be null when the status read failed. */
bool deyeWantsGen(DeyeModel model, const DeyeDetail &detail, const DeyeStatus *status);

/** Decodes deyeGenBlocks (back to back) into `detail`, and on the 1P the GEN
 *  relay into `status`. Marks the port in use. False when the buffer is short. */
bool decodeDeyeGen(DeyeModel model, const uint16_t *registers, size_t count,
                   DeyeDetail &detail, DeyeStatus &status);

/** Spaces out an optional read that keeps failing, so an inverter that
 *  refuses it does not pay the timeout on every poll: after kMisses failures
 *  in a row the next kSkipPolls polls do not try. */
struct ReadBackoff
{
  static constexpr uint8_t kMisses = 3;
  static constexpr uint16_t kSkipPolls = 60;
  uint8_t misses = 0;
  uint16_t skip = 0;

  bool due()
  {
    if (skip == 0)
      return true;
    skip--;
    return false;
  }
  void result(bool ok)
  {
    if (ok)
      misses = 0;
    else if (++misses >= kMisses)
    {
      misses = 0;
      skip = kSkipPolls;
    }
  }
};

// ---------------------------------------------------------------------------
// Run state, alarms and faults
// ---------------------------------------------------------------------------
//
// Read after the power figures and only as a best effort: a stopped inverter
// reports load, CT power and grid energy as zero, and these registers are what
// tell "stopped" apart from "nothing is happening". Addresses from ha-solarman
// (deye_p3 and deye_hybrid); not yet checked on hardware.

/** Inverter run state, holding register 500 (3P) / 59 (1P). It stays NORMAL
 *  through a grid overvoltage stop: see deyeGridStop and gridRelay. */
enum class DeyeRunState : uint16_t
{
  STANDBY = 0,
  SELF_CHECK = 1,
  NORMAL = 2,
  ALARM = 3,
  FAULT = 4,
};

struct DeyeStatus
{
  uint16_t runState;  // DeyeRunState, or whatever the inverter reports
  uint16_t alarm[2];  // alarm bit field, low word first (553..554 / 101..102)
  uint16_t fault[4];  // fault bit field, low word first (555..558 / 103..106)
  // Whether the inverter's grid relay is closed. 3P: bit 2 of the relay word,
  // holding register 552 (0x0228; ha-solarman "Device Relay"/"Grid"). 1P:
  // register 194 non-zero (ha-solarman deye_hybrid "Grid").
  uint16_t relay; // the raw register
  bool gridRelay;
  // Whether the GEN port relay is closed. 3P: bit 3 of the same relay word.
  // 1P: bit 8 of register 195, which is one of deyeGenBlocks, so it is only
  // known (hasGenRelay) on a poll that read them.
  bool hasGenRelay;
  bool genRelay;
};

/** The holding-register blocks of the status read, in order. */
const RegisterBlock *deyeStatusBlocks(DeyeModel model, size_t &blockCount);
size_t deyeStatusRegisterCount(DeyeModel model);
constexpr size_t kMaxDeyeStatusRegisters = 8;

/** Decodes the status registers (the blocks of deyeStatusBlocks back to back). */
bool decodeDeyeStatus(DeyeModel model, const uint16_t *registers, size_t count,
                      DeyeStatus &out);

/**
 * The inverter's fault codes as the Deye manual numbers them: bit n of the
 * 64-bit fault field (first register = least significant word) is F(n+1), so
 * bit 6 is F07 "DC/DC soft start" and bit 63 is F64 "heatsink temperature".
 * Writes at most `capacity` codes in ascending order and returns how many.
 */
size_t deyeFaultCodes(const DeyeStatus &status, uint8_t *codes, size_t capacity);
} // namespace solarman
