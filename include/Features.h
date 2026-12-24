#pragma once
// Which optional modules this image carries: the one place that decides.
//
// Every source file that asks whether a module is in the build includes this
// header first and tests WITH_<MODULE>; nothing tests the build flags directly
// (tools/test_features.py holds the code to that).
//
// An env chooses its modules in one of two ways:
//
//   * Legacy (every env that does not define FEATURES_EXPLICIT): every module
//     is in unless the env opts it out with the NO_<MODULE> flag it has always
//     used. This keeps each of those images exactly as it was. The one
//     exception is the irrigation scheduler, which is opt-in in both modes
//     (see below).
//
//   * Explicit (-D FEATURES_EXPLICIT): nothing is in but the base and the
//     modules the env names with -D WITH_<MODULE>. The NO_<MODULE> flags mean
//     nothing there and are refused, so an env cannot mix the two.
//
// The base is always in: Wi-Fi, MQTT, the cloud, the local web panel, OTA,
// Home Assistant discovery, the restart report, configuration, backup and
// restore. A stored feature whose module is not in the image is kept in the
// configuration exactly as it was stored, shown greyed out in the panel, and
// runs again when the board gets an image that has the module (StoredFeatures.h).
//
// Modules:
//   WITH_ACTUATORS      relays, switches, lights, covers, gate, and the buttons
//                       that drive them. Garden valves ride along unless the
//                       env says -D NO_GARDEN_VALVES (WITH_GARDEN_VALVES).
//   WITH_KNX            the KNX/IP stack (esp-knx-ip)
//   WITH_HAN            the HAN (Modbus) energy meter reader. Opt-in everywhere,
//                       legacy envs included: only the HAN images name it
//                       (ESP8266-HAN, ESP32C3_HAN, ESP32C6_HAN, ESP32C6_EASYHAN). A stored
//                       meter on any other image is kept and shown greyed out.
//   WITH_IRRIGATION     the irrigation scheduler (needs WITH_ACTUATORS: it
//                       drives garden valves). Opt-in everywhere, legacy envs
//                       included: only the OnOfre Rega (ESP32C6_IRRIGATION and
//                       its debug env) names it, Bruno, 11 and 16 Dec 2026. The
//                       generic ESP32 and OnOfre C6 carried it in 9.279 and a
//                       garage gate opened on an empty «Rega» screen.
//                       Elsewhere the garden valves stay
//                       plain relays and a stored schedule is kept untouched
//                       (Irrigation.cpp).
//   WITH_OLED           the PZEM's SSD1306 status display
//   WITH_PZEM           PZEM-004T v1 and v3 energy meters
//   WITH_SENSORS_BASIC  DHT, DS18B20, HC-SR04 and the binary inputs (PIR,
//                       door, window, rain)
//   WITH_SENSORS_I2C    LTR303, and the SHT4x except on a HAN image (WITH_SHT4X)
//   WITH_PRESENCE_LD    LD2420 and LD2412 radars
//   WITH_LD2410         LD2410 radar (its own library)
//   WITH_TMF882X        TMF882x time-of-flight (its own library)
//   WITH_WATER_METER    LDC1612 water meter
//   WITH_TOFSENSE       Nooploop TOFSense rangefinder, and with it the DFRobot
//                       SEN0676 radar level meter (WITH_SEN0676, below): the
//                       same kind of sensor, so the same module ("tofsense" in
//                       /config) unless the env says -D NO_SEN0676.
//
// LED_STRIP, BOILER_SUPPORT and DEYE_BLE_SUPPORT are still opt-in flags of
// their own; they move here when their envs are converted.
//
// WITH_DEYE_SOLARMAN  the Deye inverter poller over Wi-Fi (a Solarman logger on
//                     the LAN; DeyeSolarman.cpp). ESP32 family only, and in BOTH
//                     modes on unless the env says -D NO_DEYE_SOLARMAN, so every
//                     image that carried it keeps it. It is not one of the
//                     modules /config lists: the panel already reads the
//                     "deyeSupport" key. A stored DEYE_SOLARMAN feature on an
//                     image without it is kept as it was and shown greyed out
//                     like any driver left out of a build
//                     (Sensor::isSupportedOnCurrentTarget). The Bluetooth reader
//                     shares the poller's types, so it needs the poller.
#if defined(ESP32) && !defined(NO_DEYE_SOLARMAN)
#define WITH_DEYE_SOLARMAN
#endif
// WITH_PANEL_HEAT  the panel's «Caldeira» and «Clima» screens (/js/flavor-heat.js,
//                  15 KB). On every build with the boiler and room thermostat,
//                  except one that says -D NO_PANEL_HEAT: the generic 4 MB image
//                  keeps the boiler logic (a board already running it keeps
//                  working after an update) but has no room for the screens; there
//                  the boiler and the thermostat show on the generic Início. The
//                  boiler images (ESP32_BOILER_RELEASE, ESP32_PICO_8M_HEAT_RELEASE)
//                  carry them.
#if defined(ESP32) && defined(BOILER_SUPPORT) && !defined(NO_PANEL_HEAT)
#define WITH_PANEL_HEAT
#endif

#if defined(DEYE_BLE_SUPPORT) && defined(NO_DEYE_SOLARMAN)
#error "DEYE_BLE_SUPPORT shares the Wi-Fi poller's types: it cannot be built with NO_DEYE_SOLARMAN"
#endif

#ifndef FEATURES_EXPLICIT

#ifndef NO_ACTUATORS
#define WITH_ACTUATORS
#endif
#ifndef NO_KNX
#define WITH_KNX
#endif
// No default for WITH_HAN: an env that carries the reader says -D WITH_HAN,
// and NO_HAN no longer means anything. Only the HAN images name it.
#ifdef NO_HAN
#error "NO_HAN is gone: the HAN reader is opt-in (-D WITH_HAN)"
#endif
// No default for WITH_IRRIGATION: an env that carries the scheduler says
// -D WITH_IRRIGATION, and NO_IRRIGATION no longer means anything.
#ifdef NO_IRRIGATION
#error "NO_IRRIGATION is gone: the irrigation scheduler is opt-in (-D WITH_IRRIGATION)"
#endif
#ifndef NO_OLED_DISPLAY
#define WITH_OLED
#endif
#ifndef NO_PZEM
#define WITH_PZEM
#endif
#ifndef NO_SENSORS_BASIC
#define WITH_SENSORS_BASIC
#endif
#ifndef NO_SENSORS_I2C
#define WITH_SENSORS_I2C
#endif
#ifndef NO_PRESENCE_LD
#define WITH_PRESENCE_LD
#endif
#ifndef NO_LD2410
#define WITH_LD2410
#endif
#ifndef NO_TMF882X
#define WITH_TMF882X
#endif
#ifndef NO_WATER_METER
#define WITH_WATER_METER
#endif
#ifndef NO_TOFSENSE
#define WITH_TOFSENSE
#endif

#else // FEATURES_EXPLICIT

#if defined(NO_ACTUATORS) || defined(NO_KNX) || defined(NO_HAN) || defined(NO_IRRIGATION) ||       \
    defined(NO_OLED_DISPLAY) || defined(NO_PZEM) || defined(NO_SENSORS_BASIC) ||                     \
    defined(NO_SENSORS_I2C) || defined(NO_PRESENCE_LD) || defined(NO_LD2410) || defined(NO_TMF882X) || \
    defined(NO_WATER_METER) || defined(NO_TOFSENSE)
#error "FEATURES_EXPLICIT: name the modules with -D WITH_<MODULE>; NO_<MODULE> flags are not read here"
#endif

#endif // FEATURES_EXPLICIT

// The SEN0676 radar level meter rides with the TOFSense: the same kind of
// sensor (a distance over UART), so the same images carry it.
#if defined(WITH_TOFSENSE) && !defined(NO_SEN0676)
#define WITH_SEN0676
#endif

// Tank percentage on the level meters (TOFSense, SEN0676): two distances the
// user types (empty, full) and a "level" published beside "distance". ESP32
// only, as the drivers themselves; the ESP8266 image does not change.
#if defined(ESP32) && defined(WITH_TOFSENSE)
#define WITH_TANK_LEVEL
#endif

// The guided calibration of the water meter (include/WaterCalibration.h).
// ESP32 only: every water meter board is one, and on the ESP8266 its state
// would cost static RAM that build has none of to spare.
#if defined(ESP32) && defined(WITH_WATER_METER)
#define WITH_WATER_CALIBRATION
#endif

// The SHT4x rides with the I2C sensors, except on a HAN image: no HAN board
// has one anymore (Bruno, 16 Dec 2026). The lux sensor stays with the module.
#if defined(WITH_SENSORS_I2C) && !defined(WITH_HAN)
#define WITH_SHT4X
#endif

// One HAN reading for every image that carries the reader: the line (8N1 or 8N2)
// and the meter type (single or three-phase) come from the meter's own answers,
// and a three-phase meter reports each phase. Nothing to set per env (Bruno, 15
// Dec 2026: the reading must be the same in all of them).
#if defined(WITH_HAN) && !defined(HAN_METER_AUTODETECT)
#define HAN_METER_AUTODETECT
#endif

// A first-boot template needs the module it sets up.
#if defined(SEN0676_MODE) && !defined(WITH_SEN0676)
#error "SEN0676_MODE needs the SEN0676 driver (WITH_SEN0676)"
#endif
#if defined(HAN_MODE) && !defined(WITH_HAN)
#error "HAN_MODE needs the HAN reader (WITH_HAN)"
#endif
#if defined(IRRIGATION_MODE) && !defined(WITH_IRRIGATION)
#error "IRRIGATION_MODE needs the irrigation scheduler (WITH_IRRIGATION)"
#endif
// Garden valves ride with the relays, except where the env says
// -D NO_GARDEN_VALVES (Onofre Motor, OnOfre Climate, OnOfre LED). Read in both
// modes, the same way as NO_DEYE_SOLARMAN: it is not one of the NO_<MODULE>
// flags FEATURES_EXPLICIT refuses. A stored valve is kept and shown greyed out.
#if defined(WITH_ACTUATORS) && !defined(NO_GARDEN_VALVES)
#define WITH_GARDEN_VALVES
#endif
#if defined(WITH_IRRIGATION) && !defined(WITH_GARDEN_VALVES)
#error "WITH_IRRIGATION drives garden valves: it needs WITH_ACTUATORS and not NO_GARDEN_VALVES"
#endif
#if defined(LED_STRIP) && defined(FEATURES_EXPLICIT)
#error "LED_STRIP is not converted to FEATURES_EXPLICIT yet"
#endif
