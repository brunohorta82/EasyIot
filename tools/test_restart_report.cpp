// Host test of the restart report image (include/RestartReport.h):
//   g++ -std=c++11 -Wall -Wextra -O1 -Iinclude tools/test_restart_report.cpp -o t && ./t
// tools/test_restart_report.py builds and runs it as part of the unittest suite.
#include "../include/RestartReport.h"
#include <stdio.h>
#include <string.h>
#include <string>

using namespace restartreport;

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
  // The reason first, then the lines, in order.
  {
    Image image;
    compose(image, "cloud mqtt: recuperacao", "0:00:01 arranque\n0:00:12 cloud mqtt ligado\n");
    CHECK(valid(image));
    CHECK(strcmp(image.text, "cloud mqtt: recuperacao\n0:00:01 arranque\n0:00:12 cloud mqtt ligado") == 0);
  }
  // No reason given still says something.
  {
    Image image;
    compose(image, nullptr, "");
    CHECK(valid(image));
    CHECK(strcmp(image.text, "pedido") == 0);
  }
  // A log longer than the room keeps the newest whole lines.
  {
    std::string log;
    for (int i = 0; i < 40; i++)
    {
      char line[64];
      snprintf(line, sizeof(line), "0:00:%02d linha numero %02d com algum texto\n", i, i);
      log += line;
    }
    Image image;
    compose(image, "teste", log.c_str());
    CHECK(valid(image));
    CHECK(strlen(image.text) < TEXT_SIZE);
    CHECK(strstr(image.text, "linha numero 39") != nullptr);
    CHECK(strstr(image.text, "linha numero 00") == nullptr);
    // Starts on a whole line right after the reason.
    CHECK(strncmp(image.text, "teste\n0:00:", 11) == 0);
  }
  // A reason with a newline stops at it, so the first line is always the reason.
  {
    Image image;
    compose(image, "a\nb", "x\n");
    CHECK(strcmp(image.text, "a\nx") == 0);
  }
  // Garbage in the memory (a power-on) is not a report.
  {
    Image image;
    memset(&image, 0xA5, sizeof(image));
    CHECK(!valid(image));
    compose(image, "ok", "");
    image.text[0] = 'O';
    CHECK(!valid(image)); // checksum catches a changed byte
    compose(image, "ok", "");
    image.magic = 0;
    CHECK(!valid(image));
    Image unterminated;
    compose(unterminated, "ok", "");
    memset(unterminated.text, 'z', TEXT_SIZE);
    unterminated.checksum = checksumOf(unterminated.text, TEXT_SIZE);
    CHECK(!valid(unterminated));
  }
  // A hardware exception says its cause, where it struck and what it touched.
  {
    CrashFacts facts = {};
    facts.reason = 2;
    facts.exccause = 28;
    facts.epc1 = 0x4020a1b2;
    facts.excvaddr = 0;
    char line[TEXT_SIZE];
    const size_t n = describeCrash(line, sizeof(line), facts);
    CHECK(strcmp(line, "falha exc 28 pc 4020a1b2 addr 00000000") == 0);
    CHECK(n == strlen(line));
  }
  // abort/panic after an allocation failed, with a trace: "40" dropped from it.
  {
    CrashFacts facts = {};
    facts.reason = 254;
    facts.failedAllocCaller = 0x4020c3d4;
    facts.failedAllocSize = 1024;
    facts.trace[0] = 0x4020a1b2;
    facts.trace[1] = 0x40100abc;
    facts.traceCount = 2;
    char line[TEXT_SIZE];
    describeCrash(line, sizeof(line), facts);
    CHECK(strcmp(line, "falha abort oom 1024B @4020c3d4 bt 20a1b2 100abc") == 0);
  }
  // Soft watchdog, hardware watchdog, stack smash and anything else.
  {
    CrashFacts facts = {};
    char line[TEXT_SIZE];
    facts.reason = 3;
    facts.epc1 = 0x40201000;
    describeCrash(line, sizeof(line), facts);
    CHECK(strcmp(line, "falha wdt-sw pc 40201000") == 0);
    facts.reason = 1;
    describeCrash(line, sizeof(line), facts);
    CHECK(strcmp(line, "falha wdt-hw") == 0);
    facts.reason = 253;
    describeCrash(line, sizeof(line), facts);
    CHECK(strcmp(line, "falha pilha") == 0);
    facts.reason = 7;
    describeCrash(line, sizeof(line), facts);
    CHECK(strcmp(line, "falha reset 7") == 0);
  }
  // The loop() phase the board was in, and for how long: before oom and bt,
  // and nothing at all when it was in none.
  {
    CrashFacts facts = {};
    facts.reason = 3;
    facts.epc1 = 0x402399cb;
    facts.phase = PHASE_MDNS_UPDATE;
    facts.phaseAgeMs = 3150;
    facts.trace[0] = 0x4021383a;
    facts.traceCount = 1;
    char line[TEXT_SIZE];
    describeCrash(line, sizeof(line), facts);
    CHECK(strcmp(line, "falha wdt-sw pc 402399cb ph mdns 3150ms bt 21383a") == 0);
    facts.phase = PHASE_NONE;
    describeCrash(line, sizeof(line), facts);
    CHECK(strcmp(line, "falha wdt-sw pc 402399cb bt 21383a") == 0);
    facts.phase = 200; // a corrupted byte never reads past the names
    facts.phaseAgeMs = 0;
    describeCrash(line, sizeof(line), facts);
    CHECK(strstr(line, " ph ? 0ms") != nullptr);
    // Every phase has a distinct, non-empty name.
    for (unsigned a = 0; a < PHASE_COUNT; a++)
    {
      char first[PHASE_NAME_SIZE];
      CHECK(copyPhaseName((uint8_t)a, first, sizeof(first)) > 0);
      for (unsigned b = a + 1; b < PHASE_COUNT; b++)
      {
        char second[PHASE_NAME_SIZE];
        copyPhaseName((uint8_t)b, second, sizeof(second));
        CHECK(strcmp(first, second) != 0);
      }
    }
    // The name buffer is never overrun, and an invalid phase is "?".
    {
      char tiny[4];
      CHECK(copyPhaseName(PHASE_MQTT_DISCOVERY, tiny, sizeof(tiny)) == 3);
      CHECK(strcmp(tiny, "des") == 0);
      char one[1];
      CHECK(copyPhaseName(PHASE_WEB, one, sizeof(one)) == 0);
      CHECK(one[0] == '\0');
      CHECK(copyPhaseName(PHASE_WEB, nullptr, 5) == 0);
      char bad[PHASE_NAME_SIZE];
      CHECK(copyPhaseName(PHASE_COUNT, bad, sizeof(bad)) == 1 && strcmp(bad, "?") == 0);
    }
    // The longest line still leaves room for the log tail.
    facts.phase = PHASE_MQTT_DISCOVERY;
    facts.phaseAgeMs = 4294967295u;
    facts.reason = 2;
    facts.exccause = 28;
    facts.failedAllocCaller = 0x4020c3d4;
    facts.failedAllocSize = 4294967295u;
    facts.traceCount = MAX_TRACE;
    for (size_t i = 0; i < MAX_TRACE; i++)
      facts.trace[i] = 0x40200000u + (uint32_t)i;
    const size_t n = describeCrash(line, sizeof(line), facts);
    CHECK(n < 250);
    CHECK(strstr(line, " ph descoberta 4294967295ms oom ") != nullptr);
  }
  // A small buffer is never overrun and stays terminated.
  {
    CrashFacts facts = {};
    facts.reason = 2;
    facts.exccause = 3;
    char line[12];
    memset(line, 'x', sizeof(line));
    const size_t n = describeCrash(line, sizeof(line), facts);
    CHECK(n == sizeof(line) - 1);
    CHECK(line[sizeof(line) - 1] == '\0');
    CHECK(strcmp(line, "falha exc 3") == 0);
    CHECK(describeCrash(nullptr, 10, facts) == 0);
  }
  // The trace keeps code addresses only, drops a repeat in a row, stops at max.
  {
    const uint32_t stack[] = {0x3ffe0000, 0x4020a1b2, 0x4020a1b2, 0x00000001, 0x40100abc,
                              0x40300000, 0x4010ffff, 0x4020a1b2, 0x40201111, 0x40202222};
    uint32_t trace[MAX_TRACE];
    size_t n = collectTrace(stack, stack + 10, trace, MAX_TRACE);
    CHECK(n == 5);
    CHECK(trace[0] == 0x4020a1b2 && trace[1] == 0x40100abc && trace[2] == 0x4020a1b2);
    CHECK(trace[3] == 0x40201111 && trace[4] == 0x40202222);
    n = collectTrace(stack, stack + 10, trace, 2);
    CHECK(n == 2);
    CHECK(collectTrace(nullptr, stack, trace, MAX_TRACE) == 0);
    CHECK(collectTrace(stack, stack, trace, MAX_TRACE) == 0);
  }
  // The longest header still leaves room for the log in the image.
  {
    CrashFacts facts = {};
    facts.reason = 2;
    facts.exccause = 4294967295u;
    facts.epc1 = 0x40201234;
    facts.excvaddr = 0xffffffff;
    facts.failedAllocCaller = 0x40201234;
    facts.failedAllocSize = 4294967295u;
    for (size_t i = 0; i < MAX_TRACE; i++)
      facts.trace[i] = 0x40200000 + i;
    facts.traceCount = MAX_TRACE;
    char line[TEXT_SIZE];
    const size_t n = describeCrash(line, sizeof(line), facts);
    CHECK(n < TEXT_SIZE / 2);
    Image image;
    memset(&image, 0, sizeof(image));
    memcpy(image.text, line, n + 1);
    seal(image);
    CHECK(valid(image));
  }
  // The image fits the ESP8266's RTC user memory after the bootloader's 128 bytes.
  CHECK(sizeof(Image) <= 512 - 128);
  if (failures == 0)
    printf("OK\n");
  return failures == 0 ? 0 : 1;
}
