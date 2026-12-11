// Host test of the LD2410 / LD2412 tuning (include/Ld24Config.h):
//   g++ -std=c++11 -Wall -Wextra -O1 -Iinclude tools/test_ld24_config.cpp -o t && ./t
// tools/test_ld24_config.py builds and runs it as part of the unittest suite.
//
// The expected frames are written out byte by byte from the Hi-Link protocol
// (LD2410) and ESPHome's ld2412 component, not produced by the code under test.
#include "../include/Ld24Config.h"
#include <stdio.h>
#include <vector>

using namespace ld24;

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

static Bytes encoded(const Command &c)
{
  uint8_t out[MAX_FRAME];
  const size_t n = encode(c, out);
  return Bytes(out, out + n);
}

/** An answer frame as the radar sends it. */
static Bytes answer(uint8_t code, bool ok, const Bytes &data)
{
  const uint16_t length = static_cast<uint16_t>(4 + data.size());
  Bytes f = {0xFD, 0xFC, 0xFB, 0xFA, static_cast<uint8_t>(length & 0xFF), static_cast<uint8_t>(length >> 8),
             code, 0x01, static_cast<uint8_t>(ok ? 0x00 : 0x01), 0x00};
  f.insert(f.end(), data.begin(), data.end());
  f.insert(f.end(), {0x04, 0x03, 0x02, 0x01});
  return f;
}

static bool feedAll(AckParser &p, const Bytes &bytes)
{
  bool done = false;
  for (uint8_t b : bytes)
    done = p.feed(b) || done;
  return done;
}

/** The LD2410 as it leaves the factory. */
static Reported factory2410()
{
  Reported r;
  r.read = true;
  r.maxMovingGate = 8;
  r.maxStillGate = 8;
  r.idleSeconds = 5;
  for (uint8_t i = 0; i < 9; i++)
  {
    r.move[i] = LD2410_FACTORY_MOVE[i];
    r.still[i] = LD2410_FACTORY_STILL[i];
  }
  return r;
}

static void test_old_config_touches_nothing()
{
  Settings untouched;
  CHECK(!untouched.touchesAnything());
  const Reported current = factory2410();
  const Reported target = desired(Model::LD2410, current, untouched);
  CHECK(!plan(Model::LD2410, current, target).any());
  // Even a radar with odd values of its own is left exactly as it is.
  Reported odd = current;
  odd.maxMovingGate = 3;
  odd.idleSeconds = 120;
  odd.move[7] = 77;
  CHECK(!plan(Model::LD2410, odd, desired(Model::LD2410, odd, untouched)).any());
}

static void test_range_in_gates()
{
  // 0.75 m per gate on the LD2410; the panel shows gate × 0.75 m.
  CHECK(gateCentimetres(Model::LD2410, RESOLUTION_050) == 75);
  CHECK(gateCentimetres(Model::LD2412, RESOLUTION_075) == 75);
  CHECK(gateCentimetres(Model::LD2412, RESOLUTION_050) == 50);
  CHECK(gateCentimetres(Model::LD2412, RESOLUTION_020) == 20);
  CHECK(gateCentimetres(Model::LD2412, 0x7F) == 75);

  Settings s;
  s.maxGate = 6; // 4.5 m
  sanitize(Model::LD2410, s);
  CHECK(s.maxGate == 6);
  const Reported target = desired(Model::LD2410, factory2410(), s);
  CHECK(target.maxMovingGate == 6 && target.maxStillGate == 6);
  CHECK(target.idleSeconds == 5); // not chosen: kept

  Settings far;
  far.maxGate = 12;
  sanitize(Model::LD2410, far);
  CHECK(far.maxGate == 8);
  Settings near;
  near.maxGate = 1;
  sanitize(Model::LD2410, near);
  CHECK(near.maxGate == 2);
  Settings off;
  off.maxGate = 0;
  sanitize(Model::LD2410, off);
  CHECK(off.maxGate == -1);
  Settings far12;
  far12.maxGate = 20;
  sanitize(Model::LD2412, far12);
  CHECK(far12.maxGate == 14);
}

static void test_idle_seconds()
{
  Settings s;
  s.idleSeconds = 30;
  sanitize(Model::LD2410, s);
  const Reported target = desired(Model::LD2410, factory2410(), s);
  CHECK(target.idleSeconds == 30);
  CHECK(target.maxMovingGate == 8);
  Settings zero;
  zero.idleSeconds = 0; // a valid duration, not "leave alone"
  sanitize(Model::LD2410, zero);
  CHECK(zero.touchesAnything());
  CHECK(desired(Model::LD2410, factory2410(), zero).idleSeconds == 0);
  Settings huge;
  huge.idleSeconds = 100000;
  sanitize(Model::LD2410, huge);
  CHECK(huge.idleSeconds == 65535);
}

static void test_presets()
{
  uint8_t move[9], still[9];
  presetThresholds(Preset::NORMAL, move, still);
  for (uint8_t i = 0; i < 9; i++)
    CHECK(move[i] == LD2410_FACTORY_MOVE[i] && still[i] == LD2410_FACTORY_STILL[i]);

  presetThresholds(Preset::SENSITIVE, move, still);
  const uint8_t sensitiveMove[9] = {45, 45, 35, 25, 15, 10, 10, 10, 10};
  const uint8_t sensitiveStill[9] = {0, 0, 35, 35, 25, 25, 15, 15, 15};
  for (uint8_t i = 0; i < 9; i++)
    CHECK(move[i] == sensitiveMove[i] && still[i] == sensitiveStill[i]);

  presetThresholds(Preset::OUTDOOR, move, still);
  const uint8_t outdoorMove[9] = {50, 50, 40, 30, 20, 15, 25, 25, 25};
  const uint8_t outdoorStill[9] = {0, 0, 40, 40, 30, 30, 30, 30, 30};
  for (uint8_t i = 0; i < 9; i++)
    CHECK(move[i] == outdoorMove[i] && still[i] == outdoorStill[i]);

  CHECK(presetFromText("outdoor") == Preset::OUTDOOR);
  CHECK(presetFromText("sensitive") == Preset::SENSITIVE);
  CHECK(presetFromText("normal") == Preset::NORMAL);
  CHECK(presetFromText("") == Preset::NONE);
  CHECK(presetFromText("bogus") == Preset::NONE);
  CHECK(presetFromText(nullptr) == Preset::NONE);
  CHECK(presetFromText(presetText(Preset::OUTDOOR)) == Preset::OUTDOOR);

  // The LD2412 has no factory table: a preset means nothing there.
  Settings s;
  s.preset = Preset::OUTDOOR;
  sanitize(Model::LD2412, s);
  CHECK(s.preset == Preset::NONE);
}

static void test_apply_only_what_differs()
{
  const Reported current = factory2410();
  // Normal on a factory radar: nothing to write.
  Settings normal;
  normal.preset = Preset::NORMAL;
  CHECK(!plan(Model::LD2410, current, desired(Model::LD2410, current, normal)).any());

  // Exterior: only gates 6, 7 and 8, one 0x64 each, and no 0x60.
  Settings outdoor;
  outdoor.preset = Preset::OUTDOOR;
  const Reported target = desired(Model::LD2410, current, outdoor);
  const Plan p = plan(Model::LD2410, current, target);
  CHECK(!p.basic);
  CHECK(p.gateMask == ((1u << 6) | (1u << 7) | (1u << 8)));
  Command commands[10];
  CHECK(commandsFor(Model::LD2410, p, target, commands, 10) == 3);

  // Once the radar has them, the same settings write nothing (no flash wear
  // on every boot).
  CHECK(!plan(Model::LD2410, target, desired(Model::LD2410, target, outdoor)).any());

  // A radar never read is never written.
  Reported unread = current;
  unread.read = false;
  Settings range;
  range.maxGate = 4;
  CHECK(!plan(Model::LD2410, unread, desired(Model::LD2410, unread, range)).any());

  // A range change alone is one 0x60.
  const Plan r = plan(Model::LD2410, current, desired(Model::LD2410, current, range));
  CHECK(r.basic && r.gateMask == 0);
}

static void test_ld2410_still_gates_0_and_1_kept()
{
  // The LD2410 ignores still thresholds on gates 0 and 1; asking for them
  // would rewrite the gate on every boot.
  Settings s;
  s.advanced = true;
  for (uint8_t i = 0; i < 9; i++)
  {
    s.move[i] = LD2410_FACTORY_MOVE[i];
    s.still[i] = i < 2 ? 40 : LD2410_FACTORY_STILL[i];
  }
  const Reported current = factory2410();
  const Reported target = desired(Model::LD2410, current, s);
  CHECK(target.still[0] == 0 && target.still[1] == 0);
  CHECK(!plan(Model::LD2410, current, target).any());
}

static void test_advanced_replaces_preset()
{
  Settings s;
  s.preset = Preset::OUTDOOR;
  s.advanced = true;
  for (uint8_t i = 0; i < 9; i++)
  {
    s.move[i] = 60;
    s.still[i] = 60;
  }
  s.move[0] = 200; // clamped to 100
  sanitize(Model::LD2410, s);
  CHECK(s.move[0] == 100);
  CHECK(s.move[9] == 0); // gates the LD2410 does not have stay zero
  const Reported target = desired(Model::LD2410, factory2410(), s);
  CHECK(target.move[5] == 60 && target.still[5] == 60 && target.move[8] == 60);
  CHECK(target.move[0] == 100);
}

static void test_ld2410_frames()
{
  CHECK(encoded(enableConfig()) == Bytes({0xFD, 0xFC, 0xFB, 0xFA, 0x04, 0x00, 0xFF, 0x00, 0x01, 0x00,
                                           0x04, 0x03, 0x02, 0x01}));
  CHECK(encoded(simple(CMD_END_CONFIG)) == Bytes({0xFD, 0xFC, 0xFB, 0xFA, 0x02, 0x00, 0xFE, 0x00,
                                                   0x04, 0x03, 0x02, 0x01}));
  CHECK(encoded(simple(LD2410_READ)) == Bytes({0xFD, 0xFC, 0xFB, 0xFA, 0x02, 0x00, 0x61, 0x00,
                                                0x04, 0x03, 0x02, 0x01}));
  Reported target = factory2410();
  target.maxMovingGate = 6;
  target.maxStillGate = 6;
  target.idleSeconds = 300;
  // Hi-Link's example of 0x60: words 0x0000, 0x0001, 0x0002 each with a 32-bit value.
  CHECK(encoded(ld2410SetBasic(target)) ==
        Bytes({0xFD, 0xFC, 0xFB, 0xFA, 0x14, 0x00, 0x60, 0x00,
               0x00, 0x00, 0x06, 0x00, 0x00, 0x00,
               0x01, 0x00, 0x06, 0x00, 0x00, 0x00,
               0x02, 0x00, 0x2C, 0x01, 0x00, 0x00,
               0x04, 0x03, 0x02, 0x01}));
  target.move[7] = 25;
  target.still[7] = 30;
  CHECK(encoded(ld2410SetGate(target, 7)) ==
        Bytes({0xFD, 0xFC, 0xFB, 0xFA, 0x14, 0x00, 0x64, 0x00,
               0x00, 0x00, 0x07, 0x00, 0x00, 0x00,
               0x01, 0x00, 0x19, 0x00, 0x00, 0x00,
               0x02, 0x00, 0x1E, 0x00, 0x00, 0x00,
               0x04, 0x03, 0x02, 0x01}));
}

static void test_ld2410_read_answer()
{
  // 0x61: 0xAA, gate count 8, max moving 8, max still 8, 9 moving, 9 still, 5 s.
  Bytes data = {0xAA, 0x08, 0x08, 0x08};
  for (uint8_t i = 0; i < 9; i++)
    data.push_back(LD2410_FACTORY_MOVE[i]);
  for (uint8_t i = 0; i < 9; i++)
    data.push_back(LD2410_FACTORY_STILL[i]);
  data.push_back(0x05);
  data.push_back(0x00);
  AckParser p;
  // A data frame and some noise first: the parser skips them.
  const Bytes report = {0xF4, 0xF3, 0xF2, 0xF1, 0x0D, 0x00, 0x02, 0xAA, 0x03, 0x2C, 0x01, 0x40,
                        0x2C, 0x01, 0x40, 0x2C, 0x01, 0x55, 0x00, 0xF8, 0xF7, 0xF6, 0xF5};
  CHECK(!feedAll(p, report));
  CHECK(!feedAll(p, Bytes({0x00, 0xFD, 0x13})));
  CHECK(feedAll(p, answer(0x61, true, data)));
  CHECK(p.ack().code == 0x61 && p.ack().ok);
  Reported r;
  CHECK(absorb(Model::LD2410, p.ack(), r));
  const Reported f = factory2410();
  CHECK(r.maxMovingGate == 8 && r.maxStillGate == 8 && r.idleSeconds == 5);
  for (uint8_t i = 0; i < 9; i++)
    CHECK(r.move[i] == f.move[i] && r.still[i] == f.still[i]);

  // A failed answer, or a short one, changes nothing.
  AckParser q;
  CHECK(feedAll(q, answer(0x61, false, data)));
  CHECK(!q.ack().ok);
  Reported untouched;
  CHECK(!absorb(Model::LD2410, q.ack(), untouched));
  AckParser shortOne;
  CHECK(feedAll(shortOne, answer(0x61, true, Bytes({0xAA, 0x08}))));
  CHECK(!absorb(Model::LD2410, shortOne.ack(), untouched));
  CHECK(untouched.maxMovingGate == 0);

  // A plain acknowledgement of a write.
  AckParser w;
  CHECK(feedAll(w, answer(0x64, true, Bytes())));
  CHECK(w.ack().code == 0x64 && w.ack().ok && w.ack().length == 0);
}

static void test_ld2412()
{
  // ESPHome's layout: 0x12 answers min gate, max gate, duration LE, OUT level.
  Reported r;
  AckParser p;
  CHECK(feedAll(p, answer(0x11, true, Bytes({0x01, 0x00, 0x00, 0x00, 0x00, 0x00}))));
  CHECK(absorb(Model::LD2412, p.ack(), r));
  CHECK(gateCentimetres(Model::LD2412, r.resolution) == 50);
  CHECK(feedAll(p, answer(0x12, true, Bytes({0x01, 0x0E, 0x05, 0x00, 0x01}))));
  CHECK(absorb(Model::LD2412, p.ack(), r));
  CHECK(r.minGate == 1 && r.maxMovingGate == 14 && r.idleSeconds == 5 && r.outPinLevel == 1);
  Bytes gates;
  for (uint8_t i = 0; i < 14; i++)
    gates.push_back(static_cast<uint8_t>(20 + i));
  CHECK(feedAll(p, answer(0x13, true, gates)));
  CHECK(absorb(Model::LD2412, p.ack(), r));
  CHECK(r.move[0] == 20 && r.move[13] == 33);
  CHECK(feedAll(p, answer(0x14, true, gates)));
  CHECK(absorb(Model::LD2412, p.ack(), r));
  CHECK(r.still[13] == 33);
  r.read = true;

  uint8_t codes[4];
  CHECK(readCommands(Model::LD2412, codes) == 4);
  CHECK(codes[0] == 0x11 && codes[1] == 0x12 && codes[2] == 0x13 && codes[3] == 0x14);

  // Range and duration: one 0x02 that keeps the minimum gate and OUT level.
  Settings s;
  s.maxGate = 8;
  s.idleSeconds = 60;
  sanitize(Model::LD2412, s);
  const Reported target = desired(Model::LD2412, r, s);
  const Plan pl = plan(Model::LD2412, r, target);
  CHECK(pl.basic && !pl.moveArray && !pl.stillArray);
  CHECK(encoded(ld2412SetBasic(target)) ==
        Bytes({0xFD, 0xFC, 0xFB, 0xFA, 0x07, 0x00, 0x02, 0x00, 0x01, 0x08, 0x3C, 0x00, 0x01,
               0x04, 0x03, 0x02, 0x01}));
  // Never at or under the minimum gate.
  Reported highMin = r;
  highMin.minGate = 5;
  Settings tooClose;
  tooClose.maxGate = 3;
  CHECK(desired(Model::LD2412, highMin, tooClose).maxMovingGate == 6);

  // One threshold changed: the whole moving array, not the still one.
  Settings adv;
  adv.advanced = true;
  for (uint8_t i = 0; i < 14; i++)
  {
    adv.move[i] = r.move[i];
    adv.still[i] = r.still[i];
  }
  adv.move[10] = 90;
  const Reported t2 = desired(Model::LD2412, r, adv);
  const Plan p2 = plan(Model::LD2412, r, t2);
  CHECK(!p2.basic && p2.moveArray && !p2.stillArray);
  Command commands[10];
  CHECK(commandsFor(Model::LD2412, p2, t2, commands, 10) == 1);
  const Bytes frame = encoded(commands[0]);
  CHECK(frame.size() == 4 + 2 + 2 + 14 + 4);
  CHECK(frame[4] == 16 && frame[6] == 0x03 && frame[8 + 10] == 90);
}

int main()
{
  test_old_config_touches_nothing();
  test_range_in_gates();
  test_idle_seconds();
  test_presets();
  test_apply_only_what_differs();
  test_ld2410_still_gates_0_and_1_kept();
  test_advanced_replaces_preset();
  test_ld2410_frames();
  test_ld2410_read_answer();
  test_ld2412();
  if (failures)
  {
    printf("%d failure(s)\n", failures);
    return 1;
  }
  printf("ld24 config: all passed\n");
  return 0;
}
