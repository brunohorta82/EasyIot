#pragma once
#include "Arduino.h"
class TwoWire : public Stream
{
public:
  bool begin() { return true; }
  bool begin(int, int) { return true; }
  void setClock(uint32_t) {}
  void beginTransmission(uint8_t) {}
  uint8_t endTransmission(bool = true) { return 2; }
  template <typename A, typename B> uint8_t requestFrom(A, B) { return 0; }
  template <typename A, typename B, typename C> uint8_t requestFrom(A, B, C) { return 0; }
  size_t write(uint8_t) override { return 1; }
  using Print::write;
  int available() override { return 0; }
  int read() override { return -1; }
};
extern TwoWire Wire;
