#pragma once
#include "Features.h"
#include "MotionOutputs.h"
#include "LevelMeter.h"
#include "WaterCalibration.h"
#ifdef ESP32
#include "Ld24Config.h"
#endif
#include <Arduino.h>
#include <vector>
#include "Constants.h"
#include "FeatureTopic.h"
#include <ModbusMaster.h>
#include <Wire.h>

// LD2412 (100) is the Hi-Link LD2412: the LD2410's frames at 115200 baud, read
// by include/Ld2412.h. Its number comes after 99; it sits before DEYE_BLE below
// only because a comment may follow nothing but the last member.
enum SensorDriver
{
  INVALID_SENSOR = 999,
  DHT_11 = 111,
  DHT_21 = 121,
  DHT_22 = 122,
  PZEM_004T_V03 = 71,
  PZEM_004T_V01 = 72,
  HAN = 80,
  LTR303X = 81,
  PIR = 82,
  RAIN = 83,
  DOOR = 84,
  WINDOW = 85,
  DS18B20 = 90,
  SHT4X = 91,
  TMF882X = 92,
  HCSR04 = 93,
  LD2410 = 94,
  LDC1612 = 95,
  LD2420 = 96,
  TOFSENSE = 97,
  DEYE_SOLARMAN = 98,
  LD2412 = 100,
  SEN0676 = 101,
  DEYE_BLE = 99 // Deye inverters with no GPIO: 98 reads a Solarman logger over the LAN (ESP32) and 99 a WiBLE logger over Bluetooth LE (DEYE_BLE_SUPPORT builds)

};

#ifdef WITH_DEYE_SOLARMAN
namespace deye
{
struct PollResult;
}
#endif

namespace SensorRuntimePins
{
#ifdef ESP32
// These are the pins the legacy ESP32 implementations actually open. Keep
// ownership validation and the runtime constructors on the same constants.
#if defined(ONOFRE_HAN_RX) && defined(ONOFRE_HAN_TX)
// A board that names its meter UART in the build (EasyHAN B5: RX 4, TX 5).
constexpr unsigned int HAN_RX{ONOFRE_HAN_RX};
constexpr unsigned int HAN_TX{ONOFRE_HAN_TX};
#else
constexpr unsigned int HAN_RX{21u};
constexpr unsigned int HAN_TX{7u};
#endif
constexpr unsigned int PZEM_V01_RX{27u};
constexpr unsigned int PZEM_V01_TX{26u};
#endif
} // namespace SensorRuntimePins

#if defined(ESP32) && !defined(ESP32C6) && !defined(ESP32C3) && !defined(ONOFRE_HAN_RX)
// The classic table (also ESP32C3_HAN, which does not define ESP32C3) names
// the same UART the driver opens. The XIAO table and a C6 without
// ONOFRE_HAN_RX/TX keep their own DefaultPins names; prepareHAN() follows
// SensorRuntimePins on every ESP32 so a new meter is still stored correctly.
static_assert(static_cast<unsigned int>(DefaultPins::HAN_RX) == SensorRuntimePins::HAN_RX,
              "HAN_RX must be the UART pin Sensor::loop opens");
static_assert(static_cast<unsigned int>(DefaultPins::HAN_TX) == SensorRuntimePins::HAN_TX,
              "HAN_TX must be the UART pin Sensor::loop opens");
#endif

#if defined(HAN_METER_AUTODETECT)
/** 3 once the meter answered as a three-phase (EB3) one, 1 for single-phase,
 *  0 until it has said. Home Assistant discovery reads it to publish the
 *  per-phase entities only for a meter that has them. */
uint8_t hanMeterPhases();
#endif

#ifdef ESP8266
/** Free the serial ports the PZEM readers keep for the whole boot (~2.5 KB of
 *  SoftwareSerial buffers each, sitting in the middle of the heap) before an
 *  update asks BearSSL for one large block. The next reading builds them again
 *  if the update fails and the device carries on. */
void releaseSensorDriversForUpdate();
#endif
class Sensor
{
public:
  // Drivers that talk to their device over the network and own no GPIO. Their
  // stored input array is always empty, so expectedInputCount() returns 0 for
  // them too: a caller that reads 0 as "unknown driver" must ask this first.
  static bool isPinless(SensorDriver sensorDriver)
  {
    return sensorDriver == DEYE_SOLARMAN || sensorDriver == DEYE_BLE;
  }

  // Configuration topology is part of the driver contract. Keep it in one
  // place so live updates cannot validate a different shape from the runtime
  // reader. A zero count means the driver is unknown/invalid, not pinless,
  // unless isPinless() says otherwise.
  static size_t expectedInputCount(SensorDriver sensorDriver)
  {
    switch (sensorDriver)
    {
    case DHT_11:
    case DHT_21:
    case DHT_22:
    case PIR:
    case RAIN:
    case DOOR:
    case WINDOW:
    case DS18B20:
      return 1;
    case PZEM_004T_V03:
    case PZEM_004T_V01:
#ifdef WITH_HAN
    case HAN:
#endif
    case LTR303X:
    case SHT4X:
#ifdef WITH_TMF882X
    case TMF882X:
#endif
    case HCSR04:
#ifdef WITH_LD2410
    case LD2410:
#endif
    case LD2420:
    case LD2412:
    case LDC1612:
    case TOFSENSE:
    case SEN0676:
      return 2;
#ifdef ESP32
    // Guarded throughout: a case label that widens a switch's jump table
    // costs ESP8266 static RAM, and the driver never exists there.
    case DEYE_SOLARMAN:
      return 0; // pinless, not unknown: isPinless() is true
#endif
#ifdef DEYE_BLE_SUPPORT
    case DEYE_BLE:
      return 0; // pinless, not unknown: isPinless() is true
#endif
    case INVALID_SENSOR:
    default:
      return 0;
    }
  }

  // Some drivers compile on a target even though their runtime wiring cannot
  // exist there. Fail closed before touching those fixed pins. In particular,
  // PZEM v1's ESP32 implementation is hard-wired to GPIO27/26, which are not
  // usable application pins on the C3/C6 variants.
  static bool isSupportedOnCurrentTarget(SensorDriver sensorDriver)
  {
    switch (sensorDriver)
    {
    // Drivers left out of a build (Features.h) fall through to default and are
    // refused: a stored one is kept as it was, and greyed out in the panel.
#ifdef WITH_SENSORS_BASIC
    case DHT_11:
    case DHT_21:
    case DHT_22:
#endif
#ifdef WITH_PZEM
    case PZEM_004T_V03:
    case PZEM_004T_V01:
#endif
#ifdef WITH_HAN
    case HAN:
#endif
#ifdef WITH_SENSORS_I2C
    case LTR303X:
#endif
#ifdef WITH_SENSORS_BASIC
    case PIR:
    case RAIN:
    case DOOR:
    case WINDOW:
    case DS18B20:
#endif
#ifdef WITH_SHT4X
    case SHT4X:
#endif
#ifdef WITH_TMF882X
    case TMF882X:
#endif
#ifdef WITH_SENSORS_BASIC
    case HCSR04:
#endif
#ifdef WITH_LD2410
    case LD2410:
#endif
#ifdef WITH_PRESENCE_LD
    case LD2420:
    case LD2412:
#endif
#ifdef WITH_WATER_METER
    case LDC1612:
#endif
#ifdef WITH_TOFSENSE
    case TOFSENSE:
#endif
#ifdef WITH_SEN0676
    case SEN0676:
#endif
    // DEYE_BLE only in the builds that carry the Bluetooth stack (platformio.ini).
#ifdef DEYE_BLE_SUPPORT
    case DEYE_BLE:
#endif
#ifdef WITH_DEYE_SOLARMAN
    case DEYE_SOLARMAN:
#endif
      break;
    case INVALID_SENSOR:
    default:
      return false;
    }
#ifdef ESP8266
    // DEYE_SOLARMAN never reaches this point: it polls a TCP socket with
    // blocking timeouts, which the single cooperative ESP8266 loop cannot
    // afford, so the switch above only accepts it on ESP32.
    if (sensorDriver == TMF882X || sensorDriver == LD2410 ||
        sensorDriver == LD2420 || sensorDriver == LD2412 || sensorDriver == TOFSENSE ||
        sensorDriver == SEN0676)
      return false;
#endif
#if defined(ESP32C6) || defined(CONFIG_IDF_TARGET_ESP32C6) || defined(CONFIG_IDF_TARGET_ESP32C3)
    if (sensorDriver == PZEM_004T_V01)
      return false;
#endif
    return true;
  }

  // Return the pins the driver actually uses when its stored input array is
  // descriptive only. Claims and conflict checks must follow runtime hardware,
  // not a legacy JSON array that the implementation ignores.
  static bool fixedRuntimeInputs(SensorDriver sensorDriver,
                                 std::vector<unsigned int> &runtimeInputs)
  {
    runtimeInputs.clear();
    switch (sensorDriver)
    {
    case LTR303X:
    case SHT4X:
    case TMF882X:
    case LDC1612:
      runtimeInputs = {static_cast<unsigned int>(DefaultPins::SDA),
                       static_cast<unsigned int>(DefaultPins::SCL)};
      return true;
#ifdef ESP32
    case HAN:
      // Sensor::loop() opens Serial1 on SensorRuntimePins (RX 21, TX 7 unless
      // the build names its own pair), never on the stored array. prepareHAN()
      // stores this same pair. A configuration from an older template (classic
      // GPIO14/13) is descriptive only: an unchanged echo is folded onto this
      // pair and does not restart the meter.
      runtimeInputs = {SensorRuntimePins::HAN_RX,
                       SensorRuntimePins::HAN_TX};
      return true;
    case PZEM_004T_V01:
      runtimeInputs = {SensorRuntimePins::PZEM_V01_RX,
                       SensorRuntimePins::PZEM_V01_TX};
      return true;
    case DEYE_SOLARMAN:
      // Network only: no pin is claimed, whatever a stored array says.
      return true;
#endif
#ifdef DEYE_BLE_SUPPORT
    case DEYE_BLE:
      // Radio only: no pin is claimed, whatever a stored array says.
      return true;
#endif
    default:
      return false;
    }
  }

  // CONFIG
  char uniqueId[24]{};

  char name[24] = {0};
  int hwAddress{0x10};
  SensorDriver driver;
  String state = "";
  // MQTT and CLOUDIO topics are built on demand (see FeatureTopic.h).
  FeatureTopic readTopic();        // onofre/<chip>/<family>/<id>/metrics
  FeatureTopic cloudIOreadTopic(); // <user>/<chip>/<family>/<id>/metrics

  // GPIOS INPUT
  std::vector<unsigned int> inputs;

  // CONTROL VARIABLES
  int lastBinaryState = -1;
  unsigned long delayRead = 5000ul;

  /**
   * Presence sensors only (PIR, LD2410, LD2420, LD2412): outputs of this same device to
   * switch on when somebody is detected, by their ids, packed from index 0. It
   * runs on the device, with no broker or cloud in between. Empty = nothing.
   */
  char motionOutputs[motion::MAX_OUTPUTS][24]{};
  /** Seconds without presence before those outputs are switched off again;
   *  0 leaves them on. */
  unsigned long motionOffDelay = 0ul;
  motion::Hold motionHold;
  bool isPresenceDriver() const
  {
    return driver == PIR || driver == LD2410 || driver == LD2420 || driver == LD2412;
  }
  bool hasMotionOutputs() const { return motionOutputs[0][0] != '\0'; }
  /** Called on every pass with what the sensor sees now. */
  void driveMotionOutputs(bool detected);

#ifdef ESP32
  /**
   * LD2410 / LD2412 only: the radar's own tuning (include/Ld24Config.h).
   * radarSettings is what the user chose in the panel, each field "leave alone"
   * by default; radarReported is what the radar said it has, read at start-up
   * and after every write. A sync reads the radar and writes only what differs.
   */
  ld24::Settings radarSettings;
  ld24::Reported radarReported;
  bool radarSyncPending = false;
  uint8_t radarSyncTries = 0;
  unsigned long radarSyncAt = 0ul;
  bool isTunableRadar() const { return driver == LD2410 || driver == LD2412; }
  ld24::Model radarModel() const { return driver == LD2412 ? ld24::Model::LD2412 : ld24::Model::LD2410; }
  /** Asks the loop to read the radar again and apply radarSettings. */
  void requestRadarSync(unsigned long afterMs = 0ul)
  {
    radarSyncPending = true;
    radarSyncTries = 0;
    radarSyncAt = millis() + afterMs;
  }
#endif

  /**
   * Water-meter pickup state (LDC1612 only).
   *
   * The count is what the meter's own register says, in litres, and it is seeded by
   * hand from the dial — the coil counts revolutions of a target and has no idea how
   * much water preceded it. Kept as a double because a domestic meter reaches six
   * digits of litres and the value has to survive being written and read as JSON.
   */
  double waterLiters = 0.0;
  double litersPerTurn = 1.0;
#ifdef WITH_WATER_CALIBRATION
  /** The guided calibration (WaterCalibration.h): the amplitude with all water
   *  shut and with a tap open, as the installer measured them on this meter.
   *  0 is "never calibrated", and the detector keeps its built-in ceiling. */
  long waterNoise = 0;
  long waterSignal = 0;
  /** The calibration in progress, if any. Not stored. */
  watercal::Session waterCal;
  bool waterCalWasFlowing = false;
  bool waterCalibrated() const { return watercal::usable(waterNoise, waterSignal); }
  /** Puts the stored calibration in force: the threshold and the quiet
   *  ceiling it is learnt from. */
  void applyWaterCalibration();
  /** "start", "save", "cancel" or "clear". False when it does not apply now. */
  bool waterCalibrate(const char *action);
#endif
#ifdef WITH_TANK_LEVEL
  /** Tank calibration of a level meter (TOFSense, SEN0676), in cm from the
   *  sensor to the surface: with the tank empty and with it full. 0 is "not
   *  set"; with both set (levelmeter::calibrated) the reading also carries the
   *  tank's "level" in percent. */
  float levelEmptyCm = 0.0f;
  float levelFullCm = 0.0f;
  /** TANK or DISTANCE, chosen by the user. A DISTANCE keeps the two values
   *  above stored but does not use them. */
  levelmeter::Mode levelMode = levelmeter::Mode::DISTANCE;
  bool isLevelMeter() const { return driver == TOFSENSE || driver == SEN0676; }
  bool levelCalibrated() const { return isLevelMeter() && levelmeter::calibrated(levelEmptyCm, levelFullCm); }
  /** The reading carries the tank's percentage: a calibrated TANK. */
  bool levelShown() const { return isLevelMeter() && levelmeter::showsPercent(levelMode, levelEmptyCm, levelFullCm); }
#endif
  /** Litres per minute, from the interval between the last turns. */
  double waterFlow = 0.0;
  /** Slow average subtracted from every sample so the thermal drift, which is
   *  larger than the signal, does not swamp it. Measured on an Itron Aquadis+:
   *  84,000 counts of drift over two seconds against a 1,400-count signal. */
  /** The high-pass baseline, held as a fixed-point accumulator.
   *
   *  Not a plain average with a divisor: the time constant this needs is about
   *  ten minutes, which at fifty samples a second is 32,768 samples, and
   *  `average += (value - average) / 32768` in integer arithmetic never moves —
   *  the difference is almost always smaller than the divisor, so it truncates
   *  to zero. Keeping the accumulator scaled up by the same power of two makes
   *  the increment survive. 64-bit because the reading itself is around 44
   *  million and the scaled value is a thousand times that. */
  int64_t waterSlowScaled = 0;
  long waterSlowAverage = 0;
  /** Peak-to-peak of the residual over the last twenty to forty minutes, in two
   *  buckets so the window slides in constant memory.
   *
   *  A three-second window measures a flush perfectly and a slow leak not at
   *  all: at three litres an hour one revolution takes a quarter of an hour, so
   *  three seconds of it looks like a flat line. The detector takes whichever of
   *  the two windows is larger, which leaves the validated fast behaviour
   *  untouched and gives the slow signal something to be measured against. */
  long waterLongMinNow = 0;
  long waterLongMaxNow = 0;
  long waterLongMinPrev = 0;
  long waterLongMaxPrev = 0;
  unsigned long waterLongPeriodStart = 0ul;
  bool waterPrimed = false;
  /** millis() of the last non-zero LDC1612 sample; 0 before the first. A
   *  display uses it to tell a live reading from a sensor that went away. */
  unsigned long waterLastSample = 0;
  long waterResidualMin = 0;
  long waterResidualMax = 0;
  long waterAmplitude = 0;
  unsigned long waterWindowStart = 0ul;
  unsigned long waterLastTurn = 0ul;
  /** The last two crossings of the trigger, in either direction. A turn of the
   *  dial gives one rising and one falling crossing, half a litre apart, so the
   *  flow can be measured from half a turn instead of waiting for a whole one. */
  unsigned long waterLastEdge = 0ul;
  unsigned long waterEdgeBefore = 0ul;
  /** When the total was last announced. A meter with the tap shut produces no
   *  turns, so without a heartbeat the panel and Home Assistant would show
   *  nothing at all until somebody drew water. */
  unsigned long waterLastPublish = 0ul;
  /** When the high-pass filter was seeded. The slow average starts at the raw
   *  reading and has a ten-second time constant, so for the first seconds every
   *  residual is enormous — the very first window on a real board reported an
   *  amplitude of 43.7 million against a working signal of about 1,500. Counting
   *  during that settling window invents turns. */
  unsigned long waterPrimedAt = 0ul;
  /** Completed amplitude windows since warm-up ended. The first one is a
   *  half-filled measurement — its minimum and maximum were reset at the warm-up
   *  boundary — so it describes the settling tail rather than the signal, and on
   *  a real board it read 4,404 where the settled figure was about 170. */
  uint8_t waterWindowsSettled = 0;
  /** Sliding CEILING of the quiet amplitude, kept in two buckets so the window
   *  slides in O(1) memory: the highest amplitude seen below the threshold during
   *  the period in progress, and the same for the period before it.
   *
   *  The ceiling and not the minimum. Twice the minimum was tried and it counted
   *  noise as water: on a real meter the quiet amplitude wanders between 125 and
   *  266 counts, so twice the minimum lands at 250 — the middle of the noise —
   *  and left the detector permanently armed. Ten phantom litres in an hour. What
   *  has to be cleared is the loudest the sensor gets when nothing is flowing.
   *  -1 means nothing measured yet. */
  long waterQuietNow = -1;
  long waterQuietPrev = -1;
  unsigned long waterQuietPeriodStart = 0ul;
  /** The threshold in force, derived from the quiet level rather than compiled in.
   *  Published with every reading so a decision the device made about its own
   *  signal can be read back instead of guessed at. */
  long waterFloor = 600;
  bool waterAbove = false;
  /** Turns since the last time the total was written to flash. */
  unsigned int waterUnsavedTurns = 0;
  unsigned long lastRead = 0ul;
  bool initialized = false;
  // A pin-map change is applied by reboot. Once the old driver is quiesced,
  // keep it from touching either the old or new pins in the response window.
  bool ready = true;
  bool error = false;
  int errorCounter = 0;
  unsigned long lastErrorTimestamp = 0ul;
  int id = 0;
  String
  familyToText()
  {
    switch (driver)
    {
    case DS18B20:
    case SHT4X:
    case DHT_11:
    case DHT_21:
    case DHT_22:
      return Family::CLIMATE;
    case RAIN:
      return Family::GARDEN;
    case PZEM_004T_V03:
    case PZEM_004T_V01:
    case HAN:
      return Family::ENERGY;
    case PIR:
    case DOOR:
    case WINDOW:
    case LD2410:
    case LD2420:
    case LD2412:
      return Family::SECURITY;
    case LTR303X:
    case HCSR04:
    case LDC1612:
    case TOFSENSE:
    case SEN0676:
      return Family::LEVEL_METER;
#ifdef ESP32
    case DEYE_SOLARMAN:
      return Family::ENERGY;
#endif
#ifdef DEYE_BLE_SUPPORT
    case DEYE_BLE:
      return Family::ENERGY;
#endif
    case INVALID_SENSOR:
      return Family::NONE;
    default:
      return Family::NONE;
    }

    return Family::NONE;
  };
  String driverToText()
  {
    switch (driver)
    {
    case DS18B20:
      return FeatureDrivers::DS18B20;
    case LTR303X:
      return FeatureDrivers::LTR303;
    case SHT4X:
      return FeatureDrivers::SHT4X;
    case DHT_11:
      return FeatureDrivers::DHT_11;
    case DHT_21:
      return FeatureDrivers::DHT_21;
    case DHT_22:
      return FeatureDrivers::DHT_22;
    case PZEM_004T_V03:
      return FeatureDrivers::PZEM_004T_V03;
    case PZEM_004T_V01:
      return FeatureDrivers::PZEM_004T_V01;
    case HAN:
      return FeatureDrivers::HAN;
    case RAIN:
      return FeatureDrivers::RAIN;
    case DOOR:
      return FeatureDrivers::DOOR;
    case WINDOW:
      return FeatureDrivers::WINDOW;
    case PIR:
      return FeatureDrivers::PIR;
    case HCSR04:
      return FeatureDrivers::HCSR04;
    case LD2410:
      return FeatureDrivers::LD2410;
    case LD2420:
      return FeatureDrivers::LD2420;
    case LD2412:
      return FeatureDrivers::LD2412;
    case TMF882X:
      return FeatureDrivers::TMF882X;
    case LDC1612:
      return FeatureDrivers::LDC1612;
    case TOFSENSE:
      return FeatureDrivers::TOFSENSE;
#ifdef ESP32
    // ESP32 only, like the driver: on the ESP8266 the name would be one more
    // string in static RAM for a sensor that image cannot run.
    case SEN0676:
      return FeatureDrivers::SEN0676;
#endif
#ifdef ESP32
    case DEYE_SOLARMAN:
      return FeatureDrivers::DEYE_SOLARMAN;
#endif
#ifdef DEYE_BLE_SUPPORT
    case DEYE_BLE:
      return FeatureDrivers::DEYE_BLE;
#endif
    case INVALID_SENSOR:
      return FeatureDrivers::INVALID;
    }
    return FeatureDrivers::INVALID;
  };
  /** True once the LDC1612 answers and has been configured. */
  bool ldcWaterBegin();
  /** The 28-bit conversion, or -1 when the channel reports an error. */
  long ldcWaterRead();
  /** Publishes litres and flow as this sensor's state. */
  void publishWaterState();
  /** Recompute the counting threshold from the amplitudes seen so far. */
  void updateWaterFloor();
  bool noteWaterEdge(unsigned long now);
  /** Writes the running total to flash. Rare on purpose. */
  void persistWaterTotal();

#ifdef ESP32
  /**
   * Deye inverter behind a Solarman logger (DEYE_SOLARMAN only).
   *
   * The logger host is an IPv4 address or a LAN hostname; the serial is the
   * number printed on the stick and travels inside every V5 frame, so a wrong
   * one gets no answer. The model picks the register map (solarman::DeyeModel:
   * 1 = single-phase, 3 = three-phase LV). Guarded: the ESP8266 cannot run the
   * driver and has no RAM to spare for its settings.
   */
  char deyeHost[64] = {0};
  uint32_t deyeSerial = 0;
  uint8_t deyeModel = 3;
  uint8_t deyeSlaveId = 1;
  /** The previous poll failed; the device log records transitions only. */
  bool deyeLastFailed = false;
  // Failed polls in a row; 0 after a good one. errorCounter only ever grows.
  uint16_t deyeFailStreak = 0;
  /** A poll since boot showed the GEN port in use: Home Assistant gets its
   *  entities then, and an inverter that never used the port never does. */
  bool deyeGenSeen = false;
  /** The inverter's serial number, read once (DEYE_SOLARMAN and DEYE_BLE),
   *  so the cloud can attach this board to the inverter it already knows. */
  char deyeInverterSerial[11] = {0};
#endif
#ifdef WITH_DEYE_SOLARMAN
  /** Hands a poll to the worker or publishes the one that finished. */
  void deyeSolarmanLoop();
  void publishDeyeState(const deye::PollResult &result);
#endif
#ifdef DEYE_BLE_SUPPORT
  /**
   * Deye inverter behind a WiBLE logger, over Bluetooth LE (DEYE_BLE only).
   *
   * deyeModel and deyeSlaveId above apply as well. The address is the stick's
   * Bluetooth MAC ("AA:BB:CC:DD:EE:FF"); empty means "scan for it", matching
   * the advertised name against deyeBleName when that is set. The stick takes
   * one Bluetooth client at a time and the Deye cloud stalls while one stays
   * connected, so by default every poll connects, reads and disconnects;
   * deyeBleKeep keeps the link up between polls instead.
   */
  char deyeBleAddress[18] = {0};
  char deyeBleName[32] = {0};
  bool deyeBleKeep = false;
  void deyeBleLoop();
#endif

  const bool isInitialized()
  {
    if (!initialized)
    {
      initialized = true;
      return false;
    }
    return initialized;
  };
  const void reInit()
  {
    initialized = false;
  };
  void deactivateForConfigUpdate()
  {
    ready = false;
  }

  // Zeroing a PZEM's accumulated energy talks to it over the same serial bus the
  // reader owns, so the request is queued here and carried out inside the
  // sensor's own loop rather than from the web handler's context.
  // Inverted flag semantics let GCC's atomic-flag primitives provide a
  // copyable cross-task handoff without making Sensor non-copyable.
  bool energyResetRequestConsumed = true;
  bool supportsEnergyReset() const
  {
    return driver == SensorDriver::PZEM_004T_V03;
  };
  void requestEnergyReset()
  {
    __atomic_clear(&energyResetRequestConsumed, __ATOMIC_RELEASE);
  };
  bool takeEnergyResetRequest()
  {
    return !__atomic_test_and_set(&energyResetRequestConsumed, __ATOMIC_ACQ_REL);
  };

  const void clearError()
  {
    error = false;
    lastErrorTimestamp = 0ul;
  };
  const void setError()
  {
    if (error)
      return;
    error = true;
    lastErrorTimestamp = millis();
    errorCounter++;
  };
  void loop();
  void notifyState();
  // The cloud and the web panel only: for a reading Home Assistant must not see.
  void notifyStateExceptLocalMqtt();

private:
  /** True when the driver keeps a running total rather than only reporting a
   *  present value.
   *
   *  The distinction decides whether a reading may be skipped while the network
   *  is down. For a thermometer, reading without being able to publish is wasted
   *  work. For a meter it is the opposite: the reading *is* the state, nobody
   *  else counts the litres, and a skipped one is water that vanishes from the
   *  total. Three hours offline cost exactly that. */
  static bool accumulatesTotal(SensorDriver driver)
  {
    return driver == SensorDriver::LDC1612;
  }

  bool hasRuntimeInputTopology() const
  {
    if (!isSupportedOnCurrentTarget(driver))
      return false;

    switch (driver)
    {
    // These implementations use a global/default I2C bus rather than
    // indexing the stored pin vector. Preserve existing field configurations
    // while still requiring two pins when a new array is explicitly supplied.
    case LTR303X:
    case SHT4X:
    case TMF882X:
    case LDC1612:
      return true;
    // ESP32 HAN uses fixed UART pins. ESP8266 HAN indexes RX/TX from inputs.
    case HAN:
#ifdef ESP8266
      return inputs.size() == 2;
#else
      return true;
#endif
    // ESP32 PZEM v1 uses a fixed UART pair and does not index the stored array.
    case PZEM_004T_V01:
#ifdef ESP32
      return true;
#else
      return inputs.size() == expectedInputCount(driver);
#endif
    // LD2410/LD2420/TOFSense/SEN0676 are implemented only on ESP32. On that
    // target they index RX/TX out of the stored array.
    case LD2410:
    case LD2420:
    case LD2412:
    case TOFSENSE:
    case SEN0676:
#ifdef ESP32
      return inputs.size() == 2;
#else
      return true;
#endif
#ifdef ESP32
    // Pinless network driver: a stored pin array would be a corrupt record.
    // (On ESP8266 it is unsupported and already refused above.)
    case DEYE_SOLARMAN:
      return inputs.empty();
#endif
#ifdef DEYE_BLE_SUPPORT
    case DEYE_BLE:
      return inputs.empty();
#endif
    case INVALID_SENSOR:
      return true;
    case DHT_11:
    case DHT_21:
    case DHT_22:
    case PZEM_004T_V03:
    case PIR:
    case RAIN:
    case DOOR:
    case WINDOW:
    case DS18B20:
    case HCSR04:
      return inputs.size() == expectedInputCount(driver);
    default:
      return false;
    }
  }
};
