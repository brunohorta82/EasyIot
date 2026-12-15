#if defined(ESP32) && defined(BOILER_SUPPORT)
#include "HeatingScheduleJson.h"
#include "DeviceClock.h"
#include <math.h>
#include <stdio.h>
#include <time.h>

namespace heating
{
namespace
{
bool isNumber(JsonVariantConst v) { return v.is<float>() || v.is<long>(); }

bool hasKey(JsonVariantConst v, const char *key)
{
  JsonObjectConst o = v.as<JsonObjectConst>();
  if (o.isNull())
    return false;
  for (JsonPairConst kv : o)
    if (strcmp(kv.key().c_str(), key) == 0)
      return true;
  return false;
}

const char *const kEditKeys[] = {"mode", "spMan", "spAway", "spFrost", "awayUntil", "ov", "spManW", "spAwayW", "spFrostW"};

const char *ownerName(uint8_t o) { return o == kHeatOwnerBoiler ? "boiler" : "thermostat"; }

bool parseOwner(const char *s, uint8_t &out)
{
  if (s == nullptr)
    return false;
  if (strcmp(s, "thermostat") == 0 || strcmp(s, "term") == 0)
    out = kHeatOwnerThermostat;
  else if (strcmp(s, "boiler") == 0 || strcmp(s, "cald") == 0)
    out = kHeatOwnerBoiler;
  else
    return false;
  return true;
}

void spOrNull(JsonVariant v, bool heat, int16_t tenths)
{
  if (heat)
    v.set(toC(tenths));
  else
    v.set(nullptr);
}
} // namespace

Clock nowClock()
{
  Clock c;
  c.ok = clockSynced();
  c.day = c.ok ? dayIndex(clockWeekday()) : -1;
  c.minute = c.ok ? clockMinuteOfDay() : -1;
  c.now = c.ok ? (uint32_t)time(nullptr) : 0;
  return c;
}

uint32_t localMidnight(uint32_t t)
{
  if (t == 0)
    return 0;
  time_t tt = (time_t)t;
  struct tm lt;
  localtime_r(&tt, &lt);
  lt.tm_hour = 0;
  lt.tm_min = 0;
  lt.tm_sec = 0;
  lt.tm_isdst = -1;
  const time_t m = mktime(&lt);
  return m > 0 ? (uint32_t)m : t;
}

int checkCommand(JsonVariantConst cmd, const Ranges &rg, bool owner, bool scheduleAvailable)
{
  (void)rg;
  bool edit = false;
  for (const char *k : kEditKeys)
    if (hasKey(cmd, k) && !(strcmp(k, "ov") == 0 && cmd[k].isNull())) // "ov": null clears an LCD change
      edit = true;
  if (!cmd["mode"].isNull())
  {
    Mode m;
    if (!cmd["mode"].is<const char *>() || !parseMode(cmd["mode"].as<const char *>(), m))
      return 400;
    if (m == Mode::Auto && !scheduleAvailable)
      return 422;
  }
  for (const char *k : {"spMan", "spAway", "spFrost", "spManW", "spAwayW", "spFrostW"})
    if (!cmd[k].isNull() && !isNumber(cmd[k]))
      return 400;
  if (!cmd["awayUntil"].isNull() && (!cmd["awayUntil"].is<long long>() || cmd["awayUntil"].as<long long>() < 0 ||
                                     cmd["awayUntil"].as<long long>() > 0xFFFFFFFFLL))
    return 400;
  if (!cmd["ov"].isNull() && !isNumber(cmd["ov"]))
    return 400;
  if (!cmd["owner"].isNull())
  {
    uint8_t o;
    if (!cmd["owner"].is<const char *>() || !parseOwner(cmd["owner"].as<const char *>(), o))
      return 400;
  }
  if (edit && !owner)
    return 403;
  return 0;
}

bool waterKey(JsonVariantConst cmd, const char *key, int16_t lo, int16_t hi, int16_t &inOut)
{
  if (!isNumber(cmd[key]))
    return false;
  const long whole = lroundf(cmd[key].as<float>());
  const int16_t v = (int16_t)(whole * 10 < lo ? lo : whole * 10 > hi ? hi : whole * 10);
  const bool changed = v != inOut;
  inOut = v;
  return changed;
}

bool applyCommand(JsonVariantConst cmd, Link &L, int16_t &spMan, bool scheduleAvailable, const Clock &c,
                  bool &ovRefused)
{
  const Ranges &rg = kRoomRanges;
  ovRefused = false;
  bool changed = false;
  Schedule &s = L.s;
  if (cmd["owner"].is<const char *>())
  {
    uint8_t o;
    if (parseOwner(cmd["owner"].as<const char *>(), o) && o != L.owner)
    {
      L.owner = o;
      changed = true;
    }
  }
  Mode m;
  if (cmd["mode"].is<const char *>() && parseMode(cmd["mode"].as<const char *>(), m) &&
      (m != Mode::Auto || scheduleAvailable) && m != s.mode)
  {
    s.setMode(m);
    changed = true;
  }
  if (isNumber(cmd["spMan"]))
  {
    const int16_t v = toTenths(cmd["spMan"].as<float>(), rg.manLo, rg.manHi, spMan);
    changed |= v != spMan;
    spMan = v;
  }
  if (isNumber(cmd["spAway"]))
  {
    const int16_t v = toTenths(cmd["spAway"].as<float>(), rg.awayLo, rg.awayHi, s.spAway);
    changed |= v != s.spAway;
    s.spAway = v;
  }
  if (isNumber(cmd["spFrost"]))
  {
    const int16_t v = toTenths(cmd["spFrost"].as<float>(), kFrostMin, kFrostMax, s.spFrost);
    changed |= v != s.spFrost;
    s.spFrost = v;
  }
  if (cmd["awayUntil"].is<long long>() && s.mode == Mode::Away)
  {
    const long long v = cmd["awayUntil"].as<long long>();
    if (v >= 0 && v <= 0xFFFFFFFFLL)
    {
      const uint32_t u = localMidnight((uint32_t)v);
      changed |= u != s.awayUntil;
      s.awayUntil = u;
    }
  }
  if (hasKey(cmd, "ov"))
  {
    const bool had = s.ov;
    const int16_t was = s.ovTenths;
    if (cmd["ov"].isNull())
      s.clearOverride();
    else if (!isNumber(cmd["ov"]) ||
             !s.setOverride(toTenths(cmd["ov"].as<float>(), kSchedMin, kSchedMax, kSchedMin), c.ok, c.day, c.minute))
      ovRefused = true;
    changed |= had != s.ov || was != s.ovTenths;
  }
  if (changed)
    s.tick(c.ok, c.day, c.minute, c.now);
  return changed;
}

bool parseDays(JsonVariantConst days, Day out[7], char *err, size_t errLen)
{
  if (!days.is<JsonArrayConst>() || days.size() != 7)
  {
    snprintf(err, errLen, "o horário tem de ter 7 dias");
    return false;
  }
  uint8_t d = 0;
  for (JsonVariantConst day : days.as<JsonArrayConst>())
  {
    if (!day.is<JsonArrayConst>() || day.size() > kMaxPeriods)
    {
      snprintf(err, errLen, "dia %u: no máximo %u períodos", d + 1, kMaxPeriods);
      return false;
    }
    Day tmp;
    uint8_t n = 0;
    for (JsonVariantConst p : day.as<JsonArrayConst>())
    {
      if (!p.is<JsonArrayConst>() || p.size() != 2 || !p[0].is<long>() || !p[1].is<long>() ||
          p[0].as<long>() < 0 || p[0].as<long>() > 1439 || p[1].as<long>() < -32768 || p[1].as<long>() > 32767)
      {
        snprintf(err, errLen, "dia %u, período %u: formato inválido", d + 1, n + 1);
        return false;
      }
      tmp.p[n].start = (uint16_t)p[0].as<long>();
      tmp.p[n].tenths = (int16_t)p[1].as<long>();
      n++;
    }
    tmp.count = n;
    uint8_t bad = 0;
    const uint8_t why = checkDay(tmp.p, n, &bad);
    if (why)
    {
      snprintf(err, errLen, why == 2 ? "dia %u, período %u: início inválido" : "dia %u, período %u: objetivo inválido",
               d + 1, bad + 1);
      return false;
    }
    out[d++] = tmp;
  }
  return true;
}

void scheduleJson(const Schedule &s, JsonVariant root)
{
  root["rev"] = s.rev;
  root["step"] = kStepMin;
  JsonArray days = root["days"].to<JsonArray>();
  for (const Day &d : s.days)
  {
    JsonArray a = days.add<JsonArray>();
    for (uint8_t i = 0; i < d.count; i++)
    {
      JsonArray p = a.add<JsonArray>();
      p.add(d.p[i].start);
      p.add(d.p[i].tenths);
    }
  }
}

void stateJson(JsonVariant root, const Link &L, const Target &eff, int16_t spMan, bool water,
               bool peerPresent, const Clock &c, unsigned long nowMs)
{
  const Schedule &s = L.s;
  const bool scheduleAvailable = !water;
  const Ranges &rg = water ? kWaterRanges : kRoomRanges;
  root["mode"] = modeName(s.mode);
  spOrNull(root["sp"], eff.heat, eff.tenths);
  root["spSrc"] = sourceName(eff.src);
  root["spMan"] = toC(spMan);
  root["spAway"] = toC(s.spAway);
  root["spFrost"] = toC(s.spFrost);
  root["awayUntil"] = s.awayUntil;
  root["owner"] = ownerName(peerPresent ? L.owner : L.self);
  root["spBasis"] = water ? "water" : "room";
  JsonArray modes = root["modes"].to<JsonArray>();
  for (uint8_t i = 0; i <= 4; i++)
    if (scheduleAvailable || (Mode)i != Mode::Auto)
      modes.add(modeName((Mode)i));
  root["schAvail"] = scheduleAvailable;
  root["schWhy"] = scheduleAvailable ? "" : "no_thermostat";
  JsonObject lim = root["lim"].to<JsonObject>();
  const int16_t los[] = {rg.manLo, rg.awayLo, rg.frostLo}, his[] = {rg.manHi, rg.awayHi, rg.frostHi};
  const char *const names[] = {"man", "away", "frost"};
  for (uint8_t i = 0; i < 3; i++)
  {
    JsonArray a = lim[names[i]].to<JsonArray>();
    a.add(toC(los[i]));
    a.add(toC(his[i]));
    a.add(toC(rg.step));
  }

  // cur / next / ov: only while the schedule runs with a clock.
  uint32_t inMin = 0;
  int16_t nextT = 0;
  const bool haveNext = s.mode == Mode::Auto && c.ok && scheduleAvailable && s.next(c.day, c.minute, inMin, nextT);
  const uint32_t at = haveNext ? (c.now - c.now % 60) + inMin * 60u : 0;
  int16_t curT;
  int32_t key;
  if (haveNext && s.scheduled(c.day, c.minute, curT, key))
  {
    JsonObject cur = root["cur"].to<JsonObject>();
    cur["sp"] = toC(curT);
    cur["until"] = at;
    JsonObject nx = root["next"].to<JsonObject>();
    nx["sp"] = toC(nextT);
    nx["at"] = at;
  }
  else
  {
    root["cur"] = nullptr;
    root["next"] = nullptr;
  }
  if (s.ov && haveNext)
  {
    JsonObject ov = root["ov"].to<JsonObject>();
    ov["sp"] = toC(s.ovTenths);
    ov["until"] = at;
    ov["src"] = ovSrcName(s.ovSrc);
  }
  else
    root["ov"] = nullptr;

  root["schRev"] = s.rev;
  root["schPeerRev"] = L.peerRev;
  if (L.peerAckMs)
    root["schSyncAgoSec"] = (long)((nowMs - L.peerAckMs) / 1000UL);
  else
    root["schSyncAgoSec"] = nullptr;
  root["clockOk"] = c.ok;
  root["now"] = c.now;
  const char *err = "";
  if (L.saveFailed)
    err = "save";
  else if (peerPresent && L.owns(peerPresent) && L.pendingSinceMs && nowMs - L.pendingSinceMs > 10000UL)
    err = "apply";
  else if (s.mode == Mode::Auto && scheduleAvailable && !c.ok && !s.empty())
    err = "clock";
  root["schErr"] = err;
}

void packSync(const Link &L, int16_t spMan, const Target &eff, EspNowHeatSync &out)
{
  memset(&out, 0, sizeof(out));
  out.magic = kEspNowPacketMagic;
  out.version = kEspNowPacketVersion;
  out.msgType = kEspNowMsgHeatSync;
  out.rev = L.s.rev;
  out.seq = L.seq;
  out.owner = L.owner;
  out.mode = (uint8_t)L.s.mode;
  out.spMan = spMan;
  out.spAway = L.s.spAway;
  out.spFrost = L.s.spFrost;
  out.awayUntil = L.s.awayUntil;
  out.ov = L.s.ov ? L.s.ovTenths : -1;
  out.ovSrc = (uint8_t)L.s.ovSrc;
  out.sp = eff.heat ? eff.tenths : -1;
  size_t k = 0;
  for (const Day &d : L.s.days)
  {
    out.sched[k++] = d.count;
    for (uint8_t i = 0; i < d.count; i++)
    {
      out.sched[k++] = (uint8_t)(d.p[i].start / kStepMin);
      out.sched[k++] = (uint8_t)(d.p[i].tenths / kStepTenths);
    }
  }
}

bool acceptSync(Link &L, const EspNowHeatSync &pkt, int16_t &spMan, unsigned long nowMs)
{
  if (pkt.owner > kHeatOwnerBoiler || pkt.mode > 4)
    return false;
  Day days[7];
  size_t k = 0;
  for (uint8_t d = 0; d < 7; d++)
  {
    const uint8_t n = pkt.sched[k++];
    if (n > kMaxPeriods)
      return false;
    days[d].count = n;
    for (uint8_t i = 0; i < n; i++)
    {
      days[d].p[i].start = (uint16_t)(pkt.sched[k++] * kStepMin);
      days[d].p[i].tenths = (int16_t)(pkt.sched[k++] * kStepTenths);
    }
    uint8_t bad;
    if (checkDay(days[d].p, n, &bad))
      return false;
  }
  const bool handover = pkt.owner == L.self && L.owner != L.self;
  if (pkt.owner == L.self && !handover)
    return true; // both claim it: this side already owns; its next send wins
  memcpy(L.s.days, days, sizeof(days));
  L.s.mode = (Mode)pkt.mode;
  L.s.spAway = pkt.spAway;
  L.s.spFrost = pkt.spFrost;
  L.s.awayUntil = pkt.awayUntil;
  L.s.ov = pkt.ov >= 0;
  L.s.ovTenths = pkt.ov;
  // The owner's own panel is the peer's panel from here; an LCD change stays one.
  L.s.ovSrc = pkt.ovSrc == (uint8_t)OvSrc::Lcd ? OvSrc::Lcd : OvSrc::Peer;
  L.s.rev = pkt.rev;
  spMan = pkt.spMan;
  L.owner = pkt.owner;
  L.remoteSp = pkt.sp;
  L.peerRev = pkt.rev;
  L.peerAckMs = nowMs;
  if (handover)
  {
    // Ownership passed to this side, with the data: confirm it with a sync of
    // our own (a new seq), the old owner becomes the follower.
    L.s.ov = false;
    L.remoteSp = -2;
    L.s.rev++;
    L.changed(nowMs);
  }
  return true;
}

void saveTo(const Link &L, JsonDocument &doc)
{
  doc["hm"] = (uint8_t)L.s.mode;
  doc["hA"] = L.s.spAway;
  doc["hF"] = L.s.spFrost;
  doc["hU"] = L.s.awayUntil;
  doc["hO"] = L.owner;
  doc["hV"] = L.s.rev;
  JsonArray days = doc["hS"].to<JsonArray>();
  for (const Day &d : L.s.days)
  {
    JsonArray a = days.add<JsonArray>();
    for (uint8_t i = 0; i < d.count; i++)
    {
      a.add(d.p[i].start);
      a.add(d.p[i].tenths);
    }
  }
}

void loadFrom(JsonVariantConst doc, Link &L)
{
  L.s = Schedule();
  L.s.mode = modeFromIndex(doc["hm"] | 1);
  L.s.spAway = toTenths((doc["hA"] | (int)kAwayDefault) / 10.0f, kAwayMin, 600, kAwayDefault);
  L.s.spFrost = toTenths((doc["hF"] | (int)kFrostDefault) / 10.0f, kFrostMin, kFrostMax, kFrostDefault);
  L.s.awayUntil = L.s.mode == Mode::Away ? (uint32_t)(doc["hU"] | 0UL) : 0;
  L.owner = (doc["hO"] | (int)kHeatOwnerThermostat) == kHeatOwnerBoiler ? kHeatOwnerBoiler : kHeatOwnerThermostat;
  L.s.rev = doc["hV"] | 0;
  JsonArrayConst days = doc["hS"].as<JsonArrayConst>();
  if (days.isNull() || days.size() != 7)
    return;
  uint8_t d = 0;
  for (JsonVariantConst day : days)
  {
    JsonArrayConst flat = day.as<JsonArrayConst>();
    Day tmp;
    if (!flat.isNull() && flat.size() % 2 == 0 && flat.size() / 2 <= kMaxPeriods)
    {
      tmp.count = (uint8_t)(flat.size() / 2);
      for (uint8_t i = 0; i < tmp.count; i++)
      {
        tmp.p[i].start = (uint16_t)(flat[i * 2] | 0);
        tmp.p[i].tenths = (int16_t)(flat[i * 2 + 1] | 0);
      }
      uint8_t bad;
      if (checkDay(tmp.p, tmp.count, &bad) == 0)
        L.s.days[d] = tmp;
    }
    d++;
  }
}
} // namespace heating
#endif
