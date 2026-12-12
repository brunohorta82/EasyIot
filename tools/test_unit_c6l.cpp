// Host test for include/UnitC6L.h: parking the M5Stack Unit C6L's LoRa radio
// and display at boot, against a simulated PI4IOE5V6408 expander and SX1262.
//
// The radio model follows the parts of the SX1261/2 datasheet the sequence
// relies on: NRST low resets it, BUSY is high while it starts and low once it
// takes commands, a command is the bytes clocked in (mode 0, MSB first) while
// NSS is low and it runs on the rising edge of NSS, and in sleep a falling
// edge on NSS wakes the chip up.
#define UNIT_C6L_HOST_TEST
#include "UnitC6L.h"
#include <cstdio>
#include <map>
#include <vector>

using namespace unitc6l;

namespace
{
int failures = 0;

void expect(bool condition, const char *what)
{
  if (!condition)
  {
    std::printf("FAIL: %s\n", what);
    failures++;
  }
}

struct Board
{
  // --- knobs
  bool expanderPresent = true;
  int failWriteNumber = 0;    // 1-based index of the expander write that fails
  bool radioBusyStuck = false;
  uint16_t radioStartMs = 4;  // BUSY high for this long after reset

  // --- expander, power-on values
  std::map<uint8_t, uint8_t> reg{{REG_DEVICE_ID, 0xA2}, {REG_DIRECTION, 0x00}, {REG_OUTPUT, 0x00}, {REG_HIGH_Z, 0xFF}};
  int writes = 0;

  // --- ESP pins
  struct Pin
  {
    bool configured = false;
    bool output = false;
    bool high = false;
    Pull pull = Pull::None;
  };
  std::map<uint8_t, Pin> pins;

  // --- time and radio
  uint32_t now = 0;
  bool radioInReset = true;
  bool radioAsleep = false;
  bool radioWokenFromSleep = false;
  uint32_t radioReleasedAt = 0;
  uint32_t resetAssertedAt = 0;
  uint32_t longestResetMs = 0;
  bool resetWasDriven = false;
  std::vector<uint8_t> frame;
  std::vector<std::vector<uint8_t>> commands;
  uint8_t shift = 0;
  int bits = 0;
  bool sckWhileOledSelected = false;
  bool lnaEverPowered = false;
  bool antEverPowered = false;
  int clockEdges = 0;

  bool driven(uint8_t bit) const
  {
    return (reg.at(REG_DIRECTION) & bit) && !(reg.at(REG_HIGH_Z) & bit);
  }
  bool drivenHigh(uint8_t bit) const { return driven(bit) && (reg.at(REG_OUTPUT) & bit); }

  void expanderChanged()
  {
    if (drivenHigh(EXP_LNA_EN))
      lnaEverPowered = true;
    if (drivenHigh(EXP_ANT_SW))
      antEverPowered = true;
    const bool resetDrivenLow = driven(EXP_LORA_NRST) && !(reg.at(REG_OUTPUT) & EXP_LORA_NRST);
    if (resetDrivenLow && !resetWasDriven)
    {
      resetWasDriven = true;
      resetAssertedAt = now;
      radioInReset = true;
      radioAsleep = false;
    }
    else if (resetDrivenLow)
    {
      if (!radioInReset)
        resetAssertedAt = now;
      radioInReset = true;
      radioAsleep = false;
    }
    else if (drivenHigh(EXP_LORA_NRST) && radioInReset)
    {
      if (now - resetAssertedAt > longestResetMs)
        longestResetMs = now - resetAssertedAt;
      radioInReset = false;
      radioReleasedAt = now;
    }
  }

  // --- HAL
  void pinOutput(uint8_t pin, bool high)
  {
    Pin &p = pins[pin];
    const bool wasHigh = p.high;
    const bool wasOutput = p.output;
    p.configured = true;
    p.output = true;
    p.high = high;
    if (pin == IO_LORA_CS && wasOutput)
    {
      if (wasHigh && !high)
      {
        if (radioAsleep)
        {
          radioAsleep = false;
          radioWokenFromSleep = true;
        }
        frame.clear();
        bits = 0;
      }
      else if (!wasHigh && high)
      {
        commands.push_back(frame);
        if (!radioInReset && frame.size() == 2 && frame[0] == SX126X_SET_SLEEP)
          radioAsleep = true;
      }
    }
    if (pin == IO_LORA_SCK && wasOutput && !wasHigh && high)
    {
      clockEdges++;
      if (pins[IO_OLED_CS].output && !pins[IO_OLED_CS].high)
        sckWhileOledSelected = true;
      if (pins[IO_LORA_CS].output && !pins[IO_LORA_CS].high)
      {
        shift = static_cast<uint8_t>((shift << 1) | (pins[IO_LORA_MOSI].high ? 1 : 0));
        if (++bits == 8)
        {
          frame.push_back(shift);
          bits = 0;
        }
      }
    }
  }
  void pinInput(uint8_t pin, Pull pull)
  {
    Pin &p = pins[pin];
    p.configured = true;
    p.output = false;
    p.pull = pull;
  }
  bool pinRead(uint8_t pin)
  {
    if (pin != IO_LORA_BUSY)
      return false;
    if (radioInReset || radioAsleep || radioBusyStuck)
      return true;
    return now - radioReleasedAt < radioStartMs;
  }
  void delayMs(uint16_t ms) { now += ms; }
  bool expanderRead(uint8_t r, uint8_t &value)
  {
    if (!expanderPresent)
      return false;
    value = reg[r];
    return true;
  }
  bool expanderWrite(uint8_t r, uint8_t value)
  {
    if (!expanderPresent)
      return false;
    if (++writes == failWriteNumber)
      return false;
    reg[r] = value;
    expanderChanged();
    return true;
  }
};

void quietLines(Board &board, const char *when)
{
  char what[96];
  auto check = [&](bool ok, const char *line) {
    std::snprintf(what, sizeof(what), "%s: %s", when, line);
    expect(ok, what);
  };
  check(board.pins[IO_LORA_CS].output && board.pins[IO_LORA_CS].high, "radio chip select driven high");
  check(board.pins[IO_OLED_CS].output && board.pins[IO_OLED_CS].high, "display chip select driven high");
  check(board.pins[IO_OLED_RST].output && !board.pins[IO_OLED_RST].high, "display held in reset");
  check(board.pins[IO_OLED_DC].output && !board.pins[IO_OLED_DC].high, "display D/C low");
  check(board.pins[IO_BUZZER].output && !board.pins[IO_BUZZER].high, "buzzer low");
  check(board.pins[IO_LORA_SCK].output && !board.pins[IO_LORA_SCK].high, "clock idles low");
  check(board.pins[IO_LORA_MOSI].output && !board.pins[IO_LORA_MOSI].high, "MOSI idles low");
  check(!board.pins[IO_LORA_MISO].output && board.pins[IO_LORA_MISO].pull == Pull::Down, "MISO input, pulled down");
  check(!board.pins[IO_LORA_IRQ].output && board.pins[IO_LORA_IRQ].pull == Pull::Down, "DIO1 input, pulled down");
  check(!board.pins[IO_LORA_BUSY].output, "BUSY input");
  check(!board.lnaEverPowered, "LNA never powered");
  check(!board.antEverPowered, "antenna switch never powered");
  check(!board.sckWhileOledSelected, "display never selected while the bus was clocked");
  // Pins that belong to the Grove port, the expander bus, the LED and USB are not touched.
  for (uint8_t pin : {IO_GROVE_SDA, IO_GROVE_SCL, IO_EXPANDER_SDA, IO_EXPANDER_SCL, IO_EXPANDER_INT,
                      IO_RGB_LED, static_cast<uint8_t>(12), static_cast<uint8_t>(13)})
    check(!board.pins[pin].configured, "a pin outside the radio and display was configured");
}

void testRadioGoesToSleep()
{
  Board board;
  expect(parkRadioAndDisplay(board) == Parked::Asleep, "asleep: result");
  quietLines(board, "asleep");
  expect(board.longestResetMs >= 100, "asleep: reset held low for at least 100 ms");
  expect(!board.radioInReset, "asleep: reset released");
  expect(board.radioAsleep, "asleep: radio is in sleep");
  expect(!board.radioWokenFromSleep, "asleep: chip select never fell again");
  expect(board.commands.size() == 1, "asleep: exactly one command");
  expect(board.commands.size() == 1 && board.commands[0] == std::vector<uint8_t>({0x84, 0x00}),
         "asleep: SetSleep, cold start");
  expect(board.clockEdges == 16, "asleep: sixteen clock edges");
  expect(board.reg[REG_DIRECTION] == 0xE0, "asleep: only P5-P7 are outputs");
  expect(board.reg[REG_HIGH_Z] == 0x1F, "asleep: only P5-P7 have their output stage on");
  expect(board.reg[REG_OUTPUT] == 0x80, "asleep: NRST high, LNA and antenna switch low");
  expect(board.now < 200, "asleep: bounded boot delay");
}

void testCommandWaitsForBusy()
{
  Board board;
  board.radioStartMs = 30;
  expect(parkRadioAndDisplay(board) == Parked::Asleep, "slow start: result");
  expect(board.now - board.radioReleasedAt >= 30, "slow start: waited for BUSY before the command");
  expect(board.radioAsleep, "slow start: radio is in sleep");
}

void testBusyStuck()
{
  Board board;
  board.radioBusyStuck = true;
  expect(parkRadioAndDisplay(board) == Parked::HeldInReset, "stuck: result");
  quietLines(board, "stuck");
  expect(board.radioInReset, "stuck: radio held in reset");
  expect(board.reg[REG_OUTPUT] == 0x00 && board.reg[REG_DIRECTION] == 0xE0, "stuck: NRST driven low");
  expect(board.commands.empty() && board.clockEdges == 0, "stuck: nothing sent to a radio that is not listening");
  expect(board.now <= 100u + BUSY_TIMEOUT_MS + 1u, "stuck: bounded wait");
}

void testNoExpander()
{
  Board board;
  board.expanderPresent = false;
  expect(parkRadioAndDisplay(board) == Parked::NoExpander, "no expander: result");
  quietLines(board, "no expander");
  expect(board.writes == 0 && board.clockEdges == 0, "no expander: nothing written, nothing clocked");
  expect(board.now == 0, "no expander: no delay");
}

void testExpanderFailsMidway()
{
  for (int failing = 1; failing <= 4; failing++)
  {
    Board board;
    board.failWriteNumber = failing;
    expect(parkRadioAndDisplay(board) == Parked::NoExpander, "write error: result");
    quietLines(board, "write error");
    expect(board.clockEdges == 0, "write error: nothing clocked");
  }
}

void testConstants()
{
  expect(EXPANDER_ADDRESS == 0x43, "expander address");
  expect(IO_GROVE_SDA == 5 && IO_GROVE_SCL == 4, "Grove pins");
  expect(IO_EXPANDER_SDA == 10 && IO_EXPANDER_SCL == 8, "expander bus pins");
  expect(IO_LORA_SCK == 20 && IO_LORA_MOSI == 21 && IO_LORA_MISO == 22 && IO_LORA_CS == 23 &&
             IO_LORA_BUSY == 19 && IO_LORA_IRQ == 7,
         "radio pins");
  expect(IO_OLED_CS == 6 && IO_OLED_DC == 18 && IO_OLED_RST == 15, "display pins");
  expect(EXP_LNA_EN == 0x20 && EXP_ANT_SW == 0x40 && EXP_LORA_NRST == 0x80 && EXP_BUTTON == 0x01, "expander lines");
}
} // namespace

int main()
{
  testRadioGoesToSleep();
  testCommandWaitsForBusy();
  testBusyStuck();
  testNoExpander();
  testExpanderFailsMidway();
  testConstants();
  if (failures == 0)
    std::printf("OK\n");
  return failures == 0 ? 0 : 1;
}
