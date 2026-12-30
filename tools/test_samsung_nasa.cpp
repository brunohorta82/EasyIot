// Host test for include/SamsungNasa.h: CRC, packet parsing and the framer that
// cuts the bus's byte stream into packets.
#include "SamsungOldControl.h"
#include "SamsungNasaControl.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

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

struct Msg
{
  uint16_t number;
  std::vector<uint8_t> value;
};

// Builds a packet the way a unit on the bus sends one.
std::vector<uint8_t> packet(uint8_t srcCls, uint8_t srcAddr, uint8_t dstCls, uint8_t dstAddr,
                            const std::vector<Msg> &msgs)
{
  std::vector<uint8_t> body; // from the source address to the last message byte
  body.push_back(srcCls);
  body.push_back(0x00);
  body.push_back(srcAddr);
  body.push_back(dstCls);
  body.push_back(0x00);
  body.push_back(dstAddr);
  body.push_back(0xC0); // info
  body.push_back(0x14); // packet type 1, data type 4
  body.push_back(0x2A); // packet number
  body.push_back(static_cast<uint8_t>(msgs.size()));
  for (const Msg &m : msgs)
  {
    body.push_back(static_cast<uint8_t>(m.number >> 8));
    body.push_back(static_cast<uint8_t>(m.number & 0xFF));
    body.insert(body.end(), m.value.begin(), m.value.end());
  }
  const uint16_t crc = nasa::crc16(body.data(), body.size());
  std::vector<uint8_t> out;
  const size_t size = body.size() + 2 /* size */ + 2 /* crc */;
  out.push_back(nasa::kStart);
  out.push_back(static_cast<uint8_t>(size >> 8));
  out.push_back(static_cast<uint8_t>(size & 0xFF));
  out.insert(out.end(), body.begin(), body.end());
  out.push_back(static_cast<uint8_t>(crc >> 8));
  out.push_back(static_cast<uint8_t>(crc & 0xFF));
  out.push_back(nasa::kEnd);
  return out;
}

std::vector<uint8_t> sample()
{
  // An indoor unit (0x20, address 0) telling everyone it is on, heating, at
  // 21.5 C set and 19.8 C in the room.
  return packet(0x20, 0x00, 0xB0, 0xFF,
                {{0x4000, {0x01}}, {0x4001, {0x04}}, {0x4201, {0x00, 0xD7}}, {0x4203, {0x00, 0xC6}}});
}


void controlRequests()
{
  nasa::Address to;
  to.cls = 0x20;
  to.addr = 1;
  nasa::Command cmd[nasa::kMaxRequestMessages];
  size_t n = nasa::modeCommands("heat", cmd);
  expect(n == 2, "heat is power plus mode");
  n += nasa::targetCommands(21.5f, cmd + n);
  uint8_t frame[nasa::kMaxRequest];
  const size_t len = nasa::buildRequest(frame, sizeof(frame), to, 7, cmd, n);
  nasa::Packet p;
  expect(nasa::parse(frame, len, p) == nasa::Parse::OK, "a built request parses");
  expect(p.source.cls == 0x80 && p.source.channel == 0xFF, "sent as a controller");
  expect(p.destination.cls == 0x20 && p.destination.addr == 1, "to the unit");
  expect(p.info == 0xC0 && p.packetType == 1 && p.dataType == 3 && p.packetNumber == 7, "request header");
  expect(p.count == 3 && p.messages[0].number == 0x4000 && p.messages[0].value == 1, "power on");
  expect(p.messages[1].number == 0x4001 && p.messages[1].value == 4, "heat");
  expect(p.messages[2].number == 0x4201 && p.messages[2].value == 215, "21.5 C");

  expect(nasa::modeCommands("off", cmd) == 1 && cmd[0].value == 0, "off is power only");
  expect(nasa::modeCommands("on", cmd) == 1 && cmd[0].number == nasa::kMsgPower && cmd[0].value == 1,
         "on is power only, in the mode it was left in");
  expect(nasa::modeCommands("nonsense", cmd) == 0, "unknown mode refused");
  expect(nasa::targetCommands(15.0f, cmd) == 0 && nasa::targetCommands(31.0f, cmd) == 0, "range");
  expect(nasa::fanCommands("turbo", cmd) == 1 && cmd[0].value == 4, "fan");
  expect(nasa::buildRequest(frame, sizeof(frame), to, 1, cmd, 0) == 0, "empty request");

  nasa::Climate c;
  expect(!c.known(), "unknown at first");
  expect(c.apply(0x4000, 1) && c.apply(0x4001, 4), "power and mode");
  expect(c.known() && !c.apply(0x4001, 4), "no change, no publish");
  expect(c.apply(0x4203, 212) && c.room == 212, "room temperature");
  nasa::Meter m;
  expect(m.power == -1 && m.energy == -1, "meter unknown at first");
  m.apply(0x8413, 1250);
  m.apply(0x8414, 114779);
  m.apply(0x8217, 7);
  expect(m.power == 1250 && m.energy == 114779, "outdoor power and energy");
}
} // namespace

static nasa::Address at(uint8_t cls, uint8_t channel, uint8_t addr)
{
  nasa::Address a;
  a.cls = cls;
  a.channel = channel;
  a.addr = addr;
  return a;
}

/** The older protocol: messages found among noise, a bad checksum refused. */
static void olderProtocol()
{
  auto message = [](uint8_t from, uint8_t to, uint8_t cmd, const uint8_t (&data)[8], uint8_t *out) {
    out[0] = 0x32, out[1] = from, out[2] = to, out[3] = cmd;
    std::memcpy(out + 4, data, 8);
    out[12] = 0;
    for (int i = 1; i <= 11; i++)
      out[12] ^= out[i];
    out[13] = 0x34;
  };
  // Indoor unit 1, on, 22 degrees asked, 19 in the room; 0x32 and 0x34 also appear as data.
  const uint8_t state[8] = {77, 74, 0x32, 0x34, 0x84, 0, 0, 70};
  uint8_t good[14], bad[14];
  message(0x01, 0xC8, 0x20, state, good);
  std::memcpy(bad, good, sizeof(bad));
  bad[5]++;
  uint8_t stream[60];
  size_t n = 0;
  for (uint8_t b : {0x00, 0x32, 0xFF, 0x34})
    stream[n++] = b;
  for (const uint8_t *m : {good, bad, good})
    for (int i = 0; i < 14; i++)
      stream[n++] = m[i];
  samsungold::Framer framer;
  samsungold::Frame f;
  int found = 0;
  for (size_t i = 0; i < n; i++)
    if (framer.push(stream[i], f))
      found++;
  expect(found == 2, "older protocol: two good messages, the bad one refused");
  samsungold::State s;
  expect(samsungold::state(f, s) && s.target == 22 && s.room == 19 && s.on && s.mode == 4, "older protocol: indoor state");
  f.source = samsungold::kOutdoor;
  expect(!samsungold::state(f, s), "older protocol: the outdoor unit is not a room");
}

/** 384 bytes heard on an AJ052FCJ3EH (2014) with two indoor units, one of them heating. */
static void olderCapture()
{
  const char *hex =
      "810c004d9c3432c8cc110037003700000000153432ccc819800000004ee1ca24dc3432c8f0f80256b0c31000c9142a34"
      "32c8add11100000000000000a53432c800f3552002371d9a0100fd343200c82803393e4744000000e73432c801f80346"
      "10c914000000b9343201c84020000000601b0047953432c8cc120000000000000000163432ccc8120000000000000000"
      "163432c8f0f8044ee1ca24000000853432c8add11100000000000000a53432c800c08a0084004200614164343200c820"
      "374c4f002210004ea03432c801c100000000630000006b343201c8204f494efd810c004e9f3432c8cc0f0049004d0049"
      "004c0a3432ccc8130000000000000000173432c8f0f8014871ca22000901183432c8add11100000000000000a53432c8"
      "00c23300000000ff0000c6343200c82d0000000000000000e53432c801c3000000380000000032343201c82103000041"
      "114065a6383432c8cc100042004500370037133432ccc815000a000a000a01263c3432c8f0f80256b0c31000c9142a34";
  samsungold::Framer framer;
  samsungold::Frame f;
  samsungold::State s, unit[2];
  int frames = 0, states = 0, current = -1, value = 0;
  for (const char *p = hex; p[0] && p[1]; p += 2)
  {
    const char two[3] = {p[0], p[1], 0};
    if (!framer.push(static_cast<uint8_t>(std::strtol(two, nullptr, 16)), f))
      continue;
    frames++;
    if (samsungold::state(f, s) && f.source < 2)
    {
      unit[f.source] = s;
      states++;
    }
    if (samsungold::mainsCurrent(f, value))
      current = value;
  }
  expect(frames == 27, "capture: all 27 whole messages");
  expect(states == 2, "capture: both indoor units");
  expect(!unit[0].on && unit[0].target == samsungold::kNoTemp && unit[0].room == 21, "capture: unit 0 off, no set temperature");
  expect(unit[1].on && unit[1].target == 24 && unit[1].room == 18, "capture: unit 1 on, 24 degrees");
  expect(samsungold::nasaMode(unit[1].mode) == 4 && samsungold::nasaFan(unit[1].fan) == 3, "capture: unit 1 heating, fan high");
  expect(current == 29, "capture: 2.9 A drawn");
  // 01>c8 2f from the same line: the room to a tenth.
  const uint8_t temps[8] = {0x01, 0x0E, 0x00, 0xBC, 0x00, 0xE3, 0x00, 0xDC};
  f.source = 1;
  f.command = samsungold::kCommandTemps;
  std::memcpy(f.data, temps, 8);
  expect(samsungold::roomTenths(f, value) && value == 188, "capture: 18.8 degrees in the room");
}

/** An outdoor unit and one indoor unit, to talk to. */
struct OldLine
{
  samsungold::Controller c;
  uint32_t now = 1000;
  uint32_t lastRegister = 0, shortest = 0xFFFFFFFF;
  int registers = 0, sets = 0, outOfTurn = 0;
  bool grants = true, answers = true, registered = false, turnOpen = false;
  uint8_t state[8] = {0x37, 0x4C, 0x4F, 0x00, 0x22, 0x10, 0x00, 0x4E}; // unit 0 of the capture, off
  uint8_t last[14] = {};

  void say(uint8_t from, uint8_t to, uint8_t cmd, const uint8_t (&data)[8])
  {
    samsungold::Frame f;
    f.source = from, f.destination = to, f.command = cmd;
    std::memcpy(f.data, data, 8);
    c.lineBusy();
    c.heard(f, now);
  }
  void listen(int ms)
  {
    for (int i = 0; i < ms; i++, now++)
    {
      uint8_t out[14];
      if (!c.poll(now, out))
        continue;
      if (out[3] == 0xD1)
      {
        if (registers && now - lastRegister < shortest)
          shortest = now - lastRegister;
        lastRegister = now;
        registers++;
        registered = grants;
      }
      else
      {
        std::memcpy(last, out, 14);
        sets++;
        if (!turnOpen)
          outOfTurn++;
        if (answers)
        {
          uint8_t echo[8];
          std::memcpy(echo, out + 4, 8);
          say(out[2], 0xD0, 0x54, echo);
        }
      }
    }
  }
  void cycle(int count)
  {
    const uint8_t none[8] = {}, invite[8] = {0x11}, turn[8] = {1};
    for (int i = 0; i < count; i++)
    {
      say(0, 0xC8, 0x20, state);
      listen(40);
      say(0xC8, 0xF0, 0xF8, none);
      listen(40);
      say(0xC8, 0xAD, 0xD1, invite);
      listen(60);
      if (registered)
      {
        say(0xC8, 0xD0, 0xC6, turn);
        turnOpen = true;
        listen(30);
        turnOpen = false;
      }
      say(0xC8, 0, 0xF3, none);
      listen(330);
    }
  }
};

static void olderCommands()
{
  using C = samsungold::Controller;
  samsungold::Change on;
  on.on = 1, on.mode = 4, on.target = 22;

  uint8_t frame[14];
  samsungold::buildRegister(frame);
  const uint8_t reg[14] = {0x32, 0xD0, 0xC8, 0xD1, 0xD2, 0, 0, 0, 0, 0, 0, 0, 0xD0 ^ 0xC8 ^ 0xD1 ^ 0xD2, 0x34};
  expect(std::memcmp(frame, reg, 14) == 0, "older commands: the registration");

  {
    OldLine l;
    expect(l.c.request(0, on, l.now) == C::Refusal::UNKNOWN_UNIT, "older commands: a unit never heard is refused");
    l.cycle(200);
    expect(l.registers == 0 && l.sets == 0, "older commands: silent until somebody asks");
    expect(l.c.request(0, on, l.now) == C::Refusal::NONE, "older commands: accepted");
    l.cycle(4);
    expect(l.registers == 1 && l.sets == 1 && l.outOfTurn == 0, "older commands: one registration, one command, on its turn");
    expect(l.c.acked() == 1 && !l.c.pending(), "older commands: answered");
    const uint8_t want[8] = {0x1F, 21, 22, 4, 0xF4, 0x21, 0, 0};
    expect(l.last[2] == 0 && l.last[3] == 0xB0 && std::memcmp(l.last + 4, want, 8) == 0, "older commands: on, heat, 22 degrees");
    // A second change right after keeps the first, though the unit still reports the old state.
    samsungold::Change warmer;
    warmer.target = 24;
    l.c.request(0, warmer, l.now);
    l.cycle(4);
    expect(l.registers == 1 && l.sets == 2 && l.last[6] == 24 && l.last[7] == 4 && l.last[8] == 0xF4, "older commands: the next change builds on it");
    samsungold::Change swing;
    swing.swing = 3;
    l.c.request(0, swing, l.now);
    l.cycle(4);
    expect(l.last[4] == 0x1C && l.last[6] == 24 && l.last[8] == 0xF4, "older commands: both swings, the rest kept");
    // Off, a unit reports neither fan nor louvers (seen on a 2015 unit); on again, it keeps them.
    const uint8_t running[8] = {0x4F, 0x4E, 0x61, 0xE5, 0xA1, 0x1C, 0, 0x62}, stopped[8] = {0x4F, 0x4F, 0x61, 0, 0x21, 0x10, 0, 0x62};
    std::memcpy(l.state, running, 8);
    l.cycle(12);
    std::memcpy(l.state, stopped, 8);
    l.cycle(12);
    samsungold::Change again;
    again.on = 1;
    l.c.request(0, again, l.now);
    l.cycle(4);
    expect(l.last[4] == 0x1C && l.last[6] == (0xA0 | 24) && l.last[8] == 0xF4, "older commands: on again with the fan and louvers it had");
    // Asked from the web task, a moment after the loop took its own time: still sent.
    const uint32_t failed = l.c.failed();
    l.c.request(0, on, l.now + 5);
    l.cycle(4);
    expect(l.c.failed() == failed && l.last[6] == (0xA0 | 22), "older commands: a request newer than the loop's clock is not old");
    samsungold::Change bad;
    bad.target = 40;
    expect(l.c.request(0, bad, l.now) == C::Refusal::BAD_VALUE, "older commands: 40 degrees refused");
  }
  {
    OldLine l; // the outdoor unit never gives the turn
    l.grants = false;
    l.cycle(1);
    l.c.request(0, on, l.now);
    l.cycle(100);
    expect(l.registers == 3 && l.shortest >= 10000 && l.sets == 0, "older commands: three registrations, ten seconds apart");
    expect(l.c.locked(l.now) && !l.c.pending() && l.c.failed() == 1, "older commands: then it gives up");
    expect(l.c.request(0, on, l.now) == C::Refusal::NO_ANSWER, "older commands: and stays quiet");
    l.cycle(500);
    expect(l.registers == 3 && l.c.locked(l.now), "older commands: for five minutes");
    l.cycle(200);
    expect(l.c.request(0, on, l.now) == C::Refusal::NONE, "older commands: before trying again");
  }
  {
    OldLine l; // off for some minutes, everybody asleep
    l.cycle(5);
    l.listen(400000);
    expect(l.registers == 0 && l.sets == 0, "older asleep: left alone until somebody asks");
    l.c.request(0, on, l.now);
    l.listen(2000);
    expect(l.registers == 1 && l.sets == 0, "older asleep: one registration on the silent line wakes it");
    l.cycle(4);
    expect(l.sets == 1 && l.c.acked() == 1 && l.outOfTurn == 0, "older asleep: awake, the command goes on its turn");
  }
  {
    OldLine l; // asleep, woken only to read the room
    l.cycle(5);
    l.c.lookIn();
    l.listen(2000);
    expect(l.registers == 0, "older look: nothing is sent while the line talks");
    l.listen(10000);
    l.c.lookIn();
    l.listen(60000);
    expect(l.registers == 1 && l.sets == 0 && l.c.failed() == 0, "older look: one registration, and no more without an answer");
    l.c.request(0, on, l.now);
    l.listen(1000);
    l.cycle(4);
    expect(l.sets == 1 && l.c.acked() == 1, "older look: a command afterwards goes as always");
  }
  {
    OldLine l; // asleep and not waking
    l.cycle(5);
    l.listen(10000);
    l.c.request(0, on, l.now);
    l.listen(120000);
    expect(l.registers == 3 && l.shortest >= samsungold::kRegisterEveryMs && l.c.failed() == 1 && !l.c.pending(), "older asleep: three tries, ten seconds apart, then silence");
    expect(l.c.request(0, on, l.now) == C::Refusal::NO_ANSWER, "older asleep: and five minutes of rest");
  }
  {
    OldLine l; // the board restarted while the unit slept
    samsungold::State was;
    was.target = 21, was.mode = 0x21, was.fan = 5, was.swing = 0x1A;
    l.c.remember(0, was);
    l.listen(20000);
    samsungold::Change just;
    just.on = 1;
    expect(l.c.request(0, just, l.now) == C::Refusal::NONE, "older asleep: a remembered unit can be asked");
    l.listen(1000);
    l.cycle(4);
    expect(l.last[4] == 0x1A && l.last[6] == (0xA0 | 21) && l.last[8] == 0xF4, "older asleep: on with what it had before the restart");
  }
  {
    OldLine l; // the unit never answers
    l.answers = false;
    l.cycle(1);
    l.c.request(0, on, l.now);
    l.cycle(120);
    expect(l.sets == 3 && l.c.failed() == 1 && l.registers == 1, "older commands: three times at most");
  }
  {
    OldLine l; // the outdoor unit reports an error
    l.cycle(1);
    l.c.request(0, on, l.now);
    const uint8_t error[8] = {0, 0, 0, 0, 0, 0, 0x01, 0x01};
    l.say(0xC8, 0, 0xF0, error);
    l.cycle(20);
    expect(l.registers == 0 && l.sets == 0 && l.c.error() == 0x101, "older commands: nothing while there is an error");
    expect(l.c.request(0, on, l.now) == C::Refusal::OUTDOOR_ERROR, "older commands: and new ones are refused");
  }
}

int main()
{
  olderProtocol();
  olderCapture();
  olderCommands();
  // CRC-16/XMODEM check value.
  const char *check = "123456789";
  expect(nasa::crc16(reinterpret_cast<const uint8_t *>(check), 9) == 0x31C3, "crc16 xmodem check value");

  // Message sizes come from the number.
  expect(nasa::kindOf(0x4000) == nasa::MessageKind::ENUM, "0x4000 is an enum");
  expect(nasa::kindOf(0x4201) == nasa::MessageKind::VARIABLE, "0x4201 is a variable");
  expect(nasa::kindOf(0x8413) == nasa::MessageKind::LONG_VARIABLE, "0x8413 is a long variable");
  expect(nasa::kindOf(0x4600) == nasa::MessageKind::STRUCTURE, "0x46xx is a structure");

  // 20.FF.FF is everyone, or a unit without a number: never an «AC 256».
  expect(nasa::isIndoorUnit(at(0x20, 0x00, 0x02)), "20.00.02 is an indoor unit");
  expect(!nasa::isIndoorUnit(at(0x20, 0xFF, 0xFF)) && !nasa::isIndoorUnit(at(0x20, 0x00, 0xFF)), "FF is nobody's address");
  expect(!nasa::isIndoorUnit(at(0x10, 0x00, 0x00)), "the outdoor unit is not an indoor one");

  // A whole packet.
  {
    const std::vector<uint8_t> p = sample();
    nasa::Packet out;
    expect(nasa::parse(p.data(), p.size(), out) == nasa::Parse::OK, "sample packet parses");
    expect(out.source.cls == 0x20 && out.destination.cls == 0xB0, "addresses");
    expect(out.packetType == 1 && out.dataType == 4 && out.packetNumber == 0x2A, "type and number");
    expect(out.count == 4 && out.declaredCount == 4, "four messages");
    expect(out.messages[0].number == 0x4000 && out.messages[0].value == 1, "power on");
    expect(out.messages[1].value == 4, "mode heat");
    expect(out.messages[2].value == 215 && out.messages[2].size == 2, "setpoint 21.5");
    expect(out.messages[3].value == 198, "room 19.8");
  }

  // Negative values and a long variable.
  {
    const std::vector<uint8_t> p = packet(0x10, 0x00, 0xB0, 0xFF,
                                          {{0x8204, {0xFF, 0xCE}}, {0x8413, {0x00, 0x01, 0x86, 0xA0}}});
    nasa::Packet out;
    expect(nasa::parse(p.data(), p.size(), out) == nasa::Parse::OK, "outdoor packet parses");
    expect(out.messages[0].value == -50, "outdoor -5.0 C");
    expect(out.messages[1].value == 100000 && out.messages[1].size == 4, "long variable");
  }

  // A structure fills the rest of the packet, alone.
  {
    const std::vector<uint8_t> p = packet(0x20, 0x00, 0x62, 0x00, {{0x4612, {1, 2, 3, 4, 5, 6, 7}}});
    nasa::Packet out;
    expect(nasa::parse(p.data(), p.size(), out) == nasa::Parse::OK, "structure parses");
    expect(out.messages[0].size == 7 && out.messages[0].value == 0, "structure size");
  }

  // Damage is reported, not guessed at.
  {
    std::vector<uint8_t> p = sample();
    p[20] ^= 0x01;
    nasa::Packet out;
    expect(nasa::parse(p.data(), p.size(), out) == nasa::Parse::BAD_CRC, "flipped bit fails the crc");
    p = sample();
    p.back() = 0x00;
    expect(nasa::parse(p.data(), p.size(), out) == nasa::Parse::BAD_END, "missing end marker");
    p = sample();
    expect(nasa::parse(p.data(), p.size() - 1, out) == nasa::Parse::BAD_SIZE, "short packet");
    // The count says five messages, the bytes hold four.
    std::vector<uint8_t> body(p.begin() + 3, p.end() - 3);
    body[9] = 5;
    const uint16_t crc = nasa::crc16(body.data(), body.size());
    p[12] = 5;
    p[p.size() - 3] = static_cast<uint8_t>(crc >> 8);
    p[p.size() - 2] = static_cast<uint8_t>(crc & 0xFF);
    expect(nasa::parse(p.data(), p.size(), out) == nasa::Parse::BAD_MESSAGES, "count beyond the bytes");
  }

  // The framer finds packets in a stream with noise between and around them.
  {
    std::vector<uint8_t> stream = {0x00, 0xFF, 0x32, 0x00};      // noise, including a lone start marker
    const std::vector<uint8_t> a = sample();
    const std::vector<uint8_t> b = packet(0x10, 0x00, 0x20, 0x00, {{0x8204, {0x00, 0x64}}});
    stream.insert(stream.end(), a.begin(), a.end());
    stream.push_back(0x55);
    stream.insert(stream.end(), b.begin(), b.end());
    stream.insert(stream.end(), a.begin(), a.end()); // back to back

    nasa::Framer framer;
    int ok = 0, bad = 0;
    for (uint8_t byte : stream)
    {
      bool ready = framer.push(byte);
      while (ready)
      {
        nasa::Packet out;
        if (nasa::parse(framer.packet(), framer.packetLength(), out) == nasa::Parse::OK)
        {
          ok++;
          ready = framer.accept();
        }
        else
        {
          bad++;
          ready = framer.reject();
        }
      }
    }
    expect(ok == 3, "three packets found in the stream");
    std::printf("framer: %d ok, %d rejected, %u bytes dropped\n", ok, bad, framer.droppedBytes());
  }

  // Names are hints for the log.
  expect(std::strcmp(nasa::addressClassName(0x20), "interior") == 0, "indoor class name");
  expect(nasa::addressClassName(0x7E) == nullptr, "unknown class has no name");
  expect(nasa::messageName(0x4203) != nullptr && nasa::messageName(0x1234) == nullptr, "message hints");

  controlRequests();
  {
    samsungold::Frame f;
    f.source = 0xC8, f.destination = 0, f.command = 0xC5;
    f.data[2] = 45;
    int tenths = 0;
    expect(samsungold::energySinceOn(f, tenths) && tenths == 45, "older: 4.5 kWh since it was turned on");
    f.command = 0xF3;
    expect(!samsungold::energySinceOn(f, tenths), "older: the drive message is not the energy counter");
  }
  {
    nasa::Climate c;
    expect(c.swing() == -1, "swing: unknown until heard");
    c.apply(nasa::kMsgSwingV, 0);
    c.apply(nasa::kMsgSwingH, 1);
    expect(c.swing() == 2 && std::strcmp(nasa::swingName(c.swing()), "horizontal") == 0, "swing: side to side");
    nasa::Command m[nasa::kMaxRequestMessages];
    expect(nasa::swingCommands("vertical", m) == 2 && m[0].value == 1 && m[1].value == 0, "swing: vertical stops the other");
    expect(nasa::swingCommands("diagonal", m) == 0, "swing: an unknown name is refused");
  }
  if (failures == 0)
    std::printf("OK\n");
  return failures == 0 ? 0 : 1;
}
