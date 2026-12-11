#pragma once
#include "Arduino.h"

struct HostWiFi
{
  IPAddress localIP() const { return IPAddress(); }
};
static HostWiFi WiFi;
