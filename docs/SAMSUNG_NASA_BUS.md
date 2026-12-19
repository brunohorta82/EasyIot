# Samsung NASA bus listener (OnOfre Bridge)

First step towards controlling Samsung air conditioners from OnOfre: listen to
the indoor/outdoor bus (F1/F2) and confirm, on a given model, that it speaks
NASA and which addresses and messages the units use. **It only reads.**

## Boards

- **OnOfre Bridge** (ESP32-C6): the listener is in its image, off until configured.
- **OnOfre AC** (`ESP32_ATOM_AC_RELEASE`, OTA variant `ESP32-ATOM-AC`): an
  M5Stack ATOM Lite on an ATOM Tail485. The image has only the base and the
  listener. On this pair use `{"enabled": true, "rx": 32, "idle": 26}`: the
  Tail485's RXD is GPIO32 and its TXD GPIO26 (held high). The Tail485 takes
  9-24 V on its `12V`/`GND` terminals and powers the ATOM, or use USB-C.

## Wiring

- An RS485 transceiver between the bus and the Bridge, e.g. M5Stack ATOM Tail485
  (auto-direction). **A to F1, B to F2**, on one indoor unit (one listener sees
  every indoor unit of a multi-split).
- Switch the circuit breaker off first: the F1/F2 terminals sit next to 230 V.
- Transceiver RO/RX out to a Bridge GPIO (`rx`).
- Transceiver DI/TX in to another GPIO (`idle`), which the firmware only ever
  holds **high**, so an auto-direction transceiver stays in receive. If the
  transceiver has its own pull-up on DI, `idle` can stay unset.
- Common ground between the transceiver and the Bridge.

Free GPIOs on the ESP32-C6: 0-7, 10, 11, 14, 15, 18-23 (8/9 strap the boot,
12/13 are the USB, 16/17 the console UART).

## Use

```
POST /nasa/config   {"enabled": true, "rx": 4, "idle": 5}
GET  /nasa/state
```

`/nasa/state` gives the line (9600 8E1), bytes and packets counted, parse
errors by kind, the units seen (address `class.channel.address`, with a hint
such as «interior» or «exterior»), the latest value of every message per unit
(with a hint for the few numbers other projects name) and the last 20 packets.

The UART has no TX pin; if the core ever attached one, the listener gives the
UART back and says so. It does not start when another function already holds
UART1 (HAN, PZEM, radar).

## What to confirm before building control

- Packets arrive with a valid CRC (no `crc` errors piling up).
- The indoor units' addresses (class 0x20) and the outdoor unit (0x10).
- Power (0x4000), mode (0x4001), fan (0x4006), set temperature (0x4201) and
  room temperature (0x4203) change as the remote changes them.
