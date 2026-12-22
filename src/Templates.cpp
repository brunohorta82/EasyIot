#include "Features.h"
#include <Arduino.h>
#include "Templates.h"
#include "Actuatores.h"
#include "Sensors.h"
#include "ConfigOnofre.h"
#include "Irrigation.h"
#include "LedStrip.h"
#include "FeatureOutputs.h"
#if defined(ESP32) && defined(BOILER_SUPPORT)
#include "Boiler.h"
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
#include "OnofreMotor.h"
#endif
#ifdef WITH_DEYE_SOLARMAN
#include "DeyeSolarman.h"
#endif
#ifdef DEYE_BLE_SUPPORT
#include "DeyeBle.h"
#endif
#include <algorithm>
extern ConfigOnofre config;

namespace
{
#ifdef WITH_ACTUATORS
bool isSupportedActuatorDriverCode(int driverCode)
{
    switch (driverCode)
    {
    case ActuatorDriver::SWITCH_PUSH:
    case ActuatorDriver::SWITCH_LATCH:
    case ActuatorDriver::COVER_SINGLE_PUSH:
    case ActuatorDriver::COVER_DUAL_PUSH:
    case ActuatorDriver::COVER_DUAL_LATCH:
    case ActuatorDriver::LIGHT_PUSH:
    case ActuatorDriver::LIGHT_LATCH:
    case ActuatorDriver::GARAGE_PUSH:
        return true;
    case ActuatorDriver::GARDEN_VALVE:
#ifdef WITH_GARDEN_VALVES
        return true;
#else
        return false;
#endif
    case ActuatorDriver::INVALID:
    default:
        return false;
    }
}

bool setActuatorName(Actuator &actuator, const String &name)
{
    // String::length() is the number of bytes copied into this C buffer. Leave
    // one byte for the terminator before generateId() treats it as a C string.
    if (name.isEmpty() || name.length() >= sizeof(actuator.name))
        return false;
    strlcpy(actuator.name, name.c_str(), sizeof(actuator.name));
    return true;
}
#endif

void clearLiveFeatureGraphSafely()
{
#if defined(ESP32) && defined(BOILER_SUPPORT)
    if (boilerIsCreated())
        boilerRemove();
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
    if (onofreMotorIsCreated())
        onofreMotorRemove();
#endif
    // init() selects its first template with an empty graph. Do not touch GPIOs
    // in that path; teardown is only for replacing already-live features.
    if (config.actuatores.empty() && config.sensors.empty())
        return;

    if (irrigation.isRunning())
        irrigation.stop();

    std::vector<unsigned int> releasedOutputs;
    for (auto &actuator : config.actuatores)
    {
        // Covers need reset(), not stop(): reset emits HALT synchronously, while
        // stop normally waits for a later Shutters::loop() that will never run.
        actuator.deactivateForConfigUpdate();
        for (const auto output : actuator.outputs)
        {
            if (!config.validOutputPin(output) ||
                std::find(releasedOutputs.begin(), releasedOutputs.end(), output) != releasedOutputs.end())
                continue;
            configPIN(output, OUTPUT);
            writeToPIN(output, LOW);
            configPIN(output, INPUT);
            releasedOutputs.push_back(output);
        }
    }
    for (auto &sensor : config.sensors)
        sensor.deactivateForConfigUpdate();
#if defined(ESP32) && defined(BOILER_SUPPORT)
    boilerRemove();
#endif
}
} // namespace

#ifdef WITH_HAN
void prepareHAN()
{
    Sensor sensor;
    strlcpy(sensor.name, I18N::HAN, sizeof(sensor.name));
    // ESP32 opens Serial1 on SensorRuntimePins and never reads this array, so
    // a new meter has to be stored as that pair. The older DefaultPins names
    // (GPIO14/13 on the classic table) were what a field device still has, and
    // echoing them back rejected every save. ESP8266 SoftwareSerial really
    // does use the stored pair, in the order DefaultPins names.
#ifdef ESP32
    const unsigned int hanRx = SensorRuntimePins::HAN_RX;
    const unsigned int hanTx = SensorRuntimePins::HAN_TX;
#else
    const unsigned int hanRx = DefaultPins::HAN_RX;
    const unsigned int hanTx = DefaultPins::HAN_TX;
#endif
    sensor.inputs = {hanRx, hanTx};
    sensor.driver = HAN;
    sensor.delayRead = constantsConfig::energyReadDelay;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, hanRx, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
#endif

void prepareLD2410(String name, unsigned int rx, unsigned int tx)
{
    Sensor sensor;
    strlcpy(sensor.name, name.c_str(), sizeof(sensor.name));
    // Sensor::loop passes slot 0 as UART RX and slot 1 as UART TX.
    sensor.inputs = {rx, tx};
    sensor.driver = LD2410;
    sensor.delayRead = constantsConfig::ld2410Delay;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, rx, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
void prepareLD2412(String name, unsigned int rx, unsigned int tx)
{
    Sensor sensor;
    strlcpy(sensor.name, name.c_str(), sizeof(sensor.name));
    // Sensor::loop passes slot 0 as UART RX and slot 1 as UART TX.
    sensor.inputs = {rx, tx};
    sensor.driver = LD2412;
    sensor.delayRead = constantsConfig::ld2412Delay;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, rx, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
void prepareLD2420(String name, unsigned int rx, unsigned int tx)
{
    Sensor sensor;
    strlcpy(sensor.name, name.c_str(), sizeof(sensor.name));
    // Sensor::loop passes slot 0 as UART RX and slot 1 as UART TX.
    sensor.inputs = {rx, tx};
    sensor.driver = LD2420;
    sensor.delayRead = constantsConfig::ld2420Delay;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, rx, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
#ifdef WITH_TMF882X
void prepareTMF882X(int hwAddress)
{
    Sensor sensor;
    strlcpy(sensor.name, "TEST TOF", sizeof(sensor.name));
    sensor.inputs = {DefaultPins::SDA, DefaultPins::SCL};
    sensor.driver = TMF882X;
    sensor.hwAddress = hwAddress;
    sensor.delayRead = constantsConfig::ld2410Delay;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, hwAddress, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
#endif
#ifdef WITH_SHT4X
void prepareSHT4X(int hwAddress)
{
    Sensor sensor;
    strlcpy(sensor.name, I18N::CLIMATIZATION, sizeof(sensor.name));
    sensor.inputs = {DefaultPins::SDA, DefaultPins::SCL};
    sensor.driver = SHT4X;
    sensor.hwAddress = hwAddress;
    sensor.delayRead = constantsConfig::climateReadDelay;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, hwAddress, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
#endif
#ifdef WITH_TOFSENSE
void prepareTofSense(String name, unsigned int rx, unsigned int tx)
{
    Sensor sensor;
    strlcpy(sensor.name, name.c_str(), sizeof(sensor.name));
    // Slot 0 is RX and slot 1 is TX, the order every other serial sensor here
    // uses, so the sensor's TXD lands on the board's RX.
    sensor.inputs = {rx, tx};
    sensor.driver = TOFSENSE;
    // The sensor sends ten frames a second on its own. Publishing every one of
    // them would be ten MQTT messages a second for a distance that rarely moves.
    sensor.delayRead = 1000ul;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, sensor.inputs[0], sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
void prepareTofSense()
{
    // The Grove port, which on this board is the same pair of pins whether it
    // carries I2C or a UART -- the connector does not change, only what is
    // spoken over it.
    prepareTofSense(I18N::TOF_SENSOR_NAME, static_cast<unsigned int>(DefaultPins::SCL),
                    static_cast<unsigned int>(DefaultPins::SDA));
}
#endif
#ifdef WITH_SEN0676
void prepareSen0676(String name, unsigned int rx, unsigned int tx)
{
    Sensor sensor;
    strlcpy(sensor.name, name.c_str(), sizeof(sensor.name));
    // Sensor::loop passes slot 0 as UART RX and slot 1 as UART TX: the
    // sensor's TX goes to slot 0, its RX to slot 1.
    sensor.inputs = {rx, tx};
    sensor.driver = SEN0676;
    // The sensor only answers requests; this is how often it is asked, and
    // every good answer is published.
    sensor.delayRead = 1000ul;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, rx, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
#endif
#ifdef WITH_WATER_METER
void prepareWaterMeter()
{
    Sensor sensor;
    strlcpy(sensor.name, I18N::WATER_METER_NAME, sizeof(sensor.name));
    sensor.inputs = {DefaultPins::SDA, DefaultPins::SCL};
    sensor.driver = LDC1612;
    sensor.hwAddress = Discovery::I2C_LDC1612_ADDRESS;
    // The driver paces itself at 50 Hz; delayRead is descriptive here.
    sensor.delayRead = 1000ul;
    // Litres per turn is printed on the meter's face — HF 1L on an Itron Aquadis+ —
    // and the running total is typed in from the dial. Starting at zero is honest:
    // it says nothing is known yet rather than inventing a reading.
    sensor.litersPerTurn = 1.0;
    sensor.waterLiters = 0.0;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, sensor.hwAddress, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
#endif
void prepareHCSR04(String name, unsigned int triggerPin, unsigned int echoPin)
{
    Sensor sensor;
    strlcpy(sensor.name, name.c_str(), sizeof(sensor.name));
    sensor.inputs = {triggerPin, echoPin};
    sensor.driver = SensorDriver::HCSR04;
    sensor.hwAddress = triggerPin;
    sensor.delayRead = constantsConfig::hcsr04Delay;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, triggerPin, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
void prepareDoorOrWindow(String name, unsigned int inputPin, SensorDriver driver)
{
    Sensor sensor;
    strlcpy(sensor.name, name.c_str(), sizeof(sensor.name));
    sensor.inputs = {inputPin};
    sensor.driver = driver;
    sensor.hwAddress = inputPin;
    sensor.delayRead = constantsConfig::hallsensorDelay;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, inputPin, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
void prepareRain(String name, unsigned int inputPin)
{
    Sensor sensor;
    strlcpy(sensor.name, name.c_str(), sizeof(sensor.name));
    sensor.inputs = {inputPin};
    sensor.driver = SensorDriver::RAIN;
    sensor.hwAddress = inputPin;
    sensor.delayRead = constantsConfig::rainDelay;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, inputPin, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
void preparePir(String name, unsigned int inputPin)
{
    Sensor sensor;
    strlcpy(sensor.name, name.c_str(), sizeof(sensor.name));
    sensor.inputs = {inputPin};
    sensor.driver = SensorDriver::PIR;
    sensor.hwAddress = inputPin;
    sensor.delayRead = constantsConfig::pirDelay;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, inputPin, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
void prepareDHT(String name, unsigned int inputPin, SensorDriver driver)
{
    Sensor sensor;
    strlcpy(sensor.name, name.c_str(), sizeof(sensor.name));
    sensor.inputs = {inputPin};
    sensor.driver = driver;
    sensor.hwAddress = inputPin;
    sensor.delayRead = constantsConfig::climateReadDelay;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, inputPin, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}

void prepareDS18B20(String name, unsigned int inputPin)
{
    Sensor sensor;
    strlcpy(sensor.name, name.c_str(), sizeof(sensor.name));
    sensor.inputs = {inputPin};
    sensor.driver = SensorDriver::DS18B20;
    sensor.hwAddress = inputPin;
    sensor.delayRead = constantsConfig::climateReadDelay;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, inputPin, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
void prepareLTR303(int hwAddress)
{
    Sensor sensor;
    strlcpy(sensor.name, I18N::ILLUMINANCE, sizeof(sensor.name));
    sensor.inputs = {DefaultPins::SDA, DefaultPins::SCL};
    sensor.driver = LTR303X;
    sensor.hwAddress = hwAddress;
    sensor.delayRead = constantsConfig::illuminanceReadDelay;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, DefaultPins::SDA, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
#ifdef WITH_PZEM
void preparePzem(String name, unsigned int tx, unsigned int rx, int hwAddress, SensorDriver driver)
{
    Sensor sensor;
    strlcpy(sensor.name, name.c_str(), sizeof(sensor.name));
    sensor.driver = driver;
    sensor.inputs = {tx, rx};
    sensor.hwAddress = hwAddress;
    sensor.delayRead = constantsConfig::energyReadDelay;
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, tx, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    config.sensors.push_back(sensor);
}
#endif
#ifdef WITH_ACTUATORS
void prepareActuator(String name, unsigned int output, unsigned int input, ActuatorDriver driver, ActuatorControlType type)
{
    Actuator actuator;
    if (!setActuatorName(actuator, name))
        return;
    actuator.driver = driver;
    actuator.typeControl = type;
    if (output != DefaultPins::noGPIO)
        actuator.outputs.push_back(output);
    if (input != DefaultPins::noGPIO)
        actuator.inputs.push_back(input);
    String idStr;
    config.generateId(idStr, actuator.name, actuator.driver, output, sizeof(actuator.uniqueId));
    strlcpy(actuator.uniqueId, idStr.c_str(), sizeof(actuator.uniqueId));
    config.actuatores.push_back(actuator);
}
#endif
int prepareNewFeature(String name, unsigned int input1, unsigned int input2, int driverCode,
                      unsigned int output1, unsigned int output2)
{
    // Reject negative, unknown and inert values before converting an integer
    // supplied by HTTP into an enum used by the actuator runtime.
#ifdef WITH_ACTUATORS
    if (isSupportedActuatorDriverCode(driverCode))
    {
        return prepareNewActuator(name, input1, input2, output1, output2,
                                  static_cast<ActuatorDriver>(driverCode));
    }
#else
    (void)output1;
    (void)output2;
#endif
    if (driverCode < 60)
        return 3;

    {
        // Sensors used to skip validation entirely, so a bogus or already-taken
        // pin was accepted and only showed up as a driver that never reads.
        if (name.isEmpty())
            return 1;
        const SensorDriver sensorDriver = static_cast<SensorDriver>(driverCode);
        switch (sensorDriver)
        {
        case SensorDriver::DHT_11:
        case SensorDriver::DHT_21:
        case SensorDriver::DHT_22:
        case SensorDriver::DS18B20:
        case SensorDriver::DOOR:
        case SensorDriver::WINDOW:
        case SensorDriver::PIR:
        case SensorDriver::HCSR04:
        case SensorDriver::RAIN:
        case SensorDriver::LD2410:
        case SensorDriver::LD2420:
        case SensorDriver::LD2412:
        case SensorDriver::TOFSENSE:
        case SensorDriver::SEN0676:
        case SensorDriver::PZEM_004T_V03:
        case SensorDriver::PZEM_004T_V01:
            break;
        default:
            return 3;
        }
        if (!Sensor::isSupportedOnCurrentTarget(sensorDriver))
            return 3;
        if (!config.validSensorPin(sensorDriver, 0, input1))
            return 2;
        if (config.pinInUse(input1))
            return 5;
        const bool dualPin = driverCode == SensorDriver::HCSR04 ||
                             driverCode == SensorDriver::LD2410 ||
                             driverCode == SensorDriver::LD2420 ||
                             driverCode == SensorDriver::LD2412 ||
                             driverCode == SensorDriver::TOFSENSE ||
                             driverCode == SensorDriver::SEN0676 ||
                             driverCode == SensorDriver::PZEM_004T_V03 ||
                             driverCode == SensorDriver::PZEM_004T_V01;
        if (dualPin)
        {
            if (!config.validSensorPin(sensorDriver, 1, input2))
                return 4;
            if (input1 == input2 || config.pinInUse(input2))
                return 5;
        }
        // Only the drivers this image has (Features.h); the rest were refused above.
        switch (driverCode)
        {
#ifdef WITH_SENSORS_BASIC
        case SensorDriver::DHT_11:
        case SensorDriver::DHT_21:
        case SensorDriver::DHT_22:
            prepareDHT(name, input1, (SensorDriver)driverCode);
            break;
        case SensorDriver::DS18B20:
            prepareDS18B20(name, input1);
            break;
        case SensorDriver::DOOR:
        case SensorDriver::WINDOW:
            prepareDoorOrWindow(name, input1, (SensorDriver)driverCode);
            break;
        case SensorDriver::PIR:
            preparePir(name, input1);
            break;
        case SensorDriver::HCSR04:
            prepareHCSR04(name, input1, input2);
            break;
        case SensorDriver::RAIN:
            prepareRain(name, input1);
            break;
#endif
#ifdef WITH_LD2410
        case SensorDriver::LD2410:
            prepareLD2410(name, input1, input2);
            break;
#endif
#ifdef WITH_PRESENCE_LD
        case SensorDriver::LD2420:
            prepareLD2420(name, input1, input2);
            break;
        case SensorDriver::LD2412:
            prepareLD2412(name, input1, input2);
            break;
#endif
#ifdef WITH_TOFSENSE
        case SensorDriver::TOFSENSE:
            prepareTofSense(name, input1, input2);
            break;
#endif
#ifdef WITH_SEN0676
        case SensorDriver::SEN0676:
            prepareSen0676(name, input1, input2);
            break;
#endif
#ifdef WITH_PZEM
        case SensorDriver::PZEM_004T_V03:
        case SensorDriver::PZEM_004T_V01:
            preparePzem(name, input1, input2, Discovery::MODBUS_PZEM_ADDRESS_DEFAULT, (SensorDriver)driverCode);
            break;
#endif
        default:
            return 3;
        }
    }
    return 0;
}
#ifdef WITH_DEYE_SOLARMAN
int prepareDeyeSolarman(JsonVariantConst json)
{
    // Same result codes as prepareNewFeature(), plus 8 for logger settings the
    // driver cannot use and 9 for a name that collides with another feature.
    const char *name = json["name"] | "";
    if (name[0] == 0 || strlen(name) >= sizeof(Sensor{}.name))
        return 1;
    if (!Sensor::isSupportedOnCurrentTarget(SensorDriver::DEYE_SOLARMAN))
        return 3;
    // The model picks the register map; guessing it would publish plausible
    // numbers read from the wrong registers, so it is required.
    if (json["deyeModel"].isNull())
        return 8;
    deye::Settings settings;
    deye::defaultSettings(settings);
    if (!deye::readSettings(json, settings))
        return 8;

    Sensor sensor;
    strlcpy(sensor.name, name, sizeof(sensor.name));
    sensor.driver = SensorDriver::DEYE_SOLARMAN;
    deye::applySettings(settings, sensor);
    String idStr;
    // No pin to tell two inverters apart: the logger serial stands in for it.
    config.generateId(idStr, sensor.name, sensor.driver,
                      static_cast<int>(settings.loggerSerial % 10000u),
                      sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    for (const auto &actuator : config.actuatores)
        if (strcmp(actuator.uniqueId, sensor.uniqueId) == 0)
            return 9;
    for (const auto &other : config.sensors)
        if (strcmp(other.uniqueId, sensor.uniqueId) == 0)
            return 9;
    config.sensors.push_back(sensor);
    return 0;
}
#endif
#ifdef DEYE_BLE_SUPPORT
int prepareDeyeBle(JsonVariantConst json)
{
    // The result codes of prepareDeyeSolarman(): 8 for settings the driver
    // cannot use, 9 for a name that collides with another feature.
    const char *name = json["name"] | "";
    if (name[0] == 0 || strlen(name) >= sizeof(Sensor{}.name))
        return 1;
    if (!Sensor::isSupportedOnCurrentTarget(SensorDriver::DEYE_BLE))
        return 3;
    // Required for the same reason as over IP: the model picks the map.
    if (json["deyeModel"].isNull())
        return 8;
    deyeble::Settings settings;
    deyeble::defaultSettings(settings);
    if (!deyeble::readSettings(json, settings))
        return 8;

    Sensor sensor;
    strlcpy(sensor.name, name, sizeof(sensor.name));
    sensor.driver = SensorDriver::DEYE_BLE;
    deyeble::applySettings(settings, sensor);
    // No pin to tell two inverters apart: the last two bytes of the logger's
    // address stand in for it when there is one.
    int io = 0;
    if (settings.address[0] != 0)
        io = static_cast<int>(strtol(settings.address + 12, nullptr, 16) * 256 +
                              strtol(settings.address + 15, nullptr, 16));
    String idStr;
    config.generateId(idStr, sensor.name, sensor.driver, io, sizeof(sensor.uniqueId));
    strlcpy(sensor.uniqueId, idStr.c_str(), sizeof(sensor.uniqueId));
    for (const auto &actuator : config.actuatores)
        if (strcmp(actuator.uniqueId, sensor.uniqueId) == 0)
            return 9;
    for (const auto &other : config.sensors)
        if (strcmp(other.uniqueId, sensor.uniqueId) == 0)
            return 9;
    config.sensors.push_back(sensor);
    return 0;
}
#endif
#ifdef WITH_ACTUATORS
int prepareNewActuator(String name, unsigned int input1, unsigned int input2,
                       unsigned int output1, unsigned int output2, ActuatorDriver driver)
{
    Actuator actuator;
    if (!setActuatorName(actuator, name))
        return 1;
    if (!isSupportedActuatorDriverCode(static_cast<int>(driver)))
        return 3;
    if (!config.validInputPin(input1))
        return 2;
    if (config.pinInUse(input1))
        return 5;
    actuator.driver = driver;
    actuator.inputs.push_back(input1);
    if (actuator.requireDualInputs() && !config.validInputPin(input2))
    {
        return 4;
    }
    else if (actuator.requireDualInputs())
    {
        if (input1 == input2 || config.pinInUse(input2))
            return 5;
        actuator.inputs.push_back(input2);
    }
    const int outputsResult = featureoutputs::checkNew(
        DefaultPins::noGPIO, output1, output2, actuator.isCover(), input1,
        actuator.requireDualInputs() ? input2 : DefaultPins::noGPIO,
        [](unsigned int pin)
        { return config.validOutputPin(pin); },
        [](unsigned int pin)
        { return config.pinInUse(pin); });
    if (outputsResult != 0)
        return outputsResult;
    String idStr;
    if (output1 == DefaultPins::noGPIO)
    {
        // No relay: a virtual switch, live at once, exactly as before.
        actuator.typeControl = ActuatorControlType::VIRTUAL;
        actuator.outputs.clear();
        config.generateId(idStr, actuator.name, actuator.driver, input1, sizeof(actuator.uniqueId));
        strlcpy(actuator.uniqueId, idStr.c_str(), sizeof(actuator.uniqueId));
        actuator.setup();
        config.actuatores.push_back(actuator);
        return 0;
    }
    // Relays, built as the templates build them (prepareActuator, prepareCover):
    // GPIO_OUTPUT, the id taken from the first output, a cover's outputs in
    // down, up order. Not set up here: like a template, it starts with the
    // restart POST /features asks for, so its GPIOs, MQTT and cloud topics and
    // Home Assistant entity come up through the same boot path.
    actuator.typeControl = ActuatorControlType::GPIO_OUTPUT;
    actuator.outputs.push_back(output1);
    if (actuator.isCover())
        actuator.outputs.push_back(output2);
    config.generateId(idStr, actuator.name, actuator.driver, output1, sizeof(actuator.uniqueId));
    strlcpy(actuator.uniqueId, idStr.c_str(), sizeof(actuator.uniqueId));
    config.actuatores.push_back(actuator);
    return 0;
}

void prepareCover(String name, unsigned int outputDown, unsigned int outputUp, unsigned int inputDown, unsigned int inputUp, ActuatorDriver driver, ActuatorControlType type)
{
    Actuator cover;
    cover.driver = driver;
    strlcpy(cover.name, name.c_str(), sizeof(cover.name));
    cover.typeControl = type;
    cover.outputs = {outputDown, outputUp};
    cover.inputs = {inputDown, inputUp};
    String idStr;
    config.generateId(idStr, cover.name, cover.driver, outputDown, sizeof(cover.uniqueId));
    strlcpy(cover.uniqueId, idStr.c_str(), sizeof(cover.uniqueId));
    config.actuatores.push_back(cover);
}
void prepareGarage(String name, unsigned int gateOne, unsigned int gateTwo, unsigned int openCloseSensor, unsigned int pushSwitch, ActuatorDriver driver, ActuatorControlType type)
{
    Actuator garage;
    garage.driver = driver;
    strlcpy(garage.name, name.c_str(), sizeof(garage.name));
    garage.typeControl = type;
    garage.outputs = {gateOne, gateTwo};
    garage.inputs = {openCloseSensor, pushSwitch};
    String idStr;
    config.generateId(idStr, garage.name, garage.driver, openCloseSensor, sizeof(garage.uniqueId));
    strlcpy(garage.uniqueId, idStr.c_str(), sizeof(garage.uniqueId));
    config.actuatores.push_back(garage);
}
#endif
bool templateAvailable(int templateId)
{
    switch (templateId)
    {
    case Template::DUAL_LIGHT:
    case Template::DUAL_SWITCH:
    case Template::COVER:
    case Template::GARAGE:
    case Template::HAN_MODULE:
    case Template::GARDEN:
    case Template::WATER_METER:
    case Template::TOF_DISTANCE:
        return true;
#if defined(ESP32) && defined(BOILER_SUPPORT)
    case Template::BOILER:
    case Template::THERMOSTAT:
        return true;
#endif
#ifdef LED_STRIP_TEMPLATE
    case Template::LED_STRIP_BOARD:
        return true;
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
    case Template::MOTOR:
        return true;
#endif
    default:
        return false;
    }
}
bool templateSelect(enum Template _template)
{
    if (config.templateId != Template::NO_TEMPLATE)
        return false;
    if (_template != Template::NO_TEMPLATE && !templateAvailable(_template))
        return false;
#ifdef DEBUG_ONOFRE
    Log.info("%s Template selected: %d" CR, tags::webserver, _template);
#endif
    clearLiveFeatureGraphSafely();
    config.actuatores.clear();
    config.sensors.clear();
    // A template replaces every feature, the ones this build cannot run too.
    config.dropKeptFeatures();
    switch (_template)
    {
    case Template::NO_TEMPLATE:
        break;
    // A template only where its modules are in the image (Features.h); any
    // other is refused by default below.
#ifdef WITH_ACTUATORS
    case Template::DUAL_LIGHT:
    {
        prepareActuator(I18N::SWICTH_ONE, DefaultPins::OUTPUT_ONE, DefaultPins::INPUT_ONE, ActuatorDriver::LIGHT_PUSH, ActuatorControlType::GPIO_OUTPUT);
        prepareActuator(I18N::SWICTH_TWO, DefaultPins::OUTPUT_TWO, DefaultPins::INPUT_TWO, ActuatorDriver::LIGHT_PUSH, ActuatorControlType::GPIO_OUTPUT);
    }
    break;
    case Template::DUAL_SWITCH:
    {
        prepareActuator(I18N::SWICTH_ONE, DefaultPins::OUTPUT_ONE, DefaultPins::INPUT_ONE, ActuatorDriver::SWITCH_PUSH, ActuatorControlType::GPIO_OUTPUT);
        prepareActuator(I18N::SWICTH_TWO, DefaultPins::OUTPUT_TWO, DefaultPins::INPUT_TWO, ActuatorDriver::SWITCH_PUSH, ActuatorControlType::GPIO_OUTPUT);
    }
    break;
    case Template::COVER:
        prepareCover(I18N::COVER, DefaultPins::OUTPUT_ONE, DefaultPins::OUTPUT_TWO, DefaultPins::INPUT_TWO, DefaultPins::INPUT_ONE, COVER_DUAL_PUSH, ActuatorControlType::GPIO_OUTPUT);
        break;
    case Template::GARAGE:
        prepareGarage(I18N::GARAGE, DefaultPins::OUTPUT_ONE, DefaultPins::OUTPUT_TWO, DefaultPins::INPUT_TWO, DefaultPins::INPUT_ONE, GARAGE_PUSH, ActuatorControlType::GPIO_OUTPUT);
        break;
#endif
#ifdef WITH_HAN
    case HAN_MODULE:
        prepareHAN();
        break;
#endif
#ifdef WITH_TOFSENSE
    case TOF_DISTANCE:
        // Only the rangefinder, for the same reason the water meter is alone:
        // this board measures, it does not switch anything, and an invented
        // actuator would claim the very pins the sensor talks over.
        prepareTofSense();
        break;
#endif
#ifdef WITH_WATER_METER
    case WATER_METER:
        // Nothing but the meter. A board reading a water meter has no relays to
        // drive, and any actuator the template invented would claim pins the I2C
        // bus needs — which is exactly how the garden template, whose valves sit on
        // the same GPIOs as I2C on some boards, made a water meter unconfigurable.
        prepareWaterMeter();
        break;
#endif
#if defined(WITH_ACTUATORS) && defined(WITH_GARDEN_VALVES)
    case GARDEN:
#ifdef ESP32C6
        // Five zones, each with its own wall button, plus a rain sensor. Mirrors
        // the wiring of the ESPHome unit this replaces, so a board can be
        // reflashed without touching the panel. Watering time per zone is the
        // actuator's own autoOff (seconds), which the loop already enforces.
        prepareActuator(I18N::VALVE_ONE, DefaultPins::OUTPUT_ONE, DefaultPins::INPUT_ONE, ActuatorDriver::GARDEN_VALVE, ActuatorControlType::GPIO_OUTPUT);
        prepareActuator(I18N::VALVE_TWO, DefaultPins::OUTPUT_TWO, DefaultPins::INPUT_TWO, ActuatorDriver::GARDEN_VALVE, ActuatorControlType::GPIO_OUTPUT);
        prepareActuator(I18N::VALVE_THREE, DefaultPins::OUTPUT_VALVE_THREE, DefaultPins::INPUT_THREE, ActuatorDriver::GARDEN_VALVE, ActuatorControlType::GPIO_OUTPUT);
        prepareActuator(I18N::VALVE_FOUR, DefaultPins::OUTPUT_VALVE_FOUR, DefaultPins::INPUT_FOUR, ActuatorDriver::GARDEN_VALVE, ActuatorControlType::GPIO_OUTPUT);
        prepareActuator(I18N::VALVE_FIVE, DefaultPins::OUTPUT_VALVE_FIVE, DefaultPins::INPUT_FIVE, ActuatorDriver::GARDEN_VALVE, ActuatorControlType::GPIO_OUTPUT);
        prepareRain(I18N::RAIN_SENSOR_NAME, DefaultPins::RAIN_SENSOR);
#else
        prepareActuator(I18N::VALVE_ONE, DefaultPins::OUTPUT_ONE, DefaultPins::noGPIO, ActuatorDriver::GARDEN_VALVE, ActuatorControlType::GPIO_OUTPUT);
        prepareActuator(I18N::VALVE_TWO, DefaultPins::OUTPUT_TWO, DefaultPins::noGPIO, ActuatorDriver::GARDEN_VALVE, ActuatorControlType::GPIO_OUTPUT);
#ifdef ESP8266
        prepareActuator(I18N::VALVE_THREE, DefaultPins::OUTPUT_VALVE_THREE, DefaultPins::noGPIO, ActuatorDriver::GARDEN_VALVE, ActuatorControlType::GPIO_OUTPUT);
        prepareActuator(I18N::VALVE_FOUR, DefaultPins::OUTPUT_VALVE_FOUR, DefaultPins::noGPIO, ActuatorDriver::GARDEN_VALVE, ActuatorControlType::GPIO_OUTPUT);
#endif
#endif
        break;
#endif
#if defined(ESP32) && defined(BOILER_SUPPORT)
    case Template::BOILER:
        boilerCreateDefault();
        break;
    case Template::THERMOSTAT:
        prepareSHT4X(Discovery::I2C_SHT4X_ADDRESS);
        break;
#endif
#ifdef LED_STRIP_TEMPLATE
    case Template::LED_STRIP_BOARD:
        // The board's own strip on its own pin, as an addressable WS2812B (60 LEDs,
        // GRB) the panel then offers to adjust. A strip that already exists is kept
        // exactly as it is: the strip lives in /led.json, apart from the features.
        if (ledStripCreateDefault() != 0)
            return false;
        break;
#endif
#if defined(ESP32) && defined(ONOFRE_MOTOR)
    case Template::MOTOR:
        // The board's own wiring (OnofreMotor.cpp kDefaultPins); the panel's
        // Motor screen changes it.
        if (onofreMotorCreateDefault() != 0)
            return false;
        break;
#endif
    default:
        return false;
    }
    return true;
}
