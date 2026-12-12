// A UDP socket that hands the library one telegram the test queued.
#pragma once
#include "Arduino.h"

struct HostTelegram
{
  uint8_t bytes[64];
  int length = 0;
};
extern HostTelegram hostTelegram;

class WiFiUDP
{
public:
  uint8_t beginMulticast(IPAddress, IPAddress, uint16_t) { return 1; }
  void stop() {}
  int parsePacket() { return hostTelegram.length; }
  int read(uint8_t *buffer, size_t size)
  {
    memcpy(buffer, hostTelegram.bytes, size);
    hostTelegram.length = 0;
    return (int)size;
  }
};
