// Host test of the SEN0676 Modbus helpers (include/Sen0676.h):
//   g++ -std=c++11 -Wall -Wextra -O1 -Iinclude tools/test_sen0676.cpp -o t && ./t
// tools/test_sen0676.py builds and runs it as part of the unittest suite.
//
// The frames are the ones captured from the real sensor on the bench.
#include "../include/Sen0676.h"
#include <stdio.h>
#include <string.h>

using namespace sen0676;

static int failures = 0;
#define CHECK(cond)                                          \
  do                                                         \
  {                                                          \
    if (!(cond))                                             \
    {                                                        \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                            \
    }                                                        \
  } while (0)

static void testRequest()
{
  uint8_t req[kRequestLen];
  readRequest(kAddress, kRegDistance, req);
  const uint8_t expected[] = {0x01, 0x03, 0x00, 0x01, 0x00, 0x01, 0xD5, 0xCA};
  CHECK(memcmp(req, expected, sizeof(expected)) == 0);
}

static void testGoodReply()
{
  // 0x069E = 1694 mm, read on the bench.
  const uint8_t reply[] = {0x01, 0x03, 0x02, 0x06, 0x9E, 0x3A, 0x4C};
  uint16_t value = 0;
  size_t consumed = 0;
  CHECK(parseReadReply(reply, sizeof(reply), kAddress, value, consumed) == Parse::OK);
  CHECK(value == 1694);
  CHECK(consumed == sizeof(reply));
  CHECK(validDistance(value));
}

static void testIncompleteThenComplete()
{
  const uint8_t reply[] = {0x01, 0x03, 0x02, 0x06, 0x9E, 0x3A, 0x4C};
  uint16_t value = 0;
  size_t consumed = 0;
  for (size_t n = 0; n < sizeof(reply); n++)
    CHECK(parseReadReply(reply, n, kAddress, value, consumed) == Parse::INCOMPLETE);
}

static void testBadCrc()
{
  const uint8_t reply[] = {0x01, 0x03, 0x02, 0x06, 0x9E, 0x3A, 0x4D};
  uint16_t value = 0xBEEF;
  size_t consumed = 0;
  CHECK(parseReadReply(reply, sizeof(reply), kAddress, value, consumed) == Parse::BAD_CRC);
  CHECK(value == 0xBEEF);
  CHECK(consumed == sizeof(reply));
}

static void testNoiseBeforeReply()
{
  const uint8_t reply[] = {0x00, 0xFF, 0x7E, 0x01, 0x03, 0x02, 0x06, 0x9E, 0x3A, 0x4C};
  uint16_t value = 0;
  size_t consumed = 0;
  CHECK(parseReadReply(reply, sizeof(reply), kAddress, value, consumed) == Parse::OK);
  CHECK(value == 1694);
  CHECK(consumed == sizeof(reply));
}

static void testWrongAddressAndByteCount()
{
  // Another slave's answer is not ours.
  const uint8_t other[] = {0x02, 0x03, 0x02, 0x06, 0x9E, 0x00, 0x00};
  uint16_t value = 0;
  size_t consumed = 0;
  CHECK(parseReadReply(other, sizeof(other), kAddress, value, consumed) == Parse::INCOMPLETE);
  // A byte count other than 2 is not the answer to a one-register read.
  uint8_t four[] = {0x01, 0x03, 0x04, 0x06, 0x9E, 0x00, 0x00, 0x00, 0x00};
  CHECK(parseReadReply(four, sizeof(four), kAddress, value, consumed) != Parse::OK);
}

static void testException()
{
  uint8_t ex[5] = {0x01, 0x83, 0x02, 0, 0};
  const uint16_t crc = crc16(ex, 3);
  ex[3] = static_cast<uint8_t>(crc & 0xFF);
  ex[4] = static_cast<uint8_t>(crc >> 8);
  uint16_t value = 0;
  size_t consumed = 0;
  CHECK(parseReadReply(ex, sizeof(ex), kAddress, value, consumed) == Parse::EXCEPTION);
  CHECK(consumed == 5);
}

static void testRange()
{
  CHECK(validDistance(150));
  CHECK(validDistance(40000));
  CHECK(!validDistance(40001));
  CHECK(!validDistance(65535));
}

int main()
{
  testRequest();
  testGoodReply();
  testIncompleteThenComplete();
  testBadCrc();
  testNoiseBeforeReply();
  testWrongAddressAndByteCount();
  testException();
  testRange();
  if (failures)
  {
    printf("%d failure(s)\n", failures);
    return 1;
  }
  printf("ok\n");
  return 0;
}
