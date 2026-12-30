// Host test for include/MideaUart.h. The status frames are recordings of real units
// published with their readings by mill1000/midea-msmart (MIT).
#include "MideaUart.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static int failures = 0;
static void expect(bool ok, const char *what)
{
  if (!ok)
  {
    std::printf("FAIL %s\n", what);
    failures++;
  }
}

static std::vector<uint8_t> hex(const char *t)
{
  std::vector<uint8_t> v;
  for (; t[0] && t[1]; t += 2)
    v.push_back(static_cast<uint8_t>(std::strtoul(std::string(t, 2).c_str(), nullptr, 16)));
  return v;
}

static bool feed(midea::Framer &f, const std::vector<uint8_t> &v)
{
  bool got = false;
  for (uint8_t b : v)
    got = f.push(b);
  return got;
}

int main()
{
  using namespace midea;
  // The documented discovery request, byte for byte but for the sync byte this
  // module fills in (0D^AC) and the sum that follows it.
  const uint8_t b1[] = {0xB1, 0x00};
  expect(crc8(b1, 2) == 0xC6, "crc of the documented request");
  uint8_t out[kMaxFrame];
  size_t n = buildFrame(out, sizeof(out), 0, kTypeQuery, b1, 2);
  expect(n == 14 && out[1] == 0x0D && out[3] == (0x0D ^ 0xAC) && checksum(out + 1, n - 1) == 0, "frame header");
  {
    Framer f;
    expect(feed(f, hex("AA0DAC00000000000003B100C6CD")) && f.crcOk() && f.payloadSize() == 2, "documented request parses");
    expect(feed(f, hex("AA1EACB200000000030D01010445" "02A8C0FF000101010000" "0900020000" "00B2")), "module announcement parses");
  }

  struct Case { const char *frame; int target, indoor, outdoor; bool power; uint8_t mode; const char *fan; };
  const Case frames[] = {
      {"aa1eac00000000000003c0004b1e7f7f000000000069630000000000000d33", 270, 275, 245, false, 2, "low"},
      {"aa22ac00000000000303c0014566000000300010045eff00000000000000000069fdb9", 210, 220, kUnknownTemp, true, 2, "auto"},
      {"aa23ac00000000000303c00145660000003c0010045c6b20000000000000000000020d79", 210, 210, 285, true, 2, "auto"},
      {"aa23ac00000000000203c00188647f7f000000000063450c0056190000000000000497c3", 240, 246, 95, true, 4, "turbo"},
      {"aa23ac00000000000203c00188647f7f000000000067450c00750000000000000001a3b0", 240, 265, 97, true, 4, "turbo"},
  };
  for (const Case &c : frames)
  {
    Framer f;
    Status s;
    expect(feed(f, hex(c.frame)), c.frame);
    expect(parseStatus(f.payload(), f.payloadSize(), s), "status frame");
    expect(s.target == c.target && s.indoor == c.indoor && s.outdoor == c.outdoor, "recorded temperatures");
    expect(s.power == c.power && s.mode == c.mode && std::string(fanName(s.fan)) == c.fan, "recorded state");
  }
  const struct { const char *payload; int target, indoor, outdoor; } raw[] = {
      {"c00181667f7f003c00000060560400420000000000000048", 160, 232, 184},
      {"c00191667f7f003c00000060560400440000000000000049", 165, 234, 184},
      {"c00182667f7f003c0000006156060028000000000000004c", 180, 238, 182},
      {"c00193667f7f003c00000061570700550000000000000050", 195, 235, 185},
      {"c00050660000003c00000062670400000000000000000004", 165, 240, 265},
  };
  for (const auto &c : raw)
  {
    const std::vector<uint8_t> p = hex(c.payload);
    Status s;
    expect(parseStatus(p.data(), p.size(), s) && s.target == c.target, c.payload);
    expect(s.indoor == c.indoor && s.outdoor == c.outdoor, "payload temperatures");
  }
  expect(temperature(40, 0, false) == -50 && temperature(39, 5, false) == -55, "below zero");

  // Noise, a false start, a broken frame and a good one behind it.
  {
    Framer f;
    std::vector<uint8_t> good = hex(frames[2].frame), stream = {0x00, 0xAA, 0x05, 0xAA};
    std::vector<uint8_t> broken = good;
    broken[12] ^= 0x01;
    stream.insert(stream.end(), broken.begin(), broken.end());
    stream.insert(stream.end(), good.begin(), good.end());
    int got = 0;
    for (uint8_t b : stream)
      got += f.push(b);
    expect(got == 1 && f.badSums() >= 1 && f.crcOk(), "finds the good frame after a broken one");
    for (size_t i = 0; i < 10; i++)
      f.push(good[i]);
    f.quiet();
    expect(feed(f, good), "half a frame then silence does not eat the next");
    // Whatever arrives, it never runs over its buffer.
    uint32_t x = 7;
    for (int i = 0; i < 200000; i++)
    {
      x = x * 1103515245u + 12345u;
      f.push((x >> 16) % 5 == 0 ? 0xAA : (x >> 16) % 7 == 0 ? 0xAC : static_cast<uint8_t>(x >> 16));
    }
    expect(f.size() <= kMaxFrame, "bounded");
  }

  // Commands: only what was asked changes.
  {
    Framer f;
    Status s;
    feed(f, hex(frames[2].frame)); // on, cool, 21 C, fan auto, swing 3C, eco
    parseStatus(f.payload(), f.payloadSize(), s);
    uint8_t p[kControlSize];
    Change c;
    expect(!c.any(), "nothing to change");
    expect(setTarget(c, 23.5f) && c.any(), "a target");
    controlPayload(p, s, c, false);
    expect(p[0] == 0x40 && (p[1] & 0x43) == 0x03, "stays on, no beep");
    expect(p[2] == ((2 << 5) | 0x10 | 7) && p[18] == 11, "23.5 C in both places");
    expect(p[3] == 0x66 && p[7] == 0x3C, "fan and swing kept");
    expect(strcmp(swingName(s.swing), "vertical") == 0 && strcmp(swingName(0x0F), "both") == 0 &&
             strcmp(swingName(0x03), "horizontal") == 0 && strcmp(swingName(0), "off") == 0, "the louvers by name");
    Change w;
    expect((w.swing = swingValue("both")) == 0x0F && w.any() && swingValue("up") < 0, "a swing by name");
    controlPayload(p, s, w, false);
    expect(p[7] == 0x3F && p[3] == 0x66 && (p[1] & 1), "only the swing changes");
    w.swing = swingValue("off");
    controlPayload(p, s, w, false);
    expect(p[7] == 0x30, "the louvers stopped");
    expect((p[9] & 0x80) == (s.eco ? 0x80 : 0), "eco kept with the mode");
    c = Change();
    c.mode = 0;
    controlPayload(p, s, c, true);
    expect((p[1] & 0x01) == 0 && (p[1] & 0x40) && (p[2] >> 5) == 2 && (p[2] & 0x0F) == 5, "off keeps mode and target");
    c.mode = static_cast<int8_t>(modeValue("heat"));
    c.fan = fanValue("low");
    controlPayload(p, s, c, false);
    expect((p[1] & 1) && (p[2] >> 5) == 4 && p[3] == 40 && !(p[9] & 0x90) && !(p[10] & 3), "heat, low, no eco");
    c.mode = static_cast<int8_t>(modeValue("auto"));
    controlPayload(p, s, c, false);
    expect(p[3] == 102, "auto rules its own fan");
    s.power = false;
    c = Change();
    c.mode = kOnAsBefore;
    controlPayload(p, s, c, false);
    expect((p[1] & 1) && (p[2] >> 5) == 2, "on in the mode it had");
    // What is sent reads back as what was asked.
    c = Change();
    c.mode = 4;
    setTarget(c, 30);
    controlPayload(p, s, c, false);
    expect((p[2] & 0x0F) == 14 && p[18] == 18, "30 C");
    n = buildFrame(out, sizeof(out), 3, kTypeControl, p, sizeof(p));
    Framer g;
    expect(feed(g, std::vector<uint8_t>(out, out + n)) && g.crcOk() && g.type() == kTypeControl && g.protocol() == 3, "command frame");
  }
  Change c;
  expect(!setTarget(c, 16.9f) && !setTarget(c, 30.5f) && !setTarget(c, 0.0f) && !c.any(), "range");
  expect(setTarget(c, 17) && c.target == 170 && setTarget(c, 21.3f) && c.target == 215 && setTarget(c, 21.2f) && c.target == 210, "half degrees");
  Change later;
  later.fan = 40;
  c.merge(later);
  expect(c.target == 210 && c.fan == 40 && c.mode == -1, "changes add up");
  expect(modeValue("off") == 0 && modeValue("fan_only") == 5 && modeValue("nonsense") == -1 && modeValue(nullptr) == -1, "modes");
  expect(fanValue("nonsense") == 0 && std::string(fanName(30)) == "low" && std::string(fanName(50)) == "medium", "fans");

  uint8_t q[kQuerySize], w[kNetworkSize];
  queryPayload(q, 9);
  expect(q[0] == 0x41 && q[1] == 0x81 && q[20] == 3 && q[21] == 9, "query");
  const uint8_t ip[4] = {192, 168, 1, 20};
  networkPayload(w, true, 4, ip);
  expect(w[2] == 4 && w[3] == 20 && w[6] == 192 && w[7] == 0xFF && w[8] == 0, "network");
  networkPayload(w, false, 1, ip);
  expect(w[8] == 1, "no network");

  if (failures)
    return 1;
  std::puts("ok");
  return 0;
}
