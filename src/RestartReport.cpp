#include "RestartReport.h"
#include "DeviceLog.h"
#include <Arduino.h>
#include <string.h>
#ifdef ESP8266
extern "C"
{
#include <user_interface.h> // struct rst_info, for the crash handler
}
#endif

namespace
{
#ifdef ESP32
  RTC_NOINIT_ATTR restartreport::Image stored;
#else
  // RTC user memory is 512 bytes in 4-byte blocks. The first 128 bytes are where
  // the bootloader reads its OTA command (eboot), and the cloud's restart counter
  // already sits at block 0 for that reason -- it only has to survive ordinary
  // restarts. This report goes after the bootloader's area, at block 32.
  constexpr uint32_t kRtcBlock = 32;
  static_assert(sizeof(restartreport::Image) <= 512 - kRtcBlock * 4,
                "the report must fit in RTC user memory after the bootloader's area");
#endif
  // On the heap, and only when there is a report: the ESP8266's static RAM is
  // within a few hundred bytes of its budget.
  char *found = nullptr;
#ifdef ESP8266
  // Where loop() is (enterPhase), for the crash handler: 5 bytes of static RAM.
  volatile uint8_t currentPhase = restartreport::PHASE_NONE;
  volatile uint32_t phaseSince = 0;
#endif

  void write(const restartreport::Image &image)
  {
#ifdef ESP32
    memcpy(&stored, &image, sizeof(image));
#else
    ESP.rtcUserMemoryWrite(kRtcBlock, reinterpret_cast<uint32_t *>(const_cast<restartreport::Image *>(&image)),
                           sizeof(image));
#endif
  }

  bool read(restartreport::Image &image)
  {
#ifdef ESP32
    memcpy(&image, &stored, sizeof(image));
    return true;
#else
    return ESP.rtcUserMemoryRead(kRtcBlock, reinterpret_cast<uint32_t *>(&image), sizeof(image));
#endif
  }
} // namespace

namespace restartreport
{
#ifdef ESP8266
  void enterPhase(Phase phase)
  {
    currentPhase = phase;
    phaseSince = millis();
  }
#endif

  void arm(const char *reason)
  {
    deviceLog("reinicio: %s", (reason != nullptr && reason[0] != '\0') ? reason : "pedido");
    // The whole log is at most a few KB on the heap for a moment; the device is
    // about to restart, and this is the last thing it does.
    const String lines = deviceLogText();
    Image image;
    compose(image, reason, lines.c_str());
    write(image);
  }

  void takeAtBoot()
  {
    Image image;
    if (read(image) && valid(image) && found == nullptr)
      found = strdup(image.text);
    // Cleared either way: a report is about one restart, and a later crash must
    // not be explained by an earlier controlled restart.
    memset(&image, 0, sizeof(image));
    write(image);
  }

  const char *previous()
  {
    return found != nullptr ? found : "";
  }
} // namespace restartreport

#ifdef ESP8266
extern "C"
{
  // Set by the core's allocators (heap.cpp, abi.cpp) when a request for memory
  // comes back empty: the caller's address and the size it wanted.
  extern void *umm_last_fail_alloc_addr;
  extern int umm_last_fail_alloc_size;

  /**
   * The core's crash handler (core_esp8266_postmortem.cpp) calls this after it
   * prints its dump to the serial port nobody is watching, and right before it
   * restarts the chip. It is the one moment a crash can still explain itself:
   * a PZEM restarting every thirty seconds for no reason anyone could see
   * (4 Dec 2026) is what it is for.
   *
   * The heap may be what failed, so nothing here allocates: the image lives on
   * the stack, the text is written by hand, and the log is read in place.
   */
  void custom_crash_callback(struct rst_info *info, uint32_t stack, uint32_t stack_end)
  {
    restartreport::CrashFacts facts;
    memset(&facts, 0, sizeof(facts));
    if (info != nullptr)
    {
      facts.reason = info->reason;
      facts.exccause = info->exccause;
      facts.epc1 = info->epc1;
      facts.excvaddr = info->excvaddr;
    }
    facts.phase = currentPhase;
    facts.phaseAgeMs = millis() - phaseSince;
    facts.failedAllocCaller = reinterpret_cast<uint32_t>(umm_last_fail_alloc_addr);
    facts.failedAllocSize = umm_last_fail_alloc_size > 0 ? static_cast<uint32_t>(umm_last_fail_alloc_size) : 0;
    if (stack != 0 && stack_end > stack)
      facts.traceCount = restartreport::collectTrace(reinterpret_cast<const uint32_t *>(stack & ~3u),
                                                     reinterpret_cast<const uint32_t *>(stack_end),
                                                     facts.trace, restartreport::MAX_TRACE);

    restartreport::Image image;
    memset(&image, 0, sizeof(image));
    const size_t used = restartreport::describeCrash(image.text, restartreport::TEXT_SIZE, facts);
    if (used + 2 < restartreport::TEXT_SIZE)
    {
      image.text[used] = '\n';
      if (deviceLogTailInto(image.text + used + 1, restartreport::TEXT_SIZE - used - 1) == 0)
        image.text[used] = '\0';
    }
    restartreport::seal(image);
    write(image);
  }
}
#endif
