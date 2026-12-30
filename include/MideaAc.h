#pragma once
/*
 * Midea air conditioner over the UART of its Wi-Fi module's plug (build flag
 * MIDEA_AC: the OnOfre AC image for the M5Stack AtomS3 Lite).
 *
 * One indoor unit per board. The board takes the module's place: it asks the unit
 * for its status every few seconds and, with "control" on, sends commands: power,
 * mode (auto, cool, dry, heat, fan_only), set temperature (17-30 C) and fan (auto,
 * silent, low, medium, high, turbo), from the panel, MQTT / Home Assistant climate,
 * or POST /midea/command {"mode":"heat","temperature":21,"fan":"auto"}.
 *
 * The plug is 5 V: a level shifter goes between it and the ESP32 (docs/MIDEA_UART.md).
 * Off until configured (/midea.json): POST /midea/config {"enabled":true,"rx":1,"tx":2};
 * if nothing answers, swap rx and tx. "control" is off until set. UART1 is shared
 * with the Samsung bus and the other serial drivers: the first one to take it keeps
 * it. The protocol itself is include/MideaUart.h.
 */
#if defined(ESP32) && defined(MIDEA_AC)

#include <Arduino.h>
#include <ArduinoJson.h>

void mideaAcLoadConfig(); // before the web server answers
void mideaAcSetup();
void mideaAcLoop();

/** The same shape as /nasa/state for what the panel's screen reads. */
void mideaAcStateJson(JsonVariant root);
/** 0 queued, 2 a value or a pin that cannot be used, 5 the same pin twice or a pin in use. */
int mideaAcQueueConfig(JsonVariantConst json);
bool mideaAcUsesPin(unsigned int pin);
/** True when it is on: the panel then shows the air conditioner screen. */
bool mideaAcEnabled();
/** 0 queued, 2 nothing in it that can be done, 3 refused (commands off, or the unit is silent). */
int mideaAcCommand(JsonVariantConst json);
/** True when the topic was one of the unit's command topics. */
bool mideaAcHandleMqtt(const char *topic, const char *payload);
/** Call on every new MQTT session. */
void mideaAcMqttReset();
/** The unit in the list of features sent to CloudIO, its state and its commands. */
void mideaAcFeatureJson(JsonArray features);
bool mideaAcHandleCloud(const char *topic, const char *payload);
/** Call on every new CloudIO MQTT session. */
void mideaAcCloudReset();

#endif
