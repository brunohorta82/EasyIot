#include "ChipIdentity.h"
#ifdef ESP32
#include <Arduino.h>
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_mac.h"

namespace
{
  // Its own namespace: Wi-Fi, Bluetooth provisioning and the Arduino libraries
  // keep theirs, and LittleFS (the configuration) is formatted on a reset to
  // defaults, so the id lives here.
  const char *kNamespace = "onofre_id";
  const char *kKey = "chipId";

  uint32_t readStored()
  {
    nvs_handle_t handle;
    if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK)
      return 0;
    uint32_t value = 0;
    if (nvs_get_u32(handle, kKey, &value) != ESP_OK)
      value = 0;
    nvs_close(handle);
    return value;
  }

  bool writeStored(uint32_t value)
  {
    nvs_handle_t handle;
    if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK)
      return false;
    bool ok = nvs_set_u32(handle, kKey, value) == ESP_OK && nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    return ok;
  }

  void eraseAndInit()
  {
    ESP_ERROR_CHECK(nvs_flash_erase());
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
      ESP_ERROR_CHECK(nvs_flash_erase());
      ESP_ERROR_CHECK(nvs_flash_init());
    }
  }
}

namespace chipidentity
{
  uint32_t resolve(bool hasConfig)
  {
    const uint32_t legacy = legacyId(ESP.getEfuseMac());
    if (!legacyIdIsAmbiguous(legacy))
      return legacy;
    uint8_t mac[6] = {};
    uint32_t macId = 0;
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK)
      macId = idFromMac(mac);
    const Choice choice = choose(legacy, readStored(), hasConfig, macId);
    if (choice.store)
      writeStored(choice.id); // if it fails the same choice is made next boot
    return choice.id;
  }

  void eraseNvsKeepingId()
  {
    const uint32_t stored = readStored();
    eraseAndInit();
    if (stored != 0)
      writeStored(stored);
  }
}
#endif
