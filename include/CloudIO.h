#ifndef CLOUDIO_H
#define CLOUDIO_H
#include "Arduino.h"
void connectToCloudIO();
#ifdef ESP32
/** Run the config sync on its own task instead of blocking loop(). False when
 *  the task could not be created, so the caller falls back to calling inline. */
bool dispatchCloudIOSync();
#endif
void startCloudIOWatchdog();
bool cloudIOConnected();
/** Force the asynchronous cloud transport idle before an update: on the
    ESP8266 before BearSSL asks for its largest allocations, on the ESP32
    family so nothing publishes while the image downloads. Every update ends in
    a restart, which reconnects it. */
void disconnectCloudIOForUpdate();
void notifyStateToCloudIO(const char *topic, const char *state);
void subscribeOnMqttCloudIO(const char *topic);
/** Publishes the whole irrigation picture — schedule, running cycle, and the
    countdown of every open valve — as one retained message. Cheap enough to call
    on every valve change; there is nothing to publish while the cloud is down. */
void notifyIrrigationToCloudIO();
/** The same picture to both brokers: the cloud for the apps, the local one for
    Home Assistant. One call, so a caller cannot update half the world. */
void notifyIrrigation();
// Service callback-owned flags from the main execution context. Neither the
// Ticker nor AsyncMqttClient callbacks perform logging, configuration access,
// or connection lifecycle work directly.
void serviceCloudIOWatchdog();
void serviceCloudIOMqtt();
// Drain MQTT commands from the main execution context. AsyncMqttClient invokes
// its callback outside the feature loop on ESP32, so callbacks only enqueue and
// this function performs the actual configuration/feature access.
void drainCloudIOCommands();
#endif
