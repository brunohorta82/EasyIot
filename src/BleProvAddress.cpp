// Wi-Fi set-up over Bluetooth on the C6 builds that use the core's own BLE
// host (EasyHAN, Unit C6L): advertise under a static random address derived
// from the chip instead of the public MAC.
//
// Why: a phone that once bonded with this MAC (an older image, or another
// firmware flashed on the same board) starts link encryption right after
// connecting. The board has no key for it, NimBLE answers the LTK request
// negatively and iOS drops the link (HCI 0x13) before GATT discovery: the app
// finds the board but can never connect. Under its own identity there is no
// bond for the phone to reuse. Provisioning never bonds (bonding is off in the
// core's sdkconfig), so the new identity stays bond-free.
//
// The precompiled network_provisioning has no set_random_addr(), but
// protocomm_ble_start() still honours config->ble_addr: it sets it with
// ble_hs_id_set_rnd() and advertises as BLE_OWN_ADDR_RANDOM. This file fills
// that field in, through -Wl,--wrap=protocomm_ble_start (the call comes from
// libespressif__network_provisioning.a, the definition is in libprotocomm.a).
// Same address scheme as the Deye 8M build (src/protocomm_nimble_arduino.c).
#if defined(ONOFRE_PROV_CORE_RANDOM_ADDR) && defined(ESP32) && !defined(LEGACY_PROVISON)
#include <esp_mac.h>
#include <protocomm.h>
#include <protocomm_ble.h>

extern "C" esp_err_t __real_protocomm_ble_start(protocomm_t *pc, const protocomm_ble_config_t *config);

extern "C" esp_err_t __wrap_protocomm_ble_start(protocomm_t *pc, const protocomm_ble_config_t *config)
{
  if (config == nullptr || config->ble_addr != nullptr)
    return __real_protocomm_ble_start(pc, config);

  uint8_t mac[6];
  if (esp_read_mac(mac, ESP_MAC_BT) != ESP_OK)
    return __real_protocomm_ble_start(pc, config);

  // protocomm copies the address (and everything else it keeps) out of the
  // config, so a copy on the stack is enough.
  static uint8_t address[6];
  for (int i = 0; i < 6; i++)
    address[i] = mac[5 - i]; // NimBLE wants LSB first
  address[0] ^= 0x5A;        // keep it apart from the public address
  address[5] |= 0xC0;        // two MSBs set: static random

  protocomm_ble_config_t withAddress = *config;
  withAddress.ble_addr = address;
  return __real_protocomm_ble_start(pc, &withAddress);
}
#endif
