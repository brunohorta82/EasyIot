#pragma once

#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

#if defined(ESP32) && defined(BOILER_SUPPORT)
constexpr uint32_t kEspNowPacketMagic = 0x45494F54UL; // 'EIOT'
constexpr uint8_t kEspNowPacketVersion = 1;
constexpr uint8_t kEspNowMsgRoomTelemetry = 1;
constexpr uint8_t kEspNowMsgBoilerAck = 2;

struct __attribute__((packed)) EspNowRoomPacket
{
    uint32_t magic;
    uint8_t version;
    uint8_t msgType;
    float roomTemp;
    float humidity;
    float spRoom;
    uint8_t flags;
    int8_t rssiHint;
    uint16_t seq;
};

// Mode and schedule between thermostat and boiler (BRIEF §13.11 HEAT_SYNC). The
// owner sends it when anything changes and again every 10 s until the other side
// answers HEAT_ACK with the same seq; the follower keeps a read-only copy.
constexpr uint8_t kEspNowMsgHeatSync = 3;
constexpr uint8_t kEspNowMsgHeatAck = 4;
constexpr uint8_t kHeatOwnerThermostat = 0;
constexpr uint8_t kHeatOwnerBoiler = 1;

struct __attribute__((packed)) EspNowHeatSync
{
    uint32_t magic;
    uint8_t version;
    uint8_t msgType;
    uint16_t rev;       // schedule version (POST /schedule baseRev)
    uint16_t seq;       // state version: any change of mode, targets, owner or rev
    uint8_t owner;      // kHeatOwner*
    uint8_t mode;       // heating::Mode
    int16_t spMan;      // tenths of °C
    int16_t spAway;
    int16_t spFrost;
    uint32_t awayUntil; // Unix s, 0 = no date
    int16_t ov;         // override target, -1 none
    uint8_t ovSrc;      // heating::OvSrc as the owner sees it
    int16_t sp;         // target in force, -1 none (off)
    uint8_t sched[7 * (1 + 2 * 6)]; // per day: n, then n x (start / 15, tenths / 5)
};

struct __attribute__((packed)) EspNowHeatAck
{
    uint32_t magic;
    uint8_t version;
    uint8_t msgType;
    uint16_t seq;       // the HEAT_SYNC seq received
};

bool espNowEnsureInit(uint8_t preferredChannel);
bool espNowSendBytes(const uint8_t *destMac, uint8_t channel, const uint8_t *data, size_t len);
bool espNowSendPacket(const uint8_t *destMac, uint8_t channel, const EspNowRoomPacket &pkt);
// Before an over-the-air update: take ESP-NOW down so no send or receive
// callback runs in the Wi-Fi task while the image downloads or the board
// restarts. Nothing brings it back: the board restarts after an update.
void espNowShutdownForUpdate();
void espNowFormatMac(const uint8_t *mac, char *out, size_t outLen);
bool espNowParseMac(const char *str, uint8_t *outMac);
bool espNowIsBroadcast(const uint8_t *mac);

// Implemented by Boiler.cpp and RoomThermostat.cpp
void boilerOnEspNowPacket(const uint8_t *mac, const EspNowRoomPacket &pkt);
void thermostatOnEspNowAck(const uint8_t *mac, const EspNowRoomPacket &pkt);
void boilerOnHeatSync(const uint8_t *mac, const EspNowHeatSync &pkt);
void boilerOnHeatAck(const uint8_t *mac, uint16_t seq);
void thermostatOnHeatSync(const uint8_t *mac, const EspNowHeatSync &pkt);
void thermostatOnHeatAck(const uint8_t *mac, uint16_t seq);
#endif
