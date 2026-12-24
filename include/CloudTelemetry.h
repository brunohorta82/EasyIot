#pragma once
// The periodic telemetry the board sends to the cloud next to its presence
// ("<user>/<chip>/telemetry", QoS 1, not retained), and the check that its
// broker acknowledgement comes back.
//
// Pure C++ (no Arduino headers) so tools/test_cloud_telemetry.cpp can run it on
// the host. CloudIO.cpp fills the sample from the hardware.
//
// The contract, shared with CloudIO (DeviceTelemetry on the server):
//   {"v":1,"up":19161,"rssi":-62,"ch":11,"ip":"10.1.0.36","heap":215344,
//    "heapMin":180220,"fw":"9.298","reset":"Software reset","features":0}
// A field whose value is unknown is left out, never sent as a placeholder.
// Nothing secret goes in it: no SSID, no password, no token.
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#ifdef ESP8266
// On the ESP8266 a string literal sits in RAM unless it is put in flash.
#include <pgmspace.h>
#define CLOUD_TELEMETRY_FMT(text) PSTR(text)
#define CLOUD_TELEMETRY_SNPRINTF snprintf_P
#else
#define CLOUD_TELEMETRY_FMT(text) (text)
#define CLOUD_TELEMETRY_SNPRINTF snprintf
#endif

namespace cloudtelemetry
{
  /** Schema version, so the server can tell a newer layout from a broken one. */
  constexpr int kVersion = 1;
  /** Large enough for every field at its widest; the message stays well under 200 bytes. */
  constexpr size_t kMaxPayload = 200;
  /** Text fields are clipped to this many characters. */
  constexpr size_t kMaxText = 24;
  /** How long a telemetry may wait for its PUBACK before the link counts as stale. */
  constexpr uint32_t kAckTimeoutMs = 45000;

  struct Sample
  {
    uint32_t uptimeSeconds{0};
    /** dBm; 0 or positive means "no reading" and is left out. */
    int rssi{0};
    /** Wi-Fi channel; 0 is left out. */
    int channel{0};
    /** Dotted IPv4, or empty. */
    const char *ip{nullptr};
    uint32_t freeHeap{0};
    /** The lowest free heap seen since boot; 0 is left out. */
    uint32_t minFreeHeap{0};
    const char *firmware{nullptr};
    const char *resetReason{nullptr};
    /** Features configured on the board; negative when it could not be read. */
    int features{-1};
  };

  /** Copy text into a JSON string body: printable ASCII only, quotes and
   *  backslashes dropped, clipped to kMaxText. What is left is always safe. */
  inline void sanitize(char *out, size_t size, const char *in)
  {
    if (size == 0)
      return;
    size_t n = 0;
    for (const char *p = in; p != nullptr && *p != '\0' && n + 1 < size && n < kMaxText; ++p)
    {
      const unsigned char c = static_cast<unsigned char>(*p);
      if (c < 0x20 || c > 0x7e || c == '"' || c == '\\')
        continue;
      out[n++] = static_cast<char>(c);
    }
    out[n] = '\0';
  }

  /** Writes the JSON for a sample. Returns its length, or 0 when it did not fit. */
  inline size_t format(char *out, size_t size, const Sample &s)
  {
    if (out == nullptr || size == 0)
      return 0;
    size_t used = 0;
    bool overflow = false;
    // Every field is formatted into chunk with a literal format, then appended.
    char chunk[48];
    char text[kMaxText + 1];
    auto append = [&](int wrote)
    {
      if (overflow || wrote < 0 || static_cast<size_t>(wrote) >= sizeof(chunk) ||
          static_cast<size_t>(wrote) >= size - used)
      {
        overflow = true;
        return;
      }
      for (int i = 0; i < wrote; i++)
        out[used + i] = chunk[i];
      used += static_cast<size_t>(wrote);
      out[used] = '\0';
    };

    append(CLOUD_TELEMETRY_SNPRINTF(chunk, sizeof(chunk), CLOUD_TELEMETRY_FMT("{\"v\":%d,\"up\":%lu"), kVersion,
                    static_cast<unsigned long>(s.uptimeSeconds)));
    if (s.rssi < 0 && s.rssi >= -127)
      append(CLOUD_TELEMETRY_SNPRINTF(chunk, sizeof(chunk), CLOUD_TELEMETRY_FMT(",\"rssi\":%d"), s.rssi));
    if (s.channel > 0 && s.channel < 256)
      append(CLOUD_TELEMETRY_SNPRINTF(chunk, sizeof(chunk), CLOUD_TELEMETRY_FMT(",\"ch\":%d"), s.channel));
    sanitize(text, sizeof(text), s.ip);
    if (text[0] != '\0')
      append(CLOUD_TELEMETRY_SNPRINTF(chunk, sizeof(chunk), CLOUD_TELEMETRY_FMT(",\"ip\":\"%s\""), text));
    append(CLOUD_TELEMETRY_SNPRINTF(chunk, sizeof(chunk), CLOUD_TELEMETRY_FMT(",\"heap\":%lu"), static_cast<unsigned long>(s.freeHeap)));
    if (s.minFreeHeap > 0)
      append(CLOUD_TELEMETRY_SNPRINTF(chunk, sizeof(chunk), CLOUD_TELEMETRY_FMT(",\"heapMin\":%lu"), static_cast<unsigned long>(s.minFreeHeap)));
    sanitize(text, sizeof(text), s.firmware);
    if (text[0] != '\0')
      append(CLOUD_TELEMETRY_SNPRINTF(chunk, sizeof(chunk), CLOUD_TELEMETRY_FMT(",\"fw\":\"%s\""), text));
    sanitize(text, sizeof(text), s.resetReason);
    if (text[0] != '\0')
      append(CLOUD_TELEMETRY_SNPRINTF(chunk, sizeof(chunk), CLOUD_TELEMETRY_FMT(",\"reset\":\"%s\""), text));
    if (s.features >= 0)
      append(CLOUD_TELEMETRY_SNPRINTF(chunk, sizeof(chunk), CLOUD_TELEMETRY_FMT(",\"features\":%d"), s.features));
    append(CLOUD_TELEMETRY_SNPRINTF(chunk, sizeof(chunk), CLOUD_TELEMETRY_FMT("}")));
    if (overflow)
    {
      out[0] = '\0';
      return 0;
    }
    return used;
  }

  /**
   * The QoS 1 telemetry is the one message whose arrival the board can verify:
   * the broker answers it with a PUBACK. A connection that the board believes is
   * up but that no longer delivers (the presence renewals of a board on a weak,
   * roaming Wi-Fi went missing for hours, 22 Dec 2026) shows up here as a
   * telemetry that is never acknowledged.
   */
  struct AckWatch
  {
    /** millis() >> 10, so about a second a step; it wraps cleanly with millis(). */
    uint16_t sentAt{0};
    /** The id waiting for its PUBACK; 0 when nothing is (MQTT never uses 0).
     *  No separate flag: static RAM is counted in bytes on the ESP8266. */
    uint16_t packetId{0};

    /** A telemetry left with this id (0: it never left, nothing to wait for). */
    void sent(uint16_t id, uint32_t nowMs)
    {
      if (id == 0)
        return;
      packetId = id;
      sentAt = static_cast<uint16_t>(nowMs >> 10);
    }
    /** The broker acknowledged this id. */
    void acked(uint16_t id)
    {
      if (id == packetId)
        packetId = 0;
    }
    /** The link dropped: whatever was in flight is gone with it. */
    void reset() { packetId = 0; }
    /** True once the acknowledgement is later than timeoutMs. */
    bool overdue(uint32_t nowMs, uint32_t timeoutMs = kAckTimeoutMs) const
    {
      // Rounded up: never early, at most two seconds late.
      const uint16_t steps = static_cast<uint16_t>((nowMs >> 10) - sentAt);
      return packetId != 0 && steps > (timeoutMs >> 10) + 1;
    }
  };
} // namespace cloudtelemetry
