#pragma once

#include <Arduino.h>
#if defined(ESP32) && defined(BOILER_SUPPORT)
#include <ArduinoJson.h>

void thermostatSetup();
void thermostatLoop();

void thermostatStateJson(JsonVariant &root);
bool thermostatQueueCommand(JsonVariantConst json);
void thermostatRequestSend();
// Mode and schedule (HeatingScheduleJson.h), for the HTTP routes.
bool thermostatHeatOwner(); // false while the boiler owns them (403 on edits)
uint16_t thermostatScheduleRev();
void thermostatScheduleJson(JsonVariant root);
#endif
