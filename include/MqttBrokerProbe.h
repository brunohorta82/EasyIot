#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/**
 * Pure logic behind "find the MQTT broker" on the local panel: the MQTT
 * CONNECT that asks a host whether it is a broker, the reading of its answer,
 * the list of brokers found and the addresses a network sweep visits.
 *
 * No Arduino in here, so tools/test_mqtt_broker_probe.cpp runs all of it on
 * the host. The radio side (mDNS queries, sockets) is in
 * src/MqttBrokerDiscovery.cpp.
 *
 * Addresses are IPv4 in host order: 192.168.1.10 is 0xC0A8010A.
 */
namespace mqttprobe
{
  /** The MQTT 3.1.1 CONNECT a probe sends: clean session, no will, no user
   *  and no password. Any broker answers it with a CONNACK, accepted or not,
   *  which is all the probe needs to know it is talking to MQTT. Returns the
   *  packet's length, or 0 when the client id does not fit in `cap`. */
  inline size_t buildConnect(uint8_t *out, size_t cap, const char *clientId, uint16_t keepAliveS)
  {
    const size_t idLen = strlen(clientId);
    // Variable header (10) + client id (2 + n). Kept under 128 so the
    // remaining length is a single byte.
    const size_t remaining = 10 + 2 + idLen;
    if (remaining > 127 || cap < remaining + 2)
      return 0;
    size_t i = 0;
    out[i++] = 0x10; // CONNECT
    out[i++] = (uint8_t)remaining;
    out[i++] = 0x00;
    out[i++] = 0x04;
    out[i++] = 'M';
    out[i++] = 'Q';
    out[i++] = 'T';
    out[i++] = 'T';
    out[i++] = 0x04; // protocol level 4 = MQTT 3.1.1
    out[i++] = 0x02; // clean session
    out[i++] = (uint8_t)(keepAliveS >> 8);
    out[i++] = (uint8_t)(keepAliveS & 0xFF);
    out[i++] = (uint8_t)(idLen >> 8);
    out[i++] = (uint8_t)(idLen & 0xFF);
    memcpy(out + i, clientId, idLen);
    return i + idLen;
  }

  /** The DISCONNECT sent after an accepted probe, so the broker logs a clean
   *  goodbye instead of a dropped client. Two bytes, built where they are
   *  sent: a constant array here would sit in the ESP8266's static RAM. */
  constexpr uint8_t kDisconnectType = 0xE0;

  enum class Reply : uint8_t
  {
    Incomplete, ///< fewer than four bytes so far
    NotMqtt,    ///< something answered, but not with a CONNACK
    Accepted,   ///< CONNACK 0: the broker takes clients without a password
    Refused     ///< CONNACK 1-5: a broker, that wants credentials (4, 5) or
                ///< refused for another reason
  };

  struct Connack
  {
    Reply reply;
    uint8_t code; ///< the CONNACK return code; 0xFF when there is none
  };

  /** Reads the first bytes a host sent back after the CONNECT. A CONNACK is
   *  exactly 0x20 0x02 <flags> <code>; MQTT 5 brokers answer a 3.1.1 CONNECT
   *  in 3.1.1, so the same four bytes cover them. */
  inline Connack parseConnack(const uint8_t *buf, size_t len)
  {
    if (len >= 1 && buf[0] != 0x20)
      return {Reply::NotMqtt, 0xFF};
    if (len >= 2 && buf[1] != 0x02)
      return {Reply::NotMqtt, 0xFF};
    if (len < 4)
      return {Reply::Incomplete, 0xFF};
    if ((buf[2] & 0xFE) != 0)
      return {Reply::NotMqtt, 0xFF};
    const uint8_t code = buf[3];
    if (code == 0)
      return {Reply::Accepted, 0};
    if (code <= 5)
      return {Reply::Refused, code};
    return {Reply::NotMqtt, 0xFF};
  }

  /** How a broker was found. A broker found more than one way keeps them all. */
  enum Source : uint8_t
  {
    SOURCE_MDNS = 1,           ///< advertised itself as _mqtt._tcp
    SOURCE_HOME_ASSISTANT = 2, ///< port 1883 on a Home Assistant (_home-assistant._tcp)
    SOURCE_SWEEP = 4           ///< port 1883 open in the network sweep
  };

  /** Whether the broker takes clients without a password. */
  enum Auth : uint8_t
  {
    AUTH_UNCHECKED = 0, ///< not probed yet
    AUTH_ANONYMOUS = 1, ///< CONNACK 0
    AUTH_PASSWORD = 2   ///< CONNACK 4 or 5 (or another refusal)
  };

  struct Broker
  {
    uint32_t ip;
    uint16_t port;
    uint8_t sources;
    uint8_t auth;
    char name[32];
  };

  /** The brokers found so far, at most N, one entry per address and port. */
  template <size_t N>
  class BrokerList
  {
  public:
    size_t size() const { return count_; }
    const Broker &at(size_t i) const { return items_[i]; }
    Broker &at(size_t i) { return items_[i]; }
    void clear() { count_ = 0; }

    /** Adds a candidate, or merges the source (and a name, when it had none)
     *  into the entry already there. Returns false only when the list is full
     *  and the address is new. */
    bool add(uint32_t ip, uint16_t port, uint8_t source, const char *name)
    {
      if (ip == 0 || port == 0)
        return false;
      for (size_t i = 0; i < count_; i++)
      {
        Broker &b = items_[i];
        if (b.ip == ip && b.port == port)
        {
          b.sources |= source;
          if (b.name[0] == '\0' && name != nullptr)
            copyName(b.name, name);
          return true;
        }
      }
      if (count_ >= N)
        return false;
      Broker &b = items_[count_++];
      b.ip = ip;
      b.port = port;
      b.sources = source;
      b.auth = AUTH_UNCHECKED;
      b.name[0] = '\0';
      if (name != nullptr)
        copyName(b.name, name);
      return true;
    }

    /** Drops entry i, keeping the order of the rest. */
    void remove(size_t i)
    {
      if (i >= count_)
        return;
      for (size_t j = i + 1; j < count_; j++)
        items_[j - 1] = items_[j];
      count_--;
    }

  private:
    static void copyName(char *dst, const char *src)
    {
      // mDNS names end in ".local" (hostnames) or carry the service
      // (instance names never do); the panel shows what is before the dot.
      size_t n = 0;
      while (src[n] != '\0' && src[n] != '.' && n + 1 < sizeof(Broker::name))
      {
        dst[n] = src[n];
        n++;
      }
      dst[n] = '\0';
    }

    Broker items_[N];
    size_t count_ = 0;
  };

  /** The hosts a sweep visits: every address of the device's own subnet but
   *  the network, the broadcast and the device itself. A subnet wider than a
   *  /24 is cut to the device's own /24, so a sweep never runs into the tens
   *  of thousands of connections. An empty range has first > last. */
  struct Range
  {
    uint32_t first;
    uint32_t last;
    uint32_t self;

    uint32_t hosts() const
    {
      if (first > last)
        return 0;
      const uint32_t total = last - first + 1;
      return (self >= first && self <= last) ? total - 1 : total;
    }
  };

  inline Range sweepRange(uint32_t ip, uint32_t mask)
  {
    const uint32_t m = (mask < 0xFFFFFF00u) ? 0xFFFFFF00u : mask;
    const uint32_t network = ip & m;
    const uint32_t broadcast = network | ~m;
    // A /31 or /32 has no hosts to visit.
    if (broadcast - network < 2)
      return {1, 0, ip};
    return {network + 1, broadcast - 1, ip};
  }

  /** Text form of a host-order address, for the panel. `out` takes at least
   *  16 bytes. */
  inline void formatIp(uint32_t ip, char *out)
  {
    unsigned a = (ip >> 24) & 0xFF, b = (ip >> 16) & 0xFF, c = (ip >> 8) & 0xFF, d = ip & 0xFF;
    size_t n = 0;
    const unsigned parts[4] = {a, b, c, d};
    for (int p = 0; p < 4; p++)
    {
      unsigned v = parts[p];
      if (v >= 100)
        out[n++] = (char)('0' + v / 100);
      if (v >= 10)
        out[n++] = (char)('0' + (v / 10) % 10);
      out[n++] = (char)('0' + v % 10);
      if (p < 3)
        out[n++] = '.';
    }
    out[n] = '\0';
  }
} // namespace mqttprobe
