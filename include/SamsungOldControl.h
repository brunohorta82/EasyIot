#pragma once
/*
 * Commands for the older Samsung F1/F2 protocol ("non-NASA"). Pure: no Arduino,
 * tested on the host. Frame layout follows the MIT licensed
 * esphome_samsung_hvac_bus project (originally by lanwin).
 *
 * The outdoor unit rules this bus. A controller (0xD0) registers after the
 * outdoor unit's invitation (0xD1 to 0xAD) and from then on is given the turn
 * (0xC6) about once a second; a command goes out only on that turn. Too many
 * registrations are known to block outdoor units until they are powered off, so
 * the board registers only when somebody gave a command, at most once every ten
 * seconds, and after three without an answer it stays quiet for five minutes.
 */
#include "SamsungOldBus.h"

namespace samsungold
{
constexpr uint8_t kController = 0xD0;
constexpr uint8_t kEveryone = 0xAD;
constexpr uint8_t kCommandInvite = 0xD1; // from the outdoor unit; also registers a controller
constexpr uint8_t kCommandTurn = 0xC6;
constexpr uint8_t kCommandSet = 0xB0;
constexpr uint8_t kCommandAck = 0x54;
constexpr uint8_t kCommandOutdoorState = 0xF0;

constexpr uint32_t kRegisterEveryMs = 10000;
constexpr uint8_t kMaxRegisters = 3;
constexpr uint32_t kLockoutMs = 300000;
constexpr uint32_t kInviteDelayMs = 30;  // leaves the first place to a real controller
constexpr uint32_t kInviteShortMs = 12;  // on a line that never stays quiet that long
constexpr uint32_t kInvitePatienceMs = 5000;
constexpr uint32_t kInviteWindowMs = 80;
constexpr uint32_t kTurnMs = 50;         // a turn older than this is no longer ours
constexpr uint32_t kTurnFreshMs = 5000;  // still registered while turns keep coming
constexpr uint32_t kResendMs = 4500;
constexpr uint8_t kMaxSends = 3;
constexpr uint32_t kGiveUpMs = 60000;    // waking it, three registrations and the answer
constexpr uint32_t kAsleepMs = 3000;     // awake, somebody speaks several times a second
constexpr uint32_t kSettleMs = 5000;     // the unit's own state lags behind an answer
constexpr size_t kMaxUnits = 8;

/** Everything a command carries: the protocol has no way to change one thing only. */
struct Desired
{
  bool on = false;
  uint8_t mode = 0; // NASA's numbers: auto, cool, dry, fan, heat
  uint8_t fan = 0;  // NASA's numbers: auto, low, medium, high, turbo
  uint8_t target = 21;
  uint8_t room = 0;
  uint8_t swing = 0; // 0 still, 1 up and down, 2 side to side, 3 both
};

/** What somebody asked for; -1 leaves it as it is. */
struct Change
{
  int on = -1;
  int mode = -1;
  int fan = -1;
  int target = -1;
  int swing = -1;
};

inline void seal(uint8_t (&out)[kFrame])
{
  out[0] = kStart;
  out[12] = 0;
  for (size_t i = 1; i <= 11; i++)
    out[12] ^= out[i];
  out[13] = kEnd;
}

inline void buildRegister(uint8_t (&out)[kFrame])
{
  memset(out, 0, kFrame);
  out[1] = kController;
  out[2] = kOutdoor;
  out[3] = kCommandInvite;
  out[4] = 0xD2; // a controller
  seal(out);
}

inline void buildSet(uint8_t (&out)[kFrame], uint8_t unit, const Desired &d)
{
  static const uint8_t fans[] = {0x00, 0x40, 0x80, 0xA0, 0xE0};
  static const uint8_t swings[] = {0x1F, 0x1A, 0x1B, 0x1C};
  memset(out, 0, kFrame);
  out[1] = kController;
  out[2] = unit;
  out[3] = kCommandSet;
  out[4] = swings[d.swing & 3];
  out[5] = d.room;
  out[6] = static_cast<uint8_t>((d.target & 0x1F) | fans[d.fan <= 4 ? d.fan : 0]);
  out[7] = d.mode;
  out[8] = d.on ? 0xF4 : 0xC4; // the remote control keeps working
  out[9] = 0x21;
  seal(out);
}

class Controller
{
public:
  enum class Refusal : uint8_t { NONE, UNKNOWN_UNIT, BAD_VALUE, OUTDOOR_ERROR, NO_ANSWER };

  /** Adds to what is already waiting for that unit. */
  Refusal request(uint8_t unit, const Change &c, uint32_t now)
  {
    if (c.mode > 4 || c.fan > 4 || c.swing > 3 || (c.target != -1 && (c.target < 16 || c.target > 30)) ||
        (c.on < 0 && c.mode < 0 && c.fan < 0 && c.target < 0 && c.swing < 0))
      return Refusal::BAD_VALUE;
    if (unit >= kMaxUnits || !units_[unit].heard)
      return Refusal::UNKNOWN_UNIT;
    if (error_)
      return Refusal::OUTDOOR_ERROR;
    if (locked(now))
      return Refusal::NO_ANSWER;
    Unit &u = units_[unit];
    if (!u.waiting)
      u.wanted = u.settled && now - u.settledMs < kSettleMs ? u.wanted : fromState(u.state);
    if (c.on >= 0)
      u.wanted.on = c.on != 0;
    if (c.mode >= 0)
      u.wanted.mode = static_cast<uint8_t>(c.mode);
    if (c.fan >= 0)
      u.wanted.fan = static_cast<uint8_t>(c.fan);
    if (c.target >= 0)
      u.wanted.target = static_cast<uint8_t>(c.target);
    if (c.swing >= 0)
      u.wanted.swing = static_cast<uint8_t>(c.swing);
    u.wanted.room = roomByte(u.state);
    u.waiting = true;
    u.settled = false;
    u.sent = false;
    u.sends = 0;
    u.sinceMs = now;
    return Refusal::NONE;
  }

  /** What a unit was last seen doing, kept from before the board restarted: it may be asleep. */
  void remember(uint8_t unit, const State &s)
  {
    if (unit >= kMaxUnits || units_[unit].heard)
      return;
    units_[unit].state = s;
    units_[unit].heard = true;
  }

  bool last(uint8_t unit, State &out) const
  {
    if (unit >= kMaxUnits || !units_[unit].heard)
      return false;
    out = units_[unit].state;
    return true;
  }

  /** Some minutes after they are turned off, single splits stop talking altogether. */
  bool asleep(uint32_t now) const { return static_cast<int32_t>(now - heardMs_) >= static_cast<int32_t>(kAsleepMs); }

  /** Wakes a sleeping line once, only to hear what it says: one registration, never repeated. */
  void lookIn() { look_ = true; }

  /** Before every byte: whoever speaks takes the word, and a turn or an invitation is over. */
  void lineBusy() { turn_ = invite_ = false; }

  void heard(const Frame &f, uint32_t now)
  {
    if (asleep(now))
      registers_ = 0; // it has just woken up: the registrations that woke it do not count
    heardMs_ = now;
    State s;
    if (state(f, s) && f.source < kMaxUnits)
    {
      Unit &u = units_[f.source];
      if (s.target == kNoTemp && u.heard)
        s.target = u.state.target;
      // Nor its fan and louvers: turned on again, it goes back to what it had.
      if (!s.on && u.heard && nasaSwing(s.swing) < 0)
      {
        s.fan = u.state.fan;
        s.swing = u.state.swing;
      }
      u.state = s;
      u.heard = true;
      if (u.waiting && u.sent && reached(u.wanted, s))
        done(u, now);
      return;
    }
    if (f.source == kOutdoor && f.command == kCommandOutdoorState)
    {
      error_ = static_cast<uint16_t>((f.data[6] << 8) | f.data[7]);
      if (error_)
        for (Unit &u : units_)
          drop(u);
      return;
    }
    if (f.source == kOutdoor && f.destination == kController && f.command == kCommandTurn)
    {
      if (f.data[0] != 1)
        return;
      turns_++;
      turn_ = true;
      turnMs_ = now;
      turnSeen_ = true;
      registers_ = 0;
      return;
    }
    if (f.source == kOutdoor && f.destination == kEveryone && f.command == kCommandInvite && (f.data[0] & 1))
    {
      invites_++;
      invite_ = true;
      inviteMs_ = now;
      return;
    }
    if (f.command == kCommandAck && f.destination == kController && f.source < kMaxUnits)
    {
      Unit &u = units_[f.source];
      uint8_t frame[kFrame];
      buildSet(frame, f.source, u.wanted);
      // An answer repeats the command: one for an earlier command settles nothing.
      if (u.waiting && u.sent && memcmp(frame + 4, f.data, kData) == 0)
        done(u, now);
    }
  }

  /** True when `out` is to be sent now. The caller has already taken in everything that had arrived. */
  bool poll(uint32_t now, uint8_t (&out)[kFrame])
  {
    bool waiting = false;
    uint32_t longest = 0;
    for (Unit &u : units_)
    {
      // Asked from another task, a request can be newer than this `now`: it has waited nothing.
      const int32_t age = static_cast<int32_t>(now - u.sinceMs);
      const uint32_t waited = age < 0 ? 0 : static_cast<uint32_t>(age);
      if (u.waiting && waited >= kGiveUpMs)
        drop(u);
      waiting = waiting || u.waiting;
      if (u.waiting && waited > longest)
        longest = waited;
    }
    const bool turn = turn_ && now - turnMs_ <= kTurnMs;
    turn_ = false;
    const bool look = look_;
    look_ = false;
    if (!waiting)
    {
      if (!look || !asleep(now) || locked(now) || (registered_ && now - registerMs_ < kRegisterEveryMs))
        return false;
      const uint8_t tries = registers_;
      registration(out, now);
      registers_ = tries; // a command that comes next still has its three
      return true;
    }
    if (turn)
    {
      for (size_t i = 0; i < kMaxUnits; i++)
      {
        Unit &u = units_[i];
        if (!u.waiting || (u.sent && now - u.sentMs < kResendMs))
          continue;
        if (u.sends >= kMaxSends)
        {
          drop(u);
          continue;
        }
        buildSet(out, static_cast<uint8_t>(i), u.wanted);
        u.sent = true;
        u.sentMs = now;
        u.sends++;
        sent_++;
        return true;
      }
      return false;
    }
    if (turnSeen_ && now - turnMs_ < kTurnFreshMs)
      return false; // registered: the next turn is on its way
    if (registered_ && now - registerMs_ < kRegisterEveryMs)
      return false;
    if (registers_ >= kMaxRegisters)
    {
      registers_ = 0;
      locked_ = true;
      lockedMs_ = now;
      for (Unit &u : units_)
        drop(u);
      return false;
    }
    // Asleep, nobody invites or gives turns: a registration on the silent line wakes it up.
    if (asleep(now))
      return registration(out, now);
    // Right after the invitation, when nobody else took the word.
    const uint32_t delay = longest < kInvitePatienceMs ? kInviteDelayMs : kInviteShortMs;
    if (!invite_ || now - inviteMs_ < delay || now - inviteMs_ > kInviteWindowMs)
      return false;
    return registration(out, now);
  }

  bool locked(uint32_t now)
  {
    if (locked_ && now - lockedMs_ >= kLockoutMs)
      locked_ = false;
    return locked_;
  }
  uint16_t error() const { return error_; }
  uint32_t invites() const { return invites_; }
  uint32_t registrations() const { return registrations_; }
  uint32_t turns() const { return turns_; }
  uint32_t sent() const { return sent_; }
  uint32_t acked() const { return acked_; }
  uint32_t failed() const { return failed_; }
  bool pending() const
  {
    for (const Unit &u : units_)
      if (u.waiting)
        return true;
    return false;
  }

private:
  struct Unit
  {
    bool heard = false;
    State state;
    Desired wanted;
    bool waiting = false;
    bool sent = false;
    bool settled = false;
    uint8_t sends = 0;
    uint32_t sinceMs = 0;
    uint32_t sentMs = 0;
    uint32_t settledMs = 0;
  };

  bool registration(uint8_t (&out)[kFrame], uint32_t now)
  {
    invite_ = false;
    buildRegister(out);
    registered_ = true;
    registerMs_ = now;
    registers_++;
    registrations_++;
    return true;
  }

  static uint8_t roomByte(const State &s) { return static_cast<uint8_t>(s.room < 0 ? 0 : s.room); }

  static Desired fromState(const State &s)
  {
    Desired d;
    d.on = s.on;
    const int mode = nasaMode(s.mode), fan = nasaFan(s.fan);
    d.mode = static_cast<uint8_t>(mode < 0 ? 0 : mode);
    d.fan = static_cast<uint8_t>(fan < 0 ? 0 : fan);
    if (s.target >= 16 && s.target <= 30)
      d.target = static_cast<uint8_t>(s.target);
    const int swing = nasaSwing(s.swing);
    d.swing = static_cast<uint8_t>(swing < 0 ? 0 : swing);
    return d;
  }

  static bool reached(const Desired &d, const State &s)
  {
    if (d.on != s.on)
      return false;
    return !d.on || (nasaMode(s.mode) == d.mode && nasaFan(s.fan) == d.fan && nasaSwing(s.swing) == d.swing && s.target == d.target);
  }

  void done(Unit &u, uint32_t now)
  {
    u.waiting = false;
    u.settled = true;
    u.settledMs = now;
    acked_++;
  }

  void drop(Unit &u)
  {
    if (!u.waiting)
      return;
    u.waiting = false;
    failed_++;
  }

  Unit units_[kMaxUnits];
  uint32_t heardMs_ = 0;
  uint16_t error_ = 0;
  bool look_ = false;
  bool turn_ = false, turnSeen_ = false, invite_ = false, registered_ = false, locked_ = false;
  uint32_t turnMs_ = 0, inviteMs_ = 0, registerMs_ = 0, lockedMs_ = 0;
  uint8_t registers_ = 0;
  uint32_t invites_ = 0, registrations_ = 0, turns_ = 0, sent_ = 0, acked_ = 0, failed_ = 0;
};
} // namespace samsungold
