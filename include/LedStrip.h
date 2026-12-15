#pragma once
#include "Features.h"
// Addressable LED strip (WS2812/WS2813/WS2815...) with effects, driven over
// MQTT and discovered by Home Assistant. Only built with -D LED_STRIP; without
// the flag everything here is empty and the firmware is unchanged.
#include <Arduino.h>
#include <ArduinoJson.h>

/** Driver code the panel sends from "New feature" to create a strip. */
constexpr int kLedStripDriverCode = 200;

class AsyncWebServerRequest;

/** Does this firmware carry the strip? ESP32, ESP32-C3 and ESP32-C6 only; the ESP8266 has no memory for it.
 *  The strip and KNX build independently: without WITH_KNX the strip keeps its stored
 *  KNX address (shown and saved as before) but never touches the KNX stack. */
#ifdef LED_STRIP
constexpr bool ledStripSupported() { return true; }
#else
constexpr bool ledStripSupported() { return false; }
#endif

/** The LED_STRIP_BOARD template: a board whose strip pin comes from the build
 *  (-D LED_STRIP_PIN, the SP803E) can start with its strip already created.
 *  LED_STRIP_MODE makes that the first-boot configuration. */
#if defined(LED_STRIP) && defined(LED_STRIP_PIN)
#define LED_STRIP_TEMPLATE
#endif
#if defined(LED_STRIP_MODE) && !defined(LED_STRIP_TEMPLATE)
#error "LED_STRIP_MODE needs LED_STRIP and the board's LED_STRIP_PIN"
#endif

#ifdef LED_STRIP
void ledStripSetup();
void ledStripLoop();
/** Call from the MQTT callback. True when the topic belonged to the strip. */
bool ledStripHandleMqtt(const char *topic, const char *payload);
/** Subscribe the command topics. Call after connecting to the broker. */
void ledStripSubscribe();
/** Publica a descoberta do Home Assistant e o estado atual. */
void ledStripDiscovery();
/** Control page (HTML in PROGMEM) served at /led. */
const char *ledStripPageHtml();
size_t ledStripPageSize();
/** Current state, for GET /led/state. */
void ledStripStateJson(JsonVariant &root);
/** The built-in palettes' stops, flat [pos, r, g, b, ...] per palette, for the panel's
 *  previews (GET /ledstate?pal=1, asked once). */
void ledStripPaletteJson(JsonVariant &root);
/** Leave a command for the main loop to apply. False when busy or too large. */
bool ledStripQueueCommand(JsonVariantConst json);
/** Create the strip feature. 0 = ok; 1 name, 2 bad pin, 5 pin taken, 7 already exists. */
int ledStripCreate(const char *name, int pin, int count);
/** The LED_STRIP_BOARD template's strip: WS2812B, LED_STRIP_COUNT LEDs, GRB, on the
 *  board's pin, waiting for the panel's first-run wizard (ledSetupDone false).
 *  A strip already stored in /led.json is kept as it is. 0 = ok, else as above. */
int ledStripCreateDefault();
/** Remove the feature; the main loop releases the strip itself. */
void ledStripRemove();
/** The strip pin the build names with -D LED_STRIP_PIN (SP803E: GPIO16), or -1.
 *  Accepted for the strip only; the panel offers it only for the strip. */
int ledStripBoardPin();
/** True once a strip exists (created in the panel or by LED_STRIP_MODE). */
bool ledStripCreated();
/** Is this pin the strip's? Keeps any other feature from claiming it. */
bool ledStripUsesPin(unsigned int pin);
#ifdef WITH_KNX
/** KNX write from the bus. True when the address is the strip's; the main loop applies it. */
bool ledStripKnxWrite(uint8_t area, uint8_t line, uint8_t member, int value);
/** KNX read request. True, and fills state with 0/100, when the address is exactly the strip's. */
bool ledStripKnxRead(uint8_t area, uint8_t line, uint8_t member, int &state);
#endif
/** Add "ledStrip" to the /config JSON so the panel lists the feature. */
void ledStripConfigJson(JsonVariant root);
/** Build the strip's cloud topics from the credentials the cloud returned. */
void ledStripCloudTopics(const char *username, const char *chipId);
/** The strip's cloud command topic; empty while there is no strip or no credentials. */
const char *ledStripCloudWriteTopic();
/** Describe the strip to the cloud as a LIGHT feature with the LED_STRIP driver,
 *  so it is adopted as a colour light instead of being invisible. */
void ledStripFeatureJson(JsonArray features);
#else
inline bool ledStripUsesPin(unsigned int) { return false; }
inline int ledStripBoardPin() { return -1; }
inline void ledStripConfigJson(JsonVariant) {}
inline void ledStripCloudTopics(const char *, const char *) {}
inline const char *ledStripCloudWriteTopic() { return ""; }
inline void ledStripFeatureJson(JsonArray) {}
inline bool ledStripCreated() { return false; }
inline void ledStripSetup() {}
inline void ledStripLoop() {}
inline bool ledStripHandleMqtt(const char *, const char *) { return false; }
inline void ledStripSubscribe() {}
inline void ledStripDiscovery() {}
#endif
