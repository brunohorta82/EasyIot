#pragma once
#include "Arduino.h"
#define BTN_DEFAULT_PIN 255
class Button2;
typedef void (*CallbackFunction)(Button2 &);
class Button2
{
public:
  Button2() {}
  Button2(uint8_t pin, uint8_t = INPUT_PULLUP, bool = true) : pin(pin) {}
  void begin(uint8_t p, uint8_t = INPUT_PULLUP, bool = true) { pin = p; }
  void setID(int i) { id = i; }
  int getID() const { return id; }
  uint8_t getPin() const { return pin; }
  void loop() {}
  bool isPressed() const { return false; }
  bool wasPressed() const { return false; }
  unsigned int wasPressedFor() const { return 0; }
  void setDebounceTime(unsigned int) {}
  void setLongClickTime(unsigned int) {}
  void setDoubleClickTime(unsigned int) {}
  void setPressedHandler(CallbackFunction) {}
  void setReleasedHandler(CallbackFunction) {}
  void setChangedHandler(CallbackFunction) {}
  void setTapHandler(CallbackFunction) {}
  void setClickHandler(CallbackFunction) {}
  void setDoubleClickHandler(CallbackFunction) {}
  void setTripleClickHandler(CallbackFunction) {}
  void setLongClickHandler(CallbackFunction) {}
  void setLongClickDetectedHandler(CallbackFunction) {}
  void setLongClickDetectedRetriggerable(bool) {}

private:
  uint8_t pin = BTN_DEFAULT_PIN;
  int id = 0;
};
