# EasyIot - To Do

- Created by: Alexandru Hauzman
- Updated: 30.08.2026
- Current upstream version: 9.201

## Important Notes

- Track active work in Backlog.
- Move completed items to Done.

# Backlog

## Firmware & Versioning (P1)

1. [x] Propagate atomic-save failures from runtime actuator-state changes to Web/MQTT/Cloud/GPIO/KNX callers instead of letting the legacy `save()` wrapper discard the result. Web commands distinguish “applied but not saved” with HTTP 507; non-Web callers record the source and feature in the device log. Files: `include/ConfigOnofre.h`, `src/ConfigOnofre.cpp`, `src/WebServer.cpp`, `src/Mqtt.cpp`, `src/CloudIO.cpp`, `src/Actuatores.cpp`, `webpanel/js/index.js`, `tools/test_runtime_persistence.py`

## Security & OTA (P1)

1. [ ] (Blocked) Remove temporary CloudIO HTTP fallback after full TLS compatibility is confirmed on devices, including weak-signal scenarios. Blocked: the whole fleet must be on >= 9.161 first, otherwise devices that fail the TLS handshake have no way to sync. File: `src/CloudIO.cpp`
2. [x] Convert state-changing endpoints from GET to POST (`/reboot`, `/load-defaults`, `/templates/change`); temporary GET compatibility kept for older clients. File: `src/WebServer.cpp`
3. [ ] (Blocked - no boards available) Validate OTA update flow over HTTPS on remaining device variants (ESP32C3 / HAN). File: `src/WebServer.cpp`
4. [ ] Replace default credentials (`admin` / `xpto` / default AP secret) with a first-boot forced change flow. File: `include/Constants.h`
5. [x] Change captive portal save flow from GET query params to POST body (avoid leaking passwords in URL/history). Files: `include/CaptivePortal.h`, `src/WebServer.cpp`
6. [ ] Write and review `docs/FIRMWARE_SIGNING.md` before implementation. Define the threat model, signed package format, exact-variant binding, security-version/anti-rollback behavior, key custody/backup/rotation, current-fleet migration, physical serial recovery, and negative/hardware test matrix. A plain hash is not sufficient because it detects corruption but does not prove that firmware is official.
7. [ ] Add a modular firmware-authenticity subsystem instead of scattering signature checks through `WebServer.cpp`: target-side package/verifier code under dedicated `include/security/` and `src/security/` modules, and host release tooling plus its README/tests under `tools/firmware_signing/`. Keep ESP8266 and ESP32 verification implementations separate behind a common result/interface because their update and security stacks differ.
8. [ ] Prototype signed ESP8266 WebUI and automatic OTA updates with a disposable development key. Reject unsigned, modified, truncated, wrong-variant and rollback candidates; measure static RAM plus runtime TLS/OTA heap; retain direct physical serial flashing for development and recovery.
9. [ ] Implement and hardware-validate the equivalent signed-update policy separately for supported ESP32 variants; do not copy ESP8266 BearSSL assumptions or enable irreversible hardware Secure Boot/eFuses as part of the first software-signature rollout.
10. [ ] Prepare and test a transition release for existing boards: the current unsigned fleet accepts the bridge firmware, which embeds the official public verification key and then requires signed firmware for both CloudIO OTA and WebUI uploads. Keep un-updated devices identifiable and do not enable enforcement until the release signer and recovery procedure have passed end-to-end tests.
11. [ ] Add protected upstream release signing after the disposable-key prototype is approved. Use one active EasyIot production signing identity held by the protected release system; Bruno's existing upstream publication flow signs before CloudIO upload. Never commit, embed, message or share the private key; devices contain only the public key. No external USB security token or Prusa-style physical appendix is required for this scope.

## Dependencies & Library Updates (P1/P2)

1. [x] Pinned PlatformIO platforms to known-good versions (`espressif32@6.4.0`, `espressif8266@4.2.1`, and the fixed ESP32-C6 pioarduino release asset), pinned PlatformIO Core/IntelHex in release CI, and made the pre-build check reject future floating platform or CI-tool declarations. Files: `platformio.ini`, `.github/workflows/firmware-ota.yml`, `tools/check_dependency_pins.py`
2. [x] Made all direct `lib_deps` immutable: registry packages use exact versions, Git packages use full commit hashes, known moving transitives are explicit per board family, and every PlatformIO build plus the quick-project checks reject future floating declarations. Files: `platformio.ini`, `tools/check_dependency_pins.py`, `tools/test_dependency_pins.py`, `tools/check_project.py`, `tools/extra_script.py`

3. [x] Restore explicit `paulstoffregen/OneWire@2.3.8` in shared dependencies so DallasTemperature can compile on ESP8266/ESP32 without relying on an old installed copy. Keep the separate ESP32-C6 Git pin unchanged. File: `platformio.ini`

## Webpanel UX (P1/P2)

1. [x] Improved the Functions tab layout with a clearer compact add-function form, individually delimited feature cards, and a responsive two-column grid that stacks to one column below 720 px. Already delivered in v9.177 through PR #119; this stale checkbox was corrected during the WebUI consistency review. Files: `webpanel/index.html`, `webpanel/css/styles.css`, `webpanel/js/index.js`
2. [x] Added a subtle left-edge health indicator to relevant status badges and diagnostic cards: green for healthy/connected, orange for degraded/retrying, red only for actual errors/disconnection, and gray for disabled/unknown. Existing text remains so status never relies on color alone; weak Wi-Fi is degraded rather than failed, and intentionally disabled MQTT remains neutral. Files: `webpanel/index.html`, `webpanel/css/styles.css`, `webpanel/js/index.js`, `tools/test_webui_health.py`
3. [x] Added a matching left edge to Pinout rows using their existing category colors: green output, blue input and gray free. Text tags remain visible and pin ownership behavior is unchanged. Files: `webpanel/css/styles.css`, `webpanel/js/index.js`, `tools/test_webui_pinout.py`
4. [x] Added live ON/OFF state to configured light/socket Function cards: neutral edge and `DESLIGADO` while off, green edge and `LIGADO` while on. SSE updates resolve the current feature object, accepted Web commands update the shared state, and opening Functions reconciles runtime states without rebuilding or losing unsaved form edits. This prevents Safari from showing stale state until a full refresh; virtual controls and non-binary drivers stay neutral. Files: `webpanel/css/styles.css`, `webpanel/js/index.js`, `tools/test_webui_function_state.py`

## Testing & CI (P2 - Deferred / Later)

1. [x] CI build checks for main envs — `.github/workflows/firmware-ota.yml` builds all four release envs (ESP8266, ESP8266-HAN, ESP32, ESP32-MAKER-4MB) and publishes them to the OTA folder on tag/dispatch.
2. [ ] Add smoke tests for boot, Wi-Fi, MQTT, OTA update path.
3. [ ] Complete hardware testing of the 9.187 safety batch on ESP8266 and ESP32: accepted and rejected live pin changes, garden-valve OFF behavior after save/power-cycle, physical/MQTT/Cloud traffic during configuration, and failed/successful manual and automatic OTA recovery.
4. [ ] Capture and diagnose the non-reproduced ESP32-C6 task-watchdog reset seen during WebUI/control stress; retain the complete task report and backtrace before changing watchdog or scheduling behavior.
5. [ ] Hardware-test full non-secret recovery on ESP32, ESP32-C3 and ESP32-C6, including replacement-device recovery, wrong-variant rejection and interrupted two-file transaction rollback.

6. [ ] Hardware-validate the flash-backed boot/WebServer debug logs: verify readable messages and formatting, normal WebUI/control, and HTTPS OTA before claiming runtime safety. Local ESP8266_DEBUG static RAM is reduced by 1,472 bytes to 53,256 / 54,000; ESP32_DEBUG builds too. Files: `src/main.cpp`, `src/WebServer.cpp`

#

# Done

## Build & Version

1. [x] Added support for `platformio_override.ini` local overrides.
2. [x] Added `wifi_flags` injection via `${extra.wifi_flags}`.
3. [x] Updated firmware version format support (example: `9.17-dev`).
4. [x] Updated code/version reporting to use string `VERSION`.
5. [x] Improved `extra_script.py` handling for quoted `VERSION` values.

6. [x] Added `CHANGELOG.md` as the single release-history file.
7. [x] Added pre-release metadata validator (version/changelog/env/OTA URL checks). File: `tools/validate_release.sh`
8. [x] Added automatic pre-build hooks for HTML conversion and release validation with skip flags. Files: `tools/extra_script.py`, `platformio.ini`
9. [x] Enforced `WEB_SECURE_ON` for production/non-debug profiles and removed debug defaults from release builds. File: `platformio.ini`
10. [x] Automated webpanel asset cache version (`?v=`) from project version during build conversion (no manual hardcoded value updates). Files: `webpanel/index.html`, `tools/html_converter.sh`
11. [x] Resolved strict release-validation mismatch for `9.17` by adding matching changelog header and confirmed full all-env build pass for release snapshot.

## Security

1. [x] Stopped logging credential values in debug output (`src/CoreWiFi.cpp`, `src/ConfigOnofre.cpp`).
2. [x] Migrated CloudIO config and OTA endpoints from `http://` to `https://` and validated runtime behavior on device. Files: `include/Constants.h`, `src/CloudIO.cpp`, `src/WebServer.cpp`
3. [x] Converted state-changing endpoints from GET to POST (`/reboot`, `/load-defaults`, `/templates/change`). File: `src/WebServer.cpp`
4. [x] Added HTTPS-first CloudIO config request with one-time silent HTTP fallback to prevent restart loops when TLS path fails. File: `src/CloudIO.cpp`
5. [x] Validated OTA update flow over HTTPS on ESP8266 (`Update Success` + reconnect to CloudIO/MQTT). File: `src/WebServer.cpp`
6. [x] Validated OTA update flow over HTTPS on ESP32 (`Update Success` + reboot + reconnect to CloudIO/MQTT; `HTTPS result: 200`, `fallback=0`). File: `src/WebServer.cpp`
7. [x] Moved captive-portal credential saving to a non-cacheable POST submission and enabled POST-body parsing in the custom async handler. Files: `include/CaptivePortal.h`, `src/WebServer.cpp`, `tools/test_captive_portal.py`
8. [x] Re-tested configured-device captive Wi-Fi repair on ESP8266 with 9.186-dev: Save persisted the new network/name, preserved the two existing functions and pin map, restarted into STA mode, and restored WebUI and Cloud access. Files: `include/CaptivePortal.h`, `src/WebServer.cpp`, `tools/test_captive_portal.py`
9. [x] Fixed the ESP8266 v9.198 HTTPS OTA memory regression by draining live WebUI EventSource clients, disconnecting local/Cloud MQTT, using bounded BearSSL buffers, and temporarily releasing the 3.5 KB device-history buffer. Two consecutive 9.197-labelled -> official 9.198 hardware updates passed at -69 dBm and rebooted into 9.198. Files: `include/Constants.h`, `include/DeviceLog.h`, `src/CloudIO.cpp`, `src/DeviceLog.cpp`, `src/Mqtt.cpp`, `src/WebServer.cpp`, `src/main.cpp`, `tools/test_config_updates.py`

## Firmware Safety

1. [x] Added final-state configuration preflight with role-aware pin validation, topology/cardinality checks, conflict detection, stable result codes, and restart-after-response handling. Files: `include/ConfigOnofre.h`, `src/ConfigOnofre.cpp`, `src/WebServer.cpp`, `src/main.cpp`, `webpanel/js/index.js`
2. [x] Added driver-specific sensor input contracts and runtime topology guards that reject malformed configurations before GPIO access. Files: `include/Sensors.h`, `src/Sensors.cpp`, `src/ConfigOnofre.cpp`
3. [x] Added a non-blocking cross-context feature-access lease across feature loops, Web routes, templates, MQTT, irrigation, Cloud sync, and OTA ownership. Files: `include/ConfigOnofre.h`, `src/ConfigOnofre.cpp`, `src/WebServer.cpp`, `src/Mqtt.cpp`, `src/CloudIO.cpp`, `src/Templates.cpp`, `src/main.cpp`
4. [x] Added explicit manual/automatic OTA ownership and cleanup so failed or incomplete updates release resources and successful replacement restarts after the response. Files: `include/WebServer.h`, `src/WebServer.cpp`, `src/main.cpp`
5. [x] Deferred Cloud MQTT commands, connection events, watchdog work, and Wi-Fi credential commits out of callback/ticker contexts. Files: `include/CloudIO.h`, `include/CoreWiFi.h`, `src/CloudIO.cpp`, `src/CoreWiFi.cpp`, `src/main.cpp`
6. [x] Added size-checked temporary-file replacement, surfaced supported persistence failures, disabled incomplete restore, and made garden-valve boot state fail-safe OFF. Files: `include/Persistence.h`, `src/Persistence.cpp`, `src/ConfigOnofre.cpp`, `src/Irrigation.cpp`, `src/WebServer.cpp`, `src/Actuatores.cpp`, `webpanel/index.html`, `webpanel/js/index.js`

## Webpanel

1. [x] Fixed firmware version comparison for `-dev` formats (replaced `parseFloat` logic). File: `webpanel/js/index.js`
2. [x] Removed hardcoded `baseUrl` and switched to same-origin requests. File: `webpanel/js/index.js`
3. [x] Added automatic firmware version display in webpanel footer (`version_lbl` from `/config`). Files: `webpanel/index.html`, `webpanel/js/index.js`
4. [x] Added firmware build date to the API/system information payload. File: `src/ConfigOnofre.cpp`
5. [x] Made binary actuator Overview rows full-width native controls with keyboard and `aria-pressed` support, plus green ON and neutral OFF accents. Files: `webpanel/css/styles.css`, `webpanel/js/index.js`
6. [x] Restored the running firmware version in the persistent header beside the device metadata. Files: `webpanel/index.html`, `webpanel/js/index.js`
7. [x] Added bounded browser-only climate history graphs for DS18B20, DHT11/21/22, and SHT4x sensors with separate temperature/humidity scales, stable-state context, timestamps, and no device flash writes. Persistent day/week history remains a separate storage/API design. Files: `webpanel/css/styles.css`, `webpanel/js/index.js`
8. [x] Made template replacement truthful on provisioned devices: validate and queue the request, quiesce active feature readers, save the replacement, and restart before using it. Files: `include/ConfigOnofre.h`, `include/Templates.h`, `src/ConfigOnofre.cpp`, `src/Templates.cpp`, `src/WebServer.cpp`, `src/main.cpp`, `webpanel/js/index.js`
9. [x] Added a firmware-update badge beside the installed header version: it stays quiet and disabled when current, shows an amber check failure, and uses the primary lime update pattern plus direct System -> Firmware navigation only when a newer version is available. Files: `webpanel/index.html`, `webpanel/css/styles.css`, `webpanel/js/index.js`, `tools/test_config_updates.py`
10. [x] Added versioned full-device recovery without passwords: exact hardware-variant validation, stable actuator/sensor IDs, complete feature metadata and pin preflight, irrigation programs, a reboot-time two-file transaction journal, rollback after interrupted/failed writes, and replacement-device support. Files: `include/ConfigOnofre.h`, `include/Constants.h`, `include/Persistence.h`, `src/ConfigOnofre.cpp`, `src/Persistence.cpp`, `src/WebServer.cpp`, `src/main.cpp`, `webpanel/index.html`, `webpanel/js/index.js`, `tools/test_config_updates.py`
11. [x] Made automatic OTA completion truthful: success is confirmed only after a different firmware version or build answers, then the browser performs a full reload/login transition; failure stops the progress bar and shows the device error. ESP8266 closes port 80 during BearSSL, journals the failure across a controlled recovery reboot, and releases captive-portal resources before STA services. Hardware tests covered an intentional HTTPS failure with retained Wi-Fi and a successful 9.198 -> official 9.201 update. Files: `include/WebServer.h`, `src/ConfigOnofre.cpp`, `src/CoreWiFi.cpp`, `src/WebServer.cpp`, `src/main.cpp`, `webpanel/js/index.js`, `tools/test_config_updates.py`

## Code Quality

1. [x] Replaced deprecated ArduinoJson `containsKey()` checks in config update path with `isNull()` guards. File: `src/ConfigOnofre.cpp`
2. [x] Added explicit ESP8266 no-op switch cases for ESP32-only sensor drivers (`TMF882X`, `LD2410`) to remove compiler switch warnings. File: `src/Sensors.cpp`
3. [x] Added a non-updating PlatformIO dependency audit that checks each configured environment independently and explains `Current`, `Wanted`, `Latest`, and Git dependency limitations. Files: `tools/audit_dependencies.py`, `tools/test_audit_dependencies.py`

## Process & Release

1. [x] Added PR workflow guide (development -> cherry-pick branch -> upstream PR). File: `docs/RELEASE_WORKFLOW.md`
2. [x] Added branch naming convention for external CP branches. File: `docs/RELEASE_WORKFLOW.md`
3. [x] Added release checklist document in repo docs. File: `docs/RELEASE_WORKFLOW.md`
4. [x] Added an evidence-based ESP8266 static-RAM guard for normal/HAN release and debug profiles. It measures `.data + .rodata + .bss` from the linked ELF before publishing a local candidate, repeats explicitly in release CI, reports byte margin/baseline delta, and fails above the reviewed limit. Real-board HTTPS OTA remains mandatory because static RAM cannot prove runtime heap/fragmentation safety. Files: `tools/check_ram_budget.py`, `tools/esp8266_ram_budgets.json`, `tools/post_extra_script.py`, `tools/check_project.py`, `.github/workflows/firmware-ota.yml`, `docs/RELEASE_WORKFLOW.md`
5. [x] Added script to generate release notes draft from commits. File: `tools/generate_release_notes.sh`
6. [x] Added an exact-variant rollback playbook for WebUI OTA recovery, full-flash recovery, configuration restore, containment, and post-rollback verification. File: `docs/RELEASE_WORKFLOW.md`

## Security & API

1. [x] Converted state-changing endpoints to support `POST` (`/reboot`, `/load-defaults`, `/templates/change`) and switched webpanel calls to `POST` while keeping temporary `GET` compatibility. Files: `src/WebServer.cpp`, `webpanel/js/index.js`

## Security

1. [x] Stopped logging credential values in debug output (`src/CoreWiFi.cpp`, `src/ConfigOnofre.cpp`).

## Webpanel

1. [x] Fixed firmware version comparison for `-dev` formats (replaced `parseFloat` logic). File: `webpanel/js/index.js`
2. [x] Removed hardcoded `baseUrl` and switched to same-origin requests. File: `webpanel/js/index.js`
## Quick Release Flow

1. Bump version in `platformio.ini`.
2. Build target environments.
3. Validate OTA and displayed firmware version.
4. Commit and push changes.
5. Open PR and release notes.
