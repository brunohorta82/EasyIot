#ifdef DEYE_BLE_SUPPORT
#include "DeyeBle.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <NimBLEDevice.h>
#ifdef ONOFRE_PROV_STARTS_BT_CONTROLLER
#include "esp_bt.h"
#endif
#include <freertos/stream_buffer.h>
#include <atomic>
#include <string.h>
#include "Sensors.h"
#ifdef DEBUG_ONOFRE
// NimBLE's porting layer and ArduinoLog both define LOG_LEVEL_INFO and
// LOG_LEVEL_ERROR with different values. NimBLE only needs its own inside its
// sources; in this file ArduinoLog's must win.
#undef LOG_LEVEL_INFO
#undef LOG_LEVEL_ERROR
#include "ConfigOnofre.h" // brings ArduinoLog for the debug build
#endif

namespace deyeble
{
namespace
{
// One poll at a time for the whole device, with the same hand-over as the
// Wi-Fi driver: featuresTask is the only writer of QUEUED and the only reader
// of DONE; the worker owns RUNNING and DONE.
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
deye::PollResult finished{};
uint32_t finishedAt = 0;
TaskHandle_t worker = nullptr;
// Set once an update starts; never cleared, the board restarts after it.
std::atomic<bool> heldForUpdate{false};

constexpr uint32_t kAbandonedResultMs = 10000;
// NimBLE's blocking calls (scan, connect, discovery) run their state machine
// on the host task but still need a reasonable stack on the caller.
// A poll peaks at about 3.3 KB (bench, C6, two ~700-byte PollResults).
constexpr uint32_t kWorkerStackBytes = 8192;
// The Bluetooth stack is started only once a poll needs it, and only with this
// much internal heap free: Wi-Fi, the cloud's TLS and the web panel come first.
constexpr uint32_t kMinFreeHeapForBle = 50000;
// Notifications land here from NimBLE's host task; the worker drains them.
constexpr size_t kRxBufferBytes = 1024;

// Radio state, owned by the worker task.
NimBLEClient *client = nullptr;
StreamBufferHandle_t rx = nullptr;
NimBLERemoteCharacteristic *txChar = nullptr;
bool txWithResponse = true;
// The logger found by the last scan, and the settings that found it: the next
// poll with the same settings connects straight away.
bool haveTarget = false;
NimBLEAddress target;
char targetText[kAddressTextSize] = {0};
char targetAddressSetting[kAddressTextSize] = {0};
char targetNameSetting[kMaxNameLength + 1] = {0};
uint32_t lastPollEnd = 0;
uint32_t keepIdleLimit = 0; // 0 = the link is not meant to stay up

void setStatus(deye::PollResult &out, const char *text)
{
  strlcpy(out.status, text, sizeof(out.status));
#ifdef DEBUG_ONOFRE
  Log.notice("%s deye-ble: %s" CR, tags::sensors, text);
#endif
}

void onNotify(NimBLERemoteCharacteristic *, uint8_t *data, size_t length, bool)
{
  if (rx != nullptr && length > 0)
    xStreamBufferSend(rx, data, length, 0);
}

void disconnectLogger()
{
  txChar = nullptr;
  if (client == nullptr || !client->isConnected())
    return;
  client->disconnect();
  // The stick accepts the next client only once this link is really gone.
  const uint32_t started = millis();
  while (client->isConnected() && millis() - started < 3000)
    vTaskDelay(pdMS_TO_TICKS(20));
}

bool ensureStack(deye::PollResult &out)
{
  if (client != nullptr)
    return true;
  if (ESP.getFreeHeap() < kMinFreeHeapForBle)
  {
    setStatus(out, "memória insuficiente para o Bluetooth");
    return false;
  }
  if (rx == nullptr)
    rx = xStreamBufferCreate(kRxBufferBytes, 1);
  if (rx == nullptr)
  {
    setStatus(out, "memória insuficiente para o Bluetooth");
    return false;
  }
#ifdef ONOFRE_PROV_STARTS_BT_CONTROLLER
  // CoreWiFi brings the radio controller up at every boot for WiFiProv, also
  // when the board is already provisioned and no provisioning runs; and when a
  // provisioning session ends, protocomm stops the host but leaves the
  // controller enabled. NimBLEDevice::init() always initialises the controller
  // itself and fails on one that is already up, so hand it back idle first,
  // unless the host is still running for an active provisioning session.
  if (!NimBLEDevice::isInitialized() && esp_bt_controller_get_status() != ESP_BT_CONTROLLER_STATUS_IDLE)
  {
    if (ble_hs_is_enabled())
    {
      setStatus(out, "Bluetooth ocupado com a configuração do Wi-Fi");
      return false;
    }
    if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_ENABLED)
      esp_bt_controller_disable();
    if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_INITED)
      esp_bt_controller_deinit();
  }
#endif
  if (!NimBLEDevice::isInitialized() && !NimBLEDevice::init(""))
  {
    setStatus(out, "Bluetooth indisponível");
    return false;
  }
  // A 14-register reply is 72 characters of text: ask for an MTU that carries
  // it in one notification (the reassembly copes when the stick sends less).
  NimBLEDevice::setMTU(185);
  client = NimBLEDevice::createClient();
  if (client == nullptr)
  {
    setStatus(out, "Bluetooth indisponível");
    return false;
  }
  client->setConnectTimeout(kConnectTimeoutMs);
  return true;
}

// Scans for the logger: by address when one is configured, otherwise by the
// advertised name or service (deyeble::advertisementMatches). The strongest
// match wins. Scanning first, even with a known address, also learns whether
// the stick uses a public or a random address, which a bare MAC cannot say.
bool findLogger(const PollRequest &job, deye::PollResult &out)
{
  NimBLEScan *scan = NimBLEDevice::getScan();
  scan->setActiveScan(true);
  scan->setInterval(100);
  scan->setWindow(100);
  NimBLEScanResults results = scan->getResults(kScanMs, false);
  const NimBLEUUID service(kServiceUuid);
  int bestRssi = -1000;
  bool found = false;
  for (int i = 0; i < results.getCount(); i++)
  {
    const NimBLEAdvertisedDevice *device = results.getDevice(i);
    if (device == nullptr)
      continue;
    const std::string address = device->getAddress().toString();
#ifdef DEBUG_ONOFRE
    // Bring-up aid: what each device in range advertises, so the logger's
    // name and service can be checked against advertisementMatches().
    Log.notice("%s deye-ble: seen %s rssi %d name '%s'%s" CR, tags::sensors,
               address.c_str(), device->getRSSI(), device->getName().c_str(),
               device->isAdvertisingService(service) ? " +0x0922" : "");
#endif
    const bool match = job.address[0] != 0
                           ? sameAddress(address.c_str(), job.address)
                           : advertisementMatches(device->getName().c_str(),
                                                  device->isAdvertisingService(service),
                                                  job.name);
    if (match && device->getRSSI() > bestRssi)
    {
      bestRssi = device->getRSSI();
      target = device->getAddress();
      normaliseAddress(address.c_str(), targetText);
      found = true;
    }
  }
  scan->clearResults();
  if (!found)
  {
    // Connected to the Deye app (or to another reader) the stick stops
    // advertising, which looks exactly like a stick out of range.
    setStatus(out, "logger não encontrado");
    return false;
  }
  haveTarget = true;
  strlcpy(targetAddressSetting, job.address, sizeof(targetAddressSetting));
  strlcpy(targetNameSetting, job.name, sizeof(targetNameSetting));
  return true;
}

bool connectLogger(deye::PollResult &out)
{
  if (!client->connect(target, true, false, true))
  {
    // Rescan next time: the stick may have moved to another address type or
    // is simply busy with another client.
    haveTarget = false;
    setStatus(out, "sem ligação ao logger");
    return false;
  }
  NimBLERemoteService *service = client->getService(NimBLEUUID(kServiceUuid));
  NimBLERemoteCharacteristic *notify =
      service ? service->getCharacteristic(NimBLEUUID(kNotifyUuid)) : nullptr;
  NimBLERemoteCharacteristic *write =
      service ? service->getCharacteristic(NimBLEUUID(kWriteUuid)) : nullptr;
  if (notify == nullptr || write == nullptr)
  {
    disconnectLogger();
    haveTarget = false; // whatever answered, it is not a Deye logger
    setStatus(out, "o dispositivo não é um logger Deye");
    return false;
  }
  const bool subscribed = notify->canNotify()
                              ? notify->subscribe(true, onNotify)
                              : notify->subscribe(false, onNotify);
  if (!subscribed)
  {
    disconnectLogger();
    setStatus(out, "o logger recusou as notificações");
    return false;
  }
  txChar = write;
  // Mirrors ESPHome's choice: acknowledged writes when the stick offers them.
  txWithResponse = write->canWrite();
#ifdef DEBUG_ONOFRE
  Log.notice("%s deye-ble: connected to %s, MTU %d" CR, tags::sensors, targetText,
             client->getMTU());
#endif
  vTaskDelay(pdMS_TO_TICKS(kSettleMs));
  return true;
}

// Sends one request of at most kMaxRegistersPerRead registers and waits for
// its reply. A well-formed reply of another size is a late answer to an
// earlier request and is skipped.
bool readChunk(const PollRequest &job, uint16_t start, uint16_t count,
               uint16_t *registers, deye::PollResult &out)
{
  char command[kCommandCapacity];
  const size_t length = buildReadCommand(command, sizeof(command), job.slaveId, start, count);
  if (length == 0 || txChar == nullptr)
  {
    setStatus(out, "pedido inválido");
    return false;
  }
  ReplyAssembler reply;
  xStreamBufferReset(rx);
  if (!txChar->writeValue(reinterpret_cast<const uint8_t *>(command), length, txWithResponse))
  {
    setStatus(out, "falha ao enviar ao logger");
    return false;
  }
  const uint32_t started = millis();
  uint8_t chunk[64];
  while (millis() - started < kReplyTimeoutMs)
  {
    if (!client->isConnected())
    {
      setStatus(out, "o logger desligou-se");
      return false;
    }
    const size_t got = xStreamBufferReceive(rx, chunk, sizeof(chunk), pdMS_TO_TICKS(50));
    if (got == 0)
      continue;
    const ReplyStatus status = reply.feed(chunk, got);
    if (status == ReplyStatus::NEED_MORE)
      continue;
    if (status == ReplyStatus::REFUSED)
    {
      setStatus(out, "o logger recusou o pedido");
      return false;
    }
    if (status != ReplyStatus::OK)
    {
      setStatus(out, "resposta do logger inválida");
      return false;
    }
    uint8_t exceptionCode = 0;
    switch (parseReadReply(reply.bytes(), reply.length(), job.slaveId, count,
                           registers, exceptionCode))
    {
    case ModbusStatus::OK:
      return true;
    case ModbusStatus::OTHER_SIZE:
      reply.reset();
      continue;
    case ModbusStatus::BAD_CRC:
      setStatus(out, "CRC Modbus inválido");
      return false;
    case ModbusStatus::EXCEPTION:
      snprintf(out.status, sizeof(out.status), "exceção Modbus %u",
               static_cast<unsigned int>(exceptionCode));
      return false;
    case ModbusStatus::BAD_FRAME:
    default:
      setStatus(out, "resposta Modbus inválida");
      return false;
    }
  }
  setStatus(out, "sem resposta do logger");
  return false;
}

// One register block of the shared map, split into requests the stick takes.
bool readBlock(const PollRequest &job, const solarman::RegisterBlock &block,
               uint16_t *registers, deye::PollResult &out)
{
  uint16_t done = 0;
  while (done < block.count)
  {
    uint16_t count = block.count - done;
    if (count > kMaxRegistersPerRead)
      count = kMaxRegistersPerRead;
    if (!readChunk(job, block.start + done, count, registers + done, out))
      return false;
    done += count;
  }
  return true;
}

// Spaces the retries of a GEN read that keeps failing (SolarmanV5.h).
solarman::ReadBackoff genBackoff;

void runPoll(const PollRequest &job, deye::PollResult &out)
{
  memset(&out, 0, sizeof(out));
  if (!ensureStack(out))
    return;
  // Settings changed since the logger was found: forget it.
  if (haveTarget && (strcmp(job.address, targetAddressSetting) != 0 ||
                     strcmp(job.name, targetNameSetting) != 0))
  {
    disconnectLogger();
    haveTarget = false;
  }
  if (!client->isConnected() || txChar == nullptr)
  {
    txChar = nullptr;
    if (!haveTarget && !findLogger(job, out))
      return;
    if (!connectLogger(out))
      return;
  }
  strlcpy(out.logger, targetText, sizeof(out.logger));

  uint16_t registers[solarman::kMaxDeyeRegisters];
  size_t blockCount = 0;
  const solarman::RegisterBlock *blocks = solarman::deyeBlocks(job.model, blockCount);
  size_t offset = 0;
  for (size_t i = 0; i < blockCount; i++)
  {
    if (offset + blocks[i].count > solarman::kMaxDeyeRegisters ||
        !readBlock(job, blocks[i], registers + offset, out))
    {
      if (out.status[0] == 0)
        setStatus(out, "mapa de registos inválido");
      // A failed exchange leaves the stick in an unknown state: start the
      // next poll from a fresh connection.
      disconnectLogger();
      return;
    }
    offset += blocks[i].count;
  }

  // Decoded here: the figures say whether the GEN port is worth one more
  // request on a stick that is slow to answer each one.
  const bool decoded = solarman::decodeDeye(job.model, registers, offset, out.reading);

  // Run state, relay and alarm/fault words, then the serial number when asked
  // for: a best effort that never fails the poll.
  deye::PollResult ignored; // scratch for the failure text
  uint16_t statusRegisters[solarman::kMaxDeyeStatusRegisters];
  const solarman::RegisterBlock *statusBlocks = solarman::deyeStatusBlocks(job.model, blockCount);
  size_t statusOffset = 0;
  bool statusOk = true;
  for (size_t i = 0; statusOk && i < blockCount; i++)
  {
    statusOk = statusOffset + statusBlocks[i].count <= solarman::kMaxDeyeStatusRegisters &&
               readBlock(job, statusBlocks[i], statusRegisters + statusOffset, ignored);
    statusOffset += statusBlocks[i].count;
  }
  bool serialOk = true;
  if (statusOk && job.readSerial)
  {
    uint16_t serial[solarman::kDeyeSerialBlock.count];
    serialOk = readBlock(job, solarman::kDeyeSerialBlock, serial, ignored);
    if (serialOk)
      solarman::decodeDeyeSerial(serial, solarman::kDeyeSerialBlock.count, out.inverterSerial);
  }

  out.hasInverterState = decoded && statusOk &&
                         solarman::decodeDeyeStatus(job.model, statusRegisters, statusOffset,
                                                    out.inverterState);
  // The GEN port's own registers, only while it is in use (SolarmanV5.h).
  bool genOk = true;
  if (decoded && statusOk && serialOk &&
      solarman::deyeWantsGen(job.model, out.reading.detail,
                             out.hasInverterState ? &out.inverterState : nullptr) &&
      genBackoff.due())
  {
    uint16_t genRegisters[solarman::kMaxDeyeGenRegisters];
    const solarman::RegisterBlock *genBlocks = solarman::deyeGenBlocks(job.model, blockCount);
    size_t genOffset = 0;
    for (size_t i = 0; genOk && i < blockCount; i++)
    {
      genOk = genOffset + genBlocks[i].count <= solarman::kMaxDeyeGenRegisters &&
              readBlock(job, genBlocks[i], genRegisters + genOffset, ignored);
      genOffset += genBlocks[i].count;
    }
    genBackoff.result(genOk);
    if (genOk)
      solarman::decodeDeyeGen(job.model, genRegisters, genOffset, out.reading.detail,
                              out.inverterState);
  }

  // Read and disconnect: hand the stick back to the Deye cloud and app.
  if (!job.keepConnected || !statusOk || !serialOk || !genOk)
    disconnectLogger();

  if (!decoded)
  {
    setStatus(out, "mapa de registos inválido");
    return;
  }
  out.ok = true;
  setStatus(out, "OK");
}

void workerTask(void *)
{
  for (;;)
  {
    // While a kept link is up, wake once a second to drop it if the feature
    // stopped asking (removed, or switched to read-and-disconnect).
    const bool linkUp = client != nullptr && client->isConnected();
    if (ulTaskNotifyTake(pdTRUE, linkUp ? pdMS_TO_TICKS(1000) : portMAX_DELAY) == 0)
    {
      if (linkUp && (keepIdleLimit == 0 || millis() - lastPollEnd > keepIdleLimit))
        disconnectLogger();
      continue;
    }
    if (phase.load(std::memory_order_acquire) != QUEUED)
      continue;
    phase.store(RUNNING, std::memory_order_release);
    const PollRequest job = pending;
    deye::PollResult out;
    const uint32_t started = millis();
    runPoll(job, out);
    out.durationMs = millis() - started;
#ifdef DEBUG_ONOFRE
    Log.notice("deye-ble: poll %l ms, stack left %u" CR, static_cast<long>(out.durationMs),
               static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
#endif
    lastPollEnd = millis();
    keepIdleLimit = job.keepConnected ? job.idleDisconnectMs : 0;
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
  settings.keepConnected = false;
  settings.delayRead = constantsConfig::deyeReadDelay;
}

void settingsOf(const Sensor &sensor, Settings &settings)
{
  strlcpy(settings.address, sensor.deyeBleAddress, sizeof(settings.address));
  strlcpy(settings.name, sensor.deyeBleName, sizeof(settings.name));
  settings.model = sensor.deyeModel;
  settings.slaveId = sensor.deyeSlaveId;
  settings.keepConnected = sensor.deyeBleKeep;
  settings.delayRead = sensor.delayRead;
}

void applySettings(const Settings &settings, Sensor &sensor)
{
  strlcpy(sensor.deyeBleAddress, settings.address, sizeof(sensor.deyeBleAddress));
  strlcpy(sensor.deyeBleName, settings.name, sizeof(sensor.deyeBleName));
  sensor.deyeModel = settings.model;
  sensor.deyeSlaveId = settings.slaveId;
  sensor.deyeBleKeep = settings.keepConnected;
  sensor.delayRead = settings.delayRead;
  sensor.deyeInverterSerial[0] = 0; // maybe another logger: read it again
}

bool sameSettings(const Settings &a, const Settings &b)
{
  return strcmp(a.address, b.address) == 0 && strcmp(a.name, b.name) == 0 &&
         a.model == b.model && a.slaveId == b.slaveId &&
         a.keepConnected == b.keepConnected && a.delayRead == b.delayRead;
}

bool readSettings(JsonVariantConst json, Settings &settings)
{
  JsonVariantConst address = json["deyeBleAddress"];
  if (!address.isNull())
  {
    char normalised[kAddressTextSize];
    if (!address.is<const char *>() ||
        !normaliseAddress(address.as<const char *>(), normalised))
      return false;
    strlcpy(settings.address, normalised, sizeof(settings.address));
  }
  JsonVariantConst name = json["deyeBleName"];
  if (!name.isNull())
  {
    if (!name.is<const char *>() || !validNameFilter(name.as<const char *>()))
      return false;
    strlcpy(settings.name, name.as<const char *>(), sizeof(settings.name));
  }
  JsonVariantConst keep = json["deyeBleKeep"];
  if (!keep.isNull())
  {
    if (!keep.is<bool>())
      return false;
    settings.keepConnected = keep.as<bool>();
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
  return settings.model == static_cast<uint8_t>(solarman::DeyeModel::SINGLE_PHASE) ||
         settings.model == static_cast<uint8_t>(solarman::DeyeModel::THREE_PHASE);
}

void writeSettings(const Settings &settings, JsonObject out)
{
  // const char (&)[N] is stored by ArduinoJson 7 as a linked literal of N-1
  // bytes: the caller's Settings is a stack copy, so that pointer would dangle
  // and the padding past the terminator would be serialized. Pass a pointer so
  // the text up to its terminator is copied into the document.
  out["deyeBleAddress"] = static_cast<const char *>(settings.address);
  out["deyeBleName"] = static_cast<const char *>(settings.name);
  out["deyeBleKeep"] = settings.keepConnected;
  out["deyeModel"] = solarman::deyeModelText(static_cast<solarman::DeyeModel>(settings.model));
  out["deyeSlaveId"] = settings.slaveId;
}

deye::StartResult startPoll(const char *who, const PollRequest &request)
{
  if (heldForUpdate.load(std::memory_order_acquire))
    return deye::StartResult::BUSY;
  const uint8_t now = phase.load(std::memory_order_acquire);
  if (now == QUEUED || now == RUNNING)
    return deye::StartResult::BUSY;
  if (now == DONE && strcmp(owner, who) != 0 &&
      millis() - finishedAt < kAbandonedResultMs)
    return deye::StartResult::BUSY;
  if (worker == nullptr &&
      xTaskCreate(workerTask, "Deye-BLE", kWorkerStackBytes, nullptr,
                  tskIDLE_PRIORITY + 1, &worker) != pdPASS)
  {
    worker = nullptr;
    return deye::StartResult::FAILED;
  }
  strlcpy(owner, who, sizeof(owner));
  pending = request;
  phase.store(QUEUED, std::memory_order_release);
  xTaskNotifyGive(worker);
  return deye::StartResult::STARTED;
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

bool takeResult(const char *who, deye::PollResult &result)
{
  if (phase.load(std::memory_order_acquire) != DONE || strcmp(owner, who) != 0)
    return false;
  result = finished;
  phase.store(IDLE, std::memory_order_release);
  return true;
}
} // namespace deyeble

void Sensor::deyeBleLoop()
{
  deye::PollResult result;
  if (deyeble::takeResult(uniqueId, result))
  {
    publishDeyeState(result);
    return;
  }
  if (deyeble::pollInFlight(uniqueId) || lastRead + delayRead >= millis())
    return;

  deyeble::PollRequest request{};
  strlcpy(request.address, deyeBleAddress, sizeof(request.address));
  strlcpy(request.name, deyeBleName, sizeof(request.name));
  request.model = static_cast<solarman::DeyeModel>(deyeModel);
  request.slaveId = deyeSlaveId;
  request.keepConnected = deyeBleKeep;
  // Three missed polls (and never under a minute and a half) before a kept
  // link is considered abandoned.
  const unsigned long idle = delayRead * 3ul;
  request.idleDisconnectMs = idle < 90000ul ? 90000ul : static_cast<uint32_t>(idle);
  request.readSerial = deyeInverterSerial[0] == 0;
  switch (deyeble::startPoll(uniqueId, request))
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
#endif
