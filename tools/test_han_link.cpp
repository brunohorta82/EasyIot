// Host test for include/HanLink.h: the line settings and meter type the
// EasyHAN build works out from an E-Redes meter's answers.
#include "HanLink.h"
#include <cstdio>

namespace
{
int failures = 0;

void expect(bool condition, const char *what)
{
  if (!condition)
  {
    std::printf("FAIL: %s\n", what);
    failures++;
  }
}
} // namespace

int main()
{
  using hanlink::Phases;
  using hanlink::StopBits;

  // Data, a Modbus exception or E-Redes' "access denied" are all the meter.
  expect(hanlink::meterAnswered(0x00), "success is an answer");
  expect(hanlink::meterAnswered(0x02), "illegal data address is an answer");
  expect(hanlink::meterAnswered(0x04), "device failure is an answer");
  expect(hanlink::meterAnswered(0x81), "access denied is an answer");
  // ModbusMaster's own errors are not.
  expect(!hanlink::meterAnswered(0xE0), "wrong slave id is not an answer");
  expect(!hanlink::meterAnswered(0xE1), "wrong function is not an answer");
  expect(!hanlink::meterAnswered(0xE2), "timeout is not an answer");
  expect(!hanlink::meterAnswered(0xE3), "bad CRC is not an answer");

  // Keep what works, swap 8N1/8N2 while the meter stays silent.
  expect(hanlink::nextStopBits(StopBits::ONE, 0x00) == StopBits::ONE, "8N1 kept after a reading");
  expect(hanlink::nextStopBits(StopBits::TWO, 0x00) == StopBits::TWO, "8N2 kept after a reading");
  expect(hanlink::nextStopBits(StopBits::ONE, 0x81) == StopBits::ONE, "8N1 kept when access is denied");
  expect(hanlink::nextStopBits(StopBits::ONE, 0xE2) == StopBits::TWO, "timeout on 8N1 tries 8N2");
  expect(hanlink::nextStopBits(StopBits::TWO, 0xE2) == StopBits::ONE, "timeout on 8N2 goes back to 8N1");
  expect(hanlink::nextStopBits(StopBits::ONE, 0xE3) == StopBits::TWO, "bad CRC on 8N1 tries 8N2");

  // EB3 from the L2 voltage (0x006E), in tenths of a volt.
  expect(hanlink::phasesFromVoltageL2(0x00, 2304) == Phases::THREE, "230.4 V on L2 is three-phase");
  expect(hanlink::phasesFromVoltageL2(0x00, 0) == Phases::SINGLE, "0 V on L2 is single-phase");
  expect(hanlink::phasesFromVoltageL2(0x02, 0) == Phases::SINGLE, "L2 refused as illegal address is single-phase");
  expect(hanlink::phasesFromVoltageL2(0x04, 0) == Phases::SINGLE, "L2 refused as device failure is single-phase");
  expect(hanlink::phasesFromVoltageL2(0xE2, 2304) == Phases::UNKNOWN, "timeout leaves it unknown");
  expect(hanlink::phasesFromVoltageL2(0x81, 0) == Phases::UNKNOWN, "access denied leaves it unknown");
  expect(static_cast<int>(Phases::THREE) == 3 && static_cast<int>(Phases::SINGLE) == 1,
         "phases publish as the number of phases");

  // 32-bit values arrive high word first; above 65535 W must not wrap or sign-extend.
  expect(hanlink::u32(0x0000, 0x0B1B) == 2843u, "2843 W");
  expect(hanlink::u32(0x0001, 0x0000) == 65536u, "65536 W");
  expect(hanlink::u32(0x8000, 0x0001) == 0x80000001u, "high bit kept unsigned");

  if (failures == 0)
    std::printf("han link: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
