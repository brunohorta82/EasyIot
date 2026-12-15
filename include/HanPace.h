#pragma once
#include <stdint.h>
#include <stdio.h>
#include <array>
#include <cstdint>
#include <new>
#include <type_traits>
#include "HanLink.h"
#include "HanLoadProfile.h"
#include "HanOnofre.hpp"

/**
 * One pass over an E-Redes meter's HAN port, one Modbus request at a time.
 *
 * The meter must be left alone for a second between requests. A pass used to
 * send its nine to twelve requests back to back; here every call to poll()
 * sends at most one, never sooner than MIN_REQUEST_GAP_MS after the previous
 * one completed, and the caller's loop is free in between. The answers are
 * kept as raw words and turned into the payload once, when the pass ends, by
 * render(). The instantaneous and totalizer keys keep the arithmetic the
 * reader had when it was one blocking function. The load profile does not:
 * its columns are named by register 0x0080 and each value is as wide as its
 * measurement ID (include/HanLoadProfile.h).
 *
 * The second is E-Redes' own rule, from «Requisitos dos módulos HAN» (E-Redes,
 * 2021): «A frequência de pedidos ao EMI não deve ser superior a 1 por
 * segundo.»
 * www.e-redes.pt/sites/eredes/files/2021-04/Requisitos%20dos%20m%C3%B3dulos%20HAN.pdf
 *
 * The rest of the pacing follows the EasyHAN Tasmota driver by nikito7
 * (github.com/nikito7/han-dev, tasmota/xdrv100, MIT licence) and what he told
 * us about it: five seconds after a request that failed, thirty-five on a
 * Janz GPRS meter, all counted from the end of the request. So do the meter
 * identification and the LED rule. No code was copied.
 *
 * Templates over the Modbus master and the JSON object, with no Arduino in
 * them, so tools/test_han_pace.cpp runs all of it on the host.
 */

namespace hanpace
{
  /** The silence the meter is owed between two requests, counted from the end
   *  of one (answer or timeout) to the start of the next. «Requisitos dos
   *  módulos HAN» (E-Redes, 2021): no more than one request per second. */
  constexpr uint32_t MIN_REQUEST_GAP_MS = 1000;
  /** The same, after a request that failed. */
  constexpr uint32_t ERROR_REQUEST_GAP_MS = 5000;
  /** And after a failed request on a Janz GPRS meter. Its HAN port goes away
   *  several times a day while the meter talks to E-Redes over GPRS, and it
   *  must then be left alone for at least this long (nikito7). Some of those
   *  failures will be ordinary ones; they wait just the same. */
  constexpr uint32_t JANZ_GPRS_ERROR_GAP_MS = 35000;
  /** How many passes may ask a meter that says nothing who it is. One that
   *  refuses the register is not asked again at all. */
  constexpr uint8_t IDENTIFY_ATTEMPTS = 3;
  /** A pass held up for this long (the loop stops calling while Wi-Fi is down)
   *  starts again from the clock: its first answers are too old to publish. */
  constexpr uint32_t STALE_PASS_MS = 30000;
  /** How long the LED stays lit for one answer. */
  constexpr uint32_t LED_BLINK_MS = 50;
  /** E-Redes' own exception: the register is not in the port's access profile. */
  constexpr uint8_t ACCESS_DENIED = 0x81;
  /** Function 0x44, when the requested column index is not in the profile
   *  (DEF-C44-509, exception 0x82). Index 0 means every column and is not
   *  this; a meter that says it anyway is asked the old way, through index 6. */
  constexpr uint8_t LOAD_PROFILE_NO_SUCH_INDEX = 0x82;

  /** The requests of a pass, in the order they are sent. */
  enum class Step : uint8_t
  {
    CLOCK = 0,
    PHASE_PROBE,  // once per boot, HAN_METER_AUTODETECT only
    IDENTIFY,     // once per boot: who made the meter
    VOLTAGE,      // L1 on a single-phase meter, all three on an EB3
    PHASE_POWER,  // EB3 only
    PHASE_FACTOR, // EB3 only
    ENERGY,
    RATES,
    POWER,
    FREQUENCY,
    TARIFF,
    DEMAND,
    PROFILE_IDS, // once per boot: register 0x0080, which column is which
    PROFILE,
    PUBLISH // nothing left to ask
  };

  /** What one pass has read so far. Lives on the heap from the first request
   *  to the publish, so it costs no static RAM and nothing between passes. */
  struct Pass
  {
    Step step = Step::CLOCK; // the next request
    uint8_t misses = 0;      // register reads failed in a row
    uint8_t clockResult = 0;
    bool threePhase = false; // the voltage read asked for all three phases
    uint16_t valid = 0;      // one bit per Step that was answered
    uint16_t clock[6];
    uint16_t voltage[7];
    uint16_t phasePower[12];
    uint16_t phaseFactor[3];
    uint16_t energy[4];
    uint16_t rates[6];
    uint16_t power[5];
    uint16_t frequency[1];
    uint16_t tariff[1];
    uint16_t demand[6];
    uint16_t profile[hanload::kProfileWords];
    uint8_t profileWords = 0; // how many of profile[] this entry actually had

    bool has(Step s) const { return (valid & (1u << static_cast<uint8_t>(s))) != 0; }
    /** The meter did not give a usable pass: no clock, or two reads in a row
     *  lost. This is what pauses polling, exactly as before. */
    bool failed() const { return clockResult != 0 || misses >= 2; }
  };

  /** A meter that would not say who it is. */
  constexpr uint32_t UNIDENTIFIED = 0xFFFFFFFF;
  /** The two codes nikito7's driver knows a Janz GPRS by: the single-phase
   *  and the three-phase one. */
  constexpr uint32_t JANZ_GPRS_SINGLE_PHASE = 0x00650103;
  constexpr uint32_t JANZ_GPRS_THREE_PHASE = 0x00651103;

  /**
   * Who made the meter: the manufacturer and model code it keeps in register
   * 0x0003, asked once per boot, right after the first clock it answers. Four
   * bytes, and the only thing the reader does with them is wait longer after
   * an error on a Janz GPRS.
   *
   * One word holds it all. Below IDENTIFY_ATTEMPTS it is the number of times
   * the meter was asked and said nothing; UNIDENTIFIED once it refused the
   * register or stayed silent too often; anything else is the code itself.
   */
  struct MeterId
  {
    uint32_t code = 0;

    /** Still to be asked. */
    bool pending() const { return code < IDENTIFY_ATTEMPTS; }
    /** The meter said who it is; `code` is what it said. */
    bool known() const { return !pending() && code != UNIDENTIFIED; }
    bool janzGprs() const { return code == JANZ_GPRS_SINGLE_PHASE || code == JANZ_GPRS_THREE_PHASE; }

    /** The answer to the request: `high` and `low` are its first two words,
     *  `words` how many it had. */
    void answered(uint8_t result, uint8_t words, uint16_t high, uint16_t low)
    {
      const uint32_t said = hanlink::u32(high, low);
      if (result == 0x00)
        code = (words < 2 || said < IDENTIFY_ATTEMPTS) ? UNIDENTIFIED : said;
      else if (hanlink::meterAnswered(result) || code + 1 >= IDENTIFY_ATTEMPTS)
        code = UNIDENTIFIED; // refused, or silent once too often: never asked again
      else
        code++; // said nothing: the next pass asks once more
    }
  };

  /** The fourteen measurement IDs in register 0x0080, asked until the meter
   *  answers or has been asked IDENTIFY_ATTEMPTS times. `retrieveIndex` is the
   *  first byte of function 0x44: 0 reads every configured column (DEF-C44-509);
   *  6 is what this firmware used to send, and is used only after a meter
   *  refuses 0 with exception 0x82. A meter that already answers 0 is not asked
   *  differently. */
  struct LoadProfileMap
  {
    uint8_t column[hanload::kColumns] = {};
    uint8_t attempts = 0;
    uint8_t retrieveIndex = 0;
    bool known() const { return column[0] != 0; }
    bool pending() const { return !known() && attempts < IDENTIFY_ATTEMPTS; }
  };

  /** What outlives a pass: the next request, who made the meter, and the
   *  load-profile column map. The pass itself is on the heap. */
  struct Pacer
  {
    Pass *pass = nullptr;
    uint32_t nextRequestAt = 0; // millis() before which the meter is left alone
    MeterId meter;
    LoadProfileMap profile;
  };

  /** What one call to poll() did. */
  struct Outcome
  {
    bool started = false;          // a pass began on this call, at `at`
    uint32_t at = 0;               // millis() when the call came in
    bool sent = false;             // a request went out; result is its answer
    bool finished = false;         // the pass is complete: render it, then finish()
    bool reopenSerial = false;     // stopBits changed, reopen the UART
    bool threePhaseFound = false;  // the probe has just found an EB3
    Step step = Step::CLOCK;       // the request that was sent
    uint8_t result = 0;
  };

  /** The silence owed after a request that ended in `result`. */
  constexpr uint32_t gapAfter(uint8_t result, bool janzGprs)
  {
    return result == 0x00 ? MIN_REQUEST_GAP_MS
                          : (janzGprs ? JANZ_GPRS_ERROR_GAP_MS : ERROR_REQUEST_GAP_MS);
  }

  /** The request that follows `done`. Two misses in a row mean a meter that
   *  has gone quiet: nothing more is asked and the pass ends there. `probe`
   *  and `identify` say whether this pass still has to ask the meter for its
   *  type and for its maker: the two once-per-boot requests. */
  inline Step following(Step done, const Pass &pass, bool probe, bool identify, bool profileIds)
  {
    if (done == Step::CLOCK && probe)
      return Step::PHASE_PROBE;
    if (done == Step::CLOCK || done == Step::PHASE_PROBE)
      return identify ? Step::IDENTIFY : Step::VOLTAGE;
    if (done == Step::IDENTIFY)
      return Step::VOLTAGE;
    if (pass.misses >= 2 || done >= Step::PROFILE)
      return Step::PUBLISH;
    if (done == Step::VOLTAGE && !pass.threePhase)
      return Step::ENERGY;
    if (done == Step::DEMAND)
      return profileIds ? Step::PROFILE_IDS : Step::PROFILE;
    if (done == Step::PROFILE_IDS)
      return Step::PROFILE;
    return static_cast<Step>(static_cast<uint8_t>(done) + 1);
  }

  namespace detail
  {
    template <typename Bus>
    void copy(Bus &bus, uint16_t *to, uint8_t words)
    {
      for (uint8_t i = 0; i < words; ++i)
        to[i] = bus.getResponseBuffer(i);
    }

    /** One register read that counts towards "the meter has gone quiet". */
    template <typename Bus>
    uint8_t read(Pass &pass, Bus &bus, Step step, uint16_t address, uint8_t registers,
                 uint16_t *to, uint8_t words)
    {
      const uint8_t result = bus.readInputRegisters(address, registers);
      if (result == 0x00)
      {
        pass.misses = 0;
        pass.valid |= 1u << static_cast<uint8_t>(step);
        copy(bus, to, words);
      }
      else
      {
        pass.misses++;
      }
      return result;
    }
  } // namespace detail

  /**
   * Call on every loop. Sends at most one request, and only when the meter has
   * had its silence. `now` is read again after the request, which blocks for
   * as long as the answer takes (up to the Modbus timeout).
   *
   * passStart/delayRead are the sensor's own: a new pass starts once delayRead
   * has gone by since the previous one started. A pass now lasts longer than
   * the shortest delayRead, so passes then simply follow one another, a gap
   * apart.
   */
  template <typename Bus, typename Clock>
  Outcome poll(Pacer &pacer, Bus &bus, Clock &&now, uint32_t passStart, uint32_t delayRead,
               bool autodetect, hanlink::StopBits &stopBits, hanlink::Phases &phases)
  {
    Outcome out;
    const uint32_t at = now();
    out.at = at;
    if (static_cast<int32_t>(at - pacer.nextRequestAt) < 0)
      return out;
    if (pacer.pass == nullptr)
    {
      if (static_cast<uint32_t>(at - passStart) <= delayRead)
        return out;
      pacer.pass = new (std::nothrow) Pass();
      if (pacer.pass == nullptr)
        return out;
      out.started = true;
    }
    else if (static_cast<uint32_t>(at - pacer.nextRequestAt) > STALE_PASS_MS)
    {
      *pacer.pass = Pass();
      out.started = true;
    }
    Pass &pass = *pacer.pass;
    const Step step = pass.step;
    uint8_t result = 0;
    bool probe = false;
    switch (step)
    {
    case Step::CLOCK:
      bus.clearResponseBuffer();
      result = bus.readInputRegisters(CLOCK, 1);
      pass.clockResult = result;
      // A failed clock read is already half of "the meter has gone quiet".
      pass.misses = result == 0x00 ? 0 : 1;
      if (result == 0x00)
      {
        // This ModbusMaster stores the last valid response index rather than a
        // word count. Add one, then clamp to the six-word clock buffer.
        uint8_t words = static_cast<uint8_t>(bus.available() + 1U);
        if (words > 6)
          words = 6;
        for (uint8_t i = 0; i < 6; ++i)
          pass.clock[i] = i < words ? bus.getResponseBuffer(i) : 0;
        pass.valid |= 1u << static_cast<uint8_t>(Step::CLOCK);
      }
      if (autodetect)
      {
        // A silent meter may want the other stop bits (some Ziv meters use
        // 8N2): the next request asks with them. One that answered keeps them.
        const hanlink::StopBits next = hanlink::nextStopBits(stopBits, result);
        if (next != stopBits)
        {
          stopBits = next;
          out.reopenSerial = true;
        }
        // Ask once per boot whether this is a three-phase (EB3) meter.
        probe = result == 0x00 && phases == hanlink::Phases::UNKNOWN;
      }
      break;
    case Step::PHASE_PROBE:
      bus.clearResponseBuffer();
      result = bus.readInputRegisters(INSTANTANEOUS_VOLTAGE_L2, 1);
      phases = hanlink::phasesFromVoltageL2(result, bus.getResponseBuffer(0));
      out.threePhaseFound = phases == hanlink::Phases::THREE;
      break;
    case Step::IDENTIFY:
      // One request per boot, never one per pass. Like the probe, it is not a
      // reading: failing it costs nothing but the longer silence.
      bus.clearResponseBuffer();
      result = bus.readInputRegisters(MANUFACTURER_MODEL_CODES_AND_YEAR, 1);
      pacer.meter.answered(result, static_cast<uint8_t>(bus.available() + 1U), bus.getResponseBuffer(0),
                           bus.getResponseBuffer(1));
      break;
    case Step::VOLTAGE:
      // A three-phase meter answers 0x006C-0x0072 in one read: voltage and
      // current per phase, then the sum of the currents.
      pass.threePhase = autodetect && phases == hanlink::Phases::THREE;
      result = detail::read(pass, bus, step, INSTANTANEOUS_VOLTAGE_L1, pass.threePhase ? 7 : 2,
                            pass.voltage, pass.threePhase ? 7 : 2);
      break;
    case Step::PHASE_POWER:
      // Import and export per phase: 32-bit each, so six registers are twelve words.
      result = detail::read(pass, bus, step, INSTANTANEOUS_ACTIVE_POWER_PLUS_L1, 6, pass.phasePower, 12);
      break;
    case Step::PHASE_FACTOR:
      result = detail::read(pass, bus, step, INSTANTANEOUS_POWER_FACTOR_L1, 3, pass.phaseFactor, 3);
      break;
    case Step::ENERGY:
      result = detail::read(pass, bus, step, ACTIVE_ENERGY_IMPORT_PLUS_A, 2, pass.energy, 4);
      break;
    case Step::RATES:
      result = detail::read(pass, bus, step, RATE_1_CONTRACT_1_ACTIVE_ENERGY_PLUS_A, 3, pass.rates, 6);
      break;
    case Step::POWER:
      result = detail::read(pass, bus, step, INSTANTANEOUS_ACTIVE_POWER_PLUS_SUM_OF_ALL_PHASES, 3, pass.power, 5);
      break;
    case Step::FREQUENCY:
      result = detail::read(pass, bus, step, INSTANTANEOUS_FREQUENCY, 1, pass.frequency, 1);
      break;
    case Step::TARIFF:
      result = detail::read(pass, bus, step, CURRENTLY_ACTIVE_TARIFF, 1, pass.tariff, 1);
      break;
    case Step::DEMAND:
      result = detail::read(pass, bus, step, ACTIVE_DEMAND_CONTROL_THRESHOLD_T1, 3, pass.demand, 6);
      break;
    case Step::PROFILE_IDS:
      // Once per boot, and never a miss: a meter without the register still
      // publishes the rest of the pass. The entry is not decoded until this
      // answers, so an unread map cannot be published as energy.
      bus.clearResponseBuffer();
      result = bus.readInputRegisters(LOAD_PROFILE_CONFIGURED_MEASUREMENTS, 1);
      if (result == 0x00)
      {
        uint8_t words = static_cast<uint8_t>(bus.available() + 1U);
        if (words > hanload::kIdWords)
          words = hanload::kIdWords;
        for (uint8_t i = 0; i < hanload::kColumns; ++i)
          pacer.profile.column[i] = 0;
        for (uint8_t i = 0; i < words; ++i)
        {
          const uint16_t reg = bus.getResponseBuffer(i);
          pacer.profile.column[i * 2] = static_cast<uint8_t>(reg >> 8);
          pacer.profile.column[i * 2 + 1] = static_cast<uint8_t>(reg & 0xFF);
        }
        if (!pacer.profile.known())
          pacer.profile.attempts = IDENTIFY_ATTEMPTS;
      }
      else if (hanlink::meterAnswered(result))
        pacer.profile.attempts = IDENTIFY_ATTEMPTS;
      else if (pacer.profile.attempts < IDENTIFY_ATTEMPTS)
        pacer.profile.attempts++;
      break;
    case Step::PROFILE:
      // The last load-profile entry. A meter without one costs only these
      // fields: it never counts as a miss. Index 0 is every configured column.
      // A meter that refuses that index (0x82) is asked through index 6 on a
      // later pass, which is the request this firmware sent before.
      result = bus.readLastProfile(pacer.profile.retrieveIndex, 0x01);
      if (result == 0x00)
      {
        pass.valid |= 1u << static_cast<uint8_t>(Step::PROFILE);
        uint8_t words = static_cast<uint8_t>(bus.available() + 1U);
        if (words > hanload::kProfileWords)
          words = hanload::kProfileWords;
        detail::copy(bus, pass.profile, words);
        pass.profileWords = words;
      }
      else if (result == LOAD_PROFILE_NO_SUCH_INDEX && pacer.profile.retrieveIndex == 0)
        pacer.profile.retrieveIndex = 0x06;
      break;
    case Step::PUBLISH:
      out.finished = true;
      return out;
    }
    pacer.nextRequestAt = now() + gapAfter(result, pacer.meter.janzGprs());
    // Only a meter whose clock answered on this pass is asked who it is.
    pass.step = following(step, pass, probe, pass.has(Step::CLOCK) && pacer.meter.pending(),
                          pacer.profile.pending());
    out.sent = true;
    out.step = step;
    out.result = result;
    out.finished = pass.step == Step::PUBLISH;
    return out;
  }

  /** Lets go of a published pass. */
  inline void finish(Pacer &pacer)
  {
    delete pacer.pass;
    pacer.pass = nullptr;
  }

  namespace detail
  {
    inline void timestamp(char *text, size_t size, const uint16_t *words, uint8_t count)
    {
      std::array<uint16_t, 6> buffer{};
      for (uint8_t i = 0; i < count; ++i)
        buffer[i] = words[i];
      han_clock_t clock;
      clock.buffer = buffer;
      snprintf(text, size, "%d-%02d-%02dT%02d:%02d:%02d", clock.year, clock.month, clock.day_of_month,
               clock.hour, clock.minute, clock.second);
    }
  } // namespace detail

  using WithPhases = std::true_type;
  using SinglePhaseOnly = std::false_type;

  // A per-phase key as a flash string on the ESP8266: there a plain literal is
  // static RAM, and these fourteen would be about 190 bytes of it. The ESP32
  // images keep the literal they always had, and the host tests (no Arduino)
  // compile this header with plain text.
#ifdef ESP8266
#define HAN_KEY(text) F(text)
#else
#define HAN_KEY(text) (text)
#endif

  namespace detail
  {
    template <typename Out>
    void renderPhases(const Pass &, Out &, SinglePhaseOnly)
    {
    }

    template <typename Out>
    void renderPhases(const Pass &pass, Out &obj, WithPhases)
    {
      if (pass.has(Step::VOLTAGE) && pass.threePhase)
      {
        obj[HAN_KEY("voltageL2")] = pass.voltage[2] / 10.0;
        obj[HAN_KEY("currentL2")] = pass.voltage[3] / 10.0;
        obj[HAN_KEY("voltageL3")] = pass.voltage[4] / 10.0;
        obj[HAN_KEY("currentL3")] = pass.voltage[5] / 10.0;
        obj[HAN_KEY("currentTotal")] = pass.voltage[6] / 10.0;
      }
      if (pass.has(Step::PHASE_POWER))
      {
        obj[HAN_KEY("powerL1")] = hanlink::u32(pass.phasePower[0], pass.phasePower[1]);
        obj[HAN_KEY("exportL1")] = hanlink::u32(pass.phasePower[2], pass.phasePower[3]);
        obj[HAN_KEY("powerL2")] = hanlink::u32(pass.phasePower[4], pass.phasePower[5]);
        obj[HAN_KEY("exportL2")] = hanlink::u32(pass.phasePower[6], pass.phasePower[7]);
        obj[HAN_KEY("powerL3")] = hanlink::u32(pass.phasePower[8], pass.phasePower[9]);
        obj[HAN_KEY("exportL3")] = hanlink::u32(pass.phasePower[10], pass.phasePower[11]);
      }
      if (pass.has(Step::PHASE_FACTOR))
      {
        obj[HAN_KEY("powerFactorL1")] = pass.phaseFactor[0] / 1000.0;
        obj[HAN_KEY("powerFactorL2")] = pass.phaseFactor[1] / 1000.0;
        obj[HAN_KEY("powerFactorL3")] = pass.phaseFactor[2] / 1000.0;
      }
    }
  } // namespace detail

  /**
   * The meter's part of the payload, from a finished pass. A read that failed
   * leaves its fields out. The caller adds what is the board's own: first the
   * reason in "status" when the clock was not read (the texts stay out of this
   * header, which has no way to keep them in flash on the ESP8266), and after
   * it errorCount, signal, comm...
   *
   * perPhase is WithPhases() on a build that reads three-phase meters and
   * SinglePhaseOnly() on the others, which then do not carry the per-phase
   * keys at all: on the ESP8266 they would be 140 bytes of static RAM.
   */
  template <typename Out, typename PerPhase>
  void render(const Pass &pass, const LoadProfileMap &profile, Out &obj, PerPhase perPhase)
  {
    char text[64];
    if (pass.has(Step::CLOCK))
    {
      detail::timestamp(text, sizeof(text), pass.clock, 6);
      obj["dateTime"] = text;
    }

    if (pass.has(Step::VOLTAGE))
    {
      // "voltage" and "current" stay L1, as they are on a single-phase meter.
      obj["voltage"] = pass.voltage[0] / 10.0;
      obj["current"] = pass.voltage[1] / 10.0;
    }
    detail::renderPhases(pass, obj, perPhase);
    if (pass.has(Step::ENERGY))
    {
      obj["powerImport"] = (pass.energy[1] | pass.energy[0] << 16) / 1000.0;
      obj["powerExport"] = (pass.energy[3] | pass.energy[2] << 16) / 1000.0;
    }
    if (pass.has(Step::RATES))
    {
      obj["rate1"] = (pass.rates[1] | pass.rates[0] << 16) / 1000.0;
      obj["rate2"] = (pass.rates[3] | pass.rates[2] << 16) / 1000.0;
      obj["rate3"] = (pass.rates[5] | pass.rates[4] << 16) / 1000.0;
    }
    if (pass.has(Step::POWER))
    {
      obj["power"] = pass.power[1] | pass.power[0] << 16;
      obj["export"] = pass.power[3] | pass.power[2] << 16;
      obj["powerFactor"] = pass.power[4] / 1000.0;
    }
    if (pass.has(Step::FREQUENCY))
      obj["frequency"] = pass.frequency[0] / 10.0;
    if (pass.has(Step::TARIFF))
      obj["tarif"] = pass.tariff[0] >> 8;
    if (pass.has(Step::DEMAND))
    {
      obj["demandControlT1"] = (pass.demand[1] | pass.demand[0] << 16) / 1000.0;
      obj["demandControlT2"] = (pass.demand[3] | pass.demand[2] << 16) / 1000.0;
      obj["demandControlT3"] = (pass.demand[5] | pass.demand[4] << 16) / 1000.0;
    }
    if (pass.has(Step::PROFILE))
    {
      // The clock and the AMR byte are the front of every entry. The columns
      // after them are published only once 0x0080 has named them.
      if (pass.profileWords >= 4)
      {
        detail::timestamp(text, sizeof(text), pass.profile, 4);
        obj["lpDate"] = text;
      }
      if (pass.profileWords >= 6)
        obj["lpGmt"] = (pass.profile[5] & 0xFF) == 0x80 ? "01" : "00";
      if (pass.profileWords >= 7)
        obj["lpAmr"] = static_cast<int>(pass.profile[6] & 0xFF);
      hanload::Columns columns;
      hanload::decode(pass.profile, pass.profileWords, profile.known() ? profile.column : 0, columns);
      for (uint8_t i = 0; i < columns.count; ++i)
      {
        const char *name = hanload::key(columns.field[i]);
        if (name == 0)
          continue;
        if (hanload::isVoltage(columns.field[i]))
          obj[name] = columns.value[i] / 10.0;
        else
          obj[name] = columns.value[i];
      }
      if (columns.ids[0] != 0)
        obj["lpIds"] = columns.ids;
    }
  }

  /**
   * True when the LED must stay lit after this answer: any error at all. A
   * timeout, a bad CRC, a wrong slave or function, and every Modbus exception
   * the meter may answer with, 0x81 (access denied) and 0x02 included.
   *
   * One exception is not an error: a single-phase meter refusing the L2
   * voltage register is the answer the phase probe is there to get, so it
   * blinks like any other reception.
   */
  constexpr bool ledStaysOn(Step step, uint8_t result)
  {
    return result != 0x00 &&
           !(step == Step::PHASE_PROBE && hanlink::phasesFromVoltageL2(result, 0) == hanlink::Phases::SINGLE);
  }

  /**
   * The board's LED (EasyHAN), as nikito7 specifies it: lit from power-up; a
   * short blink for every correct answer, per request, then off; lit and left
   * lit by any error, until the next correct answer. So a LED that never goes
   * off means "no meter", and one that is lit between blinks means the last
   * request went wrong.
   */
  class Led
  {
  public:
    /** After each request. Returns whether the LED is lit. */
    bool answer(Step step, uint8_t result, uint32_t now)
    {
      steady = ledStaysOn(step, result);
      blinking = !steady;
      since = now;
      return lit();
    }
    /** On every loop: ends a blink once it has lasted LED_BLINK_MS. */
    bool tick(uint32_t now)
    {
      if (blinking && static_cast<uint32_t>(now - since) >= LED_BLINK_MS)
        blinking = false;
      return lit();
    }
    bool lit() const { return steady || blinking; }

  private:
    uint32_t since = 0;
    bool steady = true;
    bool blinking = false;
  };
} // namespace hanpace
