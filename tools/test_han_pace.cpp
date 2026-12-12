// Host test for include/HanPace.h: the HAN reader as one Modbus request per
// loop call, a second apart, against a simulated E-Redes meter.
//
// legacyPass() below is the reader as it was up to 9.251 -- one blocking
// function, every request back to back -- kept here as the reference: a paced
// pass must publish exactly what that one did, key for key and in order.
//
// Since 9.253 the first pass that reads the clock also asks the meter who it
// is (register 0x0003), once per boot: one request more than legacyPass() on
// that pass, and the same payload.
#include "HanPace.h"
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace
{
int failures = 0;

void expect(bool condition, const char *what)
{
  if (!condition)
  {
    std::printf("FAIL: %s\n", what);
    failures++;
  }
}

// ---------------------------------------------------------------------------
// A meter on the other end of the wire, with the ModbusMaster calls the reader
// uses. Time only moves when the test moves it or a request waits for its
// answer.
// ---------------------------------------------------------------------------
struct Request
{
  uint32_t start;
  uint32_t end;
  uint16_t address; // 0xFFFF = last load-profile entry
  uint8_t result;
  uint8_t profileIndex; // function 0x44, the column index it asked for
  uint8_t profileQty;
};

struct Meter
{
  // Enumerators, not static members: C++11 would want those defined out of class.
  enum : uint16_t { PROFILE = 0xFFFF };
  uint32_t now = 0;
  uint32_t latency = 120;  // a real answer at 9600 baud
  uint32_t timeout = 2000; // ModbusMaster::ku16MBResponseTimeout
  bool wantsTwoStopBits = false;
  const hanlink::StopBits *line = nullptr; // the line setting the reader is on
  std::map<uint16_t, std::vector<uint16_t>> words;
  std::map<uint16_t, uint8_t> refusals; // address -> result other than success
  size_t deadAfter = 0xFFFFFFFF;        // no answers at all after this many requests
  std::vector<Request> log;
  uint16_t buffer[64] = {};
  uint8_t lastIndex = 0;
  uint8_t refuseProfileIndex = 0xFF; // no 0x44 index is refused
  uint8_t refuseProfileResult = 0x82;

  enum : uint8_t { ku8MBSuccess = 0x00 };

  uint8_t transact(uint16_t address)
  {
    Request request{now, 0, address, 0x00, 0, 0};
    const bool wrongLine = line != nullptr && wantsTwoStopBits != (*line == hanlink::StopBits::TWO);
    const auto refusal = refusals.find(address);
    if (wrongLine || log.size() >= deadAfter)
    {
      request.result = 0xE2;
      now += timeout;
    }
    else if (refusal != refusals.end())
    {
      request.result = refusal->second;
      now += refusal->second == 0xE2 ? timeout : latency;
    }
    else
    {
      const std::vector<uint16_t> &answer = words[address];
      for (size_t i = 0; i < answer.size(); ++i)
        buffer[i] = answer[i];
      lastIndex = static_cast<uint8_t>(answer.empty() ? 0 : answer.size() - 1);
      now += latency;
    }
    request.end = now;
    log.push_back(request);
    return request.result;
  }
  uint8_t readInputRegisters(uint16_t address, uint8_t) { return transact(address); }
  uint8_t readLastProfile(uint16_t index, uint8_t qty)
  {
    const uint8_t result = index == refuseProfileIndex ? refusedProfile() : transact(PROFILE);
    if (!log.empty())
    {
      log.back().profileIndex = static_cast<uint8_t>(index);
      log.back().profileQty = qty;
    }
    return result;
  }
  uint8_t refusedProfile()
  {
    Request request{now, 0, PROFILE, refuseProfileResult, 0, 0};
    now += latency;
    request.end = now;
    log.push_back(request);
    return refuseProfileResult;
  }
  uint16_t getResponseBuffer(uint8_t index) { return index < 64 ? buffer[index] : 0xFFFF; }
  uint8_t available() { return lastIndex; }
  void clearResponseBuffer()
  {
    for (uint16_t &word : buffer)
      word = 0;
  }
};

/** A single-phase (EB1) meter with a value in every register the reader asks. */
Meter singlePhaseMeter()
{
  Meter meter;
  // 2026-12-11 (week day 5) 14:37:52, as the meter packs it.
  meter.words[CLOCK] = {2026, (12 << 8) | 11, (5 << 8) | 14, (37 << 8) | 52, 0x0080, 0x0000};
  // Manufacturer and model code, then the year: a Kaifa MA109P.
  meter.words[MANUFACTURER_MODEL_CODES_AND_YEAR] = {0x011A, 0x0002, 2019};
  meter.words[INSTANTANEOUS_VOLTAGE_L1] = {2351, 47};
  meter.words[ACTIVE_ENERGY_IMPORT_PLUS_A] = {0x0012, 0xD687, 0x0001, 0x0203};
  meter.words[RATE_1_CONTRACT_1_ACTIVE_ENERGY_PLUS_A] = {0x0007, 0xA120, 0x0005, 0x1234, 0x0006, 0x4321};
  meter.words[INSTANTANEOUS_ACTIVE_POWER_PLUS_SUM_OF_ALL_PHASES] = {0x0001, 0x0B1B, 0x0000, 0x0000, 987};
  meter.words[INSTANTANEOUS_FREQUENCY] = {500};
  meter.words[CURRENTLY_ACTIVE_TARIFF] = {0x0200};
  meter.words[ACTIVE_DEMAND_CONTROL_THRESHOLD_T1] = {0x0000, 6900, 0x0000, 6900, 0x0000, 3450};
  // Clock, AMR, then import/export/+Ri/+Rc as 32-bit IDs 9, 10, 11, 12.
  meter.words[LOAD_PROFILE_CONFIGURED_MEASUREMENTS] = {(1 << 8) | 2, (9 << 8) | 10, (11 << 8) | 12, 0xFFFF, 0xFFFF,
                                                       0xFFFF, 0xFFFF};
  meter.words[Meter::PROFILE] = {2026, (12 << 8) | 11, (5 << 8) | 14, (30 << 8) | 0, 0x0080, 0x0000,
                                 0x0081, 0x0000, 412, 0x0000, 3, 0x0000, 77, 0x0001, 0x0002};
  // A single-phase meter refuses the L2 voltage as an illegal address.
  meter.refusals[INSTANTANEOUS_VOLTAGE_L2] = 0x02;
  return meter;
}

constexpr uint32_t KAIFA = 0x011A0002;

/** The same meter with a Janz GPRS's code. */
Meter janzGprsMeter(bool threePhase = false)
{
  Meter meter = singlePhaseMeter();
  meter.words[MANUFACTURER_MODEL_CODES_AND_YEAR] = {0x0065, static_cast<uint16_t>(threePhase ? 0x1103 : 0x0103), 2020};
  return meter;
}

/** A three-phase (EB3) one. */
Meter threePhaseMeter()
{
  Meter meter = singlePhaseMeter();
  meter.refusals.clear();
  meter.words[INSTANTANEOUS_VOLTAGE_L1] = {2351, 47, 2304, 12, 2298, 30, 89};
  meter.words[INSTANTANEOUS_VOLTAGE_L2] = {2304};
  meter.words[INSTANTANEOUS_ACTIVE_POWER_PLUS_L1] = {0, 1100, 0, 0, 1, 0x0000, 0, 0, 0, 0, 0x8000, 0x0001};
  meter.words[INSTANTANEOUS_POWER_FACTOR_L1] = {998, 1000, 875};
  return meter;
}

// ---------------------------------------------------------------------------
// The JSON object, as far as the reader is concerned: keys in the order they
// were set, values as text.
// ---------------------------------------------------------------------------
struct Payload
{
  std::vector<std::pair<std::string, std::string>> fields;

  struct Field
  {
    Payload &payload;
    const char *key;
    void set(const std::string &value) { payload.fields.emplace_back(key, value); }
    void operator=(const char *value) { set(std::string("\"") + value + "\""); }
    void operator=(double value)
    {
      char text[40];
      std::snprintf(text, sizeof(text), "%.9g", value);
      set(text);
    }
    void operator=(int value) { set(std::to_string(value)); }
    void operator=(unsigned int value) { set(std::to_string(value) + "u"); }
    void operator=(uint16_t value) { set(std::to_string(value) + "w"); }
  };
  Field operator[](const char *key) { return Field{*this, key}; }

  std::string text() const
  {
    std::string all;
    for (const auto &field : fields)
      all += field.first + "=" + field.second + ";";
    return all;
  }
  bool has(const char *key) const
  {
    for (const auto &field : fields)
      if (field.first == key)
        return true;
    return false;
  }
  std::string value(const char *key) const
  {
    for (const auto &field : fields)
      if (field.first == key)
        return field.second;
    return "<none>";
  }
};

/** The load-profile keys are decoded from the column map now. The comparison
 *  with the 9.251 reader covers every other field, in order. */
bool profileKey(const std::string &key)
{
  if (key == "dateProfile" || key == "amr" || key == "activeEnergyImport" || key == "reactiveEnergyRC" ||
      key == "reactiveEnergyRI" || key == "activeEnergyExport")
    return true;
  return key.size() >= 2 && key[0] == 'l' && key[1] == 'p';
}

std::string dropProfile(const std::string &text)
{
  std::string out;
  for (size_t at = 0; at < text.size();)
  {
    const size_t end = text.find(';', at);
    const size_t stop = end == std::string::npos ? text.size() : end;
    const std::string field = text.substr(at, stop - at);
    const size_t eq = field.find('=');
    if (!field.empty() && (eq == std::string::npos || !profileKey(field.substr(0, eq))))
      out += field + ";";
    if (end == std::string::npos)
      break;
    at = end + 1;
  }
  return out;
}

void expectReading(const std::string &got, const std::string &old, const char *what)
{
  expect(dropProfile(got) == dropProfile(old), what);
}

// ---------------------------------------------------------------------------
// The reader up to 9.251, word for word (src/Sensors.cpp, case HAN), minus
// what belongs to the board (errorCount, signal, comm, the SHT4x). `modbus` is
// the meter, delay() does nothing and `error` is what setError() used to set.
// ---------------------------------------------------------------------------
void delay(int) {}

bool legacyPass(Meter *modbus, Payload &obj, bool autodetect, hanlink::StopBits &hanStopBits,
                hanlink::Phases &hanPhases)
{
  bool error = false;
  modbus->clearResponseBuffer();
  uint8_t rsl = modbus->readInputRegisters(CLOCK, 1);
  if (rsl == modbus->ku8MBSuccess)
  {
    std::array<uint16_t, 6> buffer{};
    const size_t available = static_cast<size_t>(modbus->available()) + 1U;
    const size_t words = available < buffer.size() ? available : buffer.size();
    for (size_t i = 0; i < words; ++i)
    {
      buffer[i] = modbus->getResponseBuffer(i);
    }
    han_clock_t clock;
    clock.buffer = buffer;
    char strftime_buf[64];
    snprintf(strftime_buf, sizeof(strftime_buf), "%d-%02d-%02dT%02d:%02d:%02d", clock.year, clock.month, clock.day_of_month, clock.hour, clock.minute, clock.second);
    obj["dateTime"] = strftime_buf;
    delay(100);
  }
  else
  {
    if (rsl == 0x81)
    {
      obj["status"] = "Acesso negado contacte a E-Redes";
    }
    else if (rsl == 0xE2)
    {
      obj["status"] = "Problemas na comunicação";
    }
    else if (rsl == 0xE1)
    {
      obj["status"] = "Função Inválida";
    }
    else if (rsl == 0xE0)
    {
      obj["status"] = "Endereço Inválido";
    }
    else
    {
      obj["status"] = "Erro desconhecido";
    }
    error = true;
  }
  if (autodetect)
  {
    const hanlink::StopBits stopBits = hanlink::nextStopBits(hanStopBits, rsl);
    if (stopBits != hanStopBits)
    {
      hanStopBits = stopBits;
    }
    if (rsl == modbus->ku8MBSuccess && hanPhases == hanlink::Phases::UNKNOWN)
    {
      modbus->clearResponseBuffer();
      const uint8_t probe = modbus->readInputRegisters(INSTANTANEOUS_VOLTAGE_L2, 1);
      hanPhases = hanlink::phasesFromVoltageL2(probe, modbus->getResponseBuffer(0));
      delay(50);
    }
  }
  int hanMisses = error ? 1 : 0;
  auto hanRead = [&](uint16_t address, uint8_t words) {
    if (hanMisses >= 2)
      return false;
    if (modbus->readInputRegisters(address, words) == modbus->ku8MBSuccess)
    {
      hanMisses = 0;
      return true;
    }
    hanMisses++;
    return false;
  };
  if (autodetect && hanPhases == hanlink::Phases::THREE)
  {
    if (hanRead(INSTANTANEOUS_VOLTAGE_L1, 7))
    {
      obj["voltage"] = modbus->getResponseBuffer(0) / 10.0;
      obj["current"] = modbus->getResponseBuffer(1) / 10.0;
      obj["voltageL2"] = modbus->getResponseBuffer(2) / 10.0;
      obj["currentL2"] = modbus->getResponseBuffer(3) / 10.0;
      obj["voltageL3"] = modbus->getResponseBuffer(4) / 10.0;
      obj["currentL3"] = modbus->getResponseBuffer(5) / 10.0;
      obj["currentTotal"] = modbus->getResponseBuffer(6) / 10.0;
      delay(50);
    }
    if (hanRead(INSTANTANEOUS_ACTIVE_POWER_PLUS_L1, 6))
    {
      obj["powerL1"] = hanlink::u32(modbus->getResponseBuffer(0), modbus->getResponseBuffer(1));
      obj["exportL1"] = hanlink::u32(modbus->getResponseBuffer(2), modbus->getResponseBuffer(3));
      obj["powerL2"] = hanlink::u32(modbus->getResponseBuffer(4), modbus->getResponseBuffer(5));
      obj["exportL2"] = hanlink::u32(modbus->getResponseBuffer(6), modbus->getResponseBuffer(7));
      obj["powerL3"] = hanlink::u32(modbus->getResponseBuffer(8), modbus->getResponseBuffer(9));
      obj["exportL3"] = hanlink::u32(modbus->getResponseBuffer(10), modbus->getResponseBuffer(11));
      delay(50);
    }
    if (hanRead(INSTANTANEOUS_POWER_FACTOR_L1, 3))
    {
      obj["powerFactorL1"] = modbus->getResponseBuffer(0) / 1000.0;
      obj["powerFactorL2"] = modbus->getResponseBuffer(1) / 1000.0;
      obj["powerFactorL3"] = modbus->getResponseBuffer(2) / 1000.0;
      delay(50);
    }
  }
  else if (hanRead(INSTANTANEOUS_VOLTAGE_L1, 2))
  {
    obj["voltage"] = modbus->getResponseBuffer(0) / 10.0;
    obj["current"] = modbus->getResponseBuffer(1) / 10.0;
    delay(50);
  }
  if (hanRead(ACTIVE_ENERGY_IMPORT_PLUS_A, 2))
  {
    obj["powerImport"] = (modbus->getResponseBuffer(1) | modbus->getResponseBuffer(0) << 16) / 1000.0;
    obj["powerExport"] = (modbus->getResponseBuffer(3) | modbus->getResponseBuffer(2) << 16) / 1000.0;
    delay(50);
  }
  if (hanRead(RATE_1_CONTRACT_1_ACTIVE_ENERGY_PLUS_A, 3))
  {
    obj["rate1"] = (modbus->getResponseBuffer(1) | modbus->getResponseBuffer(0) << 16) / 1000.0;
    obj["rate2"] = (modbus->getResponseBuffer(3) | modbus->getResponseBuffer(2) << 16) / 1000.0;
    obj["rate3"] = (modbus->getResponseBuffer(5) | modbus->getResponseBuffer(4) << 16) / 1000.0;
    delay(50);
  }
  if (hanRead(INSTANTANEOUS_ACTIVE_POWER_PLUS_SUM_OF_ALL_PHASES, 3))
  {
    obj["power"] = modbus->getResponseBuffer(1) | modbus->getResponseBuffer(0) << 16;
    obj["export"] = modbus->getResponseBuffer(3) | modbus->getResponseBuffer(2) << 16;
    obj["powerFactor"] = modbus->getResponseBuffer(4) / 1000.0;
    delay(50);
  }
  if (hanRead(INSTANTANEOUS_FREQUENCY, 1))
  {
    obj["frequency"] = modbus->getResponseBuffer(0) / 10.0;
    delay(50);
  }
  if (hanRead(CURRENTLY_ACTIVE_TARIFF, 1))
  {
    obj["tarif"] = modbus->getResponseBuffer(0) >> 8;
    delay(50);
  }
  if (hanRead(ACTIVE_DEMAND_CONTROL_THRESHOLD_T1, 3))
  {
    obj["demandControlT1"] = (modbus->getResponseBuffer(1) | modbus->getResponseBuffer(0) << 16) / 1000.0;
    obj["demandControlT2"] = (modbus->getResponseBuffer(3) | modbus->getResponseBuffer(2) << 16) / 1000.0;
    obj["demandControlT3"] = (modbus->getResponseBuffer(5) | modbus->getResponseBuffer(4) << 16) / 1000.0;
    delay(50);
  }
  if (hanMisses < 2 && modbus->readLastProfile(0x06, 0x01) == modbus->ku8MBSuccess)
  {
    std::array<uint16_t, 6> buffer{};
    for (size_t i = 0; i <= 3; ++i)
    {
      buffer[i] = modbus->getResponseBuffer(i);
    }
    han_clock_t clock;
    clock.buffer = buffer;
    char strftime_buf[64];
    snprintf(strftime_buf, sizeof(strftime_buf), "%d-%02d-%02dT%02d:%02d:%02d", clock.year, clock.month, clock.day_of_month, clock.hour, clock.minute, clock.second);
    obj["dateProfile"] = strftime_buf;
    obj["amr"] = modbus->getResponseBuffer(6);
    obj["activeEnergyImport"] = modbus->getResponseBuffer(8) |
                                modbus->getResponseBuffer(7) << 16;
    obj["reactiveEnergyRC"] = modbus->getResponseBuffer(10) |
                              modbus->getResponseBuffer(9) << 16;
    obj["reactiveEnergyRI"] = modbus->getResponseBuffer(12) |
                              modbus->getResponseBuffer(11) << 16;
    obj["activeEnergyExport"] = modbus->getResponseBuffer(14) |
                                modbus->getResponseBuffer(13) << 16;
  }
  if (hanMisses >= 2)
  {
    error = true;
  }
  return error;
}

/** The firmware's hanClockError() (src/Sensors.cpp), which keeps these texts
 *  in flash; tools/test_han_pace.py checks the two say the same. */
const char *clockError(uint8_t result)
{
  if (result == hanpace::ACCESS_DENIED)
    return "Acesso negado contacte a E-Redes";
  if (result == 0xE2)
    return "Problemas na comunicação";
  if (result == 0xE1)
    return "Função Inválida";
  if (result == 0xE0)
    return "Endereço Inválido";
  return "Erro desconhecido";
}

// ---------------------------------------------------------------------------
// The firmware's loop around poll(): called every 5 ms, as Sensor::loop() is.
// ---------------------------------------------------------------------------
struct Reader
{
  Meter meter;
  bool autodetect = false;
  hanlink::StopBits stopBits = hanlink::StopBits::ONE;
  hanlink::Phases phases = hanlink::Phases::UNKNOWN;
  hanpace::Pacer pacer;
  hanpace::Led led;
  uint32_t lastRead = 0;
  uint32_t delayRead = 5000;
  uint32_t pollsWithoutRequest = 0;
  uint32_t longestCall = 0;
  uint32_t reopened = 0;
  uint32_t threePhaseFound = 0;
  uint32_t ledSteadyTurns = 0; // loop turns that found the LED lit by an error
  std::vector<uint32_t> passStarts;
  std::vector<uint32_t> publishedAt;
  std::vector<Payload> published;
  std::vector<bool> failed;

  explicit Reader(const Meter &m) : meter(m) { meter.line = &stopBits; }

  /** Runs the loop until `passes` have been published or `until` ms go by. */
  void run(size_t passes, uint32_t until = 600000)
  {
    const size_t target = published.size() + passes;
    while (published.size() < target && meter.now < until)
      step();
  }

  /** One turn of the loop, 5 ms after the last. */
  void step()
  {
    {
      meter.now += 5;
      led.tick(meter.now);
      const uint32_t before = meter.now;
      const size_t requests = meter.log.size();
      const hanpace::Outcome out =
          hanpace::poll(pacer, meter, [this] { return meter.now; }, lastRead, delayRead, autodetect, stopBits, phases);
      if (meter.now - before > longestCall)
        longestCall = meter.now - before;
      expect(meter.log.size() - requests <= 1, "one call never sends two requests");
      expect(out.sent == (meter.log.size() - requests == 1), "sent says whether a request went out");
      if (!out.sent)
        pollsWithoutRequest++;
      if (out.started)
      {
        lastRead = out.at;
        passStarts.push_back(out.at);
      }
      if (out.sent)
      {
        if (out.reopenSerial)
          reopened++;
        if (out.threePhaseFound)
          threePhaseFound++;
        led.answer(out.step, out.result, meter.now);
      }
      // Lit by an error, as opposed to blinking or still lit from power-up:
      // asked of a copy, so that looking does not end a blink.
      hanpace::Led later = led;
      if (!meter.log.empty() && later.tick(meter.now + hanpace::LED_BLINK_MS))
        ledSteadyTurns++;
      if (out.finished)
      {
        Payload payload;
        if (!pacer.pass->has(hanpace::Step::CLOCK))
          payload["status"] = clockError(pacer.pass->clockResult);
        if (autodetect)
          hanpace::render(*pacer.pass, pacer.profile, payload, hanpace::WithPhases());
        else
          hanpace::render(*pacer.pass, pacer.profile, payload, hanpace::SinglePhaseOnly());
        failed.push_back(pacer.pass->failed());
        hanpace::finish(pacer);
        published.push_back(payload);
        publishedAt.push_back(meter.now);
      }
    }
  }

  /** The shortest silence the meter was given between two requests. */
  size_t asked(uint16_t address) const
  {
    size_t count = 0;
    for (const Request &request : meter.log)
      if (request.address == address)
        count++;
    return count;
  }

  /** The silence the meter got after request `index`. */
  uint32_t gapAfter(size_t index) const { return meter.log[index + 1].start - meter.log[index].end; }

  uint32_t shortestGap() const
  {
    uint32_t shortest = 0xFFFFFFFF;
    for (size_t i = 1; i < meter.log.size(); ++i)
    {
      const uint32_t gap = meter.log[i].start - meter.log[i - 1].end;
      if (gap < shortest)
        shortest = gap;
    }
    return shortest;
  }
};

/** What the 9.251 reader would have published from the same meter. */
std::string legacy(Meter meter, bool autodetect, bool *error = nullptr,
                   hanlink::StopBits stopBits = hanlink::StopBits::ONE,
                   hanlink::Phases phases = hanlink::Phases::UNKNOWN)
{
  meter.line = &stopBits;
  Payload payload;
  const bool failed = legacyPass(&meter, payload, autodetect, stopBits, phases);
  if (error != nullptr)
    *error = failed;
  return payload.text();
}

void testSinglePhasePass()
{
  Reader reader(singlePhaseMeter());
  reader.run(1);
  expect(reader.published.size() == 1, "EB1: the pass is published");
  expect(reader.meter.log.size() == 11, "EB1: the nine readings and, once per boot, who the meter is and which profile columns it has");
  expect(reader.meter.log[1].address == MANUFACTURER_MODEL_CODES_AND_YEAR, "EB1: asked right after the clock");
  expectReading(reader.published[0].text(), legacy(singlePhaseMeter(), false), "EB1: same payload as the blocking reader");
  expect(!reader.failed[0], "EB1: a full pass is not an error");
  // A handful of values spelt out, so the reference itself cannot drift.
  const Payload &p = reader.published[0];
  expect(p.value("dateTime") == "\"2026-12-11T14:37:52\"", "EB1: clock");
  expect(p.value("voltage") == "235.1" && p.value("current") == "4.7", "EB1: voltage and current");
  expect(p.value("powerImport") == "1234.567", "EB1: import in kWh");
  expect(p.value("power") == "68379", "EB1: power above 65535 W");
  expect(p.value("powerFactor") == "0.987", "EB1: power factor");
  expect(p.value("frequency") == "50", "EB1: frequency");
  expect(p.value("tarif") == "2", "EB1: tariff");
  expect(p.value("demandControlT3") == "3.45", "EB1: demand control");
  expect(p.value("lpDate") == "\"2026-12-11T14:30:00\"", "EB1: profile time");
  expect(p.value("lpGmt") == "\"00\"", "EB1: profile is not on daylight-saving time");
  expect(p.value("lpAmr") == "129", "EB1: profile AMR status");
  expect(p.value("lpImport") == "412u", "EB1: profile import, 32-bit ID 9, in Wh");
  expect(p.value("lpExport") == "3u", "EB1: profile export is ID 10, not the second fixed slot");
  expect(p.value("lpReactiveRi") == "77u" && p.value("lpReactiveRc") == "65538u", "EB1: the two reactive quadrants");
  expect(p.value("lpIds") == "\"1 2 9 10 11 12\"", "EB1: the column map");
  expect(!p.has("dateProfile") && !p.has("activeEnergyImport") && !p.has("amr"), "EB1: the old profile keys are gone");
  expect(p.fields.front().first == "dateTime" && p.fields.back().first == "lpIds", "EB1: field order");
  expect(!p.has("voltageL2") && !p.has("powerL1"), "EB1: no per-phase fields");

  expect(reader.shortestGap() >= hanpace::MIN_REQUEST_GAP_MS, "EB1: at least 1000 ms between requests");
  expect(reader.longestCall <= reader.meter.latency, "EB1: a call lasts one answer at most");
  expect(reader.pollsWithoutRequest > 1000, "EB1: the loop runs free between requests");
  const uint32_t duration = reader.publishedAt[0] - reader.passStarts[0];
  std::printf("EB1 pass: %u requests in %u ms\n", static_cast<unsigned>(reader.meter.log.size()), static_cast<unsigned>(duration));
  expect(duration >= 10 * 1000 && duration < 13000, "EB1: the first pass takes about eleven seconds");
  expect(reader.pacer.pass == nullptr, "EB1: nothing is held between passes");
}

void testPassesFollowOneAnother()
{
  // delayRead 5 s, the default: shorter than a pass, so passes follow one
  // another with the meter's second between them and never overlap.
  Reader reader(singlePhaseMeter());
  reader.run(4);
  expect(reader.published.size() == 4, "cadence: four passes");
  expect(reader.shortestGap() >= hanpace::MIN_REQUEST_GAP_MS, "cadence: 1000 ms holds across passes too");
  for (size_t i = 1; i < reader.passStarts.size(); ++i)
  {
    expect(reader.passStarts[i] > reader.publishedAt[i - 1], "cadence: a pass starts after the previous one was published");
    const uint32_t period = reader.publishedAt[i] - reader.publishedAt[i - 1];
    expect(period >= 9000 && period <= 11000, "cadence: a reading about every ten seconds");
    if (i == 1)
      std::printf("EB1 reading period with delayRead 5000: %u ms\n", static_cast<unsigned>(period));
  }
  expect(reader.published[3].text() == reader.published[0].text(), "cadence: every pass reads the same meter the same way");
  expect(reader.meter.log.size() == 11 + 3 * 9, "cadence: nine requests a pass once the meter has said who it is and named its columns");
  expect(reader.asked(MANUFACTURER_MODEL_CODES_AND_YEAR) == 1, "cadence: the meter is asked who it is once, not on every pass");
  expect(reader.asked(LOAD_PROFILE_CONFIGURED_MEASUREMENTS) == 1, "cadence: the load-profile columns are asked once, not on every pass");

  // A delayRead longer than a pass is still honoured, start to start.
  Reader slow(singlePhaseMeter());
  slow.delayRead = 30000;
  slow.run(3);
  expect(slow.passStarts[1] - slow.passStarts[0] > 30000 && slow.passStarts[1] - slow.passStarts[0] < 30100,
         "cadence: delayRead 30 s is kept");
  expect(slow.passStarts[0] > 30000, "cadence: the first pass waits delayRead after boot, as before");
}

void testAutodetectSinglePhase()
{
  Reader reader(singlePhaseMeter());
  reader.autodetect = true;
  reader.run(2);
  size_t probes = 0;
  for (const Request &request : reader.meter.log)
    if (request.address == INSTANTANEOUS_VOLTAGE_L2)
      probes++;
  expect(probes == 1, "EB1 probe: asked once per boot");
  expect(reader.meter.log[1].address == INSTANTANEOUS_VOLTAGE_L2, "EB1 probe: right after the clock");
  expect(reader.phases == hanlink::Phases::SINGLE, "EB1 probe: single-phase");
  expect(reader.threePhaseFound == 0 && reader.reopened == 0, "EB1 probe: nothing announced, line kept");
  expectReading(reader.published[0].text(), legacy(singlePhaseMeter(), true), "EB1 probe: same payload as the blocking reader");
  expect(reader.shortestGap() >= hanpace::MIN_REQUEST_GAP_MS, "EB1 probe: at least 1000 ms between requests");
  // The refused probe is a failed request: the meter gets the longer silence.
  expect(reader.meter.log[2].start - reader.meter.log[1].end >= hanpace::ERROR_REQUEST_GAP_MS, "EB1 probe: 5000 ms after a refusal");
  expect(reader.meter.log[2].address == MANUFACTURER_MODEL_CODES_AND_YEAR && reader.meter.log[3].address == INSTANTANEOUS_VOLTAGE_L1,
         "EB1 probe: then who the meter is, then the readings");
  expect(reader.meter.log.size() == 12 + 9, "EB1 probe: the once-per-boot questions are asked on the first pass only");
}

void testThreePhase()
{
  Reader reader(threePhaseMeter());
  reader.autodetect = true;
  reader.run(2);
  expect(reader.phases == hanlink::Phases::THREE, "EB3: detected");
  expect(reader.threePhaseFound == 1, "EB3: announced once");
  expect(reader.meter.log.size() == 14 + 11, "EB3: fourteen requests on the first pass, eleven after");
  expectReading(reader.published[0].text(), legacy(threePhaseMeter(), true), "EB3: same payload as the blocking reader");
  expectReading(reader.published[1].text(), legacy(threePhaseMeter(), true, nullptr, hanlink::StopBits::ONE, hanlink::Phases::THREE),
                "EB3: same payload on the passes that no longer probe");
  const Payload &p = reader.published[0];
  expect(p.value("voltageL2") == "230.4" && p.value("currentTotal") == "8.9", "EB3: per-phase voltage and total current");
  expect(p.value("powerL1") == "1100u" && p.value("powerL2") == "65536u" && p.value("exportL3") == "2147483649u",
         "EB3: per-phase power, 32-bit unsigned");
  expect(p.value("powerFactorL3") == "0.875", "EB3: per-phase power factor");
  expect(reader.shortestGap() >= hanpace::MIN_REQUEST_GAP_MS, "EB3: at least 1000 ms between requests");
  const uint32_t duration = reader.publishedAt[1] - reader.passStarts[1];
  std::printf("EB3 pass: 11 requests in %u ms\n", static_cast<unsigned>(duration));
  expect(duration >= 10 * 1000 && duration < 12000, "EB3: the pass takes about eleven seconds");

  // Without HAN_METER_AUTODETECT the same meter is read as single-phase, as before.
  Reader fixed(threePhaseMeter());
  fixed.run(1);
  expect(fixed.meter.log.size() == 11 && !fixed.published[0].has("voltageL2"), "EB3 on a fixed build: single-phase reading");
  expectReading(fixed.published[0].text(), legacy(threePhaseMeter(), false), "EB3 on a fixed build: same payload as before");
}

void testTimeoutMidPass()
{
  Meter meter = singlePhaseMeter();
  meter.refusals[RATE_1_CONTRACT_1_ACTIVE_ENERGY_PLUS_A] = 0xE2;
  Reader reader(meter);
  reader.run(1);
  const Payload &p = reader.published[0];
  expect(!p.has("rate1") && !p.has("rate2") && !p.has("rate3"), "timeout: the lost register's fields are left out");
  expect(p.has("powerImport") && p.has("power") && p.has("demandControlT1") && p.has("lpDate"),
         "timeout: everything else is still read");
  expect(!reader.failed[0], "timeout: one lost register does not pause polling");
  expect(reader.meter.log.size() == 11, "timeout: no request is skipped and none is repeated");
  bool error = true;
  expect(dropProfile(p.text()) == dropProfile(legacy(meter, false, &error)) && !error, "timeout: same payload as the blocking reader");
  expect(reader.longestCall == reader.meter.timeout, "timeout: the request timeout is the one the library has");
  expect(reader.meter.log[4].address == RATE_1_CONTRACT_1_ACTIVE_ENERGY_PLUS_A && reader.meter.log[4].result == 0xE2, "timeout: the lost request");
  expect(reader.gapAfter(4) >= hanpace::ERROR_REQUEST_GAP_MS, "timeout: 5000 ms after a failed request");
  expect(reader.gapAfter(4) < hanpace::ERROR_REQUEST_GAP_MS + 10, "timeout: and no longer, on a meter that is not a Janz GPRS");
  expect(reader.shortestGap() >= hanpace::MIN_REQUEST_GAP_MS, "timeout: at least 1000 ms between requests");
}

void testMeterGoesQuiet()
{
  // Answers the clock, the voltage and the energy, then nothing.
  Meter meter = singlePhaseMeter();
  meter.deadAfter = 3;
  Reader reader(meter);
  reader.pacer.meter.code = KAIFA; // identified on an earlier pass
  reader.run(1);
  expect(reader.meter.log.size() == 5, "quiet: two misses in a row end the pass");
  expect(reader.failed[0], "quiet: the pass is an error");
  bool error = false;
  expect(dropProfile(reader.published[0].text()) == dropProfile(legacy(meter, false, &error)) && error, "quiet: same payload and verdict as before");
  expect(reader.published[0].has("powerImport") && !reader.published[0].has("power"), "quiet: what was read is published");
  expect(reader.shortestGap() >= hanpace::ERROR_REQUEST_GAP_MS - 4000, "quiet: at least 1000 ms between requests");
  expect(reader.pacer.pass == nullptr, "quiet: nothing held after the publish");
}

void testSilentMeter()
{
  Meter meter = singlePhaseMeter();
  meter.deadAfter = 0;
  Reader reader(meter);
  reader.run(1);
  expect(reader.meter.log.size() == 2, "silent: the clock and one more, as before");
  expect(reader.pacer.meter.pending() && reader.asked(MANUFACTURER_MODEL_CODES_AND_YEAR) == 0,
         "silent: a meter that did not answer the clock is not asked who it is");
  expect(reader.failed[0], "silent: an error");
  expect(reader.published[0].text() == "status=\"Problemas na comunicação\";", "silent: only the reason is published");
  expectReading(reader.published[0].text(), legacy(meter, false), "silent: same payload as the blocking reader");
  expect(reader.meter.log[1].start - reader.meter.log[0].end >= hanpace::ERROR_REQUEST_GAP_MS, "silent: 5000 ms between the two attempts");
}

void testStopBitsFallback()
{
  Meter meter = singlePhaseMeter();
  meter.wantsTwoStopBits = true; // some Ziv meters
  Reader reader(meter);
  reader.autodetect = true;
  reader.run(2);
  expect(reader.stopBits == hanlink::StopBits::TWO, "8N2: the line is switched");
  expect(reader.reopened == 1, "8N2: the UART is reopened once");
  expect(reader.meter.log[0].result == 0xE2 && reader.meter.log[1].result == 0x00,
         "8N2: the request after the silent clock already goes out on 8N2");
  expect(reader.meter.log[1].start - reader.meter.log[0].end >= hanpace::MIN_REQUEST_GAP_MS, "8N2: still one request per step, a gap apart");
  expect(reader.failed[0], "8N2: the pass that lost the clock is an error, as before");
  bool error = false;
  expect(dropProfile(reader.published[0].text()) == dropProfile(legacy(meter, true, &error)) && error, "8N2: same first payload as the blocking reader");
  expect(reader.published[0].value("status") == "\"Problemas na comunicação\"" && reader.published[0].has("voltage"),
         "8N2: reason first, then what 8N2 already read");
  expect(!reader.failed[1], "8N2: the next pass reads clean");
  expectReading(reader.published[1].text(), legacy(meter, true, nullptr, hanlink::StopBits::TWO), "8N2: and publishes what the blocking reader did");
  expect(reader.phases == hanlink::Phases::SINGLE, "8N2: the meter type is asked once the clock answers");
  expect(reader.shortestGap() >= hanpace::MIN_REQUEST_GAP_MS, "8N2: at least 1000 ms between requests");

  // A fixed-line build never touches the line.
  Reader fixed(meter);
  fixed.run(1);
  expect(fixed.stopBits == hanlink::StopBits::ONE && fixed.reopened == 0, "8N2 on a fixed build: line left alone");
}

void testAccessDenied()
{
  Meter meter = singlePhaseMeter();
  meter.refusals[CLOCK] = 0x81;
  Reader reader(meter);
  reader.autodetect = true;
  reader.run(1);
  expect(reader.published[0].value("status") == "\"Acesso negado contacte a E-Redes\"", "denied: the reason is published");
  expect(reader.stopBits == hanlink::StopBits::ONE && reader.reopened == 0, "denied: a meter that answered keeps its line");
  expect(reader.failed[0], "denied: an error");
  expectReading(reader.published[0].text(), legacy(meter, true), "denied: same payload as the blocking reader");
  expect(reader.led.lit(), "denied: the LED is left lit");

  const uint8_t codes[] = {0xE1, 0xE0, 0x04};
  const char *texts[] = {"\"Função Inválida\"", "\"Endereço Inválido\"", "\"Erro desconhecido\""};
  for (int i = 0; i < 3; ++i)
  {
    Meter other = singlePhaseMeter();
    other.refusals[CLOCK] = codes[i];
    Reader r(other);
    r.run(1);
    expect(r.published[0].value("status") == texts[i], "clock error texts are the same as before");
  }
}

void testStalePass()
{
  // Wi-Fi drops mid-pass and Sensor::loop() stops calling for a minute.
  Reader reader(singlePhaseMeter());
  while (reader.meter.log.size() < 4)
    reader.step();
  expect(reader.published.empty(), "stale: the pass is in hand");
  reader.meter.now += 60000;
  reader.run(1);
  expect(reader.meter.log[4].address == CLOCK, "stale: the pass starts again from the clock");
  expect(reader.meter.log.size() == 4 + 10, "stale: and reads everything afresh, including the column map");
  expectReading(reader.published[0].text(), legacy(singlePhaseMeter(), false), "stale: a whole pass is published");
  expect(reader.passStarts.size() == 2, "stale: counted as a new pass");
}

void testWrapAround()
{
  // millis() wraps after 49 days; the gap must hold across it.
  Reader reader(singlePhaseMeter());
  reader.meter.now = 0xFFFFFFFF - 12000;
  reader.lastRead = reader.meter.now - 6000;
  reader.pacer.nextRequestAt = reader.meter.now;
  uint32_t calls = 0;
  while (reader.published.size() < 2 && calls++ < 20000)
    reader.step();
  expect(reader.published.size() == 2, "wrap: passes keep coming across the wrap");
  uint32_t shortest = 0xFFFFFFFF;
  for (size_t i = 1; i < reader.meter.log.size(); ++i)
  {
    const uint32_t gap = reader.meter.log[i].start - reader.meter.log[i - 1].end;
    if (gap < shortest)
      shortest = gap;
  }
  expect(shortest >= hanpace::MIN_REQUEST_GAP_MS && shortest < 2000, "wrap: 1000 ms between requests, no stall");
}

void testLed()
{
  using hanpace::Led;
  using hanpace::ledStaysOn;
  using hanpace::Step;
  expect(!ledStaysOn(Step::ENERGY, 0x00), "LED: a correct answer blinks");
  // Any error at all: every Modbus exception, E-Redes' 0x81, and the
  // library's own verdicts (wrong slave, wrong function, timeout, bad CRC).
  const uint8_t errors[] = {0x01, 0x02, 0x03, 0x04, 0x81, 0xE0, 0xE1, 0xE2, 0xE3};
  const Step steps[] = {Step::CLOCK, Step::IDENTIFY, Step::VOLTAGE, Step::ENERGY, Step::TARIFF, Step::PROFILE};
  for (uint8_t error : errors)
    for (Step step : steps)
      expect(ledStaysOn(step, error), "LED: any error on any request stays on");
  // The probe's own answer on a single-phase meter is the one exception.
  expect(!ledStaysOn(Step::PHASE_PROBE, 0x02) && !ledStaysOn(Step::PHASE_PROBE, 0x04),
         "LED: a single-phase meter refusing L2 is what the probe expects");
  expect(ledStaysOn(Step::PHASE_PROBE, 0xE2) && ledStaysOn(Step::PHASE_PROBE, 0xE3) && ledStaysOn(Step::PHASE_PROBE, 0x81) &&
             ledStaysOn(Step::PHASE_PROBE, 0x01),
         "LED: a probe that went wrong any other way is an error");
  expect(ledStaysOn(Step::VOLTAGE, 0x02), "LED: the same refusal anywhere else is an error");

  Led led;
  expect(led.lit() && led.tick(100000), "LED: lit from power-up until the meter answers");
  expect(led.answer(Step::CLOCK, 0x00, 1000), "LED: lit at the answer");
  expect(led.tick(1000 + hanpace::LED_BLINK_MS - 1), "LED: still lit inside the blink");
  expect(!led.tick(1000 + hanpace::LED_BLINK_MS), "LED: off when the blink ends");
  expect(led.answer(Step::ENERGY, 0xE2, 2000) && led.tick(60000), "LED: stays on after a timeout");
  expect(led.answer(Step::CLOCK, 0x81, 61000) && led.tick(120000), "LED: stays on after access denied");
  expect(led.answer(Step::TARIFF, 0x02, 121000) && led.tick(180000), "LED: stays on after a Modbus exception");
  expect(led.answer(Step::CLOCK, 0x00, 181000) && !led.tick(181000 + hanpace::LED_BLINK_MS), "LED: off again with the next correct answer");

  // Per request, not per pass: a healthy pass blinks once for each answer.
  Reader reader(singlePhaseMeter());
  uint32_t blinks = 0;
  bool was = true;
  while (reader.published.empty())
  {
    reader.step();
    if (reader.led.lit() && !was)
      blinks++;
    was = reader.led.lit();
  }
  expect(blinks == 10, "LED: a blink per request (the first answer finds it lit from power-up)");
  expect(reader.led.lit() && !reader.led.tick(reader.meter.now + hanpace::LED_BLINK_MS), "LED: off after the last answer's blink");

  // One lost register in a healthy pass: lit until the next answer, then off.
  Meter meter = singlePhaseMeter();
  meter.refusals[RATE_1_CONTRACT_1_ACTIVE_ENERGY_PLUS_A] = 0xE2;
  Reader lossy(meter);
  bool litThroughGap = false;
  while (lossy.published.empty())
  {
    lossy.step();
    if (lossy.meter.log.size() == 5 && lossy.meter.now - lossy.meter.log[4].end > 1000)
      litThroughGap = lossy.led.lit();
  }
  expect(litThroughGap, "LED: lit for as long as the last request went unanswered");
  expect(!lossy.led.tick(lossy.meter.now + hanpace::LED_BLINK_MS), "LED: off again once the meter answers");

  // The same for a register the meter refuses instead of ignoring.
  const uint8_t refusals[] = {0x02, 0x81};
  for (uint8_t refusal : refusals)
  {
    Meter refusing = singlePhaseMeter();
    refusing.refusals[CURRENTLY_ACTIVE_TARIFF] = refusal;
    Reader r(refusing);
    bool lit = false;
    while (r.published.empty())
    {
      r.step();
      if (!r.meter.log.empty() && r.meter.log.back().address == CURRENTLY_ACTIVE_TARIFF && r.meter.now - r.meter.log.back().end > 1000)
        lit = r.led.lit();
    }
    expect(lit, "LED: lit after a refusal (0x02, 0x81) until the next request is answered");
    expect(!r.led.tick(r.meter.now + hanpace::LED_BLINK_MS), "LED: and off again with that answer");
  }
}

void testLedOnHealthySinglePhaseMeter()
{
  // The EasyHAN on a healthy single-phase meter. Once per boot the probe gets
  // "no such register" for the L2 voltage, by design: that must blink like
  // any other answer and never leave the LED lit.
  Reader reader(singlePhaseMeter());
  reader.autodetect = true;
  bool probed = false;
  bool darkAfterProbe = false;
  while (reader.published.size() < 3)
  {
    reader.step();
    if (!probed && reader.meter.log.size() == 2)
    {
      probed = true;
      expect(reader.meter.log[1].address == INSTANTANEOUS_VOLTAGE_L2 && reader.meter.log[1].result == 0x02, "healthy EB1: the probe is refused");
      expect(reader.led.lit(), "healthy EB1: the probe's answer blinks");
      darkAfterProbe = !reader.led.tick(reader.meter.now + hanpace::LED_BLINK_MS);
    }
  }
  expect(probed && darkAfterProbe, "healthy EB1: the LED is off 50 ms after the probe's answer");
  expect(reader.phases == hanlink::Phases::SINGLE, "healthy EB1: single-phase");
  expect(reader.ledSteadyTurns == 0, "healthy EB1: the LED is never left lit, in three passes");
  expect(!reader.led.tick(reader.meter.now + hanpace::LED_BLINK_MS), "healthy EB1: off between passes");
  // The probe is never the last request of a pass: the readings follow it.
  expect(reader.meter.log[1].address == INSTANTANEOUS_VOLTAGE_L2 && reader.meter.log.back().address == Meter::PROFILE,
         "healthy EB1: the pass ends on the load profile, not on the probe");

  // A probe that times out is an error like any other.
  Meter deaf = singlePhaseMeter();
  deaf.refusals[INSTANTANEOUS_VOLTAGE_L2] = 0xE2;
  Reader lost(deaf);
  lost.autodetect = true;
  while (lost.meter.log.size() < 2)
    lost.step();
  expect(lost.led.tick(lost.meter.now + 3000), "EB1: a probe that times out leaves the LED lit");
  while (lost.meter.log.size() < 3)
    lost.step();
  expect(!lost.led.tick(lost.meter.now + hanpace::LED_BLINK_MS), "EB1: until the next correct answer");

  // A meter with no load profile fails the last request of every pass: by
  // the rule, its LED stays lit from there to the next pass's clock.
  Meter noProfile = singlePhaseMeter();
  noProfile.refusals[Meter::PROFILE] = 0x02;
  Reader r(noProfile);
  r.run(1);
  expect(r.led.tick(r.meter.now + 3000), "LED: a pass that ends on an error leaves it lit");
  while (r.meter.log.back().address != CLOCK || r.meter.log.size() < 11)
    r.step();
  expect(!r.led.tick(r.meter.now + hanpace::LED_BLINK_MS), "LED: until the next pass's clock answers");
}

void testMeterId()
{
  using hanpace::MeterId;
  MeterId id;
  expect(id.pending() && !id.known() && !id.janzGprs(), "id: nothing known at boot");
  id.answered(0x00, 3, 0x0065, 0x0103);
  expect(!id.pending() && id.known() && id.janzGprs() && id.code == 6619395, "id: single-phase Janz GPRS (6619395)");
  id = MeterId();
  id.answered(0x00, 3, 0x0065, 0x1103);
  expect(id.known() && id.janzGprs() && id.code == 6623491, "id: three-phase Janz GPRS (6623491)");
  id = MeterId();
  id.answered(0x00, 3, 0x011A, 0x0002);
  expect(id.known() && !id.janzGprs() && id.code == KAIFA, "id: another meter is known and is not a Janz GPRS");
  // Other Janz models and near misses are not the GPRS one.
  const uint16_t near[][2] = {{0x0065, 0x0102}, {0x0065, 0x0003}, {0x0067, 0x0103}, {0x0165, 0x0103}};
  for (const auto &words : near)
  {
    id = MeterId();
    id.answered(0x00, 3, words[0], words[1]);
    expect(id.known() && !id.janzGprs(), "id: only the two listed codes are a Janz GPRS");
  }
  // An answer that cannot be a code.
  id = MeterId();
  id.answered(0x00, 1, 0x0065, 0x0103);
  expect(!id.pending() && !id.known() && !id.janzGprs(), "id: half an answer identifies nothing");
  id = MeterId();
  id.answered(0x00, 3, 0x0000, 0x0000);
  expect(!id.pending() && !id.known(), "id: a zero code identifies nothing");
  id = MeterId();
  id.answered(0x00, 3, 0xFFFF, 0xFFFF);
  expect(!id.pending() && !id.known(), "id: nor does all ones");
  // Refused: asked once and never again.
  const uint8_t refusals[] = {0x01, 0x02, 0x04, 0x81};
  for (uint8_t refusal : refusals)
  {
    id = MeterId();
    id.answered(refusal, 1, 0, 0);
    expect(!id.pending() && !id.known() && !id.janzGprs(), "id: a meter that refuses the register is not asked again");
  }
  // Silent: asked again, IDENTIFY_ATTEMPTS times in all.
  id = MeterId();
  for (uint8_t attempt = 1; attempt < hanpace::IDENTIFY_ATTEMPTS; ++attempt)
  {
    id.answered(0xE2, 1, 0, 0);
    expect(id.pending() && !id.known(), "id: a silent meter is asked again");
  }
  id.answered(0xE3, 1, 0, 0);
  expect(!id.pending() && !id.known(), "id: but not for ever");

  expect(hanpace::gapAfter(0x00, false) == 1000 && hanpace::gapAfter(0x00, true) == 1000, "gap: 1 s after an answer, whatever the meter");
  expect(hanpace::gapAfter(0xE2, false) == 5000 && hanpace::gapAfter(0x02, false) == 5000, "gap: 5 s after an error");
  expect(hanpace::gapAfter(0xE2, true) == 35000 && hanpace::gapAfter(0x02, true) == 35000 && hanpace::gapAfter(0x81, true) == 35000,
         "gap: 35 s after any error on a Janz GPRS");
  expect(hanpace::JANZ_GPRS_ERROR_GAP_MS == 35000, "gap: the Janz GPRS constant");
}

void testJanzGprs()
{
  for (int threePhase = 0; threePhase < 2; ++threePhase)
  {
    // A Janz GPRS that loses one register on every pass.
    Meter meter = janzGprsMeter(threePhase != 0);
    meter.refusals[RATE_1_CONTRACT_1_ACTIVE_ENERGY_PLUS_A] = 0xE2;
    Reader reader(meter);
    reader.run(2);
    expect(reader.pacer.meter.janzGprs(), "Janz GPRS: identified");
    expect(reader.asked(MANUFACTURER_MODEL_CODES_AND_YEAR) == 1 && reader.meter.log.size() == 11 + 9,
           "Janz GPRS: the two once-per-boot requests, then none of them per pass");
    expect(reader.meter.log[4].result == 0xE2 && reader.gapAfter(4) >= hanpace::JANZ_GPRS_ERROR_GAP_MS,
           "Janz GPRS: at least 35 000 ms after a failed request");
    expect(reader.gapAfter(4) < hanpace::JANZ_GPRS_ERROR_GAP_MS + 10, "Janz GPRS: and the pass goes on right after");
    expect(reader.meter.log[14].result == 0xE2 && reader.gapAfter(14) >= hanpace::JANZ_GPRS_ERROR_GAP_MS,
           "Janz GPRS: on every pass");
    for (size_t i = 0; i + 1 < reader.meter.log.size(); ++i)
      if (reader.meter.log[i].result == 0x00)
        expect(reader.gapAfter(i) >= hanpace::MIN_REQUEST_GAP_MS && reader.gapAfter(i) < hanpace::MIN_REQUEST_GAP_MS + 10,
               "Janz GPRS: an answered request is still followed by one second");
    // The long wait is not a stalled pass: nothing is read twice and the
    // payload is the one the blocking reader gave.
    expect(reader.passStarts.size() == 2, "Janz GPRS: the 35 s wait does not restart the pass");
    expectReading(reader.published[0].text(), legacy(meter, false), "Janz GPRS: same payload as the blocking reader");
    expect(!reader.failed[0], "Janz GPRS: one lost register is still not an error");
  }

  // A refusal is an error too: a Janz GPRS without the load profile.
  Meter refusing = janzGprsMeter();
  refusing.refusals[CURRENTLY_ACTIVE_TARIFF] = 0x81;
  Reader refused(refusing);
  refused.run(1);
  expect(refused.meter.log[7].result == 0x81 && refused.gapAfter(7) >= hanpace::JANZ_GPRS_ERROR_GAP_MS,
         "Janz GPRS: 35 000 ms after a refusal as well");

  // The port goes away mid-pass, as it does while the meter is on GPRS.
  Meter away = janzGprsMeter();
  away.deadAfter = 4;
  Reader quiet(away);
  quiet.run(1);
  expect(quiet.meter.log.size() == 6 && quiet.failed[0], "Janz GPRS: two misses still end the pass");
  expect(quiet.gapAfter(4) >= hanpace::JANZ_GPRS_ERROR_GAP_MS, "Janz GPRS: 35 000 ms between the two attempts");
  // And the pass after it waits out the last failure before asking the clock.
  quiet.meter.deadAfter = 0xFFFFFFFF;
  quiet.run(1);
  expect(quiet.meter.log[6].address == CLOCK && quiet.gapAfter(5) >= hanpace::JANZ_GPRS_ERROR_GAP_MS,
         "Janz GPRS: the next pass waits 35 000 ms too");
  expect(quiet.asked(MANUFACTURER_MODEL_CODES_AND_YEAR) == 1, "Janz GPRS: and does not ask again who the meter is");

  // With autodetect (EasyHAN) the meter is identified after the probe.
  Reader easyhan(janzGprsMeter());
  easyhan.autodetect = true;
  easyhan.run(1);
  expect(easyhan.pacer.meter.janzGprs() && easyhan.meter.log[2].address == MANUFACTURER_MODEL_CODES_AND_YEAR,
         "Janz GPRS on the EasyHAN: identified on the first pass");
}

void testOtherMeterKeepsFiveSeconds()
{
  Meter meter = singlePhaseMeter(); // a Kaifa
  meter.refusals[RATE_1_CONTRACT_1_ACTIVE_ENERGY_PLUS_A] = 0xE2;
  meter.refusals[CURRENTLY_ACTIVE_TARIFF] = 0x02;
  Reader reader(meter);
  reader.run(2);
  expect(reader.pacer.meter.known() && reader.pacer.meter.code == KAIFA && !reader.pacer.meter.janzGprs(), "other meter: identified, not a Janz GPRS");
  for (size_t i = 0; i + 1 < reader.meter.log.size(); ++i)
  {
    const uint32_t gap = reader.gapAfter(i);
    if (reader.meter.log[i].address == Meter::PROFILE)
      continue; // the wait for the next pass
    if (reader.meter.log[i].result == 0x00)
      expect(gap >= 1000 && gap < 1010, "other meter: 1000 ms after an answer");
    else
      expect(gap >= hanpace::ERROR_REQUEST_GAP_MS && gap < hanpace::ERROR_REQUEST_GAP_MS + 10, "other meter: 5000 ms after an error, as before");
  }
}

void testIdentificationFails()
{
  // The meter refuses the register: asked once, then read as before.
  Meter refusing = janzGprsMeter();
  refusing.refusals[MANUFACTURER_MODEL_CODES_AND_YEAR] = 0x02;
  refusing.refusals[RATE_1_CONTRACT_1_ACTIVE_ENERGY_PLUS_A] = 0xE2;
  Reader refused(refusing);
  refused.run(3);
  expect(refused.asked(MANUFACTURER_MODEL_CODES_AND_YEAR) == 1, "no id: a refusal is not asked again");
  expect(!refused.pacer.meter.known() && !refused.pacer.meter.pending() && !refused.pacer.meter.janzGprs(), "no id: nothing identified");
  expect(refused.gapAfter(1) >= hanpace::ERROR_REQUEST_GAP_MS && refused.gapAfter(1) < hanpace::ERROR_REQUEST_GAP_MS + 10,
         "no id: the refusal is followed by 5000 ms");
  expect(refused.meter.log[4].result == 0xE2 && refused.gapAfter(4) < hanpace::ERROR_REQUEST_GAP_MS + 10,
         "no id: an error waits 5000 ms, as today, even if the meter is in fact a Janz GPRS");
  expect(refused.meter.log.size() == 11 + 9 + 9, "no id: nine requests a pass afterwards");
  expect(dropProfile(refused.published[0].text()) == dropProfile(legacy(refusing, false)) && !refused.failed[0],
         "no id: same payload as the blocking reader, no error");
  expect(refused.published[0].has("voltage") && refused.published[0].has("lpDate"), "no id: every reading is still there");

  // The meter says nothing to it: asked on IDENTIFY_ATTEMPTS passes, then left alone.
  Meter silent = janzGprsMeter();
  silent.refusals[MANUFACTURER_MODEL_CODES_AND_YEAR] = 0xE2;
  Reader deaf(silent);
  deaf.run(6);
  expect(deaf.asked(MANUFACTURER_MODEL_CODES_AND_YEAR) == hanpace::IDENTIFY_ATTEMPTS, "no id: a silent meter is asked on three passes");
  expect(deaf.meter.log.size() == 11 + 10 + 10 + 3 * 9, "no id: and never again after that");
  expect(!deaf.pacer.meter.known() && !deaf.pacer.meter.janzGprs(), "no id: nothing identified");
  expect(deaf.gapAfter(1) >= hanpace::ERROR_REQUEST_GAP_MS && deaf.gapAfter(1) < hanpace::ERROR_REQUEST_GAP_MS + 10, "no id: 5000 ms after the timeout");
  for (size_t i = 0; i < deaf.failed.size(); ++i)
    expect(!deaf.failed[i] && dropProfile(deaf.published[i].text()) == dropProfile(legacy(silent, false)),
           "no id: not a miss, and the payload is whole");
  expect(deaf.shortestGap() >= hanpace::MIN_REQUEST_GAP_MS, "no id: at least 1000 ms between requests");

  // Silent the first time, answered the second.
  Reader late(silent);
  late.run(1);
  expect(late.pacer.meter.pending(), "late id: still to ask after one silence");
  late.meter.refusals.erase(MANUFACTURER_MODEL_CODES_AND_YEAR);
  late.run(2);
  expect(late.pacer.meter.janzGprs() && late.asked(MANUFACTURER_MODEL_CODES_AND_YEAR) == 2, "late id: identified on the second pass, then left alone");

  // An empty answer, or one the clock left in the buffer, identifies nothing.
  Meter empty = singlePhaseMeter();
  empty.words[MANUFACTURER_MODEL_CODES_AND_YEAR] = {};
  Reader none(empty);
  none.run(2);
  expect(!none.pacer.meter.known() && !none.pacer.meter.pending() && none.asked(MANUFACTURER_MODEL_CODES_AND_YEAR) == 1,
         "no id: an empty answer is not a code");
}

/** A 0x44 frame: slave, function, the data bytes, and a CRC that must not be
 *  read as a value. */
std::vector<uint8_t> profileFrame(const std::vector<uint8_t> &data, uint8_t declared)
{
  std::vector<uint8_t> adu;
  adu.push_back(0x01);
  adu.push_back(0x44);
  adu.push_back(declared);
  adu.insert(adu.end(), data.begin(), data.end());
  adu.push_back(0xAB);
  adu.push_back(0xCD);
  return adu;
}

std::vector<uint8_t> clockAndAmr()
{
  // 2026-12-11 14:30:00, clock status 0x80 (daylight saving), AMR 0x81.
  return {0x07, 0xEA, 0x0C, 0x0B, 0x05, 0x0E, 0x1E, 0x00, 0x00, 0x00, 0x00, 0x80, 0x81};
}

void publishProfile(const std::vector<uint8_t> &data, const uint8_t column[14], Payload &out)
{
  const std::vector<uint8_t> adu = profileFrame(data, static_cast<uint8_t>(data.size()));
  hanpace::Pass pass;
  pass.valid = 1u << static_cast<uint8_t>(hanpace::Step::PROFILE);
  pass.profileWords = hanload::unpackLastProfile(adu.data(), static_cast<uint16_t>(adu.size()), pass.profile,
                                                 hanload::kProfileWords);
  hanpace::LoadProfileMap map;
  for (uint8_t i = 0; i < hanload::kColumns; ++i)
    map.column[i] = column[i];
  hanpace::render(pass, map, out, hanpace::SinglePhaseOnly());
}

void testLoadProfileFrames()
{
  // Six 32-bit columns. The byte count is odd; the last column is the one the
  // old (count >> 1) loop never stored.
  std::vector<uint8_t> wide = clockAndAmr();
  const uint8_t values[6][4] = {{0x00, 0x00, 0x01, 0x9C}, {0x00, 0x00, 0x00, 0x0A}, {0x00, 0x00, 0x00, 0x01},
                                {0x00, 0x00, 0x00, 0x02}, {0x00, 0x00, 0x00, 0x03}, {0x12, 0x34, 0x56, 0x78}};
  for (const auto &value : values)
    wide.insert(wide.end(), value, value + 4);
  expect(wide.size() == 37 && (wide.size() % 2) == 1, "LP 32-bit: the entry is an odd number of bytes");
  const uint8_t wideIds[14] = {1, 2, 9, 10, 11, 12, 13, 14, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  Payload widePayload;
  publishProfile(wide, wideIds, widePayload);
  expect(widePayload.value("lpDate") == "\"2026-12-11T14:30:00\"", "LP 32-bit: clock");
  expect(widePayload.value("lpGmt") == "\"01\"", "LP 32-bit: daylight-saving flag");
  expect(widePayload.value("lpAmr") == "129", "LP 32-bit: AMR");
  expect(widePayload.value("lpImport") == "412u" && widePayload.value("lpExport") == "10u", "LP 32-bit: import and export");
  expect(widePayload.value("lpReactiveRi") == "1u" && widePayload.value("lpReactiveRc") == "2u", "LP 32-bit: +Ri and +Rc");
  expect(widePayload.value("lpReactiveRiNeg") == "3u" && widePayload.value("lpReactiveRcNeg") == "305419896u",
         "LP 32-bit: the last column survives the odd byte count");
  expect(!widePayload.has("lpVoltage"), "LP 32-bit: no voltage column");

  // The same last column, checked on the words themselves, and a byte count
  // that claims more than arrived must not take the CRC (0xAB 0xCD) as data.
  uint16_t words[32];
  for (uint16_t &word : words)
    word = 0xFFFF;
  const std::vector<uint8_t> full = profileFrame(wide, static_cast<uint8_t>(wide.size()));
  const uint8_t fullCount = hanload::unpackLastProfile(full.data(), static_cast<uint16_t>(full.size()), words, 32);
  expect(fullCount == 19 && words[17] == 0x1234 && words[18] == 0x5678, "LP 32-bit: nineteen words, last one intact");
  expect(words[19] == 0xFFFF, "LP 32-bit: nothing written past the entry");
  std::vector<uint8_t> oneValue = clockAndAmr();
  const uint8_t importOnly[4] = {0x00, 0x00, 0x01, 0x9C};
  oneValue.insert(oneValue.end(), importOnly, importOnly + 4);
  const std::vector<uint8_t> shortFrame = profileFrame(oneValue, 37);
  for (uint16_t &word : words)
    word = 0;
  const uint8_t shortCount = hanload::unpackLastProfile(shortFrame.data(), static_cast<uint16_t>(shortFrame.size()), words, 32);
  expect(shortCount == 9 && words[7] == 0 && words[8] == 412, "LP: a short frame is not extended with the CRC");
  bool ateCrc = false;
  for (uint8_t i = 0; i < shortCount; ++i)
    if ((words[i] & 0xFF) == 0xAB || (words[i] >> 8) == 0xAB || (words[i] & 0xFF) == 0xCD)
      ateCrc = true;
  expect(!ateCrc, "LP: the CRC bytes are not a measurement");
  expect(hanload::unpackLastProfile(full.data(), static_cast<uint16_t>(full.size()), words, 8) == 8,
         "LP: the word buffer is not overrun");

  // Ten 16-bit columns. Two of them used to be glued into one 32-bit number.
  std::vector<uint8_t> narrow = clockAndAmr();
  const uint16_t shorts[10] = {100, 5, 11, 12, 13, 14, 2351, 2300, 2290, 2310};
  for (uint16_t value : shorts)
  {
    narrow.push_back(static_cast<uint8_t>(value >> 8));
    narrow.push_back(static_cast<uint8_t>(value & 0xFF));
  }
  expect(narrow.size() == 33 && (narrow.size() % 2) == 1, "LP 16-bit: the entry is an odd number of bytes");
  const uint8_t narrowIds[14] = {1, 2, 20, 24, 28, 32, 36, 40, 45, 46, 47, 48, 0xFF, 0xFF};
  Payload narrowPayload;
  publishProfile(narrow, narrowIds, narrowPayload);
  expect(narrowPayload.value("lpImport") == "100u" && narrowPayload.value("lpExport") == "5u",
         "LP 16-bit: import and export stay apart");
  expect(narrowPayload.value("lpReactiveRi") == "11u" && narrowPayload.value("lpReactiveRc") == "12u" &&
             narrowPayload.value("lpReactiveRiNeg") == "13u" && narrowPayload.value("lpReactiveRcNeg") == "14u",
         "LP 16-bit: four reactive quadrants");
  expect(narrowPayload.value("lpVoltageL1") == "235.1" && narrowPayload.value("lpVoltageL2") == "230" &&
             narrowPayload.value("lpVoltageL3") == "229" && narrowPayload.value("lpVoltage") == "231",
         "LP 16-bit: voltages, the last one included, scaled by 10");
  expect(narrowPayload.value("lpIds") == "\"1 2 20 24 28 32 36 40 45 46 47 48\"", "LP 16-bit: column map");

  // A 32-bit import followed by a 16-bit export. The export is not the import's
  // low half, and it is not joined to the word after it.
  std::vector<uint8_t> mixed = clockAndAmr();
  const uint8_t mixedBytes[] = {0x00, 0x00, 0x00, 0x64, 0x00, 0x07, 0xFF, 0xFF};
  mixed.insert(mixed.end(), mixedBytes, mixedBytes + 8);
  const uint8_t mixedIds[14] = {1, 2, 9, 24, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  Payload mixedPayload;
  publishProfile(mixed, mixedIds, mixedPayload);
  expect(mixedPayload.value("lpImport") == "100u" && mixedPayload.value("lpExport") == "7u",
         "LP mixed: each column has its own width");
  expect(!mixedPayload.has("lpReactiveRi"), "LP mixed: the padding word is not a column");

  // An ID this reader does not know ends the entry. The bytes after it are
  // not published as import or as anything else.
  const uint8_t unknownIds[14] = {1, 2, 99, 9, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  Payload unknownPayload;
  publishProfile(wide, unknownIds, unknownPayload);
  expect(unknownPayload.value("lpDate") == "\"2026-12-11T14:30:00\"" && unknownPayload.has("lpAmr"),
         "LP unknown id: the clock and the AMR status are still there");
  expect(!unknownPayload.has("lpImport") && !unknownPayload.has("lpExport") && !unknownPayload.has("lpReactiveRi") &&
             !unknownPayload.has("lpVoltage"),
         "LP unknown id: no column is published");
  expect(unknownPayload.value("lpIds") == "\"1 2 99 9\"", "LP unknown id: the map is still reported");

  hanload::Columns unread;
  uint16_t some[8] = {2026, 0, 0, 0, 0, 0, 1, 0xFFFF};
  hanload::decode(some, 8, 0, unread);
  expect(unread.count == 0 && unread.ids[0] == 0, "LP unread map: nothing is decoded");
}

void testLoadProfileOnTheReader()
{
  Meter narrow = singlePhaseMeter();
  narrow.words[LOAD_PROFILE_CONFIGURED_MEASUREMENTS] = {(1 << 8) | 2, (20 << 8) | 24, (28 << 8) | 32, (36 << 8) | 40,
                                                        (45 << 8) | 46, (47 << 8) | 48, 0xFFFF};
  narrow.words[Meter::PROFILE] = {2026, (12 << 8) | 11, (5 << 8) | 14, (30 << 8) | 0, 0x0000, 0x0080, 0x0007,
                                  100, 5, 1, 2, 3, 4, 2351, 2300, 2290, 2310};
  Reader reader(narrow);
  reader.run(2);
  expect(reader.asked(LOAD_PROFILE_CONFIGURED_MEASUREMENTS) == 1, "LP reader: the column map is read once");
  const Payload &p = reader.published[0];
  expect(p.value("lpImport") == "100u" && p.value("lpExport") == "5u" && p.value("lpVoltage") == "231",
         "LP reader: a 16-bit entry");
  expect(p.value("lpGmt") == "\"01\"", "LP reader: daylight-saving flag from the profile clock");
  expect(reader.published[1].value("lpImport") == "100u", "LP reader: the next pass keeps the map");

  Meter unknown = singlePhaseMeter();
  unknown.words[LOAD_PROFILE_CONFIGURED_MEASUREMENTS] = {(1 << 8) | 2, (50 << 8) | 9, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF};
  Reader lost(unknown);
  lost.run(1);
  expect(lost.published[0].has("lpDate") && !lost.published[0].has("lpImport"), "LP reader: an unknown first column publishes no value");

  Meter silent = singlePhaseMeter();
  silent.refusals[LOAD_PROFILE_CONFIGURED_MEASUREMENTS] = 0xE2;
  Reader waiting(silent);
  waiting.run(4);
  expect(waiting.asked(LOAD_PROFILE_CONFIGURED_MEASUREMENTS) == hanpace::IDENTIFY_ATTEMPTS,
         "LP reader: a silent column map is asked three times, then left alone");
  expect(waiting.published[0].has("lpDate") && !waiting.published[0].has("lpImport") && !waiting.published[0].has("lpIds"),
         "LP reader: without the map the entry's clock is published and its values are not");

  Meter legacyIndex = singlePhaseMeter();
  legacyIndex.refuseProfileIndex = 0;
  Reader fallback(legacyIndex);
  fallback.run(2);
  const Request *first = 0;
  const Request *second = 0;
  for (const Request &request : fallback.meter.log)
  {
    if (request.address != Meter::PROFILE)
      continue;
    if (first == 0)
      first = &request;
    else if (second == 0)
      second = &request;
  }
  expect(first != 0 && first->profileIndex == 0 && first->profileQty == 1 && first->result == 0x82,
         "LP reader: the first request is every column");
  expect(second != 0 && second->profileIndex == 0x06 && second->result == 0x00,
         "LP reader: a meter that refuses index 0 is then asked through index 6");
  expect(!fallback.published[0].has("lpImport") && fallback.published[1].value("lpImport") == "412u",
         "LP reader: the entry appears once the meter accepts the request");
}

void testFootprint()
{
  // The ESP8266-HAN image has a couple of hundred bytes of static RAM left:
  // what outlives a pass must stay this small (twelve bytes on the boards),
  // and the pass itself lives on the heap.
  expect(sizeof(hanpace::MeterId) == 4, "footprint: the meter's identity is one word");
  std::printf("HAN footprint: pacer %u B, pass %u B\n", static_cast<unsigned>(sizeof(hanpace::Pacer)),
              static_cast<unsigned>(sizeof(hanpace::Pass)));
  // The column map is fourteen IDs plus two counters, kept between passes so
  // the register is not read again. The pass holds the entry's words only.
  expect(sizeof(hanpace::LoadProfileMap) <= 16, "footprint: the column map is 16 bytes");
  expect(sizeof(hanpace::Pacer) <= 32, "footprint: the pacer stays within 32 bytes");
  expect(sizeof(hanpace::Pass) <= 160, "footprint: a pass in hand stays within 160 bytes of heap");
  expect(hanpace::MIN_REQUEST_GAP_MS == 1000, "the gap E-Redes asks for");
}
} // namespace

int main()
{
  testSinglePhasePass();
  testPassesFollowOneAnother();
  testAutodetectSinglePhase();
  testThreePhase();
  testTimeoutMidPass();
  testMeterGoesQuiet();
  testSilentMeter();
  testStopBitsFallback();
  testAccessDenied();
  testStalePass();
  testWrapAround();
  testLed();
  testLedOnHealthySinglePhaseMeter();
  testMeterId();
  testJanzGprs();
  testOtherMeterKeepsFiveSeconds();
  testIdentificationFails();
  testLoadProfileFrames();
  testLoadProfileOnTheReader();
  testFootprint();
  if (failures == 0)
    std::printf("han pace: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
