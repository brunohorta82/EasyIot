#pragma once
#include <Arduino.h>

bool publishOnMqtt(const char *topic, const char *payload, bool retain);
void subscribeOnMqtt(const char *topic);
void setupMQTT(bool forceDisconnect);
/** Close the local broker socket before an update (every target). */
void disconnectMqttForUpdate();
void loopMqtt();
void unsubscribeOnMqtt(const char *topic);
bool mqttConnected();
