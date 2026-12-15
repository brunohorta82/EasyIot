#pragma once
#include <ArduinoJson.h>
// Fills GET /api/pins (src/PinsApi.cpp). Call holding the feature lease.
void pinsJson(JsonVariant root);
