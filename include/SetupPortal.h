#pragma once
/**
 * JSON API of the access-point setup portal, for the OnOfre apps.
 *
 * Served only to clients of the device's own access point (192.168.4.1) while
 * it is in setup/fallback mode, unauthenticated, exactly like the HTML portal
 * it sits beside -- which keeps working unchanged:
 *
 *   GET  /api/info         chip, firmware, model, name, template choices
 *   GET  /api/scan         202 {"scanning":true} until an async scan is done
 *   POST /api/wifi         {"ssid","password","name"?,"template"?} -> 202
 *   GET  /api/wifi/status  idle|connecting|connected|wrong_password|no_ap|failed
 *
 * A join is tried in AP+STA with the access point left up. Nothing is stored
 * unless the station really connected; then the configuration is persisted and
 * the board restarts a few seconds after the app has read "connected".
 *
 * Only builds that configure Wi-Fi through the access point (JustWifi) have it.
 */
#include "ProvMode.h"
#if defined(ONOFRE_WIFI_AP)
#define ONOFRE_SETUP_PORTAL_API 1

#include <stddef.h>
#include <stdint.h>

class AsyncWebServerRequest;

/** Allocate the portal state. Main loop only; called when the AP comes up. */
void setupPortalBegin();
/** Answers the four routes and returns true; false for any other URL. Called
 *  first by the captive handler, which owns every request on the AP. */
bool setupApiHandleRequest(AsyncWebServerRequest *request);
/** Collects the JSON body of POST /api/wifi (the captive handler's handleBody). */
void setupApiHandleBody(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index,
                        size_t total);
/** Scan harvesting and the join state machine. Main loop, before jw.loop(). */
void setupPortalLoop();
/** True while a setup join owns the station: joining, storing, or waiting to
 *  restart. The rest of the firmware must not treat that link as its own. */
bool setupPortalOwnsStation();
#endif
