// Host stand-in for the parts of the Arduino core esp-knx-ip.cpp touches, so
// tools/test_knx_bindings.py can build the real library on the host.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <string>

#define F(text) (text)

class String
{
public:
  String() {}
  String(const char *text) : value(text ? text : "") {}
  const char *c_str() const { return value.c_str(); }
  unsigned int length() const { return (unsigned int)value.size(); }

private:
  std::string value;
};

class IPAddress
{
public:
  IPAddress() {}
  IPAddress(uint8_t, uint8_t, uint8_t, uint8_t) {}
};
