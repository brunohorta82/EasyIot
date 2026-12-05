# EasyIot Release Workflow

This document defines the standard flow for development, upstream cherry-pick PRs, and release validation.

## Branch Naming

- `origin`: the contributor's fork.
- `upstream`: the canonical `brunohorta82/EasyIot` repository.
- `development`: main working branch in fork.
- `cp-<topic>`: upstream cherry-pick PR branch (example: `cp-warning-cleanup-config-sensors`).
- Keep topic names short and descriptive with kebab-case.

## Upstream CP/PR Flow

1. Work and test on `development`.
2. Commit focused changes.
3. Push `development` to `origin`.
4. Create CP branch from upstream base:
   - `git fetch upstream`
   - `git switch -c cp-<topic> upstream/master`
5. Cherry-pick the commit(s):
   - `git cherry-pick -x <commit_sha>`
6. Resolve conflicts if needed, then continue:
   - `git add <resolved-files>`
   - `GIT_EDITOR=true git cherry-pick --continue`
7. Push CP branch:
   - `git push -u origin cp-<topic>`
8. Open the PR from `<your-github-username>:cp-<topic>` to
   `brunohorta82:master`.

## Working While Other PRs Are Under Review

Independent changes can have open PRs at the same time. A pending PR is not a
reason to stop unrelated development.

- Create each `cp-<topic>` from the fetched `upstream/master`, transferring only
  its focused commits. Do not branch from another pending PR unless the new
  change actually depends on it. Separate Git worktrees can keep reviews and
  builds isolated while `development` remains the integration workspace.
- Include the source, generated assets, tests, relevant TODO updates, and that
  topic's notes under the single top `## [Unreleased]` in each PR. Keep previously
  merged notes intact. Do not include another pending topic's release notes or
  create numbered Unreleased sections. Bruno assigns the release version when
  preparing the release.
- Validate each PR on its own base. If a change requires another pending PR,
  state the dependency explicitly; either wait to submit that dependent part or
  label a stacked PR with its required merge order.
- After a merge, fetch upstream and refresh the remaining branches as needed.
  Preserve all changelog entries when resolving documentation conflicts;
  regenerate embedded headers from the resolved readable WebUI sources. Rerun
  the affected checks and builds before marking a refreshed PR ready.
- Keep each PR on the project board through review. Delete its branch only
  after verifying the change is preserved upstream and in the integration
  workspace. Closing a PR without merging does not prove its work is disposable.

Shared files can still conflict; independent branches reduce coupling but do
not eliminate integration review. Use `--force-with-lease`, never a blind force
push, when an explicitly authorized rebase requires updating a published branch.

## Release Checklist

1. Confirm version string in `platformio.ini` (`[extra] version = ...`).
2. Ensure local secrets stay in `platformio_override.ini` only.
3. Validate release metadata:
   - `tools/validate_release.sh`
   - strict release mode: `tools/validate_release.sh --release --fail-on-http`
4. Build release targets:
   - `platformio run -e ESP8266_RELEASE`
   - `platformio run -e ESP32_RELEASE`
5. Validate key runtime checks on device:
   - Wi-Fi connect
   - CloudIO HTTP result
   - MQTT connect
   - basic actuator/sensor control
6. For any ESP8266 change that grows RAM or alters WebUI, MQTT, networking, TLS,
   or OTA lifecycles, validate automatic HTTPS OTA on real hardware:
   - flash the candidate with a version older than the current published release;
   - load the WebUI and wait for CloudIO/MQTT so normal runtime allocations exist;
   - start automatic OTA while recording free heap, largest block, and serial errors;
   - confirm the board reboots and the WebUI reports the published version;
   - repeat the full cycle when closing a timing-dependent or memory regression.
   A successful build does not exercise BearSSL after all services are connected.
7. Keep validated pending work in the single top `## [Unreleased]` section of
   `CHANGELOG.md`. When the release version is assigned, rename that section to
   the exact version and date. Debug/development validation accepts one top
   `Unreleased` section; strict release builds reject it so pending notes cannot
   silently ship.
8. Push `development` and prepare required CP PR(s).
9. Keep open CP PRs minimal and grouped by scope.

## Project Checks

Run the fast, non-destructive source checks before committing:

- `python3 tools/check_project.py --quick`

Run the same checks and one selected PlatformIO environment:

- `python3 tools/check_project.py --build ESP8266_DEBUG`

Run the recommended build matrix for the current version:

- `python3 tools/check_project.py --all`

For a version containing `-dev`, `--all` builds `ESP8266_DEBUG`,
`ESP8266-HAN_DEBUG`, and `ESP32_DEBUG`. For a release version, it builds the
three environments published by CI: `ESP8266_RELEASE`,
`ESP8266-HAN_RELEASE`, and `ESP32_RELEASE`.

The quick checks validate Python and JavaScript syntax, host tests, release
metadata, ESP8266 RAM-budget configuration, generated web-header parity,
conflict markers, and whitespace. Web asset parity is checked in a temporary
directory, so the command does not
rewrite working-tree headers.

## ESP8266 Static-RAM Gate

Every `ESP8266_RELEASE`, `ESP8266-HAN_RELEASE`, `ESP8266_DEBUG`, and
`ESP8266-HAN_DEBUG` build checks `.data + .rodata + .bss` from its linked ELF
before publishing the local candidate. Release CI repeats the check explicitly.
The reviewed v9.200 baselines and ceilings live in
`tools/esp8266_ram_budgets.json`; run a check against an existing build with:

- `python3 tools/check_ram_budget.py --env ESP8266_RELEASE`

An over-budget build is a required investigation, not permission to raise the
number until CI turns green. Review which ELF sections/symbols grew and why. If
an intentional change needs a new ceiling, record the measured baseline and
repeat real-board automatic HTTPS OTA with normal WebUI, CloudIO, and MQTT
allocations active before approving it.

This gate catches static allocation growth only. It cannot measure runtime heap,
largest contiguous block, fragmentation, or timing, so it does not replace the
real-board OTA checklist above.

## Dependency Audit

Every direct library declaration must be immutable. Run the pin check directly
when editing `platformio.ini`; it is also included in `--quick` and runs before
every PlatformIO firmware build:

- `python3 tools/check_dependency_pins.py`

Registry libraries and platforms must use one exact version. Git libraries and
Git-backed platforms must use a full 40-character commit hash; branches, tags,
and abbreviated hashes are rejected. A platform release archive must identify
a fixed GitHub release asset, never `latest` or a branch archive. PlatformIO
Core and IntelHex are exact-pinned in the release workflow as well.
Known moving transitive dependencies are declared explicitly where needed.
Framework-bundled libraries are controlled by the pinned PlatformIO platform
and framework package.

Run the periodic dependency audit across every configured PlatformIO
environment:

- `python3 tools/audit_dependencies.py`

Audit only selected environments when investigating a specific target:

- `python3 tools/audit_dependencies.py --env ESP8266_DEBUG`
- `python3 tools/audit_dependencies.py --env ESP8266_DEBUG --env ESP32_DEBUG`

The runner executes `pio pkg outdated` independently for each environment, so a
broken platform does not hide the results for other targets. It reports
`Current`, `Wanted`, and `Latest` versions but never edits `platformio.ini` or
updates declared packages. PlatformIO may still refresh its own registry cache
or prepare an environment while inspecting it. The runner exits nonzero if any
environment could not be audited, while still printing results for the remaining
environments.

Treat the output as an investigation list, not an upgrade recommendation.
`Wanted` follows the current declaration and `Latest` may be incompatible. Git
dependencies are commit-pinned, so the audit cannot decide whether a newer
commit is safe. Upgrade one dependency family at a time, record the old and new
pins, then run the relevant build matrix and hardware checks before accepting
the change.

## Local Wi-Fi Override

1. Copy `platformio_override.example.ini` to `platformio_override.ini`.
2. Uncomment `WIFI_SSID` and `WIFI_SECRET` in the local copy and replace the placeholders.
3. Never commit `platformio_override.ini`; it is intentionally ignored by Git.
4. Keep `platformio.ini` free of real Wi-Fi credentials.

## Local Firmware Binaries

`tools/export_firmware.py` preserves disposable PlatformIO outputs under the
ignored `firmware_bins/` directory. Each environment has its own candidate slot,
so ESP8266, HAN, and ESP32 binaries cannot be confused.

Successful environments whose names contain `DEBUG` or `RELEASE` publish their
candidate automatically at the end of `platformio run`. This post-build step also
runs when PlatformIO reuses an unchanged cached binary. Environments without an
explicit channel in their name are not guessed; export those manually with
`--channel debug` or `--channel release`.

Build a development candidate:

- `platformio run -e ESP8266_DEBUG`

Build a release candidate:

- `platformio run -e ESP8266_RELEASE`

The equivalent manual publish command is:

- `python tools/export_firmware.py publish --env ESP8266_DEBUG`

Verify a candidate without modifying it:

- `python tools/export_firmware.py verify --export-dir firmware_bins/candidate/debug/ESP8266_DEBUG --expected-env ESP8266_DEBUG`

After that exact binary passes hardware testing, deliberately retain it as
known-good firmware:

- `python tools/export_firmware.py promote --candidate-dir firmware_bins/candidate/debug/ESP8266_DEBUG --hardware-tested-date today`

Candidates are replaceable, but an existing known-good version is immutable: the
tool refuses to overwrite it with different bytes or metadata. Every export has
`BUILD_INFO.txt` and `SHA256SUMS.txt`. The ignored local directory is not an
off-machine backup; archive important known-good firmware separately.

## Quick Rollback

A rollback installs a previously hardware-tested build for the exact device
variant. Do not choose a binary from the MCU family alone: standard, HAN, and
other board profiles can use different firmware and partition layouts.

### Prepare Before Deployment

1. In the WebUI, open **System -> Access & Backup** and export the device
   configuration.
2. Verify the candidate that passed hardware testing:
   - `python3 tools/export_firmware.py verify --export-dir firmware_bins/candidate/debug/ESP8266_DEBUG --expected-env ESP8266_DEBUG`
3. Promote that exact candidate to the immutable local known-good area:
   - `python3 tools/export_firmware.py promote --candidate-dir firmware_bins/candidate/debug/ESP8266_DEBUG --hardware-tested-date today`
4. Archive the known-good binary, `BUILD_INFO.txt`, and `SHA256SUMS.txt` outside
   the ignored local `firmware_bins/` directory.

### Device WebUI Is Reachable

1. Identify the current board/variant and select the matching previous
   application binary. A local known-good export can be checked again with:
   - `python3 tools/export_firmware.py verify --export-dir firmware_bins/known-good/<ENV>/v<VERSION> --expected-env <ENV>`
2. Open **System -> Firmware**, choose that `.bin`, and send it to the device.
3. Keep the device powered until the upload completes and it restarts.
4. Reopen the WebUI and verify the displayed firmware version, Wi-Fi, CloudIO or
   MQTT connection, and basic actuator/sensor operation.

This application-only OTA path normally preserves the stored configuration. Do
not factory-reset the device as part of a routine rollback.

### Device WebUI Is Unreachable or It Boot-Loops

1. Use the matching full-flash `ONOFRE_<MCU>_WEBFLASH_<VERSION>.bin` artifact
   through the browser installer at `/flash/`, or use the same artifact from the
   CI run that built the release.
2. Prefer a published, hardware-tested full-flash image. Do not use an
   application-only `ONOFRE_<MCU>_RELEASE_<VERSION>.bin` as a blank-chip image
   for ESP32-family devices; it does not include the bootloader and partition
   data.
3. Expect full-flash recovery to be capable of erasing configuration. Provision
   the replacement firmware with the required local passwords, then restore a
   separately protected `easyiot-backup` from **System -> Access and Copy**. The
   backup restores the complete persisted configuration for the exact hardware
   variant but intentionally contains no Wi-Fi, panel, MQTT, or Cloud passwords.
4. If rebuilding from source is unavoidable, check out the exact known-good
   commit/tag, select the exact PlatformIO environment, build it, and record the
   binary and checksum used.

Do not copy raw flash offsets between ESP8266, ESP32, and ESP32-C6 recovery
commands. Their complete images and layouts differ. If the device cannot enter
its serial bootloader, physical access to its boot/reset controls and a working
USB data connection is required; WebUI recovery is no longer possible.

### Contain and Verify the Rollback

1. The release owner should stop offering the faulty artifact before rolling
   devices back, so an automatic update cannot immediately reinstall it.
2. Record the affected variant, failed version, observed failure, rollback
   version, binary checksum, and configuration-restoration result.
3. Treat the rollback as complete only after restart, reconnect, control, and
   relevant sensor checks pass on the real device.
4. Correct and revalidate the release before publishing it again.

## Practical Notes

- Prefer one CP per logical scope (security, webpanel, docs, etc.).
- After verifying merged work is preserved, remove its local/remote CP branch.
  Preserve unmerged work from a closed PR until its disposition is agreed.
- If `git cherry-pick --continue` fails due to editor, use:
  - `GIT_EDITOR=true git cherry-pick --continue`
- Build hooks are automatic via `tools/extra_script.py` and
  `tools/post_extra_script.py`:
  - HTML converter runs before build
  - Release metadata validation runs before build
  - Local DEBUG/RELEASE candidate export runs after a successful build
- Optional skip defines in `platformio.ini` (`[extra] default_flags`):
  - `SKIP_HTML_CONVERT`
  - `SKIP_RELEASE_VALIDATE`

## Release Notes Draft

- Generate a draft from recent commits:
  - `python tools/generate_release_notes.py` (Windows: `py -3 tools/generate_release_notes.py`)
- Generate from a specific range:
  - `python tools/generate_release_notes.py --range <from..to>`
- Change output file:
  - `python tools/generate_release_notes.py --count 25 --output RELEASE_NOTES_DRAFT.md`
- Default output path is repo root:
  - `RELEASE_NOTES_DRAFT.md`
- Shell wrapper (macOS/Linux):
  - `tools/generate_release_notes.sh`

## Generated WebUI release gate

`Validate WebUI assets` runs on pull requests, pushes to master/development and
manual dispatch. The OTA workflow also calls it before its build matrix; stale
assets prevent that matrix from starting. Release/deployment triggers are unchanged.
The check uses `npm ci`, regenerates all three headers with
`python3 tools/html_converter.py`, and fails if any differs from Git. It runs
independently of `SKIP_HTML_CONVERT`, so builds that reuse committed headers are
covered too. After editing WebUI sources or changing the firmware version, run
those same commands and commit the regenerated headers. The validation workflow
has read-only repository permissions and uses no deployment secrets.
