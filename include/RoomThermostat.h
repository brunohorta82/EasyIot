#pragma once

#include <Arduino.h>
#if defined(ESP32) && defined(BOILER_SUPPORT)
#include <ArduinoJson.h>

void thermostatSetup();
void thermostatLoop();

void thermostatStateJson(JsonVariant &root);
bool thermostatQueueCommand(JsonVariantConst json);
void thermostatRequestSend();
#endif
