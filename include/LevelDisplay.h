#pragma once

// A board whose whole job is to show a tank level measured somewhere else: the
// Waveshare ESP32-C6-LCD-1.47 (ST7789, 172x320). See LevelDisplay.cpp.
#if defined(ESP32) && defined(LEVEL_DISPLAY)
void levelDisplaySetup();
void levelDisplayLoop();
#endif
