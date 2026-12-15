#pragma once
/*
 * Onofre Motor: a DC gate/door motor on a BTS7960 H-bridge (build flag
 * ONOFRE_MOTOR, env ESP32_MOTOR_RELEASE; classic ESP32 only).
 * The state machine is include/MotorLogic.h; this is the hardware, the
 * persistence (/motor.json), MQTT + Home Assistant and the web API.
 * Originally written by Nuno Barradas as the "Portão DC (BTS7960)" controller.
 */
#if defined(ESP32) && defined(ONOFRE_MOTOR)

#include <Arduino.h>
#include <ArduinoJson.h>

void onofreMotorSetup();
void onofreMotorLoop();

bool onofreMotorHandleMqtt(const char *topic, const char *payload);
void onofreMotorSubscribe();
void onofreMotorDiscovery();

/** The template (Template::MOTOR): the motor with the board's default pins. */
int onofreMotorCreateDefault();
/** POST /motor/create: the motor with the pins given (any left out: default). 0 = ok. */
int onofreMotorCreate(JsonVariantConst json);
void onofreMotorRemove();
bool onofreMotorIsCreated();
bool onofreMotorUsesPin(unsigned int pin);

/** "motor" (settings and pins) and "motorSupport" in /config. */
void onofreMotorConfigJson(JsonVariant root);
/** GET /motor/state: live state plus settings. */
void onofreMotorStateJson(JsonVariant root);
/** POST /motor/set: {cmd: open|close|stop|pulse} or {pos: 0..100}, and/or
    settings. Called from the web task: only queues; the loop applies it.
    0 = queued, 1 = no motor, 2 = a value out of range, 3 = busy. */
int onofreMotorQueue(JsonVariantConst json);
/** POST /motor/pins (under the feature lease): validates and queues new pins
    and installer options. 0 = queued; 1 no motor; 2 pin not allowed; 5 pin in
    use or repeated. */
int onofreMotorQueueHardware(JsonVariantConst json);

#endif
