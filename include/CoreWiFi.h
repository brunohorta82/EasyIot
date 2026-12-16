#pragma once
#include "ProvMode.h"
#include <Arduino.h>
#ifdef ESP32
#include "WiFi.h"
#include <AsyncTCP.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#if defined(ONOFRE_WIFI_BLE)
#include "WiFiProv.h"
#endif
#elif defined(ESP8266)
#include "ESP8266WiFi.h"
#include <ESP8266mDNS.h>
#include <ESPAsyncTCP.h>
#include <ESP8266HTTPClient.h>
#endif

void setupWiFi();
void loopWiFi();
#ifdef ESP32
/** How the station's next WiFi.begin(ssid, ...) looks for the AP. true sweeps
 *  every channel and joins the strongest AP of the SSID (the reconnect after a
 *  restart); false stops at the first match, for a join that already names the
 *  channel and BSSID (the setup API). The core keeps it for every later begin. */
void setStationScanStrongest(bool strongest);
#endif
bool wifiConnected();
#if defined(ONOFRE_WIFI_AP)
void reloadWiFiConfig();
/** True from JustWifi's MESSAGE_CONNECTING until it connects or gives up. */
bool justWifiJoinInProgress();
#endif
#if defined(ONOFRE_WIFI_BLE)
void beginBleProvison();
#endif
void scanNewWifiNetworks();
void enableScan();
bool wifiConnected();
void refreshMDNS();
#ifdef ESP8266
/** Release the mDNS responder before an update: the device restarts after it
 *  either way, and its buffers and UDP socket are heap TLS can use. */
void stopMDNSForUpdate();
#endif
