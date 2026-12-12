#pragma once
#include "Arduino.h"
#define WL_CONNECTED 3
#define WL_DISCONNECTED 6
#define WIFI_STA 1
#define WIFI_AP 2
#define WIFI_AP_STA 3
#define WIFI_OFF 0
typedef int wl_status_t;
typedef int WiFiMode_t;
class WiFiClient : public Stream
{
public:
  size_t write(uint8_t) override { return 0; }
  using Print::write;
  int connect(const char *, uint16_t) { return 0; }
  void stop() {}
  uint8_t connected() { return 0; }
  void setTimeout(unsigned long) {}
};
class HostWiFi
{
public:
  IPAddress localIP() { return IPAddress(192, 168, 1, 50); }
  IPAddress subnetMask() { return IPAddress(255, 255, 255, 0); }
  IPAddress gatewayIP() { return IPAddress(192, 168, 1, 1); }
  IPAddress dnsIP(int = 0) { return IPAddress(192, 168, 1, 1); }
  IPAddress softAPIP() { return IPAddress(192, 168, 4, 1); }
  String macAddress() { return String("AA:BB:CC:DD:EE:FF"); }
  String softAPmacAddress() { return String("AA:BB:CC:DD:EE:FE"); }
  String SSID() { return String("golden-ssid"); }
  String SSID(int) { return String("net"); }
  String hostname() { return String("onofre"); }
  int32_t RSSI() { return -61; }
  int32_t RSSI(int) { return -70; }
  int32_t channel() { return 6; }
  wl_status_t status() { return WL_CONNECTED; }
  bool isConnected() { return true; }
  WiFiMode_t getMode() { return WIFI_STA; }
  bool mode(WiFiMode_t) { return true; }
  int scanComplete() { return -2; }
  int scanNetworks(bool = false, bool = false) { return 0; }
  void scanDelete() {}
  uint8_t encryptionType(int) { return 0; }
  bool disconnect(bool = false) { return true; }
  bool softAPdisconnect(bool = false) { return true; }
  bool hostname(const char *) { return true; }
  void persistent(bool) {}
  void setAutoReconnect(bool) {}
  void setSleepMode(int) {}
  void setOutputPower(float) {}
};
extern HostWiFi WiFi;
