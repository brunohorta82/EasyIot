# Midea air conditioner (OnOfre AC on an AtomS3 Lite)

`MIDEA_AC` lets the OnOfre AC image for the M5Stack AtomS3 Lite
(`ESP32S3_ATOM_AC_RELEASE`) take the place of the Wi-Fi module of a split built by
Midea. Bosch sells such units; Junkers is a Bosch brand, and the unit this was
written for carries the plug and board markings of a Midea one.

Reading, commands and the louver swing confirmed on a real Junkers split on 30 December 2026, on an ESP32-C3 SuperMini.

That board has its own published image from 9.312: **OnOfre AC Midea** (`ESP32C3_AC_MIDEA_RELEASE`, OTA variant `ESP32-C3-AC-MIDEA`), with a 5 V level shifter on GPIO20 (RX) and GPIO21 (TX). It starts on those pins by itself, commands on.
Commands have only been run against a simulated unit on a PC.

The same image also carries the Samsung bus (docs/SAMSUNG_NASA_BUS.md). Both use
UART1: turn on only one.

## Wiring

The module's plug is on the indoor unit, behind the front cover: USB-A shaped, or a
small 4-pin connector. It is **not USB**: 5 V, GND and a 5 V serial line. Never plug a
computer or a charger into it. Switch the breaker off first, and find 5 V and GND with
a multimeter: wire colours are no guide.

A bidirectional level shifter (TXB0104, TXB0108, TXS0108E or BSS138 boards) goes between it
and the AtomS3 Lite, whose pins take 3.3 V only:

| Plug | Shifter | AtomS3 Lite |
|---|---|---|
| 5 V | VB (VCCB) | 5V (Grove red) |
| GND | GND | GND (Grove black) |
| data | B1 - A1 | GPIO1 (Grove white) |
| data | B2 - A2 | GPIO2 (Grove yellow) |
| | VA (VCCA) and OE | 3V3 (bottom header) |

OE left open keeps a TXB/TXS shifter off. The terminals between the indoor and outdoor
units (S, W, 1(L), 2(N)) are at mains voltage: nothing of this goes there.

## Settings

`POST /midea/config {"enabled":true,"rx":1,"tx":2}` starts it and asks for the status
every 5 s. If `GET /midea/state` keeps `"frames":0`, swap the two: `{"rx":2,"tx":1}`.

`{"control":true}` allows commands and announces the unit to Home Assistant.
`{"beep":false}` silences the unit's beep on each command. `{"name":"Sala"}` names it.

`POST /midea/command {"mode":"heat","temperature":21.5,"fan":"auto"}`: mode `off`,
`on` (as it was), `auto`, `cool`, `dry`, `heat`, `fan_only`; 17-30 C in half degrees;
fan `auto`, `silent`, `low`, `medium`, `high`, `turbo`.

A command is the unit's own last status with the change on top, so the swing stays as
set. It is sent up to three times and is refused while the unit does not answer. A new
mode or fan speed ends eco, turbo and sleep.

`/midea/state` keeps the last frames both ways in `recent`, in hex.

## CloudIO

With commands on, the unit is a feature of the board (id `<chip>ac0000`, driver `SAMSUNG_AC`:
the name CloudIO and the apps have for any air conditioner on an OnOfre board). Its state adds
`"min":17` and `"silent":true` to what the Samsung units send.

## Not done

- Swing: the low four bits of byte 7 (`0C` up and down, `03` sideways, `0F` both). Unasked, the unit's own setting is kept. Confirmed on a real Junkers.
- Energy (C1 frames): the scale changes from model to model.
