#include "Features.h"
#include "MideaAc.h"
#if defined(ESP32) && defined(MIDEA_AC)
#include "ConfigOnofre.h"
#include "DeviceLog.h"
#include "Constants.h"
#include "Mqtt.h"
#include "MideaUart.h"
#include "CloudIO.h"
#include <LittleFS.h>
#include <WiFi.h>
#include <mutex>

extern ConfigOnofre config;

namespace
{
const char *kFile = "/midea.json";
const char *kTmp = "/midea.tmp";
constexpr uint32_t kBaud = 9600;
constexpr uint32_t kGapMs = 1000;          // between two frames of ours
constexpr uint32_t kAnswerMs = 2000;       // how long an answer is waited for
constexpr uint32_t kPollMs = 5000;         // status requests
constexpr uint32_t kNetworkMs = 120000;    // "the module is on the network"
constexpr uint32_t kSilentMs = 30000;      // no status for this long: not connected
constexpr uint32_t kFrameQuietMs = 60;     // a frame's bytes come together
constexpr uint8_t kCommandTries = 3;
constexpr size_t kNameSize = 41;           // 40 bytes: 20 accented letters
constexpr size_t kRecent = 12;
constexpr size_t kRecentBytes = 48;

struct Cfg
{
  bool enabled = false;
  bool control = false; // send commands; without it only the status is asked for
  bool beep = true;     // the unit beeps when it takes a command
  int8_t rx = -1;
  int8_t tx = -1;
  char name[kNameSize] = "";
};

struct Recent
{
  uint32_t ms = 0;
  bool sent = false;
  uint8_t len = 0;
  uint8_t bytes[kRecentBytes] = {};
};

// The web task reads and asks; the main loop owns the UART. Under `lock`: cfg,
// status, wanted, the counters and `recent`.
std::mutex lock;
Cfg cfg;
Cfg pending;
volatile bool hasPending = false;
bool listening = false;
const char *stopReason = "desligado";

midea::Framer framer;
midea::Status status;
midea::Status published;
midea::Change wanted;      // asked for and not yet sent
midea::Change sending;     // sent and not yet answered
uint8_t sendingTries = 0;
uint8_t protocol = 0;      // as the unit writes it in its own frames
uint8_t queryId = 0;
bool pollNow = false;
bool networkAsked = false;
enum class Waiting : uint8_t { NOTHING, STATUS, COMMAND } waiting = Waiting::NOTHING;
uint32_t sentMs = 0;
uint32_t polledMs = 0;
uint32_t networkMs = 0;
bool networkSaid = false;
uint32_t lastByteMs = 0;
uint32_t statusMs = 0;

uint32_t bytesIn = 0;
uint32_t framesIn = 0;
uint32_t badCrc = 0;
uint32_t queries = 0;
uint32_t commandsSent = 0;
uint32_t commandsAnswered = 0;
uint32_t commandsLost = 0;
Recent recent[kRecent];
size_t recentNext = 0;
size_t recentCount = 0;

bool announced = false;
bool dirty = false;
bool saidOnline = false;

bool cloudSubscribed = false;
bool cloudListed = false; // the cloud has been told that there is a unit
bool cloudDirty = false;
uint32_t cloudMs = 0;
midea::Status cloudStatus; // what the cloud was last told

bool online(uint32_t now) { return listening && status.known && now - statusMs < kSilentMs; }

String unitName() { return cfg.name[0] ? String(cfg.name) : String("Ar condicionado"); }

bool pinOk(int p) { return p >= 0 && config.validOutputPin(static_cast<unsigned int>(p)); }

void save()
{
  JsonDocument doc;
  doc["enabled"] = cfg.enabled;
  doc["control"] = cfg.control;
  doc["beep"] = cfg.beep;
  doc["rx"] = cfg.rx;
  doc["tx"] = cfg.tx;
  if (cfg.name[0])
    doc["name"] = cfg.name;
  File f = LittleFS.open(kTmp, "w");
  if (!f)
  {
    deviceLog("midea: nao foi possivel guardar");
    return;
  }
  serializeJson(doc, f);
  f.close();
  LittleFS.remove(kFile);
  LittleFS.rename(kTmp, kFile);
}

/** An empty text goes back to the usual name. */
bool setName(Cfg &c, const char *text)
{
  const size_t len = strlen(text);
  if (len >= kNameSize)
    return false;
  for (size_t i = 0; i < len; i++)
    if (static_cast<uint8_t>(text[i]) < 0x20)
      return false;
  memcpy(c.name, text, len + 1);
  return true;
}

void load()
{
  if (!LittleFS.exists(kFile))
  {
#if defined(MIDEA_LINE_RX) && defined(MIDEA_LINE_TX)
    // A board made for this plug works as soon as it is wired, commands included.
    cfg.enabled = cfg.control = true;
    cfg.rx = MIDEA_LINE_RX;
    cfg.tx = MIDEA_LINE_TX;
#endif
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
  c.beep = doc["beep"] | true;
  const int rx = doc["rx"] | -1, tx = doc["tx"] | -1;
  if (pinOk(rx) && pinOk(tx) && rx != tx)
  {
    c.rx = static_cast<int8_t>(rx);
    c.tx = static_cast<int8_t>(tx);
  }
  setName(c, doc["name"] | "");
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
  {
    std::lock_guard<std::mutex> guard(lock);
    status = midea::Status();
    wanted = sending = midea::Change();
    framer = midea::Framer();
    waiting = Waiting::NOTHING;
    networkSaid = false;
    protocol = 0;
  }
  if (!cfg.enabled)
    return;
  if (cfg.rx < 0 || cfg.tx < 0)
  {
    stopReason = "sem pinos RX e TX";
    return;
  }
  // Serial1 is also the UART of the Samsung bus and of the HAN, PZEM and radar
  // drivers. If one of them already holds it, do not take it over.
  if (Serial1)
  {
    stopReason = "UART1 ocupada por outra funcao";
    deviceLog("midea: UART1 ja em uso, nao comeca");
    return;
  }
  Serial1.setRxBufferSize(1024);
  Serial1.begin(kBaud, SERIAL_8N1, cfg.rx, cfg.tx);
  listening = true;
  sentMs = polledMs = millis();
  pollNow = true;
  deviceLog("midea: a falar em rx %d tx %d", cfg.rx, cfg.tx);
}

/** Needs `lock`. */
void remember(const uint8_t *data, size_t len, bool sent)
{
  Recent &r = recent[recentNext];
  r.ms = millis();
  r.sent = sent;
  r.len = static_cast<uint8_t>(len);
  memcpy(r.bytes, data, len < kRecentBytes ? len : kRecentBytes);
  recentNext = (recentNext + 1) % kRecent;
  if (recentCount < kRecent)
    recentCount++;
}

/** Needs `lock`. */
void sendFrame(uint8_t type, const uint8_t *payload, size_t len, uint32_t now)
{
  uint8_t frame[midea::kMaxFrame];
  const size_t n = midea::buildFrame(frame, sizeof(frame), protocol, type, payload, len);
  if (!n)
    return;
  Serial1.write(frame, n);
  sentMs = now;
  remember(frame, n, true);
}

/** Needs `lock`. */
void sendNetwork(uint8_t type, uint32_t now)
{
  uint8_t p[midea::kNetworkSize];
  const IPAddress a = WiFi.localIP();
  const uint8_t ip[4] = {a[0], a[1], a[2], a[3]};
  const int rssi = WiFi.RSSI();
  midea::networkPayload(p, WiFi.isConnected(), rssi > -63 ? 4 : rssi > -75 ? 3 : rssi > -88 ? 2 : 1, ip);
  sendFrame(type, p, sizeof(p), now);
}

/** Needs `lock`. */
void handleFrame(uint32_t now)
{
  framesIn++;
  if (!framer.crcOk())
    badCrc++;
  protocol = framer.protocol();
  remember(framer.data(), framer.size(), false);
  if (framer.type() == midea::kTypeNetworkQuery)
  {
    networkAsked = true;
    return;
  }
  midea::Status fresh;
  if (!midea::parseStatus(framer.payload(), framer.payloadSize(), fresh))
  {
    // A notice (A0, A1...) in a layout that varies between units: ask for the
    // status rather than guess at it.
    if (framer.type() == midea::kTypeNotify)
      pollNow = true;
    return;
  }
  if (!status.known)
    deviceLog("midea: o aparelho respondeu");
  statusMs = now;
  if (!status.sameAs(fresh))
    dirty = cloudDirty = true;
  status = fresh;
  // The answer to a status request sent before the command says nothing of it.
  if (waiting == Waiting::COMMAND && framer.type() == midea::kTypeControl)
  {
    commandsAnswered++;
    sending = midea::Change();
    waiting = Waiting::NOTHING;
    pollNow = true;
  }
  else if (waiting == Waiting::STATUS)
    waiting = Waiting::NOTHING;
}

/** One frame at a time: a command first, then what keeps the talk going. */
void talk(uint32_t now)
{
  std::lock_guard<std::mutex> guard(lock);
  if (waiting != Waiting::NOTHING && now - sentMs >= kAnswerMs)
  {
    if (waiting == Waiting::COMMAND)
    {
      if (sendingTries >= kCommandTries)
      {
        commandsLost++;
        sending = midea::Change();
        deviceLog("midea: comando sem resposta");
      }
      else
      {
        // What came in meanwhile goes on top.
        sending.merge(wanted);
        wanted = sending;
      }
    }
    waiting = Waiting::NOTHING;
  }
  if (waiting != Waiting::NOTHING || now - sentMs < kGapMs)
    return;
  if (networkAsked)
  {
    networkAsked = false;
    sendNetwork(midea::kTypeNetworkQuery, now);
    return;
  }
  if (wanted.any() && cfg.control && status.known)
  {
    const bool again = sending.any();
    sendingTries = again ? sendingTries + 1 : 1;
    sending = wanted;
    wanted = midea::Change();
    uint8_t p[midea::kControlSize];
    midea::controlPayload(p, status, sending, cfg.beep);
    sendFrame(midea::kTypeControl, p, sizeof(p), now);
    commandsSent++;
    waiting = Waiting::COMMAND;
    return;
  }
  if (!networkSaid || now - networkMs >= kNetworkMs)
  {
    networkSaid = true;
    networkMs = now;
    sendNetwork(midea::kTypeNetwork, now);
    return;
  }
  if (pollNow || now - polledMs >= kPollMs)
  {
    pollNow = false;
    polledMs = now;
    uint8_t p[midea::kQuerySize];
    midea::queryPayload(p, queryId++);
    sendFrame(midea::kTypeQuery, p, sizeof(p), now);
    queries++;
    waiting = Waiting::STATUS;
  }
}

void climateJson(const midea::Status &s, JsonObject o)
{
  o["mode"] = s.power ? midea::modeName(s.mode) : "off";
  o["last"] = midea::modeName(s.mode); // the mode to come back to when switched on
  o["fan"] = midea::fanName(s.fan);
  o["swing"] = midea::swingName(s.swing);
  if (s.target != midea::kUnknownTemp)
    o["target"] = s.target / 10.0f;
  if (s.indoor != midea::kUnknownTemp)
    o["current"] = s.indoor / 10.0f;
  if (s.outdoor != midea::kUnknownTemp)
    o["outdoor"] = s.outdoor / 10.0f;
}

// onofre/<chip>/ac/midea/{state,available,mode/set,temperature/set,fan/set,swing/set}
String acTopic(const char *leaf) { return String("onofre/") + config.chipId + "/ac/midea/" + leaf; }

void announce()
{
  const String unique = String(config.chipId) + "_ac_midea";
  const String state = acTopic("state");
  JsonDocument doc;
  doc["name"] = unitName();
  doc["uniq_id"] = unique;
  doc["has_entity_name"] = true;
  JsonArray modes = doc["modes"].to<JsonArray>();
  for (const char *m : midea::kModes)
    modes.add(m);
  JsonArray fans = doc["fan_modes"].to<JsonArray>();
  for (const midea::Fan &f : midea::kFans)
    fans.add(f.name);
  doc["mode_stat_t"] = state;
  doc["mode_stat_tpl"] = "{{value_json.mode}}";
  doc["temp_stat_t"] = state;
  doc["temp_stat_tpl"] = "{{value_json.target}}";
  doc["curr_temp_t"] = state;
  doc["curr_temp_tpl"] = "{{value_json.current}}";
  doc["fan_mode_stat_t"] = state;
  doc["fan_mode_stat_tpl"] = "{{value_json.fan}}";
  doc["mode_cmd_t"] = acTopic("mode/set");
  doc["temp_cmd_t"] = acTopic("temperature/set");
  doc["fan_mode_cmd_t"] = acTopic("fan/set");
  JsonArray swings = doc["swing_modes"].to<JsonArray>();
  for (const char *s : {"off", "vertical", "horizontal", "both"})
    swings.add(s);
  doc["swing_mode_stat_t"] = state;
  doc["swing_mode_stat_tpl"] = "{{value_json.swing}}";
  doc["swing_mode_cmd_t"] = acTopic("swing/set");
  doc["min_temp"] = midea::kMinTarget / 10;
  doc["max_temp"] = midea::kMaxTarget / 10;
  doc["temp_step"] = 0.5;
  doc["avty_mode"] = "all";
  JsonArray avty = doc["avty"].to<JsonArray>();
  JsonObject board = avty.add<JsonObject>();
  board["t"] = config.healthTopic;
  board["pl_avail"] = constantsMqtt::availablePayload;
  board["pl_not_avail"] = constantsMqtt::unavailablePayload;
  JsonObject unit = avty.add<JsonObject>();
  unit["t"] = acTopic("available");
  unit["pl_avail"] = constantsMqtt::availablePayload;
  unit["pl_not_avail"] = constantsMqtt::unavailablePayload;
  JsonObject dev = doc["dev"].to<JsonObject>();
  dev["ids"] = String("OnOfre-") + config.chipId;
  dev["name"] = config.nodeId;
  dev["mf"] = "OnOfre Portugal";
  dev["sw"] = String(VERSION);
  String payload;
  serializeJson(doc, payload);
  const String topic = String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/climate/" + unique + "/config";
  publishOnMqtt(topic.c_str(), payload.c_str(), false);
  subscribeOnMqtt(acTopic("mode/set").c_str());
  subscribeOnMqtt(acTopic("temperature/set").c_str());
  subscribeOnMqtt(acTopic("fan/set").c_str());
  subscribeOnMqtt(acTopic("swing/set").c_str());
}

/** Tells the broker what is new or changed. Home Assistant gets the unit only with
 *  commands on: its climate entity has no read-only form. */
void publish(uint32_t now)
{
  if (!cfg.control || !mqttConnected())
    return;
  const bool alive = online(now);
  // Nothing to announce until the unit has answered once.
  if (!status.known || (announced && !dirty && alive == saidOnline))
    return;
  if (!config.tryBeginFeatureAccess("midea"))
    return;
  if (!announced)
  {
    announce();
    announced = true;
    dirty = true;
    saidOnline = !alive;
  }
  if (alive != saidOnline && publishOnMqtt(acTopic("available").c_str(), alive ? constantsMqtt::availablePayload : constantsMqtt::unavailablePayload, true))
    saidOnline = alive;
  if (dirty)
  {
    JsonDocument doc;
    climateJson(status, doc.to<JsonObject>());
    String payload;
    serializeJson(doc, payload);
    if (publishOnMqtt(acTopic("state").c_str(), payload.c_str(), true))
      dirty = false;
  }
  config.endFeatureAccess();
}

/** The feature's id in the cloud, in the same form as the units of the Samsung bus. */
String cloudId() { return String(config.chipId) + "ac0000"; }

String cloudTopic(const char *leaf)
{
  return String(config.cloudIOUsername) + "/" + config.chipId + "/climate/" + cloudId() + "/" + leaf;
}

/** `min` and `silent` say what this unit has that a Samsung one has not. */
String cloudState(const midea::Status &s)
{
  JsonDocument doc;
  climateJson(s, doc.to<JsonObject>());
  doc["min"] = midea::kMinTarget / 10;
  doc["silent"] = true;
  String payload;
  serializeJson(doc, payload);
  return payload;
}

/** A change goes at once; the temperatures alone, at most once a minute. */
void publishCloud(uint32_t now)
{
  constexpr uint32_t kReadingsMs = 60000;
  if (!cfg.control || !status.known || !cloudIOConnected())
    return;
  if (!cloudListed)
  {
    cloudListed = true;
    config.requestCloudIOSync(); // first answer since the start: the list now has the unit
  }
  const midea::Status &a = status, &b = cloudStatus;
  const bool changed = a.power != b.power || a.mode != b.mode || a.fan != b.fan || a.target != b.target;
  if (cloudSubscribed && !(cloudDirty && (changed || now - cloudMs >= kReadingsMs)))
    return;
  if (!config.tryBeginFeatureAccess("midea"))
    return;
  if (config.cloudIOUsername[0])
  {
    if (!cloudSubscribed)
    {
      subscribeOnMqttCloudIO(cloudTopic("set").c_str());
      cloudSubscribed = true;
    }
    notifyStateToCloudIO(cloudTopic("status").c_str(), cloudState(status).c_str());
    cloudDirty = false;
    cloudStatus = status;
    cloudMs = now;
  }
  config.endFeatureAccess();
}

/** 0 queued, 2 nothing in it that can be done, 3 refused. */
int ask(const midea::Change &c)
{
  if (!c.any())
    return 2;
  std::lock_guard<std::mutex> guard(lock);
  if (!cfg.control || !online(millis()))
    return 3;
  wanted.merge(c);
  return 0;
}

bool modeChange(midea::Change &c, const char *name)
{
  const int mode = strcmp(name, "on") == 0 ? midea::kOnAsBefore : midea::modeValue(name);
  if (mode < 0)
    return false;
  c.mode = static_cast<int8_t>(mode);
  return true;
}
} // namespace

bool mideaAcEnabled() { return cfg.enabled; }

void mideaAcMqttReset() { announced = false; }

int mideaAcCommand(JsonVariantConst json)
{
  midea::Change c;
  if (!json["mode"].isNull() && !modeChange(c, json["mode"] | ""))
    return 2;
  if (!json["temperature"].isNull() && !midea::setTarget(c, json["temperature"] | 0.0f))
    return 2;
  if (!json["fan"].isNull() && !(c.fan = midea::fanValue(json["fan"] | "")))
    return 2;
  if (!json["swing"].isNull() && (c.swing = midea::swingValue(json["swing"] | "")) < 0)
    return 2;
  return ask(c);
}

void mideaAcCloudReset()
{
  cloudSubscribed = false;
  cloudDirty = true;
}

void mideaAcFeatureJson(JsonArray features)
{
  // Listed from the start, answered or not: the cloud drops what a board no longer lists.
  if (!cfg.enabled || !cfg.control)
    return;
  std::lock_guard<std::mutex> guard(lock);
  JsonObject o = features.add<JsonObject>();
  o["id"] = cloudId();
  o["name"] = unitName();
  o["family"] = "CLIMATE";
  // To CloudIO and the apps this is "an air conditioner read by an OnOfre board": the
  // Samsung bus came first and named it, and apps already installed know no other.
  o["driver"] = "SAMSUNG_AC";
  if (status.known)
    o["state"] = cloudState(status);
}

bool mideaAcHandleCloud(const char *topic, const char *payload)
{
  if (!cfg.enabled || cloudTopic("set") != topic)
    return false;
  JsonDocument doc;
  if (payload[0] == '{')
  {
    if (deserializeJson(doc, payload) != DeserializationError::Ok)
      return true;
  }
  // An app older than the air conditioner only knows on and off.
  else if (strcmp(payload, "0") == 0 || strcasecmp(payload, "off") == 0)
    doc["mode"] = "off";
  else if (strcmp(payload, "100") == 0 || strcasecmp(payload, "on") == 0)
    doc["mode"] = "on";
  if (mideaAcCommand(doc.as<JsonVariantConst>()) != 0)
    cloudDirty = true, cloudStatus = midea::Status(); // refused: the apps get the real state back
  return true;
}

bool mideaAcHandleMqtt(const char *topic, const char *payload)
{
  if (!cfg.enabled)
    return false;
  midea::Change c;
  if (acTopic("mode/set") == topic)
    modeChange(c, payload);
  else if (acTopic("temperature/set") == topic)
    midea::setTarget(c, atof(payload));
  else if (acTopic("fan/set") == topic)
    c.fan = midea::fanValue(payload);
  else if (acTopic("swing/set") == topic)
    c.swing = midea::swingValue(payload);
  else
    return false;
  ask(c);
  return true;
}

void mideaAcLoadConfig() { load(); }

void mideaAcSetup() { start(); }

void mideaAcLoop()
{
  if (hasPending)
  {
    // A new name or the beep needs no restart of the line.
    bool restart;
    {
      std::lock_guard<std::mutex> guard(lock);
      hasPending = false;
      restart = pending.enabled != cfg.enabled || pending.rx != cfg.rx || pending.tx != cfg.tx;
      cfg = pending;
      if (!cfg.control)
        wanted = midea::Change();
    }
    save();
    if (restart)
      start();
    mideaAcMqttReset(); // Home Assistant takes the name from the announcement
    mideaAcCloudReset();
    config.requestCloudIOSync(); // and the cloud from the list of features
  }
  if (!listening)
    return;
  const uint32_t now = millis();
  {
    std::lock_guard<std::mutex> guard(lock);
    if (Serial1.available() <= 0 && now - lastByteMs > kFrameQuietMs)
      framer.quiet();
    // At 9600 baud about a byte per millisecond arrives: a bounded slice per loop.
    for (int n = 0; n < 512 && Serial1.available() > 0; n++)
    {
      const int b = Serial1.read();
      if (b < 0)
        break;
      bytesIn++;
      lastByteMs = now;
      if (framer.push(static_cast<uint8_t>(b)))
        handleFrame(now);
    }
  }
  talk(now);
  publish(now);
  publishCloud(now);
}

int mideaAcQueueConfig(JsonVariantConst json)
{
  std::lock_guard<std::mutex> guard(lock);
  Cfg c = hasPending ? pending : cfg;
  if (!json["enabled"].isNull())
    c.enabled = json["enabled"].as<bool>();
  if (!json["control"].isNull())
    c.control = json["control"].as<bool>();
  if (!json["beep"].isNull())
    c.beep = json["beep"].as<bool>();
  const int rx = json["rx"].isNull() ? c.rx : json["rx"].as<int>();
  const int tx = json["tx"].isNull() ? c.tx : json["tx"].as<int>();
  if (!json["name"].isNull() && !setName(c, json["name"]["text"] | (json["name"] | "")))
    return 2;
  if ((rx >= 0 && !pinOk(rx)) || (tx >= 0 && !pinOk(tx)))
    return 2;
  if (c.enabled && (rx < 0 || tx < 0))
    return 2;
  if (rx >= 0 && rx == tx)
    return 5;
  for (int p : {rx, tx})
  {
    if (p < 0 || (cfg.enabled && (p == cfg.rx || p == cfg.tx)))
      continue; // our own pins
    if (config.pinInUse(static_cast<unsigned int>(p)))
      return 5;
  }
  c.rx = static_cast<int8_t>(rx < 0 ? -1 : rx);
  c.tx = static_cast<int8_t>(tx < 0 ? -1 : tx);
  pending = c;
  hasPending = true;
  return 0;
}

bool mideaAcUsesPin(unsigned int pin)
{
  if (!cfg.enabled)
    return false;
  return (cfg.rx >= 0 && static_cast<unsigned int>(cfg.rx) == pin) ||
         (cfg.tx >= 0 && static_cast<unsigned int>(cfg.tx) == pin);
}

void mideaAcStateJson(JsonVariant root)
{
  const uint32_t now = millis();
  std::lock_guard<std::mutex> guard(lock);
  const bool alive = online(now);
  root["brand"] = "Midea";
  root["enabled"] = cfg.enabled;
  root["control"] = cfg.control;
  root["beep"] = cfg.beep;
  root["rx"] = cfg.rx;
  root["tx"] = cfg.tx;
  root["listening"] = listening;
  if (!listening)
    root["reason"] = stopReason;
  root["online"] = alive;
  root["line"] = "9600 8N1";
  root["min"] = midea::kMinTarget / 10;
  root["max"] = midea::kMaxTarget / 10;
  JsonArray fans = root["fans"].to<JsonArray>();
  for (const midea::Fan &f : midea::kFans)
    fans.add(f.name);
  JsonArray climate = root["climate"].to<JsonArray>();
  if (status.known)
  {
    JsonObject o = climate.add<JsonObject>();
    o["unit"] = "midea";
    o["name"] = unitName();
    climateJson(status, o);
    o["agoS"] = (now - statusMs) / 1000;
  }

  // For the bench: is anything heard, and what.
  root["bytes"] = bytesIn;
  root["frames"] = framesIn;
  root["droppedBytes"] = framer.dropped();
  root["badSums"] = framer.badSums();
  root["badCrc"] = badCrc;
  root["protocol"] = protocol;
  root["queries"] = queries;
  root["sent"] = commandsSent;
  root["answered"] = commandsAnswered;
  root["unanswered"] = commandsLost;
  JsonArray r = root["recent"].to<JsonArray>();
  for (size_t k = 0; k < recentCount; k++)
  {
    const Recent &p = recent[(recentNext + kRecent - 1 - k) % kRecent];
    char text[kRecentBytes * 2 + 1];
    const size_t n = p.len < kRecentBytes ? p.len : kRecentBytes;
    for (size_t i = 0; i < n; i++)
      snprintf(text + i * 2, 3, "%02X", p.bytes[i]);
    JsonObject o = r.add<JsonObject>();
    o["agoS"] = (now - p.ms) / 1000;
    o["dir"] = p.sent ? "tx" : "rx";
    o["hex"] = text; // char[]: copied by ArduinoJson
  }
}

#endif
