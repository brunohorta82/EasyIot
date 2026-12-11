// Host test for include/HanPace.h: the HAN reader as one Modbus request per
// loop call, a second apart, against a simulated E-Redes meter.
//
// legacyPass() below is the reader as it was up to 9.251 -- one blocking
// function, every request back to back -- kept here as the reference: a paced
// pass must publish exactly what that one did, key for key and in order.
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

  enum : uint8_t { ku8MBSuccess = 0x00 };

  uint8_t transact(uint16_t address)
  {
    Request request{now, 0, address, 0x00};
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
  uint8_t readLastProfile(uint16_t, uint8_t) { return transact(PROFILE); }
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
  meter.words[INSTANTANEOUS_VOLTAGE_L1] = {2351, 47};
  meter.words[ACTIVE_ENERGY_IMPORT_PLUS_A] = {0x0012, 0xD687, 0x0001, 0x0203};
  meter.words[RATE_1_CONTRACT_1_ACTIVE_ENERGY_PLUS_A] = {0x0007, 0xA120, 0x0005, 0x1234, 0x0006, 0x4321};
  meter.words[INSTANTANEOUS_ACTIVE_POWER_PLUS_SUM_OF_ALL_PHASES] = {0x0001, 0x0B1B, 0x0000, 0x0000, 987};
  meter.words[INSTANTANEOUS_FREQUENCY] = {500};
  meter.words[CURRENTLY_ACTIVE_TARIFF] = {0x0200};
  meter.words[ACTIVE_DEMAND_CONTROL_THRESHOLD_T1] = {0x0000, 6900, 0x0000, 6900, 0x0000, 3450};
  meter.words[Meter::PROFILE] = {2026, (12 << 8) | 11, (5 << 8) | 14, (30 << 8) | 0, 0x0080, 0x0000,
                                 0x0081, 0x0000, 412, 0x0000, 3, 0x0000, 77, 0x0001, 0x0002};
  // A single-phase meter refuses the L2 voltage as an illegal address.
  meter.refusals[INSTANTANEOUS_VOLTAGE_L2] = 0x02;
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
        led.answer(out.result, meter.now);
      }
      if (out.finished)
      {
        Payload payload;
        if (!pacer.pass->has(hanpace::Step::CLOCK))
          payload["status"] = clockError(pacer.pass->clockResult);
        if (autodetect)
          hanpace::render(*pacer.pass, payload, hanpace::WithPhases());
        else
          hanpace::render(*pacer.pass, payload, hanpace::SinglePhaseOnly());
        failed.push_back(pacer.pass->failed());
        hanpace::finish(pacer);
        published.push_back(payload);
        publishedAt.push_back(meter.now);
      }
    }
  }

  /** The shortest silence the meter was given between two requests. */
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
  expect(reader.meter.log.size() == 9, "EB1: nine requests, as before");
  expect(reader.published[0].text() == legacy(singlePhaseMeter(), false), "EB1: same payload as the blocking reader");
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
  expect(p.value("dateProfile") == "\"2026-12-11T14:30:00\"", "EB1: profile time");
  expect(p.value("activeEnergyImport") == "412", "EB1: profile import");
  expect(p.fields.front().first == "dateTime" && p.fields.back().first == "activeEnergyExport", "EB1: field order");
  expect(!p.has("voltageL2") && !p.has("powerL1"), "EB1: no per-phase fields");

  expect(reader.shortestGap() >= hanpace::MIN_REQUEST_GAP_MS, "EB1: at least 1000 ms between requests");
  expect(reader.longestCall <= reader.meter.latency, "EB1: a call lasts one answer at most");
  expect(reader.pollsWithoutRequest > 1000, "EB1: the loop runs free between requests");
  const uint32_t duration = reader.publishedAt[0] - reader.passStarts[0];
  std::printf("EB1 pass: %u requests in %u ms\n", static_cast<unsigned>(reader.meter.log.size()), static_cast<unsigned>(duration));
  expect(duration >= 8 * 1000 && duration < 10000, "EB1: the pass takes about nine seconds");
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
  expect(reader.published[0].text() == legacy(singlePhaseMeter(), true), "EB1 probe: same payload as the blocking reader");
  expect(reader.shortestGap() >= hanpace::MIN_REQUEST_GAP_MS, "EB1 probe: at least 1000 ms between requests");
  // The refused probe is a failed request: the meter gets the longer silence.
  expect(reader.meter.log[2].start - reader.meter.log[1].end >= hanpace::ERROR_REQUEST_GAP_MS, "EB1 probe: 5000 ms after a refusal");
}

void testThreePhase()
{
  Reader reader(threePhaseMeter());
  reader.autodetect = true;
  reader.run(2);
  expect(reader.phases == hanlink::Phases::THREE, "EB3: detected");
  expect(reader.threePhaseFound == 1, "EB3: announced once");
  expect(reader.meter.log.size() == 12 + 11, "EB3: twelve requests on the first pass, eleven after");
  expect(reader.published[0].text() == legacy(threePhaseMeter(), true), "EB3: same payload as the blocking reader");
  expect(reader.published[1].text() == legacy(threePhaseMeter(), true, nullptr, hanlink::StopBits::ONE, hanlink::Phases::THREE),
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
  expect(fixed.meter.log.size() == 9 && !fixed.published[0].has("voltageL2"), "EB3 on a fixed build: single-phase reading");
  expect(fixed.published[0].text() == legacy(threePhaseMeter(), false), "EB3 on a fixed build: same payload as before");
}

void testTimeoutMidPass()
{
  Meter meter = singlePhaseMeter();
  meter.refusals[RATE_1_CONTRACT_1_ACTIVE_ENERGY_PLUS_A] = 0xE2;
  Reader reader(meter);
  reader.run(1);
  const Payload &p = reader.published[0];
  expect(!p.has("rate1") && !p.has("rate2") && !p.has("rate3"), "timeout: the lost register's fields are left out");
  expect(p.has("powerImport") && p.has("power") && p.has("demandControlT1") && p.has("dateProfile"),
         "timeout: everything else is still read");
  expect(!reader.failed[0], "timeout: one lost register does not pause polling");
  expect(reader.meter.log.size() == 9, "timeout: no request is skipped and none is repeated");
  bool error = true;
  expect(p.text() == legacy(meter, false, &error) && !error, "timeout: same payload as the blocking reader");
  expect(reader.longestCall == reader.meter.timeout, "timeout: the request timeout is the one the library has");
  expect(reader.meter.log[4].start - reader.meter.log[3].end >= hanpace::ERROR_REQUEST_GAP_MS, "timeout: 5000 ms after a failed request");
  expect(reader.shortestGap() >= hanpace::MIN_REQUEST_GAP_MS, "timeout: at least 1000 ms between requests");
}

void testMeterGoesQuiet()
{
  // Answers the clock, the voltage and the energy, then nothing.
  Meter meter = singlePhaseMeter();
  meter.deadAfter = 3;
  Reader reader(meter);
  reader.run(1);
  expect(reader.meter.log.size() == 5, "quiet: two misses in a row end the pass");
  expect(reader.failed[0], "quiet: the pass is an error");
  bool error = false;
  expect(reader.published[0].text() == legacy(meter, false, &error) && error, "quiet: same payload and verdict as before");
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
  expect(reader.failed[0], "silent: an error");
  expect(reader.published[0].text() == "status=\"Problemas na comunicação\";", "silent: only the reason is published");
  expect(reader.published[0].text() == legacy(meter, false), "silent: same payload as the blocking reader");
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
  expect(reader.published[0].text() == legacy(meter, true, &error) && error, "8N2: same first payload as the blocking reader");
  expect(reader.published[0].value("status") == "\"Problemas na comunicação\"" && reader.published[0].has("voltage"),
         "8N2: reason first, then what 8N2 already read");
  expect(!reader.failed[1], "8N2: the next pass reads clean");
  expect(reader.published[1].text() == legacy(meter, true, nullptr, hanlink::StopBits::TWO), "8N2: and publishes what the blocking reader did");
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
  expect(reader.published[0].text() == legacy(meter, true), "denied: same payload as the blocking reader");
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
  expect(reader.meter.log.size() == 4 + 9, "stale: and reads everything afresh");
  expect(reader.published[0].text() == legacy(singlePhaseMeter(), false), "stale: a whole pass is published");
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
  expect(!ledStaysOn(0x00), "LED: data blinks");
  expect(!ledStaysOn(0x02) && !ledStaysOn(0x04), "LED: a Modbus exception is still a reception");
  expect(ledStaysOn(0x81), "LED: access denied stays on");
  expect(ledStaysOn(0xE2) && ledStaysOn(0xE3) && ledStaysOn(0xE0) && ledStaysOn(0xE1), "LED: no usable answer stays on");

  Led led;
  expect(led.lit() && led.tick(100000), "LED: lit from power-up until the meter answers");
  expect(led.answer(0x00, 1000), "LED: lit at the answer");
  expect(led.tick(1000 + hanpace::LED_BLINK_MS - 1), "LED: still lit inside the blink");
  expect(!led.tick(1000 + hanpace::LED_BLINK_MS), "LED: off when the blink ends");
  expect(led.answer(0xE2, 2000) && led.tick(60000), "LED: stays on after a timeout");
  expect(led.answer(0x81, 61000) && led.tick(120000), "LED: stays on after access denied");
  expect(led.answer(0x00, 121000) && !led.tick(121000 + hanpace::LED_BLINK_MS), "LED: off again with the next good answer");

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
  expect(blinks == 8, "LED: a blink per request (the first answer finds it lit from power-up)");
  expect(reader.led.lit() && !reader.led.tick(reader.meter.now + hanpace::LED_BLINK_MS), "LED: off after the last answer's blink");

  // One lost register in a healthy pass: lit until the next answer, then off.
  Meter meter = singlePhaseMeter();
  meter.refusals[RATE_1_CONTRACT_1_ACTIVE_ENERGY_PLUS_A] = 0xE2;
  Reader lossy(meter);
  bool litThroughGap = false;
  while (lossy.published.empty())
  {
    lossy.step();
    if (lossy.meter.log.size() == 4 && lossy.meter.now - lossy.meter.log[3].end > 1000)
      litThroughGap = lossy.led.lit();
  }
  expect(litThroughGap, "LED: lit for as long as the last request went unanswered");
  expect(!lossy.led.tick(lossy.meter.now + hanpace::LED_BLINK_MS), "LED: off again once the meter answers");
}

void testFootprint()
{
  // The ESP8266-HAN image has 160 bytes of static RAM left: what outlives a
  // pass must stay this small, and the pass itself lives on the heap.
  expect(sizeof(hanpace::Pacer) <= 2 * sizeof(void *), "footprint: a pointer and a timestamp between passes");
  expect(sizeof(hanpace::Pass) <= 144, "footprint: a pass in hand is under 150 bytes of heap");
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
  testFootprint();
  if (failures == 0)
    std::printf("han pace: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
