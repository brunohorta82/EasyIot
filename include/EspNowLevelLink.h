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
// Both ends have to be on the same Wi-Fi channel. A sender joined to Wi-Fi
// broadcasts on its access point's channel and says which one in the packet;
// a display off the network steps through the channels until it hears it.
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

// The display firmware reads exactly these 38 bytes: never change the layout
// without bumping kLevelLinkVersion on both ends.
static_assert(sizeof(EspNowLevelPacket) == 38, "EspNowLevelPacket is a wire format");

using LevelPacketHandler = void (*)(const uint8_t *mac, const EspNowLevelPacket &pkt, int8_t rssi);

// Brings ESP-NOW up once; safe to call again. False while the radio is not ready.
bool levelLinkBegin();
// Called from the Wi-Fi task: copy what is needed and return.
void levelLinkOnPacket(LevelPacketHandler handler);
bool levelLinkBroadcast(const EspNowLevelPacket &pkt);
// One rangefinder reading, broadcast for a display in range. A value whose
// flag is false is sent as 0 and the display ignores it. Stamps magic, version,
// a running sequence number and the channel the radio is on now. Returns what
// esp_now_send() returned, which for a broadcast says nothing about delivery.
bool levelLinkSendReading(const char *name, bool hasDistance, float distanceCm,
                          bool hasLevel, float levelPct, EspNowLevelPacket *sent = nullptr);
void levelLinkFormatMac(const uint8_t *mac, char *out, size_t outLen);
bool levelLinkParseMac(const char *str, uint8_t *outMac);

#endif
