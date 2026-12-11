#include "OtaWatchdog.h"
#ifdef ESP32
#include <esp_err.h>
#include <esp_idf_version.h>
#include <esp_task_wdt.h>
#include <sdkconfig.h>

namespace otawatchdog
{
bool arm(uint32_t timeoutSeconds)
{
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
  esp_task_wdt_config_t config = {};
  config.timeout_ms = timeoutSeconds * 1000U;
  // Keep watching whatever idle tasks the framework watches.
#ifdef CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0
  config.idle_core_mask |= 1U << 0;
#endif
#ifdef CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1
  config.idle_core_mask |= 1U << 1;
#endif
  config.trigger_panic = true;
  esp_err_t result = esp_task_wdt_reconfigure(&config);
  if (result == ESP_ERR_INVALID_STATE)
    result = esp_task_wdt_init(&config);
#else
  // IDF 4.4 reconfigures a watchdog that is already running.
  esp_err_t result = esp_task_wdt_init(timeoutSeconds, true);
#endif
  if (result != ESP_OK)
    return false;
  result = esp_task_wdt_add(nullptr);
  // Already subscribed (a second arm()): IDF 4.4 says INVALID_ARG, 5.x OK.
  if (result == ESP_ERR_INVALID_ARG)
    result = ESP_OK;
  esp_task_wdt_reset();
  return result == ESP_OK;
}

void feed()
{
  esp_task_wdt_reset();
}
} // namespace otawatchdog
#endif
