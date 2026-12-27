// Only the ESP32 family polls a Deye logger (the TCP client blocks, which the
// ESP8266 loop must not). The host test build has no ARDUINO and compiles it too.
#if defined(ESP32) || !defined(ARDUINO)
#include "SolarmanV5.h"
#include <string.h>

namespace solarman
{
namespace
{
uint16_t readLe16(const uint8_t *p)
{
  return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

uint32_t readLe32(const uint8_t *p)
{
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

ParseResult result(FrameStatus status, size_t consumed, uint8_t exceptionCode = 0)
{
  ParseResult r;
  r.status = status;
  r.consumed = consumed;
  r.exceptionCode = exceptionCode;
  return r;
}

// Strips the "double CRC" some Deye loggers append: the Modbus frame is
// followed by two zero bytes that the length field still counts.
size_t withoutTrailingPad(const uint8_t *modbus, size_t length, size_t wanted)
{
  if (length == wanted + 2 && modbus[length - 2] == 0 && modbus[length - 1] == 0)
    return wanted;
  return length;
}

bool modbusCrcMatches(const uint8_t *modbus, size_t length)
{
  const uint16_t crc = modbusCrc16(modbus, length - 2);
  return modbus[length - 2] == (crc & 0xFF) && modbus[length - 1] == (crc >> 8);
}

// Register maps. Each block is read with one Modbus request.
//
// 3P: the nine blocks of the ESPHome bridge, verified on a SUN-10K-SG05LP3.
const RegisterBlock kThreePhaseBlocks[] = {
    {0x0202, 12}, // battery charge/discharge, bought/sold: today and total
    {0x020E, 13}, // load and production: today and total; GEN energy today (0x0218) and total (0x0219..0x021A)
    {0x021C, 2},  // DC / AC temperature
    {0x024A, 6},  // battery temperature, voltage, SOC, power, current
    {0x0256, 12}, // grid L1..L3 voltage, internal CT, frequency (0x0261)
    {0x0265, 13}, // external CT L1..L3 and total (0x026B), grid L1..L3 and total
    {0x0273, 12}, // inverter output L1..L3 voltage and power, frequency
    {0x0280, 14}, // UPS L1..L3 and total power (0x0280..0x0283), load voltage and power, load consumption total (0x028D)
    {0x02A0, 12}, // PV1..PV4 power, voltage, current
};
// 1P: taken from the ha-solarman `deye_hybrid` definition. NOT verified on
// hardware yet; the grid and battery signs are assumed to match the 3P.
const RegisterBlock kSinglePhaseBlocks[] = {
    {70, 17},  // battery charge/discharge, bought/sold (79 frequency), load
    {90, 3},   // DC / AC temperature, GEN energy total low word (92)
    {95, 3},   // GEN energy total high word (95), total production (96..97)
    {108, 9},  // today's production, PV1..PV4 voltage and current
    {150, 9},  // grid L1/L2, output L1/L2 and load L1/L2 voltage
    {166, 28}, // GEN power (166), grid, CT, inverter, load power, GEN voltage (181) .. battery .. output frequency
};

// Read only while the GEN port is in use (see SolarmanV5.h).
const RegisterBlock kThreePhaseGenBlocks[] = {
    {0x0295, 7}, // GEN L1..L3 voltage (0x0295..0x0297), L1..L3 and total power (0x0298..0x029B)
};
const RegisterBlock kSinglePhaseGenBlocks[] = {
    {62, 1},  // GEN energy today
    {195, 1}, // bit 8: GEN relay
};

// Status blocks (ha-solarman deye_p3 / deye_hybrid, unverified on hardware):
// run state, the grid relay, then the alarm (2 words) and fault (4 words) bit
// fields.
const RegisterBlock kThreePhaseStatusBlocks[] = {
    {0x01F4, 1}, // 500 run state
    {0x0228, 7}, // 552 relay word, 553..554 alarm, 555..558 fault
};
const RegisterBlock kSinglePhaseStatusBlocks[] = {
    {59, 1},  // run state
    {101, 6}, // 101..102 alarm, 103..106 fault
    {194, 1}, // grid relay
};

template <size_t N>
size_t blockTotal(const RegisterBlock (&blocks)[N])
{
  size_t total = 0;
  for (size_t i = 0; i < N; i++)
    total += blocks[i].count;
  return total;
}

class RegisterView
{
public:
  RegisterView(const RegisterBlock *blocks, size_t blockCount,
               const uint16_t *registers)
      : blocks_(blocks), blockCount_(blockCount), registers_(registers) {}

  // The register at `address`, or 0 when no block covers it. Every address
  // used below is inside its model's blocks, which the host test asserts.
  uint16_t u16(uint16_t address) const
  {
    size_t base = 0;
    for (size_t i = 0; i < blockCount_; i++)
    {
      const RegisterBlock &b = blocks_[i];
      if (address >= b.start && address < b.start + b.count)
        return registers_[base + (address - b.start)];
      base += b.count;
    }
    return 0;
  }
  int16_t s16(uint16_t address) const
  {
    return static_cast<int16_t>(u16(address));
  }
  // 32-bit counter split over two registers, low word first.
  uint32_t u32(uint16_t low, uint16_t high) const
  {
    return static_cast<uint32_t>(u16(low)) | (static_cast<uint32_t>(u16(high)) << 16);
  }
  // Temperatures are stored in tenths of a degree with a 1000 offset.
  double temperature(uint16_t address) const
  {
    return (static_cast<int32_t>(u16(address)) - 1000) / 10.0;
  }

private:
  const RegisterBlock *blocks_;
  size_t blockCount_;
  const uint16_t *registers_;
};
// What the whole house draws on a three-phase inverter, in W. `inverter` is
// the AC output (backup port plus grid-side circuits), `ct` the grid CT
// (positive = buying), `ups` the backup-port load, `legacy` the old
// "Load Consumption" register. With nothing measured on the inverter and the
// CT the house is the backup port alone (or the legacy figure); otherwise it
// is inverter + CT, never below the UPS and never negative.
int32_t houseLoad(int32_t inverter, int32_t ct, int32_t ups, int32_t legacy)
{
  if (inverter == 0 && ct == 0)
    return ups != 0 ? ups : legacy;
  int32_t load = inverter + ct;
  if (load < ups)
    load = ups;
  return load < 0 ? 0 : load;
}

} // namespace

uint16_t modbusCrc16(const uint8_t *data, size_t length)
{
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < length; i++)
  {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++)
      crc = (crc & 1) ? static_cast<uint16_t>((crc >> 1) ^ 0xA001)
                      : static_cast<uint16_t>(crc >> 1);
  }
  return crc;
}

uint8_t frameChecksum(const uint8_t *frame, size_t length)
{
  // Covers bytes 1 .. length-3: everything except the start byte, the
  // checksum itself and the end byte.
  uint8_t sum = 0;
  for (size_t i = 1; i + 2 < length; i++)
    sum = static_cast<uint8_t>(sum + frame[i]);
  return sum;
}

size_t buildReadRequest(uint8_t *out, size_t capacity, uint32_t loggerSerial,
                        uint8_t sequence, uint8_t slaveId, uint16_t start,
                        uint16_t count)
{
  if (out == nullptr || capacity < kRequestFrameSize || count == 0 ||
      count > kMaxRegistersPerRead)
    return 0;
  const uint16_t payloadLength = kRequestPayloadPrefix + kModbusReadRequestSize;
  size_t i = 0;
  out[i++] = kFrameStart;
  out[i++] = payloadLength & 0xFF;
  out[i++] = payloadLength >> 8;
  out[i++] = kControlRequest & 0xFF;
  out[i++] = kControlRequest >> 8;
  out[i++] = sequence;
  out[i++] = 0x00;
  out[i++] = loggerSerial & 0xFF;
  out[i++] = (loggerSerial >> 8) & 0xFF;
  out[i++] = (loggerSerial >> 16) & 0xFF;
  out[i++] = (loggerSerial >> 24) & 0xFF;
  // Payload: frame type 0x02 (solar inverter), sensor type 0x0000, then the
  // total working, power-on and offset times, all zero on a request.
  out[i++] = 0x02;
  memset(out + i, 0, kRequestPayloadPrefix - 1);
  i += kRequestPayloadPrefix - 1;
  // Modbus RTU: read holding registers, big-endian fields, CRC low byte first.
  const size_t modbusStart = i;
  out[i++] = slaveId;
  out[i++] = 0x03;
  out[i++] = start >> 8;
  out[i++] = start & 0xFF;
  out[i++] = count >> 8;
  out[i++] = count & 0xFF;
  const uint16_t crc = modbusCrc16(out + modbusStart, 6);
  out[i++] = crc & 0xFF;
  out[i++] = crc >> 8;
  out[i] = frameChecksum(out, kRequestFrameSize);
  i++;
  out[i++] = kFrameEnd;
  return i;
}

bool isFatal(FrameStatus status)
{
  switch (status)
  {
  case FrameStatus::OK:
  case FrameStatus::NEED_MORE:
  case FrameStatus::SKIPPED:
  case FrameStatus::RESYNC:
  case FrameStatus::STALE_SEQUENCE:
    return false;
  default:
    return true;
  }
}

ParseResult parseReadResponse(const uint8_t *buffer, size_t length,
                              const ExpectedReply &expected,
                              uint16_t *registers)
{
  if (length == 0)
    return result(FrameStatus::NEED_MORE, 0);
  if (buffer[0] != kFrameStart)
  {
    // Drop everything up to the next possible start byte.
    size_t next = 1;
    while (next < length && buffer[next] != kFrameStart)
      next++;
    return result(FrameStatus::RESYNC, next);
  }
  // Start, length and control code decide what this frame is.
  if (length < 5)
    return result(FrameStatus::NEED_MORE, 0);
  const size_t payloadLength = readLe16(buffer + 1);
  const size_t frameLength = kFrameOverhead + payloadLength;
  const uint16_t control = readLe16(buffer + 3);
  if (control != kControlResponse)
  {
    // Heartbeats (0x4710), data pushes (0x4210)... are not replies to us.
    // Skip the whole frame, even the part still in flight.
    return result(FrameStatus::SKIPPED, frameLength);
  }
  if (frameLength > kMaxFrameSize)
    return result(FrameStatus::BAD_LENGTH, 1);
  if (length < frameLength)
    return result(FrameStatus::NEED_MORE, 0);

  const uint8_t *frame = buffer;
  if (frame[frameLength - 1] != kFrameEnd)
    return result(FrameStatus::RESYNC, 1); // an A5 that did not start a frame
  if (frame[frameLength - 2] != frameChecksum(frame, frameLength))
    return result(FrameStatus::BAD_CHECKSUM, frameLength);
  if (frame[5] != expected.sequence)
    return result(FrameStatus::STALE_SEQUENCE, frameLength);
  if (readLe32(frame + 7) != expected.loggerSerial)
    return result(FrameStatus::BAD_SERIAL, frameLength);

  // The logger answers with an empty payload tail when the inverter did not
  // reply on its RS485 side.
  if (payloadLength < kResponsePayloadPrefix + 5)
    return result(FrameStatus::NO_MODBUS, frameLength);
  const uint8_t *modbus = frame + kResponseModbusOffset;
  size_t modbusLength = payloadLength - kResponsePayloadPrefix;

  if (modbus[0] != expected.slaveId)
    return result(FrameStatus::BAD_MODBUS_FRAME, frameLength);
  if (modbus[1] == 0x83)
  {
    modbusLength = withoutTrailingPad(modbus, modbusLength, 5);
    if (modbusLength != 5)
      return result(FrameStatus::BAD_MODBUS_FRAME, frameLength);
    if (!modbusCrcMatches(modbus, modbusLength))
      return result(FrameStatus::BAD_MODBUS_CRC, frameLength);
    return result(FrameStatus::MODBUS_EXCEPTION, frameLength, modbus[2]);
  }
  const size_t wanted = 5 + 2u * expected.count;
  modbusLength = withoutTrailingPad(modbus, modbusLength, wanted);
  if (modbus[1] != 0x03 || modbusLength != wanted ||
      modbus[2] != 2u * expected.count)
    return result(FrameStatus::BAD_MODBUS_FRAME, frameLength);
  if (!modbusCrcMatches(modbus, modbusLength))
    return result(FrameStatus::BAD_MODBUS_CRC, frameLength);
  if (registers != nullptr)
    for (size_t r = 0; r < expected.count; r++)
      registers[r] = static_cast<uint16_t>((modbus[3 + 2 * r] << 8) | modbus[4 + 2 * r]);
  return result(FrameStatus::OK, frameLength);
}

bool validLoggerHost(const char *host)
{
  if (host == nullptr)
    return false;
  const size_t length = strlen(host);
  if (length == 0 || length > kMaxHostLength)
    return false;
  for (size_t i = 0; i < length; i++)
  {
    const char c = host[i];
    const bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                       (c >= '0' && c <= '9');
    if (!alnum && c != '.' && c != '-')
      return false;
  }
  const char first = host[0];
  const char last = host[length - 1];
  return first != '.' && first != '-' && last != '.' && last != '-';
}

bool deyeModelFromText(const char *text, DeyeModel &model)
{
  if (text == nullptr)
    return false;
  if (strcmp(text, "1P") == 0)
  {
    model = DeyeModel::SINGLE_PHASE;
    return true;
  }
  if (strcmp(text, "3P") == 0)
  {
    model = DeyeModel::THREE_PHASE;
    return true;
  }
  return false;
}

const char *deyeModelText(DeyeModel model)
{
  return model == DeyeModel::SINGLE_PHASE ? "1P" : "3P";
}

const RegisterBlock *deyeBlocks(DeyeModel model, size_t &blockCount)
{
  if (model == DeyeModel::SINGLE_PHASE)
  {
    blockCount = sizeof(kSinglePhaseBlocks) / sizeof(kSinglePhaseBlocks[0]);
    return kSinglePhaseBlocks;
  }
  blockCount = sizeof(kThreePhaseBlocks) / sizeof(kThreePhaseBlocks[0]);
  return kThreePhaseBlocks;
}

size_t deyeRegisterCount(DeyeModel model)
{
  return model == DeyeModel::SINGLE_PHASE ? blockTotal(kSinglePhaseBlocks)
                                          : blockTotal(kThreePhaseBlocks);
}

bool decodeDeye(DeyeModel model, const uint16_t *registers, size_t count,
                DeyeReading &out)
{
  if (registers == nullptr || count < deyeRegisterCount(model))
    return false;
  size_t blockCount = 0;
  const RegisterBlock *blocks = deyeBlocks(model, blockCount);
  const RegisterView r(blocks, blockCount, registers);
  memset(&out.detail, 0, sizeof(out.detail));
  DeyeDetail &d = out.detail;
  if (model == DeyeModel::THREE_PHASE)
  {
    d.phases = 3;
    d.today[COUNTER_PRODUCTION] = r.u16(0x0211) / 10.0;
    d.today[COUNTER_LOAD] = r.u16(0x020E) / 10.0;
    d.today[COUNTER_BOUGHT] = r.u16(0x0208) / 10.0;
    d.today[COUNTER_SOLD] = r.u16(0x0209) / 10.0;
    d.today[COUNTER_BATTERY_CHARGE] = r.u16(0x0202) / 10.0;
    d.today[COUNTER_BATTERY_DISCHARGE] = r.u16(0x0203) / 10.0;
    d.total[COUNTER_PRODUCTION] = r.u32(0x0216, 0x0217) / 10.0;
    d.total[COUNTER_LOAD] = r.u32(0x020F, 0x0210) / 10.0;
    d.total[COUNTER_BOUGHT] = r.u32(0x020A, 0x020B) / 10.0;
    d.total[COUNTER_SOLD] = r.u32(0x020C, 0x020D) / 10.0;
    d.total[COUNTER_BATTERY_CHARGE] = r.u32(0x0204, 0x0205) / 10.0;
    d.total[COUNTER_BATTERY_DISCHARGE] = r.u32(0x0206, 0x0207) / 10.0;
    d.today[COUNTER_GEN] = r.u16(0x0218) / 10.0;
    d.total[COUNTER_GEN] = r.u32(0x0219, 0x021A) / 10.0;
    // The live GEN figures are in deyeGenBlocks; energy is what tells, from
    // the blocks every poll reads, that the port has ever been used.
    d.genPhases = 3;
    d.hasGen = r.u16(0x0218) != 0 || r.u32(0x0219, 0x021A) != 0;
    d.dcTemperature = r.temperature(0x021C);
    d.acTemperature = r.temperature(0x021D);
    d.batteryTemperature = r.temperature(0x024A);
    // House load. The UPS registers 0x0280..0x0283 are only the backup-port
    // circuits: on the home SUN-10K they read 20-38 W all week while the house
    // drew 0.3-6 kW. What the whole house draws is the inverter's AC output
    // (it feeds the backup port and the grid-side circuits) plus whatever the
    // grid CT adds (positive = buying, negative = selling). One week of hourly
    // means from the real inverter: that sum and the old 0x028D total agree
    // within ~1 %. The house can never draw less than the UPS, so the UPS
    // figure is the floor; 0x028A..0x028D stay as the fallback when the
    // inverter and CT registers are all 0.
    int16_t ups[3];
    for (uint16_t p = 0; p < 3; p++)
      ups[p] = r.s16(0x0280 + p);
    const int16_t upsTotal = r.s16(0x0283);
    const int32_t upsSum = static_cast<int32_t>(ups[0]) + ups[1] + ups[2];
    const int32_t upsAll = upsTotal != 0 ? upsTotal : upsSum;
    for (uint16_t p = 0; p < 3; p++)
    {
      d.gridVoltage[p] = r.u16(0x0256 + p) / 10.0;
      d.externalCtPower[p] = r.s16(0x0268 + p);
      d.gridPower[p] = r.s16(0x026E + p);
      d.outputVoltage[p] = r.u16(0x0273 + p) / 10.0;
      d.inverterPower[p] = r.s16(0x0279 + p);
      d.loadVoltage[p] = r.u16(0x0284 + p) / 10.0;
      d.loadPower[p] = houseLoad(d.inverterPower[p], d.externalCtPower[p], ups[p], r.s16(0x028A + p));
    }
    d.hasInternalCt = true;
    d.internalCtPower = r.s16(0x025F);
    d.externalCtPowerTotal = r.s16(0x026B);
    d.gridPowerTotal = r.s16(0x0271);
    d.inverterPowerTotal = r.s16(0x027C);
    d.outputFrequency = r.u16(0x027E) / 100.0;
    d.hasUps = true;
    d.upsPower = r.s16(0x0283);
    for (uint16_t m = 0; m < kDeyeMppts; m++)
    {
      d.pvPower[m] = r.u16(0x02A0 + m);
      d.pvVoltage[m] = r.u16(0x02A4 + 2 * m) / 10.0;
      d.pvCurrent[m] = r.u16(0x02A5 + 2 * m) / 10.0;
    }

    out.energyImport = r.u32(0x020A, 0x020B) / 10.0;
    out.energyExport = r.u32(0x020C, 0x020D) / 10.0;
    out.production = r.u32(0x0216, 0x0217) / 10.0;
    out.batteryVoltage = r.u16(0x024B) / 100.0;
    out.soc = r.u16(0x024C);
    // Positive = discharging into the house, negative = charging (checked
    // against 30 h of data from the real inverter).
    out.batteryPower = r.s16(0x024E);
    out.batteryCurrent = r.s16(0x024F) / 100.0;
    out.gridVoltage = r.u16(0x0256) / 10.0;
    out.frequency = r.u16(0x0261) / 100.0;
    // External CT total: positive = buying from the grid, negative = selling.
    out.grid = r.s16(0x026B);
    out.load = houseLoad(d.inverterPowerTotal, d.externalCtPowerTotal, upsAll, r.s16(0x028D));
    out.pv = static_cast<int32_t>(r.u16(0x02A0)) + r.u16(0x02A1) +
             r.u16(0x02A2) + r.u16(0x02A3);
  }
  else
  {
    // Unverified map (ha-solarman deye_hybrid). 79 sits between the two
    // halves of the bought counter and is the grid frequency.
    out.energyImport = r.u32(78, 80) / 10.0;
    out.frequency = r.u16(79) / 100.0;
    out.energyExport = r.u32(81, 82) / 10.0;
    out.production = r.u32(96, 97) / 10.0;
    out.gridVoltage = r.u16(150) / 10.0;
    out.grid = r.s16(169); // assumed: positive = buying, as on the 3P
    out.load = r.s16(178);
    out.batteryVoltage = r.u16(183) / 100.0;
    out.soc = r.u16(184);
    out.pv = static_cast<int32_t>(r.u16(186)) + r.u16(187) + r.u16(188) +
             r.u16(189);
    out.batteryPower = r.s16(190); // assumed: positive = discharging
    out.batteryCurrent = r.s16(191) / 100.0;

    // Split-phase: L1 and L2 only, no internal CT or UPS figure.
    d.phases = 2;
    d.today[COUNTER_PRODUCTION] = r.u16(108) / 10.0;
    d.today[COUNTER_LOAD] = r.u16(84) / 10.0;
    d.today[COUNTER_BOUGHT] = r.u16(76) / 10.0;
    d.today[COUNTER_SOLD] = r.u16(77) / 10.0;
    d.today[COUNTER_BATTERY_CHARGE] = r.u16(70) / 10.0;
    d.today[COUNTER_BATTERY_DISCHARGE] = r.u16(71) / 10.0;
    d.total[COUNTER_PRODUCTION] = out.production;
    d.total[COUNTER_LOAD] = r.u32(85, 86) / 10.0;
    d.total[COUNTER_BOUGHT] = out.energyImport;
    d.total[COUNTER_SOLD] = out.energyExport;
    d.total[COUNTER_BATTERY_CHARGE] = r.u32(72, 73) / 10.0;
    d.total[COUNTER_BATTERY_DISCHARGE] = r.u32(74, 75) / 10.0;
    // Today's GEN energy (62) is one of deyeGenBlocks. The voltage (181) is
    // not taken as a sign of use: nothing says it reads 0 on an empty port.
    d.total[COUNTER_GEN] = r.u32(92, 95) / 10.0;
    d.genPhases = 1;
    d.genVoltage[0] = r.u16(181) / 10.0;
    d.genPowerTotal = r.s16(166);
    d.hasGen = r.u32(92, 95) != 0 || d.genPowerTotal != 0;
    d.dcTemperature = r.temperature(90);
    d.acTemperature = r.temperature(91);
    d.batteryTemperature = r.temperature(182);
    for (uint16_t p = 0; p < 2; p++)
    {
      d.gridVoltage[p] = r.u16(150 + p) / 10.0;
      d.outputVoltage[p] = r.u16(154 + p) / 10.0;
      d.loadVoltage[p] = r.u16(157 + p) / 10.0;
      d.gridPower[p] = r.s16(167 + p);
      d.externalCtPower[p] = r.s16(170 + p);
      d.inverterPower[p] = r.s16(173 + p);
      d.loadPower[p] = r.s16(176 + p);
    }
    d.gridPowerTotal = r.s16(169);
    d.externalCtPowerTotal = r.s16(172);
    d.inverterPowerTotal = r.s16(175);
    d.outputFrequency = r.u16(193) / 100.0;
    for (uint16_t m = 0; m < kDeyeMppts; m++)
    {
      d.pvPower[m] = r.u16(186 + m);
      d.pvVoltage[m] = r.u16(109 + 2 * m) / 10.0;
      d.pvCurrent[m] = r.u16(110 + 2 * m) / 10.0;
    }
  }
  return true;
}

bool deyeGridStop(const DeyeReading &reading, const DeyeStatus *status,
                  bool &stopped)
{
  const DeyeDetail &d = reading.detail;
  if (d.phases == 0 || d.phases > kMaxDeyePhases)
    return false;
  bool overvoltage = false;
  for (uint8_t p = 0; p < d.phases; p++)
    if (d.gridVoltage[p] >= kGridStopVoltage)
      overvoltage = true;
  if (status != nullptr)
  {
    // The inverter says it itself: its grid relay is open.
    stopped = overvoltage && !status->gridRelay;
    return true;
  }
  // No status: nothing is moving anywhere (house, UPS, grid, inverter output)
  // while a phase is over the limit. Load alone is not enough: it reads 0 on
  // some models while the house draws power.
  stopped = overvoltage && reading.grid == 0 && reading.load == 0 &&
            d.upsPower == 0 && d.inverterPowerTotal == 0;
  return true;
}

bool decodeDeyeSerial(const uint16_t *registers, size_t count,
                      char out[kDeyeSerialSize])
{
  out[0] = 0;
  if (registers == nullptr || count < kDeyeSerialBlock.count)
    return false;
  char text[kDeyeSerialSize];
  for (size_t i = 0; i < kDeyeSerialBlock.count; i++)
  {
    text[2 * i] = static_cast<char>(registers[i] >> 8);
    text[2 * i + 1] = static_cast<char>(registers[i] & 0xFF);
  }
  size_t length = 2 * kDeyeSerialBlock.count;
  while (length > 0 && (text[length - 1] == 0 || text[length - 1] == ' '))
    length--;
  if (length == 0)
    return false;
  for (size_t i = 0; i < length; i++)
  {
    const char c = text[i];
    const bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                       (c >= '0' && c <= '9');
    if (!alnum)
      return false;
  }
  memcpy(out, text, length);
  out[length] = 0;
  return true;
}

const RegisterBlock *deyeGenBlocks(DeyeModel model, size_t &blockCount)
{
  if (model == DeyeModel::SINGLE_PHASE)
  {
    blockCount = sizeof(kSinglePhaseGenBlocks) / sizeof(kSinglePhaseGenBlocks[0]);
    return kSinglePhaseGenBlocks;
  }
  blockCount = sizeof(kThreePhaseGenBlocks) / sizeof(kThreePhaseGenBlocks[0]);
  return kThreePhaseGenBlocks;
}

size_t deyeGenRegisterCount(DeyeModel model)
{
  return model == DeyeModel::SINGLE_PHASE ? blockTotal(kSinglePhaseGenBlocks)
                                          : blockTotal(kThreePhaseGenBlocks);
}

bool deyeWantsGen(DeyeModel model, const DeyeDetail &detail, const DeyeStatus *status)
{
  if (detail.hasGen)
    return true;
  // 3P: a closed GEN relay before the port has counted any energy.
  return model != DeyeModel::SINGLE_PHASE && status != nullptr && status->hasGenRelay &&
         status->genRelay;
}

bool decodeDeyeGen(DeyeModel model, const uint16_t *registers, size_t count,
                   DeyeDetail &detail, DeyeStatus &status)
{
  if (registers == nullptr || count < deyeGenRegisterCount(model))
    return false;
  size_t blockCount = 0;
  const RegisterBlock *blocks = deyeGenBlocks(model, blockCount);
  const RegisterView r(blocks, blockCount, registers);
  if (model == DeyeModel::SINGLE_PHASE)
  {
    detail.today[COUNTER_GEN] = r.u16(62) / 10.0;
    status.hasGenRelay = true;
    status.genRelay = (r.u16(195) & 0x0100) != 0;
  }
  else
  {
    for (uint16_t p = 0; p < 3; p++)
    {
      detail.genVoltage[p] = r.u16(0x0295 + p) / 10.0;
      detail.genPower[p] = r.s16(0x0298 + p);
    }
    detail.genPowerTotal = r.s16(0x029B);
  }
  detail.hasGen = true;
  detail.hasGenExtras = true;
  return true;
}

const RegisterBlock *deyeStatusBlocks(DeyeModel model, size_t &blockCount)
{
  if (model == DeyeModel::SINGLE_PHASE)
  {
    blockCount = sizeof(kSinglePhaseStatusBlocks) / sizeof(kSinglePhaseStatusBlocks[0]);
    return kSinglePhaseStatusBlocks;
  }
  blockCount = sizeof(kThreePhaseStatusBlocks) / sizeof(kThreePhaseStatusBlocks[0]);
  return kThreePhaseStatusBlocks;
}

size_t deyeStatusRegisterCount(DeyeModel model)
{
  return model == DeyeModel::SINGLE_PHASE ? blockTotal(kSinglePhaseStatusBlocks)
                                          : blockTotal(kThreePhaseStatusBlocks);
}

bool decodeDeyeStatus(DeyeModel model, const uint16_t *registers, size_t count,
                      DeyeStatus &out)
{
  if (registers == nullptr || count < deyeStatusRegisterCount(model))
    return false;
  size_t blockCount = 0;
  const RegisterBlock *blocks = deyeStatusBlocks(model, blockCount);
  const RegisterView r(blocks, blockCount, registers);
  const bool single = model == DeyeModel::SINGLE_PHASE;
  const uint16_t runState = single ? 59 : 0x01F4;
  const uint16_t alarm = single ? 101 : 0x0229;
  out.runState = r.u16(runState);
  for (uint16_t i = 0; i < 2; i++)
    out.alarm[i] = r.u16(alarm + i);
  for (uint16_t i = 0; i < 4; i++)
    out.fault[i] = r.u16(alarm + 2 + i);
  // 3P "Device Relay": bit 2 is the grid relay (bit 0..1 the inverter side,
  // bit 3 the generator). 1P: a plain on/off register.
  out.relay = r.u16(single ? 194 : 0x0228);
  out.gridRelay = single ? out.relay != 0 : (out.relay & 0x0004) != 0;
  // 3P: bit 3 of the same word. 1P: register 195, see decodeDeyeGen.
  out.hasGenRelay = !single;
  out.genRelay = !single && (out.relay & 0x0008) != 0;
  return true;
}

size_t deyeFaultCodes(const DeyeStatus &status, uint8_t *codes, size_t capacity)
{
  size_t n = 0;
  for (size_t word = 0; word < 4; word++)
    for (size_t bit = 0; bit < 16; bit++)
      if ((status.fault[word] >> bit) & 1u)
      {
        if (n == capacity || codes == nullptr)
          return n;
        codes[n++] = static_cast<uint8_t>(word * 16 + bit + 1);
      }
  return n;
}
} // namespace solarman
#endif
