#pragma once

#if defined(ESP32) && defined(BOILER_SUPPORT)

#include <Arduino.h>
#include <ArduinoJson.h>

void boilerSetup();
void boilerLoop();

bool boilerHandleMqtt(const char *topic, const char *payload);
void boilerSubscribe();
void boilerDiscovery();

int boilerCreateDefault();
int boilerCreate(JsonVariantConst json);
int boilerUpdateHardware(JsonVariantConst json);
void boilerRemove();
bool boilerIsCreated();
bool boilerUsesPin(unsigned int pin);

void boilerConfigJson(JsonVariant root);
void boilerStateJson(JsonVariant &root);
bool boilerQueueCommand(JsonVariantConst json);
void boilerRequestScan();
// Mode and schedule (HeatingScheduleJson.h), for the HTTP routes.
bool boilerHeatOwner();          // false while the thermostat owns them (403 on edits)
bool boilerScheduleAvailable();  // false without a thermostat: no schedule
uint16_t boilerScheduleRev();
void boilerScheduleJson(JsonVariant root);
#endif
