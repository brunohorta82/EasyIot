#include "EspNowLevelLink.h"
#if defined(ESP32) && (defined(LEVEL_DISPLAY) || defined(LEVEL_ESPNOW_TX))

// ESP-NOW takes one receive callback for the whole firmware, and the boiler link
// registers its own. The two are never built into the same image today (the
// boiler is classic ESP32, this is the C6); if that changes they need a shared
// dispatcher, and this stops the build rather than letting one silently win.
#ifdef BOILER_SUPPORT
#error "EspNowLevelLink and the boiler's ESP-NOW link cannot share an image yet"
#endif

#include <WiFi.h>
#include <esp_idf_version.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <stdio.h>
#include <string.h>

namespace
{
bool ready = false;
LevelPacketHandler handler = nullptr;
const uint8_t kBroadcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
wifi_interface_t peerIf = WIFI_IF_STA;
uint16_t sendSeq = 0;

// Arduino 3.x (IDF 5) hands over the sender and the signal strength; 2.x only
// the sender's address, so there the strength is reported as 0, "unknown".
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    if (info == nullptr)
        return;
    const uint8_t *mac = info->src_addr;
    const int8_t rssi = info->rx_ctrl != nullptr ? static_cast<int8_t>(info->rx_ctrl->rssi) : 0;
#else
void onRecv(const uint8_t *mac, const uint8_t *data, int len)
{
    const int8_t rssi = 0;
#endif
    if (mac == nullptr || data == nullptr || handler == nullptr)
        return;
    if (len != static_cast<int>(sizeof(EspNowLevelPacket)))
        return;
    EspNowLevelPacket pkt;
    memcpy(&pkt, data, sizeof(pkt));
    if (pkt.magic != kLevelLinkMagic || pkt.version != kLevelLinkVersion ||
        pkt.msgType != kLevelLinkMsgTelemetry)
        return;
    pkt.name[sizeof(pkt.name) - 1] = '\0';
    handler(mac, pkt, rssi);
}
} // namespace

bool levelLinkBegin()
{
    if (ready)
        return true;
    // esp_now_init() fails until the Wi-Fi driver is started, and starting it is
    // the Wi-Fi code's business, not ours: wait for it rather than force a mode.
    if (WiFi.getMode() == WIFI_OFF)
        return false;
    if (esp_now_init() != ESP_OK)
        return false;
    esp_now_register_recv_cb(onRecv);
    ready = true;
    return true;
}

void levelLinkOnPacket(LevelPacketHandler h)
{
    handler = h;
}

bool levelLinkBroadcast(const EspNowLevelPacket &pkt)
{
    if (!levelLinkBegin())
        return false;
    // The interface follows the Wi-Fi mode, which changes at run time (set-up
    // access point at boot, station once joined), so the peer is kept in step.
    const wifi_interface_t ifidx = (WiFi.getMode() == WIFI_AP) ? WIFI_IF_AP : WIFI_IF_STA;
    esp_now_peer_info_t peer;
    memset(&peer, 0, sizeof(peer));
    memcpy(peer.peer_addr, kBroadcast, 6);
    peer.channel = 0; // whatever channel the radio is on
    peer.ifidx = ifidx;
    peer.encrypt = false;
    if (!esp_now_is_peer_exist(kBroadcast))
    {
        if (esp_now_add_peer(&peer) != ESP_OK)
            return false;
        peerIf = ifidx;
    }
    else if (peerIf != ifidx)
    {
        if (esp_now_mod_peer(&peer) != ESP_OK)
            return false;
        peerIf = ifidx;
    }
    return esp_now_send(kBroadcast, reinterpret_cast<const uint8_t *>(&pkt), sizeof(pkt)) == ESP_OK;
}

bool levelLinkSendReading(const char *name, bool hasDistance, float distanceCm,
                          bool hasLevel, float levelPct, EspNowLevelPacket *sent)
{
    EspNowLevelPacket pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.magic = kLevelLinkMagic;
    pkt.version = kLevelLinkVersion;
    pkt.msgType = kLevelLinkMsgTelemetry;
    if (hasDistance)
    {
        pkt.flags |= kLevelFlagHasDistance;
        pkt.distanceCm = distanceCm;
    }
    if (hasLevel)
    {
        pkt.flags |= kLevelFlagHasLevel;
        pkt.levelPct = levelPct;
    }
    pkt.seq = sendSeq++;
    strlcpy(pkt.name, name != nullptr ? name : "", sizeof(pkt.name));
    // Joined to Wi-Fi this is the access point's channel. Neighbouring channels
    // overlap, so a display can hear us one channel off; telling it where we
    // are lets it tune to the right one.
    pkt.channel = static_cast<uint8_t>(WiFi.channel());
    if (sent != nullptr)
        *sent = pkt;
    return levelLinkBroadcast(pkt);
}

void levelLinkFormatMac(const uint8_t *mac, char *out, size_t outLen)
{
    if (out == nullptr || outLen < 18)
        return;
    if (mac == nullptr)
    {
        strlcpy(out, "00:00:00:00:00:00", outLen);
        return;
    }
    snprintf(out, outLen, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

bool levelLinkParseMac(const char *str, uint8_t *outMac)
{
    if (str == nullptr || outMac == nullptr)
        return false;
    unsigned int b[6] = {0};
    if (sscanf(str, "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6)
        return false;
    for (int i = 0; i < 6; i++)
    {
        if (b[i] > 255u)
            return false;
        outMac[i] = static_cast<uint8_t>(b[i]);
    }
    return true;
}

#endif
