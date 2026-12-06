#pragma once
// Is this firmware image one an ESP8266 can boot?
//
// The ESP8266 core's Updater only checks that an image starts with 0xE9 and
// that the flash size in its header is not larger than the chip. Every ESP32,
// ESP32-C3 and ESP32-C6 image starts with 0xE9 too, and their size field
// (0x30 = 8 MB on an ESP32) reads as 2 MB on an ESP8266, so the Updater accepts
// them, eboot copies them over the running firmware and the board never boots
// again -- recoverable only over a USB cable. The panel warned about it, but
// its own check was that same first byte.
//
// An Arduino ESP8266 image is two images back to back: eboot at 0x0000, whose
// entry point is in the ESP8266's instruction RAM (0x4010xxxx), and the
// application at 0x1000, whose entry is in that RAM as well and whose first
// segment is the flash-mapped code (0x402xxxxx). ESP32-family images have their
// entry at 0x4008xxxx (ESP32), 0x4038xxxx (C3) or 0x4080xxxx (C6), so the first
// header already tells them apart. Plain logic, so it can be checked on the host.
#include <stddef.h>
#include <stdint.h>

namespace otaimage
{
  /** Bytes of a header the check reads: magic, segments, mode, size/freq,
   *  entry point and the first segment's load address. */
  constexpr size_t HEADER_BYTES = 12;
  /** Where the application image starts, after eboot's 4 KB sector. */
  constexpr uint32_t APP_OFFSET = 0x1000;
  /** The ESP8266 maps at most 1 MB of flash for code: a larger image cannot run. */
  constexpr uint32_t MAX_IMAGE_BYTES = 0x100000;

  enum class Verdict : uint8_t
  {
    OK,
    COMPRESSED,    // gzip: eboot inflates it; its contents cannot be checked here
    TOO_SMALL,     // ends before the application header
    TOO_LARGE,     // larger than the ESP8266 can map
    NOT_FIRMWARE,  // no 0xE9 image header
    OTHER_CHIP,    // a valid image, but not for an ESP8266 (an ESP32, C3, C6...)
    NO_APPLICATION // eboot but no ESP8266 application after it
  };

  inline uint32_t le32(const uint8_t *bytes)
  {
    return static_cast<uint32_t>(bytes[0]) | (static_cast<uint32_t>(bytes[1]) << 8) |
           (static_cast<uint32_t>(bytes[2]) << 16) | (static_cast<uint32_t>(bytes[3]) << 24);
  }

  /** Instruction RAM, where eboot and the application's entry point live. */
  inline bool inIram(uint32_t address)
  {
    return address >= 0x40100000u && address < 0x40110000u;
  }

  /** Flash-mapped code (irom0), the application's first segment. */
  inline bool inIrom(uint32_t address)
  {
    return address >= 0x40200000u && address < 0x40300000u;
  }

  /**
   * `boot` is the first HEADER_BYTES of the image, `app` the HEADER_BYTES at
   * APP_OFFSET (ignored when the image is shorter), `size` the image length.
   */
  inline Verdict check(const uint8_t *boot, const uint8_t *app, uint32_t size)
  {
    if (size >= 2 && boot[0] == 0x1f && boot[1] == 0x8b)
      return Verdict::COMPRESSED;
    if (size < HEADER_BYTES || boot[0] != 0xE9)
      return Verdict::NOT_FIRMWARE;
    if (!inIram(le32(boot + 4)))
      return Verdict::OTHER_CHIP;
    if (size > MAX_IMAGE_BYTES)
      return Verdict::TOO_LARGE;
    if (size < APP_OFFSET + HEADER_BYTES)
      return Verdict::TOO_SMALL;
    if (app[0] != 0xE9 || !inIram(le32(app + 4)) || !inIrom(le32(app + 8)))
      return Verdict::NO_APPLICATION;
    return Verdict::OK;
  }

  inline bool accepted(Verdict verdict)
  {
    return verdict == Verdict::OK || verdict == Verdict::COMPRESSED;
  }
} // namespace otaimage
