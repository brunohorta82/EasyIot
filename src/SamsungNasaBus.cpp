#include "Features.h"
#include "SamsungNasaBus.h"
#if defined(ESP32) && defined(SAMSUNG_NASA_BUS)
#include "ConfigOnofre.h"
#include "DeviceLog.h"
#include "Constants.h"
#include "Mqtt.h"
#include "CloudIO.h"
#include "SamsungNasaControl.h"
#include "SamsungOldControl.h"
#include <LittleFS.h>
#include <mutex>
#include "driver/gpio.h"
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
constexpr size_t kMaxNames = 8;
constexpr size_t kNameSize = 41; // 40 bytes: 20 accented letters

// The name someone gave an indoor unit; an empty text is a free slot.
struct Name
{
  uint8_t channel = 0;
  uint8_t addr = 0;
  char text[kNameSize] = "";
};

struct Cfg
{
  bool enabled = false;
  bool control = false; // send commands: the idle pin becomes the UART TX
  int8_t rx = -1;
  int8_t idle = -1; // held high: keeps an auto-direction transceiver in receive
  Name names[kMaxNames];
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

// ---- control ----
constexpr size_t kMaxIndoor = 8;
constexpr size_t kQueue = 8;
constexpr uint32_t kSilenceMs = 100; // quiet bus before sending
constexpr uint32_t kRetryMs = 500;
constexpr uint32_t kGiveUpMs = 4000;
constexpr uint32_t kRestMs = 15 * 60000UL;      // off this long, the unit is as warm as the room
constexpr uint32_t kLookEveryMs = 60 * 60000UL; // a sleeping line is woken this often to read it
constexpr uint32_t kRoomOldMs = 3 * 60 * 60000UL;

struct Indoor
{
  nasa::Address address;
  nasa::Climate climate;
  bool dirty = false;
  bool announced = false;
  int8_t louvers = 0;        // directions Home Assistant was told about
  bool roomInTenths = false; // older protocol: the finer reading has been heard
  bool rested = false;       // older protocol: off for long enough for its sensor to read the room
  uint32_t offMs = 0;        // since when it is off (or the board on)
  uint32_t roomMs = 0;       // when the room was last read
  uint32_t lookMs = 0;       // when a sleeping line was last woken to read it
  bool cloudSubscribed = false;
  bool cloudDirty = false;
  uint32_t cloudMs = 0;        // when the cloud was last told
  nasa::Climate cloudClimate;  // and what
};

struct Request
{
  nasa::Address to;
  nasa::Command commands[nasa::kMaxRequestMessages];
  uint8_t count = 0;
  uint8_t number = 0;
  uint32_t firstMs = 0; // 0: not sent yet
  uint32_t lastMs = 0;
};

Indoor indoor[kMaxIndoor];
size_t indoorCount = 0;
bool indoorAdded = false; // a unit heard for the first time: to be stored
nasa::Address forgetUnit;  // a unit the panel asked to remove, done in the loop
bool hasForget = false;
Request queue[kQueue];
size_t queueCount = 0;
uint8_t packetCounter = 1;
uint32_t lastByteMs = 0;
uint32_t sent = 0;
uint32_t acked = 0;
uint32_t unanswered = 0;

nasa::Meter meter;

// ---- units from before NASA, and lines nobody recognises: only listened to ----
constexpr uint32_t kSlowBaud = 2400;
constexpr uint32_t kBaudTryMs = 20000; // on each speed until something is understood
constexpr uint32_t kOldSure = 3;       // messages before calling it the older protocol
constexpr size_t kOldMessages = 48;
constexpr size_t kRaw = 384;

struct OldMessage
{
  samsungold::Frame frame;
  uint32_t count = 0;
  uint32_t changes = 0;
  uint32_t lastMs = 0;
};

uint32_t baud = kBaud;
uint32_t baudSinceMs = 0;
samsungold::Framer oldFramer;
uint32_t oldFrames = 0;
samsungold::Controller oldControl;
int oldCurrent = -1; // tenths of an ampere, -1 until heard
int oldEnergy = 0;   // tenths of a kWh since the unit was turned on; 0 also when it does not count
OldMessage oldMessages[kOldMessages];
size_t oldCount = 0;
uint8_t raw[kRaw]; // the last bytes heard, as they came
size_t rawNext = 0;
size_t rawCount = 0;

/** The line speaks the older protocol. */
bool oldLine() { return !packetsOk && oldFrames >= kOldSure; }

Indoor *indoorFor(const nasa::Address &a)
{
  for (size_t i = 0; i < indoorCount; i++)
    if (nasa::sameAddress(indoor[i].address, a))
      return &indoor[i];
  if (indoorCount >= kMaxIndoor)
    return nullptr;
  indoor[indoorCount].address = a;
  indoorAdded = true;
  return &indoor[indoorCount++];
}

/** Removes a unit that is gone from the list. One still on the bus comes back with its next message. */
bool dropIndoor(const nasa::Address &a)
{
  std::lock_guard<std::mutex> guard(lock);
  for (size_t i = 0; i < indoorCount; i++)
  {
    if (!nasa::sameAddress(indoor[i].address, a))
      continue;
    for (size_t j = i + 1; j < indoorCount; j++)
      indoor[j - 1] = indoor[j];
    indoor[--indoorCount] = Indoor();
    return true;
  }
  return false;
}

void dequeue()
{
  for (size_t i = 1; i < queueCount; i++)
    queue[i - 1] = queue[i];
  queueCount--;
}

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
#if defined(CONFIG_IDF_TARGET_ESP32S3)
  const int outputs = SOC_GPIO_PIN_COUNT; // every S3 pin can be an output
#else
  const int outputs = 34; // 34-39 are input only
#endif
  for (int p = 0; p < outputs; p++)
    if ((REG_READ(GPIO_FUNC0_OUT_SEL_CFG_REG + 4 * p) & 0x1FF) == U1TXD_OUT_IDX)
      return true;
  return false;
#endif
}

bool pinOk(int p)
{
#if defined(ESP32C6) || defined(CONFIG_IDF_TARGET_ESP32C6)
  static const int8_t ok[] = {0, 1, 2, 3, 4, 5, 6, 7, 10, 11, 14, 15, 18, 19, 20, 21, 22, 23};
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
  // The pins an AtomS3 Lite brings out: the Grove port (1, 2) and the six of
  // the bottom header. 26-32 are the flash, 19/20 the USB, 0/3/45/46 straps.
  static const int8_t ok[] = {1, 2, 5, 6, 7, 8, 38, 39};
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

/** "20.00.01" as three bytes. */
bool parseAddress(const char *text, nasa::Address &out)
{
  unsigned int c, ch, a;
  if (!text || sscanf(text, "%2x.%2x.%2x", &c, &ch, &a) != 3)
    return false;
  out.cls = c;
  out.channel = ch;
  out.addr = a;
  return true;
}

/** Names an indoor unit; an empty text goes back to «AC n». False: bad text or no room. */
bool setName(Cfg &c, uint8_t channel, uint8_t addr, const char *text)
{
  const size_t len = strlen(text);
  if (len >= kNameSize)
    return false;
  for (size_t i = 0; i < len; i++)
    if (static_cast<uint8_t>(text[i]) < 0x20)
      return false;
  Name *slot = nullptr;
  for (Name &n : c.names)
  {
    if (n.text[0] && n.channel == channel && n.addr == addr)
    {
      slot = &n;
      break;
    }
    if (!n.text[0] && !slot)
      slot = &n;
  }
  if (!slot)
    return len == 0;
  slot->channel = channel;
  slot->addr = addr;
  memcpy(slot->text, text, len + 1);
  return true;
}

String unitName(const nasa::Address &a)
{
  for (const Name &n : cfg.names)
    if (n.text[0] && n.channel == a.channel && n.addr == a.addr)
      return String(n.text);
  return String("AC ") + (a.addr + 1); // stable across reboots
}

/** The older protocol's state as a NASA unit's, the room's temperature apart. */
void applyOld(nasa::Climate &c, const samsungold::State &s)
{
  c.apply(nasa::kMsgPower, s.on);
  const int mode = samsungold::nasaMode(s.mode);
  if (mode >= 0)
    c.apply(nasa::kMsgMode, mode);
  const int fan = samsungold::nasaFan(s.fan);
  if (fan >= 0 && s.on) // off, it says 0 whatever it had
    c.apply(nasa::kMsgFan, fan);
  const int swing = samsungold::nasaSwing(s.swing);
  if (swing >= 0)
  {
    c.apply(nasa::kMsgSwingV, swing & 1);
    c.apply(nasa::kMsgSwingH, swing >> 1);
  }
  if (s.target != samsungold::kNoTemp)
    c.apply(nasa::kMsgTarget, s.target * 10);
}

void save()
{
  JsonDocument doc;
  doc["enabled"] = cfg.enabled;
  doc["control"] = cfg.control;
  doc["rx"] = cfg.rx;
  doc["idle"] = cfg.idle;
  for (const Name &n : cfg.names)
    if (n.text[0])
    {
      JsonObject o = doc["names"].add<JsonObject>();
      o["channel"] = n.channel;
      o["addr"] = n.addr;
      o["text"] = n.text;
    }
  // The units themselves, so that the cloud is told about them from the first
  // sync after a restart: it drops the features a board no longer lists.
  {
    std::lock_guard<std::mutex> guard(lock);
    for (size_t i = 0; i < indoorCount; i++)
      doc["units"].add(hex(indoor[i].address));
    // An older unit that is off goes silent: after a restart, only this says what it is.
    if (oldLine())
    {
      doc["old"]["baud"] = baud;
      for (size_t i = 0; i < indoorCount; i++)
      {
        samsungold::State s;
        if (!oldControl.last(indoor[i].address.addr, s))
          continue;
        JsonArray u = doc["old"]["units"].add<JsonArray>();
        u.add(indoor[i].address.addr);
        u.add(s.target);
        u.add(s.mode);
        u.add(s.fan);
        u.add(s.swing);
      }
    }
  }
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

/**
 * An OnOfre AC board that nobody configured works on its Grove port, commands included: it
 * speaks only when somebody asks something of a unit it has already understood.
 */
void listenByDefault()
{
#if defined(SAMSUNG_NASA_LINE_TX) && defined(SAMSUNG_NASA_LINE_RX)
  cfg.enabled = true;
  cfg.control = true;
  cfg.rx = SAMSUNG_NASA_LINE_RX;
  cfg.idle = SAMSUNG_NASA_LINE_TX;
#endif
}

void load()
{
  if (!LittleFS.exists(kFile))
  {
    listenByDefault();
    return;
  }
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
  c.control = doc["control"] | false;
  c.rx = doc["rx"] | -1;
  c.idle = doc["idle"] | -1;
#if defined(SAMSUNG_NASA_LINE_TX)
  // Test images saved "false" until a button was pressed; the panel no longer has that button.
  c.control = c.control || (c.enabled && c.idle >= 0);
#endif
  if (c.rx >= 0 && !pinOk(c.rx))
    c.rx = -1;
  if (c.idle >= 0 && (!pinOk(c.idle) || c.idle == c.rx))
    c.idle = -1;
  for (JsonObjectConst o : doc["names"].as<JsonArrayConst>())
    setName(c, o["channel"] | 0, o["addr"] | 0, o["text"] | "");
  for (JsonVariantConst u : doc["units"].as<JsonArrayConst>())
  {
    nasa::Address a;
    if (parseAddress(u | "", a) && nasa::isIndoorUnit(a))
      indoorFor(a);
  }
  for (JsonArrayConst u : doc["old"]["units"].as<JsonArrayConst>())
  {
    nasa::Address a;
    a.cls = nasa::kClassIndoor;
    a.channel = 0;
    a.addr = u[0] | 0;
    Indoor *in = indoorFor(a);
    if (!in)
      continue;
    samsungold::State s; // off, until the line says otherwise a moment later
    s.target = u[1] | samsungold::kNoTemp;
    s.mode = u[2] | 0;
    s.fan = u[3] | 0;
    s.swing = u[4] | 0;
    oldControl.remember(a.addr, s);
    applyOld(in->climate, s);
    if (samsungold::nasaFan(s.fan) >= 0)
      in->climate.apply(nasa::kMsgFan, samsungold::nasaFan(s.fan));
    oldFrames = kOldSure;
    baud = doc["old"]["baud"] | kBaud;
  }
  indoorAdded = false;
  cfg = c;
}

/**
 * Keeps the transceiver's input high. On an auto-direction transceiver a line
 * that is low, or that nothing holds, can turn its transmitter on: it then
 * holds F1/F2 and the air conditioner's units stop hearing each other.
 */
void holdIdle()
{
  if (cfg.idle < 0)
    return;
  const gpio_num_t pin = static_cast<gpio_num_t>(cfg.idle);
  gpio_set_level(pin, 1); // before it becomes an output, so that it never starts low
  pinMode(cfg.idle, OUTPUT);
  digitalWrite(cfg.idle, HIGH);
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
  {
    // Off is not a reason to let go of the line, unless something else uses the pin.
    if (cfg.idle >= 0 && !config.pinInUse(static_cast<unsigned int>(cfg.idle)))
      holdIdle();
    return;
  }
  if (cfg.rx < 0)
  {
    stopReason = "sem pino RX";
    return;
  }
  // Serial1 is also the UART of the HAN, PZEM and radar drivers. If one of them
  // already holds it, do not take it over. Ask the driver, not the GPIO matrix:
  // on the classic ESP32 the pin routing survives a software reset (an OTA).
  if (Serial1)
  {
    stopReason = "UART1 ocupada por outra funcao";
    deviceLog("nasa: UART1 ja em uso, nao comeca");
    return;
  }
  Serial1.setRxBufferSize(2048);
  if (cfg.control && cfg.idle >= 0)
  {
    // An auto-direction transceiver receives while TX idles high.
    holdIdle();
    Serial1.begin(baud, SERIAL_8E1, cfg.rx, cfg.idle);
  }
  else
  {
    holdIdle();
    Serial1.begin(baud, SERIAL_8E1, cfg.rx, -1);
    // Listen only: if the core attached a TX pin anyway, give the UART back.
    if (uartTxAttached())
    {
      Serial1.end();
      stopReason = "UART com TX: recusado";
      deviceLog("nasa: a UART ficou com TX, parado (so escuta)");
      return;
    }
  }
  listening = true;
  stopReason = "";
  baudSinceMs = millis();
  deviceLog("nasa: a escutar no GPIO%d (%lu 8E1)", cfg.rx, static_cast<unsigned long>(baud));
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
  // The transceiver may hand our own requests back: they are not a unit.
  if (p.source.cls == nasa::kClassController)
    return;
  if (Unit *u = unitFor(p.source, now))
  {
    u->lastMs = now;
    u->packets++;
  }
  if (p.dataType == nasa::kDataAck)
  {
    if (queueCount && queue[0].firstMs && p.packetNumber == queue[0].number &&
        nasa::sameAddress(p.destination, nasa::controllerAddress()) &&
        nasa::sameAddress(p.source, queue[0].to))
    {
      acked++;
      dequeue();
    }
    return;
  }
  if (nasa::isIndoorUnit(p.source))
    if (Indoor *in = indoorFor(p.source))
      for (uint8_t i = 0; i < p.count; i++)
        if (in->climate.apply(p.messages[i].number, p.messages[i].value))
          in->dirty = in->cloudDirty = true;
  if (p.source.cls == nasa::kClassOutdoor)
  {
    const auto before = meter.power;
    for (uint8_t i = 0; i < p.count; i++)
      meter.apply(p.messages[i].number, p.messages[i].value);
    if (meter.power != before)
      for (size_t i = 0; i < indoorCount; i++)
        indoor[i].cloudDirty = true;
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

/** The older protocol's readings, kept as the same thermostat a NASA unit is. */
void recordOld(const samsungold::Frame &f, uint32_t now)
{
  int value;
  oldControl.heard(f, now);
  if (samsungold::mainsCurrent(f, value))
  {
    oldCurrent = value;
    return;
  }
  if (samsungold::energySinceOn(f, value))
  {
    oldEnergy = value;
    return;
  }
  samsungold::State s;
  const bool state = samsungold::state(f, s);
  const bool room = samsungold::roomTenths(f, value);
  if (!state && !room)
    return;
  nasa::Address a;
  a.cls = nasa::kClassIndoor;
  a.channel = 0;
  a.addr = f.source;
  Indoor *in = indoorFor(a);
  if (!in)
    return;
  const nasa::Climate before = in->climate;
  if (room)
  {
    if (in->climate.power != 1 && !in->rested)
      return;
    in->climate.apply(nasa::kMsgRoom, value);
    in->roomInTenths = true;
    in->roomMs = now;
    if (in->climate.room != before.room)
      in->dirty = in->cloudDirty = true;
    return;
  }
  applyOld(in->climate, s);
  // With no air moving, the sensor of a unit that is off reads the unit itself: 37 degrees
  // on an AJ052FCJ3EH while the other room was being heated. That is not the room. On an
  // outdoor unit of its own nothing heats it any more: after a rest it does read the room.
  if (s.on)
    in->rested = false;
  else if (before.power == 1)
    in->offMs = now;
  if (!s.on && !in->rested)
  {
    in->climate.room = nasa::kUnknownTemp;
    in->roomInTenths = false;
  }
  else if (!in->roomInTenths) // whole degrees, until the finer reading arrives
    in->climate.apply(nasa::kMsgRoom, s.room * 10);
  const nasa::Climate &c = in->climate;
  if (!s.on && before.power != 0)
    indoorAdded = true; // turned off: kept, for when it is asleep
  if (c.power != before.power || c.mode != before.mode || c.fan != before.fan || c.target != before.target ||
      c.room != before.room || c.swing() != before.swing())
    in->dirty = in->cloudDirty = true;
}

/** Keeps what the line says as it came, and the older protocol's messages. */
void listenRaw(uint8_t byte, uint32_t now)
{
  std::lock_guard<std::mutex> guard(lock);
  raw[rawNext] = byte;
  rawNext = (rawNext + 1) % kRaw;
  if (rawCount < kRaw)
    rawCount++;
  oldControl.lineBusy();
  samsungold::Frame f;
  if (!oldFramer.push(byte, f))
    return;
  oldFrames++;
  if (oldLine())
    recordOld(f, now);
  for (size_t i = 0; i < oldCount; i++)
  {
    OldMessage &m = oldMessages[i];
    if (m.frame.source != f.source || m.frame.destination != f.destination || m.frame.command != f.command)
      continue;
    if (memcmp(m.frame.data, f.data, samsungold::kData) != 0)
      m.changes++;
    m.frame = f;
    m.count++;
    m.lastMs = now;
    return;
  }
  if (oldCount >= kOldMessages)
    return;
  OldMessage &m = oldMessages[oldCount++];
  m.frame = f;
  m.count = 1;
  m.lastMs = now;
}

/** Nothing understood yet, so nothing to send either: tries the other speed for a while. */
void tryOtherBaud(uint32_t now)
{
  if (!listening || packetsOk || oldFrames >= kOldSure || now - baudSinceMs < kBaudTryMs)
    return;
  baud = baud == kBaud ? kSlowBaud : kBaud;
  {
    std::lock_guard<std::mutex> guard(lock);
    oldFramer.reset();
    oldFrames = 0;
    oldCount = 0;
    rawCount = 0;
    rawNext = 0;
  }
  // Without reopening the UART, which would let go of the transceiver's input for a moment.
  Serial1.updateBaudRate(baud);
  baudSinceMs = now;
}

/** Sends the head of the queue once the bus is quiet; repeats it until the unit answers. */
void transmit(uint32_t now)
{
  if (!cfg.control || cfg.idle < 0)
    return;
  uint8_t frame[nasa::kMaxRequest];
  size_t len = 0;
  {
    std::lock_guard<std::mutex> guard(lock);
    if (!queueCount)
      return;
    Request &r = queue[0];
    if (r.firstMs && now - r.firstMs >= kGiveUpMs)
    {
      unanswered++;
      deviceLog("nasa: %s nao respondeu ao comando", hex(r.to).c_str());
      dequeue();
      return;
    }
    if (now - lastByteMs < kSilenceMs || (r.firstMs && now - r.lastMs < kRetryMs))
      return;
    if (!r.firstMs)
    {
      r.number = packetCounter++;
      if (!packetCounter)
        packetCounter = 1;
      r.firstMs = now ? now : 1;
    }
    r.lastMs = now;
    len = nasa::buildRequest(frame, sizeof(frame), r.to, r.number, r.commands, r.count);
    sent++;
  }
  if (len)
  {
    Serial1.write(frame, len);
    lastByteMs = now;
  }
}

/** The room of a unit that is off and alone on its outdoor unit. Some minutes after it is
 *  turned off the line goes silent, so it is woken once an hour to be read. Needs `lock`. */
void readRestingRoom(uint32_t now)
{
  if (indoorCount != 1)
  {
    for (size_t i = 0; i < indoorCount; i++)
      indoor[i].rested = false;
    return;
  }
  Indoor &in = indoor[0];
  if (in.climate.power != 0)
    return;
  if (!in.rested)
  {
    if (now - in.offMs < kRestMs)
      return;
    in.rested = true;
    in.roomMs = now;
    in.lookMs = now - kLookEveryMs; // at once, if it is asleep
  }
  if (!oldControl.asleep(now))
    in.lookMs = now; // it is talking: no need to wake it
  else if (now - in.lookMs >= kLookEveryMs)
  {
    in.lookMs = now;
    oldControl.lookIn();
  }
  if (in.climate.room != nasa::kUnknownTemp && now - in.roomMs >= kRoomOldMs)
  {
    in.climate.room = nasa::kUnknownTemp;
    in.dirty = in.cloudDirty = true;
  }
}

/** The older protocol's turn to speak, if there is something to say (SamsungOldControl.h). */
void transmitOld(uint32_t now)
{
  if (!cfg.control || cfg.idle < 0 || !oldLine() || Serial1.available() > 0)
    return;
  uint8_t frame[samsungold::kFrame];
  bool send;
  {
    std::lock_guard<std::mutex> guard(lock);
    readRestingRoom(now);
    const uint32_t failed = oldControl.failed();
    send = oldControl.poll(now, frame);
    if (oldControl.failed() != failed)
      deviceLog("ac: comando sem resposta (registos %lu, vezes %lu)", static_cast<unsigned long>(oldControl.registrations()),
                static_cast<unsigned long>(oldControl.turns()));
  }
  if (!send)
    return;
  Serial1.write(frame, sizeof(frame));
  lastByteMs = now;
  deviceLog("ac: enviado %02x>%02x %02x", frame[1], frame[2], frame[3]);
}

/** The same commands, for a unit of the older protocol. */
bool enqueueOld(const nasa::Address &to, const nasa::Command *commands, size_t count)
{
  samsungold::Change c;
  for (size_t i = 0; i < count; i++)
    switch (commands[i].number)
    {
    case nasa::kMsgPower: c.on = commands[i].value; break;
    case nasa::kMsgMode: c.mode = commands[i].value; break;
    case nasa::kMsgFan: c.fan = commands[i].value; break;
    case nasa::kMsgSwingV: c.swing = (c.swing < 0 ? 0 : c.swing) | (commands[i].value ? 1 : 0); break;
    case nasa::kMsgSwingH: c.swing = (c.swing < 0 ? 0 : c.swing) | (commands[i].value ? 2 : 0); break;
    case nasa::kMsgTarget: c.target = (commands[i].value + 5) / 10; break;
    default: return false;
    }
  return oldControl.request(to.addr, c, millis()) == samsungold::Controller::Refusal::NONE;
}

/** Adds a request for one indoor unit. False: control off, unknown unit or queue full. */
bool enqueue(const nasa::Address &to, const nasa::Command *commands, size_t count)
{
  std::lock_guard<std::mutex> guard(lock);
  if (!listening || !cfg.control || !count || queueCount >= kQueue)
    return false;
  bool seen = false;
  for (size_t i = 0; i < indoorCount; i++)
    seen = seen || nasa::sameAddress(indoor[i].address, to);
  if (!seen)
    return false;
  if (oldLine())
    return enqueueOld(to, commands, count);
  if (!packetsOk)
    return false; // not known yet which protocol to speak
  Request &r = queue[queueCount++];
  r = Request();
  r.to = to;
  r.count = static_cast<uint8_t>(count);
  for (size_t i = 0; i < count; i++)
    r.commands[i] = commands[i];
  return true;
}

// onofre/<chip>/ac/<channel><address>/{state,mode/set,temperature/set,fan/set}
String acTopic(const nasa::Address &a, const char *leaf)
{
  char id[5];
  snprintf(id, sizeof(id), "%02X%02X", a.channel, a.addr);
  return String("onofre/") + config.chipId + "/ac/" + id + "/" + leaf;
}

void climateJson(const Indoor &in, JsonObject o)
{
  const nasa::Climate &c = in.climate;
  o["mode"] = c.power == 0 ? "off" : nasa::modeName(c.mode);
  o["last"] = nasa::modeName(c.mode); // the mode to come back to when switched on
  o["fan"] = nasa::fanName(c.fan);
  if (c.swing() >= 0)
    o["swing"] = nasa::swingName(c.swing());
  if (c.target != nasa::kUnknownTemp)
    o["target"] = c.target / 10.0f;
  if (c.room != nasa::kUnknownTemp)
    o["current"] = c.room / 10.0f;
}

String discoveryTopic(const nasa::Address &a)
{
  char id[5];
  snprintf(id, sizeof(id), "%02X%02X", a.channel, a.addr);
  return String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/climate/" + config.chipId + "_ac_" + id + "/config";
}

void announce(const Indoor &in)
{
  char id[5];
  snprintf(id, sizeof(id), "%02X%02X", in.address.channel, in.address.addr);
  const String unique = String(config.chipId) + "_ac_" + id;
  const String state = acTopic(in.address, "state");
  JsonDocument doc;
  doc["name"] = unitName(in.address);
  doc["uniq_id"] = unique;
  doc["has_entity_name"] = true;
  JsonArray modes = doc["modes"].to<JsonArray>();
  modes.add("off");
  for (int m = 0; m <= 4; m++)
    modes.add(nasa::modeName(m));
  JsonArray fans = doc["fan_modes"].to<JsonArray>();
  for (int f = 0; f <= 4; f++)
    fans.add(nasa::fanName(f));
  doc["mode_cmd_t"] = acTopic(in.address, "mode/set");
  doc["mode_stat_t"] = state;
  doc["mode_stat_tpl"] = "{{value_json.mode}}";
  doc["temp_cmd_t"] = acTopic(in.address, "temperature/set");
  doc["temp_stat_t"] = state;
  doc["temp_stat_tpl"] = "{{value_json.target}}";
  doc["curr_temp_t"] = state;
  doc["curr_temp_tpl"] = "{{value_json.current}}";
  doc["fan_mode_cmd_t"] = acTopic(in.address, "fan/set");
  doc["fan_mode_stat_t"] = state;
  doc["fan_mode_stat_tpl"] = "{{value_json.fan}}";
  if (in.climate.swing() >= 0)
  {
    JsonArray swings = doc["swing_modes"].to<JsonArray>();
    for (int s = 0; s <= 3; s++)
      if (s < 2 || in.climate.swingH >= 0)
        swings.add(nasa::swingName(s));
    doc["swing_mode_cmd_t"] = acTopic(in.address, "swing/set");
    doc["swing_mode_stat_t"] = state;
    doc["swing_mode_stat_tpl"] = "{{value_json.swing}}";
  }
  doc["min_temp"] = nasa::kMinTarget / 10;
  doc["max_temp"] = nasa::kMaxTarget / 10;
  doc["temp_step"] = 1;
  doc["avty_t"] = config.healthTopic;
  JsonObject dev = doc["dev"].to<JsonObject>();
  dev["ids"] = String("OnOfre-") + config.chipId;
  dev["name"] = config.nodeId;
  dev["mf"] = "OnOfre Portugal";
  dev["sw"] = String(VERSION);
  String payload;
  serializeJson(doc, payload);
  publishOnMqtt(discoveryTopic(in.address).c_str(), payload.c_str(), false);
}

void subscribeUnit(const nasa::Address &a)
{
  subscribeOnMqtt(acTopic(a, "mode/set").c_str());
  subscribeOnMqtt(acTopic(a, "temperature/set").c_str());
  subscribeOnMqtt(acTopic(a, "fan/set").c_str());
  subscribeOnMqtt(acTopic(a, "swing/set").c_str());
}

/** Tells the broker about units that are new or changed. */
void publishClimate()
{
  if (!cfg.control || !mqttConnected())
    return;
  bool due = false;
  for (size_t i = 0; i < indoorCount; i++)
    due = due || (indoor[i].climate.known() && (indoor[i].dirty || !indoor[i].announced)); // new louvers come with dirty
  if (!due || !config.tryBeginFeatureAccess("nasa"))
    return;
  for (size_t i = 0; i < indoorCount; i++)
  {
    Indoor &in = indoor[i];
    if (!in.climate.known())
      continue;
    // A unit that starts talking about its louvers is announced again, with them.
    const int8_t louvers = static_cast<int8_t>((in.climate.swingV >= 0 ? 1 : 0) | (in.climate.swingH >= 0 ? 2 : 0));
    if (!in.announced || in.louvers != louvers)
    {
      in.louvers = louvers;
      announce(in);
      subscribeUnit(in.address);
      in.announced = true;
      in.dirty = true;
    }
    if (in.dirty)
    {
      JsonDocument doc;
      climateJson(in, doc.to<JsonObject>());
      String payload;
      serializeJson(doc, payload);
      if (publishOnMqtt(acTopic(in.address, "state").c_str(), payload.c_str(), true))
        in.dirty = false;
    }
  }
  config.endFeatureAccess();
}

/** The feature's id in the cloud: 5027560ac0001. */
String cloudId(const nasa::Address &a)
{
  char id[8];
  snprintf(id, sizeof(id), "ac%02x%02x", a.channel, a.addr);
  return String(config.chipId) + id;
}

String cloudTopic(const nasa::Address &a, const char *leaf)
{
  return String(config.cloudIOUsername) + "/" + config.chipId + "/climate/" + cloudId(a) + "/" + leaf;
}

/** What the cloud is told: the unit, and what the whole system draws (the bus
 *  has no figure per unit). */
String cloudState(const Indoor &in)
{
  JsonDocument doc;
  climateJson(in, doc.to<JsonObject>());
  if (meter.power >= 0)
    doc["systemPower"] = meter.power;
  String payload;
  serializeJson(doc, payload);
  return payload;
}

/** Tells CloudIO about units that are new to the session or changed. The room's
 *  temperature and the power drawn move all day long: they go at most once a minute. */
void publishCloud(uint32_t now)
{
  constexpr uint32_t kReadingsMs = 60000;
  if (!cfg.control || !cloudIOConnected())
    return;
  auto due = [now](const Indoor &in)
  {
    if (!in.cloudSubscribed)
      return true;
    if (!in.cloudDirty || !in.climate.known())
      return false;
    const nasa::Climate &a = in.climate, &b = in.cloudClimate;
    return a.power != b.power || a.mode != b.mode || a.fan != b.fan || a.target != b.target ||
           a.swing() != b.swing() ||
           now - in.cloudMs >= kReadingsMs;
  };
  bool any = false;
  for (size_t i = 0; i < indoorCount; i++)
    any = any || due(indoor[i]);
  if (!any || !config.tryBeginFeatureAccess("nasa"))
    return;
  for (size_t i = 0; i < indoorCount && config.cloudIOUsername[0]; i++)
  {
    Indoor &in = indoor[i];
    if (!due(in))
      continue;
    if (!in.cloudSubscribed)
    {
      subscribeOnMqttCloudIO(cloudTopic(in.address, "set").c_str());
      in.cloudSubscribed = true;
    }
    if (!in.climate.known())
      continue;
    notifyStateToCloudIO(cloudTopic(in.address, "status").c_str(), cloudState(in).c_str());
    in.cloudDirty = false;
    in.cloudClimate = in.climate;
    in.cloudMs = now;
  }
  config.endFeatureAccess();
}

/** The bus commands of {"mode","temperature","fan"}, any of them absent. */
size_t commandsFrom(JsonVariantConst json, nasa::Command *commands)
{
  size_t count = 0;
  if (!json["mode"].isNull())
    count += nasa::modeCommands(json["mode"] | "", commands);
  if (!json["temperature"].isNull())
    count += nasa::targetCommands(json["temperature"] | 0.0f, commands + count);
  if (!json["fan"].isNull() && count < nasa::kMaxRequestMessages)
    count += nasa::fanCommands(json["fan"] | "", commands + count);
  if (!json["swing"].isNull() && count + 2 <= nasa::kMaxRequestMessages)
    count += nasa::swingCommands(json["swing"] | "", commands + count);
  return count;
}
} // namespace

void samsungNasaCloudReset()
{
  for (size_t i = 0; i < indoorCount; i++)
  {
    indoor[i].cloudSubscribed = false;
    indoor[i].cloudDirty = true;
    indoor[i].cloudMs = millis() - 60000; // the first state of a session goes at once
  }
}

void samsungNasaFeatureJson(JsonArray features)
{
  if (!samsungNasaControlEnabled())
    return;
  std::lock_guard<std::mutex> guard(lock);
  for (size_t i = 0; i < indoorCount; i++)
  {
    const Indoor &in = indoor[i];
    JsonObject o = features.add<JsonObject>();
    o["id"] = cloudId(in.address);
    o["name"] = unitName(in.address);
    o["family"] = "CLIMATE";
    o["driver"] = "SAMSUNG_AC";
    if (!in.climate.known())
      continue; // not heard since the restart: the cloud keeps what it had
    o["state"] = cloudState(in);
  }
}

bool samsungNasaHandleCloud(const char *topic, const char *payload)
{
  for (size_t i = 0; i < indoorCount; i++)
  {
    const nasa::Address a = indoor[i].address;
    if (cloudTopic(a, "set") != topic)
      continue;
    nasa::Command commands[nasa::kMaxRequestMessages];
    size_t count = 0;
    JsonDocument doc;
    if (payload[0] == '{')
    {
      if (deserializeJson(doc, payload) == DeserializationError::Ok)
        count = commandsFrom(doc.as<JsonVariantConst>(), commands);
    }
    // An app older than the air conditioner only knows on and off.
    else if (strcmp(payload, "0") == 0 || strcasecmp(payload, "off") == 0)
      count = nasa::modeCommands("off", commands);
    else if (strcmp(payload, "100") == 0 || strcasecmp(payload, "on") == 0)
      count = nasa::modeCommands("on", commands);
    enqueue(a, commands, count);
    return true;
  }
  return false;
}

void samsungNasaMqttReset()
{
  // A new session knows nothing: announce, subscribe and publish again.
  for (size_t i = 0; i < indoorCount; i++)
    indoor[i].announced = false;
}

bool samsungNasaControlEnabled() { return cfg.enabled && cfg.control; }

bool samsungNasaHasScreen()
{
#if defined(SAMSUNG_NASA_LINE_TX)
  return cfg.enabled; // an OnOfre AC board: the screen also says that it is waiting
#else
  return samsungNasaControlEnabled();
#endif
}

bool samsungNasaHandleMqtt(const char *topic, const char *payload)
{
  for (size_t i = 0; i < indoorCount; i++)
  {
    const nasa::Address a = indoor[i].address;
    nasa::Command commands[nasa::kMaxRequestMessages];
    size_t count = 0;
    if (acTopic(a, "mode/set") == topic)
      count = nasa::modeCommands(payload, commands);
    else if (acTopic(a, "temperature/set") == topic)
      count = nasa::targetCommands(atof(payload), commands);
    else if (acTopic(a, "fan/set") == topic)
      count = nasa::fanCommands(payload, commands);
    else if (acTopic(a, "swing/set") == topic)
      count = nasa::swingCommands(payload, commands);
    else
      continue;
    enqueue(a, commands, count);
    return true;
  }
  return false;
}

int samsungNasaCommand(JsonVariantConst json)
{
  nasa::Address to;
  if (!parseAddress(json["unit"] | "", to))
    return 2;
  nasa::Command commands[nasa::kMaxRequestMessages];
  const size_t count = commandsFrom(json, commands);
  return enqueue(to, commands, count) ? 0 : 3;
}

void samsungNasaPowerOn()
{
#if defined(SAMSUNG_NASA_LINE_TX) && defined(SAMSUNG_NASA_LINE_RX)
  // Pull-ups, not outputs: nobody has said yet how the transceiver is wired.
  pinMode(SAMSUNG_NASA_LINE_TX, INPUT_PULLUP);
  pinMode(SAMSUNG_NASA_LINE_RX, INPUT_PULLUP);
#endif
}

void samsungNasaLoadConfig()
{
  load();
  if (cfg.enabled)
    holdIdle();
}

void samsungNasaSetup()
{
  start();
}

void samsungNasaLoop()
{
  if (hasForget)
  {
    hasForget = false;
    if (dropIndoor(forgetUnit))
    {
      setName(cfg, forgetUnit.channel, forgetUnit.addr, "");
      save();
      if (mqttConnected())
        publishOnMqtt(discoveryTopic(forgetUnit).c_str(), "", false); // Home Assistant drops it
      config.requestCloudIOSync(); // and the cloud, which keeps only what the board lists
      deviceLog("nasa: unidade %s retirada", hex(forgetUnit).c_str());
    }
  }
  if (hasPending)
  {
    hasPending = false;
    // A new name needs no restart of the bus.
    const bool restart = pending.enabled != cfg.enabled || pending.control != cfg.control ||
                         pending.rx != cfg.rx || pending.idle != cfg.idle;
    {
      std::lock_guard<std::mutex> guard(lock);
      cfg = pending;
      if (restart)
        queueCount = 0;
    }
    save();
    if (restart)
      start();
    samsungNasaMqttReset(); // Home Assistant takes the names from the announcement
    samsungNasaCloudReset();
    config.requestCloudIOSync(); // and the cloud from the list of features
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
    lastByteMs = now;
    listenRaw(static_cast<uint8_t>(c), now);
    handle(framer.push(static_cast<uint8_t>(c)), now);
  }
  transmit(now);
  transmitOld(now);
  tryOtherBaud(now);
  if (indoorAdded)
  {
    indoorAdded = false;
    save();
    if (cfg.control)
      config.requestCloudIOSync();
  }
  publishClimate();
  publishCloud(now);
}

int samsungNasaQueueConfig(JsonVariantConst json)
{
  if (!json["forget"].isNull())
  {
    // Any indoor address, the ones no unit can have included: a list stored before may hold one.
    nasa::Address unit;
    if (hasForget || !parseAddress(json["forget"] | "", unit) || unit.cls != nasa::kClassIndoor)
      return 2;
    forgetUnit = unit;
    hasForget = true;
    return 0;
  }
  Cfg c = hasPending ? pending : cfg;
  if (!json["enabled"].isNull())
    c.enabled = json["enabled"].as<bool>();
  if (!json["control"].isNull())
    c.control = json["control"].as<bool>();
  if (!json["rx"].isNull())
    c.rx = json["rx"].as<int>();
  if (!json["idle"].isNull())
    c.idle = json["idle"].as<int>();
  if (!json["name"].isNull())
  {
    nasa::Address unit;
    if (!parseAddress(json["name"]["unit"] | "", unit) || !nasa::isIndoorUnit(unit) ||
        !setName(c, unit.channel, unit.addr, json["name"]["text"] | ""))
      return 2;
  }
  if (c.rx >= 0 && !pinOk(c.rx))
    return 2;
  if (c.idle >= 0 && !pinOk(c.idle))
    return 2;
  if (c.rx >= 0 && c.rx == c.idle)
    return 5;
  if (c.control && c.idle < 0)
    return 2;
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
  root["control"] = cfg.control;
  root["line"] = String(baud) + (cfg.control ? " 8E1, escuta e comandos" : " 8E1, so escuta");
  root["protocol"] = packetsOk ? "nasa" : oldLine() ? "antigo" : "desconhecido";

  std::lock_guard<std::mutex> guard(lock);
  root["bytes"] = bytes;
  root["packets"] = packetsOk;
  root["droppedBytes"] = framer.droppedBytes();
  JsonObject err = root["errors"].to<JsonObject>();
  for (size_t i = 1; i < sizeof(errors) / sizeof(errors[0]); i++)
    if (errors[i])
      err[nasa::parseName(static_cast<nasa::Parse>(i))] = errors[i];

  root["sent"] = sent + oldControl.sent();
  root["acked"] = acked + oldControl.acked();
  root["unanswered"] = unanswered + oldControl.failed();
  if (meter.power >= 0)
    root["outdoor"]["power"] = meter.power;
  if (meter.energy >= 0)
    root["outdoor"]["energy"] = meter.energy;
  if (oldLine() && oldCurrent >= 0)
    root["outdoor"]["current"] = oldCurrent / 10.0f;
  if (oldLine() && oldEnergy > 0)
    root["outdoor"]["sinceOn"] = oldEnergy / 10.0f; // kWh
  JsonArray climate = root["climate"].to<JsonArray>();
  for (size_t i = 0; i < indoorCount; i++)
  {
    JsonObject o = climate.add<JsonObject>();
    o["unit"] = hex(indoor[i].address);
    o["name"] = unitName(indoor[i].address);
    if (indoor[i].climate.known())
      climateJson(indoor[i], o);
  }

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

  // Only while it is not NASA: on a known line these would be noise.
  if (!packetsOk)
  {
    JsonObject old = root["old"].to<JsonObject>();
    old["frames"] = oldFrames;
    JsonObject talk = old["control"].to<JsonObject>();
    talk["invites"] = oldControl.invites();
    talk["registrations"] = oldControl.registrations();
    talk["turns"] = oldControl.turns();
    talk["waiting"] = oldControl.pending();
    talk["locked"] = oldControl.locked(now);
    talk["error"] = oldControl.error();
    talk["asleep"] = oldControl.asleep(now);
    JsonArray rooms = old["units"].to<JsonArray>();
    JsonArray list = old["messages"].to<JsonArray>();
    for (size_t i = 0; i < oldCount; i++)
    {
      const OldMessage &m = oldMessages[i];
      char text[2 * samsungold::kData + 1];
      for (size_t k = 0; k < samsungold::kData; k++)
        snprintf(text + 2 * k, 3, "%02x", m.frame.data[k]);
      char head[9];
      snprintf(head, sizeof(head), "%02x>%02x %02x", m.frame.source, m.frame.destination, m.frame.command);
      JsonObject o = list.add<JsonObject>();
      o["msg"] = head;
      o["data"] = text;
      o["count"] = m.count;
      o["changes"] = m.changes;
      o["agoS"] = (now - m.lastMs) / 1000;
      samsungold::State s;
      if (!samsungold::state(m.frame, s))
        continue;
      JsonObject room = rooms.add<JsonObject>();
      room["unit"] = m.frame.source;
      room["on"] = s.on;
      if (s.target != samsungold::kNoTemp)
        room["target"] = s.target;
      room["room"] = s.room;
      room["mode"] = s.mode;
    }
    String bytesHeard;
    bytesHeard.reserve(2 * rawCount);
    for (size_t i = 0; i < rawCount; i++)
    {
      char two[3];
      snprintf(two, sizeof(two), "%02x", raw[(rawNext + kRaw - rawCount + i) % kRaw]);
      bytesHeard += two;
    }
    root["raw"] = bytesHeard;
  }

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
