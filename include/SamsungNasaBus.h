#pragma once
/*
 * Samsung NASA bus (build flag SAMSUNG_NASA_BUS: the OnOfre Bridge and the
 * OnOfre AC image for an M5Stack ATOM Lite + Tail485).
 *
 * Reads a Samsung air conditioner's indoor/outdoor bus (F1/F2) through an
 * RS485 transceiver and records what the units say. By default it only
 * listens: the UART has no TX pin, and the optional "idle" pin is a plain
 * output held high so an auto-direction transceiver stays in receive. With
 * "control" on, that pin becomes the TX and each indoor unit already heard
 * can be driven: power, mode (auto, cool, dry, fan_only, heat), set
 * temperature (16-30 C) and fan (auto, low, medium, high, turbo), from the
 * panel, MQTT / Home Assistant climate, CloudIO, or POST /nasa/command
 * {"unit":"20.00.00","mode":"heat","temperature":21,"fan":"auto"}.
 *
 * Off until configured (/nasa.json); "control" is off until set, and needs
 * "idle". UART1 is shared with the HAN, PZEM, radar and UART level-meter
 * drivers: the bus does not start while one of them holds it. Web API:
 * GET /nasa/state, POST /nasa/config {"enabled":true,"rx":4,"idle":5},
 * POST /nasa/command. The protocol itself is include/SamsungNasa.h; the
 * request frames are include/SamsungNasaControl.h.
 */
#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)

#include <Arduino.h>
#include <ArduinoJson.h>

/** First thing at boot: on the OnOfre AC images, keeps the transceiver from holding the bus. */
void samsungNasaPowerOn();
/** Once the files can be read: the stored configuration, and its idle pin held high. */
void samsungNasaLoadConfig();
void samsungNasaSetup();
void samsungNasaLoop();

void samsungNasaStateJson(JsonVariant root);
/** 0 queued, 2 a pin that cannot be used, 5 the same pin twice or a pin in use. */
int samsungNasaQueueConfig(JsonVariantConst json);
bool samsungNasaUsesPin(unsigned int pin);

/** True when commands are on, and the line is one that can be commanded. */
bool samsungNasaControlEnabled();
/** True when the panel shows the air conditioner screen: with commands, or to read an OnOfre AC board. */
bool samsungNasaHasScreen();
/** 0 queued, 2 bad unit, 3 refused (control off, unknown unit, bad value or queue full). */
int samsungNasaCommand(JsonVariantConst json);
/** True when the topic was one of the units' command topics. */
bool samsungNasaHandleMqtt(const char *topic, const char *payload);
/** Call on every new MQTT session. */
void samsungNasaMqttReset();

/** The same three for CloudIO: each indoor unit is a CLIMATE / SAMSUNG_AC feature
 *  on <user>/<chip>/climate/<id>/{status,set}, listed only while commands are on. */
void samsungNasaFeatureJson(JsonArray features);
bool samsungNasaHandleCloud(const char *topic, const char *payload);
void samsungNasaCloudReset();

#endif
