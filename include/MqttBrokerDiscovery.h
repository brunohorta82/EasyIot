#pragma once
#include <ArduinoJson.h>

/**
 * "Procurar" next to the local MQTT server field in the panel: finds the MQTT
 * brokers on the device's network without the user typing an address.
 *
 * In order, stopping at nothing:
 *  1. mDNS _mqtt._tcp: brokers that advertise themselves.
 *  2. mDNS _home-assistant._tcp: port 1883 on every Home Assistant found,
 *     where most home brokers live (Mosquitto beside HA).
 *  3. Only when asked for it (sweep), and only on the ESP32 family: port 1883
 *     on every address of the device's own /24, a few connections at a time.
 * Every candidate is then asked for an MQTT CONNECT; only hosts that answer
 * with a CONNACK are listed, with whether they take clients without a
 * password. Nothing is saved: the panel fills the server field and the user
 * saves as usual.
 *
 * The ESP32 family runs it in its own task; the ESP8266 runs one bounded step
 * per loop() pass (an mDNS query is up to a second, a probe under one).
 */
void mqttDiscoveryRequest(bool sweep);
void mqttDiscoveryLoop();
void mqttDiscoveryStateJson(JsonVariant root);
