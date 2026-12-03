// Host test of the LD2412 frame parser (include/Ld2412.h):
//   g++ -std=c++11 -Wall -Wextra -O1 -Iinclude tools/test_ld2412.cpp -o t && ./t
// tools/test_ld2412.py builds and runs it as part of the unittest suite.
//
// The frames are built here byte by byte from the layout in the header's
// comment, not by any code under test.
#include "../include/Ld2412.h"
#include <stdio.h>
#include <vector>

using namespace ld2412;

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

typedef std::vector<uint8_t> Bytes;

/** A frame around a payload: header, little-endian length, payload, footer. */
static Bytes frame(const Bytes &payload)
{
  Bytes f = {0xF4, 0xF3, 0xF2, 0xF1, static_cast<uint8_t>(payload.size() & 0xFF),
             static_cast<uint8_t>(payload.size() >> 8)};
  f.insert(f.end(), payload.begin(), payload.end());
  const uint8_t footer[] = {0xF8, 0xF7, 0xF6, 0xF5};
  f.insert(f.end(), footer, footer + 4);
  return f;
}

/** The fields every report starts with, then `extra`, then the two tail bytes. */
static Bytes payload(uint8_t type, uint8_t state, uint16_t moving, uint8_t movingEnergy,
                     uint16_t still, uint8_t stillEnergy, const Bytes &extra = Bytes())
{
  Bytes p = {type, 0xAA, state,
             static_cast<uint8_t>(moving & 0xFF), static_cast<uint8_t>(moving >> 8), movingEnergy,
             static_cast<uint8_t>(still & 0xFF), static_cast<uint8_t>(still >> 8), stillEnergy};
  p.insert(p.end(), extra.begin(), extra.end());
  p.push_back(0x55);
  p.push_back(0x00);
  return p;
}

/** Feeds the bytes and counts the reports they complete. */
static int feed(Parser &parser, const Bytes &bytes)
{
  int reports = 0;
  for (size_t i = 0; i < bytes.size(); i++)
    reports += parser.feed(bytes[i]) ? 1 : 0;
  return reports;
}

int main()
{
  // Somebody moving at 1.50 m and also seen still at 3.00 m.
  {
    Parser p;
    CHECK(feed(p, frame(payload(0x02, 0x03, 150, 62, 300, 41))) == 1);
    CHECK(p.report().moving && p.report().still);
    CHECK(p.report().movingDistance == 150 && p.report().movingEnergy == 62);
    CHECK(p.report().stillDistance == 300 && p.report().stillEnergy == 41);
  }
  // Each target state on its own, and an empty room.
  {
    Parser p;
    CHECK(feed(p, frame(payload(0x02, 0x01, 80, 90, 0, 0))) == 1);
    CHECK(p.report().moving && !p.report().still);
    CHECK(feed(p, frame(payload(0x02, 0x02, 0, 0, 420, 35))) == 1);
    CHECK(!p.report().moving && p.report().still && p.report().stillDistance == 420);
    CHECK(feed(p, frame(payload(0x02, 0x00, 0, 0, 0, 0))) == 1);
    CHECK(!p.report().moving && !p.report().still);
  }
  // A frame that also carries a detection distance (two more bytes) reads the same.
  {
    Parser p;
    const Bytes detection = {0x2C, 0x01};
    CHECK(feed(p, frame(payload(0x02, 0x02, 0, 0, 300, 50, detection))) == 1);
    CHECK(p.report().still && p.report().stillDistance == 300);
  }
  // Engineering mode: the same start, a long tail of per-gate energies.
  {
    Parser p;
    Bytes gates(31, 0x10);
    CHECK(feed(p, frame(payload(0x01, 0x01, 200, 77, 0, 0, gates))) == 1);
    CHECK(p.report().moving && p.report().movingDistance == 200);
  }
  // A distance above 255 cm needs both bytes, low one first.
  {
    Parser p;
    CHECK(feed(p, frame(payload(0x02, 0x01, 0x0234, 10, 0, 0))) == 1);
    CHECK(p.report().movingDistance == 564);
  }
  // Noise before, between and after frames is skipped; both frames are read.
  {
    Parser p;
    Bytes stream = {0x00, 0xF4, 0xF3, 0x17, 0xFF, 0xF4};
    const Bytes a = frame(payload(0x02, 0x01, 100, 50, 0, 0));
    const Bytes b = frame(payload(0x02, 0x02, 0, 0, 250, 30));
    stream.insert(stream.end(), a.begin(), a.end());
    stream.push_back(0xAB);
    stream.insert(stream.end(), b.begin(), b.end());
    stream.push_back(0xF8);
    CHECK(feed(p, stream) == 2);
    CHECK(p.report().still && p.report().stillDistance == 250);
  }
  // A frame cut short by the next one: the next one is still read.
  {
    Parser p;
    Bytes cut = frame(payload(0x02, 0x01, 100, 50, 0, 0));
    cut.resize(cut.size() - 5);
    const Bytes good = frame(payload(0x02, 0x02, 0, 0, 90, 20));
    int reports = feed(p, cut);
    reports += feed(p, good);
    reports += feed(p, good); // and the stream is in step again after it
    CHECK(reports >= 1);
    CHECK(p.report().still && p.report().stillDistance == 90);
  }
  // Wrong head, wrong tail, wrong type, absurd lengths: no report, no crash.
  {
    Parser p;
    Bytes bad = payload(0x02, 0x01, 100, 50, 0, 0);
    bad[1] = 0xAB;
    CHECK(feed(p, frame(bad)) == 0);
    bad = payload(0x02, 0x01, 100, 50, 0, 0);
    bad[bad.size() - 2] = 0x54;
    CHECK(feed(p, frame(bad)) == 0);
    bad = payload(0x07, 0x01, 100, 50, 0, 0);
    CHECK(feed(p, frame(bad)) == 0);
    const Bytes tooShort = {0xF4, 0xF3, 0xF2, 0xF1, 0x04, 0x00, 0x02, 0xAA, 0x55, 0x00, 0xF8, 0xF7, 0xF6, 0xF5};
    CHECK(feed(p, tooShort) == 0);
    const Bytes tooLong = {0xF4, 0xF3, 0xF2, 0xF1, 0xFF, 0x7F};
    CHECK(feed(p, tooLong) == 0);
    // Still in step afterwards.
    CHECK(feed(p, frame(payload(0x02, 0x01, 100, 50, 0, 0))) == 1);
  }
  // The LD2410's command replies (FD FC FB FA ...) are not reports.
  {
    Parser p;
    const Bytes ack = {0xFD, 0xFC, 0xFB, 0xFA, 0x04, 0x00, 0xFF, 0x01, 0x00, 0x00, 0x04, 0x03, 0x02, 0x01};
    CHECK(feed(p, ack) == 0);
  }
  if (failures == 0)
    printf("OK\n");
  return failures == 0 ? 0 : 1;
}
