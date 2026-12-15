#include "Features.h"
#include "OnofreMotor.h"

#if defined(ESP32) && defined(ONOFRE_MOTOR)

#if defined(ESP32C3) || defined(ESP32C6) || (defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3)
#error "Onofre Motor: classic ESP32 on Arduino core 2.x only (LEDC channel API, ADC1 pins 32-39)"
#endif

#include "ConfigOnofre.h"
#include "Constants.h"
#include "DeviceLog.h"
#include "MotorLogic.h"
#include "Mqtt.h"
#include "WebServer.h"
#include <LittleFS.h>
#include <Wire.h>
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include <math.h>
#include <string.h>

extern ConfigOnofre config;

using motorlogic::Controller;
using motorlogic::Dir;
using motorlogic::Fault;
using motorlogic::Inputs;
using motorlogic::Phase;

namespace
{
const char *kFile = "/motor.json";
const char *kTmp = "/motor.tmp";

// LEDC: channels 6 and 7 (one timer), clear of the LED strip's 0..n.
constexpr uint8_t kChOpen = 6;
constexpr uint8_t kChClose = 7;
// 2 kHz: linear response of the BTS7960 down to 15 % duty (Nuno's bench).
constexpr uint32_t kPwmHz = 2000;
constexpr uint8_t kPwmBits = 10;
constexpr uint32_t kPwmMax = (1UL << kPwmBits) - 1UL;
constexpr uint32_t kTickMs = 20;
constexpr uint32_t kDebounceMs = 50;
constexpr size_t kAdcWindow = 8; // 8 x 20 ms: anti-crush sees 160 ms, not 2 s
// MQTT commands that arrive right after subscribing are dropped: a retained
// "OPEN" left on the broker must never open the gate on a reconnect.
constexpr uint32_t kRetainedGuardMs = 2000;

enum PinIdx : uint8_t
{
  P_EN = 0,
  P_OPEN,   // PWM, opening side (BTS7960 R_PWM)
  P_CLOSE,  // PWM, closing side (L_PWM)
  P_ENDOPEN,
  P_ENDCLOSE,
  P_BUTTON, // step-by-step push button
  P_PHOTO,
  P_IOPEN,  // current sense, opening side (R_IS)
  P_ICLOSE, // current sense, closing side (L_IS)
  P_COUNT
};
const char *const kPinKeys[P_COUNT] = {"en", "pwmOpen", "pwmClose", "endOpen", "endClose", "button", "photo", "iOpen", "iClose"};
// Nuno's board (ESP32-WROOM): EN 14, R_PWM 0, L_PWM 33, FCO 18, FCC 19,
// botoneira 17, fotocélula 16, R_IS 32, L_IS 34.
const int8_t kDefaultPins[P_COUNT] = {14, 0, 33, 18, 19, 17, 16, 32, 34};

struct MotorConfig
{
  char name[24] = "Portão";
  int8_t pins[P_COUNT];
  float openS = 18.0f;
  float closeS = 20.0f;
  float softS = 3.5f;
  uint8_t decelPct = 85;
  float limitOpenV = 2.80f;
  float limitCloseV = 2.80f;
  bool antiCrush = true;
  bool photocell = false;
  bool photocellNC = true;
  bool autoClose = false; // Nuno had it on by default; off until a safety device is set up
  uint16_t autoCloseS = 120;
  bool invert = false;
  bool endstopsNC = false;
  MotorConfig() { memcpy(pins, kDefaultPins, sizeof(pins)); }
};

MotorConfig cfg;
Controller ctl;
bool created = false;
bool hwReady = false;
bool validating = false; // pins of this motor are not "in use" while checking new ones

// Debounced inputs.
struct Debounced
{
  bool raw = false, value = false;
  uint32_t since = 0;
  bool update(bool now, uint32_t ms)
  {
    if (now != raw)
    {
      raw = now;
      since = ms;
    }
    else if (value != raw && ms - since >= kDebounceMs)
    {
      value = raw;
      return true;
    }
    return false;
  }
  void force(bool v)
  {
    raw = value = v;
  }
};
Debounced endOpen, endClose, photo, button;
float adcOpen[kAdcWindow] = {0}, adcClose[kAdcWindow] = {0};
size_t adcIdx = 0;
float iOpenV = 0.0f, iCloseV = 0.0f;
uint8_t dutyOpenPct = 0, dutyClosePct = 0;
bool enableOn = false;

uint32_t lastTick = 0;
uint32_t lastPublish = 0;
uint32_t subscribedAt = 0;
uint32_t saveAt = 0;
bool needsSave = false;
bool needsPublish = false;
bool needsDiscovery = false;
bool needsUndiscovery = false;
Phase lastPhase = Phase::IDLE;
Fault lastFault = Fault::NONE;

// Work handed over by the web task (AsyncTCP), applied by the loop.
portMUX_TYPE queueMux = portMUX_INITIALIZER_UNLOCKED;
enum class Cmd : uint8_t
{
  NONE,
  OPEN,
  CLOSE,
  STOP,
  PULSE,
  GOTO
};
Cmd pendingCmd = Cmd::NONE;
float pendingPos = 0.0f;
bool pendingCfg = false;
bool pendingHw = false;
MotorConfig pendingConfig;

char tBase[64];
char tState[80];
char tSet[80];
char tSetPos[80];
char tCfgWild[80];
char tCfgPrefix[80];

void buildTopics()
{
  snprintf(tBase, sizeof(tBase), "onofre/%s/motor", config.chipId);
  snprintf(tState, sizeof(tState), "%s/state", tBase);
  snprintf(tSet, sizeof(tSet), "%s/set", tBase);
  snprintf(tSetPos, sizeof(tSetPos), "%s/set_pos", tBase);
  snprintf(tCfgPrefix, sizeof(tCfgPrefix), "%s/cfg/", tBase);
  snprintf(tCfgWild, sizeof(tCfgWild), "%s/cfg/+/set", tBase);
}

// ---------------------------------------------------------------- pins
bool outPinOk(int p)
{
  // Classic ESP32 outputs that are safe for a driver input. GPIO0 is a strapping
  // pin (kept because Nuno's board uses it for R_PWM: needs a pull-up, never a
  // pull-down, on the board); 1/3 are the UART, 6-11 the flash, 34-39 inputs.
  static const int8_t ok[] = {0, 4, 5, 12, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33};
  for (int8_t q : ok)
    if (q == p)
      return true;
  return false;
}
bool inPinOk(int p) { return outPinOk(p) || p == 34 || p == 35 || p == 36 || p == 39; }
// ADC1 only: ADC2 cannot be read while the Wi-Fi is on.
bool adcPinOk(int p) { return p == 32 || p == 33 || p == 34 || p == 35 || p == 36 || p == 39; }

/** 0 ok, 2 a pin this role cannot use, 5 repeated or used by another function. */
int validatePins(const int8_t *pins)
{
  for (int i = 0; i < P_COUNT; i++)
  {
    const int p = pins[i];
    const bool optional = i >= P_ENDOPEN;
    if (p < 0)
    {
      if (!optional)
        return 2;
      continue;
    }
    if (i <= P_CLOSE && !outPinOk(p))
      return 2;
    if ((i == P_ENDOPEN || i == P_ENDCLOSE || i == P_BUTTON || i == P_PHOTO) && !inPinOk(p))
      return 2;
    if ((i == P_IOPEN || i == P_ICLOSE) && !adcPinOk(p))
      return 2;
  }
  // The current sense needs both sides, the end-stops both ends.
  if ((pins[P_IOPEN] < 0) != (pins[P_ICLOSE] < 0) || (pins[P_ENDOPEN] < 0) != (pins[P_ENDCLOSE] < 0))
    return 2;
  for (int i = 0; i < P_COUNT; i++)
    for (int j = i + 1; j < P_COUNT; j++)
      if (pins[i] >= 0 && pins[i] == pins[j])
        return 5;
  validating = true;
  bool clash = false;
  for (int i = 0; i < P_COUNT && !clash; i++)
    if (pins[i] >= 0 && config.pinInUse(static_cast<unsigned int>(pins[i])))
      clash = true;
  validating = false;
  return clash ? 5 : 0;
}

bool readEnd(int pin)
{
  if (pin < 0)
    return false;
  const bool high = digitalRead(pin) == HIGH;
  return cfg.endstopsNC ? high : !high;
}
bool readPhoto()
{
  if (!cfg.photocell || cfg.pins[P_PHOTO] < 0)
    return false;
  const bool high = digitalRead(cfg.pins[P_PHOTO]) == HIGH;
  return cfg.photocellNC ? high : !high;
}

void writeDrive(const motorlogic::Drive &d)
{
  if (!hwReady)
    return;
  // invert swaps which PWM input opens: for a motor wired the other way round.
  const float o = motorlogic::clamp01(cfg.invert ? d.close : d.open);
  const float c = motorlogic::clamp01(cfg.invert ? d.open : d.close);
  const bool en = d.enable && (o > 0.0f || c > 0.0f);
  // Never both sides at once (that brakes the motor hard through the bridge).
  const float oo = (o > 0.0f && c > 0.0f) ? 0.0f : o;
  const float cc = (o > 0.0f && c > 0.0f) ? 0.0f : c;
  if (!en)
    digitalWrite(cfg.pins[P_EN], LOW);
  ledcWrite(kChOpen, static_cast<uint32_t>(oo * kPwmMax));
  ledcWrite(kChClose, static_cast<uint32_t>(cc * kPwmMax));
  if (en)
    digitalWrite(cfg.pins[P_EN], HIGH);
  enableOn = en;
  dutyOpenPct = static_cast<uint8_t>(lroundf(d.open * 100.0f));
  dutyClosePct = static_cast<uint8_t>(lroundf(d.close * 100.0f));
}

void releaseHardware()
{
  if (!hwReady)
    return;
  digitalWrite(cfg.pins[P_EN], LOW);
  ledcWrite(kChOpen, 0);
  ledcWrite(kChClose, 0);
  ledcDetachPin(cfg.pins[P_OPEN]);
  ledcDetachPin(cfg.pins[P_CLOSE]);
  for (int i = 0; i <= P_CLOSE; i++)
  {
    digitalWrite(cfg.pins[i], LOW);
    pinMode(cfg.pins[i], INPUT); // no pull-down: GPIO0 low at a reset means download mode
  }
  enableOn = false;
  dutyOpenPct = dutyClosePct = 0;
  hwReady = false;
}

Inputs readInputs();

void applySettings()
{
  motorlogic::Settings s;
  s.openMs = static_cast<uint32_t>(cfg.openS * 1000.0f);
  s.closeMs = static_cast<uint32_t>(cfg.closeS * 1000.0f);
  s.softStartMs = static_cast<uint32_t>(cfg.softS * 1000.0f);
  s.decelPct = cfg.decelPct;
  s.limitOpenV = cfg.limitOpenV;
  s.limitCloseV = cfg.limitCloseV;
  s.antiCrush = cfg.antiCrush;
  s.photocell = cfg.photocell && cfg.pins[P_PHOTO] >= 0;
  s.autoClose = cfg.autoClose;
  s.autoCloseMs = static_cast<uint32_t>(cfg.autoCloseS) * 1000UL;
  s.hasEndstops = cfg.pins[P_ENDOPEN] >= 0 && cfg.pins[P_ENDCLOSE] >= 0;
  s.hasCurrentSense = cfg.pins[P_IOPEN] >= 0 && cfg.pins[P_ICLOSE] >= 0;
  ctl.settings = s;
}

void initHardware()
{
  releaseHardware();
  bool i2c = false;
  for (int p : cfg.pins)
    if (p >= 0 && (p == DefaultPins::SDA || p == DefaultPins::SCL))
      i2c = true;
  if (i2c)
    Wire.end();
  for (int p : cfg.pins)
  {
    if (p < 0)
      continue;
    const gpio_num_t g = static_cast<gpio_num_t>(p);
    if (rtc_gpio_is_valid_gpio(g))
      rtc_gpio_deinit(g); // GPIO 25/26 come up on the DAC, 32/33 on the RTC mux
    gpio_reset_pin(g);
  }
  // Enable first and low: the bridge stays off whatever the PWM pins do.
  pinMode(cfg.pins[P_EN], OUTPUT);
  digitalWrite(cfg.pins[P_EN], LOW);
  pinMode(cfg.pins[P_OPEN], OUTPUT);
  digitalWrite(cfg.pins[P_OPEN], LOW);
  pinMode(cfg.pins[P_CLOSE], OUTPUT);
  digitalWrite(cfg.pins[P_CLOSE], LOW);
  ledcSetup(kChOpen, kPwmHz, kPwmBits);
  ledcSetup(kChClose, kPwmHz, kPwmBits);
  ledcAttachPin(cfg.pins[P_OPEN], kChOpen);
  ledcAttachPin(cfg.pins[P_CLOSE], kChClose);
  ledcWrite(kChOpen, 0);
  ledcWrite(kChClose, 0);
  for (int i : {P_ENDOPEN, P_ENDCLOSE, P_BUTTON, P_PHOTO})
  {
    const int p = cfg.pins[i];
    if (p >= 0)
      pinMode(p, p >= 34 ? INPUT : INPUT_PULLUP); // 34-39 have no pull-ups: external
  }
  for (int i : {P_IOPEN, P_ICLOSE})
    if (cfg.pins[i] >= 0)
    {
      pinMode(cfg.pins[i], INPUT);
      analogSetPinAttenuation(cfg.pins[i], ADC_11db);
    }
  analogReadResolution(12);
  hwReady = true;
  applySettings();
  endOpen.force(readEnd(cfg.pins[P_ENDOPEN]));
  endClose.force(readEnd(cfg.pins[P_ENDCLOSE]));
  photo.force(readPhoto());
  button.force(cfg.pins[P_BUTTON] >= 0 && digitalRead(cfg.pins[P_BUTTON]) == LOW);
  memset(adcOpen, 0, sizeof(adcOpen));
  memset(adcClose, 0, sizeof(adcClose));
  iOpenV = iCloseV = 0.0f;
}

Inputs readInputs()
{
  Inputs in;
  in.endOpen = endOpen.value;
  in.endClose = endClose.value;
  in.photoBlocked = photo.value;
  in.currentOpenV = iOpenV;
  in.currentCloseV = iCloseV;
  return in;
}

void sampleAdc()
{
  if (cfg.pins[P_IOPEN] < 0 || cfg.pins[P_ICLOSE] < 0)
    return;
  adcOpen[adcIdx] = analogReadMilliVolts(cfg.pins[P_IOPEN]) / 1000.0f;
  adcClose[adcIdx] = analogReadMilliVolts(cfg.pins[P_ICLOSE]) / 1000.0f;
  adcIdx = (adcIdx + 1) % kAdcWindow;
  float so = 0.0f, sc = 0.0f;
  for (size_t i = 0; i < kAdcWindow; i++)
  {
    so += adcOpen[i];
    sc += adcClose[i];
  }
  iOpenV = so / kAdcWindow;
  iCloseV = sc / kAdcWindow;
}

// ---------------------------------------------------------------- persistence
template <typename T>
T clampv(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }

void configToJson(const MotorConfig &m, JsonObject o)
{
  o["name"] = m.name;
  JsonObject p = o["pins"].to<JsonObject>();
  for (int i = 0; i < P_COUNT; i++)
    p[kPinKeys[i]] = m.pins[i];
  o["openS"] = m.openS;
  o["closeS"] = m.closeS;
  o["softS"] = m.softS;
  o["decelPct"] = m.decelPct;
  o["limitOpenV"] = m.limitOpenV;
  o["limitCloseV"] = m.limitCloseV;
  o["antiCrush"] = m.antiCrush;
  o["photocell"] = m.photocell;
  o["photocellNC"] = m.photocellNC;
  o["autoClose"] = m.autoClose;
  o["autoCloseS"] = m.autoCloseS;
  o["invert"] = m.invert;
  o["endstopsNC"] = m.endstopsNC;
}

/** Reads the settings present in o into m. False when a value is out of range. */
bool settingsFromJson(JsonVariantConst o, MotorConfig &m)
{
  bool ok = true;
  auto num = [&](const char *k, float lo, float hi, float &dst) {
    JsonVariantConst v = o[k];
    if (v.isNull())
      return;
    if (!v.is<float>() && !v.is<int>())
    {
      ok = false;
      return;
    }
    const float f = v.as<float>();
    if (f < lo || f > hi)
      ok = false;
    else
      dst = f;
  };
  auto flag = [&](const char *k, bool &dst) {
    JsonVariantConst v = o[k];
    if (v.isNull())
      return;
    if (!v.is<bool>())
      ok = false;
    else
      dst = v.as<bool>();
  };
  if (o["name"].is<const char *>())
  {
    const char *n = o["name"].as<const char *>();
    if (!n[0] || strlen(n) >= sizeof(m.name))
      ok = false;
    else
      strlcpy(m.name, n, sizeof(m.name));
  }
  num("openS", 5.0f, 90.0f, m.openS);
  num("closeS", 5.0f, 90.0f, m.closeS);
  num("softS", 0.5f, 6.0f, m.softS);
  float decel = m.decelPct;
  num("decelPct", 50.0f, 95.0f, decel);
  m.decelPct = static_cast<uint8_t>(lroundf(decel));
  num("limitOpenV", 0.3f, 3.0f, m.limitOpenV);
  num("limitCloseV", 0.3f, 3.0f, m.limitCloseV);
  float ac = m.autoCloseS;
  num("autoCloseS", 10.0f, 600.0f, ac);
  m.autoCloseS = static_cast<uint16_t>(lroundf(ac));
  flag("antiCrush", m.antiCrush);
  flag("photocell", m.photocell);
  flag("autoClose", m.autoClose);
  return ok;
}

/** Installer options and pins. False when one is malformed. */
bool hardwareFromJson(JsonVariantConst o, MotorConfig &m)
{
  bool ok = true;
  JsonVariantConst p = o["pins"];
  if (!p.isNull())
  {
    for (int i = 0; i < P_COUNT; i++)
    {
      JsonVariantConst v = p[kPinKeys[i]];
      if (v.isNull())
        continue;
      if (!v.is<int>() || v.as<int>() < -1 || v.as<int>() > 39)
        ok = false;
      else
        m.pins[i] = static_cast<int8_t>(v.as<int>());
    }
  }
  for (const char *k : {"invert", "endstopsNC", "photocellNC"})
  {
    JsonVariantConst v = o[k];
    if (v.isNull())
      continue;
    if (!v.is<bool>())
    {
      ok = false;
      continue;
    }
    if (!strcmp(k, "invert"))
      m.invert = v.as<bool>();
    else if (!strcmp(k, "endstopsNC"))
      m.endstopsNC = v.as<bool>();
    else
      m.photocellNC = v.as<bool>();
  }
  return ok;
}

void save()
{
  if (!created)
    return;
  JsonDocument doc;
  JsonObject o = doc.to<JsonObject>();
  configToJson(cfg, o);
  o["pos"] = roundf(ctl.position() * 1000.0f) / 1000.0f;
  o["last"] = static_cast<uint8_t>(ctl.lastDir());
  File f = LittleFS.open(kTmp, "w");
  if (!f)
  {
    deviceLog("motor: nao foi possivel guardar");
    return;
  }
  serializeJson(doc, f);
  f.close();
  LittleFS.remove(kFile);
  LittleFS.rename(kTmp, kFile);
  needsSave = false;
}

void scheduleSave()
{
  needsSave = true;
  saveAt = millis();
}

bool load(float &pos, Dir &last)
{
  if (!LittleFS.exists(kFile))
    return false;
  File f = LittleFS.open(kFile, "r");
  if (!f)
    return false;
  JsonDocument doc;
  const bool parsed = deserializeJson(doc, f) == DeserializationError::Ok;
  f.close();
  if (!parsed)
    return false;
  MotorConfig m;
  settingsFromJson(doc.as<JsonVariantConst>(), m); // an out-of-range value keeps its default
  hardwareFromJson(doc.as<JsonVariantConst>(), m);
  if (validatePins(m.pins) == 2)
  {
    deviceLog("motor: pinos guardados invalidos, a usar os de origem");
    memcpy(m.pins, kDefaultPins, sizeof(m.pins));
  }
  cfg = m;
  pos = clampv(doc["pos"] | 0.0f, 0.0f, 1.0f);
  last = (doc["last"] | 2) == 1 ? Dir::OPENING : Dir::CLOSING;
  return true;
}

// ---------------------------------------------------------------- state out
const char *resultLog(motorlogic::Result r)
{
  switch (r)
  {
  case motorlogic::Result::AT_END: return "ja no fim de curso";
  case motorlogic::Result::PHOTOCELL: return "fotocelula interrompida";
  case motorlogic::Result::WIRING: return "os dois fins de curso ativos";
  default: return nullptr;
  }
}

void stateJson(JsonObject o, bool withConfig)
{
  const uint32_t now = millis();
  o["st"] = ctl.haState();
  o["pos"] = static_cast<int>(lroundf(ctl.position() * 100.0f));
  o["dir"] = static_cast<uint8_t>(ctl.dir());
  o["phase"] = static_cast<uint8_t>(ctl.phase());
  o["phaseLabel"] = motorlogic::phaseLabel(ctl.phase());
  o["fault"] = motorlogic::faultCode(ctl.fault());
  o["endOpen"] = endOpen.value;
  o["endClose"] = endClose.value;
  o["photo"] = photo.value;
  o["photoReopen"] = ctl.photocellReopened();
  o["iOpenV"] = roundf(iOpenV * 100.0f) / 100.0f;
  o["iCloseV"] = roundf(iCloseV * 100.0f) / 100.0f;
  o["sensorFault"] = ctl.sensorFault();
  o["dutyOpen"] = dutyOpenPct;
  o["dutyClose"] = dutyClosePct;
  o["enable"] = enableOn;
  o["autoCloseIn"] = ctl.autoCloseLeftMs(now) / 1000UL;
  o["autoCloseAllowed"] = ctl.settings.autoClose ? ctl.autoCloseAllowed() : true;
  if (withConfig)
    configToJson(cfg, o["cfg"].to<JsonObject>());
}

void publishState()
{
  needsPublish = false;
  lastPublish = millis();
  JsonDocument doc;
  JsonObject o = doc.to<JsonObject>();
  stateJson(o, false);
  // The settings Home Assistant shows as numbers and switches, flat.
  o["openS"] = cfg.openS;
  o["closeS"] = cfg.closeS;
  o["autoCloseS"] = cfg.autoCloseS;
  o["limitOpenV"] = cfg.limitOpenV;
  o["limitCloseV"] = cfg.limitCloseV;
  o["antiCrush"] = cfg.antiCrush;
  o["photocell"] = cfg.photocell;
  o["autoClose"] = cfg.autoClose;
  String out;
  serializeJson(doc, out);
  if (mqttConnected())
    publishOnMqtt(tState, out.c_str(), true);
  sendToServerEvents("motor", out);
}

// ---------------------------------------------------------------- Home Assistant
void haDevice(JsonObject o)
{
  JsonObject d = o["dev"].to<JsonObject>();
  d["ids"] = "OnOfre-" + String(config.chipId);
  d["name"] = config.nodeId;
  d["mf"] = "OnOfre Portugal";
  d["sw"] = String(VERSION);
}

void publishCfg(const char *domain, const char *suffix, JsonDocument &doc)
{
  const String uid = String(config.chipId) + "_motor_" + suffix;
  doc["uniq_id"] = uid;
  doc["~"] = tBase;
  doc["avty_t"] = config.healthTopic;
  doc["has_entity_name"] = true;
  haDevice(doc.as<JsonObject>());
  String out;
  serializeJson(doc, out);
  publishOnMqtt((String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/" + domain + "/" + uid + "/config").c_str(),
                out.c_str(), true);
  yield();
  delay(4);
}

struct HaEntity
{
  const char *domain;
  const char *suffix;
};
// Every entity, for the removal: keep in step with onofreMotorDiscovery().
const HaEntity kEntities[] = {
    {"cover", "cover"}, {"button", "pulse"},
    {"number", "openS"}, {"number", "closeS"}, {"number", "autoCloseS"}, {"number", "limitOpenV"}, {"number", "limitCloseV"},
    {"switch", "antiCrush"}, {"switch", "photocell"}, {"switch", "autoClose"},
    {"binary_sensor", "endOpen"}, {"binary_sensor", "endClose"}, {"binary_sensor", "photo"}, {"binary_sensor", "problem"},
    {"sensor", "phase"}, {"sensor", "iOpenV"}, {"sensor", "iCloseV"}, {"sensor", "fault"},
};

void haNumber(const char *key, const char *name, float lo, float hi, float step, const char *unit, const char *icon)
{
  JsonDocument doc;
  doc["name"] = name;
  doc["cmd_t"] = String("~/cfg/") + key + "/set";
  doc["stat_t"] = "~/state";
  doc["val_tpl"] = String("{{ value_json.") + key + " }}";
  doc["min"] = lo;
  doc["max"] = hi;
  doc["step"] = step;
  doc["unit_of_meas"] = unit;
  doc["ent_cat"] = "config";
  doc["ic"] = icon;
  publishCfg("number", key, doc);
}

void haSwitch(const char *key, const char *name, const char *icon)
{
  JsonDocument doc;
  doc["name"] = name;
  doc["cmd_t"] = String("~/cfg/") + key + "/set";
  doc["stat_t"] = "~/state";
  doc["val_tpl"] = String("{{ 'ON' if value_json.") + key + " else 'OFF' }}";
  doc["ent_cat"] = "config";
  doc["ic"] = icon;
  publishCfg("switch", key, doc);
}

void haBinary(const char *suffix, const char *name, const char *tpl, const char *devCla, bool diagnostic)
{
  JsonDocument doc;
  doc["name"] = name;
  doc["stat_t"] = "~/state";
  doc["val_tpl"] = tpl;
  if (devCla)
    doc["dev_cla"] = devCla;
  if (diagnostic)
    doc["ent_cat"] = "diagnostic";
  publishCfg("binary_sensor", suffix, doc);
}

void haSensor(const char *suffix, const char *name, const char *tpl, const char *unit, const char *icon)
{
  JsonDocument doc;
  doc["name"] = name;
  doc["stat_t"] = "~/state";
  doc["val_tpl"] = tpl;
  if (unit)
  {
    doc["unit_of_meas"] = unit;
    doc["dev_cla"] = "voltage";
    doc["stat_cla"] = "measurement";
  }
  doc["ent_cat"] = "diagnostic";
  doc["ic"] = icon;
  publishCfg("sensor", suffix, doc);
}

void undiscover()
{
  for (const HaEntity &e : kEntities)
  {
    const String uid = String(config.chipId) + "_motor_" + e.suffix;
    publishOnMqtt((String(constantsMqtt::homeAssistantAutoDiscoveryPrefix) + "/" + e.domain + "/" + uid + "/config").c_str(),
                  "", true);
    yield();
    delay(3);
  }
  publishOnMqtt(tState, "", true);
}

// ---------------------------------------------------------------- commands
void logResult(const char *what, motorlogic::Result r)
{
  const char *why = resultLog(r);
  if (why)
    deviceLog("motor: %s recusado (%s)", what, why);
}

void runCommand(Cmd c, float pos)
{
  const uint32_t now = millis();
  const Inputs in = readInputs();
  switch (c)
  {
  case Cmd::OPEN:
    logResult("abrir", ctl.open(now, in));
    break;
  case Cmd::CLOSE:
    logResult("fechar", ctl.close(now, in));
    break;
  case Cmd::STOP:
    ctl.stop(now);
    break;
  case Cmd::PULSE:
    logResult("pulso", ctl.pulse(now, in));
    break;
  case Cmd::GOTO:
    logResult("posicao", ctl.goTo(now, in, pos));
    break;
  default:
    return;
  }
  writeDrive(ctl.tick(now, in));
  needsPublish = true;
}

void applyHardware(const MotorConfig &m)
{
  ctl.stop(millis());
  writeDrive(motorlogic::Drive());
  releaseHardware();
  const float pos = ctl.position();
  const Dir last = ctl.lastDir();
  cfg = m;
  initHardware();
  ctl.begin(pos, last, readInputs());
  save();
  needsDiscovery = true;
  needsPublish = true;
  deviceLog("motor: ligacoes atualizadas");
}

void takeQueued()
{
  Cmd c;
  float pos;
  bool newCfg, newHw;
  MotorConfig m;
  portENTER_CRITICAL(&queueMux);
  c = pendingCmd;
  pos = pendingPos;
  newCfg = pendingCfg;
  newHw = pendingHw;
  if (newCfg || newHw)
    m = pendingConfig;
  pendingCmd = Cmd::NONE;
  pendingCfg = pendingHw = false;
  portEXIT_CRITICAL(&queueMux);
  if (newHw)
    applyHardware(m);
  else if (newCfg)
  {
    cfg = m;
    applySettings();
    scheduleSave();
    needsPublish = true;
  }
  if (c != Cmd::NONE)
    runCommand(c, pos);
}

int create(const MotorConfig &m)
{
  if (created)
    return 7;
  const int err = validatePins(m.pins);
  if (err)
    return err;
  cfg = m;
  created = true;
  needsUndiscovery = false;
  buildTopics();
  initHardware();
  ctl.begin(0.0f, Dir::CLOSING, readInputs());
  save();
  needsDiscovery = true;
  needsPublish = true;
  deviceLog("motor: criado");
  return 0;
}
} // namespace

// ==================================================================== public
void onofreMotorSetup()
{
  buildTopics();
  float pos = 0.0f;
  Dir last = Dir::CLOSING;
  if (!load(pos, last))
    return;
  created = true;
  initHardware();
  ctl.begin(pos, last, readInputs());
  needsDiscovery = true;
  needsPublish = true;
  deviceLog("motor: pronto (EN %d, PWM %d/%d, FC %d/%d, botao %d, foto %d, IS %d/%d)",
            cfg.pins[P_EN], cfg.pins[P_OPEN], cfg.pins[P_CLOSE], cfg.pins[P_ENDOPEN], cfg.pins[P_ENDCLOSE],
            cfg.pins[P_BUTTON], cfg.pins[P_PHOTO], cfg.pins[P_IOPEN], cfg.pins[P_ICLOSE]);
}

void onofreMotorLoop()
{
  if (!created)
  {
    if (needsUndiscovery && mqttConnected())
    {
      undiscover();
      needsUndiscovery = false;
    }
    return;
  }
  if (!hwReady)
    return;
  takeQueued();
  const uint32_t now = millis();
  if (now - lastTick < kTickMs)
    return;
  lastTick = now;

  endOpen.update(readEnd(cfg.pins[P_ENDOPEN]), now);
  endClose.update(readEnd(cfg.pins[P_ENDCLOSE]), now);
  photo.update(readPhoto(), now);
  if (cfg.pins[P_BUTTON] >= 0 && button.update(digitalRead(cfg.pins[P_BUTTON]) == LOW, now) && button.value)
    runCommand(Cmd::PULSE, 0.0f);
  sampleAdc();

  const bool wasMoving = ctl.moving();
  writeDrive(ctl.tick(now, readInputs()));
  if (ctl.phase() != lastPhase || ctl.fault() != lastFault || wasMoving != ctl.moving())
  {
    if (ctl.fault() != lastFault && ctl.fault() != Fault::NONE)
      deviceLog("motor: %s (%s)", motorlogic::faultCode(ctl.fault()), motorlogic::phaseLabel(ctl.phase()));
    if (wasMoving && !ctl.moving())
      scheduleSave(); // the position survives a restart
    lastPhase = ctl.phase();
    lastFault = ctl.fault();
    needsPublish = true;
  }

  if (needsSave && now - saveAt >= 3000)
    save();
  if (needsDiscovery && mqttConnected())
  {
    onofreMotorSubscribe();
    onofreMotorDiscovery();
    needsDiscovery = false;
  }
  if (needsPublish || (ctl.moving() && now - lastPublish >= 500) || now - lastPublish >= 30000)
    publishState();
}

bool onofreMotorHandleMqtt(const char *topic, const char *payload)
{
  if (!created)
    return false;
  const bool isSet = !strcmp(topic, tSet);
  const bool isPos = !strcmp(topic, tSetPos);
  const size_t prefixLen = strlen(tCfgPrefix);
  const bool isCfg = !strncmp(topic, tCfgPrefix, prefixLen);
  if (!isSet && !isPos && !isCfg)
    return false;
  if (millis() - subscribedAt < kRetainedGuardMs && (isSet || isPos))
  {
    deviceLog("motor: comando MQTT ignorado logo apos ligar (retido?)");
    return true;
  }
  if (isSet)
  {
    if (!strcasecmp(payload, "OPEN"))
      runCommand(Cmd::OPEN, 0.0f);
    else if (!strcasecmp(payload, "CLOSE"))
      runCommand(Cmd::CLOSE, 0.0f);
    else if (!strcasecmp(payload, "STOP"))
      runCommand(Cmd::STOP, 0.0f);
    else if (!strcasecmp(payload, "PULSE"))
      runCommand(Cmd::PULSE, 0.0f);
    return true;
  }
  if (isPos)
  {
    char *end = nullptr;
    const long v = strtol(payload, &end, 10);
    if (end != payload && v >= 0 && v <= 100)
      runCommand(Cmd::GOTO, v / 100.0f);
    return true;
  }
  // ~/cfg/<key>/set
  char key[16] = {};
  const char *k = topic + prefixLen;
  const char *slash = strchr(k, '/');
  if (!slash || static_cast<size_t>(slash - k) >= sizeof(key))
    return true;
  memcpy(key, k, slash - k);
  JsonDocument doc;
  const bool on = !strcasecmp(payload, "ON") || !strcmp(payload, "1") || !strcasecmp(payload, "true");
  if (!strcmp(key, "antiCrush") || !strcmp(key, "photocell") || !strcmp(key, "autoClose"))
    doc[key] = on;
  else if (!strcmp(key, "openS") || !strcmp(key, "closeS") || !strcmp(key, "autoCloseS") ||
           !strcmp(key, "limitOpenV") || !strcmp(key, "limitCloseV"))
    doc[key] = atof(payload);
  else
    return true;
  MotorConfig m = cfg;
  if (settingsFromJson(doc.as<JsonVariantConst>(), m))
  {
    cfg = m;
    applySettings();
    scheduleSave();
  }
  needsPublish = true;
  return true;
}

void onofreMotorSubscribe()
{
  if (!created || !mqttConnected())
    return;
  subscribeOnMqtt(tSet);
  subscribeOnMqtt(tSetPos);
  subscribeOnMqtt(tCfgWild);
  subscribedAt = millis();
}

void onofreMotorDiscovery()
{
  if (!created || !mqttConnected())
    return;
  {
    JsonDocument doc;
    doc["name"] = cfg.name;
    doc["dev_cla"] = "gate";
    doc["cmd_t"] = "~/set";
    doc["stat_t"] = "~/state";
    doc["val_tpl"] = "{{ value_json.st }}";
    doc["pos_t"] = "~/state";
    doc["pos_tpl"] = "{{ value_json.pos }}";
    doc["set_pos_t"] = "~/set_pos";
    doc["pl_open"] = "OPEN";
    doc["pl_cls"] = "CLOSE";
    doc["pl_stop"] = "STOP";
    publishCfg("cover", "cover", doc);
  }
  {
    JsonDocument doc;
    doc["name"] = "Passo a passo";
    doc["cmd_t"] = "~/set";
    doc["pl_prs"] = "PULSE";
    doc["ic"] = "mdi:gate-arrow-right";
    publishCfg("button", "pulse", doc);
  }
  haNumber("openS", "Tempo de abertura", 5, 90, 1, "s", "mdi:timer-outline");
  haNumber("closeS", "Tempo de fecho", 5, 90, 1, "s", "mdi:timer-outline");
  haNumber("autoCloseS", "Fecho automático após", 10, 600, 5, "s", "mdi:timer-refresh-outline");
  haNumber("limitOpenV", "Limite de corrente a abrir", 0.3f, 3.0f, 0.05f, "V", "mdi:current-dc");
  haNumber("limitCloseV", "Limite de corrente a fechar", 0.3f, 3.0f, 0.05f, "V", "mdi:current-dc");
  haSwitch("antiCrush", "Anti-esmagamento", "mdi:shield-alert-outline");
  haSwitch("photocell", "Fotocélula", "mdi:eye-outline");
  haSwitch("autoClose", "Fecho automático", "mdi:timer-lock-outline");
  haBinary("endOpen", "Fim de curso aberto", "{{ 'ON' if value_json.endOpen else 'OFF' }}", nullptr, true);
  haBinary("endClose", "Fim de curso fechado", "{{ 'ON' if value_json.endClose else 'OFF' }}", nullptr, true);
  haBinary("photo", "Fotocélula interrompida", "{{ 'ON' if value_json.photo else 'OFF' }}", "occupancy", false);
  haBinary("problem", "Avaria", "{{ 'ON' if value_json.fault else 'OFF' }}", "problem", false);
  haSensor("phase", "Estado do motor", "{{ value_json.phaseLabel }}", nullptr, "mdi:engine-outline");
  haSensor("iOpenV", "Corrente a abrir", "{{ value_json.iOpenV }}", "V", "mdi:sine-wave");
  haSensor("iCloseV", "Corrente a fechar", "{{ value_json.iCloseV }}", "V", "mdi:sine-wave");
  haSensor("fault", "Última avaria", "{{ value_json.fault or 'ok' }}", nullptr, "mdi:alert-outline");
  publishState();
}

int onofreMotorCreateDefault()
{
  return create(MotorConfig());
}

int onofreMotorCreate(JsonVariantConst json)
{
  MotorConfig m;
  if (!hardwareFromJson(json, m) || !settingsFromJson(json, m))
    return 2;
  return create(m);
}

void onofreMotorRemove()
{
  if (!created)
    return;
  ctl.stop(millis());
  writeDrive(motorlogic::Drive());
  releaseHardware();
  created = false;
  needsDiscovery = false;
  needsUndiscovery = true;
  LittleFS.remove(kFile);
  deviceLog("motor: removido");
}

bool onofreMotorIsCreated() { return created; }

bool onofreMotorUsesPin(unsigned int pin)
{
  if (!created || validating)
    return false;
  for (int p : cfg.pins)
    if (p >= 0 && static_cast<unsigned int>(p) == pin)
      return true;
  return false;
}

void onofreMotorConfigJson(JsonVariant root)
{
  root["motorSupport"] = true;
  if (!created)
    return;
  configToJson(cfg, root["motor"].to<JsonObject>());
}

void onofreMotorStateJson(JsonVariant root)
{
  root["created"] = created;
  if (!created)
  {
    JsonObject p = root["defaultPins"].to<JsonObject>();
    for (int i = 0; i < P_COUNT; i++)
      p[kPinKeys[i]] = kDefaultPins[i];
    return;
  }
  stateJson(root.as<JsonObject>(), true);
}

int onofreMotorQueue(JsonVariantConst json)
{
  if (!created)
    return 1;
  Cmd c = Cmd::NONE;
  float pos = 0.0f;
  if (json["cmd"].is<const char *>())
  {
    const char *s = json["cmd"];
    if (!strcmp(s, "open"))
      c = Cmd::OPEN;
    else if (!strcmp(s, "close"))
      c = Cmd::CLOSE;
    else if (!strcmp(s, "stop"))
      c = Cmd::STOP;
    else if (!strcmp(s, "pulse"))
      c = Cmd::PULSE;
    else
      return 2;
  }
  else if (!json["pos"].isNull())
  {
    if (!json["pos"].is<int>() || json["pos"].as<int>() < 0 || json["pos"].as<int>() > 100)
      return 2;
    c = Cmd::GOTO;
    pos = json["pos"].as<int>() / 100.0f;
  }
  portENTER_CRITICAL(&queueMux);
  MotorConfig m = pendingCfg || pendingHw ? pendingConfig : cfg;
  portEXIT_CRITICAL(&queueMux);
  const bool hasSettings = !json["name"].isNull() || !json["openS"].isNull() || !json["closeS"].isNull() ||
                           !json["softS"].isNull() || !json["decelPct"].isNull() || !json["limitOpenV"].isNull() ||
                           !json["limitCloseV"].isNull() || !json["autoCloseS"].isNull() ||
                           !json["antiCrush"].isNull() || !json["photocell"].isNull() || !json["autoClose"].isNull();
  if (hasSettings && !settingsFromJson(json, m))
    return 2;
  portENTER_CRITICAL(&queueMux);
  if (hasSettings)
  {
    pendingConfig = m;
    pendingCfg = true;
  }
  if (c != Cmd::NONE)
  {
    pendingCmd = c;
    pendingPos = pos;
  }
  portEXIT_CRITICAL(&queueMux);
  return 0;
}

int onofreMotorQueueHardware(JsonVariantConst json)
{
  if (!created)
    return 1;
  portENTER_CRITICAL(&queueMux);
  MotorConfig m = pendingCfg || pendingHw ? pendingConfig : cfg;
  portEXIT_CRITICAL(&queueMux);
  if (!hardwareFromJson(json, m))
    return 2;
  const int err = validatePins(m.pins);
  if (err)
    return err;
  portENTER_CRITICAL(&queueMux);
  pendingConfig = m;
  pendingHw = true;
  portEXIT_CRITICAL(&queueMux);
  return 0;
}

#endif
