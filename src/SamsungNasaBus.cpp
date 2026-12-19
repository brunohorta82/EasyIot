#include "Features.h"
#include "SamsungNasaBus.h"
#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)
#include "ConfigOnofre.h"
#include "DeviceLog.h"
#include "SamsungNasa.h"
#include <LittleFS.h>
#include <mutex>
#include "esp32-hal-uart.h"
#include "esp_arduino_version.h"
#if ESP_ARDUINO_VERSION_MAJOR < 3
#include "soc/gpio_reg.h"
#include "soc/gpio_sig_map.h"
#endif

extern ConfigOnofre config;

namespace
{
const char *kFile = "/nasa.json";
const char *kTmp = "/nasa.tmp";
constexpr uint32_t kBaud = 9600;
constexpr uint8_t kUart = 1;     // Serial1
constexpr size_t kMaxUnits = 16;
constexpr size_t kMaxValues = 160;
constexpr size_t kRecent = 20;
constexpr size_t kRecentMessages = 8;

struct Cfg
{
  bool enabled = false;
  int8_t rx = -1;
  int8_t idle = -1; // held high: keeps an auto-direction transceiver in receive
};

struct Unit
{
  nasa::Address address;
  uint32_t firstMs = 0;
  uint32_t lastMs = 0;
  uint32_t packets = 0;
};

struct Value
{
  nasa::Address source;
  uint16_t number = 0;
  int32_t value = 0;
  uint8_t size = 0;
  uint32_t lastMs = 0;
  uint32_t changes = 0;
};

struct Recent
{
  uint32_t ms = 0;
  nasa::Address source;
  nasa::Address destination;
  uint8_t packetType = 0;
  uint8_t dataType = 0;
  uint8_t count = 0;
  uint16_t numbers[kRecentMessages] = {};
  int32_t values[kRecentMessages] = {};
};

Cfg cfg;
Cfg pending;
volatile bool hasPending = false;
bool listening = false;
const char *stopReason = "desligado";

std::mutex lock;
nasa::Framer framer;
uint32_t bytes = 0;
uint32_t packetsOk = 0;
uint32_t errors[7] = {};
Unit units[kMaxUnits];
size_t unitCount = 0;
Value values[kMaxValues];
size_t valueCount = 0;
bool valuesFull = false;
Recent recent[kRecent];
size_t recentNext = 0;
size_t recentCount = 0;

// ESP32-C6 GPIOs free for an input or a plain output: 8/9 strap the boot,
// 12/13 are the USB, 16/17 the console UART, 24-30 the flash.
// Whether UART1 has a TX or an RX pin attached. Core 3.x keeps the pins it
// attached; core 2.x (the classic ESP32 builds, e.g. the ATOM) does not say,
// so read the GPIO matrix: a pin whose output is UART1's TX signal, or UART1's
// RX input taken from a pin.
bool uartTxAttached()
{
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  return uart_get_TxPin(1) >= 0;
#else
  for (int p = 0; p < 34; p++) // 34-39 are input only
    if ((REG_READ(GPIO_FUNC0_OUT_SEL_CFG_REG + 4 * p) & 0x1FF) == U1TXD_OUT_IDX)
      return true;
  return false;
#endif
}

bool uartRxAttached()
{
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  return uart_get_RxPin(1) >= 0;
#else
  const uint32_t r = REG_READ(GPIO_FUNC0_IN_SEL_CFG_REG + 4 * U1RXD_IN_IDX);
  return (r & GPIO_SIG0_IN_SEL) && (r & 0x3F) < 40;
#endif
}

bool pinOk(int p)
{
#if defined(ESP32C6) || defined(CONFIG_IDF_TARGET_ESP32C6)
  static const int8_t ok[] = {0, 1, 2, 3, 4, 5, 6, 7, 10, 11, 14, 15, 18, 19, 20, 21, 22, 23};
#else
  static const int8_t ok[] = {4, 5, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33};
#endif
  for (int8_t q : ok)
    if (q == p)
      return true;
  return false;
}

String hex(const nasa::Address &a)
{
  char buf[10];
  snprintf(buf, sizeof(buf), "%02X.%02X.%02X", a.cls, a.channel, a.addr);
  return String(buf);
}

void save()
{
  JsonDocument doc;
  doc["enabled"] = cfg.enabled;
  doc["rx"] = cfg.rx;
  doc["idle"] = cfg.idle;
  File f = LittleFS.open(kTmp, "w");
  if (!f)
  {
    deviceLog("nasa: nao foi possivel guardar");
    return;
  }
  serializeJson(doc, f);
  f.close();
  LittleFS.remove(kFile);
  LittleFS.rename(kTmp, kFile);
}

void load()
{
  if (!LittleFS.exists(kFile))
    return;
  File f = LittleFS.open(kFile, "r");
  if (!f)
    return;
  JsonDocument doc;
  const bool parsed = deserializeJson(doc, f) == DeserializationError::Ok;
  f.close();
  if (!parsed)
    return;
  Cfg c;
  c.enabled = doc["enabled"] | false;
  c.rx = doc["rx"] | -1;
  c.idle = doc["idle"] | -1;
  if (c.rx >= 0 && !pinOk(c.rx))
    c.rx = -1;
  if (c.idle >= 0 && (!pinOk(c.idle) || c.idle == c.rx))
    c.idle = -1;
  cfg = c;
}

void stop(const char *why)
{
  if (listening)
    Serial1.end();
  listening = false;
  stopReason = why;
}

void start()
{
  stop("desligado");
  if (!cfg.enabled)
    return;
  if (cfg.rx < 0)
  {
    stopReason = "sem pino RX";
    return;
  }
  // Serial1 is also the UART of the HAN, PZEM and radar drivers. If one of them
  // already holds it, do not take it over.
  if (uartRxAttached() || uartTxAttached())
  {
    stopReason = "UART1 ocupada por outra funcao";
    deviceLog("nasa: UART1 ja em uso, nao comeca");
    return;
  }
  if (cfg.idle >= 0)
  {
    pinMode(cfg.idle, OUTPUT);
    digitalWrite(cfg.idle, HIGH);
  }
  Serial1.setRxBufferSize(2048);
  Serial1.begin(kBaud, SERIAL_8E1, cfg.rx, -1);
  // Listen only: if the core attached a TX pin anyway, give the UART back.
  if (uartTxAttached())
  {
    Serial1.end();
    stopReason = "UART com TX: recusado";
    deviceLog("nasa: a UART ficou com TX, parado (so escuta)");
    return;
  }
  listening = true;
  stopReason = "";
  deviceLog("nasa: a escutar no GPIO%d (9600 8E1)", cfg.rx);
}

Unit *unitFor(const nasa::Address &a, uint32_t now)
{
  for (size_t i = 0; i < unitCount; i++)
    if (nasa::sameAddress(units[i].address, a))
      return &units[i];
  if (unitCount >= kMaxUnits)
    return nullptr;
  Unit &u = units[unitCount++];
  u.address = a;
  u.firstMs = now;
  const char *name = nasa::addressClassName(a.cls);
  deviceLog("nasa: nova unidade %s (%s)", hex(a).c_str(), name ? name : "?");
  return &u;
}

void remember(const nasa::Address &source, const nasa::Message &m, uint32_t now)
{
  if (m.kind == nasa::MessageKind::STRUCTURE)
    return;
  for (size_t i = 0; i < valueCount; i++)
  {
    Value &v = values[i];
    if (v.number == m.number && nasa::sameAddress(v.source, source))
    {
      if (v.value != m.value)
        v.changes++;
      v.value = m.value;
      v.lastMs = now;
      return;
    }
  }
  if (valueCount >= kMaxValues)
  {
    valuesFull = true;
    return;
  }
  Value &v = values[valueCount++];
  v.source = source;
  v.number = m.number;
  v.value = m.value;
  v.size = m.size;
  v.lastMs = now;
}

void record(const nasa::Packet &p, uint32_t now)
{
  std::lock_guard<std::mutex> guard(lock);
  packetsOk++;
  if (Unit *u = unitFor(p.source, now))
  {
    u->lastMs = now;
    u->packets++;
  }
  for (uint8_t i = 0; i < p.count; i++)
    remember(p.source, p.messages[i], now);
  Recent &r = recent[recentNext];
  r.ms = now;
  r.source = p.source;
  r.destination = p.destination;
  r.packetType = p.packetType;
  r.dataType = p.dataType;
  r.count = p.declaredCount;
  for (size_t i = 0; i < kRecentMessages; i++)
  {
    r.numbers[i] = i < p.count ? p.messages[i].number : 0;
    r.values[i] = i < p.count ? p.messages[i].value : 0;
  }
  recentNext = (recentNext + 1) % kRecent;
  if (recentCount < kRecent)
    recentCount++;
}

void handle(bool ready, uint32_t now)
{
  while (ready)
  {
    nasa::Packet p;
    const nasa::Parse result = nasa::parse(framer.packet(), framer.packetLength(), p);
    if (result == nasa::Parse::OK)
    {
      record(p, now);
      ready = framer.accept();
    }
    else
    {
      {
        std::lock_guard<std::mutex> guard(lock);
        errors[static_cast<size_t>(result)]++;
      }
      ready = framer.reject();
    }
  }
}
} // namespace

void samsungNasaSetup()
{
  load();
  start();
}

void samsungNasaLoop()
{
  if (hasPending)
  {
    hasPending = false;
    cfg = pending;
    save();
    start();
  }
  if (!listening)
    return;
  const uint32_t now = millis();
  // At 9600 baud about a byte per millisecond arrives: a bounded slice per loop.
  for (int n = 0; n < 512 && Serial1.available() > 0; n++)
  {
    const int c = Serial1.read();
    if (c < 0)
      break;
    bytes++;
    handle(framer.push(static_cast<uint8_t>(c)), now);
  }
}

int samsungNasaQueueConfig(JsonVariantConst json)
{
  Cfg c = cfg;
  if (!json["enabled"].isNull())
    c.enabled = json["enabled"].as<bool>();
  if (!json["rx"].isNull())
    c.rx = json["rx"].as<int>();
  if (!json["idle"].isNull())
    c.idle = json["idle"].as<int>();
  if (c.rx >= 0 && !pinOk(c.rx))
    return 2;
  if (c.idle >= 0 && !pinOk(c.idle))
    return 2;
  if (c.rx >= 0 && c.rx == c.idle)
    return 5;
  for (int p : {static_cast<int>(c.rx), static_cast<int>(c.idle)})
  {
    if (p < 0 || p == cfg.rx || p == cfg.idle)
      continue; // our own pins
    if (config.pinInUse(static_cast<unsigned int>(p)))
      return 5;
  }
  pending = c;
  hasPending = true;
  return 0;
}

bool samsungNasaUsesPin(unsigned int pin)
{
  if (!cfg.enabled)
    return false;
  return (cfg.rx >= 0 && static_cast<unsigned int>(cfg.rx) == pin) ||
         (cfg.idle >= 0 && static_cast<unsigned int>(cfg.idle) == pin);
}

void samsungNasaStateJson(JsonVariant root)
{
  const uint32_t now = millis();
  root["enabled"] = cfg.enabled;
  root["rx"] = cfg.rx;
  root["idle"] = cfg.idle;
  root["listening"] = listening;
  if (!listening)
    root["reason"] = stopReason;
  root["line"] = "9600 8E1, so escuta";

  std::lock_guard<std::mutex> guard(lock);
  root["bytes"] = bytes;
  root["packets"] = packetsOk;
  root["droppedBytes"] = framer.droppedBytes();
  JsonObject err = root["errors"].to<JsonObject>();
  for (size_t i = 1; i < sizeof(errors) / sizeof(errors[0]); i++)
    if (errors[i])
      err[nasa::parseName(static_cast<nasa::Parse>(i))] = errors[i];

  JsonArray u = root["units"].to<JsonArray>();
  for (size_t i = 0; i < unitCount; i++)
  {
    JsonObject o = u.add<JsonObject>();
    o["address"] = hex(units[i].address);
    const char *name = nasa::addressClassName(units[i].address.cls);
    if (name)
      o["kind"] = name;
    o["packets"] = units[i].packets;
    o["agoS"] = (now - units[i].lastMs) / 1000;
  }

  JsonArray v = root["values"].to<JsonArray>();
  for (size_t i = 0; i < valueCount; i++)
  {
    JsonObject o = v.add<JsonObject>();
    o["from"] = hex(values[i].source);
    char num[7];
    snprintf(num, sizeof(num), "0x%04X", values[i].number);
    o["msg"] = num;
    const char *hint = nasa::messageName(values[i].number);
    if (hint)
      o["hint"] = hint;
    o["value"] = values[i].value;
    o["changes"] = values[i].changes;
    o["agoS"] = (now - values[i].lastMs) / 1000;
  }
  if (valuesFull)
    root["valuesFull"] = true;

  JsonArray r = root["recent"].to<JsonArray>();
  for (size_t k = 0; k < recentCount; k++)
  {
    const Recent &p = recent[(recentNext + kRecent - 1 - k) % kRecent];
    JsonObject o = r.add<JsonObject>();
    o["agoS"] = (now - p.ms) / 1000;
    o["from"] = hex(p.source);
    o["to"] = hex(p.destination);
    o["type"] = p.packetType;
    o["data"] = p.dataType;
    JsonArray m = o["msgs"].to<JsonArray>();
    for (size_t i = 0; i < kRecentMessages && i < p.count; i++)
    {
      char line[24];
      snprintf(line, sizeof(line), "0x%04X=%ld", p.numbers[i], static_cast<long>(p.values[i]));
      m.add(line);
    }
    if (p.count > kRecentMessages)
      o["more"] = p.count - kRecentMessages;
  }
}

#endif
