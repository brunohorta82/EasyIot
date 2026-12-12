#ifdef UNIT_C6L
#include "UnitC6LDisplay.h"
#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include "DeviceLog.h"
#include "Sensors.h"
#include "UnitC6L.h"
#include "UnitC6LScreen.h"

// The Unit C6L's 0.66" SSD1306, written over the SPI bus it shares with the
// parked LoRa radio (whose chip select parkAtBoot() leaves high). The panel
// sequence is M5GFX's for this board: Panel_SSD1306, 128x64 controller, the
// 64x48 glass at column 32, no segment remap, COM scan up, COM pins 0x12.
namespace
{
using namespace unitc6l;

constexpr uint32_t REFRESH_MS = 2000;
constexpr uint32_t RESET_RELEASE_MS = 10;
// A sample older than this means the sensor stopped answering.
constexpr uint32_t READING_STALE_MS = 5000;
constexpr uint8_t BRIGHT = 160;
constexpr uint8_t DIM = 8;
constexpr uint8_t COLUMN_OFFSET = 32;

const uint8_t kInit[] = {
    0xAE,       // display off
    0xD5, 0x80, // clock divide
    0xA8, 0x3F, // multiplex 64
    0xD3, 0x00, // display offset
    0x40,       // start line 0
    0x20, 0x00, // horizontal addressing
    0xA0,       // segment remap off
    0xC0,       // COM scan up
    0xDB, 0x10, // VCOMH
    0xA4,       // resume from RAM
    0x2E,       // no scroll
    0x8D, 0x14, // charge pump on
    0xDA, 0x12, // COM pins
    0xA6,       // normal (not inverted)
    0xAF,       // display on
};

enum class State : uint8_t
{
  Off,
  ReleasingReset,
  On
};

State state = State::Off;
uint32_t stateSince = 0;
uint32_t lastRefresh = 0;
int8_t lastBrightness = -1;
screen::Frame frame;
screen::Dimmer dimmer;
SPISettings spiSettings(8000000, MSBFIRST, SPI_MODE0);

void command(const uint8_t *bytes, size_t length)
{
  SPI.beginTransaction(spiSettings);
  digitalWrite(IO_OLED_DC, LOW);
  digitalWrite(IO_OLED_CS, LOW);
  SPI.writeBytes(bytes, length);
  digitalWrite(IO_OLED_CS, HIGH);
  SPI.endTransaction();
}

void setBrightness(uint8_t level)
{
  // As M5GFX's Panel_SSD1306::setBrightness: pre-charge, VCOMH and contrast.
  const uint8_t bytes[] = {0xD9, static_cast<uint8_t>(((level + 15) / 17) * 0x11),
                           0xDB, static_cast<uint8_t>(level >> 1),
                           0x81, level};
  command(bytes, sizeof(bytes));
}

void push()
{
  const uint8_t window[] = {0x21, COLUMN_OFFSET, COLUMN_OFFSET + screen::WIDTH - 1,
                            0x22, 0, screen::HEIGHT / 8 - 1};
  command(window, sizeof(window));
  SPI.beginTransaction(spiSettings);
  digitalWrite(IO_OLED_DC, HIGH);
  digitalWrite(IO_OLED_CS, LOW);
  SPI.writeBytes(frame.buffer, sizeof(frame.buffer));
  digitalWrite(IO_OLED_CS, HIGH);
  SPI.endTransaction();
}

screen::Input readInput(const std::vector<Sensor> &sensors)
{
  screen::Input in;
  in.wifiConnected = WiFi.status() == WL_CONNECTED;
  if (in.wifiConnected)
    in.rssi = WiFi.RSSI();
  for (const auto &sensor : sensors)
  {
    if (sensor.driver != SensorDriver::LDC1612)
      continue;
    in.hasReading = sensor.waterLastSample != 0 && millis() - sensor.waterLastSample < READING_STALE_MS;
    in.liters = sensor.waterLiters;
    in.flow = sensor.waterFlow;
    break;
  }
  return in;
}
} // namespace

void unitc6l::displayLoop(const std::vector<Sensor> &sensors)
{
  const uint32_t now = millis();
  switch (state)
  {
  case State::Off:
    // parkAtBoot() left the panel in reset with both chip selects high.
    pinMode(IO_OLED_CS, OUTPUT);
    digitalWrite(IO_OLED_CS, HIGH);
    pinMode(IO_OLED_DC, OUTPUT);
    pinMode(IO_OLED_RST, OUTPUT);
    digitalWrite(IO_OLED_RST, HIGH);
    state = State::ReleasingReset;
    stateSince = now;
    return;
  case State::ReleasingReset:
    if (now - stateSince < RESET_RELEASE_MS)
      return;
    SPI.begin(IO_LORA_SCK, -1, IO_LORA_MOSI, -1);
    command(kInit, sizeof(kInit));
    setBrightness(BRIGHT);
    lastBrightness = BRIGHT;
    state = State::On;
    lastRefresh = now - REFRESH_MS;
    deviceLog("ecra: SSD1306 64x48 iniciado");
    break;
  case State::On:
    break;
  }
  if (now - lastRefresh < REFRESH_MS)
    return;
  lastRefresh = now;

  const screen::Text text = screen::compose(readInput(sensors));
  screen::render(text, frame);
  push();
  const uint8_t level = dimmer.update(text, now) ? BRIGHT : DIM;
  if (level != lastBrightness)
  {
    setBrightness(level);
    lastBrightness = level;
  }
}
#endif
