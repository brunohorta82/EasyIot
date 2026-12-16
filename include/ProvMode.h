#pragma once
// Which Wi-Fi setup this image starts.
//
// LEGACY_PROVISON is the access point (JustWifi and the captive portal). An
// ESP32 image that does not define it sets Wi-Fi up over Bluetooth (WiFiProv)
// and compiles the access point out. Those two stay mutually exclusive for
// every image except one.
//
// ONOFRE_PROV_BOTH is the OnOfre Bridge only (ESP32C6_DEYE_8M). It keeps
// LEGACY_PROVISON, so the access point still starts, and it also compiles and
// starts Bluetooth provisioning. No other image defines it, so their setup is
// unchanged.

#if defined(ESP8266) || defined(LEGACY_PROVISON) || defined(ONOFRE_PROV_BOTH)
#define ONOFRE_WIFI_AP 1
#endif
#if defined(ESP32) && (!defined(LEGACY_PROVISON) || defined(ONOFRE_PROV_BOTH))
#define ONOFRE_WIFI_BLE 1
#endif
