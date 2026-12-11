#pragma once
#include "ESP8266WiFi.h"
class WiFiUDP
{
public:
  uint8_t beginMulticast(IPAddress, IPAddress, uint16_t) { return 0; }
  uint8_t begin(uint16_t) { return 0; }
  void stop() {}
  int parsePacket() { return 0; }
  int read(uint8_t *, size_t) { return 0; }
  int beginPacket(IPAddress, uint16_t) { return 0; }
  int beginPacketMulticast(IPAddress, uint16_t, IPAddress) { return 0; }
  size_t write(const uint8_t *, size_t) { return 0; }
  int endPacket() { return 0; }
};
