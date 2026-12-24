#include "Features.h"
#include "Sensors.h"
#include "DeviceLog.h"
#include "HomeAssistantMqttDiscovery.h"
#include "WebServer.h"
#include "ConfigOnofre.h"
#include "Ld2412.h"
#include "Mqtt.h"
#include "CoreWiFi.h"
// Each driver library only where its module is in the image (Features.h).
// Kept in the order they always had: the order decides where the linker puts
// shared inline code, and an image that did not change must not move.
#ifdef WITH_SENSORS_BASIC
#include <DallasTemperature.h>
#endif
#ifdef WITH_PZEM
#include <PZEM004Tv30.h>
#include <PZEM004T.h>
#endif
#include "CloudIO.h"
#include "HanOnofre.hpp"
#include "HanLink.h"
#include "HanPace.h"
#ifdef WITH_SHT4X
#include <SensirionI2cSht4x.h>
#endif
#ifdef WITH_SENSORS_I2C
#include "Ltr303Lux.h"
#endif
#ifdef WITH_SENSORS_BASIC
#include "DHT.h"
#include <NewPing.h>
#endif
#if defined(ESP8266) && defined(WITH_HAN)
#include <SoftwareSerial.h>
#endif
#include <vector>
#include <new> // std::nothrow
#ifdef ESP32
#include <OpenTherm.h>
// Without WITH_LD2410 / WITH_TMF882X (Features.h) a build leaves a driver and its library out where it
// has no room for it (ESP32C6_DEYE_8M); the feature is then unsupported there.
#ifdef WITH_LD2410
#include <ld2410.h>
#endif
#ifdef WITH_TMF882X
#include "SparkFun_TMF882X_Library.h"
#endif
#ifdef WITH_SEN0676
#include "Sen0676.h"
#endif
#endif
// OpenTherm ot(1, 2);
extern ConfigOnofre config;

#ifdef WITH_SENSORS_I2C
// LTR-303 register access. The lux formula and the gain choice are in
// include/Ltr303Lux.h; the LTR303 library is no longer used (see there why).
namespace ltr303
{
  bool writeRegister(uint8_t address, uint8_t reg, uint8_t value)
  {
    Wire.beginTransmission(address);
    Wire.write(reg);
    Wire.write(value);
    return Wire.endTransmission() == 0;
  }

  bool readRegister(uint8_t address, uint8_t reg, uint8_t &value)
  {
    Wire.beginTransmission(address);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0)
      return false;
    if (Wire.requestFrom(address, static_cast<uint8_t>(1)) != 1)
      return false;
    value = static_cast<uint8_t>(Wire.read());
    return true;
  }

  // Both channels in one read from 0x88 to 0x8B, the order the datasheet asks
  // for: the sensor holds the four data registers from the first byte to the
  // last, so CH0 and CH1 come from the same measurement.
  bool readChannels(uint8_t address, uint16_t &ch0, uint16_t &ch1)
  {
    Wire.beginTransmission(address);
    Wire.write(REG_DATA_CH1_0);
    if (Wire.endTransmission(false) != 0)
      return false;
    if (Wire.requestFrom(address, static_cast<uint8_t>(4)) != 4)
      return false;
    uint8_t b[4];
    for (uint8_t i = 0; i < 4; i++)
      b[i] = static_cast<uint8_t>(Wire.read());
    ch1 = static_cast<uint16_t>(b[0] | (b[1] << 8));
    ch0 = static_cast<uint16_t>(b[2] | (b[3] << 8));
    return true;
  }
} // namespace ltr303
#endif

namespace
{
#if defined(ESP8266) && defined(WITH_PZEM)
// The PZEM's serial port, built once per boot and kept. It used to be built for
// every reading -- every five seconds -- and each time SoftwareSerial allocated
// ~2.5 KB of buffers (2564 bytes) and freed them at the end of the read. That
// churn fragmented the heap, and once a local MQTT broker was connected too a
// read found no 2564 contiguous bytes, new[] failed and the board aborted: a
// PZEM restarting every thirty seconds (4 Dec 2026), named by the crash report.
// One meter per kind is the norm; another one on different pins takes the slot
// over and is rebuilt when it changes, as every read used to be.
//
// Nothing is built unless the largest free block can hold it: a read that has
// to wait for memory is skipped, where an allocation that fails is an abort.
constexpr uint32_t kPzemSerialHeapNeed = 4096;
PZEM004T *pzemV01 = nullptr;
uint8_t pzemV01Rx = 0xFF;
uint8_t pzemV01Tx = 0xFF;
SoftwareSerial *pzemV03Serial = nullptr;
PZEM004Tv30 *pzemV03 = nullptr;
uint8_t pzemV03Rx = 0xFF;
uint8_t pzemV03Tx = 0xFF;

PZEM004T *pzemV01On(uint8_t rx, uint8_t tx)
{
  if (pzemV01 != nullptr && pzemV01Rx == rx && pzemV01Tx == tx)
    return pzemV01;
  delete pzemV01; // other pins: release before building, it needs the room
  pzemV01 = nullptr;
  if (ESP.getMaxFreeBlockSize() < kPzemSerialHeapNeed)
    return nullptr;
  pzemV01 = new (std::nothrow) PZEM004T(rx, tx);
  pzemV01Rx = rx;
  pzemV01Tx = tx;
  return pzemV01;
}

PZEM004Tv30 *pzemV03On(uint8_t rx, uint8_t tx)
{
  if (pzemV03 != nullptr && pzemV03Rx == rx && pzemV03Tx == tx)
    return pzemV03;
  delete pzemV03;
  pzemV03 = nullptr;
  delete pzemV03Serial;
  pzemV03Serial = nullptr;
  if (ESP.getMaxFreeBlockSize() < kPzemSerialHeapNeed)
    return nullptr;
  pzemV03Serial = new (std::nothrow) SoftwareSerial(rx, tx);
  if (pzemV03Serial == nullptr)
    return nullptr;
  pzemV03 = new (std::nothrow) PZEM004Tv30(*pzemV03Serial);
  pzemV03Rx = rx;
  pzemV03Tx = tx;
  return pzemV03;
}
} // namespace

void releaseSensorDriversForUpdate()
{
  delete pzemV01;
  pzemV01 = nullptr;
  delete pzemV03;
  pzemV03 = nullptr;
  delete pzemV03Serial;
  pzemV03Serial = nullptr;
  pzemV01Rx = pzemV01Tx = pzemV03Rx = pzemV03Tx = 0xFF;
}

namespace
{
#elif defined(ESP8266)
} // namespace

// Nothing to release: no PZEM reader in this image.
void releaseSensorDriversForUpdate() {}

namespace
{
#endif

#ifdef WITH_SENSORS_BASIC
struct DallasBus
{
  unsigned int pin;
  OneWire *oneWire;
  DallasTemperature *dallas;
};

static std::vector<DallasBus> dallasBuses;

static DallasTemperature *getDallasForPin(unsigned int pin)
{
  for (auto &bus : dallasBuses)
  {
    if (bus.pin == pin)
    {
      return bus.dallas;
    }
  }
  DallasBus bus;
  bus.pin = pin;
  bus.oneWire = new OneWire(pin);
  bus.dallas = new DallasTemperature(bus.oneWire);
  bus.dallas->begin();
  dallasBuses.push_back(bus);
  return dallasBuses.back().dallas;
}
#endif
} // namespace
FeatureTopic Sensor::readTopic()
{
  return FeatureTopic("onofre", config.chipId, familyToText().c_str(), uniqueId, "metrics");
}
FeatureTopic Sensor::cloudIOreadTopic()
{
  return FeatureTopic(config.cloudIOUsername, config.chipId, familyToText().c_str(), uniqueId, "metrics");
}

#ifdef WITH_HAN
namespace
{
  /** Why the meter's clock was not read, for the payload's "status". Kept in
   *  flash: on the ESP8266 a plain literal is static RAM, and that image has
   *  none to spare. */
  const __FlashStringHelper *hanClockError(uint8_t result)
  {
    if (result == hanpace::ACCESS_DENIED)
      return F("Acesso negado contacte a E-Redes");
    if (result == 0xE2)
      return F("Problemas na comunicação");
    if (result == 0xE1)
      return F("Função Inválida");
    if (result == 0xE0)
      return F("Endereço Inválido");
    return F("Erro desconhecido");
  }

  /** The meter behind a manufacturer and model code (register 0x0003), for
   *  the payload's "meter". The codes are the ones nikito7's Tasmota driver
   *  lists; one it does not list is published as it came, in hexadecimal. */
  String hanMeterName(uint32_t code)
  {
    switch (code)
    {
    case hanpace::JANZ_GPRS_SINGLE_PHASE:
    case hanpace::JANZ_GPRS_THREE_PHASE:
      return F("Janz GPRS");
    case 0x00670002:
    case 0x00671002:
      return F("Landis+Gyr S3");
    case 0x00670003:
    case 0x00671003:
      return F("Landis+Gyr S5");
    case 0x00A80002:
      return F("Sagem CX1000-6");
    case 0x00A80003:
      return F("Sagem S212");
    case 0x00A81002:
      return F("Sagem CX2000-9");
    case 0x00A81003:
      return F("Sagem T215");
    case 0x01030001:
      return F("Ziv");
    case 0x01031000:
      return F("Ziv 5CTD E2F");
    case 0x011A0002:
    case 0x011A0003:
      return F("Kaifa MA109P");
    case 0x011A0004:
      return F("Kaifa MA109H");
    case 0x011A0604:
      return F("Kaifa MA109MP");
    }
    char text[11];
    snprintf_P(text, sizeof(text), PSTR("0x%08X"), static_cast<unsigned int>(code));
    return text;
  }
} // namespace
#endif

#if defined(ESP8266) && defined(WITH_HAN) && defined(HAN_METER_AUTODETECT)
// What the meter has said about its line and its type; same meaning as on the
// ESP32 below. The ESP8266 reads through SoftwareSerial, so reopening it for the
// other stop bits is done where that port lives (Sensor::loop, case HAN).
namespace
{
  // Zero until the reader starts, which sets the stop bits to ONE: a value other
  // than zero here would put the pair in .data, 4 bytes of static RAM.
  hanlink::StopBits hanStopBits;
  hanlink::Phases hanPhases;
} // namespace
uint8_t hanMeterPhases()
{
  return static_cast<uint8_t>(hanPhases);
}
#endif

#if defined(ESP32) && defined(WITH_HAN)
namespace
{
#ifdef ONOFRE_HAN_DIR
  // The RS-485 transceiver (EasyHAN B5: a MAX3485) drives the bus only while a
  // request goes out; ModbusMaster flushes the UART before calling the second.
  void hanDriverEnable() { digitalWrite(ONOFRE_HAN_DIR, HIGH); }
  void hanDriverDisable() { digitalWrite(ONOFRE_HAN_DIR, LOW); }
#endif
#ifdef ONOFRE_HAN_LED
  hanpace::Led hanLed;
#endif
#ifdef HAN_METER_AUTODETECT
  hanlink::StopBits hanStopBits = hanlink::StopBits::ONE;
  hanlink::Phases hanPhases = hanlink::Phases::UNKNOWN;

  void hanBeginSerial()
  {
    Serial1.begin(9600, hanStopBits == hanlink::StopBits::TWO ? SERIAL_8N2 : SERIAL_8N1,
                  SensorRuntimePins::HAN_RX, SensorRuntimePins::HAN_TX);
  }
#endif
} // namespace
#ifdef HAN_METER_AUTODETECT
uint8_t hanMeterPhases()
{
  return static_cast<uint8_t>(hanPhases);
}
#endif
#endif

void Sensor::notifyState()
{
  // Notify by MQTT/Homeassistant
  if (mqttConnected())
  {
    publishOnMqtt(readTopic(), state.c_str(), false);
  }
  // Notify by MQTT OnofreCloud
  if (cloudIOConnected())
  {
    notifyStateToCloudIO(cloudIOreadTopic(), state.c_str());
  }
  // Notify by SSW Webpanel
  sendToServerEvents(uniqueId, state.c_str());
}

void Sensor::notifyStateExceptLocalMqtt()
{
  if (cloudIOConnected())
    notifyStateToCloudIO(cloudIOreadTopic(), state.c_str());
  sendToServerEvents(uniqueId, state.c_str());
}

namespace
{
  /**
   * The LDC1612's registers, named as the datasheet names them.
   *
   * Written out rather than pulled from a library: the whole driver is seven writes
   * and two reads, and a dependency for that would be more code to keep than the
   * code it saves.
   */
  namespace LdcWater
  {
    constexpr uint8_t dataMsbCh0 = 0x00;
    constexpr uint8_t dataLsbCh0 = 0x01;
    constexpr uint8_t rcountCh0 = 0x08;
    constexpr uint8_t settleCountCh0 = 0x10;
    constexpr uint8_t clockDividersCh0 = 0x14;
    constexpr uint8_t errorConfig = 0x19;
    constexpr uint8_t config = 0x1A;
    constexpr uint8_t muxConfig = 0x1B;
    constexpr uint8_t driveCurrentCh0 = 0x1E;
    constexpr uint8_t manufacturerId = 0x7E;
  }

  bool ldcWaterWrite(uint8_t reg, uint16_t value)
  {
    Wire.beginTransmission(Discovery::I2C_LDC1612_ADDRESS);
    Wire.write(reg);
    Wire.write(value >> 8);
    Wire.write(value & 0xFF);
    return Wire.endTransmission() == 0;
  }

  bool ldcWaterReadRegister(uint8_t reg, uint16_t &value)
  {
    Wire.beginTransmission(Discovery::I2C_LDC1612_ADDRESS);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0)
      return false;
    if (Wire.requestFrom(Discovery::I2C_LDC1612_ADDRESS, 2) != 2)
      return false;
    value = ((uint16_t)Wire.read() << 8) | Wire.read();
    return true;
  }
}

bool Sensor::ldcWaterBegin()
{
  uint16_t manufacturer = 0;
  if (!ldcWaterReadRegister(LdcWater::manufacturerId, manufacturer) || manufacturer != 0x5449)
    return false;

  // Resolution over speed. The target turns once per litre — under 1 Hz even at a
  // domestic meter's maximum flow — so the long conversion costs nothing and buys
  // the sensitivity needed to see a target through the meter's cover.
  ldcWaterWrite(LdcWater::config, 0x2801); // sleep while configuring, as required
  ldcWaterWrite(LdcWater::rcountCh0, 0x8000);
  ldcWaterWrite(LdcWater::settleCountCh0, 0x0080);
  ldcWaterWrite(LdcWater::clockDividersCh0, 0x1002);
  ldcWaterWrite(LdcWater::errorConfig, 0x0000);
  ldcWaterWrite(LdcWater::driveCurrentCh0, 0x9000);
  ldcWaterWrite(LdcWater::muxConfig, 0x020C);
  ldcWaterWrite(LdcWater::config, 0x1601); // wake, channel 0, continuous
  return true;
}

long Sensor::ldcWaterRead()
{
  uint16_t msb = 0, lsb = 0;
  if (!ldcWaterReadRegister(LdcWater::dataMsbCh0, msb) ||
      !ldcWaterReadRegister(LdcWater::dataLsbCh0, lsb))
    return -1;
  // The top four bits are error flags, not data: amplitude too high or low, or a
  // conversion that over-ran. Any of them makes the reading meaningless.
  if (msb & 0xF000)
    return -1;
  return ((long)(msb & 0x0FFF) << 16) | lsb;
}

void Sensor::persistWaterTotal()
{
  if (waterUnsavedTurns == 0)
    return;
  waterUnsavedTurns = 0;
  // Asked for, not done here. Writing the configuration file takes hundreds of
  // milliseconds of LittleFS, and this runs inside loopSensors() with the feature
  // lease held — every web request during the write would be answered "busy". The
  // main loop performs it once the lease is free.
  config.requestSaveConfiguration();
  deviceLog("contador agua: %d L por gravar", (int)waterLiters);
}

void Sensor::updateWaterFloor()
{
  // The quiet level is the smallest amplitude seen recently. Two buckets give a
  // sliding window of fifteen to thirty minutes in constant memory: a domestic
  // supply is idle for part of any quarter hour, and thirty minutes bounds how
  // long a wrong guess can persist.
  constexpr unsigned long kQuietPeriodMs = 900000ul;
  if (waterQuietPeriodStart == 0ul)
    waterQuietPeriodStart = millis();
  if (millis() - waterQuietPeriodStart >= kQuietPeriodMs)
  {
    waterQuietPrev = waterQuietNow;
    waterQuietNow = -1;
    waterQuietPeriodStart = millis();
  }
  // Only windows the detector treats as quiet feed the estimate, so a draw does
  // not teach the ceiling its own signal. waterFloor starts at the conservative
  // maximum, which makes everything quiet on the first pass and lets the true
  // ceiling be learnt from below within a period.
  if (waterAmplitude < waterFloor &&
      (waterQuietNow < 0 || waterAmplitude > waterQuietNow))
    waterQuietNow = waterAmplitude;

  long quiet = waterQuietNow;
  if (waterQuietPrev > quiet)
    quiet = waterQuietPrev;
  if (quiet < 0)
    return;  // Nothing measured yet: leave the conservative threshold in place.

  // Twice the quiet ceiling. Measured on an installed meter: the quiet amplitude
  // peaks around 266 counts and a cistern refilling reads 806-1098, so double the
  // ceiling sits at about 530 — clear of the loudest silence by two, and below the
  // quietest real flow by one and a half. A fixed constant cannot do that on
  // somebody else's meter, mount and coil distance, and choosing one by hand
  // already cost a litre in seven.
  long floor = quiet * 2;

  // The clamps bound what the adaptation can get wrong.
  //
  // The lower one stops an unusually still sensor from setting a threshold near
  // zero and counting its own breathing. The quiet level measured here was 130 to
  // 208, so twice it clears 200 anyway and this rarely binds.
  //
  // The upper one is chosen from the flowing amplitude, not picked round: 600 is
  // below the 806 counts measured while a cistern refilled, so the threshold can
  // never climb past a real signal. That matters because amplitude alone cannot
  // tell a steady leak from steady noise — both look like an unvarying level, and
  // over half an hour a leak would teach the sliding minimum its own amplitude.
  // The cap is what keeps the meter counting through it. A leak whose flow is so
  // steady and so weak that it sits under 600 counts remains undetectable this
  // way; separating that from noise needs periodicity, not a threshold, and
  // guessing a number here instead would be exactly the mistake that has already
  // cost a litre in seven.
  //
  // 600 is one meter's number. A calibrated installation brings its own: three
  // quarters of the amplitude measured with a tap open, which keeps the same
  // promise on a mount whose silence alone is louder than 600.
  (void)floor;
#ifdef WITH_WATER_CALIBRATION
  waterFloor = watercal::floorFor(quiet, waterCalibrated() ? waterSignal : 0);
#else
  waterFloor = watercal::floorFor(quiet, 0);
#endif
}

#ifdef WITH_WATER_CALIBRATION
void Sensor::applyWaterCalibration()
{
  if (!waterCalibrated())
  {
    // Back to learning from below the built-in ceiling.
    waterFloor = watercal::kFloorMaxUncalibrated;
    waterQuietNow = waterQuietPrev = -1;
    waterQuietPeriodStart = 0ul;
    return;
  }
  // The measured silence stands in for the last period, so the threshold is
  // right from the first window instead of after a quarter of an hour.
  waterQuietPrev = waterNoise;
  waterQuietNow = -1;
  waterQuietPeriodStart = 0ul;
  waterFloor = watercal::floorFor(waterNoise, waterSignal);
}

bool Sensor::waterCalibrate(const char *action)
{
  if (action == nullptr || driver != SensorDriver::LDC1612)
    return false;
  if (strcmp(action, "start") == 0)
  {
    // Before the filter has settled there is no amplitude to measure.
    if (!waterPrimed || waterWindowsSettled < 2)
      return false;
    waterCal.start(millis());
    deviceLog("contador agua: calibracao iniciada");
    return true;
  }
  if (strcmp(action, "cancel") == 0)
  {
    waterCal.cancel();
    return true;
  }
  if (strcmp(action, "save") == 0)
  {
    if (waterCal.phase != watercal::Phase::DONE ||
        !watercal::usable(waterCal.noise, waterCal.signal))
      return false;
    waterNoise = waterCal.noise;
    waterSignal = waterCal.signal;
    waterCal.cancel();
    applyWaterCalibration();
    deviceLog("contador agua: calibrado, parado %ld, agua %ld, limiar %ld",
              waterNoise, waterSignal, waterFloor);
    config.requestSaveConfiguration();
    return true;
  }
  if (strcmp(action, "clear") == 0)
  {
    waterCal.cancel();
    waterNoise = waterSignal = 0;
    applyWaterCalibration();
    deviceLog("contador agua: calibracao apagada");
    config.requestSaveConfiguration();
    return true;
  }
  return false;
}

/** Where a meter's calibration stands, for whoever is guiding the installer.
 *  A free function so that Sensors.h does not need ArduinoJson. */
void waterCalibrationJson(const Sensor &meter, JsonObject obj)
{
  obj[F("phase")] = watercal::phaseText(meter.waterCal.phase);
  obj[F("ready")] = meter.waterPrimed && meter.waterWindowsSettled >= 2;
  obj[F("amplitude")] = meter.waterAmplitude;
  obj[F("floor")] = meter.waterFloor;
  obj[F("calibrated")] = meter.waterCalibrated();
  obj[F("savedNoise")] = meter.waterNoise;
  obj[F("savedSignal")] = meter.waterSignal;
  if (meter.waterCal.phase == watercal::Phase::IDLE)
    return;
  obj[F("windows")] = meter.waterCal.windows;
  obj[F("windowsNeeded")] = watercal::kQuietWindows + 1;
  obj[F("elapsed")] = (millis() - meter.waterCal.phaseStart) / 1000ul;
  obj[F("turns")] = meter.waterCal.turns;
  obj[F("turnsNeeded")] = watercal::kTurns;
  obj[F("noise")] = meter.waterCal.noise;
  obj[F("signal")] = meter.waterCal.signal;
  obj[F("quality")] = watercal::qualityText(watercal::quality(meter.waterCal.noise, meter.waterCal.signal));
}
#endif // WITH_WATER_CALIBRATION

/**
 * Times one crossing of the trigger and updates the flow from it. Returns true
 * when this crossing is the one that first gives the draw a flow, so the caller
 * can announce it at once.
 *
 * The flow used to come from the gap between two rising crossings, a whole litre
 * apart, so the first litre of a draw only ever produced a figure from the gap
 * to the previous draw (hours, so 0.0) and the apps showed water running from
 * the second litre on. At 10 L/min that is six to twelve seconds after the tap
 * opens: a hand wash appeared once the tap was already shut. Timing both
 * crossings gives a figure after half a turn, and from the third crossing on the
 * gap spans a whole turn again, so a dial whose two halves differ does not make
 * the reading alternate.
 */
bool Sensor::noteWaterEdge(unsigned long now)
{
  // Longer than any gap between crossings at the slowest flow the detector sees.
  constexpr unsigned long kWaterEdgeStaleMs = 20000ul;
  const bool wasRunning = waterFlow != 0.0;
  if (waterLastEdge == 0ul || now - waterLastEdge > kWaterEdgeStaleMs)
  {
    // First crossing of a draw: there is nothing to time it against.
    waterEdgeBefore = 0ul;
    waterLastEdge = now;
    return false;
  }
  double flow;
  if (waterEdgeBefore == 0ul)
    flow = (litersPerTurn / 2.0) / ((now - waterLastEdge) / 60000.0);
  else
    flow = litersPerTurn / ((now - waterEdgeBefore) / 60000.0);
  waterEdgeBefore = waterLastEdge;
  waterLastEdge = now;
  // Above the meter's overload flow (52 L/min) the timing is not water; keep
  // the last figure rather than publish one.
  if (flow > 0.0 && flow <= 60.0)
    waterFlow = flow;
  return !wasRunning && waterFlow != 0.0;
}

void Sensor::publishWaterState()
{
  waterLastPublish = millis();
  JsonDocument doc;
  JsonObject obj = doc.to<JsonObject>();
  state.clear();
  // Litres, because that is the unit the dial counts in and the unit Home Assistant
  // wants for a total_increasing water sensor.
  obj["liters"] = waterLiters;
  obj["flow"] = waterFlow;
  // The signal strength behind those numbers. Published so a count can be judged
  // rather than trusted: the noise floor was calibrated at one meter, and on a
  // bench with no target in front of the coil this sensor counted fourteen
  // phantom litres in seven minutes. Whoever installs the next one needs to see
  // the amplitude, not guess it.
  obj["amplitude"] = waterAmplitude;
  // The threshold the device chose for itself, so an installation can be judged
  // from its own numbers rather than from a constant somebody once measured.
  obj["floor"] = waterFloor;
  serializeJson(doc, state);
  notifyState();
}

#if defined(ESP32) && (defined(WITH_LD2410) || defined(WITH_PRESENCE_LD))
namespace
{
// One command and its answer. Anything else on the line meanwhile (the radar's
// own reports) is dropped: the exchange is a few milliseconds, the reports come
// every 100 ms, and the caller resets its report parser afterwards.
bool radarExchange(Stream &port, ld24::Model model, const ld24::Command &command,
                   ld24::Reported *into, uint32_t timeoutMs)
{
  uint8_t frame[ld24::MAX_FRAME];
  const size_t length = ld24::encode(command, frame);
  port.write(frame, length);
  ld24::AckParser parser;
  const unsigned long started = millis();
  while (millis() - started < timeoutMs)
  {
    while (port.available())
    {
      if (!parser.feed(static_cast<uint8_t>(port.read())) || parser.ack().code != command.code)
        continue;
      if (into != nullptr)
        return ld24::absorb(model, parser.ack(), *into);
      return parser.ack().ok;
    }
    delay(1);
  }
  return false;
}

bool radarRead(Stream &port, ld24::Model model, ld24::Reported &reported)
{
  uint8_t codes[4];
  const size_t count = ld24::readCommands(model, codes);
  for (size_t i = 0; i < count; i++)
    if (!radarExchange(port, model, ld24::simple(codes[i]), &reported, 150))
      return false;
  return true;
}

/**
 * Reads the radar's configuration into sensor.radarReported and, when the user
 * chose something else, writes only what differs and reads it back. Writes go
 * to the radar's flash, so nothing is sent when it already has the values, and
 * nothing at all when the radar could not be read first.
 *
 * Blocking, but short: an answer takes a few milliseconds at these baud rates,
 * and a radar that does not answer costs the two 150 ms tries of the first
 * command. A full LD2410 write is 13 exchanges.
 */
bool syncRadar(Sensor &sensor, Stream &port)
{
  const ld24::Model model = sensor.radarModel();
  while (port.available())
    port.read();
  bool enabled = radarExchange(port, model, ld24::enableConfig(), nullptr, 150);
  if (!enabled)
    enabled = radarExchange(port, model, ld24::enableConfig(), nullptr, 150);
  if (!enabled)
  {
    radarExchange(port, model, ld24::simple(ld24::CMD_END_CONFIG), nullptr, 100);
    return false;
  }
  ld24::Reported reported;
  reported.read = radarRead(port, model, reported);
  if (reported.read && sensor.radarSettings.touchesAnything())
  {
    ld24::sanitize(model, sensor.radarSettings);
    const ld24::Reported target = ld24::desired(model, reported, sensor.radarSettings);
    const ld24::Plan plan = ld24::plan(model, reported, target);
    if (plan.any())
    {
      ld24::Command commands[10];
      const size_t count = ld24::commandsFor(model, plan, target, commands, 10);
      bool written = true;
      for (size_t i = 0; i < count; i++)
        written = radarExchange(port, model, commands[i], nullptr, 300) && written;
      // Rare and worth a line hours later: it changed the radar's own flash.
      deviceLog("%s: radar, %d escrita(s) %s", sensor.name, static_cast<int>(count),
                written ? "aplicadas" : "com falhas");
      ld24::Reported after;
      after.read = radarRead(port, model, after);
      reported = after;
    }
  }
  radarExchange(port, model, ld24::simple(ld24::CMD_END_CONFIG), nullptr, 100);
  sensor.radarReported = reported;
  return reported.read;
}

/** Runs a pending sync when it is due. True when it touched the line, so the
 *  caller resets whatever was parsing the radar's reports. */
bool runRadarSync(Sensor &sensor, Stream &port)
{
  if (!sensor.radarSyncPending || static_cast<long>(millis() - sensor.radarSyncAt) < 0)
    return false;
  if (syncRadar(sensor, port))
  {
    sensor.radarSyncPending = false;
  }
  else if (++sensor.radarSyncTries >= 3)
  {
    // A radar that never answers keeps working as before, untuned.
    sensor.radarSyncPending = false;
    deviceLog("%s: radar sem resposta a leitura da configuracao", sensor.name);
  }
  else
  {
    sensor.radarSyncAt = millis() + 15000ul;
  }
  return true;
}
} // namespace
#endif

void Sensor::driveMotionOutputs(bool detected)
{
  if (!hasMotionOutputs())
    return;
  const motion::Step step = motion::step(motionHold, detected, millis(), motionOffDelay);
  if (step == motion::Step::NONE)
    return;
  for (uint8_t i = 0; i < motion::MAX_OUTPUTS; i++)
  {
    if (motionOutputs[i][0] == '\0')
      continue;
    for (auto &actuator : config.actuatores)
    {
      if (strcmp(actuator.uniqueId, motionOutputs[i]) != 0)
        continue;
      // Lights and switches only. A cover, a gate or a valve chosen in an older
      // or hand-written configuration is left alone: presence must never move one.
      if (!actuator.isLight() && !actuator.isSwitch())
        break;
      if (step == motion::Step::SWITCH_ON)
      {
        if (actuator.state != ActuatorState::ON_CLOSE)
        {
          actuator.changeState(StateOrigin::AUTO, ActuatorState::ON_CLOSE);
          motionHold.owned |= static_cast<uint8_t>(1u << i);
        }
      }
      else if (motionHold.owned & (1u << i))
      {
        actuator.changeState(StateOrigin::AUTO, ActuatorState::OFF_OPEN);
      }
      break;
    }
  }
  if (step == motion::Step::SWITCH_OFF)
    motionHold.owned = 0;
#ifdef DEBUG_ONOFRE
  Log.notice("%s presence outputs: %s" CR, tags::sensors,
             step == motion::Step::SWITCH_ON ? "on" : "off");
#endif
}

void Sensor::loop()
{
  if (!ready)
    return;

#if defined(ESP32) && defined(WITH_HAN) && defined(ONOFRE_HAN_LED)
  // Ends the blink an answer from the meter started. Up here, ahead of the
  // returns below, so the LED is not left lit when Wi-Fi drops mid-blink.
  if (driver == HAN && initialized)
    digitalWrite(ONOFRE_HAN_LED, hanLed.tick(millis()) ? HIGH : LOW);
#endif

  // Stored configurations predate strict pin-array validation. Never index a
  // malformed vector: mark the sensor failed and leave all GPIO/UART state
  // untouched until the configuration is repaired and the device restarts.
  if (!hasRuntimeInputTopology())
  {
#ifdef DEBUG_ONOFRE
    // Do not report this as a count mismatch: a driver missing from the
    // topology switch fails here with the counts matching, and a message
    // reading "expected 2, found 2" sends the reader hunting the wrong bug.
    if (!error)
      Log.error("%s Rejected input topology for %s: driver %s, %u pin(s), "
                "expected %u%s" CR,
                tags::sensors, uniqueId, driverToText().c_str(),
                static_cast<unsigned int>(inputs.size()),
                static_cast<unsigned int>(expectedInputCount(driver)),
                isSupportedOnCurrentTarget(driver)
                    ? ""
                    : " (driver not supported on this target)");
#endif
    setError();
    return;
  }

  // A totaliser must keep counting with the network down. Everything else may
  // wait: publishing is all it would do, and publishOnMqtt already returns
  // without a broker while the event stream sends nothing without a listener.
#ifndef BRINGUP_RUN_SENSORS_OFFLINE
  if (!wifiConnected() && !accumulatesTotal(driver))
  {
    return;
  }
#endif
  if (error)
  {
    if (lastErrorTimestamp + constantsConfig::DEFAULT_TIME_SENSOR_ERROR_CLEAR < millis())
    {
      error = false;
#ifdef HAN_MODE
      // The restart unwedges the HAN UART. An inverter on the LAN that stays
      // offline is not fixed by rebooting this board, so it never counts.
      if (errorCounter >= 5 && driver != DEYE_SOLARMAN && driver != DEYE_BLE)
      {
        config.requestRestart("sensor HAN com erros seguidos");
        return;
      }
#endif
#ifdef DEBUG_ONOFRE
      Log.info("%s Error automatically cleaned. System will try again." CR, tags::sensors);
#endif
    }
    return;
  }

  switch (driver)
  {
  case INVALID_SENSOR:
    return;
#ifdef WITH_DEYE_SOLARMAN
  case DEYE_SOLARMAN:
    // The socket work runs on its own task (DeyeSolarman.cpp); this only
    // hands over a poll or publishes a finished one, so the feature lease is
    // never held across a network timeout.
    deyeSolarmanLoop();
    break;
#endif
#ifdef DEYE_BLE_SUPPORT
  case DEYE_BLE:
    // Same hand-over as above; the radio work runs on DeyeBle.cpp's task.
    deyeBleLoop();
    break;
#endif
#if defined(ESP32) && defined(WITH_TMF882X)
  case TMF882X:
  {
    if (lastRead + delayRead < millis())
    {
      static SparkFun_TMF882X sensor;
      static struct tmf882x_msg_meas_results myResults;
      if (!isInitialized())
      {
        if (!sensor.begin())
        {
#ifdef DEBUG_ONOFRE
          Log.info("%s Error The TMF882X failed to initialize - is the board connected?" CR, tags::sensors);
#endif
          setError();
          return;
        }
      }
      if (sensor.startMeasuring(myResults))
      {
        // print out results
        Serial.println("Measurement:");
        Serial.print("     Result Number: ");
        Serial.print(myResults.result_num);
        Serial.print("  Number of Results: ");
        Serial.println(myResults.num_results);

        for (int i = 0; i < myResults.num_results; ++i)
        {
          Serial.print("       conf: ");
          Serial.print(myResults.results[i].confidence);
          Serial.print(" distance mm: ");
          Serial.print(myResults.results[i].distance_mm);
          Serial.print(" channel: ");
          Serial.print(myResults.results[i].channel);
          Serial.print(" sub_capture: ");
          Serial.println(myResults.results[i].sub_capture);
        }
        Serial.print("     photon: ");
        Serial.print(myResults.photon_count);
        Serial.print(" ref photon: ");
        Serial.print(myResults.ref_photon_count);
        Serial.print(" ALS: ");
        Serial.println(myResults.ambient_light);
        Serial.println();
        JsonDocument doc;
        JsonObject obj = doc.to<JsonObject>();
        state.clear();
        obj["messure"] = 10;
        serializeJson(doc, state);
        doc.clear();
        notifyState();
#ifdef DEBUG_ONOFRE
        Log.notice("%s %s " CR, tags::sensors, state.c_str());
#endif
      }
      Serial.println("jj:");
      lastRead = millis();
    }
  }
  break;
#endif
#ifdef WITH_SENSORS_BASIC
  case DHT_11:
  case DHT_21:
  case DHT_22:
  {
    if (lastRead + delayRead < millis())
    {
      static DHT *dht;
      if (!isInitialized())
      {
        dht = new DHT(inputs[0], driver - 100);
        dht->begin();
      }
      float temperature = dht->readTemperature();
      float humidity = dht->readHumidity();
      lastRead = millis();
      if (isnan(humidity) || isnan(temperature))
      {
#ifdef DEBUG_ONOFRE
        Log.notice("%s DHT ERROR " CR, tags::sensors);
#endif
        return;
      }
      JsonDocument doc;
      JsonObject obj = doc.to<JsonObject>();
      state.clear();
      obj["temperature"] = temperature;
      obj["humidity"] = humidity;
      serializeJson(doc, state);
      doc.clear();
      notifyState();
#ifdef DEBUG_ONOFRE
      Log.notice("%s %s " CR, tags::sensors, state.c_str());
#endif
    }
  }
  break;
  case PIR:
  {
    // Every pass, not once per read interval: the interval paces what is
    // published, and a light that waits for it feels broken.
    if (initialized && hasMotionOutputs())
      driveMotionOutputs(readPINToInt(inputs[0]) != 0);
    if (lastRead + delayRead < millis())
    {
      if (!isInitialized())
      {
        configPIN(inputs[0], INPUT);
      }
      lastRead = millis();
      int currentState = readPINToInt(inputs[0]);
      if (lastBinaryState == currentState)
        return;
      JsonDocument doc;
      JsonObject obj = doc.to<JsonObject>();
      state.clear();
      obj["motion"] = currentState ? Payloads::motionOnPayload : Payloads::motionOffPayload;
      serializeJson(doc, state);
      doc.clear();
      notifyState();
      lastBinaryState = currentState;
#ifdef DEBUG_ONOFRE
      Log.notice("%s %s " CR, tags::sensors, state.c_str());
#endif
    }
  }
  break;
  case RAIN:
  {
    if (lastRead + delayRead < millis())
    {
      if (!isInitialized())
      {
        configPIN(inputs[0], INPUT_PULLUP);
      }

      lastRead = millis();
      int currentState = readPINToInt(inputs[0]);
      if (lastBinaryState == currentState)
        return;
      JsonDocument doc;
      JsonObject obj = doc.to<JsonObject>();
      state.clear();
      obj["rain"] = currentState ? Payloads::rainOnPayload : Payloads::rainOffPayload;
      serializeJson(doc, state);
      doc.clear();
      notifyState();
      lastBinaryState = currentState;

#ifdef DEBUG_ONOFRE
      Log.notice("%s %s " CR, tags::sensors, state.c_str());
#endif
    }
  }
  break;
  case DOOR:
  case WINDOW:
  {
    if (lastRead + delayRead < millis())
    {
      if (!isInitialized())
      {
        configPIN(inputs[0], INPUT_PULLUP);
      }
      lastRead = millis();
      int currentState = readPINToInt(inputs[0]);
      if (lastBinaryState == currentState)
        return;
      JsonDocument doc;
      JsonObject obj = doc.to<JsonObject>();
      state.clear();
      obj["state"] = currentState ? Payloads::windowDoornOnPayload : Payloads::windowDoornOffPayload;
      serializeJson(doc, state);
      doc.clear();
      notifyState();
      lastBinaryState = currentState;
#ifdef DEBUG_ONOFRE
      Log.notice("%s %s " CR, tags::sensors, state.c_str());
#endif
    }
  }
  break;
#endif
#ifdef WITH_WATER_METER
  case LDC1612:
  {
    // Fifty samples a second, and not one per loop iteration.
    //
    // Reading on every pass was written when the target was assumed to spin fast. It
    // does not — once per litre, so under 1 Hz even at a domestic meter's maximum —
    // and the cost of the assumption was severe: an I2C transaction every iteration
    // holds the feature lease almost continuously, so the panel answered "feature
    // configuration is busy" and the captive portal would not open at all.
    //
    // At 50 Hz there are still seventy samples per revolution, and the lease is free
    // the rest of the time.
    // 2^8 samples at fifty a second is 5.1 s.
    //
    // A ten-minute constant (shift 15) was tried and measured 5% against the
    // dial where this measures 65%: with a long constant the residual carries a
    // slow offset instead of sitting on zero, and the hysteresis below — which
    // rearms only when the residual falls past minus the trigger — then never
    // rearms. One turn per draw gets counted and the rest are lost. Lengthening
    // the constant needs the trigger referred to the residual's own local mean
    // first, which is a design change, not a constant.
    constexpr int kWaterSlowShift = 8;
    constexpr unsigned long kWaterReadInterval = 20ul;
    if (lastRead + kWaterReadInterval > millis())
      return;
    lastRead = millis();

    if (!isInitialized())
    {
      if (!ldcWaterBegin())
      {
        // Keep trying rather than giving up until the next reboot: a long cable to a
        // meter pit is exactly where an intermittent bus shows up. Complaining once a
        // minute, because the log is a small ring buffer and a dead sensor would
        // otherwise fill it and push out everything else.
        reInit();
        if (waterWindowStart == 0ul || millis() - waterWindowStart > 60000ul)
        {
          waterWindowStart = millis();
          deviceLog("contador agua: sem resposta i2c");
        }
        return;
      }
      deviceLog("contador agua: %s ligado", FeatureDrivers::LDC1612);
    }

    const long value = ldcWaterRead();
    // Zero is not a reading. Asked immediately after begin(), before the first
    // conversion has finished, the LDC1612 answers zero with no error bit set —
    // and seeding the baseline with it left the filter climbing from zero to
    // forty-four million, which at a ten-minute time constant blinded the
    // detector for the best part of an hour after every restart. A coil in front
    // of a target never reads anywhere near zero.
    if (value <= 0)
      return;
    waterLastSample = millis();

    if (!waterPrimed)
    {
      waterSlowScaled = static_cast<int64_t>(value) << kWaterSlowShift;
      waterSlowAverage = value;
      waterLongMinNow = waterLongMaxNow = 0;
      waterLongMinPrev = waterLongMaxPrev = 0;
      waterLongPeriodStart = millis();
      waterPrimed = true;
      waterPrimedAt = millis();
      waterWindowStart = millis();
      waterResidualMin = waterResidualMax = 0;
    }
    // Integer arithmetic throughout: no floats in a loop that runs fifty times a
    // second on a part without an FPU to spare.
    //
    // Ten minutes of time constant, chosen by simulation against three hours of
    // real samples taken while the house slept and the only water moving was a
    // leak: at five seconds the detector found one litre where ten had passed,
    // and at this setting it found eleven. The old five seconds came from an
    // assumption that the target span fast, which it does not.
    waterSlowScaled += value - (waterSlowScaled >> kWaterSlowShift);
    waterSlowAverage = static_cast<long>(waterSlowScaled >> kWaterSlowShift);
    const long residual = value - waterSlowAverage;

    if (residual < waterResidualMin)
      waterResidualMin = residual;
    if (residual > waterResidualMax)
      waterResidualMax = residual;

    // Fast attack, slow release.
    //
    // The amplitude used to be recomputed only at the window boundaries, so at
    // the start of a draw it still described the silence before it. Measured
    // overnight: the first turn of a draw was judged with an amplitude of 605 to
    // 850 while the settled figure six seconds later was about 1800, and the
    // floor sits at 600 — so a draw that begins gently loses its first litre.
    // Ten litres went missing over fifteen hours that way, about one per draw.
    //
    // Rising immediately can only open the gate sooner; it never lowers the
    // amplitude, because the value from the last completed window is kept as the
    // floor of this comparison. The release stays on the eight-second window.
    const long liveSpan = waterResidualMax - waterResidualMin;
    if (liveSpan > waterAmplitude)
      waterAmplitude = liveSpan;

    // Eight seconds, measured and not chosen.
    //
    // Three seconds was justified by the meter's *maximum* flow and never held
    // against a real one. At 4.7 L/min a revolution takes 12.7 s, so a
    // three-second window measured 42% of the swing: the device published
    // amplitudes of 166 to 714 against its own floor of 600 while water was
    // visibly running, and counted 9 litres out of 35 — 26%.
    //
    // Full-rate bursts through one draw put the real cycle at 950 counts over
    // 12.7 s. Simulating the whole detector, hysteresis included, over five of
    // those bursts: three seconds finds 6 turns of 12, eight seconds finds 11,
    // fifteen finds 6 again — a longer window raises the amplitude, which raises
    // the trigger, which makes the rearm harder. Eight is the top of a plateau
    // that holds across every trigger fraction tried, not a fragile maximum.
    if (millis() - waterWindowStart > 8000ul)
    {
      waterAmplitude = waterResidualMax - waterResidualMin;
#ifdef WITH_WATER_CALIBRATION
      // A calibration measures whole windows, the figure the detector acts on.
      waterCal.window(waterAmplitude, millis());
#endif
      waterResidualMin = waterResidualMax = residual;
      waterWindowStart = millis();
      if (waterWindowsSettled < 2)
        waterWindowsSettled++;
    }

    // The long window, twenty minutes to a bucket, so its span is twenty to
    // forty. Long enough to hold a whole revolution at three litres an hour,
    // which is the regime the three-second window cannot see at all.
    constexpr unsigned long kWaterLongPeriodMs = 1200000ul;
    if (waterLongPeriodStart == 0ul ||
        millis() - waterLongPeriodStart >= kWaterLongPeriodMs)
    {
      waterLongMinPrev = waterLongMinNow;
      waterLongMaxPrev = waterLongMaxNow;
      waterLongMinNow = waterLongMaxNow = residual;
      waterLongPeriodStart = millis();
    }
    if (residual < waterLongMinNow)
      waterLongMinNow = residual;
    if (residual > waterLongMaxNow)
      waterLongMaxNow = residual;
    const long longMin = waterLongMinPrev < waterLongMinNow ? waterLongMinPrev : waterLongMinNow;
    const long longMax = waterLongMaxPrev > waterLongMaxNow ? waterLongMaxPrev : waterLongMaxNow;
    const long longAmplitude = longMax - longMin;
    // Measured, not used. Taking the larger of the two windows inflated the
    // trigger, and with it the amount the residual had to fall by to rearm — the
    // same defect as the long time constant, from the other side. The long window
    // stays here because it is what a leak needs, and it costs nothing to keep
    // measuring while the trigger is made independent of it.
    (void)longAmplitude;

    // Three time constants of the high-pass filter. Until the slow average has
    // caught up with the raw reading there is no meaningful residual to threshold,
    // so measure the noise but never count a turn.
    constexpr unsigned long kWaterWarmupMs = 30000ul;
    if (millis() - waterPrimedAt < kWaterWarmupMs)
    {
      // Keep the window fresh so the first amplitude after warm-up describes the
      // settled signal rather than the settling.
      waterResidualMin = waterResidualMax = residual;
      waterAmplitude = 0;
      waterWindowsSettled = 0;
      return;
    }

    // Wait for one whole window before trusting an amplitude. Counting on the
    // first one after warm-up invented a litre on a real board: that window's
    // extremes were reset at the warm-up boundary, so it measured a fraction of
    // three seconds. Three seconds of caution, against a litre per restart.
    if (waterWindowsSettled < 2)
      return;

#ifdef WITH_WATER_CALIBRATION
    // A calibration in progress. While the installer says the water is shut,
    // whatever the coil sees is noise by definition and counts nothing; with
    // the tap open the turns are real and are counted against twice the
    // silence just measured, which is the only threshold known at that point.
    waterCal.tick(millis());
    if (waterCal.holdsCount())
    {
      waterAbove = false;
      return;
    }

    // Below the threshold the window is the sensor breathing, not water. The
    // threshold is measured, not compiled in: see updateWaterFloor().
    if (waterCal.phase == watercal::Phase::FLOW)
      waterFloor = watercal::provisionalFloor(waterCal.noise);
    else
    {
      // The provisional threshold ends with the calibration.
      if (waterCalWasFlowing)
        applyWaterCalibration();
      updateWaterFloor();
    }
    waterCalWasFlowing = waterCal.phase == watercal::Phase::FLOW;
#else
    // Below the threshold the window is the sensor breathing, not water. The
    // threshold is measured, not compiled in: see updateWaterFloor().
    updateWaterFloor();
#endif

    // An amplitude far above anything water can produce is a bus glitch or a
    // re-initialisation, not flow. Measured on an installed meter: the quiet
    // ceiling sits near 300 counts and a real draw reads 800 to 1400, so the
    // signal is about five times the silence. Fifty times is therefore an order
    // of magnitude above any genuine reading, and it catches what actually
    // happened: a window of 90,911 counts counted a litre that never flowed.
    // Expressed against the learnt ceiling rather than as a constant, because
    // the ratio holds across installations while the absolute value does not.
    if (waterQuietNow > 0 && waterAmplitude / 50 > waterQuietNow)
    {
      // Drop the window rather than the reading: the next one is measured from
      // scratch, so a single glitch cannot leave a stale amplitude behind.
      waterResidualMin = waterResidualMax = residual;
      waterAmplitude = 0;
      waterWindowStart = millis();
      return;
    }

    if (waterAmplitude > waterFloor)
    {
      // Trigger on the residual against its own amplitude. Comparing the raw value
      // against the slow average instead lost one turn in seven on a real meter,
      // because a shallow cycle riding on a moving average never reached a fixed
      // offset from it.
      const long trigger = waterAmplitude / 10;
      // A DN15 domestic meter turns once per litre and cannot pass more than its
      // overload flow, Q4 = 3.125 m3/h on this Aquadis+ — about 52 L/min, or one
      // turn every 1.15 s. Anything faster is not water, so refuse to count it.
      //
      // 1200 and not 1000: a one-second gate admits 60 L/min, which is above that
      // ceiling, and a bench board duly reported a turn at 58.88 L/min. The
      // number here has to come from the meter's rating, not from a round figure.
      constexpr unsigned long kWaterMinTurnIntervalMs = 1200ul;
      const bool tooSoon = waterLastTurn > 0ul &&
                           millis() - waterLastTurn < kWaterMinTurnIntervalMs;
      if (!waterAbove && residual > trigger && !tooSoon)
      {
        waterAbove = true;
        const unsigned long now = millis();
        noteWaterEdge(now);
        waterLastTurn = now;
        waterLiters += litersPerTurn;
        waterUnsavedTurns++;
#ifdef WITH_WATER_CALIBRATION
        waterCal.turn(waterAmplitude);
#endif
        publishWaterState();
        // A long continuous draw — filling a pool — would otherwise reach the next
        // checkpoint only when it stopped, and lose everything to a power cut.
        //
        // Ten litres, not a hundred. A hundred was chosen to spare the flash and
        // it costs too much: whatever has not reached disk is lost on any restart,
        // and two litres went missing during a single installation simply because
        // the board was power-cycled twice. Ten litres of granularity is a couple
        // of dozen writes a day on a domestic supply, which the flash will outlive.
        if (waterUnsavedTurns >= 10)
          persistWaterTotal();
      }
      else if (waterAbove && residual < -trigger)
      {
        waterAbove = false;
        // The falling crossing counts no litre, but it is half a turn of timing.
        // Announced only when it is what first shows the water running: after
        // that the rising crossings publish often enough.
        if (noteWaterEdge(millis()))
          publishWaterState();
      }
    }

    // Announce the total even when nothing is running. The first publish happens
    // as soon as the sensor has a reading, so the panel never sits on a dash
    // waiting for somebody to open a tap.
    constexpr unsigned long kWaterPublishInterval = 60000ul;
    if (waterLastPublish == 0ul ||
        millis() - waterLastPublish >= kWaterPublishInterval)
      publishWaterState();

    // No crossing for three half-turns at the last pace means the tap is shut,
    // not that the flow held. Never sooner than six seconds, never later than
    // twenty: a fixed twenty seconds kept a two-second hand wash on screen for
    // twenty more.
    unsigned long stopAfter = 20000ul;
    if (waterEdgeBefore > 0ul && waterLastEdge > waterEdgeBefore)
    {
      const unsigned long paced = 3ul * (waterLastEdge - waterEdgeBefore);
      stopAfter = paced < 6000ul ? 6000ul : (paced > 20000ul ? 20000ul : paced);
    }
    if (waterLastEdge > 0ul && millis() - waterLastEdge > stopAfter && waterFlow != 0.0)
    {
      waterFlow = 0.0;
      // The next draw starts its timing afresh, not from this one's last crossing.
      waterLastEdge = waterEdgeBefore = 0ul;
      publishWaterState();
      // The end of a draw is the natural moment to write the total: once per use of
      // water rather than once per litre. A domestic day is a handful of writes.
      persistWaterTotal();
    }
  }
  break;
#endif
#ifdef WITH_SHT4X
  case SHT4X:
  {

    if (lastRead + delayRead < millis())
    {

      static SensirionI2cSht4x sensor;
      if (!isInitialized())
      {
        sensor.begin(Wire, Discovery::I2C_SHT4X_ADDRESS);
        sensor.softReset();
        lastRead = millis();
        return;
      }
      float temperature = 0.0;
      float humidity = 0.0;
      if (!sensor.measureLowestPrecision(temperature, humidity))
      {
        JsonDocument doc;
        JsonObject obj = doc.to<JsonObject>();
        state.clear();
        obj["temperature"] = temperature;
        obj["humidity"] = humidity;
        serializeJson(doc, state);
        doc.clear();
        notifyState();
        lastRead = millis();
#ifdef DEBUG_ONOFRE
        Log.notice("%s %s " CR, tags::sensors, state.c_str());
#endif
      }
    }
  }
  break;
#endif
#ifdef WITH_SENSORS_I2C
  case LTR303X:
  {
    if (lastRead + delayRead < millis())
    {
      lastRead = millis();
      // The gain the sensor is set to, chosen from the last sample (one sensor
      // per board, at its fixed address). Integration time stays at 100 ms.
      static uint8_t ltrGain = ltr303::START_GAIN;
      const uint8_t address = static_cast<uint8_t>(hwAddress);
      if (!isInitialized())
      {
        ltrGain = ltr303::START_GAIN;
        ltr303::writeRegister(address, ltr303::REG_MEAS_RATE, ltr303::measRateByte(ltr303::INTEGRATION, ltr303::REPEAT_RATE));
        // Gain and active mode in one write: a separate power-up write of 0x01
        // would set the gain back to 1X.
        ltr303::writeRegister(address, ltr303::REG_CONTR, ltr303::controlByte(ltrGain));
        return;
      }
      // A sensor that lost power is back in standby at 1X: set it again.
      uint8_t control = 0;
      if (!ltr303::readRegister(address, ltr303::REG_CONTR, control))
        return;
      if (control != ltr303::controlByte(ltrGain))
      {
        ltr303::writeRegister(address, ltr303::REG_CONTR, ltr303::controlByte(ltrGain));
        return;
      }
      // Only data measured with the gain the lux is divided by.
      uint8_t status = 0;
      if (!ltr303::readRegister(address, ltr303::REG_STATUS, status) ||
          !ltr303::statusValid(status) || ltr303::statusGain(status) != ltrGain)
        return;
      uint16_t ch0 = 0, ch1 = 0;
      if (!ltr303::readChannels(address, ch0, ch1))
        return;
      const uint8_t gain = ltrGain;
      float lux = 0.0f;
      const bool measured = ltr303::computeLux(ch0, ch1, gain, ltr303::INTEGRATION, lux);
      // Automatic gain: at most one step per sample, the new gain applies from
      // the next one. A saturated sample is not published.
      const uint8_t next = ltr303::nextGain(ch0, ch1, gain);
      if (next != gain && ltr303::writeRegister(address, ltr303::REG_CONTR, ltr303::controlByte(next)))
        ltrGain = next;
      if (!measured)
        return;
      if (millis() < 25000)
      {
#ifdef DEBUG_ONOFRE
        Log.notice("%s LTR303 Calibration " CR, tags::sensors);
#endif
        return;
      }
      JsonDocument doc;
      JsonObject obj = doc.to<JsonObject>();
      state.clear();
      // Raw values: gain is the ALS_CONTR gain code (0..3 = 1X..8X, 6 = 48X,
      // 7 = 96X), ch0 and ch1 the counts at that gain and 100 ms.
      obj["gain"] = gain;
      obj["ch0"] = ch0;
      obj["ch1"] = ch1;
      obj["lux"] = roundf(lux * 100.0f) / 100.0f;
      serializeJson(doc, state);
      doc.clear();
      notifyState();
#ifdef DEBUG_ONOFRE
      Log.notice("%s %s " CR, tags::sensors, state.c_str());
#endif
    }
  }
  break;
#endif
#ifdef WITH_SENSORS_BASIC
  case DS18B20:
  {
    if (lastRead + delayRead < millis())
    {
      DallasTemperature *dallas = getDallasForPin(inputs[0]);

      JsonDocument doc;
      JsonObject obj = doc.to<JsonObject>();
      state.clear();
      lastRead = millis();
      dallas->requestTemperatures();
      obj["temperature"] = dallas->getTempCByIndex(0);
      serializeJson(doc, state);
      doc.clear();
      notifyState();
#ifdef DEBUG_ONOFRE
      Log.notice("%s %s " CR, tags::sensors, state.c_str());
#endif
    }
  }
  break;
  case HCSR04:
  {
    if (lastRead + delayRead < millis())
    {
      NewPing sonar(inputs[0], inputs[1], 350);

      JsonDocument doc;
      JsonObject obj = doc.to<JsonObject>();
      state.clear();
      lastRead = millis();
      unsigned int distance = sonar.ping_cm();
      obj["distance"] = distance;
      serializeJson(doc, state);
      doc.clear();
      notifyState();
#ifdef DEBUG_ONOFRE
      Log.notice("%s %s " CR, tags::sensors, state.c_str());
#endif
    }
  }
  break;
#endif

#ifdef WITH_HAN
  case HAN:
  {
    static ModbusMaster *modbus;
    // One Modbus request per call, a second apart (include/HanPace.h): the
    // pass is spread over the loop instead of holding it for its whole length.
    static hanpace::Pacer hanPacer;
#ifdef ESP32
    if (!isInitialized())
    {
      modbus = new ModbusMaster();
#ifdef HAN_METER_AUTODETECT
      hanBeginSerial();
#else
      Serial1.begin(9600, SERIAL_8N1,
                    SensorRuntimePins::HAN_RX,
                    SensorRuntimePins::HAN_TX);
#endif
      modbus->begin(1, Serial1);
#ifdef ONOFRE_HAN_DIR
      pinMode(ONOFRE_HAN_DIR, OUTPUT);
      digitalWrite(ONOFRE_HAN_DIR, LOW);
      modbus->preTransmission(hanDriverEnable);
      modbus->postTransmission(hanDriverDisable);
#endif
#ifdef ONOFRE_HAN_LED
      // On from power-up, as the board's own firmware does; the first correct
      // answer from the meter turns it off, so a lit LED means "no meter".
      pinMode(ONOFRE_HAN_LED, OUTPUT);
      digitalWrite(ONOFRE_HAN_LED, HIGH);
#endif
    }
#endif

#ifdef ESP8266
    static SoftwareSerial softwareSerial = SoftwareSerial(inputs[1], inputs[0]);

    if (!isInitialized())
    {
      modbus = new ModbusMaster();
      softwareSerial.begin(9600, SWSERIAL_8N1);
      modbus->begin(1, softwareSerial);
#ifdef HAN_METER_AUTODETECT
      hanStopBits = hanlink::StopBits::ONE;
#endif
    }
#endif

#ifdef HAN_METER_AUTODETECT
    // This build works the line and the meter type out from the answers.
    const bool hanAutodetect = true;
    hanlink::StopBits &stopBits = hanStopBits;
    hanlink::Phases &phases = hanPhases;
#else
    // Fixed 8N1, single-phase reading: nothing is probed and nothing changes.
    const bool hanAutodetect = false;
    hanlink::StopBits stopBits = hanlink::StopBits::ONE;
    hanlink::Phases phases = hanlink::Phases::UNKNOWN;
#endif
    // lastRead is when the pass in hand (or the last one) started; a new one
    // starts delayRead later, or right after this one if it took longer.
    const hanpace::Outcome han = hanpace::poll(hanPacer, *modbus, millis, lastRead, delayRead,
                                               hanAutodetect, stopBits, phases);
    if (han.started)
    {
      lastRead = han.at;
    }
    if (han.sent)
    {
#ifdef DEBUG_ONOFRE
      if (han.result != modbus->ku8MBSuccess)
        Log.info("%s HAN  Error: %d. " CR, tags::sensors, han.result);
#endif
#ifdef HAN_METER_AUTODETECT
      // A silent meter may want the other stop bits (some Ziv meters use 8N2):
      // the next request asks with them.
      if (han.reopenSerial)
      {
#ifdef ESP32
        Serial1.end();
        hanBeginSerial();
#else
        softwareSerial.end();
        softwareSerial.begin(9600, hanStopBits == hanlink::StopBits::TWO ? SWSERIAL_8N2 : SWSERIAL_8N1);
#endif
      }
      // Home Assistant is told about the per-phase entities as soon as the
      // meter has said it is three-phase (EB3).
      if (han.threePhaseFound)
        addToHomeAssistant(*this);
#endif
#if defined(ESP32) && defined(ONOFRE_HAN_LED)
      // A blink for every correct answer, per request; lit and left lit by
      // any error, until the next correct answer. Sensor::loop() ends the blink.
      digitalWrite(ONOFRE_HAN_LED, hanLed.answer(han.step, han.result, millis()) ? HIGH : LOW);
#endif
    }
    if (han.finished)
    {
      JsonDocument
          doc;
      JsonObject obj = doc.to<JsonObject>();
      state.clear();
      // A single register may fail without costing the rest of the payload:
      // its fields are left out. Two failures in a row mean the meter has gone
      // quiet, and the pass stopped there. A single bad register must not
      // pause polling, or every field after it disappears from Home Assistant
      // -- which is how demandControl was lost between 9.163 and 9.168.
      if (!hanPacer.pass->has(hanpace::Step::CLOCK))
        obj["status"] = hanClockError(hanPacer.pass->clockResult);
#ifdef HAN_METER_AUTODETECT
      hanpace::render(*hanPacer.pass, hanPacer.profile, obj, hanpace::WithPhases());
#else
      hanpace::render(*hanPacer.pass, hanPacer.profile, obj, hanpace::SinglePhaseOnly());
#endif
      // Escalate once, after the pass, never in the middle of it: an error
      // pauses this loop, and a pass paused half-way would publish stale data.
      if (hanPacer.pass->failed())
      {
        setError();
      }
      hanpace::finish(hanPacer);
      obj["errorCount"] = errorCounter;
      if (!error)
      {
        obj["status"] = "HAN OK";
      }
      obj["signal"] = WiFi.RSSI();
#ifdef HAN_METER_AUTODETECT
#ifdef ESP8266
      // From flash, like the fixed value below.
      obj["comm"] = hanStopBits == hanlink::StopBits::TWO ? F("SWSERIAL_8N2") : F("SWSERIAL_8N1");
      if (hanPhases != hanlink::Phases::UNKNOWN)
        obj[F("phases")] = static_cast<uint8_t>(hanPhases);
#else
      obj["comm"] = hanStopBits == hanlink::StopBits::TWO ? "SERIAL_8N2" : "SERIAL_8N1";
      if (hanPhases != hanlink::Phases::UNKNOWN)
        obj["phases"] = static_cast<uint8_t>(hanPhases);
#endif
#else
      // From flash: on the ESP8266 that pays for the meter's identity above.
      obj["comm"] = F("SWSERIAL_8N1");
#endif
      // Who made the meter, once it has said so. Never there before that.
      if (hanPacer.meter.known())
        obj[F("meter")] = hanMeterName(hanPacer.meter.code);
      serializeJson(obj, state);
      doc.clear();
      notifyState();
#ifdef DEBUG_ONOFRE
      Log.notice("%s %s " CR, tags::sensors, state.c_str());
#endif
    }
  }
  break;
#endif
#if defined(ESP32) && defined(WITH_LD2410)
  case LD2410:
  {
    static ld2410 radar;
    if (initialized)
    {
      radar.read();
      // A radar that stopped answering counts as an empty room, so the delay
      // still runs and the lights do not stay on for ever.
      driveMotionOutputs(radar.isConnected() && radar.presenceDetected());
    }
    if (lastRead + delayRead < millis())
    {
      if (!isInitialized())
      {

        Serial1.begin(256000, SERIAL_8N1, inputs[0], inputs[1]);
        delay(500);
        // begin() asks for the firmware version and is true when the radar
        // answered. A radar that did not may still report, so reading goes on.
        if (!radar.begin(Serial1))
        {
          deviceLog("%s: LD2410 nao respondeu ao arranque", name);
        }
        requestRadarSync();
      }
      if (runRadarSync(*this, Serial1))
      {
        // The exchange took bytes off the line under the library's parser:
        // start it afresh rather than let it finish a frame with them.
        radar = ld2410();
        radar.begin(Serial1, false);
      }
      lastRead = millis();

      if (radar.isConnected())
      {
        JsonDocument
            doc;
        JsonObject obj = doc.to<JsonObject>();
        state.clear();

        if (radar.presenceDetected())
        {
          lastBinaryState = true;
          obj["occupancy"] = Payloads::presenceOnPayload;
          if (radar.stationaryTargetDetected())
          {
            obj["stationaryTargetDistance"] = radar.stationaryTargetDistance();
            obj["stationaryTargetEnergy"] = radar.stationaryTargetEnergy();
          }
          else
          {
            obj["stationaryTargetDistance"] = 0;
            obj["stationaryTargetEnergy"] = 0;
          }
          if (radar.movingTargetDetected())
          {
            obj["movingTargetDistance"] = radar.movingTargetDistance();
            obj["movingTargetEnergy"] = radar.movingTargetEnergy();
            obj["motion"] = Payloads::motionOnPayload;
          }
          else
          {
            obj["movingTargetEnergy"] = 0;
            obj["movingTargetDistance"] = 0;
            obj["motion"] = Payloads::motionOffPayload;
          }
        }
        else
        {
          if (lastBinaryState == false)
            return;
          obj["stationaryTargetDistance"] = 0;
          obj["stationaryTargetEnergy"] = 0;
          obj["occupancy"] = Payloads::presenceOffPayload;
          obj["movingTargetEnergy"] = 0;
          obj["movingTargetDistance"] = 0;
          obj["motion"] = Payloads::motionOffPayload;
          lastBinaryState = false;
        }
        serializeJson(doc, state);
        doc.clear();
        notifyState();
#ifdef DEBUG_ONOFRE
        Log.notice("%s %s " CR, tags::sensors, state.c_str());
#endif
      }
    }
    break;
  }
#endif
#ifdef ESP32
#ifdef WITH_PRESENCE_LD
  case LD2420:
  {
    // Hi-Link LD2420 in its default "simple" output mode (115200 8N1).
    // The radar prints ASCII lines: "ON" / "OFF" for presence and
    // "Range <cm>" with the distance of the target while it is present.
    static char line[24];
    static size_t lineLen = 0;
    static bool present = false;
    static int rangeCm = 0;
    static unsigned long lastFrame = 0;

    if (!isInitialized())
    {
      Serial1.begin(115200, SERIAL_8N1, inputs[0], inputs[1]);
      lineLen = 0;
      present = false;
      rangeCm = 0;
      lastFrame = 0;
      lastRead = millis();
      return;
    }

    while (Serial1.available())
    {
      const char c = static_cast<char>(Serial1.read());
      if (c == '\n' || c == '\r')
      {
        if (lineLen > 0)
        {
          line[lineLen] = '\0';
          if (strcmp(line, "ON") == 0)
          {
            present = true;
            lastFrame = millis();
          }
          else if (strcmp(line, "OFF") == 0)
          {
            present = false;
            rangeCm = 0;
            lastFrame = millis();
          }
          else if (strncmp(line, "Range ", 6) == 0)
          {
            rangeCm = atoi(line + 6);
            lastFrame = millis();
          }
          lineLen = 0;
        }
      }
      else if (lineLen < sizeof(line) - 1)
      {
        line[lineLen++] = c;
      }
      else
      {
        lineLen = 0; // overflow: drop the line and resync
      }
    }

    // The same rule as the published state below: no frame for 10 s is a radar
    // that is unplugged, and that counts as an empty room.
    driveMotionOutputs(present && lastFrame != 0 && millis() - lastFrame <= 10000ul);

    if (lastRead + delayRead < millis())
    {
      lastRead = millis();
      // No frame at all for 10 s means the radar is unplugged or mis-wired.
      if (lastFrame == 0 || millis() - lastFrame > 10000ul)
      {
#ifdef DEBUG_ONOFRE
        Log.error("Ld2420 sem dados " CR, tags::sensors);
#endif
        return;
      }

      JsonDocument doc;
      JsonObject obj = doc.to<JsonObject>();
      state.clear();

      if (present)
      {
        lastBinaryState = true;
        obj["occupancy"] = Payloads::presenceOnPayload;
        obj["motion"] = Payloads::motionOnPayload;
        obj["distance"] = rangeCm;
      }
      else
      {
        if (lastBinaryState == false)
          return;
        lastBinaryState = false;
        obj["occupancy"] = Payloads::presenceOffPayload;
        obj["motion"] = Payloads::motionOffPayload;
        obj["distance"] = 0;
      }
      serializeJson(doc, state);
      doc.clear();
      notifyState();
#ifdef DEBUG_ONOFRE
      Log.notice("%s %s " CR, tags::sensors, state.c_str());
#endif
    }
  }
  break;

  case LD2412:
  {
    // Hi-Link LD2412 (115200 8N1). It reports by itself, in frames of the
    // LD2410's family; include/Ld2412.h reads them. The state published has
    // the LD2410's keys, so the cloud, the apps and Home Assistant read it
    // without knowing this is a different part.
    static ld2412::Parser parser;
    static ld2412::Report seen;
    static unsigned long lastFrame = 0;

    if (!isInitialized())
    {
      Serial1.begin(115200, SERIAL_8N1, inputs[0], inputs[1]);
      parser = ld2412::Parser();
      seen = ld2412::Report();
      lastFrame = 0;
      lastRead = millis();
      // Give the radar a second after power-up before asking for its settings.
      requestRadarSync(1000ul);
      return;
    }

    if (runRadarSync(*this, Serial1))
      parser = ld2412::Parser();

    while (Serial1.available())
    {
      if (parser.feed(static_cast<uint8_t>(Serial1.read())))
      {
        seen = parser.report();
        lastFrame = millis();
      }
    }

    // No frame for 10 s is a radar that is unplugged or mis-wired: an empty
    // room as far as the outputs go, and nothing to publish.
    const bool alive = lastFrame != 0 && millis() - lastFrame <= 10000ul;
    const bool present = alive && (seen.moving || seen.still);
    driveMotionOutputs(present);

    if (lastRead + delayRead < millis())
    {
      lastRead = millis();
      if (!alive)
      {
#ifdef DEBUG_ONOFRE
        Log.error("%s LD2412 sem dados" CR, tags::sensors);
#endif
        return;
      }

      JsonDocument doc;
      JsonObject obj = doc.to<JsonObject>();
      state.clear();

      if (present)
      {
        lastBinaryState = true;
        obj["occupancy"] = Payloads::presenceOnPayload;
        obj["stationaryTargetDistance"] = seen.still ? seen.stillDistance : 0;
        obj["stationaryTargetEnergy"] = seen.still ? seen.stillEnergy : 0;
        obj["movingTargetDistance"] = seen.moving ? seen.movingDistance : 0;
        obj["movingTargetEnergy"] = seen.moving ? seen.movingEnergy : 0;
        obj["motion"] = seen.moving ? Payloads::motionOnPayload : Payloads::motionOffPayload;
      }
      else
      {
        if (lastBinaryState == false)
          return;
        lastBinaryState = false;
        obj["stationaryTargetDistance"] = 0;
        obj["stationaryTargetEnergy"] = 0;
        obj["occupancy"] = Payloads::presenceOffPayload;
        obj["movingTargetEnergy"] = 0;
        obj["movingTargetDistance"] = 0;
        obj["motion"] = Payloads::motionOffPayload;
      }
      serializeJson(doc, state);
      doc.clear();
      notifyState();
#ifdef DEBUG_ONOFRE
      Log.notice("%s %s " CR, tags::sensors, state.c_str());
#endif
    }
  }
  break;
#endif

#ifdef WITH_TOFSENSE
  case TOFSENSE:
  {
    // Nooploop TOFSense over UART, in the factory active-output mode: the
    // sensor sends a sixteen-byte NLink frame ten times a second, unasked.
    //
    // Frame, little-endian:
    //   0      0x57, header
    //   1      0x00, function mark
    //   2      reserved
    //   3      node id
    //   4-7    system time, ms
    //   8-10   distance, 24-bit
    //   11     status; 0 is the only value documented as a good measurement
    //   12-13  signal strength
    //   14     reserved
    //   15     sum check, the low byte of the sum of bytes 0..14
    //
    // The unit is the one thing the vendor documentation contradicts itself
    // about: the field is labelled "dis * 100" while the same page decodes its
    // own example, 0x0008AD, as 2.221 m -- which is millimetres. The worked
    // example is evidence and the label is not, so this reads millimetres, and
    // the raw value is logged during bring-up so a tape measure can settle it.
    static constexpr size_t kFrameLen = 16;
    static uint8_t frame[kFrameLen];
    static size_t frameLen = 0;
    static unsigned long lastFrame = 0;
    static long distanceMm = -1;
    static long lastRaw = 0;
    static uint8_t lastStatus = 0xFF;
    static uint16_t lastStrength = 0;
    // Bring-up counters. Silence on the serial port has two very different
    // causes -- nothing arriving at all (wrong pins, wrong baud, sensor in CAN
    // mode) and bytes arriving that never form a frame (wrong baud, a parser
    // bug) -- and without these the two look identical.
    static unsigned long bytesSeen = 0;
    static unsigned long framesOk = 0;
    static unsigned long sumBad = 0;
    static unsigned long portOpenedAt = 0;
    // The baud rate is a setting stored in the sensor, not a constant of the
    // part: it survives a power cut, and garbage arriving on the sensor's RX can
    // change it. Seen on the bench -- after a run with its RX left floating the
    // sensor came back at a slower rate, and at 921600 every byte read as 0x00
    // or 0x80, which is what a slower signal looks like sampled too fast. So the
    // driver finds the rate instead of assuming it: the vendor default first,
    // then the other documented rates, and it locks on the first that yields a
    // frame with a valid sum.
    static const unsigned long kBauds[] = {921600, 115200, 460800, 230400,
                                           256000, 1000000, 57600, 9600};
    static size_t baudIdx = 0;
    static bool baudLocked = false;


    if (!isInitialized())
    {
      // Receive only. inputs[1] is kept in the configuration as the TX pin so
      // the shape matches every other serial sensor, but -1 is passed instead
      // so nothing of ours ever drives the sensor's RX line.
      //
      // The sensor streams unasked ten times a second, so there is nothing to
      // send it. Driving the line costs something, though: on a soft reset the
      // board's TX glitches while the sensor keeps running on a 5 V rail that
      // never dropped, and the sensor comes back emitting something that is
      // not NLink at all -- bytes at roughly twice the rate, not one header in
      // thousands. Reopening our own port does not recover it; only pulling
      // the sensor's power does. Never touching its RX avoids the whole thing.
      Serial1.begin(kBauds[baudIdx], SERIAL_8N1, inputs[0], inputs[1]);
      frameLen = 0;
      lastFrame = 0;
      distanceMm = -1;
      lastRead = millis();
      portOpenedAt = millis();
      return;
    }

    // Bytes arriving that never form a frame: the rate is wrong. Move to the
    // next candidate. Silence is a different fault -- wiring or power -- and
    // stepping through rates would not fix it, so only a busy line advances.
    if (!baudLocked && framesOk == 0 && bytesSeen > 64 &&
        millis() - portOpenedAt > 2500ul)
    {
      baudIdx = (baudIdx + 1) % (sizeof(kBauds) / sizeof(kBauds[0]));
      Serial1.end();
      delay(20);
      Serial1.begin(kBauds[baudIdx], SERIAL_8N1, inputs[0], inputs[1]);
      frameLen = 0;
      bytesSeen = 0;
      sumBad = 0;
      portOpenedAt = millis();
#ifdef DEBUG_ONOFRE
      Log.notice("%s tofsense a tentar baud=%u" CR, tags::sensors,
                 static_cast<unsigned int>(kBauds[baudIdx]));
#endif
      return;
    }
    // Locked, then ten seconds without a single good frame: the sensor may have
    // been reconfigured under us. Search again from the current rate.
    if (baudLocked && lastFrame != 0 && millis() - lastFrame > 10000ul)
    {
      baudLocked = false;
      framesOk = 0;
      bytesSeen = 0;
      portOpenedAt = millis();
    }


    while (Serial1.available())
    {
      const uint8_t b = static_cast<uint8_t>(Serial1.read());
      bytesSeen++;
      // Resynchronise on the header instead of trusting the stream. At this
      // baud rate one dropped byte would misalign every frame after it, and a
      // misaligned frame still parses -- it just reports a distance that was
      // never measured. The sum check below catches the rest.
      if (frameLen == 0)
      {
        if (b != 0x57)
          continue;
      }
      else if (frameLen == 1 && b != 0x00)
      {
        frameLen = 0;
        if (b != 0x57)
          continue;
      }
      frame[frameLen++] = b;
      if (frameLen < kFrameLen)
        continue;
      frameLen = 0;

      uint8_t sum = 0;
      for (size_t i = 0; i < kFrameLen - 1; i++)
        sum += frame[i];
      if (sum != frame[kFrameLen - 1])
      {
        sumBad++;
        continue;
      }
      framesOk++;
      if (!baudLocked)
      {
        baudLocked = true;
        char msg[48];
        snprintf(msg, sizeof(msg), "tofsense: baud %u",
                 static_cast<unsigned int>(kBauds[baudIdx]));
        deviceLog(msg);
      }

      lastRaw = static_cast<long>(frame[8]) |
                (static_cast<long>(frame[9]) << 8) |
                (static_cast<long>(frame[10]) << 16);
      lastStatus = frame[11];
      lastStrength = static_cast<uint16_t>(frame[12] | (frame[13] << 8));
      lastFrame = millis();
      distanceMm = (lastStatus == 0) ? lastRaw : -1;
    }

    if (lastRead + delayRead < millis())
    {
      lastRead = millis();
      // Ten frames a second means five seconds of silence is the sensor gone,
      // not a slow sample. Most often it is the pair wired the wrong way round.
      if (lastFrame == 0 || millis() - lastFrame > 5000ul)
      {
        deviceLog("tofsense: sem tramas (rx/tx trocados?)");
#ifdef DEBUG_ONOFRE
        Log.error("%s tofsense sem tramas: bytes=%l somas_ma=%l rx=%d tx=%d" CR,
                  tags::sensors, bytesSeen, sumBad, inputs[0], inputs[1]);
#endif
        return;
      }

      JsonDocument doc;
      JsonObject obj = doc.to<JsonObject>();
      state.clear();
      // Centimetres: the unit every other distance sensor here publishes and
      // the one the panel prints. One decimal keeps the millimetre the sensor
      // actually resolves instead of rounding it away.
      if (distanceMm >= 0)
      {
        obj["distance"] = distanceMm / 10.0;
#ifdef WITH_TANK_LEVEL
        if (levelShown())
          obj["level"] = levelmeter::percent(distanceMm / 10.0f, levelEmptyCm, levelFullCm);
#endif
      }
      // Published for the same reason the water meter publishes its amplitude:
      // a reading is worth no more than the signal behind it, and a status
      // other than zero says why there is no distance this time.
      obj["strength"] = lastStrength;
      obj["status"] = lastStatus;
      serializeJson(doc, state);
      doc.clear();
      notifyState();
#ifdef DEBUG_ONOFRE
      Log.notice("%s tofsense raw=%l status=%d tramas=%l bytes=%l %s " CR,
                 tags::sensors, lastRaw, lastStatus, framesOk, bytesSeen,
                 state.c_str());
#endif
    }
  }
  break;
#endif

#ifdef WITH_SEN0676
  case SEN0676:
  {
    // DFRobot SEN0676 radar level meter: Modbus RTU over UART, 115200 8N1,
    // address 1 (include/Sen0676.h). It never talks unasked, so every reading
    // is a request and an answer. Never blocks: the request goes out on one
    // pass, the answer is collected over the following passes, and a request
    // with no complete answer within kReplyTimeoutMs is given up on.
    static constexpr unsigned long kReplyTimeoutMs = 250ul;
    // Five unanswered requests in a row is the sensor gone, not a slow answer.
    static constexpr unsigned long kSilentMs = 5000ul;
    static uint8_t rx[16];
    static size_t rxLen = 0;
    static bool awaiting = false;
    static unsigned long requestedAt = 0;
    static unsigned long lastReply = 0;
    static unsigned long portOpenedAt = 0;
    static unsigned long silentLoggedAt = 0;
    static bool silent = false;
    // Bring-up counters: requests sent, good answers, requests that timed out
    // and frames thrown away (bad CRC or a Modbus exception).
    static unsigned long requests = 0;
    static unsigned long replies = 0;
    static unsigned long timeouts = 0;
    static unsigned long badFrames = 0;
    // Bytes found waiting before a request: an answer that came too late, or
    // noise. Zero with no answers means nothing reaches our RX at all.
    static unsigned long staleBytes = 0;

    if (!isInitialized())
    {
      // Slot 0 is the board's RX (the sensor's TX), slot 1 the board's TX.
      // The baud rate is fixed: 115200 is the factory setting and nothing
      // here ever writes the sensor's baud register.
      Serial1.begin(115200, SERIAL_8N1, inputs[0], inputs[1]);
      rxLen = 0;
      awaiting = false;
      lastReply = 0;
      silent = false;
      portOpenedAt = millis();
      // The first request goes out one period from now, well past the
      // sensor's ~100 ms start-up.
      lastRead = millis();
      return;
    }

    if (awaiting)
    {
      while (Serial1.available() && rxLen < sizeof(rx))
        rx[rxLen++] = static_cast<uint8_t>(Serial1.read());
      uint16_t value = 0;
      size_t consumed = 0;
      const sen0676::Parse parsed =
          sen0676::parseReadReply(rx, rxLen, sen0676::kAddress, value, consumed);
      if (parsed == sen0676::Parse::OK)
      {
        awaiting = false;
        replies++;
        lastReply = millis();
        if (silent)
        {
          silent = false;
          deviceLog("sen0676: respostas de volta");
        }
        JsonDocument doc;
        JsonObject obj = doc.to<JsonObject>();
        state.clear();
        // Centimetres with one decimal, the key and unit the TOFSense
        // publishes, so the cloud and the apps read both the same way. A
        // value outside the sensor's range (65535 is its "no value") is left
        // out rather than published as a distance.
        if (sen0676::validDistance(value))
        {
          obj["distance"] = value / 10.0;
#ifdef WITH_TANK_LEVEL
          // The tank's fill in percent, for a TANK with both distances set.
          if (levelShown())
            obj["level"] = levelmeter::percent(value / 10.0f, levelEmptyCm, levelFullCm);
#endif
        }
        serializeJson(doc, state);
        doc.clear();
        notifyState();
#ifdef DEBUG_ONOFRE
        Log.notice("%s sen0676 mm=%d pedidos=%l respostas=%l sem_resposta=%l "
                   "tramas_mas=%l %s " CR,
                   tags::sensors, static_cast<int>(value), requests, replies,
                   timeouts, badFrames, state.c_str());
#endif
      }
      else if (parsed == sen0676::Parse::BAD_CRC ||
               parsed == sen0676::Parse::EXCEPTION)
      {
        awaiting = false;
        badFrames++;
#ifdef DEBUG_ONOFRE
        Log.warning("%s sen0676 trama rejeitada (%s), %d bytes" CR, tags::sensors,
                    parsed == sen0676::Parse::BAD_CRC ? "crc" : "excecao",
                    static_cast<int>(rxLen));
#endif
      }
      else if (millis() - requestedAt > kReplyTimeoutMs || rxLen >= sizeof(rx))
      {
        awaiting = false;
        timeouts++;
#ifdef DEBUG_ONOFRE
        if (rxLen > 0)
          Log.warning("%s sen0676 resposta incompleta: %d bytes" CR, tags::sensors,
                      static_cast<int>(rxLen));
#endif
      }
      if (!awaiting)
        rxLen = 0;
      return;
    }

    if (lastRead + delayRead < millis())
    {
      lastRead = millis();
      const unsigned long since = lastReply == 0 ? portOpenedAt : lastReply;
      if (millis() - since > kSilentMs)
      {
        // Most often the pair wired the wrong way round: the sensor's TX must
        // reach slot 0 (RX) and its RX slot 1 (TX). Logged when the silence
        // starts and then once a minute, not on every request.
        if (!silent || millis() - silentLoggedAt > 60000ul)
        {
          deviceLog("sen0676: sem respostas (rx/tx trocados?)");
          silentLoggedAt = millis();
        }
        silent = true;
#ifdef DEBUG_ONOFRE
        Log.error("%s sen0676 sem respostas: pedidos=%l sem_resposta=%l "
                  "tramas_mas=%l bytes_fora_de_tempo=%l rx=%d tx=%d" CR,
                  tags::sensors, requests, timeouts, badFrames, staleBytes,
                  inputs[0], inputs[1]);
#endif
      }
      // Anything still in the buffer belongs to no request of ours.
      while (Serial1.available())
      {
        Serial1.read();
        staleBytes++;
      }
      uint8_t request[sen0676::kRequestLen];
      sen0676::readRequest(sen0676::kAddress, sen0676::kRegDistance, request);
      Serial1.write(request, sizeof(request));
      requestedAt = millis();
      awaiting = true;
      requests++;
    }
  }
  break;
#endif

#endif
#ifdef WITH_PZEM
  case PZEM_004T_V03:
    if (lastRead + delayRead < millis())
    {
      static int pzemCount = 0;
#if defined(ESP8266)
      if (!isInitialized())
      {
        // A scan may append to config.sensors. Queue it so the main loop runs
        // discovery only after this range-for and its feature lease end.
        config.requestI2cDiscovery();
      }
      PZEM004Tv30 *pzemv03Kept = pzemV03On(inputs[0], inputs[1]);
      if (pzemv03Kept == nullptr)
      {
        lastRead = millis();
        deviceLog("pzem: sem memoria (%u B)", (unsigned)ESP.getMaxFreeBlockSize());
        break;
      }
      PZEM004Tv30 &pzemv03 = *pzemv03Kept;
#endif
#if defined(ESP32)
      if (!isInitialized())
      {
      }
      PZEM004Tv30 pzemv03(Serial1, inputs[0], inputs[1], hwAddress);
#endif
      lastRead = millis();
      // Serviced here because the meter is only reachable while this object owns
      // the bus; the counter reads zero from the next poll onwards.
      if (takeEnergyResetRequest())
      {
        const bool ok = pzemv03.resetEnergy();
#ifdef DEBUG_ONOFRE
        Log.notice("%s Energy reset for %s: %s" CR, tags::sensors, uniqueId, ok ? "ok" : "failed");
#else
        (void)ok;
#endif
      }
      JsonDocument doc;
      JsonObject obj = doc.to<JsonObject>();
      state.clear();
      lastRead = millis();
      float v = 0.0;
      float f = 0.0;
      float c = 0.0;
      float p = 0.0;
      float pf = 0.0;
      float e = 0.0;

      v = pzemv03.voltage();
      if (isnan(v))
      {
        setError();
        obj["error"] = true;
      }
      else
      {
        f = pzemv03.frequency();
        pf = pzemv03.pf();
        c = pzemv03.current();
        p = pzemv03.power();
        e = pzemv03.energy();
        obj["addr"] = pzemv03.getAddress();
        obj["voltage"] = v;
        obj["frequency"] = f;
        obj["powerFactor"] = pf;
        obj["current"] = c;
        obj["power"] = p;
        obj["energy"] = e;
      }
      serializeJson(doc, state);
      doc.clear();
      notifyState();
#ifdef WITH_OLED
      if (config.display != NULL)
      {
        config.display->clearDisplay();
        config.display->setTextSize(1);              // Normal 1:1 pixel scale
        config.display->setTextColor(SSD1306_WHITE); // Draw white text
        config.display->setCursor(0, 0);
        if (error)
        {
          config.display->printf("ERROR");
          config.display->display();
        }
        else
        {

          if (pzemCount == 0 || pzemCount > 1)
          {
            int cl = 16;
            int offset = 56 - cl;
            config.display->setCursor(0, 9);
            config.display->print("V");
            config.display->setCursor(0, 18);
            config.display->print("A");
            config.display->setCursor(0, 27);
            config.display->print("W ");
            config.display->setCursor(0, 36);
            config.display->print("PF");
            config.display->setCursor(0, 45);
            config.display->print("Hz");
            config.display->setCursor(0, 54);
            config.display->print("E");
            for (auto s : config.sensors)
            {
              if (s.driver != SensorDriver::PZEM_004T_V03)
                continue;
              pzemCount++;
              DeserializationError error = deserializeJson(doc, s.state);
              if (error != DeserializationError::Ok)
                continue;
              if (!(doc["error"] | false))
              {
                config.display->setCursor(cl, 0);
                config.display->printf("CT%d", doc["addr"] | 0);
                config.display->setCursor(cl, 9);
                config.display->printf("%0.f", doc["voltage"] | 0.0);
                config.display->setCursor(cl, 18);
                config.display->printf("%0.f", doc["current"] | 0.0);
                config.display->setCursor(cl, 27);
                config.display->printf("%.0f ", doc["power"] | 0.0);
                config.display->setCursor(cl, 36);
                config.display->printf("%0.2f", doc["powerFactor"] | 0.0);
                config.display->setCursor(cl, 45);
                config.display->printf("%0.f", doc["frequency"] | 0.0);
                config.display->setCursor(cl, 54);
                config.display->printf("%.0f", doc["energy"] | 0.0);
              }
              cl = cl + offset;
            }
            config.display->display();
            doc.clear();
          }
          else
          {
            config.display->printf("%0.fV %0.fA %0.2fPF %0.fHz", v, c, pf, f);
            config.display->setCursor(0, 46);
            config.display->printf("%.0fKwh", e);
            config.display->setTextSize(2);
            int16_t x1;
            int16_t y1;
            uint16_t width;
            uint16_t height;
            String power = String(p) + "W";
            config.display->getTextBounds(power.c_str(), 0, 0, &x1, &y1, &width, &height);
            config.display->setCursor((128 - width) / 2, ((64 - height) / 2) - 4);
            config.display->println(power.c_str());
            config.display->display();
          }
        }
      }
#endif

#ifdef DEBUG_ONOFRE
      Log.notice("%s %s" CR, tags::sensors, state.c_str());
#endif
    }
    break;
  case PZEM_004T_V01:

    if (lastRead + delayRead < millis())
    {

#ifdef ESP8266
      PZEM004T *pzemKept = pzemV01On(inputs[0], inputs[1]);
      if (pzemKept == nullptr)
      {
        lastRead = millis();
        deviceLog("pzem: sem memoria (%u B)", (unsigned)ESP.getMaxFreeBlockSize());
        break;
      }
      PZEM004T &pzem = *pzemKept;
#endif
#ifdef ESP32
      static PZEM004T pzem = PZEM004T(&Serial1,
                                      SensorRuntimePins::PZEM_V01_RX,
                                      SensorRuntimePins::PZEM_V01_TX);
#endif
      IPAddress ip(192, 168, 1, 1);
#if defined(ESP8266)
      if (!isInitialized())
      {
        pzem.setAddress(ip);
      }

#endif
#if defined(ESP32)

      if (!isInitialized())
      {

        pzem.setAddress(ip);
      }

#endif
      lastRead = millis();
      JsonDocument doc;
      JsonObject obj = doc.to<JsonObject>();
      state.clear();
      lastRead = millis();
      float v = 0.0;
      float f = 0.0;
      float c = 0.0;
      float p = 0.0;
      float e = 0.0;

      v = pzem.voltage(ip);
      if (isnan(v))
      {
        setError();
        obj["error"] = true;
      }
      else
      {
        c = pzem.current(ip);
        p = pzem.power(ip);
        // The v1.0 module counts energy in Wh; everything downstream (the panel, Home
        // Assistant, the cloud) reads kWh, as the v3.0 library already gives it. A home
        // meter at 6682 kWh used to show as 6682501 kWh.
        e = pzem.energy(ip) / 1000.0f;
        obj["voltage"] = v;
        obj["current"] = c;
        obj["power"] = p;
        obj["energy"] = e;
      }
      serializeJson(doc, state);
      doc.clear();
      notifyState();
#ifdef WITH_OLED
      if (config.display != NULL)
      {
        config.display->clearDisplay();
        config.display->setTextSize(1);              // Normal 1:1 pixel scale
        config.display->setTextColor(SSD1306_WHITE); // Draw white text
        config.display->setCursor(0, 0);
        if (error)
        {
          config.display->printf("ERROR");
          config.display->display();
        }
        else
        {
          config.display->printf("%0.fV %0.fA %0.fHz", v, c, f);
          config.display->setCursor(0, 46);
          config.display->printf("%.0fKwh", e);
          config.display->setTextSize(2);
          int16_t x1;
          int16_t y1;
          uint16_t width;
          uint16_t height;
          String power = String(p) + "W";
          config.display->getTextBounds(power.c_str(), 0, 0, &x1, &y1, &width, &height);
          config.display->setCursor((128 - width) / 2, ((64 - height) / 2) - 4);
          config.display->println(power.c_str());
          config.display->display();
        }
      }
#endif

#ifdef DEBUG_ONOFRE
      Log.notice("%s %s" CR, tags::sensors, state.c_str());
#endif
    }
    break;
#endif
#ifndef ESP32
  case TMF882X:
  case LD2410:
  case LD2420:
  case LD2412:
    // These drivers are ESP32-only and intentionally no-op on ESP8266 builds.
    break;
#endif
  }
}
