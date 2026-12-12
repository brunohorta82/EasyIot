#pragma once
#include "Features.h"
#include "Arduino.h"
#include "Constants.h"
#include <Button2.h>
#include <Shutters.h>
#include "ArduinoJson.h"
#include <vector>
#include "FS.h"
#include "FeatureTopic.h"

class Shutters;
#ifdef WITH_KNX
/** Binds the group addresses of a KNX feature (KnxBindings.h). Returns false,
 *  after writing a device-log line, when the library's table was full for any
 *  of them. Shared by the actuators and the LED strip. */
bool knxBindFeature(const char *name, uint8_t area, uint8_t line, uint8_t member);
#endif
enum ActuatorState
{
    OFF_OPEN = 0,
    ON_CLOSE = 100,
    STOP = 101,
    TOGGLE = 102
};
enum StateOrigin
{
    INTERNAL = 0,
    GPIO_INPUT = 1,
    KNX = 2,
    MQTT = 3,
    CLOUDIO = 4,
    WEBPANEL = 5,
    AUTO = 6,
};
enum ActuatorInputMode
{
    PUSH = 0,
    LATCH = 1,
    ROTATE = 2,
};
enum ActuatorDriver
{
    SWITCH_PUSH = 1,
    SWITCH_LATCH = 2,
    COVER_SINGLE_PUSH = 3,
    COVER_DUAL_PUSH = 4,
    COVER_DUAL_LATCH = 5,
    LIGHT_PUSH = 7,
    LIGHT_LATCH = 8,
    GARAGE_PUSH = 9,
    GARDEN_VALVE = 10,
    INVALID = 999
};

enum ActuatorControlType
{
    GPIO_OUTPUT = 1,
    VIRTUAL = 2
};

class Actuator
{
public:
    // CONFIG
    char uniqueId[24]{};
    char name[24] = {0};
    ActuatorDriver driver = SWITCH_PUSH;
    ActuatorControlType typeControl = VIRTUAL;
    int state = 0;
    int lastState = 0;
    unsigned long autoOff = 0ul;
    // A garage gate's open/closed sensor reads the other way round: a normally
    // closed contact, or one fitted at the open end. Off by default, so every
    // existing gate keeps reading as it always has.
    bool sensorInverted{false};
    // KNX
    uint8_t knxAddress[3] = {0, 0, 0};
    int knxSync{0};
    // Runtime only, never stored: set when the KNX library had no slot left for
    // one of this feature's group addresses (knxBindFeature), so the panel can
    // say why the feature does not answer on the bus.
    bool knxUnbound{false};
    // MQTT and CLOUDIO topics are built on demand (see FeatureTopic.h).
    FeatureTopic readTopic();         // onofre/<chip>/<family>/<id>/state
    FeatureTopic writeTopic();        // onofre/<chip>/<family>/<id>/set
    FeatureTopic cloudIOreadTopic();  // <user>/<chip>/<family>/<id>/status
    FeatureTopic cloudIOwriteTopic(); // <user>/<chip>/<family>/<id>/set
    // GPIOS INPUT
    std::vector<unsigned int> inputs;
    std::vector<Button2> buttons;

    // GPIOS OUTPUT
    std::vector<unsigned int> outputs;

    // CONTROL VARIABLES
    bool ready{false};
    int id = 0;
    unsigned long lastChange = 0ul;

    // VIRTUAL COVER CONTROLLER
    Shutters *shutter{nullptr};
    unsigned long upCourseTime = constantsConfig::SHUTTER_DEFAULT_COURSE_TIME_SECONS;
    unsigned long downCourseTime = constantsConfig::SHUTTER_DEFAULT_COURSE_TIME_SECONS;

    // METHODS
    constexpr bool isCover()
    {
        return driver == COVER_DUAL_PUSH || driver == COVER_DUAL_LATCH || driver == COVER_SINGLE_PUSH;
    };
    constexpr bool isLight()
    {
        return driver == LIGHT_PUSH || driver == LIGHT_LATCH;
    };

    constexpr bool isVirtual()
    {
        return typeControl == ActuatorControlType::VIRTUAL;
    };
    constexpr bool isRelay()
    {
        return typeControl == ActuatorControlType::GPIO_OUTPUT;
    }
    constexpr bool isSwitch()
    {
        return driver == SWITCH_PUSH || driver == SWITCH_LATCH;
    };
    /** Seconds left and the length behind them for an open valve: the program's
        minutes while a cycle waters it, its own autoOff otherwise — the two the
        main loop enforces. False when it is closed or has no deadline at all.
        Lives here because both /config and the cloud publisher need the same
        answer, and two copies of this would drift. */
    bool valveClock(unsigned long &left, unsigned long &total) const;

    constexpr bool isGardenValve()
    {
        return driver == GARDEN_VALVE;
    };
    constexpr bool isGarage()
    {
        return driver == GARAGE_PUSH;
    };
    constexpr bool isKnxSupport()
    {
#ifndef WITH_KNX
        // Firmware built without the KNX stack keeps the stored address but never uses it.
        return false;
#else
        return knxAddress[0] > 0 && knxAddress[1] >= 0 && knxAddress[2] >= 0;
#endif
    };
    constexpr bool isKnxGroup()
    {
        return knxAddress[0] > 0 && knxAddress[1] >= 0 && knxAddress[2] == 0;
    };
    bool requireDualInputs()
    {
        return this->driver == ActuatorDriver::COVER_DUAL_LATCH || this->driver == ActuatorDriver::COVER_DUAL_PUSH;
    }
    String familyToText()
    {
        if (isLight())
            return Family::LIGTH;
        if (isCover())
            return Family::CLIMATE;
        if (isGarage())
            return Family::SECURITY;
        if (isSwitch())
            return Family::SWITCH;
        if (isGardenValve())
            return Family::GARDEN;
        return Family::NONE;
    };
    String driverToText()
    {
        switch (driver)
        {
        case SWITCH_PUSH:
            return FeatureDrivers::SWITCH_PUSH;
        case SWITCH_LATCH:
            return FeatureDrivers::SWITCH_LATCH;
        case COVER_DUAL_PUSH:
            return FeatureDrivers::COVER_DUAL_PUSH;
        case COVER_SINGLE_PUSH:
            return FeatureDrivers::COVER_SINGLE_PUSH;
        case COVER_DUAL_LATCH:
            return FeatureDrivers::COVER_DUAL_LATCH;
        case LIGHT_PUSH:
            return FeatureDrivers::LIGHT_PUSH;
        case LIGHT_LATCH:
            return FeatureDrivers::LIGHT_LATCH;
        case GARAGE_PUSH:
            return FeatureDrivers::GARAGE_PUSH;
        case GARDEN_VALVE:
            return FeatureDrivers::GARDEN_VALVE;
        case INVALID:
            return FeatureDrivers::INVALID;
        }

        return FeatureDrivers::INVALID;
    };
    ActuatorInputMode driverToInputMode()
    {
        switch (driver)
        {
        case SWITCH_PUSH:
        case COVER_DUAL_PUSH:
        case GARAGE_PUSH:
            return ActuatorInputMode::PUSH;
        case SWITCH_LATCH:
        case LIGHT_LATCH:
        case COVER_DUAL_LATCH:
            return ActuatorInputMode::LATCH;
        case COVER_SINGLE_PUSH:
            return ActuatorInputMode::ROTATE;
        default:
            return ActuatorInputMode::PUSH;
        }
    };
    ActuatorDriver findDriver(ActuatorInputMode inputMode)
    {
        switch (inputMode)
        {
        case PUSH:
            if (isLight())
            {
                return LIGHT_PUSH;
            }
            if (isSwitch())
            {
                return SWITCH_PUSH;
            }
            if (isGarage())
            {
                return GARAGE_PUSH;
            }
            if (isCover())
            {
                return COVER_DUAL_PUSH;
            }
        case LATCH:
            if (isLight())
            {
                return LIGHT_LATCH;
            }
            if (isSwitch())
            {
                return SWITCH_LATCH;
            }
            if (isCover())
            {
                return COVER_DUAL_LATCH;
            }
        case ROTATE:
            if (isLight())
            {
                return LIGHT_PUSH;
            }
            if (isSwitch())
            {
                return SWITCH_PUSH;
            }
            if (isCover())
            {
                return COVER_SINGLE_PUSH;
            }
            if (isGarage())
            {
                return GARAGE_PUSH;
            }
        }
        return driver;
    };
    ActuatorDriver findDriverFromName(String literal)
    {

        if (literal.equals("SWITCH_PUSH"))
        {
            return SWITCH_PUSH;
        }
        if (literal.equals("SWITCH_LATCH"))
        {
            return SWITCH_LATCH;
        }
        if (literal.equals("COVER_DUAL_PUSH"))
        {
            return COVER_DUAL_PUSH;
        }
        if (literal.equals("COVER_DUAL_LATCH"))
        {
            return COVER_DUAL_LATCH;
        }
        if (literal.equals("LIGHT_PUSH"))
        {
            return LIGHT_PUSH;
        }
        if (literal.equals("LIGHT_LATCH"))
        {
            return LIGHT_LATCH;
        }
        if (literal.equals("GARAGE_PUSH"))
        {
            return GARAGE_PUSH;
        }
        if (literal.equals("GARDEN_VALVE"))
        {
            return GARDEN_VALVE;
        }
        return INVALID;
    };
    Actuator *
    changeState(StateOrigin origin, int state);
    void deactivateForConfigUpdate();
    void rebuildInputHandlers();
    void setup();
    void notifyState(StateOrigin origin);
    /** The gate's state from its sensor pin level, honouring sensorInverted. */
    int garageStateFromSensor(bool high) const
    {
        return (high != sensorInverted) ? OFF_OPEN : ON_CLOSE;
    }
};
