#pragma once
#ifdef UNIT_C6L
#include <vector>

class Sensor;

namespace unitc6l
{
/** Drives the board's display: Wi-Fi signal, litres and flow (UnitC6LScreen.h).
 *  Called from ConfigOnofre::loopSensors() with the feature lease held, so the
 *  sensors cannot change under it. Never waits: it brings the panel up over
 *  two calls and redraws every 2 s. */
void displayLoop(const std::vector<Sensor> &sensors);
} // namespace unitc6l
#endif
