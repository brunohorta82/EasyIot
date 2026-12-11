#pragma once
// The tuning of the Hi-Link LD2410 and LD2412 presence radars: how far they
// look, how long they wait before calling a room empty, and how much energy a
// gate needs before it counts as a target. All of it lives in the radar's own
// flash; the firmware reads it at start-up and, when the user has asked for
// something else in the panel, writes only what differs.
//
// Both radars speak the same command frame:
//
//   FD FC FB FA | length (2, LE) | command (2, LE) | value ... | 04 03 02 01
//
// and answer with the same frame, the command word with 0x0100 set, then a
// two-byte status (0 = done) and the answer's data. Every exchange sits
// between "enable configuration" (0xFF) and "end configuration" (0xFE).
//
//   LD2410 (9 gates, 0.75 m each): read everything 0x61; set the maximum
//   moving gate, maximum still gate and the no-one duration 0x60; set one
//   gate's moving and still thresholds 0x64.
//   LD2412 (14 gates, 0.75 / 0.5 / 0.2 m): read the resolution 0x11, the basic
//   settings 0x12 (minimum gate, maximum gate, duration, OUT pin level), the
//   moving thresholds 0x13 and the still thresholds 0x14; set them with 0x02,
//   0x03 and 0x04. The LD2412's layout comes from ESPHome's ld2412 component.
//
// Nothing here is touched unless the user set it: a configuration without the
// fields leaves the radar exactly as it was (Settings::touchesAnything()).
//
// Pure: no Arduino, no JSON. The host test is tools/test_ld24_config.cpp.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace ld24
{
  enum class Model : uint8_t
  {
    LD2410,
    LD2412
  };

  static const uint8_t MAX_GATES = 14;
  static const uint16_t MAX_IDLE_SECONDS = 65535;
  static const uint8_t MAX_THRESHOLD = 100;

  inline uint8_t gateCount(Model model) { return model == Model::LD2410 ? 9 : 14; }

  /** The farthest gate the user may choose. The LD2410's manual allows 2-8;
   *  the LD2412's maximum gate is a count of gates (ESPHome writes its gate
   *  number + 1), 3-14. */
  inline uint8_t minMaxGate(Model model) { return model == Model::LD2410 ? 2 : 3; }
  inline uint8_t maxMaxGate(Model model) { return model == Model::LD2410 ? 8 : 14; }

  /** LD2412 distance resolution codes (0x11 / 0x01). */
  static const uint8_t RESOLUTION_075 = 0x00;
  static const uint8_t RESOLUTION_050 = 0x01;
  static const uint8_t RESOLUTION_020 = 0x03;

  /** Centimetres per gate. The LD2410 is fixed at 75 cm; an unknown LD2412
   *  code reads as its factory 75 cm. */
  inline uint8_t gateCentimetres(Model model, uint8_t resolution)
  {
    if (model == Model::LD2412)
    {
      if (resolution == RESOLUTION_050)
        return 50;
      if (resolution == RESOLUTION_020)
        return 20;
    }
    return 75;
  }

  /** The LD2410's factory thresholds (Hi-Link protocol, table 7). The LD2412
   *  has no published table, so the presets are LD2410-only. */
  static const uint8_t LD2410_FACTORY_MOVE[9] = {50, 50, 40, 30, 20, 15, 15, 15, 15};
  static const uint8_t LD2410_FACTORY_STILL[9] = {0, 0, 40, 40, 30, 30, 20, 20, 20};
  /** «Exterior» raises the gates from here on (4.5 m and beyond). */
  static const uint8_t OUTDOOR_FIRST_GATE = 6;
  static const uint8_t OUTDOOR_RAISE = 10;
  static const uint8_t SENSITIVE_LOWER = 5;

  enum class Preset : uint8_t
  {
    NONE, // leave the thresholds as the radar has them
    NORMAL,
    SENSITIVE,
    OUTDOOR
  };

  inline const char *presetText(Preset preset)
  {
    switch (preset)
    {
    case Preset::NORMAL:
      return "normal";
    case Preset::SENSITIVE:
      return "sensitive";
    case Preset::OUTDOOR:
      return "outdoor";
    default:
      return "";
    }
  }

  inline Preset presetFromText(const char *text)
  {
    if (text == nullptr)
      return Preset::NONE;
    if (strcmp(text, "normal") == 0)
      return Preset::NORMAL;
    if (strcmp(text, "sensitive") == 0)
      return Preset::SENSITIVE;
    if (strcmp(text, "outdoor") == 0)
      return Preset::OUTDOOR;
    return Preset::NONE;
  }

  /** What the user asked for. Every field has a "leave it alone" value, which
   *  is also its default. */
  struct Settings
  {
    int16_t maxGate = -1;     // -1: leave alone
    int32_t idleSeconds = -1; // -1: leave alone
    Preset preset = Preset::NONE;
    /** On: the per-gate thresholds below replace the preset. */
    bool advanced = false;
    uint8_t move[MAX_GATES] = {0};
    uint8_t still[MAX_GATES] = {0};

    bool touchesAnything() const
    {
      return maxGate >= 0 || idleSeconds >= 0 || preset != Preset::NONE || advanced;
    }
  };

  inline bool sameSettings(const Settings &a, const Settings &b)
  {
    return a.maxGate == b.maxGate && a.idleSeconds == b.idleSeconds && a.preset == b.preset &&
           a.advanced == b.advanced && memcmp(a.move, b.move, sizeof(a.move)) == 0 &&
           memcmp(a.still, b.still, sizeof(a.still)) == 0;
  }

  /** Brings stored or received values into range for the model. A gate of 0
   *  or less means "leave alone"; anything else outside the range is clamped. */
  inline void sanitize(Model model, Settings &settings)
  {
    if (settings.maxGate <= 0)
      settings.maxGate = -1;
    else if (settings.maxGate < minMaxGate(model))
      settings.maxGate = minMaxGate(model);
    else if (settings.maxGate > maxMaxGate(model))
      settings.maxGate = maxMaxGate(model);
    if (settings.idleSeconds < 0)
      settings.idleSeconds = -1;
    else if (settings.idleSeconds > MAX_IDLE_SECONDS)
      settings.idleSeconds = MAX_IDLE_SECONDS;
    if (model != Model::LD2410)
      settings.preset = Preset::NONE;
    for (uint8_t i = 0; i < MAX_GATES; i++)
    {
      const bool used = i < gateCount(model);
      if (!used || settings.move[i] > MAX_THRESHOLD)
        settings.move[i] = used ? MAX_THRESHOLD : 0;
      if (!used || settings.still[i] > MAX_THRESHOLD)
        settings.still[i] = used ? MAX_THRESHOLD : 0;
    }
  }

  /** What the radar says it has. Only meaningful when read is true. */
  struct Reported
  {
    bool read = false;
    uint8_t maxMovingGate = 0;
    uint8_t maxStillGate = 0; // the LD2410's own; the LD2412 has one maximum
    uint16_t idleSeconds = 0;
    uint8_t move[MAX_GATES] = {0};
    uint8_t still[MAX_GATES] = {0};
    // LD2412 only: written back unchanged with its maximum gate and duration.
    uint8_t minGate = 0;
    uint8_t outPinLevel = 0;
    uint8_t resolution = RESOLUTION_075;
  };

  /** The thresholds of a preset, from the LD2410's factory table. */
  inline void presetThresholds(Preset preset, uint8_t move[9], uint8_t still[9])
  {
    for (uint8_t i = 0; i < 9; i++)
    {
      int m = LD2410_FACTORY_MOVE[i];
      int s = LD2410_FACTORY_STILL[i];
      if (preset == Preset::SENSITIVE)
      {
        m -= SENSITIVE_LOWER;
        s -= SENSITIVE_LOWER;
      }
      else if (preset == Preset::OUTDOOR && i >= OUTDOOR_FIRST_GATE)
      {
        m += OUTDOOR_RAISE;
        s += OUTDOOR_RAISE;
      }
      move[i] = static_cast<uint8_t>(m < 0 ? 0 : (m > MAX_THRESHOLD ? MAX_THRESHOLD : m));
      still[i] = static_cast<uint8_t>(s < 0 ? 0 : (s > MAX_THRESHOLD ? MAX_THRESHOLD : s));
    }
  }

  /** The configuration the radar should end up with: what it has now, with
   *  only the settings the user chose laid over it. */
  inline Reported desired(Model model, const Reported &current, const Settings &settings)
  {
    Reported target = current;
    if (settings.maxGate > 0)
    {
      uint8_t gate = static_cast<uint8_t>(settings.maxGate);
      // The LD2412 refuses a maximum that is not past its minimum gate.
      if (model == Model::LD2412 && gate <= current.minGate)
        gate = static_cast<uint8_t>(current.minGate + 1);
      target.maxMovingGate = gate;
      target.maxStillGate = model == Model::LD2410 ? gate : current.maxStillGate;
    }
    if (settings.idleSeconds >= 0)
      target.idleSeconds = static_cast<uint16_t>(settings.idleSeconds);
    const uint8_t gates = gateCount(model);
    if (settings.advanced)
    {
      memcpy(target.move, settings.move, gates);
      memcpy(target.still, settings.still, gates);
    }
    else if (settings.preset != Preset::NONE && model == Model::LD2410)
    {
      presetThresholds(settings.preset, target.move, target.still);
    }
    if (model == Model::LD2410)
    {
      // Gates 0 and 1 have no still threshold on the LD2410: it keeps its own
      // value whatever is sent, and asking again would rewrite it every boot.
      target.still[0] = current.still[0];
      target.still[1] = current.still[1];
    }
    return target;
  }

  /** Which writes take the radar from current to target. Empty when the
   *  radar was never read: nothing is written blind. */
  struct Plan
  {
    bool basic = false;         // LD2410 0x60 / LD2412 0x02
    uint16_t gateMask = 0;      // LD2410: one 0x64 per bit
    bool moveArray = false;     // LD2412 0x03
    bool stillArray = false;    // LD2412 0x04
    bool any() const { return basic || gateMask != 0 || moveArray || stillArray; }
  };

  inline Plan plan(Model model, const Reported &current, const Reported &target)
  {
    Plan p;
    if (!current.read)
      return p;
    p.basic = current.maxMovingGate != target.maxMovingGate || current.idleSeconds != target.idleSeconds ||
              (model == Model::LD2410 && current.maxStillGate != target.maxStillGate);
    const uint8_t gates = gateCount(model);
    for (uint8_t i = 0; i < gates; i++)
    {
      const bool moveDiffers = current.move[i] != target.move[i];
      const bool stillDiffers = current.still[i] != target.still[i];
      if (model == Model::LD2410)
      {
        if (moveDiffers || stillDiffers)
          p.gateMask |= static_cast<uint16_t>(1u << i);
      }
      else
      {
        p.moveArray = p.moveArray || moveDiffers;
        p.stillArray = p.stillArray || stillDiffers;
      }
    }
    return p;
  }

  // ---------------------------------------------------------------------------
  // Frames
  // ---------------------------------------------------------------------------

  static const uint8_t CMD_ENABLE_CONFIG = 0xFF;
  static const uint8_t CMD_END_CONFIG = 0xFE;
  static const uint8_t LD2410_READ = 0x61;
  static const uint8_t LD2410_SET_BASIC = 0x60;
  static const uint8_t LD2410_SET_GATE = 0x64;
  static const uint8_t LD2412_READ_RESOLUTION = 0x11;
  static const uint8_t LD2412_READ_BASIC = 0x12;
  static const uint8_t LD2412_READ_MOVE = 0x13;
  static const uint8_t LD2412_READ_STILL = 0x14;
  static const uint8_t LD2412_SET_BASIC = 0x02;
  static const uint8_t LD2412_SET_MOVE = 0x03;
  static const uint8_t LD2412_SET_STILL = 0x04;

  struct Command
  {
    uint8_t code = 0;
    uint8_t length = 0; // bytes of value
    uint8_t value[MAX_GATES + 4] = {0};
  };

  /** The longest frame encode() writes: header, length, command, value, footer. */
  static const size_t MAX_FRAME = 4 + 2 + 2 + sizeof(Command().value) + 4;

  inline size_t encode(const Command &command, uint8_t *out)
  {
    static const uint8_t header[4] = {0xFD, 0xFC, 0xFB, 0xFA};
    static const uint8_t footer[4] = {0x04, 0x03, 0x02, 0x01};
    size_t n = 0;
    memcpy(out, header, 4);
    n += 4;
    const uint16_t length = static_cast<uint16_t>(2 + command.length);
    out[n++] = static_cast<uint8_t>(length & 0xFF);
    out[n++] = static_cast<uint8_t>(length >> 8);
    out[n++] = command.code;
    out[n++] = 0x00;
    memcpy(out + n, command.value, command.length);
    n += command.length;
    memcpy(out + n, footer, 4);
    n += 4;
    return n;
  }

  inline Command simple(uint8_t code)
  {
    Command c;
    c.code = code;
    return c;
  }

  inline Command enableConfig()
  {
    Command c;
    c.code = CMD_ENABLE_CONFIG;
    c.length = 2;
    c.value[0] = 0x01;
    return c;
  }

  /** Three (word, 32-bit LE value) pairs: the 0x60 and 0x64 layout. */
  inline Command ld2410Pairs(uint8_t code, uint32_t first, uint32_t second, uint32_t third)
  {
    Command c;
    c.code = code;
    c.length = 18;
    const uint32_t values[3] = {first, second, third};
    for (uint8_t i = 0; i < 3; i++)
    {
      c.value[i * 6] = i;
      c.value[i * 6 + 1] = 0x00;
      for (uint8_t b = 0; b < 4; b++)
        c.value[i * 6 + 2 + b] = static_cast<uint8_t>((values[i] >> (8 * b)) & 0xFF);
    }
    return c;
  }

  inline Command ld2410SetBasic(const Reported &target)
  {
    return ld2410Pairs(LD2410_SET_BASIC, target.maxMovingGate, target.maxStillGate, target.idleSeconds);
  }

  inline Command ld2410SetGate(const Reported &target, uint8_t gate)
  {
    return ld2410Pairs(LD2410_SET_GATE, gate, target.move[gate], target.still[gate]);
  }

  inline Command ld2412SetBasic(const Reported &target)
  {
    Command c;
    c.code = LD2412_SET_BASIC;
    c.length = 5;
    c.value[0] = target.minGate;
    c.value[1] = target.maxMovingGate;
    c.value[2] = static_cast<uint8_t>(target.idleSeconds & 0xFF);
    c.value[3] = static_cast<uint8_t>(target.idleSeconds >> 8);
    c.value[4] = target.outPinLevel;
    return c;
  }

  inline Command ld2412SetGates(const Reported &target, bool moving)
  {
    Command c;
    c.code = moving ? LD2412_SET_MOVE : LD2412_SET_STILL;
    c.length = MAX_GATES;
    memcpy(c.value, moving ? target.move : target.still, MAX_GATES);
    return c;
  }

  /** The writes of a plan, in the order they go out. */
  inline size_t commandsFor(Model model, const Plan &p, const Reported &target, Command *out, size_t room)
  {
    size_t n = 0;
    if (p.basic && n < room)
      out[n++] = model == Model::LD2410 ? ld2410SetBasic(target) : ld2412SetBasic(target);
    if (model == Model::LD2410)
    {
      for (uint8_t gate = 0; gate < 9 && n < room; gate++)
        if (p.gateMask & (1u << gate))
          out[n++] = ld2410SetGate(target, gate);
    }
    else
    {
      if (p.moveArray && n < room)
        out[n++] = ld2412SetGates(target, true);
      if (p.stillArray && n < room)
        out[n++] = ld2412SetGates(target, false);
    }
    return n;
  }

  /** The reads that fill a Reported, in order. */
  inline size_t readCommands(Model model, uint8_t *codes)
  {
    if (model == Model::LD2410)
    {
      codes[0] = LD2410_READ;
      return 1;
    }
    codes[0] = LD2412_READ_RESOLUTION;
    codes[1] = LD2412_READ_BASIC;
    codes[2] = LD2412_READ_MOVE;
    codes[3] = LD2412_READ_STILL;
    return 4;
  }

  /** One answer from the radar. */
  struct Ack
  {
    uint8_t code = 0;
    bool ok = false;
    uint8_t length = 0; // bytes of data after the status
    uint8_t data[48] = {0};
  };

  /** Reads answers out of the UART stream and skips everything else, data
   *  frames included. */
  class AckParser
  {
  public:
    /** True when the byte completed an answer, which is then in ack(). */
    bool feed(uint8_t byte)
    {
      switch (stage)
      {
      case Stage::HEADER:
        if (byte == headerByte(matched))
        {
          if (++matched == 4)
          {
            stage = Stage::LENGTH;
            matched = 0;
          }
        }
        else
        {
          matched = byte == headerByte(0) ? 1 : 0;
        }
        return false;
      case Stage::LENGTH:
        if (matched++ == 0)
        {
          length = byte;
          return false;
        }
        length = static_cast<uint16_t>(length | (byte << 8));
        matched = 0;
        if (length < 4 || length > sizeof(payload))
        {
          stage = Stage::HEADER;
          return false;
        }
        received = 0;
        stage = Stage::PAYLOAD;
        return false;
      case Stage::PAYLOAD:
        payload[received++] = byte;
        if (received == length)
          stage = Stage::FOOTER;
        return false;
      case Stage::FOOTER:
        if (byte != footerByte(matched))
        {
          stage = Stage::HEADER;
          matched = byte == headerByte(0) ? 1 : 0;
          return false;
        }
        if (++matched < 4)
          return false;
        stage = Stage::HEADER;
        matched = 0;
        return decode();
      }
      return false;
    }

    const Ack &ack() const { return last; }

  private:
    enum class Stage : uint8_t
    {
      HEADER,
      LENGTH,
      PAYLOAD,
      FOOTER
    };
    static uint8_t headerByte(uint8_t i) { return static_cast<uint8_t>(0xFD - i); }
    static uint8_t footerByte(uint8_t i) { return static_cast<uint8_t>(0x04 - i); }

    bool decode()
    {
      // An answer's command word has 0x01 in its high byte.
      if (payload[1] != 0x01)
        return false;
      last = Ack();
      last.code = payload[0];
      last.ok = payload[2] == 0x00 && payload[3] == 0x00;
      last.length = static_cast<uint8_t>(length - 4);
      memcpy(last.data, payload + 4, last.length);
      return true;
    }

    Stage stage = Stage::HEADER;
    uint8_t matched = 0;
    uint16_t length = 0;
    uint16_t received = 0;
    uint8_t payload[sizeof(Ack().data) + 4] = {0};
    Ack last;
  };

  /** Copies what a read answer says into reported. False for an answer that
   *  is not a read, failed, or is too short to hold what it should. */
  inline bool absorb(Model model, const Ack &ack, Reported &reported)
  {
    if (!ack.ok)
      return false;
    if (model == Model::LD2410)
    {
      // 0xAA, the radar's gate count (8), max moving, max still, 9 moving,
      // 9 still, duration (2, LE).
      if (ack.code != LD2410_READ || ack.length < 24 || ack.data[0] != 0xAA)
        return false;
      reported.maxMovingGate = ack.data[2];
      reported.maxStillGate = ack.data[3];
      memcpy(reported.move, ack.data + 4, 9);
      memcpy(reported.still, ack.data + 13, 9);
      reported.idleSeconds = static_cast<uint16_t>(ack.data[22] | (ack.data[23] << 8));
      return true;
    }
    switch (ack.code)
    {
    case LD2412_READ_RESOLUTION:
      if (ack.length < 1)
        return false;
      reported.resolution = ack.data[0];
      return true;
    case LD2412_READ_BASIC:
      // Minimum gate, maximum gate, duration (2, LE), OUT pin level.
      if (ack.length < 5)
        return false;
      reported.minGate = ack.data[0];
      reported.maxMovingGate = ack.data[1];
      reported.maxStillGate = ack.data[1];
      reported.idleSeconds = static_cast<uint16_t>(ack.data[2] | (ack.data[3] << 8));
      reported.outPinLevel = ack.data[4];
      return true;
    case LD2412_READ_MOVE:
    case LD2412_READ_STILL:
      if (ack.length < MAX_GATES)
        return false;
      memcpy(ack.code == LD2412_READ_MOVE ? reported.move : reported.still, ack.data, MAX_GATES);
      return true;
    default:
      return false;
    }
  }
} // namespace ld24
