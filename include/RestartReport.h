#pragma once
// Why the device last restarted, carried across the restart itself.
//
// The device log lives in RAM, so the restart it should explain is exactly what
// erases it, and a device stuck restarting every thirty seconds could only be
// diagnosed with a USB cable. Before a restart it asks for itself, the device now
// writes the reason and the last few log lines to memory that survives a software
// restart (RTC memory: lost on a power cut, which is fine -- a power cut needs no
// explaining). The next boot reads it once and sends it to the cloud with its
// configuration, where it shows on the device's page.
//
// On the ESP8266 a crash writes one too, from the core's crash handler: what
// kind of crash, where, the code addresses found on the stack (decoded against
// the release's .elf they give the call chain) and the log tail. A hardware
// watchdog never gets to run anything; for that, and for a crash on the ESP32,
// the boot still knows the chip's own reset reason, and that is reported.
#include <stddef.h>
#include <stdint.h>
#ifdef ESP8266
#include <pgmspace.h>
#define RESTARTREPORT_PROGMEM PROGMEM
#define RESTARTREPORT_P(literal) PSTR(literal)
#define RESTARTREPORT_BYTE(address) pgm_read_byte(address)
#else
#define RESTARTREPORT_PROGMEM
#define RESTARTREPORT_P(literal) (literal)
#define RESTARTREPORT_BYTE(address) (*(address))
#endif

namespace restartreport
{
  /** Bytes for the reason and the log tail together, NUL included. */
  constexpr size_t TEXT_SIZE = 360;

  /** Stored image: what the RTC memory holds. Plain data so it can be copied
   *  to and from that memory as words, and checked on the host. */
  struct Image
  {
    uint32_t magic;
    uint32_t checksum;
    char text[TEXT_SIZE];
  };

  constexpr uint32_t MAGIC = 0x52535450; // "RSTP"

  /** Code addresses kept from the stack of a crash. */
  constexpr size_t MAX_TRACE = 12;
  /** How far up the stack to look for them, in words. */
  constexpr size_t MAX_SCAN_WORDS = 1024;

  /** FNV-1a over the text up to its NUL. */
  inline uint32_t checksumOf(const char *text, size_t size)
  {
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < size && text[i] != '\0'; i++)
    {
      hash ^= static_cast<uint8_t>(text[i]);
      hash *= 16777619u;
    }
    return hash;
  }

  /** Marks a filled-in text as a report: what valid() checks. */
  inline void seal(Image &image)
  {
    image.text[TEXT_SIZE - 1] = '\0';
    image.magic = MAGIC;
    image.checksum = checksumOf(image.text, TEXT_SIZE);
  }

  /**
   * Fills an image with "reason\nline\nline..." -- the reason first, then as many
   * of `lines` (oldest first, one per line) as fit, keeping the newest ones: the
   * last thing the device did is what explains the restart.
   */
  inline void compose(Image &image, const char *reason, const char *lines)
  {
    for (size_t i = 0; i < TEXT_SIZE; i++)
      image.text[i] = '\0';
    size_t used = 0;
    const char *r = (reason != nullptr && reason[0] != '\0') ? reason : "pedido";
    while (*r != '\0' && *r != '\n' && used < TEXT_SIZE - 2)
      image.text[used++] = *r++;
    if (lines != nullptr && lines[0] != '\0')
    {
      size_t length = 0;
      while (lines[length] != '\0')
        length++;
      while (length > 0 && lines[length - 1] == '\n')
        length--;
      const size_t room = TEXT_SIZE - 1 - used - 1; // newline, NUL
      size_t start = 0;
      if (length > room)
      {
        // Keep the tail, starting on a whole line.
        start = length - room;
        while (start < length && lines[start - 1] != '\n')
          start++;
      }
      if (start < length)
      {
        image.text[used++] = '\n';
        for (size_t i = start; i < length && used < TEXT_SIZE - 1; i++)
          image.text[used++] = lines[i];
      }
    }
    seal(image);
  }

  /**
   * Where in loop() the ESP8266 was, for a crash that no stack explains: a soft
   * watchdog says where the CPU was when it struck, which is not always where
   * the time went (a 9.264 board died right after returning from the mDNS
   * update, and the pc alone could not say whether that call had taken the
   * three seconds). The loop sets the phase it enters; a crash reports the last
   * one and how long ago it began. PHASE_NONE is "not in loop()'s own steps":
   * the SDK, the timers and the network callbacks between two passes.
   */
  enum Phase : uint8_t
  {
    PHASE_NONE = 0,
    PHASE_SETUP,
    PHASE_ROUTINES,
    PHASE_WIFI,
    PHASE_MDNS_UPDATE,
    PHASE_MDNS_REFRESH,
    PHASE_OTA_RETRY,
    PHASE_ACTUATORS,
    PHASE_WEB,
    PHASE_MQTT,
    PHASE_MQTT_DISCOVERY,
    PHASE_LED,
    PHASE_SENSORS,
    PHASE_I2C_DISCOVERY,
    PHASE_COUNT
  };

  /** Longest phase name, NUL included. */
  constexpr size_t PHASE_NAME_SIZE = 11;

  /** The phase names, in flash on the ESP8266: its static RAM is within a few
   *  hundred bytes of its budget and may not grow (tools/size_report.py). */
  static const char kPhaseNames[PHASE_COUNT][PHASE_NAME_SIZE] RESTARTREPORT_PROGMEM = {
      "fora", "setup", "rotinas", "wifi", "mdns", "mdns-ini", "ota",
      "atuadores", "web", "mqtt", "descoberta", "led", "sensores", "i2c"};

  /** Copies the name the report prints for a phase into out ("?" for a value
   *  that is none of them). Returns its length; out stays terminated. */
  inline size_t copyPhaseName(uint8_t phase, char *out, size_t size)
  {
    if (out == nullptr || size == 0)
      return 0;
    size_t n = 0;
    if (phase < PHASE_COUNT)
    {
      while (n + 1 < size && n < PHASE_NAME_SIZE && RESTARTREPORT_BYTE(&kPhaseNames[phase][n]) != '\0')
      {
        out[n] = static_cast<char>(RESTARTREPORT_BYTE(&kPhaseNames[phase][n]));
        n++;
      }
    }
    else if (size > 1)
      out[n++] = '?';
    out[n] = '\0';
    return n;
  }

  /** What the chip and the core know when the ESP8266 crashes. */
  struct CrashFacts
  {
    uint32_t reason;            // rst_info.reason: 1 hw wdt, 2 exception, 3 sw wdt, 253 stack smash, 254 abort/panic
    uint32_t exccause;          // Xtensa exception cause (28/29: bad load/store address, 0: illegal instruction...)
    uint32_t epc1;              // where the exception or the soft watchdog struck
    uint32_t excvaddr;          // the address an exception tried to use
    uint32_t failedAllocCaller; // who last asked for memory and got none (0: nobody)
    uint32_t failedAllocSize;
    uint8_t phase;          // the last loop() phase entered (0: none, nothing is printed)
    uint32_t phaseAgeMs;    // milliseconds since it was entered
    uint32_t trace[MAX_TRACE];
    size_t traceCount;
  };

  /** Flash-mapped code (irom) or IRAM: what a return address on the stack looks like. */
  inline bool isCodeAddress(uint32_t value)
  {
    return (value >= 0x40200000u && value < 0x40300000u) || (value >= 0x40100000u && value < 0x40108000u);
  }

  /**
   * Walks the stack from where the crash left it towards its top and keeps the
   * first values that look like code addresses, without repeating one twice in
   * a row. Not every one is a live return address -- the stack holds stale ones
   * too -- which is how the usual exception decoder reads a dump as well.
   */
  inline size_t collectTrace(const uint32_t *from, const uint32_t *to, uint32_t *trace, size_t max)
  {
    size_t count = 0;
    for (size_t i = 0; from != nullptr && from + i < to && i < MAX_SCAN_WORDS && count < max; i++)
    {
      const uint32_t value = from[i];
      if (isCodeAddress(value) && (count == 0 || trace[count - 1] != value))
        trace[count++] = value;
    }
    return count;
  }

  /** Bounded writer for the crash path: no printf, no allocation. */
  struct TextOut
  {
    char *out;
    size_t size;
    size_t used;

    void put(char c)
    {
      if (used + 1 < size)
      {
        out[used++] = c;
        out[used] = '\0';
      }
    }
    /** A literal of the report, wrapped in RESTARTREPORT_P(): in flash on the
     *  ESP8266, whose static RAM may not grow. Also reads a name in RAM. */
    void text(const char *s)
    {
      for (char c = static_cast<char>(RESTARTREPORT_BYTE(s)); c != '\0'; c = static_cast<char>(RESTARTREPORT_BYTE(++s)))
        put(c);
    }
    void hex(uint32_t value, int digits)
    {
      for (int shift = (digits - 1) * 4; shift >= 0; shift -= 4)
        put("0123456789abcdef"[(value >> shift) & 0xF]);
    }
    void dec(uint32_t value)
    {
      char digits[10];
      int n = 0;
      do
      {
        digits[n++] = static_cast<char>('0' + value % 10);
        value /= 10;
      } while (value != 0);
      while (n > 0)
        put(digits[--n]);
    }
  };

  /**
   * One line saying what crashed, e.g.
   *   "falha exc 28 pc 4020a1b2 addr 00000000 ph mdns 3150ms oom 1024B @4020c3d4 bt 20a1b2 21f00c"
   * ("ph": the loop() phase it was in and for how long, when it was in one.)
   * The trace drops the "40" every code address starts with, so twelve of them
   * leave room for the log tail. Returns the length written.
   */
  inline size_t describeCrash(char *out, size_t size, const CrashFacts &facts)
  {
    if (out == nullptr || size == 0)
      return 0;
    out[0] = '\0';
    TextOut line{out, size, 0};
    line.text(RESTARTREPORT_P("falha "));
    switch (facts.reason)
    {
    case 2:
      line.text(RESTARTREPORT_P("exc "));
      line.dec(facts.exccause);
      line.text(RESTARTREPORT_P(" pc "));
      line.hex(facts.epc1, 8);
      line.text(RESTARTREPORT_P(" addr "));
      line.hex(facts.excvaddr, 8);
      break;
    case 3:
      line.text(RESTARTREPORT_P("wdt-sw pc "));
      line.hex(facts.epc1, 8);
      break;
    case 1:
      line.text(RESTARTREPORT_P("wdt-hw"));
      break;
    case 253:
      line.text(RESTARTREPORT_P("pilha"));
      break;
    case 254:
      line.text(RESTARTREPORT_P("abort"));
      break;
    default:
      line.text(RESTARTREPORT_P("reset "));
      line.dec(facts.reason);
      break;
    }
    if (facts.phase != PHASE_NONE)
    {
      // Spelled out by character: a literal would take static RAM.
      line.put(' ');
      line.put('p');
      line.put('h');
      line.put(' ');
      char name[PHASE_NAME_SIZE];
      copyPhaseName(facts.phase, name, sizeof(name));
      line.text(name);
      line.put(' ');
      line.dec(facts.phaseAgeMs);
      line.put('m');
      line.put('s');
    }
    if (facts.failedAllocCaller != 0)
    {
      line.text(RESTARTREPORT_P(" oom "));
      line.dec(facts.failedAllocSize);
      line.text(RESTARTREPORT_P("B @"));
      line.hex(facts.failedAllocCaller, 8);
    }
    if (facts.traceCount > 0)
    {
      line.text(RESTARTREPORT_P(" bt"));
      for (size_t i = 0; i < facts.traceCount && i < MAX_TRACE; i++)
      {
        line.put(' ');
        line.hex(facts.trace[i] & 0x00FFFFFFu, 6);
      }
    }
    return line.used;
  }

  /** True when the image is one this firmware wrote and nothing has damaged it. */
  inline bool valid(const Image &image)
  {
    if (image.magic != MAGIC)
      return false;
    bool terminated = false;
    for (size_t i = 0; i < TEXT_SIZE && !terminated; i++)
      terminated = image.text[i] == '\0';
    return terminated && image.checksum == checksumOf(image.text, TEXT_SIZE);
  }

  // Device side (src/RestartReport.cpp).
#ifdef ESP8266
  /** loop() is entering this phase: remembered (one byte, one word) for the
   *  crash report. Costs a store and a millis(); a no-op on the other chips,
   *  whose crashes the core reports itself. */
  void enterPhase(Phase phase);
#else
  inline void enterPhase(Phase) {}
#endif
  /** Before a restart the device asks for: store the reason and the log tail. */
  void arm(const char *reason);
  /** At boot, once: the stored report, or empty when there is none. Clears it. */
  void takeAtBoot();
  /** What takeAtBoot found, for this whole boot: the reason, a newline, the log
   *  tail. Empty after a power-on, a hardware watchdog or an ESP32 crash. */
  const char *previous();
} // namespace restartreport
