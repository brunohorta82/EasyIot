#ifdef UNIT_C6L
#include <Arduino.h>
#include <Wire.h>
#include "UnitC6L.h"

namespace
{
struct ArduinoHal
{
  void pinOutput(uint8_t pin, bool high)
  {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, high ? HIGH : LOW);
  }
  void pinInput(uint8_t pin, unitc6l::Pull pull)
  {
    pinMode(pin, pull == unitc6l::Pull::Down ? INPUT_PULLDOWN : INPUT);
  }
  bool pinRead(uint8_t pin) { return digitalRead(pin) == HIGH; }
  void delayMs(uint16_t ms) { delay(ms); }
  bool expanderRead(uint8_t reg, uint8_t &value)
  {
    Wire.beginTransmission(unitc6l::EXPANDER_ADDRESS);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0)
      return false;
    if (Wire.requestFrom(static_cast<uint8_t>(unitc6l::EXPANDER_ADDRESS), static_cast<uint8_t>(1)) != 1)
      return false;
    value = static_cast<uint8_t>(Wire.read());
    return true;
  }
  bool expanderWrite(uint8_t reg, uint8_t value)
  {
    Wire.beginTransmission(unitc6l::EXPANDER_ADDRESS);
    Wire.write(reg);
    Wire.write(value);
    return Wire.endTransmission() == 0;
  }
};
} // namespace

unitc6l::Parked unitc6l::parkAtBoot()
{
  // The expander sits on the board's internal bus (SDA 10, SCL 8); the Grove
  // port, where the sensors are, is another pair of pins (5/4). The C6 has one
  // I2C controller for both, so it is borrowed here and handed back: the
  // expander keeps its outputs latched, and Wire.begin() on the Grove pins
  // would otherwise be refused as "already started" and stay on these.
  Wire.begin(IO_EXPANDER_SDA, IO_EXPANDER_SCL, 100000);
  Wire.setTimeOut(50);
  ArduinoHal hal;
  const Parked parked = parkRadioAndDisplay(hal);
  Wire.end();
  return parked;
}
#endif
