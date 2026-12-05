# EasyIot - To Do

- Created by: Alexandru Hauzman
- Updated: 05.12.2026
- Reviewed upstream version: 9.248 (`e570b8f`)

## Important Notes

- Track unfinished work in Backlog; move implemented items to Done.
- Done records implementation or historical validation, not proof that every
  current board/release has passed hardware tests. Keep remaining tests open.
- Pending PRs are not upstream releases. Development includes our completed work.

## Pending upstream review

- PR #183: OneWire resolution and ESP8266 debug RAM reduction. Basic ESP8266
  checks after manual upload were reported working; full diagnostic formatting
  and automatic HTTPS OTA validation remain pending.
- PR #184: source-contract corrections and generated HTML version references.
- PR #185: generated-WebUI CI gate and this TODO cleanup. The CI gate has passed
  on GitHub; that is not a firmware or hardware test.

## Suggested next discussion

1. Define a repeatable smoke-test checklist for boot, Wi-Fi, MQTT, control,
   persistence and OTA, recording board/variant, exact build and test evidence.
2. Review the firmware-signing design before implementation (Security & OTA).
3. Plan default-credential migration with Bruno, including existing devices,
   provisioning, application compatibility and physical recovery. Do not enable
   a forced-change flow without agreeing and testing that migration.

# Backlog

## Security & OTA (P1)

- [ ] (Blocked) Remove temporary CloudIO HTTP fallback after full TLS compatibility is confirmed on devices, including weak-signal scenarios. The earlier plan required fleet migration to >= 9.161; current fleet readiness is not verified. Devices that fail TLS still need a working sync path. File: `src/CloudIO.cpp`
- [ ] Validate HTTPS OTA on remaining device variants (ESP32C3 / HAN); arrange the appropriate boards/testers and record the exact variant/build. File: `src/WebServer.cpp`
- [ ] Replace default credentials (`admin` / `xpto` / default AP secret) with a first-boot forced change flow. File: `include/Constants.h`
- [ ] Write and review `docs/FIRMWARE_SIGNING.md` before implementation. Define the threat model, signed package format, exact-variant binding, security-version/anti-rollback behavior, key custody/backup/rotation, current-fleet migration, physical serial recovery, and negative/hardware test matrix. A plain hash is not sufficient because it detects corruption but does not prove that firmware is official.
- [ ] Add a modular firmware-authenticity subsystem instead of scattering signature checks through `WebServer.cpp`: target-side package/verifier code under dedicated `include/security/` and `src/security/` modules, and host release tooling plus its README/tests under `tools/firmware_signing/`. Keep ESP8266 and ESP32 verification implementations separate behind a common result/interface because their update and security stacks differ.
- [ ] Prototype signed ESP8266 WebUI and automatic OTA updates with a disposable development key. Reject unsigned, modified, truncated, wrong-variant and rollback candidates; measure static RAM plus runtime TLS/OTA heap; retain direct physical serial flashing for development and recovery.
- [ ] Implement and hardware-validate the equivalent signed-update policy separately for supported ESP32 variants; do not copy ESP8266 BearSSL assumptions or enable irreversible hardware Secure Boot/eFuses as part of the first software-signature rollout.
- [ ] Prepare and test a transition release for existing boards: the current unsigned fleet accepts the bridge firmware, which embeds the official public verification key and then requires signed firmware for both CloudIO OTA and WebUI uploads. Keep un-updated devices identifiable and do not enable enforcement until the release signer and recovery procedure have passed end-to-end tests.
- [ ] Add protected upstream release signing after the disposable-key prototype is approved. Use one active EasyIot production signing identity held by the protected release system; Bruno's existing upstream publication flow signs before CloudIO upload. Never commit, embed, message or share the private key; devices contain only the public key. No external USB security token or Prusa-style physical appendix is required for this scope.

## Testing & CI (P2)

- [ ] Add smoke tests for boot, Wi-Fi, MQTT, OTA update path.
- [ ] Complete hardware testing of the 9.187 safety batch on ESP8266 and ESP32: accepted and rejected live pin changes, garden-valve OFF behavior after save/power-cycle, physical/MQTT/Cloud traffic during configuration, and failed/successful manual and automatic OTA recovery.
- [ ] Capture and diagnose the non-reproduced ESP32-C6 task-watchdog reset seen during WebUI/control stress; retain the complete task report and backtrace before changing watchdog or scheduling behavior.
- [ ] Hardware-test full non-secret recovery on ESP32, ESP32-C3 and ESP32-C6, including replacement-device recovery, wrong-variant rejection and interrupted two-file transaction rollback.

# Done

## Firmware & Versioning (P1) — implemented

- [x] Propagate atomic-save failures from runtime actuator-state changes to Web/MQTT/Cloud/GPIO/KNX callers instead of letting the legacy `save()` wrapper discard the result. Web commands distinguish “applied but not saved” with HTTP 507; non-Web callers record the source and feature in the device log. Files: `include/ConfigOnofre.h`, `src/ConfigOnofre.cpp`, `src/WebServer.cpp`, `src/Mqtt.cpp`, `src/CloudIO.cpp`, `src/Actuatores.cpp`, `webpanel/js/index.js`, `tools/test_runtime_persistence.py`

## Dependencies & Library Updates (P1/P2) — implemented

- [x] Pinned PlatformIO platforms to known-good versions (`espressif32@6.4.0`, `espressif8266@4.2.1`, and the fixed ESP32-C6 pioarduino release asset), pinned PlatformIO Core/IntelHex in release CI, and made the pre-build check reject future floating platform or CI-tool declarations. Files: `platformio.ini`, `.github/workflows/firmware-ota.yml`, `tools/check_dependency_pins.py`
- [x] Made all direct `lib_deps` immutable: registry packages use exact versions, Git packages use full commit hashes, known moving transitives are explicit per board family, and every PlatformIO build plus the quick-project checks reject future floating declarations. Files: `platformio.ini`, `tools/check_dependency_pins.py`, `tools/test_dependency_pins.py`, `tools/check_project.py`, `tools/extra_script.py`

## Webpanel UX (P1/P2) — implemented

- [x] Improved the Functions tab layout with a clearer compact add-function form, individually delimited feature cards, and a responsive two-column grid that stacks to one column below 720 px. Already delivered in v9.177 through PR #119; this stale checkbox was corrected during the WebUI consistency review. Files: `webpanel/index.html`, `webpanel/css/styles.css`, `webpanel/js/index.js`
- [x] Added a subtle left-edge health indicator to relevant status badges and diagnostic cards: green for healthy/connected, orange for degraded/retrying, red only for actual errors/disconnection, and gray for disabled/unknown. Existing text remains so status never relies on color alone; weak Wi-Fi is degraded rather than failed, and intentionally disabled MQTT remains neutral. Files: `webpanel/index.html`, `webpanel/css/styles.css`, `webpanel/js/index.js`, `tools/test_webui_health.py`
- [x] Added a matching left edge to Pinout rows using their existing category colors: green output, blue input and gray free. Text tags remain visible and pin ownership behavior is unchanged. Files: `webpanel/css/styles.css`, `webpanel/js/index.js`, `tools/test_webui_pinout.py`
- [x] Added live ON/OFF state to configured light/socket Function cards: neutral edge and `DESLIGADO` while off, green edge and `LIGADO` while on. SSE updates resolve the current feature object, accepted Web commands update the shared state, and opening Functions reconciles runtime states without rebuilding or losing unsaved form edits. This prevents Safari from showing stale state until a full refresh; virtual controls and non-binary drivers stay neutral. Files: `webpanel/css/styles.css`, `webpanel/js/index.js`, `tools/test_webui_function_state.py`

## Testing & CI (P2) — implemented

- [x] Add reusable generated-WebUI validation for PRs, master/development pushes and release builds; reject stale HTML/JS/CSS headers before the OTA build/publish matrix. Uses the existing pinned npm tools.
- [x] Release CI builds the OTA variants declared in `.github/workflows/firmware-ota.yml` (11 at this review). The workflow matrix is authoritative; publication follows its tag/manual-deploy rules.

## Build & Version

- [x] Added support for `platformio_override.ini` local overrides.
- [x] Added `wifi_flags` injection via `${extra.wifi_flags}`.
- [x] Updated firmware version format support (example: `9.17-dev`).
- [x] Updated code/version reporting to use string `VERSION`.
- [x] Improved `extra_script.py` handling for quoted `VERSION` values.

- [x] Added `CHANGELOG.md` as the single release-history file.
- [x] Added pre-release metadata validator (version/changelog/env/OTA URL checks). File: `tools/validate_release.sh`
- [x] Added automatic pre-build hooks for HTML conversion and release validation with skip flags. Files: `tools/extra_script.py`, `platformio.ini`
- [x] Enforced `WEB_SECURE_ON` for production/non-debug profiles and removed debug defaults from release builds. File: `platformio.ini`
- [x] Automated webpanel asset cache version (`?v=`) from project version during build conversion (no manual hardcoded value updates). Files: `webpanel/index.html`, `tools/html_converter.sh`
- [x] Resolved strict release-validation mismatch for `9.17` by adding matching changelog header and confirmed full all-env build pass for release snapshot.

## Security

- [x] Stopped logging credential values in debug output (`src/CoreWiFi.cpp`, `src/ConfigOnofre.cpp`).
- [x] Migrated CloudIO config and OTA endpoints from `http://` to `https://` and validated runtime behavior on device. Files: `include/Constants.h`, `src/CloudIO.cpp`, `src/WebServer.cpp`
- [x] Converted state-changing endpoints from GET to POST (`/reboot`, `/load-defaults`, `/templates/change`); temporary GET compatibility remains for older clients. File: `src/WebServer.cpp`
- [x] Added HTTPS-first CloudIO config request with one-time silent HTTP fallback to prevent restart loops when TLS path fails. File: `src/CloudIO.cpp`
- [x] Validated OTA update flow over HTTPS on ESP8266 (`Update Success` + reconnect to CloudIO/MQTT). File: `src/WebServer.cpp`
- [x] Validated OTA update flow over HTTPS on ESP32 (`Update Success` + reboot + reconnect to CloudIO/MQTT; `HTTPS result: 200`, `fallback=0`). File: `src/WebServer.cpp`
- [x] Moved captive-portal credential saving to a non-cacheable POST submission and enabled POST-body parsing in the custom async handler. Files: `include/CaptivePortal.h`, `src/WebServer.cpp`, `tools/test_captive_portal.py`
- [x] Re-tested configured-device captive Wi-Fi repair on ESP8266 with 9.186-dev: Save persisted the new network/name, preserved the two existing functions and pin map, restarted into STA mode, and restored WebUI and Cloud access. Files: `include/CaptivePortal.h`, `src/WebServer.cpp`, `tools/test_captive_portal.py`
- [x] Fixed the ESP8266 v9.198 HTTPS OTA memory regression by draining live WebUI EventSource clients, disconnecting local/Cloud MQTT, using bounded BearSSL buffers, and temporarily releasing the 3.5 KB device-history buffer. Two consecutive 9.197-labelled -> official 9.198 hardware updates passed at -69 dBm and rebooted into 9.198. Files: `include/Constants.h`, `include/DeviceLog.h`, `src/CloudIO.cpp`, `src/DeviceLog.cpp`, `src/Mqtt.cpp`, `src/WebServer.cpp`, `src/main.cpp`, `tools/test_config_updates.py`

## Firmware Safety

- [x] Added final-state configuration preflight with role-aware pin validation, topology/cardinality checks, conflict detection, stable result codes, and restart-after-response handling. Files: `include/ConfigOnofre.h`, `src/ConfigOnofre.cpp`, `src/WebServer.cpp`, `src/main.cpp`, `webpanel/js/index.js`
- [x] Added driver-specific sensor input contracts and runtime topology guards that reject malformed configurations before GPIO access. Files: `include/Sensors.h`, `src/Sensors.cpp`, `src/ConfigOnofre.cpp`
- [x] Added a non-blocking cross-context feature-access lease across feature loops, Web routes, templates, MQTT, irrigation, Cloud sync, and OTA ownership. Files: `include/ConfigOnofre.h`, `src/ConfigOnofre.cpp`, `src/WebServer.cpp`, `src/Mqtt.cpp`, `src/CloudIO.cpp`, `src/Templates.cpp`, `src/main.cpp`
- [x] Added explicit manual/automatic OTA ownership and cleanup so failed or incomplete updates release resources and successful replacement restarts after the response. Files: `include/WebServer.h`, `src/WebServer.cpp`, `src/main.cpp`
- [x] Deferred Cloud MQTT commands, connection events, watchdog work, and Wi-Fi credential commits out of callback/ticker contexts. Files: `include/CloudIO.h`, `include/CoreWiFi.h`, `src/CloudIO.cpp`, `src/CoreWiFi.cpp`, `src/main.cpp`
- [x] Added size-checked temporary-file replacement, surfaced supported persistence failures, disabled incomplete restore, and made garden-valve boot state fail-safe OFF. Files: `include/Persistence.h`, `src/Persistence.cpp`, `src/ConfigOnofre.cpp`, `src/Irrigation.cpp`, `src/WebServer.cpp`, `src/Actuatores.cpp`, `webpanel/index.html`, `webpanel/js/index.js`

## Webpanel

- [x] Fixed firmware version comparison for `-dev` formats (replaced `parseFloat` logic). File: `webpanel/js/index.js`
- [x] Removed hardcoded `baseUrl` and switched to same-origin requests. File: `webpanel/js/index.js`
- [x] Added automatic firmware version display in webpanel footer (`version_lbl` from `/config`). Files: `webpanel/index.html`, `webpanel/js/index.js`
- [x] Added firmware build date to the API/system information payload. File: `src/ConfigOnofre.cpp`
- [x] Made binary actuator Overview rows full-width native controls with keyboard and `aria-pressed` support, plus green ON and neutral OFF accents. Files: `webpanel/css/styles.css`, `webpanel/js/index.js`
- [x] Restored the running firmware version in the persistent header beside the device metadata. Files: `webpanel/index.html`, `webpanel/js/index.js`
- [x] Added bounded browser-only climate history graphs for DS18B20, DHT11/21/22, and SHT4x sensors with separate temperature/humidity scales, stable-state context, timestamps, and no device flash writes. Persistent day/week history remains a separate storage/API design. Files: `webpanel/css/styles.css`, `webpanel/js/index.js`
- [x] Made template replacement truthful on provisioned devices: validate and queue the request, quiesce active feature readers, save the replacement, and restart before using it. Files: `include/ConfigOnofre.h`, `include/Templates.h`, `src/ConfigOnofre.cpp`, `src/Templates.cpp`, `src/WebServer.cpp`, `src/main.cpp`, `webpanel/js/index.js`
- [x] Added a firmware-update badge beside the installed header version: it stays quiet and disabled when current, shows an amber check failure, and uses the primary lime update pattern plus direct System -> Firmware navigation only when a newer version is available. Files: `webpanel/index.html`, `webpanel/css/styles.css`, `webpanel/js/index.js`, `tools/test_config_updates.py`
- [x] Added versioned full-device recovery without passwords: exact hardware-variant validation, stable actuator/sensor IDs, complete feature metadata and pin preflight, irrigation programs, a reboot-time two-file transaction journal, rollback after interrupted/failed writes, and replacement-device support. Files: `include/ConfigOnofre.h`, `include/Constants.h`, `include/Persistence.h`, `src/ConfigOnofre.cpp`, `src/Persistence.cpp`, `src/WebServer.cpp`, `src/main.cpp`, `webpanel/index.html`, `webpanel/js/index.js`, `tools/test_config_updates.py`
- [x] Made automatic OTA completion truthful: success is confirmed only after a different firmware version or build answers, then the browser performs a full reload/login transition; failure stops the progress bar and shows the device error. ESP8266 closes port 80 during BearSSL, journals the failure across a controlled recovery reboot, and releases captive-portal resources before STA services. Hardware tests covered an intentional HTTPS failure with retained Wi-Fi and a successful 9.198 -> official 9.201 update. Files: `include/WebServer.h`, `src/ConfigOnofre.cpp`, `src/CoreWiFi.cpp`, `src/WebServer.cpp`, `src/main.cpp`, `webpanel/js/index.js`, `tools/test_config_updates.py`

## Code Quality

- [x] Replaced deprecated ArduinoJson `containsKey()` checks in config update path with `isNull()` guards. File: `src/ConfigOnofre.cpp`
- [x] Added explicit ESP8266 no-op switch cases for ESP32-only sensor drivers (`TMF882X`, `LD2410`) to remove compiler switch warnings. File: `src/Sensors.cpp`
- [x] Added a non-updating PlatformIO dependency audit that checks each configured environment independently and explains `Current`, `Wanted`, `Latest`, and Git dependency limitations. Files: `tools/audit_dependencies.py`, `tools/test_audit_dependencies.py`

## Process & Release

- [x] Added PR workflow guide (development -> cherry-pick branch -> upstream PR). File: `docs/RELEASE_WORKFLOW.md`
- [x] Added branch naming convention for external CP branches. File: `docs/RELEASE_WORKFLOW.md`
- [x] Added release checklist document in repo docs. File: `docs/RELEASE_WORKFLOW.md`
- [x] Added an evidence-based ESP8266 static-RAM guard for normal/HAN release and debug profiles. It measures `.data + .rodata + .bss` from the linked ELF before publishing a local candidate, repeats explicitly in release CI, reports byte margin/baseline delta, and fails above the reviewed limit. Real-board HTTPS OTA remains mandatory because static RAM cannot prove runtime heap/fragmentation safety. Files: `tools/check_ram_budget.py`, `tools/esp8266_ram_budgets.json`, `tools/post_extra_script.py`, `tools/check_project.py`, `.github/workflows/firmware-ota.yml`, `docs/RELEASE_WORKFLOW.md`
- [x] Added script to generate release notes draft from commits. File: `tools/generate_release_notes.sh`
- [x] Added an exact-variant rollback playbook for WebUI OTA recovery, full-flash recovery, configuration restore, containment, and post-rollback verification. File: `docs/RELEASE_WORKFLOW.md`

## Quick Release Flow

1. Bump version in `platformio.ini` and update the changelog.
2. Regenerate WebUI headers with the pinned tools, pass CI validation, and build target environments.
3. Validate OTA and displayed firmware version.
4. Commit and push changes.
5. Open PR and release notes.
