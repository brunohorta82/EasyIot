// Host test for include/MqttBrokerProbe.h: the MQTT CONNECT a probe sends,
// the reading of the broker's CONNACK, the list of brokers found and the
// addresses a network sweep visits.
#include "MqttBrokerProbe.h"
#include <cstdio>
#include <cstring>

namespace
{
int failures = 0;

void expect(bool condition, const char *what)
{
  if (!condition)
  {
    std::printf("FAIL: %s\n", what);
    failures++;
  }
}

constexpr uint32_t ip(unsigned a, unsigned b, unsigned c, unsigned d)
{
  return (a << 24) | (b << 16) | (c << 8) | d;
}

void testConnect()
{
  uint8_t out[64];
  const size_t n = mqttprobe::buildConnect(out, sizeof(out), "onofre-find", 10);
  // The packet Mosquitto logs as "New client connected ... (p4, c1, k10)".
  const uint8_t expected[] = {0x10, 23, 0x00, 0x04, 'M', 'Q', 'T', 'T', 0x04, 0x02, 0x00, 10, 0x00, 11,
                              'o', 'n', 'o', 'f', 'r', 'e', '-', 'f', 'i', 'n', 'd'};
  expect(n == sizeof(expected), "CONNECT length");
  expect(std::memcmp(out, expected, sizeof(expected)) == 0, "CONNECT bytes");
  expect(mqttprobe::buildConnect(out, 10, "onofre-find", 10) == 0, "CONNECT refuses a short buffer");
  char longId[130];
  std::memset(longId, 'x', sizeof(longId) - 1);
  longId[sizeof(longId) - 1] = '\0';
  uint8_t big[256];
  expect(mqttprobe::buildConnect(big, sizeof(big), longId, 10) == 0, "CONNECT refuses a two-byte length");
}

void testConnack()
{
  using mqttprobe::Reply;
  const uint8_t accepted[] = {0x20, 0x02, 0x00, 0x00};
  const uint8_t notAuthorized[] = {0x20, 0x02, 0x00, 0x05};
  const uint8_t badCredentials[] = {0x20, 0x02, 0x00, 0x04};
  const uint8_t sessionPresent[] = {0x20, 0x02, 0x01, 0x00};
  const uint8_t http[] = {'H', 'T', 'T', 'P'};
  const uint8_t wrongLength[] = {0x20, 0x03, 0x00, 0x00};
  const uint8_t badFlags[] = {0x20, 0x02, 0x02, 0x00};
  const uint8_t mqtt5Code[] = {0x20, 0x02, 0x00, 0x87};

  expect(mqttprobe::parseConnack(accepted, 4).reply == Reply::Accepted, "CONNACK 0 is accepted");
  expect(mqttprobe::parseConnack(sessionPresent, 4).reply == Reply::Accepted, "session present is accepted");
  const mqttprobe::Connack refused = mqttprobe::parseConnack(notAuthorized, 4);
  expect(refused.reply == Reply::Refused && refused.code == 5, "CONNACK 5 is a broker wanting a password");
  expect(mqttprobe::parseConnack(badCredentials, 4).reply == Reply::Refused, "CONNACK 4 is a refusal");
  expect(mqttprobe::parseConnack(accepted, 0).reply == Reply::Incomplete, "nothing yet is incomplete");
  expect(mqttprobe::parseConnack(accepted, 3).reply == Reply::Incomplete, "three bytes are incomplete");
  expect(mqttprobe::parseConnack(http, 1).reply == Reply::NotMqtt, "a web server is told apart on its first byte");
  expect(mqttprobe::parseConnack(wrongLength, 2).reply == Reply::NotMqtt, "a wrong remaining length is not MQTT");
  expect(mqttprobe::parseConnack(badFlags, 4).reply == Reply::NotMqtt, "reserved flags set is not MQTT");
  expect(mqttprobe::parseConnack(mqtt5Code, 4).reply == Reply::NotMqtt, "an unknown code is not a 3.1.1 CONNACK");
}

void testList()
{
  mqttprobe::BrokerList<3> list;
  expect(list.add(ip(192, 168, 187, 37), 1883, mqttprobe::SOURCE_HOME_ASSISTANT, "Home Assistant"), "add HA");
  expect(list.add(ip(192, 168, 187, 37), 1883, mqttprobe::SOURCE_SWEEP, nullptr), "merge the sweep");
  expect(list.size() == 1, "one entry per address and port");
  expect(list.at(0).sources == (mqttprobe::SOURCE_HOME_ASSISTANT | mqttprobe::SOURCE_SWEEP), "sources merged");
  expect(std::strcmp(list.at(0).name, "Home Assistant") == 0, "name kept");
  expect(list.at(0).auth == mqttprobe::AUTH_UNCHECKED, "not probed yet");

  list.add(ip(192, 168, 187, 50), 1883, mqttprobe::SOURCE_SWEEP, nullptr);
  list.add(ip(192, 168, 187, 50), 1883, mqttprobe::SOURCE_MDNS, "nas.local");
  expect(std::strcmp(list.at(1).name, "nas") == 0, "a later name fills an empty one, without .local");
  list.add(ip(192, 168, 187, 50), 8883, mqttprobe::SOURCE_MDNS, "nas-tls");
  expect(list.size() == 3, "another port is another entry");
  expect(!list.add(ip(192, 168, 187, 60), 1883, mqttprobe::SOURCE_SWEEP, nullptr), "a full list refuses new ones");
  expect(list.add(ip(192, 168, 187, 37), 1883, mqttprobe::SOURCE_MDNS, nullptr), "a full list still merges");
  expect(!list.add(0, 1883, mqttprobe::SOURCE_MDNS, nullptr), "no address, no entry");
  expect(!list.add(ip(10, 0, 0, 1), 0, mqttprobe::SOURCE_MDNS, nullptr), "no port, no entry");

  list.remove(1);
  expect(list.size() == 2, "remove");
  expect(list.at(1).port == 8883, "remove keeps the order");

  mqttprobe::BrokerList<2> names;
  names.add(ip(10, 0, 0, 2), 1883, mqttprobe::SOURCE_MDNS, "a-very-long-mosquitto-instance-name-that-goes-on");
  expect(std::strlen(names.at(0).name) == sizeof(mqttprobe::Broker::name) - 1, "long names are cut");
}

void testSweepRange()
{
  const mqttprobe::Range r = mqttprobe::sweepRange(ip(192, 168, 187, 114), ip(255, 255, 255, 0));
  expect(r.first == ip(192, 168, 187, 1) && r.last == ip(192, 168, 187, 254), "a /24 sweeps .1 to .254");
  expect(r.hosts() == 253, "the device itself is not visited");

  const mqttprobe::Range wide = mqttprobe::sweepRange(ip(10, 1, 7, 20), ip(255, 255, 0, 0));
  expect(wide.first == ip(10, 1, 7, 1) && wide.last == ip(10, 1, 7, 254), "a /16 is cut to the device's /24");

  const mqttprobe::Range small = mqttprobe::sweepRange(ip(192, 168, 1, 70), ip(255, 255, 255, 192));
  expect(small.first == ip(192, 168, 1, 65) && small.last == ip(192, 168, 1, 126), "a /26 sweeps itself");
  expect(small.hosts() == 61, "a /26 has 62 hosts, minus the device");

  const mqttprobe::Range none = mqttprobe::sweepRange(ip(192, 168, 1, 70), ip(255, 255, 255, 255));
  expect(none.hosts() == 0, "a /32 has nothing to sweep");
}

void testFormat()
{
  char out[16];
  mqttprobe::formatIp(ip(192, 168, 187, 37), out);
  expect(std::strcmp(out, "192.168.187.37") == 0, "format 192.168.187.37");
  mqttprobe::formatIp(ip(10, 0, 0, 1), out);
  expect(std::strcmp(out, "10.0.0.1") == 0, "format 10.0.0.1");
  mqttprobe::formatIp(ip(255, 255, 255, 255), out);
  expect(std::strcmp(out, "255.255.255.255") == 0, "format the longest address");
}
} // namespace

int main()
{
  testConnect();
  testConnack();
  testList();
  testSweepRange();
  testFormat();
  if (failures == 0)
    std::printf("mqtt broker probe: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
