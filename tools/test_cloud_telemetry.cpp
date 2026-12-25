// Host test of the cloud telemetry message and its acknowledgement watch (include/CloudTelemetry.h):
//   g++ -std=c++14 -Wall -Wextra -O1 -Iinclude tools/test_cloud_telemetry.cpp -o t && ./t
// tools/test_cloud_telemetry.py builds and runs it as part of the unittest suite.
#include "../include/CloudTelemetry.h"
#include <stdio.h>
#include <string.h>

using namespace cloudtelemetry;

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

int main()
{
  // Every field, in the order the server documents.
  {
    Sample s;
    s.uptimeSeconds = 19161;
    s.rssi = -62;
    s.channel = 11;
    s.ip = "10.1.0.36";
    s.freeHeap = 215344;
    s.minFreeHeap = 180220;
    s.firmware = "9.298";
    s.resetReason = "Software reset";
    s.features = 0;
    char out[kMaxPayload];
    const size_t n = format(out, sizeof(out), s);
    CHECK(n == strlen(out));
    CHECK(strcmp(out, "{\"v\":1,\"up\":19161,\"rssi\":-62,\"ch\":11,\"ip\":\"10.1.0.36\",\"heap\":215344,"
                      "\"heapMin\":180220,\"fw\":\"9.298\",\"reset\":\"Software reset\",\"features\":0}") == 0);
    CHECK(n <= 200);
  }
  // Unknown values are left out, not sent as placeholders.
  {
    Sample s;
    s.uptimeSeconds = 5;
    s.freeHeap = 30000;
    char out[kMaxPayload];
    format(out, sizeof(out), s);
    CHECK(strcmp(out, "{\"v\":1,\"up\":5,\"heap\":30000}") == 0);
  }
  // The widest message still fits, and stays under 200 bytes.
  {
    Sample s;
    s.uptimeSeconds = 4294967295u;
    s.rssi = -127;
    s.channel = 165;
    s.ip = "255.255.255.255";
    s.freeHeap = 4294967295u;
    s.minFreeHeap = 4294967295u;
    s.firmware = "9.298-dev-very-long-version-tag";
    s.resetReason = "A reset reason far longer than anything the chip says";
    s.features = 255;
    char out[kMaxPayload];
    const size_t n = format(out, sizeof(out), s);
    CHECK(n > 0);
    CHECK(n < 200);
  }
  // Text cannot break the JSON: quotes, backslashes and control characters go.
  {
    Sample s;
    s.firmware = "9.2\"9\\8\n";
    char out[kMaxPayload];
    format(out, sizeof(out), s);
    CHECK(strstr(out, "\"fw\":\"9.298\"") != nullptr);
  }
  // A buffer too small gives nothing rather than half a message.
  {
    Sample s;
    s.ip = "10.1.0.36";
    char out[16];
    CHECK(format(out, sizeof(out), s) == 0);
    CHECK(out[0] == '\0');
  }
  // A positive or zero RSSI is "no reading".
  {
    Sample s;
    s.rssi = 0;
    char out[kMaxPayload];
    format(out, sizeof(out), s);
    CHECK(strstr(out, "rssi") == nullptr);
  }

  // The acknowledgement watch: never early, at most two of its ~1 s steps late.
  constexpr uint32_t kLate = 2 * 1024;
  {
    AckWatch w;
    CHECK(!w.overdue(100000));
    w.sent(0, 1000); // never left: nothing to wait for
    CHECK(w.packetId == 0);
    w.sent(7, 1000);
    CHECK(!w.overdue(1000 + kAckTimeoutMs - 1));
    CHECK(w.overdue(1000 + kAckTimeoutMs + kLate));
    w.acked(6); // someone else's PUBACK
    CHECK(w.overdue(1000 + kAckTimeoutMs + kLate));
    w.acked(7);
    CHECK(!w.overdue(1000 + 10 * kAckTimeoutMs));
  }
  {
    // Across the millis() wrap.
    AckWatch w;
    w.sent(3, 0xFFFFF000u);
    CHECK(!w.overdue(0x00000100u));
    CHECK(!w.overdue(0xFFFFF000u + kAckTimeoutMs - 1));
    CHECK(w.overdue(0xFFFFF000u + kAckTimeoutMs + kLate));
    w.reset();
    CHECK(!w.overdue(0xFFFFF000u + kAckTimeoutMs + kLate));
  }

  if (failures == 0)
    printf("cloud telemetry: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
