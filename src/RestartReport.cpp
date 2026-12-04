#include "RestartReport.h"
#include "DeviceLog.h"
#include <Arduino.h>
#include <string.h>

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
