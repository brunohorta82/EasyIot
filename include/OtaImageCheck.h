#pragma once
// Refuses, before it is activated, an update image an ESP8266 cannot boot
// (include/OtaImage.h says why the core's own check lets them through).
//
// It hooks into the core Updater as a signature verifier that expects no
// signature: when Update.end() runs, the Updater reads the written image back
// from flash through it, and the verifier looks at the two headers on the way.
// A refused image is never handed to eboot, so the running firmware stays.
// Covers every path that ends in Update.end(): the cloud update over HTTP(S),
// "Procurar atualização" in the panel and the manual .bin upload.
#ifdef ESP8266
#include <stddef.h>
#include <stdint.h>

/** Install the check on the global Update object. Idempotent. */
void otaImageCheckInstall();
/** True when the last Update.end() was refused by this check. */
bool otaImageCheckRefused();
/** Copies the reason for the last refusal, in Portuguese for the panel, into
 *  `out` ("" when none). The texts stay in flash: the ESP8266's static RAM is
 *  within a few hundred bytes of its budget. */
void otaImageCheckReason(char *out, size_t size);
#endif
