#pragma once
/*
 * Onofre Motor: the state machine of a DC gate/door motor on an H-bridge
 * (BTS7960: two PWM inputs, one enable, one current-sense output per side).
 *
 * No hardware in here: the firmware (src/OnofreMotor.cpp) reads the pins, feeds
 * tick() and writes the duty it returns; tools/test_motor_logic.cpp drives the
 * same code on the host. C++11, no allocation, no Arduino headers.
 *
 * Based on the gate controller Nuno Barradas wrote for EasyIoT 9.271 (soft start,
 * deceleration zone, 500 ms dead time on every reversal, anti-crush on the
 * BTS7960 current sense, photocell reopen, step-by-step push button, auto-close),
 * rewritten as a testable unit with these safety changes:
 *  - a current-sense reading at the top of the ADC range is an over-current, not
 *    noise: the motor stops and locks (it used to be ignored above 3.2 V);
 *  - a current sense that already reads saturated with the motor off is a sensor
 *    fault: anti-crush cannot work, so auto-close is refused until it clears;
 *  - with end-stops wired, running out of time without reaching one is a fault
 *    (the position is kept as estimated); only without end-stops does the timeout
 *    mean "arrived";
 *  - both end-stops active at once, or the opposite end-stop being reached, stops
 *    the motor (wiring fault or motor turning the wrong way);
 *  - auto-close only runs with a safety device (photocell, or anti-crush with a
 *    working current sense), never after a fault, and is off by default.
 */
#include <stdint.h>

namespace motorlogic
{
enum class Dir : uint8_t
{
    IDLE = 0,
    OPENING = 1,
    CLOSING = 2
};

enum class Phase : uint8_t
{
    IDLE = 0,
    SOFT_START = 1,
    FULL_SPEED = 2,
    SOFT_DECEL = 3,
    REVERSE_PAUSE = 4,
    REVERSE_SLOW = 5,
    LOCKED = 6
};

/** Why the motor stopped on its own, or why it refuses auto-close. Latched until
    the next user command (open, close, pulse, go to position). */
enum class Fault : uint8_t
{
    NONE = 0,
    OBSTACLE = 1,            // anti-crush tripped and the gate backed off
    OBSTACLE_ON_REVERSE = 2, // tripped again while backing off: locked
    OVERCURRENT = 3,         // current sense saturated while running: locked
    ENDSTOP_TIMEOUT = 4,     // ran past the expected time without an end-stop
    ENDSTOPS_BOTH = 5,       // both end-stops active: wiring
    WRONG_DIRECTION = 6,     // the opposite end-stop was reached
    CURRENT_SENSOR = 7       // current sense saturated with the motor off
};

/** What a command did. */
enum class Result : uint8_t
{
    STARTED = 0,
    REVERSING = 1,    // waiting out the dead time before the other direction
    UPDATED = 2,      // already moving that way: new target taken
    STOPPED = 3,
    AT_END = 4,       // the end-stop of that direction is already active
    PHOTOCELL = 5,    // closing refused: photocell interrupted
    WIRING = 6,       // both end-stops active
    NOTHING = 7       // already at the requested position
};

constexpr float kSoftStartMinDuty = 0.15f;
constexpr float kSlowDuty = 0.30f;
constexpr uint32_t kReversePauseMs = 500;
constexpr uint32_t kTimeoutMarginMs = 4000;
constexpr uint32_t kMaxRunMs = 120000;
constexpr uint32_t kMinMoveMs = 1500;
/** Current-sense volts that mean "rail": the ESP32 ADC (11 dB) tops out near 3.1 V. */
constexpr float kSaturatedV = 3.10f;
/** A reading must stay above a limit this long to count (one ADC glitch is not an obstacle). */
constexpr uint32_t kOverHoldMs = 100;
/** Saturation is ignored this long after starting (inrush). */
constexpr uint32_t kSaturationBlankMs = 300;
/** Saturation with the motor off for this long marks the sensor as faulty. */
constexpr uint32_t kSensorFaultMs = 1000;

struct Settings
{
    uint32_t openMs = 18000;
    uint32_t closeMs = 20000;
    uint32_t softStartMs = 3500;
    uint8_t decelPct = 85;          // past this share of the travel: slow speed
    uint32_t inrushBlankMs = 1500;  // anti-crush ignores the start-up current
    float limitOpenV = 2.80f;       // anti-crush threshold, opening (current-sense volts)
    float limitCloseV = 2.80f;
    bool antiCrush = true;
    bool photocell = false;         // photocell wired and used while closing
    bool autoClose = false;
    uint32_t autoCloseMs = 120000;
    bool hasEndstops = true;        // false: travel time alone says when it arrived
    bool hasCurrentSense = true;    // false: no IS pins wired
};

struct Inputs
{
    bool endOpen = false;      // debounced, already corrected for NO/NC
    bool endClose = false;
    bool photoBlocked = false; // debounced, false when the photocell is not used
    float currentOpenV = 0.0f; // current-sense volts, opening side
    float currentCloseV = 0.0f;
};

struct Drive
{
    float open = 0.0f;  // duty 0..1 for the opening PWM input
    float close = 0.0f; // duty 0..1 for the closing PWM input
    bool enable = false;
};

inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

class Controller
{
public:
    Settings settings;

    /** Restore the last known position; the end-stops win over it. */
    void begin(float savedPosition, Dir savedLastDir, const Inputs &in)
    {
        position_ = clamp01(savedPosition);
        lastDir_ = savedLastDir == Dir::OPENING ? Dir::OPENING : Dir::CLOSING;
        if (in.endOpen && !in.endClose)
        {
            position_ = 1.0f;
            lastDir_ = Dir::OPENING;
        }
        else if (in.endClose && !in.endOpen)
        {
            position_ = 0.0f;
            lastDir_ = Dir::CLOSING;
        }
        prev_ = in;
        stopNow(Phase::IDLE);
    }

    Result open(uint32_t now, const Inputs &in, float target = -1.0f) { return command(Dir::OPENING, now, in, target); }
    Result close(uint32_t now, const Inputs &in, float target = -1.0f) { return command(Dir::CLOSING, now, in, target); }

    /** Go to a position 0..1 (0 closed). */
    Result goTo(uint32_t now, const Inputs &in, float target)
    {
        target = clamp01(target);
        if (target >= 0.995f)
            return open(now, in);
        if (target <= 0.005f)
            return close(now, in);
        const float ref = moving() ? position_ : position_;
        if (target > ref + 0.01f)
            return open(now, in, target);
        if (target < ref - 0.01f)
            return close(now, in, target);
        if (moving())
            stop(now);
        return Result::NOTHING;
    }

    Result stop(uint32_t now)
    {
        stopNow(Phase::IDLE);
        armAutoClose(now);
        return Result::STOPPED;
    }

    /** The step-by-step push button: stop if moving, otherwise the other way. */
    Result pulse(uint32_t now, const Inputs &in)
    {
        if (dir_ != Dir::IDLE || phase_ == Phase::REVERSE_PAUSE)
            return stop(now);
        if (in.endOpen && !in.endClose)
            return close(now, in);
        if (in.endClose && !in.endOpen)
            return open(now, in);
        if (position_ >= 0.90f || (position_ > 0.05f && lastDir_ == Dir::OPENING))
            return close(now, in);
        return open(now, in);
    }

    /** Call every few tens of ms; returns what the H-bridge must do now. */
    Drive tick(uint32_t now, const Inputs &in)
    {
        const uint32_t dt = lastTick_ ? now - lastTick_ : 0;
        lastTick_ = now;
        watchSensor(now, in);

        if (in.endOpen && in.endClose)
        {
            if (dir_ != Dir::IDLE || phase_ == Phase::REVERSE_PAUSE)
                stopNow(Phase::IDLE);
            fault_ = Fault::ENDSTOPS_BOTH;
            autoCloseArmed_ = false;
            prev_ = in;
            return Drive();
        }

        if (phase_ == Phase::REVERSE_PAUSE)
        {
            if (now - pauseStart_ >= kReversePauseMs)
            {
                const Dir d = pendingDir_;
                const float t = pendingTarget_;
                slow_ = pendingSlow_;
                pendingDir_ = Dir::IDLE;
                if (start(d, now, in, t) != Result::STARTED)
                    slow_ = false;
            }
            prev_ = in;
            return drive_;
        }

        if (dir_ == Dir::IDLE)
        {
            runAutoClose(now, in);
            prev_ = in;
            return drive_;
        }

        const bool opening = dir_ == Dir::OPENING;
        // End-stop of this direction: arrived.
        if ((opening && in.endOpen) || (!opening && in.endClose))
        {
            position_ = opening ? 1.0f : 0.0f;
            prev_ = in;
            return finish(now);
        }
        // The other end-stop closing while we move away from it means the motor
        // turns the wrong way (or the end-stops are swapped).
        if ((opening && in.endClose && !prev_.endClose) || (!opening && in.endOpen && !prev_.endOpen))
        {
            stopNow(Phase::LOCKED);
            fault_ = Fault::WRONG_DIRECTION;
            prev_ = in;
            return drive_;
        }
        if (!opening && settings.photocell && in.photoBlocked)
        {
            reverse(Dir::OPENING, now, false, -1.0f);
            photocellReopen_ = true;
            prev_ = in;
            return drive_;
        }

        const uint32_t elapsed = now - moveStart_;
        if (checkCurrent(now, elapsed, opening, in))
        {
            prev_ = in;
            return drive_;
        }

        // Speed profile.
        const uint32_t travelMs = opening ? settings.openMs : settings.closeMs;
        const float decel = settings.decelPct / 100.0f;
        const bool inDecel = opening ? position_ >= decel : position_ <= 1.0f - decel;
        uint32_t softMs = settings.softStartMs;
        if (softMs > expectedMs_ * 45 / 100)
            softMs = expectedMs_ * 45 / 100;
        float vel = 1.0f;
        if (slow_)
        {
            vel = kSlowDuty;
            phase_ = Phase::REVERSE_SLOW;
        }
        else if (inDecel)
        {
            vel = kSlowDuty;
            phase_ = Phase::SOFT_DECEL;
        }
        else if (elapsed < softMs)
        {
            const float r = softMs ? (float)elapsed / (float)softMs : 1.0f;
            vel = kSoftStartMinDuty + (1.0f - kSoftStartMinDuty) * (0.25f * r + 0.75f * r * r);
            phase_ = Phase::SOFT_START;
        }
        else
        {
            phase_ = Phase::FULL_SPEED;
        }
        drive_.enable = true;
        drive_.open = opening ? vel : 0.0f;
        drive_.close = opening ? 0.0f : vel;

        // Dead reckoning (Nuno's model: travel time is measured end to end, so
        // full speed counts a little more than 1 to make up for the slow parts).
        const float speed = vel >= 0.99f ? 1.15f : 0.40f + 0.60f * vel;
        const float delta = travelMs ? speed * (float)dt / (float)travelMs : 1.0f;
        position_ = clamp01(opening ? position_ + delta : position_ - delta);

        if (target_ >= 0.0f && ((opening && position_ >= target_) || (!opening && position_ <= target_)))
        {
            position_ = target_;
            prev_ = in;
            return finish(now);
        }
        if (elapsed > timeoutMs_)
        {
            if (settings.hasEndstops)
            {
                // Never pretend it arrived: the position stays an estimate.
                if (position_ > 0.98f && opening)
                    position_ = 0.98f;
                if (position_ < 0.02f && !opening)
                    position_ = 0.02f;
                stopNow(Phase::IDLE);
                fault_ = Fault::ENDSTOP_TIMEOUT;
            }
            else
            {
                position_ = opening ? 1.0f : 0.0f;
                prev_ = in;
                return finish(now);
            }
        }
        prev_ = in;
        return drive_;
    }

    float position() const { return position_; }
    Dir dir() const { return dir_; }
    Dir lastDir() const { return lastDir_; }
    Phase phase() const { return phase_; }
    Fault fault() const { return fault_; }
    bool sensorFault() const { return sensorFault_; }
    bool moving() const { return dir_ != Dir::IDLE; }
    bool autoCloseArmed() const { return autoCloseArmed_; }
    /** ms left before auto-close, 0 when not armed. */
    uint32_t autoCloseLeftMs(uint32_t now) const
    {
        if (!autoCloseArmed_)
            return 0;
        const uint32_t gone = now - autoCloseFrom_;
        return gone >= settings.autoCloseMs ? 0 : settings.autoCloseMs - gone;
    }
    /** The photocell made the last closing reopen. Cleared by the next command. */
    bool photocellReopened() const { return photocellReopen_; }
    /** Auto-close needs a safety device that works. */
    bool autoCloseAllowed() const
    {
        return settings.autoClose &&
               (settings.photocell || (settings.antiCrush && settings.hasCurrentSense && !sensorFault_));
    }
    /** "open", "closed", "opening", "closing" or "stopped", as Home Assistant's cover. */
    const char *haState() const
    {
        if (dir_ == Dir::OPENING || (phase_ == Phase::REVERSE_PAUSE && pendingDir_ == Dir::OPENING))
            return "opening";
        if (dir_ == Dir::CLOSING || (phase_ == Phase::REVERSE_PAUSE && pendingDir_ == Dir::CLOSING))
            return "closing";
        if (position_ >= 0.99f)
            return "open";
        if (position_ <= 0.01f)
            return "closed";
        return "stopped";
    }

private:
    Dir dir_ = Dir::IDLE;
    Dir lastDir_ = Dir::CLOSING;
    Dir pendingDir_ = Dir::IDLE;
    Phase phase_ = Phase::IDLE;
    Fault fault_ = Fault::NONE;
    Drive drive_;
    Inputs prev_;
    float position_ = 0.0f;
    float target_ = -1.0f;
    float pendingTarget_ = -1.0f;
    bool slow_ = false;
    bool pendingSlow_ = false;
    bool sensorFault_ = false;
    bool photocellReopen_ = false;
    bool autoCloseArmed_ = false;
    uint32_t moveStart_ = 0;
    uint32_t expectedMs_ = 0;
    uint32_t timeoutMs_ = 0;
    uint32_t pauseStart_ = 0;
    uint32_t autoCloseFrom_ = 0;
    uint32_t lastTick_ = 0;
    uint32_t overSince_ = 0;
    bool over_ = false;
    uint32_t satSince_ = 0;
    bool sat_ = false;
    uint32_t idleSatSince_ = 0;
    bool idleSat_ = false;

    Result command(Dir d, uint32_t now, const Inputs &in, float target)
    {
        // A user command clears a latched fault, except a wiring one that is
        // still there; a locked motor needs someone to ask for it.
        if (in.endOpen && in.endClose)
        {
            fault_ = Fault::ENDSTOPS_BOTH;
            return Result::WIRING;
        }
        if (fault_ != Fault::CURRENT_SENSOR)
            fault_ = sensorFault_ ? Fault::CURRENT_SENSOR : Fault::NONE;
        photocellReopen_ = false;
        if (phase_ == Phase::LOCKED)
            phase_ = Phase::IDLE;
        if (target >= 0.0f)
            target = clamp01(target);

        if (phase_ == Phase::REVERSE_PAUSE)
        {
            pendingDir_ = d;
            pendingTarget_ = target;
            pendingSlow_ = false;
            return Result::REVERSING;
        }
        if (dir_ == d)
        {
            target_ = target;
            return Result::UPDATED;
        }
        if (dir_ != Dir::IDLE)
        {
            // Never straight into the other direction.
            if (d == Dir::CLOSING && settings.photocell && in.photoBlocked)
            {
                stop(now);
                return Result::PHOTOCELL;
            }
            reverse(d, now, false, target);
            return Result::REVERSING;
        }
        return start(d, now, in, target);
    }

    Result start(Dir d, uint32_t now, const Inputs &in, float target)
    {
        const bool opening = d == Dir::OPENING;
        if (opening && in.endOpen)
        {
            position_ = 1.0f;
            lastDir_ = Dir::OPENING;
            stopNow(Phase::IDLE);
            return Result::AT_END;
        }
        if (!opening && in.endClose)
        {
            position_ = 0.0f;
            lastDir_ = Dir::CLOSING;
            stopNow(Phase::IDLE);
            return Result::AT_END;
        }
        if (!opening && settings.photocell && in.photoBlocked)
        {
            stopNow(Phase::IDLE);
            return Result::PHOTOCELL;
        }
        if (target >= 0.0f && ((opening && position_ >= target) || (!opening && position_ <= target)))
        {
            stopNow(Phase::IDLE);
            return Result::NOTHING;
        }
        dir_ = d;
        lastDir_ = d;
        target_ = target;
        moveStart_ = now;
        lastTick_ = now;
        over_ = sat_ = false;
        autoCloseArmed_ = false;
        const uint32_t travel = opening ? settings.openMs : settings.closeMs;
        float rem = opening ? 1.0f - position_ : position_;
        if (rem < 0.08f)
            rem = 0.08f;
        float ms = (float)travel * rem;
        if (slow_)
            ms *= 2.0f;
        expectedMs_ = ms < (float)kMinMoveMs ? kMinMoveMs : (uint32_t)ms;
        timeoutMs_ = expectedMs_ + kTimeoutMarginMs;
        if (timeoutMs_ > kMaxRunMs)
            timeoutMs_ = kMaxRunMs;
        const float decel = settings.decelPct / 100.0f;
        if (slow_)
            phase_ = Phase::REVERSE_SLOW;
        else if (opening ? position_ >= decel : position_ <= 1.0f - decel)
            phase_ = Phase::SOFT_DECEL;
        else
            phase_ = Phase::SOFT_START;
        const float duty = phase_ == Phase::SOFT_START ? kSoftStartMinDuty : kSlowDuty;
        drive_.enable = true;
        drive_.open = opening ? duty : 0.0f;
        drive_.close = opening ? 0.0f : duty;
        return Result::STARTED;
    }

    void reverse(Dir d, uint32_t now, bool slow, float target)
    {
        dir_ = Dir::IDLE;
        target_ = -1.0f;
        slow_ = false;
        drive_ = Drive();
        phase_ = Phase::REVERSE_PAUSE;
        pendingDir_ = d;
        pendingSlow_ = slow;
        pendingTarget_ = target;
        pauseStart_ = now;
        autoCloseArmed_ = false;
    }

    void stopNow(Phase p)
    {
        dir_ = Dir::IDLE;
        pendingDir_ = Dir::IDLE;
        target_ = pendingTarget_ = -1.0f;
        slow_ = pendingSlow_ = false;
        drive_ = Drive();
        phase_ = p;
        autoCloseArmed_ = false;
    }

    Drive finish(uint32_t now)
    {
        stopNow(Phase::IDLE);
        armAutoClose(now);
        return drive_;
    }

    void armAutoClose(uint32_t now)
    {
        autoCloseArmed_ = autoCloseAllowed() && fault_ == Fault::NONE && phase_ == Phase::IDLE && position_ >= 0.99f;
        autoCloseFrom_ = now;
    }

    void runAutoClose(uint32_t now, const Inputs &in)
    {
        if (!autoCloseArmed_)
            return;
        if (!autoCloseAllowed() || fault_ != Fault::NONE || position_ < 0.95f)
        {
            autoCloseArmed_ = false;
            return;
        }
        if (settings.photocell && in.photoBlocked)
        {
            // Someone in the way: count again from when they leave, at least 3 s.
            autoCloseFrom_ = now;
            return;
        }
        if (now - autoCloseFrom_ >= settings.autoCloseMs)
        {
            autoCloseArmed_ = false;
            close(now, in);
        }
    }

    /** True when it stopped or reversed the motor. */
    bool checkCurrent(uint32_t now, uint32_t elapsed, bool opening, const Inputs &in)
    {
        if (!settings.hasCurrentSense || sensorFault_)
            return false;
        const float v = opening ? in.currentOpenV : in.currentCloseV;
        // Saturated: a stall or a short, whatever anti-crush says.
        if (elapsed > kSaturationBlankMs && v >= kSaturatedV)
        {
            if (!sat_)
            {
                sat_ = true;
                satSince_ = now;
            }
            if (now - satSince_ >= kOverHoldMs)
            {
                stopNow(Phase::LOCKED);
                fault_ = Fault::OVERCURRENT;
                return true;
            }
        }
        else
            sat_ = false;

        if (!settings.antiCrush || elapsed <= settings.inrushBlankMs)
        {
            over_ = false;
            return false;
        }
        const float limit = opening ? settings.limitOpenV : settings.limitCloseV;
        if (v > limit)
        {
            if (!over_)
            {
                over_ = true;
                overSince_ = now;
            }
            if (now - overSince_ >= kOverHoldMs)
            {
                if (slow_)
                {
                    stopNow(Phase::LOCKED);
                    fault_ = Fault::OBSTACLE_ON_REVERSE;
                }
                else
                {
                    fault_ = Fault::OBSTACLE;
                    reverse(opening ? Dir::CLOSING : Dir::OPENING, now, true, -1.0f);
                }
                over_ = false;
                return true;
            }
        }
        else
            over_ = false;
        return false;
    }

    void watchSensor(uint32_t now, const Inputs &in)
    {
        if (!settings.hasCurrentSense)
        {
            sensorFault_ = false;
            return;
        }
        if (dir_ != Dir::IDLE)
        {
            idleSat_ = false;
            return;
        }
        // Motor off: both sides should read close to zero.
        const bool satNow = in.currentOpenV >= kSaturatedV || in.currentCloseV >= kSaturatedV;
        if (!satNow)
        {
            idleSat_ = false;
            if (sensorFault_)
            {
                sensorFault_ = false;
                if (fault_ == Fault::CURRENT_SENSOR)
                    fault_ = Fault::NONE;
            }
            return;
        }
        if (!idleSat_)
        {
            idleSat_ = true;
            idleSatSince_ = now;
        }
        if (!sensorFault_ && now - idleSatSince_ >= kSensorFaultMs)
        {
            sensorFault_ = true;
            if (fault_ == Fault::NONE)
                fault_ = Fault::CURRENT_SENSOR;
            autoCloseArmed_ = false;
        }
    }
};

/** Short labels for the panel, MQTT and the device log (pt-PT). */
inline const char *phaseLabel(Phase p)
{
    switch (p)
    {
    case Phase::SOFT_START: return "Arranque suave";
    case Phase::FULL_SPEED: return "Velocidade máxima";
    case Phase::SOFT_DECEL: return "Desaceleração";
    case Phase::REVERSE_PAUSE: return "Pausa de inversão";
    case Phase::REVERSE_SLOW: return "Recuo lento";
    case Phase::LOCKED: return "Bloqueado";
    case Phase::IDLE:
    default: return "Parado";
    }
}

inline const char *faultCode(Fault f)
{
    switch (f)
    {
    case Fault::OBSTACLE: return "obstacle";
    case Fault::OBSTACLE_ON_REVERSE: return "obstacle_reverse";
    case Fault::OVERCURRENT: return "overcurrent";
    case Fault::ENDSTOP_TIMEOUT: return "endstop_timeout";
    case Fault::ENDSTOPS_BOTH: return "endstops_both";
    case Fault::WRONG_DIRECTION: return "wrong_direction";
    case Fault::CURRENT_SENSOR: return "current_sensor";
    case Fault::NONE:
    default: return "";
    }
}
} // namespace motorlogic
