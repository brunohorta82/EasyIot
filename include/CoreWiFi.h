#pragma once
#include <Arduino.h>
#ifdef ESP32
#include "WiFi.h"
#include <AsyncTCP.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#if defined(ESP32) && !defined(LEGACY_PROVISON)
#include "WiFiProv.h"
#if ESP_ARDUINO_VERSION_MAJOR >= 3
// Arduino 3.x (IDF 5.x) moved provisioning to the network_provisioning
// component and renamed WIFI_PROV_* to NETWORK_PROV_*. Map the names the
// Arduino 2.x code uses so one source builds on both cores.
#define WIFI_PROV_SCHEME_BLE NETWORK_PROV_SCHEME_BLE
#define WIFI_PROV_SCHEME_HANDLER_FREE_BTDM NETWORK_PROV_SCHEME_HANDLER_FREE_BTDM
#define WIFI_PROV_SECURITY_1 NETWORK_PROV_SECURITY_1
#define WIFI_PROV_STA_AUTH_ERROR NETWORK_PROV_WIFI_STA_AUTH_ERROR
#endif
#endif
#elif defined(ESP8266)
#include "ESP8266WiFi.h"
#include <ESP8266mDNS.h>
#include <ESPAsyncTCP.h>
#include <ESP8266HTTPClient.h>
#endif

void setupWiFi();
void loopWiFi();
bool wifiConnected();
#if defined(ESP8266) || defined(LEGACY_PROVISON)
void reloadWiFiConfig();
#else
void beginBleProvison();
#endif
void scanNewWifiNetworks();
void enableScan();
bool wifiConnected();
void refreshMDNS();
