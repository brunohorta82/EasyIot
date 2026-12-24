#pragma once
/*
 * Samsung NASA bus listener (build flag SAMSUNG_NASA_BUS: the OnOfre Bridge and
 * the OnOfre AC image for an M5Stack ATOM Lite + Tail485).
 *
 * Listens to a Samsung air conditioner's indoor/outdoor bus (F1/F2) through an
 * RS485 transceiver and records what the units say, so the protocol can be
 * confirmed on a given model. By default it only reads: the UART has no TX pin,
 * and the optional "idle" pin is a plain output held high so an auto-direction
 * transceiver stays in receive. With "control" on, that pin becomes the TX and
 * the indoor units can be driven (MQTT / Home Assistant climate, POST
 * /nasa/command {"unit":"20.00.00","mode":"heat","temperature":21,"fan":"auto"}).
 *
 * Off until configured (/nasa.json). Web API: GET /nasa/state, POST /nasa/config
 * {"enabled":true,"rx":4,"idle":5}. The protocol itself is include/SamsungNasa.h.
 */
#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)

#include <Arduino.h>
#include <ArduinoJson.h>

void samsungNasaSetup();
void samsungNasaLoop();

void samsungNasaStateJson(JsonVariant root);
/** 0 queued, 2 a pin that cannot be used, 5 the same pin twice or a pin in use. */
int samsungNasaQueueConfig(JsonVariantConst json);
bool samsungNasaUsesPin(unsigned int pin);

/** True when commands are on: the panel then shows the air conditioner screen. */
bool samsungNasaControlEnabled();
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
