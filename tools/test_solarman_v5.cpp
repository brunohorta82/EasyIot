// Host test of the Solarman V5 framing and the Deye register maps:
//   g++ -std=c++11 -Wall -Wextra -O1 -fsanitize=address,undefined -Iinclude tools/test_solarman_v5.cpp src/SolarmanV5.cpp -o t && ./t
// tools/test_solarman_v5.py builds and runs it as part of the unittest suite.
//
// The expected byte strings were computed by hand (and cross-checked with an
// independent Python implementation), never with the functions under test.
#include "../include/SolarmanV5.h"
#include <stdio.h>
#include <string.h>
#include <vector>

using namespace solarman;

static int failures = 0;
#define CHECK(cond)                                                    \
  do                                                                   \
  {                                                                    \
    if (!(cond))                                                       \
    {                                                                  \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);           \
      failures++;                                                      \
    }                                                                  \
  } while (0)

static const uint32_t kSerial = 2712345678u; // 0xA1AB1C4E

// Request: serial 2712345678, sequence 1, slave 1, read 6 registers at 0x024A.
static const uint8_t kRequest[] = {
    0xA5, 0x17, 0x00,                   // start, payload length 23
    0x10, 0x45,                         // control 0x4510
    0x01, 0x00,                         // sequence
    0x4E, 0x1C, 0xAB, 0xA1,             // logger serial, little endian
    0x02, 0x00, 0x00,                   // frame type, sensor type
    0x00, 0x00, 0x00, 0x00,             // total working time
    0x00, 0x00, 0x00, 0x00,             // power-on time
    0x00, 0x00, 0x00, 0x00,             // offset time
    0x01, 0x03, 0x02, 0x4A, 0x00, 0x06, // Modbus: slave 1, read 0x024A x 6
    0xE5, 0xA6,                         // CRC16/MODBUS 0xA6E5, low byte first
    0x06, 0x15};                        // V5 checksum, end

// Reply to it: registers 0, 5248, 87, 0, -1234, -2356.
static const uint8_t kReply[] = {
    0xA5, 0x1F, 0x00, 0x10, 0x15, 0x01, 0x07, 0x4E, 0x1C, 0xAB, 0xA1,
    0x02, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x03, 0x0C, 0x00, 0x00, 0x14, 0x80, 0x00, 0x57, 0x00, 0x00, 0xFB, 0x2E,
    0xF6, 0xCC, 0x82, 0xEB,
    0x58, 0x15};
// Same reply from a logger that appends "00 00" after the Modbus CRC.
static const uint8_t kReplyDoubleCrc[] = {
    0xA5, 0x21, 0x00, 0x10, 0x15, 0x01, 0x07, 0x4E, 0x1C, 0xAB, 0xA1,
    0x02, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x03, 0x0C, 0x00, 0x00, 0x14, 0x80, 0x00, 0x57, 0x00, 0x00, 0xFB, 0x2E,
    0xF6, 0xCC, 0x82, 0xEB, 0x00, 0x00,
    0x5A, 0x15};
// Same reply carrying sequence 2 (a late answer to an earlier request).
static const uint8_t kReplyWrongSequence[] = {
    0xA5, 0x1F, 0x00, 0x10, 0x15, 0x02, 0x07, 0x4E, 0x1C, 0xAB, 0xA1,
    0x02, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x03, 0x0C, 0x00, 0x00, 0x14, 0x80, 0x00, 0x57, 0x00, 0x00, 0xFB, 0x2E,
    0xF6, 0xCC, 0x82, 0xEB,
    0x59, 0x15};
// kReply with its V5 checksum inverted.
static const uint8_t kReplyBadChecksum[] = {
    0xA5, 0x1F, 0x00, 0x10, 0x15, 0x01, 0x07, 0x4E, 0x1C, 0xAB, 0xA1,
    0x02, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x03, 0x0C, 0x00, 0x00, 0x14, 0x80, 0x00, 0x57, 0x00, 0x00, 0xFB, 0x2E,
    0xF6, 0xCC, 0x82, 0xEB,
    0xA7, 0x15};
// Logger heartbeat, control 0x4710.
static const uint8_t kHeartbeat[] = {
    0xA5, 0x01, 0x00, 0x10, 0x47, 0x05, 0x00, 0x4E, 0x1C, 0xAB, 0xA1, 0x00, 0x13, 0x15};
// Modbus exception 0x83 / code 2 (illegal data address).
static const uint8_t kReplyException[] = {
    0xA5, 0x13, 0x00, 0x10, 0x15, 0x01, 0x07, 0x4E, 0x1C, 0xAB, 0xA1,
    0x02, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x83, 0x02, 0xC0, 0xF1,
    0x30, 0x15};

static ExpectedReply expected(uint8_t sequence)
{
  ExpectedReply e;
  e.loggerSerial = kSerial;
  e.sequence = sequence;
  e.slaveId = 1;
  e.count = 6;
  return e;
}

static void checkRegisters(const uint16_t *r)
{
  CHECK(r[0] == 0);
  CHECK(r[1] == 5248);
  CHECK(r[2] == 87);
  CHECK(r[3] == 0);
  CHECK(static_cast<int16_t>(r[4]) == -1234);
  CHECK(static_cast<int16_t>(r[5]) == -2356);
}

static void testRequest()
{
  uint8_t frame[64];
  memset(frame, 0xEE, sizeof(frame));
  const size_t n = buildReadRequest(frame, sizeof(frame), kSerial, 1, 1, 0x024A, 6);
  CHECK(n == sizeof(kRequest));
  CHECK(n == kRequestFrameSize);
  CHECK(memcmp(frame, kRequest, sizeof(kRequest)) == 0);
  if (memcmp(frame, kRequest, sizeof(kRequest)) != 0)
  {
    for (size_t i = 0; i < n; i++)
      printf("%02X ", frame[i]);
    printf("\n");
  }
  CHECK(buildReadRequest(frame, kRequestFrameSize - 1, kSerial, 1, 1, 0x024A, 6) == 0);
  CHECK(buildReadRequest(frame, sizeof(frame), kSerial, 1, 1, 0x024A, 0) == 0);
  CHECK(modbusCrc16(kRequest + 26, 6) == 0xA6E5);
}

static void testValidReply()
{
  uint16_t regs[6] = {};
  ParseResult r = parseReadResponse(kReply, sizeof(kReply), expected(1), regs);
  CHECK(r.status == FrameStatus::OK);
  CHECK(r.consumed == sizeof(kReply));
  checkRegisters(regs);

  // Fed in pieces, the parser asks for more until the frame is whole.
  for (size_t cut = 0; cut < sizeof(kReply); cut++)
  {
    r = parseReadResponse(kReply, cut, expected(1), regs);
    CHECK(r.status == FrameStatus::NEED_MORE);
    CHECK(r.consumed == 0);
  }
}

static void testDoubleCrc()
{
  uint16_t regs[6] = {};
  const ParseResult r =
      parseReadResponse(kReplyDoubleCrc, sizeof(kReplyDoubleCrc), expected(1), regs);
  CHECK(r.status == FrameStatus::OK);
  CHECK(r.consumed == sizeof(kReplyDoubleCrc));
  checkRegisters(regs);
}

static void testWrongSequence()
{
  uint16_t regs[6] = {};
  const ParseResult r = parseReadResponse(kReplyWrongSequence,
                                          sizeof(kReplyWrongSequence), expected(1), regs);
  CHECK(r.status == FrameStatus::STALE_SEQUENCE);
  CHECK(r.consumed == sizeof(kReplyWrongSequence));
  CHECK(!isFatal(r.status));
  CHECK(regs[1] == 0); // nothing written
  // Byte 6 is not part of the match: kReply carries 0x07 there.
  CHECK(parseReadResponse(kReplyWrongSequence, sizeof(kReplyWrongSequence),
                          expected(2), regs)
            .status == FrameStatus::OK);
}

static void testBadChecksum()
{
  uint16_t regs[6] = {};
  const ParseResult r = parseReadResponse(kReplyBadChecksum,
                                          sizeof(kReplyBadChecksum), expected(1), regs);
  CHECK(r.status == FrameStatus::BAD_CHECKSUM);
  CHECK(isFatal(r.status));
}

static void testOtherFailures()
{
  uint16_t regs[6] = {};
  ExpectedReply wrongSerial = expected(1);
  wrongSerial.loggerSerial = kSerial + 1;
  CHECK(parseReadResponse(kReply, sizeof(kReply), wrongSerial, regs).status ==
        FrameStatus::BAD_SERIAL);

  ExpectedReply wrongSlave = expected(1);
  wrongSlave.slaveId = 2;
  CHECK(parseReadResponse(kReply, sizeof(kReply), wrongSlave, regs).status ==
        FrameStatus::BAD_MODBUS_FRAME);

  ExpectedReply wrongCount = expected(1);
  wrongCount.count = 5;
  CHECK(parseReadResponse(kReply, sizeof(kReply), wrongCount, regs).status ==
        FrameStatus::BAD_MODBUS_FRAME);

  // A Modbus CRC error inside an otherwise valid V5 frame.
  std::vector<uint8_t> broken(kReply, kReply + sizeof(kReply));
  broken[40] ^= 0x01;                                                     // CRC low byte
  broken[broken.size() - 2] = frameChecksum(broken.data(), broken.size()); // keep V5 valid
  CHECK(parseReadResponse(broken.data(), broken.size(), expected(1), regs).status ==
        FrameStatus::BAD_MODBUS_CRC);

  const ParseResult ex =
      parseReadResponse(kReplyException, sizeof(kReplyException), expected(1), regs);
  CHECK(ex.status == FrameStatus::MODBUS_EXCEPTION);
  CHECK(ex.exceptionCode == 0x02);
  CHECK(isFatal(ex.status));
}

static void testHeartbeatIsSkipped()
{
  // A heartbeat ahead of the reply in the same read: skip it, then parse.
  std::vector<uint8_t> stream(kHeartbeat, kHeartbeat + sizeof(kHeartbeat));
  stream.insert(stream.end(), kReply, kReply + sizeof(kReply));
  uint16_t regs[6] = {};
  ParseResult r = parseReadResponse(stream.data(), stream.size(), expected(1), regs);
  CHECK(r.status == FrameStatus::SKIPPED);
  CHECK(r.consumed == sizeof(kHeartbeat));
  CHECK(!isFatal(r.status));
  r = parseReadResponse(stream.data() + r.consumed, stream.size() - r.consumed,
                        expected(1), regs);
  CHECK(r.status == FrameStatus::OK);
  checkRegisters(regs);

  // Only its first five bytes arrived: already enough to know it is not ours.
  r = parseReadResponse(kHeartbeat, 5, expected(1), regs);
  CHECK(r.status == FrameStatus::SKIPPED);
  CHECK(r.consumed == sizeof(kHeartbeat));

  // Line noise ahead of a frame is dropped up to the next start byte.
  const uint8_t noise[] = {0x00, 0x15, 0x42, 0xA5};
  r = parseReadResponse(noise, sizeof(noise), expected(1), regs);
  CHECK(r.status == FrameStatus::RESYNC);
  CHECK(r.consumed == 3);
}

// Every register a decoder reads must sit inside one of its model's blocks:
// fill each register with its own address and check what comes out.
static void fillWithAddresses(DeyeModel model, std::vector<uint16_t> &regs)
{
  size_t n = 0;
  const RegisterBlock *blocks = deyeBlocks(model, n);
  regs.clear();
  for (size_t b = 0; b < n; b++)
    for (uint16_t i = 0; i < blocks[b].count; i++)
      regs.push_back(static_cast<uint16_t>(blocks[b].start + i));
  CHECK(regs.size() == deyeRegisterCount(model));
  CHECK(regs.size() <= kMaxDeyeRegisters);
}

static bool near(double a, double b)
{
  return a - b < 1e-6 && b - a < 1e-6;
}

static void testThreePhaseMap()
{
  std::vector<uint16_t> regs;
  fillWithAddresses(DeyeModel::THREE_PHASE, regs);
  DeyeReading d;
  CHECK(decodeDeye(DeyeModel::THREE_PHASE, regs.data(), regs.size(), d));
  CHECK(near(d.energyImport, (0x020A | (0x020B << 16)) / 10.0));
  CHECK(near(d.energyExport, (0x020C | (0x020D << 16)) / 10.0));
  CHECK(near(d.production, (0x0216 | (0x0217 << 16)) / 10.0));
  CHECK(near(d.batteryVoltage, 0x024B / 100.0));
  CHECK(d.soc == 0x024C);
  CHECK(d.batteryPower == 0x024E);
  CHECK(near(d.batteryCurrent, 0x024F / 100.0));
  CHECK(near(d.gridVoltage, 0x0256 / 10.0));
  CHECK(near(d.frequency, 0x0261 / 100.0));
  CHECK(d.grid == 0x026B);
  CHECK(d.load == 0x027C + 0x026B); // inverter output + grid CT (the UPS total is only the floor)
  CHECK(d.pv == 0x02A0 + 0x02A1 + 0x02A2 + 0x02A3);
  CHECK(!decodeDeye(DeyeModel::THREE_PHASE, regs.data(), regs.size() - 1, d));

  // Signs: a negative CT total is selling, a negative battery power charging.
  size_t n = 0;
  const RegisterBlock *blocks = deyeBlocks(DeyeModel::THREE_PHASE, n);
  CHECK(n == 9); // the ESPHome bridge's nine blocks
  CHECK(blocks[3].start == 0x024A && blocks[3].count == 6);
  for (size_t b = 0; b < n; b++)
    CHECK(blocks[b].count <= 14); // each block is one BLE request
  for (auto &r : regs)
    if (r == 0x026B)
      r = static_cast<uint16_t>(-1500);
    else if (r == 0x024E)
      r = static_cast<uint16_t>(-2000);
    else if (r == 0x024F)
      r = static_cast<uint16_t>(-3812);
  CHECK(decodeDeye(DeyeModel::THREE_PHASE, regs.data(), regs.size(), d));
  CHECK(d.grid == -1500);
  CHECK(d.batteryPower == -2000);
  CHECK(near(d.batteryCurrent, -38.12));
}

static void testSinglePhaseMap()
{
  std::vector<uint16_t> regs;
  fillWithAddresses(DeyeModel::SINGLE_PHASE, regs);
  DeyeReading d;
  CHECK(decodeDeye(DeyeModel::SINGLE_PHASE, regs.data(), regs.size(), d));
  CHECK(near(d.energyImport, (78 | (80 << 16)) / 10.0));
  CHECK(near(d.frequency, 79 / 100.0));
  CHECK(near(d.energyExport, (81 | (82 << 16)) / 10.0));
  CHECK(near(d.production, (96 | (97 << 16)) / 10.0));
  CHECK(near(d.gridVoltage, 150 / 10.0));
  CHECK(d.grid == 169);
  CHECK(d.load == 178);
  CHECK(near(d.batteryVoltage, 183 / 100.0));
  CHECK(d.soc == 184);
  CHECK(d.pv == 186 + 187 + 188 + 189);
  CHECK(d.batteryPower == 190);
  CHECK(near(d.batteryCurrent, 191 / 100.0));
}


// Everything in DeyeDetail, three-phase: each figure from the register the
// ESPHome bridge reads it from.
static void testThreePhaseDetail()
{
  std::vector<uint16_t> regs;
  fillWithAddresses(DeyeModel::THREE_PHASE, regs);
  DeyeReading r;
  CHECK(decodeDeye(DeyeModel::THREE_PHASE, regs.data(), regs.size(), r));
  const DeyeDetail &d = r.detail;
  CHECK(d.phases == 3);
  CHECK(near(d.today[COUNTER_PRODUCTION], 0x0211 / 10.0));
  CHECK(near(d.today[COUNTER_LOAD], 0x020E / 10.0));
  CHECK(near(d.today[COUNTER_BOUGHT], 0x0208 / 10.0));
  CHECK(near(d.today[COUNTER_SOLD], 0x0209 / 10.0));
  CHECK(near(d.today[COUNTER_BATTERY_CHARGE], 0x0202 / 10.0));
  CHECK(near(d.today[COUNTER_BATTERY_DISCHARGE], 0x0203 / 10.0));
  CHECK(near(d.total[COUNTER_PRODUCTION], r.production));
  CHECK(near(d.total[COUNTER_LOAD], (0x020F | (0x0210 << 16)) / 10.0));
  CHECK(near(d.total[COUNTER_BOUGHT], r.energyImport));
  CHECK(near(d.total[COUNTER_SOLD], r.energyExport));
  CHECK(near(d.total[COUNTER_BATTERY_CHARGE], (0x0204 | (0x0205 << 16)) / 10.0));
  CHECK(near(d.total[COUNTER_BATTERY_DISCHARGE], (0x0206 | (0x0207 << 16)) / 10.0));
  CHECK(near(d.dcTemperature, (0x021C - 1000) / 10.0));
  CHECK(near(d.acTemperature, (0x021D - 1000) / 10.0));
  CHECK(near(d.batteryTemperature, (0x024A - 1000) / 10.0));
  for (int p = 0; p < 3; p++)
  {
    CHECK(near(d.gridVoltage[p], (0x0256 + p) / 10.0));
    CHECK(d.externalCtPower[p] == 0x0268 + p);
    CHECK(d.gridPower[p] == 0x026E + p);
    CHECK(near(d.outputVoltage[p], (0x0273 + p) / 10.0));
    CHECK(d.inverterPower[p] == 0x0279 + p);
    CHECK(near(d.loadVoltage[p], (0x0284 + p) / 10.0));
    CHECK(d.loadPower[p] == (0x0279 + p) + (0x0268 + p)); // inverter + CT per phase
  }
  CHECK(d.hasInternalCt && d.internalCtPower == 0x025F);
  CHECK(d.externalCtPowerTotal == 0x026B && d.externalCtPowerTotal == r.grid);
  CHECK(d.gridPowerTotal == 0x0271);
  CHECK(d.inverterPowerTotal == 0x027C);
  CHECK(near(d.outputFrequency, 0x027E / 100.0));
  CHECK(d.hasUps && d.upsPower == 0x0283);
  for (int m = 0; m < 4; m++)
  {
    CHECK(d.pvPower[m] == 0x02A0 + m);
    CHECK(near(d.pvVoltage[m], (0x02A4 + 2 * m) / 10.0));
    CHECK(near(d.pvCurrent[m], (0x02A5 + 2 * m) / 10.0));
  }

  // Real values: a cold battery (below 0 °C) and a negative grid phase.
  for (auto &v : regs)
    if (v == 0x024A)
      v = 950; // -5.0 °C
    else if (v == 0x026E)
      v = static_cast<uint16_t>(-812);
  CHECK(decodeDeye(DeyeModel::THREE_PHASE, regs.data(), regs.size(), r));
  CHECK(near(r.detail.batteryTemperature, -5.0));
  CHECK(r.detail.gridPower[0] == -812);
}

static void testSinglePhaseDetail()
{
  std::vector<uint16_t> regs;
  fillWithAddresses(DeyeModel::SINGLE_PHASE, regs);
  DeyeReading r;
  CHECK(decodeDeye(DeyeModel::SINGLE_PHASE, regs.data(), regs.size(), r));
  const DeyeDetail &d = r.detail;
  CHECK(d.phases == 2);
  CHECK(near(d.today[COUNTER_PRODUCTION], 108 / 10.0));
  CHECK(near(d.today[COUNTER_LOAD], 84 / 10.0));
  CHECK(near(d.today[COUNTER_BOUGHT], 76 / 10.0));
  CHECK(near(d.today[COUNTER_SOLD], 77 / 10.0));
  CHECK(near(d.today[COUNTER_BATTERY_CHARGE], 70 / 10.0));
  CHECK(near(d.today[COUNTER_BATTERY_DISCHARGE], 71 / 10.0));
  CHECK(near(d.total[COUNTER_LOAD], (85 | (86 << 16)) / 10.0));
  CHECK(near(d.total[COUNTER_BATTERY_CHARGE], (72 | (73 << 16)) / 10.0));
  CHECK(near(d.total[COUNTER_BATTERY_DISCHARGE], (74 | (75 << 16)) / 10.0));
  CHECK(near(d.total[COUNTER_PRODUCTION], r.production));
  CHECK(near(d.dcTemperature, (90 - 1000) / 10.0));
  CHECK(near(d.acTemperature, (91 - 1000) / 10.0));
  CHECK(near(d.batteryTemperature, (182 - 1000) / 10.0));
  for (int p = 0; p < 2; p++)
  {
    CHECK(near(d.gridVoltage[p], (150 + p) / 10.0));
    CHECK(near(d.outputVoltage[p], (154 + p) / 10.0));
    CHECK(near(d.loadVoltage[p], (157 + p) / 10.0));
    CHECK(d.gridPower[p] == 167 + p);
    CHECK(d.externalCtPower[p] == 170 + p);
    CHECK(d.inverterPower[p] == 173 + p);
    CHECK(d.loadPower[p] == 176 + p);
  }
  CHECK(d.gridVoltage[2] == 0 && d.loadPower[2] == 0); // no L3
  CHECK(!d.hasInternalCt && !d.hasUps);
  CHECK(d.gridPowerTotal == 169 && d.gridPowerTotal == r.grid);
  CHECK(d.externalCtPowerTotal == 172);
  CHECK(d.inverterPowerTotal == 175);
  CHECK(near(d.outputFrequency, 193 / 100.0));
  for (int m = 0; m < 4; m++)
  {
    CHECK(d.pvPower[m] == 186 + m);
    CHECK(near(d.pvVoltage[m], (109 + 2 * m) / 10.0));
    CHECK(near(d.pvCurrent[m], (110 + 2 * m) / 10.0));
  }
  size_t n = 0;
  const RegisterBlock *blocks = deyeBlocks(DeyeModel::SINGLE_PHASE, n);
  CHECK(n == 6);
  (void)blocks;
}

// Overwrites one register of a three-phase poll, by address.
static void setRegister(std::vector<uint16_t> &regs, uint16_t address, int16_t value)
{
  size_t n = 0;
  const RegisterBlock *blocks = deyeBlocks(DeyeModel::THREE_PHASE, n);
  size_t base = 0;
  for (size_t b = 0; b < n; b++)
  {
    if (address >= blocks[b].start && address < blocks[b].start + blocks[b].count)
    {
      regs[base + (address - blocks[b].start)] = static_cast<uint16_t>(value);
      return;
    }
    base += blocks[b].count;
  }
  CHECK(false); // the address is not read
}

// The house load is the inverter's AC output plus the grid CT, floored at the
// UPS (backup-port) load. The home inverter after the regression report: UPS
// 49 W, inverter 2370 W, CT +144 W (buying), house about 2.5 kW.
static void testThreePhaseLoad()
{
  std::vector<uint16_t> regs;
  fillWithAddresses(DeyeModel::THREE_PHASE, regs);
  DeyeReading r;
  for (uint16_t a = 0x028A; a <= 0x028D; a++)
    setRegister(regs, a, 0);
  setRegister(regs, 0x0280, 0);
  setRegister(regs, 0x0281, 0);
  setRegister(regs, 0x0282, 49);
  setRegister(regs, 0x0283, 49);
  setRegister(regs, 0x0279, 1139);
  setRegister(regs, 0x027A, 765);
  setRegister(regs, 0x027B, 466);
  setRegister(regs, 0x027C, 2370);
  setRegister(regs, 0x0268, 53);
  setRegister(regs, 0x0269, 37);
  setRegister(regs, 0x026A, 54);
  setRegister(regs, 0x026B, 144);
  CHECK(decodeDeye(DeyeModel::THREE_PHASE, regs.data(), regs.size(), r));
  CHECK(r.load == 2514);
  CHECK(r.detail.loadPower[0] == 1192 && r.detail.loadPower[1] == 802 && r.detail.loadPower[2] == 520);
  CHECK(r.detail.upsPower == 49);

  // Selling to the grid: a negative CT is taken off the inverter output.
  setRegister(regs, 0x026B, static_cast<uint16_t>(-690));
  CHECK(decodeDeye(DeyeModel::THREE_PHASE, regs.data(), regs.size(), r));
  CHECK(r.load == 1680);

  // Charging the battery from the grid at night: inverter -300 W (negative),
  // CT +350 W, house 50 W; never below the UPS load.
  setRegister(regs, 0x027C, static_cast<uint16_t>(-300));
  setRegister(regs, 0x026B, 350);
  CHECK(decodeDeye(DeyeModel::THREE_PHASE, regs.data(), regs.size(), r));
  CHECK(r.load == 50);
  setRegister(regs, 0x026B, 100);
  CHECK(decodeDeye(DeyeModel::THREE_PHASE, regs.data(), regs.size(), r));
  CHECK(r.load == 49); // -200 W would be below the UPS: the UPS is the floor

  // Inverter and CT both 0 (standby, or off grid): the UPS total, then its
  // phase sum, then the old load register.
  setRegister(regs, 0x027C, 0);
  setRegister(regs, 0x026B, 0);
  CHECK(decodeDeye(DeyeModel::THREE_PHASE, regs.data(), regs.size(), r));
  CHECK(r.load == 49);
  setRegister(regs, 0x0283, 0);
  CHECK(decodeDeye(DeyeModel::THREE_PHASE, regs.data(), regs.size(), r));
  CHECK(r.load == 49); // the phase sum
  setRegister(regs, 0x0282, 0);
  setRegister(regs, 0x028D, 600);
  CHECK(decodeDeye(DeyeModel::THREE_PHASE, regs.data(), regs.size(), r));
  CHECK(r.load == 600);
  setRegister(regs, 0x028D, 0);
  CHECK(decodeDeye(DeyeModel::THREE_PHASE, regs.data(), regs.size(), r));
  CHECK(r.load == 0);
}

// The bench case: L3 at 254 V while the inverter has left the grid.
static void testGridStop()
{
  DeyeReading r;
  memset(&r, 0, sizeof(r));
  bool stopped = true;
  CHECK(!deyeGridStop(r, nullptr, stopped)); // no per-phase voltages: unknown
  CHECK(stopped);
  r.detail.phases = 3;
  r.detail.gridVoltage[0] = 236.0;
  r.detail.gridVoltage[1] = 241.5;
  r.detail.gridVoltage[2] = 254.0;

  // With the status read: the grid relay decides, whatever the readings say.
  DeyeStatus st;
  memset(&st, 0, sizeof(st));
  st.gridRelay = false;
  r.load = 640; // the UPS keeps feeding the house off grid
  CHECK(deyeGridStop(r, &st, stopped) && stopped);
  st.gridRelay = true; // connected: not stopped, even with load and grid at 0
  r.load = 0;
  CHECK(deyeGridStop(r, &st, stopped) && !stopped);
  st.gridRelay = false;
  r.detail.gridVoltage[2] = 252.9; // relay open but no overvoltage
  CHECK(deyeGridStop(r, &st, stopped) && !stopped);
  r.detail.gridVoltage[2] = kGridStopVoltage; // the limit counts
  CHECK(deyeGridStop(r, &st, stopped) && stopped);

  // The home inverter at 12:18: 248.8 V on L3, connected, load 1.04 kW.
  r.detail.gridVoltage[2] = 248.8;
  st.gridRelay = true;
  r.load = 1039;
  r.grid = 21;
  CHECK(deyeGridStop(r, &st, stopped) && !stopped);

  // Without a status: only when nothing moves anywhere.
  r.detail.gridVoltage[2] = 254.0;
  r.load = 0;
  r.grid = 0;
  CHECK(deyeGridStop(r, nullptr, stopped) && stopped);
  r.detail.upsPower = 1039; // the UPS is feeding the house: not stopped
  CHECK(deyeGridStop(r, nullptr, stopped) && !stopped);
  r.detail.upsPower = 0;
  r.detail.inverterPowerTotal = 900;
  CHECK(deyeGridStop(r, nullptr, stopped) && !stopped);
  r.detail.inverterPowerTotal = 0;
  r.load = 640; // still feeding the house: not stopped
  CHECK(deyeGridStop(r, nullptr, stopped) && !stopped);
  r.load = 0;
  r.grid = -15;
  CHECK(deyeGridStop(r, nullptr, stopped) && !stopped);
  r.grid = 0;
  // Split-phase: only L1/L2 count, whatever sits in the unused L3 slot.
  r.detail.phases = 2;
  r.detail.gridVoltage[1] = 241.0;
  CHECK(deyeGridStop(r, nullptr, stopped) && !stopped);
  r.detail.gridVoltage[1] = 253.4;
  CHECK(deyeGridStop(r, nullptr, stopped) && stopped);
}

static void testSerial()
{
  // "2306123456" as the inverter stores it: two characters per register.
  const uint16_t regs[] = {0x3233, 0x3036, 0x3132, 0x3334, 0x3536};
  char sn[kDeyeSerialSize];
  CHECK(decodeDeyeSerial(regs, 5, sn) && strcmp(sn, "2306123456") == 0);
  const uint16_t padded[] = {0x4142, 0x3132, 0x3300, 0x0000, 0x0000};
  CHECK(decodeDeyeSerial(padded, 5, sn) && strcmp(sn, "AB123") == 0);
  const uint16_t spaces[] = {0x4142, 0x3220, 0x2020, 0x2020, 0x2020};
  CHECK(decodeDeyeSerial(spaces, 5, sn) && strcmp(sn, "AB2") == 0);
  const uint16_t empty[] = {0, 0, 0, 0, 0};
  CHECK(!decodeDeyeSerial(empty, 5, sn) && sn[0] == 0);
  const uint16_t garbage[] = {0x3132, 0x0133, 0x3435, 0x3637, 0x3839};
  CHECK(!decodeDeyeSerial(garbage, 5, sn) && sn[0] == 0);
  const uint16_t quote[] = {0x3132, 0x2233, 0x3435, 0x3637, 0x3839};
  CHECK(!decodeDeyeSerial(quote, 5, sn));
  CHECK(!decodeDeyeSerial(regs, 4, sn));
  CHECK(kDeyeSerialBlock.start == 3 && kDeyeSerialBlock.count == 5);
}

// Run state, alarm and fault words: every address inside the status blocks,
// and the Fxx numbering of the fault bits.
static void testStatusMap(DeyeModel model, uint16_t runState, uint16_t alarm,
                          uint16_t relay)
{
  size_t n = 0;
  const RegisterBlock *blocks = deyeStatusBlocks(model, n);
  std::vector<uint16_t> regs;
  for (size_t b = 0; b < n; b++)
    for (uint16_t i = 0; i < blocks[b].count; i++)
      regs.push_back(static_cast<uint16_t>(blocks[b].start + i));
  CHECK(regs.size() == deyeStatusRegisterCount(model));
  CHECK(regs.size() <= kMaxDeyeStatusRegisters);
  DeyeStatus st;
  CHECK(decodeDeyeStatus(model, regs.data(), regs.size(), st));
  CHECK(st.runState == runState);
  CHECK(st.alarm[0] == alarm && st.alarm[1] == alarm + 1);
  for (uint16_t i = 0; i < 4; i++)
    CHECK(st.fault[i] == alarm + 2 + i);
  CHECK(st.relay == relay);
  CHECK(!decodeDeyeStatus(model, regs.data(), regs.size() - 1, st));

  // The grid relay: bit 2 of the 3P relay word (4..7 and 12..15 have it), any
  // non-zero value on the 1P.
  const bool single = model == DeyeModel::SINGLE_PHASE;
  const struct
  {
    uint16_t word;
    bool threePhase;
    bool singlePhase;
  } cases[] = {{0, false, false}, {1, false, true}, {3, false, true},
               {4, true, true},   {5, true, true},  {7, true, true},
               {8, false, true},  {12, true, true}, {0x000B, false, true}};
  size_t at = regs.size();
  for (size_t i = 0; i < regs.size(); i++)
    if (regs[i] == relay)
      at = i;
  CHECK(at < regs.size());
  for (const auto &c : cases)
  {
    regs[at] = c.word;
    CHECK(decodeDeyeStatus(model, regs.data(), regs.size(), st));
    CHECK(st.gridRelay == (single ? c.singlePhase : c.threePhase));
    // GEN relay: bit 3 of the same word on the 3P; not in these blocks on the 1P.
    CHECK(st.hasGenRelay == !single);
    CHECK(st.genRelay == (!single && (c.word & 8) != 0));
  }
}

// The GEN port: nothing of it reaches an inverter that never used it, and
// its own registers are a separate, optional read.
static void testGenPort()
{
  // The main maps: no extra block for anybody, every block one BLE request,
  // and nothing the reference maps leave undefined (1P 93 and 94).
  size_t n = 0;
  const RegisterBlock *blocks = deyeBlocks(DeyeModel::THREE_PHASE, n);
  CHECK(n == 9);
  CHECK(deyeRegisterCount(DeyeModel::THREE_PHASE) <= kMaxDeyeRegisters);
  blocks = deyeBlocks(DeyeModel::SINGLE_PHASE, n);
  CHECK(n == 6);
  for (size_t b = 0; b < n; b++)
    for (uint16_t undefined : {93, 94})
      CHECK(!(undefined >= blocks[b].start && undefined < blocks[b].start + blocks[b].count));

  for (DeyeModel model : {DeyeModel::THREE_PHASE, DeyeModel::SINGLE_PHASE})
  {
    const bool single = model == DeyeModel::SINGLE_PHASE;
    std::vector<uint16_t> regs;
    fillWithAddresses(model, regs);
    DeyeReading r;
    CHECK(decodeDeye(model, regs.data(), regs.size(), r));
    // Every register holds its address: the GEN counters are not zero.
    CHECK(r.detail.hasGen && !r.detail.hasGenExtras);
    CHECK(r.detail.genPhases == (single ? 1 : 3));
    CHECK(deyeWantsGen(model, r.detail, nullptr));
    if (single)
    {
      CHECK(near(r.detail.total[COUNTER_GEN], (92 | (95 << 16)) / 10.0));
      CHECK(near(r.detail.genVoltage[0], 181 / 10.0));
      CHECK(r.detail.genPowerTotal == 166);
    }
    else
    {
      CHECK(near(r.detail.today[COUNTER_GEN], 0x0218 / 10.0));
      CHECK(near(r.detail.total[COUNTER_GEN], (0x0219 | (0x021A << 16)) / 10.0));
    }

    // An unused port: counters and power at zero, whatever the voltage says.
    for (uint16_t address : {0x0218, 0x0219, 0x021A, 92, 95, 166})
      for (auto &v : regs)
        if (v == address)
          v = 0;
    CHECK(decodeDeye(model, regs.data(), regs.size(), r));
    CHECK(!r.detail.hasGen);
    CHECK(!deyeWantsGen(model, r.detail, nullptr));
    DeyeStatus st;
    memset(&st, 0, sizeof(st));
    CHECK(!deyeWantsGen(model, r.detail, &st));
    // 3P: the relay closes before any energy is counted.
    st.hasGenRelay = true;
    st.genRelay = true;
    CHECK(deyeWantsGen(model, r.detail, &st) == !single);

    // The optional read.
    size_t genBlockCount = 0;
    const RegisterBlock *gen = deyeGenBlocks(model, genBlockCount);
    std::vector<uint16_t> genRegs;
    for (size_t b = 0; b < genBlockCount; b++)
    {
      CHECK(gen[b].count <= 14);
      for (uint16_t i = 0; i < gen[b].count; i++)
        genRegs.push_back(static_cast<uint16_t>(gen[b].start + i));
    }
    CHECK(genRegs.size() == deyeGenRegisterCount(model));
    CHECK(genRegs.size() <= kMaxDeyeGenRegisters);
    memset(&st, 0, sizeof(st));
    CHECK(!decodeDeyeGen(model, genRegs.data(), genRegs.size() - 1, r.detail, st));
    CHECK(!r.detail.hasGen);
    CHECK(decodeDeyeGen(model, genRegs.data(), genRegs.size(), r.detail, st));
    CHECK(r.detail.hasGen && r.detail.hasGenExtras);
    if (single)
    {
      CHECK(near(r.detail.today[COUNTER_GEN], 62 / 10.0));
      CHECK(st.hasGenRelay && !st.genRelay); // 195 = 0x00C3: bit 8 clear
      genRegs.back() = 0x0100;
      CHECK(decodeDeyeGen(model, genRegs.data(), genRegs.size(), r.detail, st));
      CHECK(st.genRelay);
    }
    else
    {
      for (int p = 0; p < 3; p++)
      {
        CHECK(near(r.detail.genVoltage[p], (0x0295 + p) / 10.0));
        CHECK(r.detail.genPower[p] == 0x0298 + p);
      }
      CHECK(r.detail.genPowerTotal == 0x029B);
      genRegs[6] = static_cast<uint16_t>(-900); // feeding a smart load
      CHECK(decodeDeyeGen(model, genRegs.data(), genRegs.size(), r.detail, st));
      CHECK(r.detail.genPowerTotal == -900);
    }
  }

  // A read that keeps failing is tried three times, then left alone for 60 polls.
  ReadBackoff backoff;
  for (int i = 0; i < 2; i++)
  {
    CHECK(backoff.due());
    backoff.result(false);
  }
  CHECK(backoff.due());
  backoff.result(true); // a success in between starts the count again
  for (int i = 0; i < 3; i++)
  {
    CHECK(backoff.due());
    backoff.result(false);
  }
  for (int i = 0; i < ReadBackoff::kSkipPolls; i++)
    CHECK(!backoff.due());
  CHECK(backoff.due());
}

static void testFaultCodes()
{
  DeyeStatus st;
  memset(&st, 0, sizeof(st));
  uint8_t codes[8];
  CHECK(deyeFaultCodes(st, codes, sizeof(codes)) == 0);
  // Bits 6 and 12 of the first word, bit 63 of the last: F07, F13, F64.
  st.fault[0] = 0x1040;
  st.fault[3] = 0x8000;
  CHECK(deyeFaultCodes(st, codes, sizeof(codes)) == 3);
  CHECK(codes[0] == 7 && codes[1] == 13 && codes[2] == 64);
  CHECK(deyeFaultCodes(st, codes, 2) == 2);
  st.fault[1] = 0xFFFF;
  CHECK(deyeFaultCodes(st, codes, sizeof(codes)) == sizeof(codes));
}

static void testModelText()
{
  DeyeModel m = DeyeModel::THREE_PHASE;
  CHECK(deyeModelFromText("1P", m) && m == DeyeModel::SINGLE_PHASE);
  CHECK(deyeModelFromText("3P", m) && m == DeyeModel::THREE_PHASE);
  CHECK(!deyeModelFromText("3p", m));
  CHECK(!deyeModelFromText("", m));
  CHECK(!deyeModelFromText(nullptr, m));
  CHECK(strcmp(deyeModelText(DeyeModel::SINGLE_PHASE), "1P") == 0);
  CHECK(strcmp(deyeModelText(DeyeModel::THREE_PHASE), "3P") == 0);
}

static void testHostValidation()
{
  CHECK(validLoggerHost("192.168.1.50"));
  CHECK(validLoggerHost("deye-logger.lan"));
  CHECK(validLoggerHost("a"));
  char longest[kMaxHostLength + 2];
  memset(longest, 'a', sizeof(longest));
  longest[kMaxHostLength] = 0;
  CHECK(validLoggerHost(longest));
  longest[kMaxHostLength] = 'a';
  longest[kMaxHostLength + 1] = 0;
  CHECK(!validLoggerHost(longest));
  CHECK(!validLoggerHost(""));
  CHECK(!validLoggerHost(nullptr));
  CHECK(!validLoggerHost("192.168.1.50:8899"));
  CHECK(!validLoggerHost("host name"));
  CHECK(!validLoggerHost("http://x"));
  CHECK(!validLoggerHost("-x"));
  CHECK(!validLoggerHost("x."));
}

int main()
{
  testHostValidation();
  testRequest();
  testValidReply();
  testDoubleCrc();
  testWrongSequence();
  testBadChecksum();
  testOtherFailures();
  testHeartbeatIsSkipped();
  testThreePhaseMap();
  testSinglePhaseMap();
  testThreePhaseDetail();
  testSinglePhaseDetail();
  testThreePhaseLoad();
  testGridStop();
  testSerial();
  testStatusMap(DeyeModel::THREE_PHASE, 0x01F4, 0x0229, 0x0228);
  testStatusMap(DeyeModel::SINGLE_PHASE, 59, 101, 194);
  testGenPort();
  testFaultCodes();
  testModelText();
  if (failures)
  {
    printf("%d check(s) failed\n", failures);
    return 1;
  }
  printf("solarman v5: all checks passed\n");
  return 0;
}
