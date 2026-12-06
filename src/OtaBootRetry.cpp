#ifdef ESP8266
#include "OtaBootRetry.h"
#include "ConfigOnofre.h"
#include "DeviceLog.h"
#include "RestartReport.h"
#include <Arduino.h>

extern ConfigOnofre config;

namespace
{
  // RTC user memory: blocks 0-31 are eboot's OTA command (the cloud's restart
  // counter also sits at 0), the restart report starts at block 32. The mark
  // goes in the first free block after the report.
  constexpr uint32_t kReportBlock = 32;
  constexpr uint32_t kRtcBlock =
      kReportBlock + (sizeof(restartreport::Image) + 3) / 4;
  static_assert(kRtcBlock * 4 + 2 * sizeof(uint32_t) <= 512,
                "the update retry mark must fit in RTC user memory after the restart report");
  constexpr uint32_t kMagic = 0x07A0B007;
  // Long enough for a slow router after a restart; short enough that a device
  // whose network is gone is not held without its panel for long.
  constexpr uint32_t kWifiDeadlineMs = 90000;

  bool holding = false;
  bool used = false;
  bool requested = false;

  void writeMark(uint32_t value)
  {
    uint32_t cells[2] = {value != 0 ? kMagic : 0u, value};
    ESP.rtcUserMemoryWrite(kRtcBlock, cells, sizeof(cells));
  }
} // namespace

namespace otabootretry
{
  void request()
  {
    writeMark(1);
  }

  void takeAtBoot()
  {
    uint32_t cells[2] = {0, 0};
    const bool marked = ESP.rtcUserMemoryRead(kRtcBlock, cells, sizeof(cells)) &&
                        cells[0] == kMagic && cells[1] == 1;
    // Cleared either way: one retry per failed attempt, never a loop.
    writeMark(0);
    if (!marked)
      return;
    holding = true;
    used = true;
    char line[48];
    strncpy_P(line, PSTR("atualizacao: nova tentativa no arranque"), sizeof(line) - 1);
    line[sizeof(line) - 1] = '\0';
    deviceLog("%s", line);
  }

  bool pending()
  {
    return holding;
  }

  void onWifiConnected()
  {
    if (!holding || requested)
      return;
    requested = true;
    config.requestAutoUpdate();
  }

  void loop()
  {
    if (holding && !requested && millis() > kWifiDeadlineMs)
    {
      // Nothing was skipped yet: the Wi-Fi callback starts the panel, the
      // cloud and the rest as on any boot once it does connect.
      char line[48];
      strncpy_P(line, PSTR("atualizacao: sem wifi a tempo, arranque normal"), sizeof(line) - 1);
      line[sizeof(line) - 1] = '\0';
      deviceLog("%s", line);
      finish();
    }
  }

  void finish()
  {
    holding = false;
  }

  bool usedThisBoot()
  {
    return used;
  }
} // namespace otabootretry
#endif
