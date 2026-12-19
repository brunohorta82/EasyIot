#pragma once
/*
 * Samsung NASA bus listener (build flag SAMSUNG_NASA_BUS: the OnOfre Bridge and
 * the OnOfre AC image for an M5Stack ATOM Lite + Tail485).
 *
 * Listens to a Samsung air conditioner's indoor/outdoor bus (F1/F2) through an
 * RS485 transceiver and records what the units say, so the protocol can be
 * confirmed on a given model before anything is built on it. It only reads: the
 * UART has no TX pin, and the optional "idle" pin is a plain output held high so
 * an auto-direction transceiver stays in receive.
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

#endif
