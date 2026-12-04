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
  // The image fits the ESP8266's RTC user memory after the bootloader's 128 bytes.
  CHECK(sizeof(Image) <= 512 - 128);
  if (failures == 0)
    printf("OK\n");
  return failures == 0 ? 0 : 1;
}
