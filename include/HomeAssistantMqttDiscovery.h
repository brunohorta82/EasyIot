#pragma once
#include "Features.h"
#include <Arduino.h>
#include "Sensors.h"
#include "Actuatores.h"
bool homeAssistantOnline(String topic, String payload);
void initHomeAssistantDiscovery();
void removeFromHomeAssistant(String family, String uniqueId);
/** Publishes one sensor's entities. The HAN reader calls it again once the meter
    has said it is three-phase, to add the per-phase entities. */
void addToHomeAssistant(Sensor &s);
#ifdef WITH_DEYE_SOLARMAN
/** Clears every entity of a Deye inverter feature (about seventy, each under its
    own unique id, which removeFromHomeAssistant(family, id) does not reach). */
void removeDeyeFromHomeAssistant(const Sensor &s);
#endif

/** Publishes the irrigation entities: a closing time per zone, whether a cycle is
    running, a button per program, a stop button, and how many zones may water at
    once. Re-published when the schedule changes, because the buttons are the
    programs. Does nothing on a device with no valves. */
void createHaIrrigation();

/** The state behind those entities, on the local broker. */
void publishIrrigationHomeAssistantState();