#include "MqttBrokerDiscovery.h"
#include "CoreWiFi.h"
#include "MqttBrokerProbe.h"
#include <errno.h>
#include <new>

#ifdef ESP32
#include <WiFi.h>
#include <mdns.h>
#include <lwip/def.h>
#include <lwip/sockets.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#endif
#ifdef ESP8266
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#endif

namespace
{
  using mqttprobe::Broker;

  // Brokers kept per search. A home has one or two; six leaves room for a
  // sweep that also finds a NAS or a second Home Assistant.
  constexpr size_t kMaxBrokers = 6;
  constexpr uint16_t kMqttPort = 1883;
  // An MQTT broker on the same network answers a CONNECT in milliseconds.
  constexpr uint32_t kConnectTimeoutMs = 800;
  constexpr uint32_t kReplyTimeoutMs = 800;
  const char kProbeClientId[] = "onofre-find";

#ifdef ESP32
  constexpr uint32_t kMdnsTimeoutMs = 1500;
  // Connections in flight during a sweep, and how long each batch may wait.
  // lwIP has 16 sockets on these builds and the cloud, the local MQTT and the
  // update client use some of them; a closed port answers at once, an empty
  // address costs the full wait. A /24 is about 32 batches, under ten seconds.
  constexpr int kSweepSockets = 8;
  constexpr uint32_t kSweepWaitMs = 250;
#endif
#ifdef ESP8266
  constexpr uint16_t kMdnsTimeoutMs = 1000;
#endif

  enum class Phase : uint8_t
  {
    Idle,
    QueryMqtt,
    QueryHomeAssistant,
    Sweep,
    Probe,
    Done,
    Offline
  };

  // Allocated on the first search: boards that never search keep the RAM.
  mqttprobe::BrokerList<kMaxBrokers> *brokers = nullptr;
  volatile Phase phase = Phase::Idle;
  bool sweepRequested = false;
  size_t probeIndex = 0;
  uint32_t selfIp = 0;
  mqttprobe::Range sweep = {1, 0, 0};
  uint32_t sweepNext = 0;
  uint32_t sweepVisited = 0;

#ifdef ESP32
  SemaphoreHandle_t lock = nullptr;
  TaskHandle_t worker = nullptr;
  struct Guard
  {
    Guard() { xSemaphoreTake(lock, portMAX_DELAY); }
    ~Guard() { xSemaphoreGive(lock); }
  };
#else
  // The ESP8266 runs the search from loop() and answers the panel from the
  // same context, between loop() passes: nothing to lock.
  struct Guard
  {
  };
#endif

  uint32_t toHostOrder(const IPAddress &ip)
  {
    return ((uint32_t)ip[0] << 24) | ((uint32_t)ip[1] << 16) | ((uint32_t)ip[2] << 8) | (uint32_t)ip[3];
  }

  IPAddress toIpAddress(uint32_t ip)
  {
    return IPAddress((uint8_t)(ip >> 24), (uint8_t)(ip >> 16), (uint8_t)(ip >> 8), (uint8_t)ip);
  }

  void addCandidate(uint32_t ip, uint16_t port, uint8_t source, const char *name)
  {
    if (ip == selfIp)
      return;
    Guard g;
    brokers->add(ip, port, source, name);
  }

  /** Asks host:port for an MQTT CONNECT. Returns AUTH_ANONYMOUS or
   *  AUTH_PASSWORD for a broker, AUTH_UNCHECKED for anything else. */
  uint8_t probe(uint32_t ip, uint16_t port)
  {
    WiFiClient client;
#ifdef ESP32
    if (!client.connect(toIpAddress(ip), port, (int32_t)kConnectTimeoutMs))
      return mqttprobe::AUTH_UNCHECKED;
#else
    client.setTimeout(kConnectTimeoutMs);
    if (!client.connect(toIpAddress(ip), port))
      return mqttprobe::AUTH_UNCHECKED;
#endif
    uint8_t packet[32];
    const size_t length = mqttprobe::buildConnect(packet, sizeof(packet), kProbeClientId, 10);
    client.write(packet, length);
    uint8_t reply[4];
    size_t got = 0;
    const uint32_t startedAt = millis();
    mqttprobe::Connack answer = {mqttprobe::Reply::Incomplete, 0xFF};
    while (millis() - startedAt < kReplyTimeoutMs)
    {
      while (got < sizeof(reply) && client.available() > 0)
      {
        const int b = client.read();
        if (b < 0)
          break;
        reply[got++] = (uint8_t)b;
      }
      answer = mqttprobe::parseConnack(reply, got);
      if (answer.reply != mqttprobe::Reply::Incomplete || !client.connected())
        break;
      delay(10);
    }
    if (answer.reply == mqttprobe::Reply::Accepted)
      client.write(mqttprobe::kDisconnect, sizeof(mqttprobe::kDisconnect));
    client.stop();
    switch (answer.reply)
    {
    case mqttprobe::Reply::Accepted:
      return mqttprobe::AUTH_ANONYMOUS;
    case mqttprobe::Reply::Refused:
      return mqttprobe::AUTH_PASSWORD;
    default:
      return mqttprobe::AUTH_UNCHECKED;
    }
  }

#ifdef ESP32
  /** One mDNS PTR query. `port` 0 keeps the port each answer advertises;
   *  `name` nullptr keeps the instance name each answer advertises. */
  void queryService(const char *service, uint16_t port, uint8_t source, const char *name)
  {
    mdns_result_t *results = nullptr;
    // ESP_ERR_INVALID_STATE when the responder is not running (no Wi-Fi yet,
    // or being restarted): nothing found, the next search tries again.
    if (mdns_query_ptr(service, "_tcp", kMdnsTimeoutMs, 8, &results) != ESP_OK)
      return;
    for (mdns_result_t *r = results; r != nullptr; r = r->next)
    {
      uint32_t ip = 0;
      for (mdns_ip_addr_t *a = r->addr; a != nullptr && ip == 0; a = a->next)
      {
        if (a->addr.type == ESP_IPADDR_TYPE_V4)
          ip = lwip_ntohl(a->addr.u_addr.ip4.addr);
      }
      // Some responders leave the address out of the answer's additional
      // records; ask for the host's A record then.
      if (ip == 0 && r->hostname != nullptr)
      {
        esp_ip4_addr_t a4;
        if (mdns_query_a(r->hostname, 1000, &a4) == ESP_OK)
          ip = lwip_ntohl(a4.addr);
      }
      const char *label = name != nullptr ? name : (r->instance_name != nullptr ? r->instance_name : r->hostname);
      addCandidate(ip, port != 0 ? port : r->port, source, label);
    }
    mdns_query_results_free(results);
  }

  /** One batch of the sweep: up to kSweepSockets non-blocking connects to
   *  port 1883, kept open at most kSweepWaitMs. */
  void sweepBatch()
  {
    int fds[kSweepSockets];
    uint32_t ips[kSweepSockets];
    int open = 0;
    while (open < kSweepSockets && sweepNext <= sweep.last)
    {
      const uint32_t ip = sweepNext++;
      if (ip == sweep.self)
        continue;
      sweepVisited++;
      const int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
      if (fd < 0)
      {
        // Out of sockets: visit this address again in the next batch.
        sweepNext--;
        sweepVisited--;
        break;
      }
      fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
      struct sockaddr_in addr = {};
      addr.sin_family = AF_INET;
      addr.sin_port = htons(kMqttPort);
      addr.sin_addr.s_addr = lwip_htonl(ip);
      const int rc = connect(fd, (struct sockaddr *)&addr, sizeof(addr));
      if (rc == 0)
      {
        addCandidate(ip, kMqttPort, mqttprobe::SOURCE_SWEEP, nullptr);
        close(fd);
        continue;
      }
      if (errno != EINPROGRESS)
      {
        close(fd);
        continue;
      }
      fds[open] = fd;
      ips[open] = ip;
      open++;
    }
    if (open == 0)
    {
      // Nothing could be opened although addresses remain: give the stack a
      // moment to release sockets instead of spinning.
      if (sweepNext <= sweep.last)
        delay(50);
      return;
    }

    bool pending[kSweepSockets];
    for (int i = 0; i < open; i++)
      pending[i] = true;
    int left = open;
    const uint32_t startedAt = millis();
    while (left > 0)
    {
      const uint32_t elapsed = millis() - startedAt;
      if (elapsed >= kSweepWaitMs)
        break;
      fd_set writable;
      FD_ZERO(&writable);
      int maxFd = -1;
      for (int i = 0; i < open; i++)
      {
        if (!pending[i])
          continue;
        FD_SET(fds[i], &writable);
        if (fds[i] > maxFd)
          maxFd = fds[i];
      }
      struct timeval tv;
      const uint32_t wait = kSweepWaitMs - elapsed;
      tv.tv_sec = wait / 1000;
      tv.tv_usec = (wait % 1000) * 1000;
      const int ready = select(maxFd + 1, nullptr, &writable, nullptr, &tv);
      if (ready <= 0)
        break;
      for (int i = 0; i < open; i++)
      {
        if (!pending[i] || !FD_ISSET(fds[i], &writable))
          continue;
        pending[i] = false;
        left--;
        int error = 0;
        socklen_t len = sizeof(error);
        if (getsockopt(fds[i], SOL_SOCKET, SO_ERROR, &error, &len) == 0 && error == 0)
          addCandidate(ips[i], kMqttPort, mqttprobe::SOURCE_SWEEP, nullptr);
      }
    }
    for (int i = 0; i < open; i++)
      close(fds[i]);
  }
#endif

#ifdef ESP8266
  void queryService(const char *service, uint16_t port, uint8_t source, const char *name)
  {
    // The legacy API of LEAmDNS: blocks up to the timeout, yielding.
    const uint32_t answers = MDNS.queryService(service, "tcp", kMdnsTimeoutMs);
    for (uint32_t i = 0; i < answers; i++)
    {
      const String host = name != nullptr ? String() : MDNS.hostname(i);
      addCandidate(toHostOrder(MDNS.IP(i)), port != 0 ? port : MDNS.port(i), source,
                   name != nullptr ? name : host.c_str());
    }
    MDNS.removeQuery();
  }
#endif

  /** Runs one bounded piece of the search and moves to the next phase. */
  void step()
  {
    switch (phase)
    {
    case Phase::QueryMqtt:
#ifdef ESP32
      queryService("_mqtt", 0, mqttprobe::SOURCE_MDNS, nullptr);
#else
      queryService("mqtt", 0, mqttprobe::SOURCE_MDNS, nullptr);
#endif
      phase = Phase::QueryHomeAssistant;
      break;
    case Phase::QueryHomeAssistant:
#ifdef ESP32
      queryService("_home-assistant", kMqttPort, mqttprobe::SOURCE_HOME_ASSISTANT, "Home Assistant");
#else
      queryService("home-assistant", kMqttPort, mqttprobe::SOURCE_HOME_ASSISTANT, "Home Assistant");
#endif
#ifdef ESP32
      phase = sweepRequested ? Phase::Sweep : Phase::Probe;
#else
      phase = Phase::Probe;
#endif
      break;
    case Phase::Sweep:
#ifdef ESP32
      sweepBatch();
      if (sweepNext > sweep.last)
        phase = Phase::Probe;
#else
      phase = Phase::Probe;
#endif
      break;
    case Phase::Probe:
    {
      uint32_t ip = 0;
      uint16_t port = 0;
      {
        Guard g;
        if (probeIndex >= brokers->size())
        {
          phase = Phase::Done;
          break;
        }
        ip = brokers->at(probeIndex).ip;
        port = brokers->at(probeIndex).port;
      }
      const uint8_t auth = probe(ip, port);
      Guard g;
      if (auth == mqttprobe::AUTH_UNCHECKED)
      {
        // Not a broker, or not answering: it is not offered.
        brokers->remove(probeIndex);
      }
      else
      {
        brokers->at(probeIndex).auth = auth;
        probeIndex++;
      }
      break;
    }
    default:
      break;
    }
  }

#ifdef ESP32
  void workerTask(void *)
  {
    while (phase != Phase::Done)
      step();
    worker = nullptr;
    vTaskDelete(nullptr);
  }
#endif

  bool searching()
  {
    return phase == Phase::QueryMqtt || phase == Phase::QueryHomeAssistant ||
           phase == Phase::Sweep || phase == Phase::Probe;
  }

  // Texts the panel reads are kept in flash (F()): the ESP8266's static RAM
  // is at its budget.
  const __FlashStringHelper *phaseName()
  {
    switch (phase)
    {
    case Phase::QueryMqtt:
      return F("mdns");
    case Phase::QueryHomeAssistant:
      return F("homeassistant");
    case Phase::Sweep:
      return F("sweep");
    case Phase::Probe:
      return F("probe");
    default:
      return F("");
    }
  }
} // namespace

void mqttDiscoveryRequest(bool sweepAsked)
{
  if (searching())
    return;
  if (!wifiConnected())
  {
    phase = Phase::Offline;
    return;
  }
  if (brokers == nullptr)
  {
    brokers = new (std::nothrow) mqttprobe::BrokerList<kMaxBrokers>();
    if (brokers == nullptr)
      return;
  }
#ifdef ESP32
  if (lock == nullptr)
  {
    lock = xSemaphoreCreateMutex();
    if (lock == nullptr)
      return;
  }
#endif
  {
    Guard g;
    brokers->clear();
  }
  probeIndex = 0;
  selfIp = toHostOrder(WiFi.localIP());
#ifdef ESP32
  sweepRequested = sweepAsked;
  sweep = mqttprobe::sweepRange(selfIp, toHostOrder(WiFi.subnetMask()));
#else
  // No sweep on the ESP8266: a socket per address does not fit its heap.
  (void)sweepAsked;
  sweepRequested = false;
  sweep = {1, 0, selfIp};
#endif
  sweepNext = sweep.first;
  sweepVisited = 0;
  phase = Phase::QueryMqtt;
#ifdef ESP32
  if (xTaskCreate(workerTask, "MQTT-Find", 6144, nullptr, 1, &worker) != pdPASS)
  {
    worker = nullptr;
    phase = Phase::Done;
  }
#endif
}

void mqttDiscoveryLoop()
{
#ifdef ESP8266
  if (searching())
    step();
#endif
}

void mqttDiscoveryStateJson(JsonVariant root)
{
  const bool running = searching();
  if (phase == Phase::Offline)
    root[F("state")] = F("offline");
  else if (running)
    root[F("state")] = F("searching");
  else
    root[F("state")] = phase == Phase::Done ? F("done") : F("idle");
  root[F("step")] = phaseName();
#ifdef ESP32
  root[F("canSweep")] = true;
#else
  root[F("canSweep")] = false;
#endif
  root[F("sweep")] = sweepRequested;
  const uint32_t hosts = sweep.hosts();
  root[F("progress")] = (sweepRequested && hosts > 0) ? (int)(sweepVisited * 100 / hosts) : 0;
  JsonArray list = root[F("brokers")].to<JsonArray>();
  if (brokers == nullptr)
    return;
#ifdef ESP32
  if (lock == nullptr)
    return;
#endif
  Guard g;
  for (size_t i = 0; i < brokers->size(); i++)
  {
    const Broker &b = brokers->at(i);
    // Only what answered as MQTT; candidates still waiting for their probe
    // are not offered yet.
    if (b.auth == mqttprobe::AUTH_UNCHECKED)
      continue;
    JsonObject o = list.add<JsonObject>();
    char host[16];
    mqttprobe::formatIp(b.ip, host);
    o[F("host")] = host;
    o[F("port")] = b.port;
    if (b.name[0] != '\0')
      o[F("name")] = b.name;
    JsonArray via = o[F("via")].to<JsonArray>();
    if (b.sources & mqttprobe::SOURCE_MDNS)
      via.add(F("mdns"));
    if (b.sources & mqttprobe::SOURCE_HOME_ASSISTANT)
      via.add(F("homeassistant"));
    if (b.sources & mqttprobe::SOURCE_SWEEP)
      via.add(F("sweep"));
    o[F("auth")] = b.auth == mqttprobe::AUTH_ANONYMOUS ? F("anonymous") : F("password");
  }
}
