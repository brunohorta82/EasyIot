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
  CHECK(d.load == 0x028D);
  CHECK(d.pv == 0x02A0 + 0x02A1 + 0x02A2 + 0x02A3);
  CHECK(!decodeDeye(DeyeModel::THREE_PHASE, regs.data(), regs.size() - 1, d));

  // Signs: a negative CT total is selling, a negative battery power charging.
  size_t n = 0;
  const RegisterBlock *blocks = deyeBlocks(DeyeModel::THREE_PHASE, n);
  CHECK(n == 7);
  CHECK(blocks[2].start == 0x024A && blocks[2].count == 6);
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

// Run state, alarm and fault words: every address inside the status blocks,
// and the Fxx numbering of the fault bits.
static void testStatusMap(DeyeModel model, uint16_t runState, uint16_t alarm)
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
  CHECK(!decodeDeyeStatus(model, regs.data(), regs.size() - 1, st));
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
  testStatusMap(DeyeModel::THREE_PHASE, 0x01F4, 0x0229);
  testStatusMap(DeyeModel::SINGLE_PHASE, 59, 101);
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
