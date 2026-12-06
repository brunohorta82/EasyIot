#pragma once
#include <Arduino.h>
#ifdef ESP32
#include "WiFi.h"
#include <AsyncTCP.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#if defined(ESP32) && !defined(LEGACY_PROVISON)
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
bool wifiConnected();
#if defined(ESP8266) || defined(LEGACY_PROVISON)
void reloadWiFiConfig();
/** True from JustWifi's MESSAGE_CONNECTING until it connects or gives up. */
bool justWifiJoinInProgress();
#else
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
