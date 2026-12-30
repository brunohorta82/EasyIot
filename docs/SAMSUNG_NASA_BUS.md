# Samsung NASA bus (OnOfre Bridge and OnOfre AC)

OnOfre reads a Samsung air conditioner's indoor/outdoor bus (F1/F2, NASA
protocol) and drives each indoor unit. The same code is in two families of
images. OnOfre AC works by itself, commands included. The Bridge starts with
the bus off, and only listens until `control` is set.

## Boards

- **OnOfre Bridge** (`ESP32C6_DEYE_8M`, OTA variant `ESP32-C6-DEYE-8M`): a
  16 MB ESP32-C6. The bus is in its image, off until configured.
- **OnOfre AC** (`ESP32_ATOM_AC_RELEASE`, OTA variant `ESP32-ATOM-AC`): an
  M5Stack ATOM Lite on an ATOM Tail485. The image has only the base and the
  Samsung bus. On this pair use `{"enabled": true, "rx": 32, "idle": 26}`:
  the Tail485's RXD is GPIO32 and its TXD GPIO26. The Tail485 takes 9-24 V
  on its `12V`/`GND` terminals and powers the ATOM, or use USB-C.
- **OnOfre AC on an AtomS3 Lite** (`ESP32S3_ATOM_AC_RELEASE`, OTA variant
  `ESP32-S3-ATOM-AC`): the same image for the M5Stack AtomS3 Lite (ESP32-S3,
  8 MB). Its Grove port is GPIO2/GPIO1 where the ATOM Lite has GPIO26/GPIO32,
  so use `{"enabled": true, "rx": 1, "idle": 2}`. Pins offered: 1, 2, 5, 6,
  7, 8, 38, 39. 9.305 reset in a loop on this board (its boot-time I2C scan
  used GPIO32/33, flash lines on the S3); fixed in 9.306 (I2C on 38/39).

No other image carries `SAMSUNG_NASA_BUS`.

## Wiring

- An RS485 transceiver between the bus and the board, e.g. M5Stack ATOM
  Tail485 (auto-direction). **A to F1, B to F2**, on one indoor unit (one
  board sees every indoor unit of a multi-split).
- Switch the circuit breaker off first: the F1/F2 terminals sit next to 230 V.
- Transceiver RO/RX out to a GPIO (`rx`).
- Transceiver DI/TX in to another GPIO (`idle`). With commands off, the
  firmware holds that pin **high**, so an auto-direction transceiver stays
  in receive. If the transceiver has its own pull-up on DI, `idle` can stay
  unset while the board only listens. Commands need `idle`: that pin
  becomes the UART TX.
- Common ground between the transceiver and the board.
- On the OnOfre AC images the two Grove lines get a pull-up as soon as the
  firmware starts, and a configured `idle` is held high even with the bus off
  (9.309). Flash and configure the board **before** wiring it to F1/F2: while
  the chip is in its bootloader or being flashed, nothing holds the line.
- A unit without F1/F2 terminals (only 1/2/3) is not this bus: its signal can
  be referenced to the mains. Do not connect the board to it.

Free GPIOs on the ESP32-C6: 0-7, 10, 11, 14, 15, 18-23 (8/9 strap the boot,
12/13 are the USB, 16/17 the console UART). On the classic ESP32 (OnOfre
AC): 4, 5, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33.

## Listen

```
POST /nasa/config   {"enabled": true, "rx": 4, "idle": 5}
GET  /nasa/state
```

`/nasa/state` gives the line (9600 8E1), bytes and packets counted, parse
errors by kind, the units seen (address `class.channel.address`, with a hint
such as «interior» or «exterior»), the latest value of every message per unit
(with a hint for the few numbers other projects name) and the last 20 packets.
It also reports `control`, the command counters (`sent`, `acked`,
`unanswered`), each indoor unit's `climate` (`mode`, `last`, `fan`, `target`,
`current`) and the outdoor meter's `power` (W) and `energy` (Wh) for the
whole system.

With commands off the UART has no TX pin; if the core ever attached one, the
listener gives the UART back and says so. It does not start when another
function already holds UART1.

### Units from before NASA

Older units use another protocol on the same F1/F2 terminals: 14-byte
messages at 9600 8E1 (`include/SamsungOldBus.h`). While no NASA packet has
been heard, `/nasa/state` adds:

- `protocol`: `nasa`, `antigo` (three good messages of the older one) or
  `desconhecido`;
- `old.units`, and `old.messages`: the last message of each kind;
- `old.control`: invitations heard, registrations sent, turns given, whether
  a command waits, the lockout and the outdoor unit's error;
- `raw`: the last 384 bytes, as they came.

Until something is understood, and so before anything can be sent, the board
alternates 9600 and 2400 every 20 s. The OnOfre AC images start by themselves
on the Grove port when nothing was ever configured.

The units also fill `climate`, so the panel, Home Assistant and CloudIO treat
them as any other. Commands follow `include/SamsungOldControl.h`: the outdoor
unit invites controllers (`D1`), the board registers as `D0` only when there
is a command to send, and speaks only on the turn it is given (`C6`). At most
one registration every 10 s and three in a row, then five minutes of silence:
too many are reported to block outdoor units until they are powered off.
Nothing is sent while the outdoor unit reports an error.

Some minutes after it was turned off, a single split stops talking altogether
(seen after five and a half). With a command waiting and three seconds of
silence, the registration goes on the silent line, under the same limits, to wake
it up. `/nasa.json` keeps what each unit was last doing, so that a board that
restarted meanwhile can still do it.

The room's temperature is given only while a unit is on: off, its sensor reads
the unit itself (37 °C while the other room was being heated).

`outdoor` has the mains `current` (A) and, where the unit counts it, `sinceOn`
(kWh since it was turned on). There is no power figure: the panel estimates it
from the current at 230 V.

Reading was confirmed on an AJ052FCJ3EH (2014) with two indoor units, and off
and on commands on a 2015 single unit.

## Control

On OnOfre AC commands are on from the start. On the Bridge they stay off until
`control` is turned on, which needs `idle` as well:

```
POST /nasa/config   {"enabled": true, "control": true, "rx": 4, "idle": 5}
POST /nasa/command  {"unit": "20.00.00", "mode": "heat", "temperature": 21, "fan": "auto"}
```

Each indoor unit already heard on the bus can be driven on its own:

| What | Values the firmware accepts |
|---|---|
| Power | `mode` `off` (power only) or `on` (back on in the mode it was left in) |
| Mode | `auto`, `cool`, `dry`, `fan_only`, `heat` (each of these also turns the unit on) |
| Set temperature | 16–30 °C |
| Fan | `auto`, `low`, `medium`, `high`, `turbo` |
| Swing | `off`, `vertical`, `horizontal`, `both` |

A command may carry any of `mode`, `temperature`, `fan` and `swing`. The board waits
for a quiet bus, sends the request as a controller (address class `0x80`),
and repeats it until that indoor unit acks, or gives up after 4 s. Room
temperature is read from the unit; it is not a command.

While commands are on:

- The local panel shows the «Ar condicionado» screen (flavor `ac`). Each
  indoor unit can be named there, or with
  `POST /nasa/config {"name":{"unit","text"}}`.
- Home Assistant gets one MQTT `climate` entity per indoor unit
  (`onofre/<chip>/ac/<channel><address>/…`).
- CloudIO lists each indoor unit as a `CLIMATE` / `SAMSUNG_AC` feature
  (`<chip>ac<channel><address>`). State is JSON on
  `<user>/<chip>/climate/<id>/status`; commands go to `.../set` (`mode`,
  `temperature`, `fan`; plain on/off from older apps also work). The CloudIO
  side has to know this feature first.

Turning `control` off returns the board to listen-only; an OnOfre AC image has
them on again after a restart.

## UART1 on the Bridge

The bus uses UART1 (`Serial1`). The firmware refuses to start it when
another function already holds that UART (`UART1 ocupada por outra funcao`).
The drivers that open `Serial1` are the HAN meter, the PZEM meters, the
LD2410 / LD2420 / LD2412 radars, and the TOFSense and SEN0676 level meters.

On the current OnOfre Bridge image the PZEM, its OLED and the LD2410 are
left out, and HAN is not in that image. The LD2420, LD2412, TOFSense and
SEN0676 drivers are still in, so a radar or a UART level meter on the
Bridge occupies UART1 and the Samsung bus will not start. The OnOfre AC
image has none of those drivers.

## What to confirm on a given model

- Packets arrive with a valid CRC (no `crc` errors piling up).
- The indoor units' addresses (class 0x20) and the outdoor unit (0x10).
- Power (0x4000), mode (0x4001), fan (0x4006), set temperature (0x4201) and
  room temperature (0x4203) change as the remote changes them.
- With commands on, a change from the panel, MQTT or `POST /nasa/command`
  is followed by the unit's ack (`acked` in `/nasa/state`).
