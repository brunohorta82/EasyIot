#pragma once
#include <stdint.h>

/**
 * M5Stack Unit C6L (Stamp C6LoRa: ESP32-C6 with 16 MB of flash, an SX1262 LoRa
 * radio, a 0.66" SSD1306 display and a PI4IOE5V6408 I/O expander).
 *
 * This build uses the board as a Wi-Fi water meter, so at boot the radio and
 * the display are parked: every line that reaches them is given a level, the
 * radio is reset and put into cold sleep, and it stays there. The display is
 * brought out of reset later by src/UnitC6LDisplay.cpp. The LoRa link itself
 * is not in this firmware.
 *
 * Why it needs code at all: the radio's reset, its antenna switch and its LNA
 * enable hang off the I/O expander, whose pins come up as inputs. Until they
 * are driven the radio is held by weak pulls only, and once out of reset an
 * SX1262 idles in STDBY_RC (about 0.6 mA) until it is told to sleep. The radio
 * and the display also share one SPI bus, so both chip selects have to be held
 * high or one of them reads the other's traffic.
 *
 * Pin map: docs.m5stack.com/en/unit/Unit_C6L (PinMap) and the board's entry in
 * M5Unified (expander at 0x43 on SCL 8 / SDA 10). Reset timing: the same page,
 * "SX_NRST low, hold 100 ms, then high". Expander registers: PI4IOE5V6408
 * datasheet, as used by M5Unified's PI4IOE5V6408_Class. SetSleep: SX1261/2
 * datasheet, 13.1.1 (opcode 0x84; a falling edge on NSS wakes the chip, which
 * is why the chip select is left driven high).
 *
 * The sequence is written against a small HAL so it runs on the host
 * (tools/test_unit_c6l.cpp); src/UnitC6L.cpp is the Arduino side.
 */
namespace unitc6l
{
// ESP32-C6 pins
constexpr uint8_t IO_LORA_SCK = 20;  // shared with the display
constexpr uint8_t IO_LORA_MOSI = 21; // shared with the display
constexpr uint8_t IO_LORA_MISO = 22;
constexpr uint8_t IO_LORA_CS = 23;
constexpr uint8_t IO_LORA_BUSY = 19;
constexpr uint8_t IO_LORA_IRQ = 7; // SX1262 DIO1
constexpr uint8_t IO_OLED_CS = 6;
constexpr uint8_t IO_OLED_DC = 18;
constexpr uint8_t IO_OLED_RST = 15;
constexpr uint8_t IO_BUZZER = 11;
constexpr uint8_t IO_RGB_LED = 2; // WS2812 data
constexpr uint8_t IO_EXPANDER_SDA = 10;
constexpr uint8_t IO_EXPANDER_SCL = 8;
constexpr uint8_t IO_EXPANDER_INT = 3;
constexpr uint8_t IO_GROVE_SDA = 5; // yellow
constexpr uint8_t IO_GROVE_SCL = 4; // white

// PI4IOE5V6408
constexpr uint8_t EXPANDER_ADDRESS = 0x43;
constexpr uint8_t REG_DEVICE_ID = 0x01;
constexpr uint8_t REG_DIRECTION = 0x03;   // 1 = output
constexpr uint8_t REG_OUTPUT = 0x05;      // 1 = high
constexpr uint8_t REG_HIGH_Z = 0x07;      // 1 = output stage off (power-on: 0xFF)
constexpr uint8_t EXP_BUTTON = 1u << 0;   // SYS_KEY1, left as the input it powers up as
constexpr uint8_t EXP_LNA_EN = 1u << 5;   // high = LNA powered
constexpr uint8_t EXP_ANT_SW = 1u << 6;   // high = antenna switch powered
constexpr uint8_t EXP_LORA_NRST = 1u << 7; // low = radio held in reset
constexpr uint8_t EXP_RADIO_LINES = EXP_LNA_EN | EXP_ANT_SW | EXP_LORA_NRST;

// SX1262
constexpr uint8_t SX126X_SET_SLEEP = 0x84;
constexpr uint8_t SX126X_SLEEP_COLD = 0x00; // no retention, no RTC wake-up
constexpr uint16_t RESET_LOW_MS = 100;
constexpr uint16_t BUSY_TIMEOUT_MS = 50; // the datasheet's worst case after reset is 3.5 ms

enum class Pull : uint8_t
{
  None,
  Down
};

enum class Parked : uint8_t
{
  // Reset, then SetSleep: the radio draws its sleep current and its lines are quiet.
  Asleep,
  // The radio never lowered BUSY after its reset, so it is held in reset instead.
  HeldInReset,
  // The expander did not answer. Nothing was changed on its side: its pins
  // stay inputs, as they power up.
  NoExpander
};

/**
 * Hal must provide:
 *   void pinOutput(uint8_t pin, bool high);
 *   void pinInput(uint8_t pin, Pull pull);
 *   bool pinRead(uint8_t pin);
 *   void delayMs(uint16_t ms);
 *   bool expanderRead(uint8_t reg, uint8_t &value);
 *   bool expanderWrite(uint8_t reg, uint8_t value);
 */
template <typename Hal>
void spiWrite(Hal &hal, uint8_t value)
{
  // Mode 0, most significant bit first, as the SX1262 expects. Sixteen clock
  // edges once per boot do not justify claiming the SPI peripheral.
  for (int bit = 7; bit >= 0; bit--)
  {
    hal.pinOutput(IO_LORA_MOSI, ((value >> bit) & 1u) != 0);
    hal.pinOutput(IO_LORA_SCK, true);
    hal.pinOutput(IO_LORA_SCK, false);
  }
}

template <typename Hal>
Parked parkRadioAndDisplay(Hal &hal)
{
  // Both devices on the shared bus deselected before anything moves on it.
  hal.pinOutput(IO_LORA_CS, true);
  hal.pinOutput(IO_OLED_CS, true);
  hal.pinOutput(IO_LORA_SCK, false);
  hal.pinOutput(IO_LORA_MOSI, false);
  // The display stays in reset (panel off), its data/command line low, until
  // src/UnitC6LDisplay.cpp brings it up.
  hal.pinOutput(IO_OLED_RST, false);
  hal.pinOutput(IO_OLED_DC, false);
  hal.pinOutput(IO_BUZZER, false);
  // Lines the radio drives, or stops driving once it sleeps.
  hal.pinInput(IO_LORA_BUSY, Pull::None);
  hal.pinInput(IO_LORA_MISO, Pull::Down);
  hal.pinInput(IO_LORA_IRQ, Pull::Down);

  uint8_t id = 0;
  if (!hal.expanderRead(REG_DEVICE_ID, id) || id == 0)
    return Parked::NoExpander;

  // Levels first, then the output stage, then the direction: the three radio
  // lines go from "input" straight to "driven low" with no step in between.
  // Reset asserted, LNA and antenna switch unpowered.
  if (!hal.expanderWrite(REG_OUTPUT, 0x00) ||
      !hal.expanderWrite(REG_HIGH_Z, static_cast<uint8_t>(~EXP_RADIO_LINES)) ||
      !hal.expanderWrite(REG_DIRECTION, EXP_RADIO_LINES))
    return Parked::NoExpander;
  hal.delayMs(RESET_LOW_MS);
  if (!hal.expanderWrite(REG_OUTPUT, EXP_LORA_NRST))
    return Parked::NoExpander;

  // Out of reset the radio calibrates and then lowers BUSY; only then does it
  // take a command.
  uint16_t waited = 0;
  while (hal.pinRead(IO_LORA_BUSY))
  {
    if (waited >= BUSY_TIMEOUT_MS)
    {
      hal.expanderWrite(REG_OUTPUT, 0x00);
      return Parked::HeldInReset;
    }
    hal.delayMs(1);
    waited++;
  }

  hal.pinOutput(IO_LORA_CS, false);
  spiWrite(hal, SX126X_SET_SLEEP);
  spiWrite(hal, SX126X_SLEEP_COLD);
  // The rising edge is what sends the radio to sleep. From here on the chip
  // select must not fall again: a falling edge wakes it.
  hal.pinOutput(IO_LORA_CS, true);
  return Parked::Asleep;
}

#if defined(UNIT_C6L) && !defined(UNIT_C6L_HOST_TEST)
/** Arduino side: parks the radio and holds the display in reset. Call once, before Wire is
 *  started on the Grove port. */
Parked parkAtBoot();
#endif
} // namespace unitc6l
