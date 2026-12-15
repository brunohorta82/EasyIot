// Host test of include/MotorLogic.h (Onofre Motor). Built and run by
// tools/test_motor_logic.py with the host compiler, C++11, -Wall -Wextra -Werror.
#include "MotorLogic.h"

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <string>

using namespace motorlogic;

static int failures = 0;
static int checks = 0;
#define CHECK(cond)                                                              \
    do                                                                           \
    {                                                                            \
        ++checks;                                                                \
        if (!(cond))                                                             \
        {                                                                        \
            ++failures;                                                          \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);           \
        }                                                                        \
    } while (0)

static uint32_t now = 1000;

// Runs the controller for ms, in 20 ms steps, with fixed inputs.
static Drive run(Controller &c, Inputs &in, uint32_t ms)
{
    Drive d;
    for (uint32_t t = 0; t < ms; t += 20)
    {
        now += 20;
        d = c.tick(now, in);
    }
    return d;
}

static Controller fresh(float pos = 0.0f)
{
    Controller c;
    Inputs in;
    in.endClose = pos <= 0.0f;
    in.endOpen = pos >= 1.0f;
    c.begin(pos, Dir::CLOSING, in);
    return c;
}

static void test_open_runs_soft_start_then_full_then_stops_at_endstop()
{
    Controller c = fresh(0.0f);
    Inputs in;
    in.endClose = true;
    CHECK(c.open(now, in) == Result::STARTED);
    Drive d = c.tick(now += 20, in);
    CHECK(d.enable);
    CHECK(d.open > 0.0f && d.open < 0.5f);
    CHECK(d.close == 0.0f);
    CHECK(c.phase() == Phase::SOFT_START);
    in.endClose = false;
    d = run(c, in, 4000);
    CHECK(c.phase() == Phase::FULL_SPEED);
    CHECK(std::fabs(d.open - 1.0f) < 1e-6f);
    in.endOpen = true;
    d = run(c, in, 40);
    CHECK(!d.enable && d.open == 0.0f && d.close == 0.0f);
    CHECK(c.position() == 1.0f);
}

static void test_close_refused_at_closed_endstop_and_open_at_open()
{
    Controller c = fresh(0.0f);
    Inputs in;
    in.endClose = true;
    CHECK(c.close(now, in) == Result::AT_END);
    CHECK(!c.moving());
    Controller o = fresh(1.0f);
    Inputs io;
    io.endOpen = true;
    CHECK(o.open(now, io) == Result::AT_END);
}

static void test_reversal_always_waits_dead_time_with_bridge_off()
{
    Controller c = fresh(0.5f);
    Inputs in;
    c.open(now, in);
    run(c, in, 600);
    CHECK(c.close(now, in) == Result::REVERSING);
    Drive d = c.tick(now += 20, in);
    CHECK(!d.enable && d.open == 0.0f && d.close == 0.0f);
    CHECK(c.phase() == Phase::REVERSE_PAUSE);
    CHECK(std::string(c.haState()) == "closing");
    d = run(c, in, 300);
    CHECK(!d.enable);
    d = run(c, in, 300);
    CHECK(d.enable && d.close > 0.0f && d.open == 0.0f);
    CHECK(c.dir() == Dir::CLOSING);
}

static void test_photocell_blocks_closing_and_reopens_while_closing()
{
    Controller c = fresh(1.0f);
    c.settings.photocell = true;
    Inputs in;
    in.endOpen = true;
    in.photoBlocked = true;
    CHECK(c.close(now, in) == Result::PHOTOCELL);
    in.photoBlocked = false;
    CHECK(c.close(now, in) == Result::STARTED);
    in.endOpen = false;
    run(c, in, 2000);
    in.photoBlocked = true;
    Drive d = run(c, in, 20);
    CHECK(!d.enable);
    CHECK(c.phase() == Phase::REVERSE_PAUSE);
    CHECK(c.photocellReopened());
    in.photoBlocked = false;
    d = run(c, in, 600);
    CHECK(c.dir() == Dir::OPENING);
    CHECK(d.open > 0.0f);
}

static void test_anticrush_backs_off_slowly_then_locks_on_second_hit()
{
    Controller c = fresh(1.0f);
    Inputs in;
    in.endOpen = true;
    c.close(now, in);
    in.endOpen = false;
    run(c, in, 2000);
    // Over the limit for less than the hold time: ignored.
    in.currentCloseV = 2.9f;
    run(c, in, 60);
    in.currentCloseV = 1.0f;
    run(c, in, 20);
    CHECK(c.dir() == Dir::CLOSING);
    // Held: obstacle, pause, then slow reversal.
    in.currentCloseV = 2.9f;
    Drive d = run(c, in, 140);
    CHECK(c.fault() == Fault::OBSTACLE);
    CHECK(!d.enable);
    in.currentCloseV = 0.5f;
    d = run(c, in, 600);
    CHECK(c.dir() == Dir::OPENING);
    CHECK(c.phase() == Phase::REVERSE_SLOW);
    CHECK(std::fabs(d.open - kSlowDuty) < 1e-6f);
    // Blocked again while backing off: locked.
    run(c, in, 1600);
    in.currentOpenV = 3.0f;
    d = run(c, in, 140);
    CHECK(!d.enable);
    CHECK(c.phase() == Phase::LOCKED);
    CHECK(c.fault() == Fault::OBSTACLE_ON_REVERSE);
    // A user command unlocks.
    in.currentOpenV = 0.2f;
    CHECK(c.close(now, in) == Result::STARTED);
    CHECK(c.fault() == Fault::NONE);
}

static void test_inrush_is_ignored_by_anticrush()
{
    Controller c = fresh(0.0f);
    Inputs in;
    c.open(now, in);
    in.currentOpenV = 2.95f; // above the limit, below saturation
    run(c, in, 1400);
    CHECK(c.dir() == Dir::OPENING);
    CHECK(c.fault() == Fault::NONE);
    run(c, in, 300);
    CHECK(c.fault() == Fault::OBSTACLE);
}

static void test_saturated_current_is_an_overcurrent_even_without_anticrush()
{
    Controller c = fresh(0.0f);
    c.settings.antiCrush = false;
    Inputs in;
    c.open(now, in);
    run(c, in, 400);
    in.currentOpenV = 3.25f;
    Drive d = run(c, in, 140);
    CHECK(!d.enable);
    CHECK(c.fault() == Fault::OVERCURRENT);
    CHECK(c.phase() == Phase::LOCKED);
}

static void test_saturated_sense_with_motor_off_is_a_sensor_fault_and_blocks_autoclose()
{
    Controller c = fresh(0.0f);
    c.settings.autoClose = true;
    Inputs in;
    in.endClose = true;
    in.currentOpenV = 3.3f; // IS pin floating
    run(c, in, 1200);
    CHECK(c.sensorFault());
    CHECK(c.fault() == Fault::CURRENT_SENSOR);
    CHECK(!c.autoCloseAllowed());
    // Manual moves still work, without current protection.
    CHECK(c.open(now, in) == Result::STARTED);
    in.endClose = false;
    Drive d = run(c, in, 1000);
    CHECK(d.enable);
    in.endOpen = true;
    run(c, in, 40);
    CHECK(!c.autoCloseArmed());
}

static void test_timeout_with_endstops_is_a_fault_without_snapping()
{
    Controller c = fresh(0.0f);
    c.settings.openMs = 5000;
    Inputs in;
    c.open(now, in);
    run(c, in, 5000 + 4000 + 200);
    CHECK(!c.moving());
    CHECK(c.fault() == Fault::ENDSTOP_TIMEOUT);
    CHECK(c.position() < 1.0f);
    CHECK(std::string(c.haState()) == "stopped");
}

static void test_timeout_without_endstops_means_arrived()
{
    Controller c = fresh(0.0f);
    c.settings.openMs = 5000;
    c.settings.hasEndstops = false;
    Inputs in;
    c.open(now, in);
    run(c, in, 9300);
    CHECK(!c.moving());
    CHECK(c.fault() == Fault::NONE);
    CHECK(c.position() == 1.0f);
    CHECK(std::string(c.haState()) == "open");
}

static void test_both_endstops_is_wiring_fault()
{
    Controller c = fresh(0.5f);
    Inputs in;
    c.open(now, in);
    run(c, in, 200);
    in.endOpen = in.endClose = true;
    Drive d = run(c, in, 20);
    CHECK(!d.enable);
    CHECK(c.fault() == Fault::ENDSTOPS_BOTH);
    CHECK(c.open(now, in) == Result::WIRING);
}

static void test_opposite_endstop_means_wrong_direction()
{
    Controller c = fresh(0.5f);
    Inputs in;
    c.open(now, in);
    run(c, in, 300);
    in.endClose = true; // the closed end-stop closes while "opening"
    Drive d = run(c, in, 20);
    CHECK(!d.enable);
    CHECK(c.fault() == Fault::WRONG_DIRECTION);
    CHECK(c.phase() == Phase::LOCKED);
}

static void test_autoclose_needs_safety_device_and_waits_for_photocell()
{
    Controller c = fresh(0.0f);
    c.settings.autoClose = true;
    c.settings.autoCloseMs = 10000;
    c.settings.hasCurrentSense = false; // no anti-crush possible
    CHECK(!c.autoCloseAllowed());
    c.settings.photocell = true;
    CHECK(c.autoCloseAllowed());
    Inputs in;
    in.endClose = true;
    c.open(now, in);
    in.endClose = false;
    run(c, in, 1000);
    in.endOpen = true;
    run(c, in, 40);
    CHECK(c.autoCloseArmed());
    run(c, in, 6000);
    in.photoBlocked = true; // someone walks through: the count restarts
    run(c, in, 3000);
    in.photoBlocked = false;
    run(c, in, 6000);
    CHECK(!c.moving());
    run(c, in, 4200);
    CHECK(c.dir() == Dir::CLOSING);
}

static void test_no_autoclose_after_obstacle()
{
    Controller c = fresh(1.0f);
    c.settings.autoClose = true;
    c.settings.autoCloseMs = 2000;
    Inputs in;
    in.endOpen = true;
    c.close(now, in);
    in.endOpen = false;
    run(c, in, 2000);
    in.currentCloseV = 2.9f;
    run(c, in, 140);
    in.currentCloseV = 0.3f;
    run(c, in, 600);
    CHECK(c.dir() == Dir::OPENING);
    in.endOpen = true;
    run(c, in, 40);
    CHECK(c.fault() == Fault::OBSTACLE);
    CHECK(!c.autoCloseArmed());
    run(c, in, 5000);
    CHECK(!c.moving());
}

static void test_go_to_position_and_pulse()
{
    Controller c = fresh(0.0f);
    Inputs in;
    in.endClose = true;
    CHECK(c.goTo(now, in, 0.5f) == Result::STARTED);
    in.endClose = false;
    run(c, in, 20000);
    CHECK(!c.moving());
    CHECK(std::fabs(c.position() - 0.5f) < 1e-6f);
    // Pulse after an opening: closes. Pulse while moving: stops.
    CHECK(c.pulse(now, in) == Result::STARTED);
    CHECK(c.dir() == Dir::CLOSING);
    run(c, in, 200);
    CHECK(c.pulse(now, in) == Result::STOPPED);
    CHECK(!c.moving());
}

static void test_begin_trusts_endstops_over_saved_position()
{
    Controller c;
    Inputs in;
    in.endOpen = true;
    c.begin(0.2f, Dir::CLOSING, in);
    CHECK(c.position() == 1.0f);
    CHECK(c.lastDir() == Dir::OPENING);
}

int main()
{
    test_open_runs_soft_start_then_full_then_stops_at_endstop();
    test_close_refused_at_closed_endstop_and_open_at_open();
    test_reversal_always_waits_dead_time_with_bridge_off();
    test_photocell_blocks_closing_and_reopens_while_closing();
    test_anticrush_backs_off_slowly_then_locks_on_second_hit();
    test_inrush_is_ignored_by_anticrush();
    test_saturated_current_is_an_overcurrent_even_without_anticrush();
    test_saturated_sense_with_motor_off_is_a_sensor_fault_and_blocks_autoclose();
    test_timeout_with_endstops_is_a_fault_without_snapping();
    test_timeout_without_endstops_means_arrived();
    test_both_endstops_is_wiring_fault();
    test_opposite_endstop_means_wrong_direction();
    test_autoclose_needs_safety_device_and_waits_for_photocell();
    test_no_autoclose_after_obstacle();
    test_go_to_position_and_pulse();
    test_begin_trusts_endstops_over_saved_position();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
