// GET /api/pins: the board the panel's «Pinos» screen draws (HANDOFF step 6a).
//
// Only what this build offers (DefaultPins in Constants.h), described by
// PinCaps.h, plus who uses each pin right now: the features' inputs and
// outputs, the LED strip, the boiler, and the pins a sensor claims at run time
// (I2C, HAN UART, PZEM). The panel draws from this and never keeps its own
// table; the server stays the last word on what a save accepts.
#include "PinsApi.h"
#include "ConfigOnofre.h"
#include "LedStrip.h"
#include "PinCaps.h"
#if defined(ESP32) && defined(BOILER_SUPPORT)
#include "Boiler.h"
#endif

extern ConfigOnofre config;

#ifdef ESP8266
#define PIN_KEY(text) F(text)
#else
#define PIN_KEY(text) (text)
#endif

namespace
{
#if defined(ESP8266)
constexpr pincaps::Target kTarget = pincaps::Target::Esp8266;
#elif defined(ESP32C6)
constexpr pincaps::Target kTarget = pincaps::Target::C6;
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
constexpr pincaps::Target kTarget = pincaps::Target::C3;
#else
constexpr pincaps::Target kTarget = pincaps::Target::Classic;
#endif
#if defined(ESP32C3)
constexpr bool kXiaoPads = true; // the ESP32C3 builds target the XIAO ESP32-C3
#else
constexpr bool kXiaoPads = false;
#endif

void addPin(JsonArray pins, JsonObject pad, unsigned gpio, bool inputOnly)
{
  const pincaps::Caps c = pincaps::describe(kTarget, gpio, kXiaoPads);
  JsonObject pin = pins.add<JsonObject>();
  pin[PIN_KEY("g")] = gpio;
  pin[PIN_KEY("io")] = inputOnly ? PIN_KEY("in") : PIN_KEY("io");
  JsonArray caps = pin[PIN_KEY("caps")].to<JsonArray>();
  if (c.pwm && !inputOnly)
    caps.add(PIN_KEY("pwm"));
  char text[10];
  if (c.adc1 >= 0)
  {
    snprintf(text, sizeof(text), "adc1:%d", c.adc1);
    caps.add(text);
  }
  if (c.adc2 >= 0)
  {
    snprintf(text, sizeof(text), "adc2:%d", c.adc2);
    caps.add(text);
  }
  if (c.touch >= 0)
  {
    snprintf(text, sizeof(text), "touch%d", c.touch);
    caps.add(text);
  }
  if (c.dac >= 0)
  {
    snprintf(text, sizeof(text), "dac%d", c.dac);
    caps.add(text);
  }
  if (c.flags != 0)
  {
    JsonArray flags = pin[PIN_KEY("flags")].to<JsonArray>();
    if (c.flags & pincaps::kFlagStrap)
      flags.add(PIN_KEY("strap"));
    if (c.flags & pincaps::kFlagFlash)
      flags.add(PIN_KEY("flash"));
    if (c.flags & pincaps::kFlagUart)
      flags.add(PIN_KEY("uart"));
    if (c.flags & pincaps::kFlagUsb)
      flags.add(PIN_KEY("usb"));
    if (c.flags & pincaps::kFlagJtag)
      flags.add(PIN_KEY("jtag"));
  }
  if (c.pad != nullptr)
  {
    snprintf(text, sizeof(text), "%u", gpio);
    pad[text] = c.pad;
  }
}

void addUse(JsonArray used, unsigned gpio, const char *by, const char *name, const __FlashStringHelper *role)
{
  JsonObject use = used.add<JsonObject>();
  use[PIN_KEY("g")] = gpio;
  if (by != nullptr)
    use[PIN_KEY("by")] = by;
  if (name != nullptr)
    use[PIN_KEY("name")] = name;
  use[PIN_KEY("role")] = role;
}
} // namespace

void pinsJson(JsonVariant root)
{
  root[PIN_KEY("v")] = 1;
  root[PIN_KEY("mcu")] = chipFamilyName();
  root[PIN_KEY("flavor")] = firmwareFlavor();
  JsonArray pins = root[PIN_KEY("pins")].to<JsonArray>();
  JsonObject pad = root[PIN_KEY("pad")].to<JsonObject>();
  for (auto gpio : DefaultPins::outputInputPins)
    addPin(pins, pad, gpio, false);
#if defined(ESP32) && !defined(ESP32C6) && !defined(ESP32C3)
  // Same condition as ConfigOnofre::validInputPin, which accepts them.
  for (auto gpio : DefaultPins::intputOnlyPins)
    addPin(pins, pad, gpio, true);
#endif

  JsonArray used = root[PIN_KEY("used")].to<JsonArray>();
  for (const auto &a : config.actuatores)
  {
    for (auto gpio : a.inputs)
      if (gpio != DefaultPins::noGPIO)
        addUse(used, gpio, a.uniqueId, a.name, F("input"));
    for (auto gpio : a.outputs)
      if (gpio != DefaultPins::noGPIO)
        addUse(used, gpio, a.uniqueId, a.name, F("output"));
  }
  for (const auto &s : config.sensors)
  {
    std::vector<unsigned int> claimed;
    if (!Sensor::fixedRuntimeInputs(s.driver, claimed))
      claimed = s.inputs;
    for (auto gpio : claimed)
      if (gpio != DefaultPins::noGPIO)
        addUse(used, gpio, s.uniqueId, s.name, F("sensor"));
  }
  // The strip and the boiler keep their pins in their own state; ask for every
  // GPIO a chip can have.
  for (unsigned gpio = 0; gpio < 49; gpio++)
  {
    if (ledStripUsesPin(gpio))
      addUse(used, gpio, "led", nullptr, F("strip"));
#if defined(ESP32) && defined(BOILER_SUPPORT)
    if (boilerUsesPin(gpio))
      addUse(used, gpio, "boiler", nullptr, F("boiler"));
#endif
  }
  JsonObject bus = root[PIN_KEY("i2c")].to<JsonObject>();
  bus[PIN_KEY("sda")] = DefaultPins::SDA;
  bus[PIN_KEY("scl")] = DefaultPins::SCL;
}
