#pragma once
// What each GPIO can do and what to watch out for, per chip, for GET /api/pins
// (the panel's «Pinos» board). From the Espressif datasheets (ESP32, ESP32-C3,
// ESP32-C6, ESP8266EX): ADC channels, touch, DAC, strapping, SPI flash, UART0,
// USB and JTAG. Which pins a build OFFERS stays in Constants.h (DefaultPins);
// this only describes them. Header-only so tools/test_pin_caps.cpp checks the
// tables on the host.
#include <stdint.h>

namespace pincaps
{
enum Flag : uint8_t
{
  STRAP = 1,
  FLASH = 2,
  UART = 4,
  USB = 8,
  JTAG = 16,
};

enum class Target : uint8_t
{
  ESP32,
  ESP32C3,
  ESP32C6,
  ESP8266,
};

struct Caps
{
  int8_t adc1 = -1;
  int8_t adc2 = -1;
  int8_t touch = -1;
  int8_t dac = -1;
  bool pwm = true;
  uint8_t flags = 0;
  const char *pad = nullptr; // board silkscreen label, when the board is known
};

inline int8_t indexIn(const uint8_t *list, uint8_t count, unsigned gpio)
{
  for (uint8_t i = 0; i < count; i++)
    if (list[i] == gpio)
      return static_cast<int8_t>(i);
  return -1;
}

inline Caps describe(Target target, unsigned gpio, bool xiaoC3Pads = false)
{
  Caps c;
  switch (target)
  {
  case Target::ESP32:
  {
    static const uint8_t adc1[] = {36, 37, 38, 39, 32, 33, 34, 35};
    static const uint8_t adc2[] = {4, 0, 2, 15, 13, 12, 14, 27, 25, 26};
    static const uint8_t touch[] = {4, 0, 2, 15, 13, 12, 14, 27, 33, 32};
    c.adc1 = indexIn(adc1, sizeof(adc1), gpio);
    c.adc2 = indexIn(adc2, sizeof(adc2), gpio);
    c.touch = indexIn(touch, sizeof(touch), gpio);
    if (gpio == 25 || gpio == 26)
      c.dac = static_cast<int8_t>(gpio - 24);
    c.pwm = gpio < 34;
    if (gpio == 0 || gpio == 2 || gpio == 5 || gpio == 12 || gpio == 15)
      c.flags |= STRAP;
    if (gpio >= 6 && gpio <= 11)
      c.flags |= FLASH;
    if (gpio == 1 || gpio == 3)
      c.flags |= UART;
    if (gpio >= 12 && gpio <= 15)
      c.flags |= JTAG;
    break;
  }
  case Target::ESP32C3:
  {
    if (gpio <= 4)
      c.adc1 = static_cast<int8_t>(gpio);
    if (gpio == 5)
      c.adc2 = 0;
    if (gpio == 2 || gpio == 8 || gpio == 9)
      c.flags |= STRAP;
    if (gpio >= 12 && gpio <= 17)
      c.flags |= FLASH;
    if (gpio == 18 || gpio == 19)
      c.flags |= USB;
    if (gpio == 20 || gpio == 21)
      c.flags |= UART;
    if (gpio >= 4 && gpio <= 7)
      c.flags |= JTAG;
    if (xiaoC3Pads)
    {
      static const uint8_t pads[] = {2, 3, 4, 5, 6, 7, 21, 20, 8, 9, 10};
      static const char *const names[] = {"D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7", "D8", "D9", "D10"};
      const int8_t i = indexIn(pads, sizeof(pads), gpio);
      if (i >= 0)
        c.pad = names[i];
    }
    break;
  }
  case Target::ESP32C6:
  {
    if (gpio <= 6)
      c.adc1 = static_cast<int8_t>(gpio);
    if (gpio == 4 || gpio == 5 || gpio == 8 || gpio == 9 || gpio == 15)
      c.flags |= STRAP;
    if (gpio >= 24 && gpio <= 30)
      c.flags |= FLASH;
    if (gpio == 12 || gpio == 13)
      c.flags |= USB;
    if (gpio == 16 || gpio == 17)
      c.flags |= UART;
    if (gpio >= 4 && gpio <= 7)
      c.flags |= JTAG;
    break;
  }
  case Target::ESP8266:
  {
    c.pwm = gpio != 16;
    if (gpio == 0 || gpio == 2 || gpio == 15)
      c.flags |= STRAP;
    if (gpio >= 6 && gpio <= 11)
      c.flags |= FLASH;
    if (gpio == 1 || gpio == 3)
      c.flags |= UART;
    // NodeMCU / Wemos D1 mini silkscreen.
    static const uint8_t pads[] = {16, 5, 4, 0, 2, 14, 12, 13, 15, 3, 1};
    static const char *const names[] = {"D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7", "D8", "RX", "TX"};
    const int8_t i = indexIn(pads, sizeof(pads), gpio);
    if (i >= 0)
      c.pad = names[i];
    break;
  }
  }
  return c;
}
} // namespace pincaps
