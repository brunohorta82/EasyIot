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
// A crash or a watchdog never gets to write anything; for those the boot still
// knows the chip's own reset reason, and that is reported instead.
#include <stddef.h>
#include <stdint.h>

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
    image.magic = MAGIC;
    image.checksum = checksumOf(image.text, TEXT_SIZE);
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
  /** Before a restart the device asks for: store the reason and the log tail. */
  void arm(const char *reason);
  /** At boot, once: the stored report, or empty when there is none. Clears it. */
  void takeAtBoot();
  /** What takeAtBoot found, for this whole boot: the reason, a newline, the log
   *  tail. Empty after a power-on or a crash. */
  const char *previous();
} // namespace restartreport
