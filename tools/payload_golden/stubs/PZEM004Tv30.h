#pragma once
#include "Arduino.h"
#define PZEM_DEFAULT_ADDR 0xF8
class PZEM004Tv30
{
public:
  template <typename... A> PZEM004Tv30(A...) {}
  float voltage() { return NAN; }
  float current() { return NAN; }
  float power() { return NAN; }
  float energy() { return NAN; }
  float frequency() { return NAN; }
  float pf() { return NAN; }
  bool resetEnergy() { return false; }
  uint8_t readAddress(bool = false) { return 0; }
  uint8_t getAddress() { return 0; }
  bool setAddress(uint8_t) { return false; }
};
