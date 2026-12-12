#pragma once
#include "Arduino.h"
#define SWSERIAL_8N1 0
#define SWSERIAL_8N2 1
#define SWSERIAL_8E1 2
typedef int EspSoftwareSerialConfig;
namespace EspSoftwareSerial { typedef int Config; }
class SoftwareSerial : public Stream
{
public:
  SoftwareSerial() {}
  template <typename... A> SoftwareSerial(A...) {}
  template <typename... A> void begin(A...) {}
  void end() {}
  size_t write(uint8_t) override { return 1; }
  using Print::write;
  bool isListening() { return true; }
  bool listen() { return true; }
  void enableIntTx(bool) {}
  operator bool() const { return true; }
};
