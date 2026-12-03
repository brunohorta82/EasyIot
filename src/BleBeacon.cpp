// MEASUREMENT PROBE (exp/c6-nimble-measure): a non-connectable BLE beacon on
// the IDF's own NimBLE host, to size "just advertise" on the C6. It advertises
// "OnOfre-<chipId>-<version>" plus manufacturer data, peripheral role only.
#if defined(ONOFRE_BLE_BEACON) && defined(ESP32)
#include <Arduino.h>
#include "ConfigOnofre.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"

extern ConfigOnofre config;

namespace
{
char advName[29] = {};
uint8_t ownAddrType = 0;

void startAdvertising()
{
  // Manufacturer data: 0xFFFF (no company id assigned) + firmware version.
  static uint8_t mfg[2 + 8] = {0xFF, 0xFF};
  const size_t verLen = strnlen(VERSION, sizeof(mfg) - 2);
  memcpy(mfg + 2, VERSION, verLen);

  ble_hs_adv_fields fields = {};
  fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
  fields.name = reinterpret_cast<const uint8_t *>(advName);
  fields.name_len = strlen(advName);
  fields.name_is_complete = 1;
  fields.mfg_data = mfg;
  fields.mfg_data_len = 2 + verLen;
  if (ble_gap_adv_set_fields(&fields) != 0)
    return;

  ble_gap_adv_params params = {};
  params.conn_mode = BLE_GAP_CONN_MODE_NON;
  params.disc_mode = BLE_GAP_DISC_MODE_GEN;
  ble_gap_adv_start(ownAddrType, nullptr, BLE_HS_FOREVER, &params, nullptr, nullptr);
}

void onSync()
{
  if (ble_hs_id_infer_auto(0, &ownAddrType) == 0)
    startAdvertising();
}

void hostTask(void *)
{
  nimble_port_run();
  nimble_port_freertos_deinit();
}
} // namespace

void beginBleBeacon()
{
  snprintf(advName, sizeof(advName), "OnOfre-%s-%s", config.chipId, VERSION);
  if (nimble_port_init() != ESP_OK)
    return;
  ble_hs_cfg.sync_cb = onSync;
  ble_svc_gap_device_name_set(advName);
  nimble_port_freertos_init(hostTask);
}
#endif
