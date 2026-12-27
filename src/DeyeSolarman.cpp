#include "Features.h"
#ifdef WITH_DEYE_SOLARMAN
#include "DeyeSolarman.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <atomic>
#include <string.h>
#include "Sensors.h"
#include "DeviceLog.h"
#include "HomeAssistantMqttDiscovery.h"
#include "ConfigOnofre.h" // brings ArduinoLog for the debug build

namespace deye
{
namespace
{
using solarman::FrameStatus;

// One poll at a time for the whole device. featuresTask is the only writer of
// QUEUED and the only reader of DONE; the worker owns RUNNING and DONE. The
// atomic phase orders every access to the shared request and result.
enum Phase : uint8_t
{
  IDLE,
  QUEUED,
  RUNNING,
  DONE,
};
std::atomic<uint8_t> phase{IDLE};
char owner[sizeof(Sensor{}.uniqueId)] = {0};
PollRequest pending{};
PollResult finished{};
uint32_t finishedAt = 0;
TaskHandle_t worker = nullptr;
uint8_t sequence = 0;
// Set once an update starts; never cleared, the board restarts after it.
std::atomic<bool> heldForUpdate{false};

// A result nobody collected within this window belongs to a feature that was
// removed or reconfigured mid-poll; another feature may then reuse the slot.
constexpr uint32_t kAbandonedResultMs = 10000;
// A PollResult is about 700 bytes and a poll holds two (the result and the
// scratch of the best-effort reads), on top of the frame buffer.
constexpr uint32_t kWorkerStackBytes = 8192;

// Resilience against a slow or busy logger. A poll is 9+ requests on one
// connection and used to be thrown away whole at the first lost reply.
// - kBlockAttempts: tries per register block for a reply that is merely late,
//   garbled or empty (never for a Modbus exception or a closed socket).
// - kRetryBudgetMs: no further retries once the poll has run this long, so a
//   dead logger cannot hold the worker for minutes.
// - kConnectAttempts: tries to open the TCP connection.
// - kQuickRetryMs / kQuickRetries: after a failed poll the next one comes this
//   soon instead of after the full read interval, for the first few failures
//   in a row only (a logger that stays down is polled at the normal pace).
constexpr uint8_t kBlockAttempts = 3;
constexpr uint32_t kRetryPauseMs = 300;
constexpr uint32_t kRetryBudgetMs = 15000;
constexpr uint8_t kConnectAttempts = 2;
constexpr uint32_t kConnectPauseMs = 500;
constexpr uint32_t kQuickRetryMs = 5000;
constexpr uint16_t kQuickRetries = 3;

void setStatus(PollResult &out, const char *text)
{
  strlcpy(out.status, text, sizeof(out.status));
}

void describeFailure(const solarman::ParseResult &r, PollResult &out)
{
  switch (r.status)
  {
  case FrameStatus::BAD_LENGTH:
    setStatus(out, "trama do logger inválida");
    break;
  case FrameStatus::BAD_CHECKSUM:
    setStatus(out, "checksum inválido");
    break;
  case FrameStatus::BAD_SERIAL:
    setStatus(out, "número de série errado");
    break;
  case FrameStatus::NO_MODBUS:
    setStatus(out, "inversor não respondeu ao logger");
    break;
  case FrameStatus::BAD_MODBUS_CRC:
    setStatus(out, "CRC Modbus inválido");
    break;
  case FrameStatus::MODBUS_EXCEPTION:
    snprintf(out.status, sizeof(out.status), "exceção Modbus %u",
             static_cast<unsigned int>(r.exceptionCode));
    break;
  case FrameStatus::BAD_MODBUS_FRAME:
  default:
    setStatus(out, "resposta Modbus inválida");
    break;
  }
}

// Sends one read request and waits for its reply on the open connection.
// Heartbeats, stale replies and line noise are dropped; anything malformed
// that does claim to be our reply ends the poll.
// `retryable` (optional) is set when a failure is worth repeating on the same
// connection: no reply in time, an empty reply, or a damaged one.
bool readBlock(WiFiClient &client, const PollRequest &job,
               const solarman::RegisterBlock &block, uint16_t *registers,
               PollResult &out, bool *retryable = nullptr)
{
  if (retryable != nullptr)
    *retryable = false;
  uint8_t request[solarman::kRequestFrameSize];
  const uint8_t seq = ++sequence;
  const size_t requestLength = solarman::buildReadRequest(
      request, sizeof(request), job.loggerSerial, seq, job.slaveId,
      block.start, block.count);
  if (requestLength == 0)
  {
    setStatus(out, "pedido inválido");
    return false;
  }
  // Whatever is still buffered (a late reply, a heartbeat) predates this request.
  while (client.available() > 0)
    client.read();
  if (client.write(request, requestLength) != requestLength)
  {
    setStatus(out, "falha ao enviar ao logger");
    return false;
  }

  const solarman::ExpectedReply expected{job.loggerSerial, seq, job.slaveId,
                                         block.count};
  uint8_t buffer[solarman::kMaxFrameSize];
  size_t buffered = 0;
  size_t skipRemaining = 0; // tail of a skipped frame still in flight
  const uint32_t started = millis();
  while (millis() - started < kReadTimeoutMs)
  {
    const int available = client.available();
    if (available <= 0)
    {
      if (!client.connected())
      {
        setStatus(out, "o logger fechou a ligação");
        return false;
      }
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }
    if (skipRemaining > 0)
    {
      uint8_t scratch[32];
      size_t chunk = skipRemaining < sizeof(scratch) ? skipRemaining : sizeof(scratch);
      if (chunk > static_cast<size_t>(available))
        chunk = available;
      const int dropped = client.read(scratch, chunk);
      if (dropped > 0)
        skipRemaining -= dropped;
      continue;
    }
    size_t room = sizeof(buffer) - buffered;
    if (room > static_cast<size_t>(available))
      room = available;
    const int got = client.read(buffer + buffered, room);
    if (got > 0)
      buffered += got;

    while (buffered > 0)
    {
      const solarman::ParseResult r =
          solarman::parseReadResponse(buffer, buffered, expected, registers);
      if (r.status == FrameStatus::OK)
        return true;
      if (r.status == FrameStatus::NEED_MORE)
        break;
      if (solarman::isFatal(r.status))
      {
        describeFailure(r, out);
        if (retryable != nullptr)
          *retryable = r.status == FrameStatus::BAD_LENGTH ||
                       r.status == FrameStatus::BAD_CHECKSUM ||
                       r.status == FrameStatus::NO_MODBUS ||
                       r.status == FrameStatus::BAD_MODBUS_CRC ||
                       r.status == FrameStatus::BAD_MODBUS_FRAME;
        return false;
      }
      // SKIPPED / RESYNC / STALE_SEQUENCE: drop it and look again.
      size_t drop = r.consumed;
      if (drop > buffered)
      {
        skipRemaining = drop - buffered;
        drop = buffered;
      }
      memmove(buffer, buffer + drop, buffered - drop);
      buffered -= drop;
    }
    // A full buffer always holds a complete frame (kMaxFrameSize bounds the
    // accepted length), so this only guards against a parser bug.
    if (buffered == sizeof(buffer))
      buffered = 0;
  }
  setStatus(out, "sem resposta do logger");
  if (retryable != nullptr)
    *retryable = true;
  return false;
}

// readBlock with a few more tries for a late, empty or damaged reply. A late
// reply to an earlier try is told apart by its sequence number and dropped.
bool readBlockRetry(WiFiClient &client, const PollRequest &job,
                    const solarman::RegisterBlock &block, uint16_t *registers,
                    PollResult &out, uint32_t pollStarted)
{
  for (uint8_t attempt = 1;; attempt++)
  {
    out.status[0] = 0;
    bool retryable = false;
    if (readBlock(client, job, block, registers, out, &retryable))
      return true;
    if (!retryable || attempt >= kBlockAttempts ||
        millis() - pollStarted >= kRetryBudgetMs || !client.connected())
      return false;
    vTaskDelay(pdMS_TO_TICKS(kRetryPauseMs));
  }
}

// Reads the best-effort blocks that follow the figures on the same connection:
// run state, relay, alarms and faults, and the serial number when asked for.
// A logger or an inverter firmware that refuses them costs these fields,
// never the poll.
void readExtras(WiFiClient &client, const PollRequest &job, PollResult &out);

// One board reads one inverter as a rule; with more they share this, which
// only spaces the retries of a GEN read that fails.
solarman::ReadBackoff genBackoff;

// The GEN port's own registers, only while the port is in use (SolarmanV5.h):
// best effort, like the status read.
void readGen(WiFiClient &client, const PollRequest &job, PollResult &out)
{
  if (!solarman::deyeWantsGen(job.model, out.reading.detail,
                              out.hasInverterState ? &out.inverterState : nullptr) ||
      !genBackoff.due())
    return;
  PollResult ignored;
  uint16_t registers[solarman::kMaxDeyeGenRegisters];
  size_t blockCount = 0;
  const solarman::RegisterBlock *blocks = solarman::deyeGenBlocks(job.model, blockCount);
  size_t offset = 0;
  bool ok = true;
  for (size_t i = 0; ok && i < blockCount; i++)
  {
    ok = offset + blocks[i].count <= solarman::kMaxDeyeGenRegisters &&
         readBlock(client, job, blocks[i], registers + offset, ignored);
    offset += blocks[i].count;
  }
  genBackoff.result(ok);
  if (ok)
    solarman::decodeDeyeGen(job.model, registers, offset, out.reading.detail, out.inverterState);
}

void readExtras(WiFiClient &client, const PollRequest &job, PollResult &out)
{
  // Scratch for the failure text these reads do not report.
  PollResult ignored;
  uint16_t statusRegisters[solarman::kMaxDeyeStatusRegisters];
  size_t blockCount = 0;
  const solarman::RegisterBlock *statusBlocks = solarman::deyeStatusBlocks(job.model, blockCount);
  size_t statusOffset = 0;
  bool statusOk = true;
  for (size_t i = 0; statusOk && i < blockCount; i++)
  {
    statusOk = statusOffset + statusBlocks[i].count <= solarman::kMaxDeyeStatusRegisters &&
               readBlock(client, job, statusBlocks[i], statusRegisters + statusOffset, ignored);
    statusOffset += statusBlocks[i].count;
  }
  out.hasInverterState = statusOk && solarman::decodeDeyeStatus(job.model, statusRegisters,
                                                                statusOffset, out.inverterState);
  if (job.readSerial)
  {
    uint16_t serial[solarman::kDeyeSerialBlock.count];
    if (readBlock(client, job, solarman::kDeyeSerialBlock, serial, ignored))
      solarman::decodeDeyeSerial(serial, solarman::kDeyeSerialBlock.count, out.inverterSerial);
  }
}

void runPoll(const PollRequest &job, PollResult &out)
{
  memset(&out, 0, sizeof(out));
  WiFiClient client;
  const uint32_t pollStarted = millis();
  bool connected = false;
  for (uint8_t attempt = 0; attempt < kConnectAttempts && !connected; attempt++)
  {
    if (attempt > 0)
      vTaskDelay(pdMS_TO_TICKS(kConnectPauseMs));
    connected = client.connect(job.host, solarman::kLoggerPort, kConnectTimeoutMs);
  }
  if (!connected)
  {
    setStatus(out, "logger inacessível");
    return;
  }
  client.setNoDelay(true);

  // One connection for the whole cycle: the logger serves a single client
  // slowly, and reconnecting per block multiplies the handshakes.
  uint16_t registers[solarman::kMaxDeyeRegisters];
  size_t blockCount = 0;
  const solarman::RegisterBlock *blocks = solarman::deyeBlocks(job.model, blockCount);
  size_t offset = 0;
  for (size_t i = 0; i < blockCount; i++)
  {
    if (offset + blocks[i].count > solarman::kMaxDeyeRegisters ||
        !readBlockRetry(client, job, blocks[i], registers + offset, out, pollStarted))
    {
      if (out.status[0] == 0)
        setStatus(out, "mapa de registos inválido");
      client.stop();
      return;
    }
    offset += blocks[i].count;
  }
  // Decoded before the connection closes: the figures say whether the GEN
  // port's own registers are worth one more request.
  if (!solarman::decodeDeye(job.model, registers, offset, out.reading))
  {
    client.stop();
    setStatus(out, "mapa de registos inválido");
    return;
  }
  readExtras(client, job, out);
  readGen(client, job, out);
  client.stop();
  out.ok = true;
  setStatus(out, "OK");
}

void workerTask(void *)
{
  for (;;)
  {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (phase.load(std::memory_order_acquire) != QUEUED)
      continue;
    phase.store(RUNNING, std::memory_order_release);
    const PollRequest job = pending;
    PollResult out;
    const uint32_t started = millis();
    runPoll(job, out);
    out.durationMs = millis() - started;
#ifdef DEBUG_ONOFRE
    Log.notice("deye: poll %l ms, stack left %u" CR, static_cast<long>(out.durationMs),
               static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
#endif
    finished = out;
    finishedAt = millis();
    phase.store(DONE, std::memory_order_release);
  }
}
} // namespace

void defaultSettings(Settings &settings)
{
  memset(&settings, 0, sizeof(settings));
  settings.model = static_cast<uint8_t>(solarman::DeyeModel::THREE_PHASE);
  settings.slaveId = 1;
  settings.delayRead = constantsConfig::deyeReadDelay;
}

void settingsOf(const Sensor &sensor, Settings &settings)
{
  strlcpy(settings.host, sensor.deyeHost, sizeof(settings.host));
  settings.loggerSerial = sensor.deyeSerial;
  settings.model = sensor.deyeModel;
  settings.slaveId = sensor.deyeSlaveId;
  settings.delayRead = sensor.delayRead;
}

void applySettings(const Settings &settings, Sensor &sensor)
{
  strlcpy(sensor.deyeHost, settings.host, sizeof(sensor.deyeHost));
  sensor.deyeSerial = settings.loggerSerial;
  sensor.deyeModel = settings.model;
  sensor.deyeSlaveId = settings.slaveId;
  sensor.delayRead = settings.delayRead;
  sensor.deyeInverterSerial[0] = 0; // maybe another inverter: read it again
}

bool readSettings(JsonVariantConst json, Settings &settings)
{
  JsonVariantConst host = json["deyeHost"];
  if (!host.isNull())
  {
    if (!host.is<const char *>() || !solarman::validLoggerHost(host.as<const char *>()))
      return false;
    strlcpy(settings.host, host.as<const char *>(), sizeof(settings.host));
  }
  JsonVariantConst serial = json["deyeSerial"];
  if (!serial.isNull())
  {
    // The stick prints it in decimal and it uses all 32 bits (2712345678...).
    if (!serial.is<uint32_t>() || serial.as<uint32_t>() == 0)
      return false;
    settings.loggerSerial = serial.as<uint32_t>();
  }
  JsonVariantConst model = json["deyeModel"];
  if (!model.isNull())
  {
    solarman::DeyeModel parsed;
    if (!model.is<const char *>() ||
        !solarman::deyeModelFromText(model.as<const char *>(), parsed))
      return false;
    settings.model = static_cast<uint8_t>(parsed);
  }
  JsonVariantConst slave = json["deyeSlaveId"];
  if (!slave.isNull())
  {
    // 1..247 are the Modbus unicast addresses.
    if (!slave.is<unsigned int>() || slave.as<unsigned int>() < 1 ||
        slave.as<unsigned int>() > 247)
      return false;
    settings.slaveId = static_cast<uint8_t>(slave.as<unsigned int>());
  }
  JsonVariantConst delay = json["delayRead"];
  if (!delay.isNull())
  {
    if (!delay.is<unsigned long>() ||
        delay.as<unsigned long>() < constantsConfig::deyeMinReadDelay ||
        delay.as<unsigned long>() > constantsConfig::deyeMaxReadDelay)
      return false;
    settings.delayRead = delay.as<unsigned long>();
  }
  return settings.host[0] != 0 && settings.loggerSerial != 0 &&
         (settings.model == static_cast<uint8_t>(solarman::DeyeModel::SINGLE_PHASE) ||
          settings.model == static_cast<uint8_t>(solarman::DeyeModel::THREE_PHASE));
}

void writeSettings(const Settings &settings, JsonObject out)
{
  // Pointers, not arrays: see deyeble::writeSettings (ArduinoJson 7 links a
  // const char array by address and full length instead of copying it).
  out["deyeHost"] = static_cast<const char *>(settings.host);
  out["deyeSerial"] = settings.loggerSerial;
  out["deyeModel"] = solarman::deyeModelText(static_cast<solarman::DeyeModel>(settings.model));
  out["deyeSlaveId"] = settings.slaveId;
}

StartResult startPoll(const char *who, const PollRequest &request)
{
  if (heldForUpdate.load(std::memory_order_acquire))
    return StartResult::BUSY;
  const uint8_t now = phase.load(std::memory_order_acquire);
  if (now == QUEUED || now == RUNNING)
    return StartResult::BUSY;
  if (now == DONE && strcmp(owner, who) != 0 &&
      millis() - finishedAt < kAbandonedResultMs)
    return StartResult::BUSY;
  if (worker == nullptr &&
      xTaskCreate(workerTask, "Deye-Solarman", kWorkerStackBytes, nullptr,
                  tskIDLE_PRIORITY + 1, &worker) != pdPASS)
  {
    worker = nullptr;
    return StartResult::FAILED;
  }
  strlcpy(owner, who, sizeof(owner));
  pending = request;
  phase.store(QUEUED, std::memory_order_release);
  xTaskNotifyGive(worker);
  return StartResult::STARTED;
}

bool holdForUpdate(uint32_t waitMs)
{
  heldForUpdate.store(true, std::memory_order_release);
  const uint32_t started = millis();
  for (;;)
  {
    const uint8_t now = phase.load(std::memory_order_acquire);
    if (now != QUEUED && now != RUNNING)
      return true;
    if (millis() - started >= waitMs)
      return false;
    delay(20);
  }
}

bool pollInFlight(const char *who)
{
  const uint8_t now = phase.load(std::memory_order_acquire);
  return (now == QUEUED || now == RUNNING) && strcmp(owner, who) == 0;
}

bool takeResult(const char *who, PollResult &result)
{
  if (phase.load(std::memory_order_acquire) != DONE || strcmp(owner, who) != 0)
    return false;
  result = finished;
  phase.store(IDLE, std::memory_order_release);
  return true;
}
} // namespace deye

void Sensor::deyeSolarmanLoop()
{
  deye::PollResult result;
  if (deye::takeResult(uniqueId, result))
  {
    publishDeyeState(result);
    return;
  }
  if (deye::pollInFlight(uniqueId) || lastRead + delayRead >= millis())
    return;

  deye::PollRequest request{};
  strlcpy(request.host, deyeHost, sizeof(request.host));
  request.loggerSerial = deyeSerial;
  request.model = static_cast<solarman::DeyeModel>(deyeModel);
  request.slaveId = deyeSlaveId;
  request.readSerial = deyeInverterSerial[0] == 0;
  switch (deye::startPoll(uniqueId, request))
  {
  case deye::StartResult::STARTED:
    lastRead = millis();
    break;
  case deye::StartResult::BUSY:
    break; // another inverter feature is polling; the next pass retries
  case deye::StartResult::FAILED:
    lastRead = millis();
    memset(&result, 0, sizeof(result));
    strlcpy(result.status, "sem memória para o leitor", sizeof(result.status));
    publishDeyeState(result);
    break;
  }
}

namespace
{
template <typename T>
void addPhases(JsonObject out, const char *key, const T *values, uint8_t count)
{
  JsonArray array = out[key].to<JsonArray>();
  for (uint8_t i = 0; i < count; i++)
    array.add(values[i]);
}

// Everything else the poll read, in one compact object: a flat key per figure
// would take the message past twice the size. Phase arrays are L1, L2(, L3);
// "today"/"total" follow solarman::DeyeCounter (production, load, bought,
// sold, battery charge, battery discharge). Home Assistant's entities read
// these by index (see HomeAssistantMqttDiscovery.cpp).
void addDeyeDetail(JsonObject out, const solarman::DeyeDetail &d)
{
  // The GEN counter (the last one) only when the port is in use: a seventh
  // "total" is how the panel and the apps know to show it.
  const uint8_t counters = d.hasGen ? solarman::kDeyeCounters : solarman::kDeyeCounters - 1;
  addPhases(out, "today", d.today, counters);
  // 1P: today's GEN energy is one of the optional registers.
  if (d.hasGen && d.genPhases == 1 && !d.hasGenExtras)
    out["today"][solarman::COUNTER_GEN] = nullptr;
  addPhases(out, "total", d.total, counters);
  const double temperatures[] = {d.dcTemperature, d.acTemperature, d.batteryTemperature};
  addPhases(out, "temp", temperatures, 3);
  addPhases(out, "gridV", d.gridVoltage, d.phases);
  addPhases(out, "gridP", d.gridPower, d.phases);
  out["gridW"] = d.gridPowerTotal;
  if (d.hasInternalCt)
    out["ctInt"] = d.internalCtPower;
  addPhases(out, "ctP", d.externalCtPower, d.phases);
  out["ctW"] = d.externalCtPowerTotal;
  addPhases(out, "outV", d.outputVoltage, d.phases);
  addPhases(out, "invP", d.inverterPower, d.phases);
  out["invW"] = d.inverterPowerTotal;
  out["outHz"] = d.outputFrequency;
  if (d.hasUps)
    out["ups"] = d.upsPower;
  addPhases(out, "loadV", d.loadVoltage, d.phases);
  addPhases(out, "loadP", d.loadPower, d.phases);
  // 3P: live GEN figures come from the optional registers; without them the
  // counters above still stand.
  if (d.hasGen && (d.genPhases == 1 || d.hasGenExtras))
  {
    addPhases(out, "genV", d.genVoltage, d.genPhases);
    if (d.genPhases == 3)
      addPhases(out, "genP", d.genPower, 3);
    out["genW"] = d.genPowerTotal;
  }
  addPhases(out, "pvP", d.pvPower, solarman::kDeyeMppts);
  addPhases(out, "pvV", d.pvVoltage, solarman::kDeyeMppts);
  addPhases(out, "pvI", d.pvCurrent, solarman::kDeyeMppts);
}
} // namespace

void Sensor::publishDeyeState(const deye::PollResult &result)
{
  // Count the failure before reporting it, so the payload carries this one.
  // The device log gets the transitions only: a logger that stays offline
  // would otherwise fill it with the same line every minute.
  if (!result.ok)
  {
    if (!deyeLastFailed)
      deviceLog("deye %s: %s", uniqueId, result.status);
    setError();
    if (deyeFailStreak < UINT16_MAX)
      deyeFailStreak++;
    // The first few failures in a row are retried soon rather than after the
    // whole read interval; a logger that stays down is polled at the normal pace.
    // (Unsigned arithmetic: lastRead + delayRead then lands kQuickRetryMs ahead.)
    if (deyeFailStreak <= deye::kQuickRetries && delayRead > deye::kQuickRetryMs)
      lastRead = millis() + deye::kQuickRetryMs - delayRead;
  }
  else
  {
    if (deyeLastFailed)
      deviceLog("deye %s: leitura recuperada", uniqueId);
    deyeFailStreak = 0;
  }
  deyeLastFailed = !result.ok;
  if (result.ok && result.reading.detail.hasGen && !deyeGenSeen)
  {
    deyeGenSeen = true;
    addToHomeAssistant(*this);
  }

  JsonDocument doc;
  JsonObject obj = doc.to<JsonObject>();
  // The cloud recognises this message by the "inverter" key and splits it
  // into its four meters (load, solar, grid, battery).
  obj["inverter"] = "DEYE";
  if (result.ok)
  {
    const solarman::DeyeReading &r = result.reading;
    obj["model"] = solarman::deyeModelText(static_cast<solarman::DeyeModel>(deyeModel));
    obj["power"] = r.load;
    obj["pv"] = r.pv;
    obj["grid"] = r.grid;
    obj["batteryPower"] = r.batteryPower;
    obj["soc"] = r.soc;
    obj["batteryVoltage"] = r.batteryVoltage;
    obj["batteryCurrent"] = r.batteryCurrent;
    obj["voltage"] = r.gridVoltage;
    obj["frequency"] = r.frequency;
    obj["powerImport"] = r.energyImport;
    obj["powerExport"] = r.energyExport;
    obj["production"] = r.production;
    if (result.hasInverterState)
    {
      // Additive: a stopped inverter reads load 0 and CT 0, which on their own
      // look like a quiet house. runState says which it is (0 standby,
      // 1 self-check, 2 normal, 3 alarm, 4 fault); "faults" lists the active
      // Fxx codes and the raw words keep anything the list cannot name.
      const solarman::DeyeStatus &s = result.inverterState;
      obj["runState"] = s.runState;
      JsonArray alarm = obj["alarmWords"].to<JsonArray>();
      for (uint16_t word : s.alarm)
        alarm.add(word);
      JsonArray fault = obj["faultWords"].to<JsonArray>();
      for (uint16_t word : s.fault)
        fault.add(word);
      uint8_t codes[16];
      const size_t n = solarman::deyeFaultCodes(s, codes, sizeof(codes));
      JsonArray faults = obj["faults"].to<JsonArray>();
      for (size_t i = 0; i < n; i++)
        faults.add(codes[i]);
      obj["gridRelay"] = s.gridRelay;
      if (r.detail.hasGen && s.hasGenRelay)
        obj["genRelay"] = s.genRelay;
    }
    // Run state stays "normal" while the inverter is off grid on overvoltage;
    // this is the flag that tells.
    bool gridStop = false;
    if (solarman::deyeGridStop(r, result.hasInverterState ? &result.inverterState : nullptr, gridStop))
      obj["gridStop"] = gridStop;
    addDeyeDetail(obj["detail"].to<JsonObject>(), r.detail);
  }
  if (result.inverterSerial[0] != 0)
    strlcpy(deyeInverterSerial, result.inverterSerial, sizeof(deyeInverterSerial));
  if (deyeInverterSerial[0] != 0)
    obj["serial"] = deyeInverterSerial;
  if (result.durationMs != 0)
    obj["pollMs"] = result.durationMs;
#ifdef DEYE_BLE_SUPPORT
  if (result.logger[0] != 0)
    obj["logger"] = result.logger;
#endif
  obj["status"] = result.status;
  obj["errorCount"] = errorCounter;
  // errorCount is every failure since boot; failStreak is the ones in a row.
  obj["failStreak"] = deyeFailStreak;
  state.clear();
  serializeJson(obj, state);
  // A failed poll carries no figures. Sent to Home Assistant it turned every
  // inverter entity unknown until the next good read (the wall panel's solar
  // card dropped to 0 for that minute); there the last good values stand, and
  // discovery's expire_after marks them unknown once the failures last. The
  // cloud and the web panel still get the status and the error count.
  if (result.ok)
    notifyState();
  else
    notifyStateExceptLocalMqtt();
#ifdef DEBUG_ONOFRE
  Log.notice("%s %s " CR, tags::sensors, state.c_str());
#endif
}
#endif
