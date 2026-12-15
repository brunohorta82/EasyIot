#pragma once
// Arduino side of HeatingSchedule.h, shared by the boiler and the thermostat:
// the contract of BRIEF §13.11 (state fields, /set keys, /schedule, HEAT_SYNC)
// and the copy kept in /boiler.json and /thermostat.json.
//
//   state   mode, sp (target in force, null in off), spMan, spAway, spFrost,
//           awayUntil, owner ("thermostat"|"boiler"), ov {sp,until} | null,
//           cur {sp,until} | null, next {sp,at} | null, schRev, schPeerRev,
//           schSyncAgoSec, clockOk, now, schErr ("" | "save" | "apply" |
//           "clock"), spBasis ("room" | "water"), modes, schAvail, schWhy, lim.
//           ov.src: "panel" | "lcd" | "peer". The boiler adds spManW, spAwayW,
//           spFrostW (water, 1 °C); in water, sp is the water target.
//   /set    mode, spMan, spAway, awayUntil, spFrost, ov (°C until the next
//           period, null = back to the schedule), owner; the boiler also
//           spManW, spAwayW, spFrostW. Edits on the follower: 403
//           {"owner":...} ("ov": null is allowed: it clears an LCD change).
//           Malformed: 400. auto where there is no schedule (a boiler without a
//           thermostat): 422.
//   /schedule  GET {"rev","step":15,"days":[[[start,tenths],...] x7]}; POST
//           {"baseRev","days"} -> 200 {"rev","applied":false} | 409 {"rev"} |
//           422 {"error"} | 403 {"owner"}.
#include "HeatingSchedule.h"
#include "EspNowBoilerLink.h"
#include <ArduinoJson.h>

namespace heating
{
// Limits of one basis, tenths of °C, published as "lim" {man,away,frost: [lo,hi,step]}.
struct Ranges
{
  int16_t manLo, manHi, awayLo, awayHi, frostLo, frostHi, step;
};
// Room targets (with a thermostat): 0.5 °C.
constexpr Ranges kRoomRanges{kSchedMin, kSchedMax, kAwayMin, kAwayMax, kFrostMin, kFrostMax, kStepTenths};
// Water targets (a boiler without a thermostat, on its own probe), 1 °C. Manual
// is spHeater's real 40–60. Away 20–60 and frost 5–20 are the Designer's
// proposal, not yet confirmed by Bruno: change them here.
constexpr int16_t kWaterAwayDefault = 300;
constexpr int16_t kWaterFrostDefault = 100;
constexpr Ranges kWaterRanges{400, 600, 200, 600, 50, 200, 10};

struct Clock
{
  bool ok;
  int day;      // Monday first, -1 without a clock
  int minute;   // -1 without a clock
  uint32_t now; // Unix s, 0 without a clock
};
Clock nowClock();

// One side of the thermostat/boiler pair.
struct Link
{
  Schedule s;
  uint8_t self = kHeatOwnerThermostat;
  uint8_t owner = kHeatOwnerThermostat; // decided: the thermostat by default
  uint16_t seq = 0;
  uint16_t peerSeq = 0;     // last seq the peer acknowledged
  uint16_t peerRev = 0;     // schedule rev the peer holds
  uint16_t sentRev = 0;     // rev carried by the seq last sent
  unsigned long peerAckMs = 0;
  unsigned long lastTxMs = 0;
  unsigned long pendingSinceMs = 0;
  int16_t remoteSp = -2;    // follower: target the owner last sent (-1 off, -2 none)
  bool saveFailed = false;
  bool owns(bool peerPresent) const { return owner == self || !peerPresent; }
  void changed(unsigned long nowMs)
  {
    seq++;
    if (peerSeq != seq && pendingSinceMs == 0)
      pendingSinceMs = nowMs ? nowMs : 1;
    lastTxMs = 0; // send at once
  }
};

// HTTP check of a /set body: 0 ok, 400 malformed, 403 edit on the follower,
// 422 auto with no schedule available.
int checkCommand(JsonVariantConst cmd, const Ranges &rg, bool owner, bool scheduleAvailable);

// Applies the mode/room-target keys (spMan, spAway, spFrost: room limits). True
// when something to save changed; ovRefused when an override could not apply
// (not auto, no clock, no periods). The water keys are the boiler's own.
bool applyCommand(JsonVariantConst cmd, Link &L, int16_t &spMan, bool scheduleAvailable, const Clock &c,
                  bool &ovRefused);
// A water key ("spManW"...): true and the clamped tenths when present.
bool waterKey(JsonVariantConst cmd, const char *key, int16_t lo, int16_t hi, int16_t &inOut);

// "days" of POST /schedule. False with a pt-PT reason for the 422.
bool parseDays(JsonVariantConst days, Day out[7], char *err, size_t errLen);
void scheduleJson(const Schedule &s, JsonVariant root);

// eff is in the basis' unit (water: whole °C). schWhy: "" or "no_thermostat".
void stateJson(JsonVariant root, const Link &L, const Target &eff, int16_t spMan, bool water,
               bool peerPresent, const Clock &c, unsigned long nowMs);

void packSync(const Link &L, int16_t spMan, const Target &eff, EspNowHeatSync &out);
// Applies a HEAT_SYNC from the peer. True when it was valid (acknowledge it).
// When the peer hands ownership to this side, this side takes it with the data.
bool acceptSync(Link &L, const EspNowHeatSync &pkt, int16_t &spMan, unsigned long nowMs);

// Unix time of local 00:00 on the day of t (the return date of away).
uint32_t localMidnight(uint32_t t);

void saveTo(const Link &L, JsonDocument &doc);
void loadFrom(JsonVariantConst doc, Link &L);

inline float toC(int16_t tenths) { return tenths / 10.0f; }
} // namespace heating
