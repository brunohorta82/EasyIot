#pragma once

#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

// A tank level sent from the board that measures it to a board that shows it,
// directly over ESP-NOW: no router, no broker and no cloud in between, so the
// reading keeps arriving when the internet is down.
//
// The sender broadcasts; it does not know or care who listens. A display takes
// the first sensor it hears as its own and ignores the rest (see LevelDisplay).
//
// Both ends have to be on the same Wi-Fi channel. Joined to the same access
// point they already are, which is the case this first version covers.
#if defined(ESP32) && (defined(LEVEL_DISPLAY) || defined(LEVEL_ESPNOW_TX))

// Same magic as the boiler link ('EIOT'); the message type tells them apart.
constexpr uint32_t kLevelLinkMagic = 0x45494F54UL;
constexpr uint8_t kLevelLinkVersion = 1;
constexpr uint8_t kLevelLinkMsgTelemetry = 3;

constexpr uint8_t kLevelFlagHasLevel = 0x01;    // levelPct is a real percentage
constexpr uint8_t kLevelFlagHasDistance = 0x02; // distanceCm is a real reading

struct __attribute__((packed)) EspNowLevelPacket
{
    uint32_t magic;
    uint8_t version;
    uint8_t msgType;
    uint8_t flags;
    uint8_t channel; // the Wi-Fi channel the sender is on, 0 if it does not know
    float levelPct;   // 0..100
    float distanceCm; // sensor to surface
    uint16_t seq;
    char name[20]; // the sensor's name in its own panel, NUL-terminated
};

using LevelPacketHandler = void (*)(const uint8_t *mac, const EspNowLevelPacket &pkt, int8_t rssi);

// Brings ESP-NOW up once; safe to call again. False while the radio is not ready.
bool levelLinkBegin();
// Called from the Wi-Fi task: copy what is needed and return.
void levelLinkOnPacket(LevelPacketHandler handler);
bool levelLinkBroadcast(const EspNowLevelPacket &pkt);
void levelLinkFormatMac(const uint8_t *mac, char *out, size_t outLen);
bool levelLinkParseMac(const char *str, uint8_t *outMac);

#endif
