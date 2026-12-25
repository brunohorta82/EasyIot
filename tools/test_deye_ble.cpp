// Host test of the Deye WiBLE (Bluetooth LE) protocol and its use of the
// shared register map:
//   g++ -std=c++11 -Wall -Wextra -O1 -fsanitize=address,undefined -Iinclude
//       tools/test_deye_ble.cpp src/DeyeBleProtocol.cpp src/SolarmanV5.cpp -o t && ./t
// (one command; no trailing backslash here, GCC's -Werror=comment rejects it)
// tools/test_deye_ble.py builds and runs it as part of the unittest suite.
//
// The commands below are the nine block frames of the ESPHome bridge that
// reads the owner's inverter today, with their CRCs computed independently
// (Python), never with the functions under test.
#include "../include/DeyeBleProtocol.h"
#include "../include/SolarmanV5.h"
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

using namespace deyeble;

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

static ReplyStatus feedText(ReplyAssembler &a, const char *text)
{
  return a.feed(reinterpret_cast<const uint8_t *>(text), strlen(text));
}

static bool near(double a, double b)
{
  return a - b < 1e-6 && b - a < 1e-6;
}

static void testCommands()
{
  struct
  {
    uint16_t start;
    uint16_t count;
    const char *expected;
  } cases[] = {
      {0x0202, 12, "AT+INVDATA=8,01030202000CE5B7\r\n"},
      {0x020E, 13, "AT+INVDATA=8,0103020E000DE474\r\n"},
      {0x021C, 2, "AT+INVDATA=8,0103021C00020475\r\n"},
      {0x024A, 6, "AT+INVDATA=8,0103024A0006E5A6\r\n"},
      {0x0256, 12, "AT+INVDATA=8,01030256000CA467\r\n"},
      {0x0265, 13, "AT+INVDATA=8,0103026500" "0D95A8\r\n"},
      {0x0273, 12, "AT+INVDATA=8,01030273000CB5AC\r\n"},
      {0x0280, 14, "AT+INVDATA=8,01030280000EC45E\r\n"},
      {0x02A0, 12, "AT+INVDATA=8,010302A0000C4455\r\n"},
      {0x01F4, 1, "AT+INVDATA=8,010301F40001C404\r\n"},
      {0x0229, 6, "AT+INVDATA=8,01030229000615B8\r\n"},
      {0x0228, 7, "AT+INVDATA=8,01030228000785B8\r\n"}, // relay + alarms + faults
      {0x0003, 5, "AT+INVDATA=8,01030003000575C9\r\n"}, // serial number
      {0x0295, 7, "AT+INVDATA=8,010302950007159C\r\n"}, // GEN port, only while in use
  };
  for (const auto &c : cases)
  {
    char out[kCommandCapacity];
    const size_t n = buildReadCommand(out, sizeof(out), 1, c.start, c.count);
    CHECK(n == strlen(c.expected));
    CHECK(strcmp(out, c.expected) == 0);
  }
  char out[kCommandCapacity];
  CHECK(buildReadCommand(out, sizeof(out), 1, 0x0280, 0) == 0);
  CHECK(buildReadCommand(out, sizeof(out), 1, 0x0280, kMaxRegistersPerRead + 1) == 0);
  CHECK(buildReadCommand(out, 31, 1, 0x0280, 14) == 0); // no room for the terminator
  CHECK(buildReadCommand(nullptr, sizeof(out), 1, 0x0280, 14) == 0);

  // The shared 3P map is exactly the bridge's nine blocks, in its order.
  size_t n = 0;
  const solarman::RegisterBlock *blocks = solarman::deyeBlocks(solarman::DeyeModel::THREE_PHASE, n);
  CHECK(n == 9);
  for (size_t i = 0; i < n && i < 9; i++)
    CHECK(blocks[i].start == cases[i].start && blocks[i].count == cases[i].count);
}

// Battery block 0x024A x 6: registers 0, 5248, 87, 0, -1234, -2356 (the reply
// the Solarman host test also uses, CRC 0xEB82).
static const char kBatteryReply[] = "+ok=01030C0000148000570000FB2EF6CC82EB\r\n";

static void testReassembly()
{
  ReplyAssembler a;
  // Whole reply in one notification.
  CHECK(feedText(a, kBatteryReply) == ReplyStatus::OK);
  CHECK(a.length() == 17);
  CHECK(a.bytes()[2] == 0x0C);

  // Split across 20-byte notifications (a 23-byte ATT MTU), with the line
  // terminator arriving on its own.
  a.reset();
  const size_t total = strlen(kBatteryReply) - 2;
  size_t i = 0;
  ReplyStatus last = ReplyStatus::NEED_MORE;
  while (i < total)
  {
    const size_t n = total - i < 20 ? total - i : 20;
    last = a.feed(reinterpret_cast<const uint8_t *>(kBatteryReply) + i, n);
    i += n;
    if (i < total)
      CHECK(last == ReplyStatus::NEED_MORE);
  }
  CHECK(last == ReplyStatus::OK); // complete by its own byte count
  CHECK(feedText(a, "\r\n") == ReplyStatus::OK); // ignored once done

  // One byte at a time, lower case, after a stray blank line.
  a.reset();
  const char *lower = "\r\n+OK=01030c0000148000570000fb2ef6cc82eb\r\n";
  for (const char *p = lower; *p; p++)
  {
    const ReplyStatus s = a.feed(reinterpret_cast<const uint8_t *>(p), 1);
    if (p[1] == 0 || p[1] == '\r' || p[1] == '\n')
      continue;
    if (a.length() < 17)
      CHECK(s == ReplyStatus::NEED_MORE);
  }
  CHECK(a.length() == 17);

  // Trailing bytes after the CRC are not part of the frame.
  a.reset();
  CHECK(feedText(a, "+ok=01030C0000148000570000FB2EF6CC82EB0000\r\n") == ReplyStatus::OK);
  CHECK(a.length() == 17);

  // Exception reply: 5 bytes.
  a.reset();
  CHECK(feedText(a, "+ok=018302C0F1\r\n") == ReplyStatus::OK);
  CHECK(a.length() == 5);

  // Error line, ended.
  a.reset();
  CHECK(feedText(a, "+ERR=-1") == ReplyStatus::NEED_MORE);
  CHECK(feedText(a, "\r\n") == ReplyStatus::REFUSED);

  // A line that ends before the frame does.
  a.reset();
  CHECK(feedText(a, "+ok=01030C0000\r\n") == ReplyStatus::TRUNCATED);
  a.reset();
  CHECK(feedText(a, "+ok=01030C000\r\n") == ReplyStatus::TRUNCATED);

  // Not hex.
  a.reset();
  CHECK(feedText(a, "+ok=01G3") == ReplyStatus::BAD_HEX);

  // Endless text.
  a.reset();
  std::string flood = "+ok=01037F";
  while (flood.size() < ReplyAssembler::kMaxText + 10)
    flood += "00";
  CHECK(feedText(a, flood.c_str()) == ReplyStatus::TOO_LONG);
}

static void parse(const char *text, ReplyAssembler &a)
{
  a.reset();
  feedText(a, text);
}

static void testModbusReply()
{
  ReplyAssembler a;
  uint16_t regs[14] = {0};
  uint8_t code = 0xFF;
  parse(kBatteryReply, a);
  CHECK(parseReadReply(a.bytes(), a.length(), 1, 6, regs, code) == ModbusStatus::OK);
  CHECK(regs[0] == 0 && regs[1] == 5248 && regs[2] == 87 && regs[3] == 0);
  CHECK(static_cast<int16_t>(regs[4]) == -1234);
  CHECK(static_cast<int16_t>(regs[5]) == -2356);
  CHECK(code == 0);
  // A late reply for another block size.
  CHECK(parseReadReply(a.bytes(), a.length(), 1, 12, regs, code) == ModbusStatus::OTHER_SIZE);
  // Another slave.
  CHECK(parseReadReply(a.bytes(), a.length(), 2, 6, regs, code) == ModbusStatus::BAD_FRAME);
  // A corrupted register.
  parse("+ok=01030C0000148100570000FB2EF6CC82EB\r\n", a);
  CHECK(parseReadReply(a.bytes(), a.length(), 1, 6, regs, code) == ModbusStatus::BAD_CRC);
  // Exception 02 (illegal address).
  parse("+ok=018302C0F1\r\n", a);
  CHECK(parseReadReply(a.bytes(), a.length(), 1, 6, regs, code) == ModbusStatus::EXCEPTION);
  CHECK(code == 2);
  // Run state 3 (alarm).
  parse("+ok=0103020003F845\r\n", a);
  CHECK(parseReadReply(a.bytes(), a.length(), 1, 1, regs, code) == ModbusStatus::OK);
  CHECK(regs[0] == 3);
}

// The stick in software: answers each command from a register file, which is
// what the worker's loop does over the air.
struct FakeStick
{
  uint16_t value(uint16_t address) const { return address; }
  std::string answer(const char *command) const
  {
    // "AT+INVDATA=8," + 8 bytes of hex.
    unsigned int b[8];
    sscanf(command + 13, "%2x%2x%2x%2x%2x%2x%2x%2x", &b[0], &b[1], &b[2], &b[3],
           &b[4], &b[5], &b[6], &b[7]);
    const uint16_t start = static_cast<uint16_t>(b[2] << 8 | b[3]);
    const uint16_t count = static_cast<uint16_t>(b[4] << 8 | b[5]);
    std::vector<uint8_t> frame = {static_cast<uint8_t>(b[0]), 0x03,
                                  static_cast<uint8_t>(2 * count)};
    for (uint16_t i = 0; i < count; i++)
    {
      frame.push_back(static_cast<uint8_t>(value(start + i) >> 8));
      frame.push_back(static_cast<uint8_t>(value(start + i) & 0xFF));
    }
    const uint16_t crc = solarman::modbusCrc16(frame.data(), frame.size());
    frame.push_back(crc & 0xFF);
    frame.push_back(crc >> 8);
    std::string text = "+ok=";
    char hex[3];
    for (uint8_t x : frame)
    {
      snprintf(hex, sizeof(hex), "%02X", x);
      text += hex;
    }
    return text + "\r\n";
  }
};

// Reads a model's blocks the way DeyeBle.cpp does (split to 14 registers,
// one command each) and decodes them with the shared map.
static void testPollThroughTheSharedMap(solarman::DeyeModel model)
{
  FakeStick stick;
  size_t blockCount = 0;
  const solarman::RegisterBlock *blocks = solarman::deyeBlocks(model, blockCount);
  std::vector<uint16_t> regs;
  size_t commands = 0;
  for (size_t b = 0; b < blockCount; b++)
  {
    for (uint16_t done = 0; done < blocks[b].count;)
    {
      uint16_t count = blocks[b].count - done;
      if (count > kMaxRegistersPerRead)
        count = kMaxRegistersPerRead;
      char command[kCommandCapacity];
      CHECK(buildReadCommand(command, sizeof(command), 1, blocks[b].start + done, count) > 0);
      commands++;
      const std::string reply = stick.answer(command);
      ReplyAssembler a;
      // Deliver it in 20-byte notifications.
      ReplyStatus s = ReplyStatus::NEED_MORE;
      for (size_t i = 0; i < reply.size() && s == ReplyStatus::NEED_MORE; i += 20)
        s = a.feed(reinterpret_cast<const uint8_t *>(reply.data()) + i,
                   reply.size() - i < 20 ? reply.size() - i : 20);
      CHECK(s == ReplyStatus::OK);
      uint16_t chunk[kMaxRegistersPerRead];
      uint8_t code = 0;
      CHECK(parseReadReply(a.bytes(), a.length(), 1, count, chunk, code) == ModbusStatus::OK);
      regs.insert(regs.end(), chunk, chunk + count);
      done += count;
    }
  }
  CHECK(regs.size() == solarman::deyeRegisterCount(model));
  solarman::DeyeReading d;
  CHECK(solarman::decodeDeye(model, regs.data(), regs.size(), d));
  if (model == solarman::DeyeModel::THREE_PHASE)
  {
    CHECK(commands == 9); // the bridge's nine blocks, one request each: the GEN port adds none
    CHECK(d.detail.phases == 3);
    CHECK(d.detail.gridPowerTotal == 0x0271);
    CHECK(d.detail.inverterPowerTotal == 0x027C);
    CHECK(near(d.detail.dcTemperature, (0x021C - 1000) / 10.0));
    CHECK(near(d.detail.gridVoltage[2], 0x0258 / 10.0));
    CHECK(d.load == 0x027C + 0x026B); // inverter output + grid CT
    CHECK(d.grid == 0x026B);
    CHECK(d.batteryPower == 0x024E);
    CHECK(d.soc == 0x024C);
    CHECK(d.pv == 0x02A0 + 0x02A1 + 0x02A2 + 0x02A3);
    CHECK(near(d.energyImport, (0x020A | (0x020B << 16)) / 10.0));
  }
  else
  {
    CHECK(commands == 8); // six blocks; 17 goes as 14 + 3 and 28 as 14 + 14
    CHECK(d.detail.phases == 2);
    CHECK(d.detail.externalCtPowerTotal == 172);
    CHECK(near(d.detail.outputFrequency, 193 / 100.0));
    CHECK(d.grid == 169);
    CHECK(d.load == 178);
    CHECK(d.batteryPower == 190);
    CHECK(d.pv == 186 + 187 + 188 + 189);
  }
}

static void testAddresses()
{
  char out[kAddressTextSize];
  CHECK(normaliseAddress("aa:bb:cc:dd:ee:0f", out) && strcmp(out, "AA:BB:CC:DD:EE:0F") == 0);
  CHECK(normaliseAddress("AA-BB-CC-DD-EE-FF", out) && strcmp(out, "AA:BB:CC:DD:EE:FF") == 0);
  CHECK(normaliseAddress("", out) && out[0] == 0);
  CHECK(!normaliseAddress("AA:BB-CC:DD:EE:FF", out)); // mixed separators
  CHECK(!normaliseAddress("AA:BB:CC:DD:EE", out));
  CHECK(!normaliseAddress("AA:BB:CC:DD:EE:FG", out));
  CHECK(!normaliseAddress("AABBCCDDEEFF", out));
  CHECK(!normaliseAddress("AA:BB:CC:DD:EE:FF:", out));
  CHECK(!normaliseAddress(nullptr, out));
  CHECK(sameAddress("aa:bb:cc:dd:ee:ff", "AA-BB-CC-DD-EE-FF"));
  CHECK(!sameAddress("aa:bb:cc:dd:ee:ff", "aa:bb:cc:dd:ee:fe"));
  CHECK(!sameAddress("", ""));

  CHECK(validNameFilter(""));
  CHECK(validNameFilter("2712345678"));
  CHECK(validNameFilter("DEYE 0001-A"));
  CHECK(!validNameFilter("a\"b"));
  CHECK(!validNameFilter("a\\b"));
  CHECK(!validNameFilter("tab\there"));
  CHECK(validNameFilter("0123456789012345678901234567890"));   // 31
  CHECK(!validNameFilter("01234567890123456789012345678901")); // 32
  CHECK(!validNameFilter(nullptr));

  // With a filter: the advertised name must contain it, whatever the service.
  CHECK(advertisementMatches("DEYE2712345678", false, "2712345678"));
  CHECK(advertisementMatches("deye2712345678", true, "DEYE27"));
  CHECK(!advertisementMatches("DEYE2712345678", true, "9999"));
  CHECK(!advertisementMatches(nullptr, true, "27"));
  // Without one: the Deye service, or a name starting with DEYE.
  CHECK(advertisementMatches("", true, ""));
  CHECK(advertisementMatches("Deye00000001", false, nullptr));
  CHECK(!advertisementMatches("Shelly Plus", false, ""));
  CHECK(!advertisementMatches(nullptr, false, ""));
}

int main()
{
  testCommands();
  testReassembly();
  testModbusReply();
  testPollThroughTheSharedMap(solarman::DeyeModel::THREE_PHASE);
  testPollThroughTheSharedMap(solarman::DeyeModel::SINGLE_PHASE);
  testAddresses();
  if (failures)
  {
    printf("%d check(s) failed\n", failures);
    return 1;
  }
  printf("deye ble: all checks passed\n");
  return 0;
}
