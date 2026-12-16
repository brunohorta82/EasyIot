// Host test for include/StoredFeatures.h: a stored feature whose module is not
// in the build is kept, byte for byte, and comes back on a build that has it.
//
// tools/test_stored_features.py builds this file three times, against the real
// Sensor::isSupportedOnCurrentTarget() lifted out of include/Sensors.h and the
// real supportedActuatorDriver() lifted out of src/ConfigOnofre.cpp, both under
// include/Features.h:
//   * as an ESP8266 image with every legacy module plus the reader (-DWITH_HAN);
//   * as one without the HAN reader (the reader is opt-in, so it is not named);
//   * as the ESP8266-HAN image (-DFEATURES_EXPLICIT -DWITH_HAN): the HAN reader
//     and nothing else, so no relays and no DHT.
// A build without a module writes the configuration it would save; the build
// with every module then reads that file back ("moving back").
//
// What the firmware does with ArduinoJson is done here with a few naive field
// readers: they only have to understand the fixed test configuration below.

#include "sensor_support.h" // generated: the sensor and actuator support switches
#include "StoredFeatures.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

static int failures = 0;
#define CHECK(cond)                                                       \
  do                                                                      \
  {                                                                       \
    if (!(cond))                                                          \
    {                                                                     \
      std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
      failures++;                                                         \
    }                                                                     \
  } while (0)

#ifdef WITH_HAN
static const bool kHanBuilt = true;
#else
static const bool kHanBuilt = false;
#endif
#ifdef WITH_ACTUATORS
static const bool kActuatorsBuilt = true;
#else
static const bool kActuatorsBuilt = false;
#endif
#ifdef WITH_SENSORS_BASIC
static const bool kDhtBuilt = true;
#else
static const bool kDhtBuilt = false;
#endif

// A configuration as persist() writes it: compact, features last. The HAN
// meter is what a build without the reader has to keep. Its name carries a
// brace, a bracket and an escaped quote, and the Wi-Fi secret a fake
// "features" array, so a scanner that does not follow strings would break.
static const char *const kHan =
    "{\"group\":\"SENSOR\",\"id\":\"123hanmeter80\",\"name\":\"HAN {quadro} [\\\"A\\\"]\","
    "\"driver\":80,\"hwAddress\":1,\"delayRead\":5000,\"extra\":{\"a\":[1,{\"b\":2}]},\"inputs\":[3,1]}";
static const char *const kRelay =
    "{\"group\":\"ACTUATOR\",\"driver\":7,\"id\":\"123luz7\",\"name\":\"Luz\",\"typeControl\":1,"
    "\"upCourseTime\":25,\"downCourseTime\":25,\"area\":0,\"line\":0,\"member\":0,\"autoOff\":0,"
    "\"state\":0,\"outputs\":[12],\"inputs\":[13]}";
static const char *const kDht =
    "{\"group\":\"SENSOR\",\"id\":\"123dht122\",\"name\":\"Sala\",\"driver\":122,\"hwAddress\":16,"
    "\"delayRead\":5000,\"inputs\":[14]}";
static const char *const kFuture =
    "{\"group\":\"SOMETHING_NEW\",\"id\":\"123future\",\"name\":\"Futuro\"}";

static std::string original()
{
  return std::string("{\"templateId\":5,\"nodeId\":\"quadro\",\"mqttPort\":1883,") +
         "\"wifiSSID\":\"casa\",\"wifiSecret\":\"x\\\"features\\\":[{}]\",\"dhcp\":true," +
         "\"apiUser\":\"admin\",\"features\":[" + kRelay + "," + kHan + "," + kDht + "," +
         kFuture + "]}";
}

// --- naive readers for the fixed configuration above -----------------------

static std::string stringField(const std::string &raw, const std::string &key)
{
  const std::string needle = "\"" + key + "\":\"";
  const size_t at = raw.find(needle);
  if (at == std::string::npos)
    return "";
  const size_t from = at + needle.size();
  return raw.substr(from, raw.find('"', from) - from);
}

static long numberField(const std::string &raw, const std::string &key, long fallback)
{
  const std::string needle = "\"" + key + "\":";
  const size_t at = raw.find(needle);
  if (at == std::string::npos)
    return fallback;
  return std::strtol(raw.c_str() + at + needle.size(), nullptr, 10);
}

static std::vector<unsigned> pinsField(const std::string &raw, const std::string &key)
{
  std::vector<unsigned> pins;
  const std::string needle = "\"" + key + "\":[";
  const size_t at = raw.find(needle);
  if (at == std::string::npos)
    return pins;
  const char *p = raw.c_str() + at + needle.size();
  while (*p && *p != ']')
  {
    char *end = nullptr;
    pins.push_back(static_cast<unsigned>(std::strtoul(p, &end, 10)));
    p = *end == ',' ? end + 1 : end;
  }
  return pins;
}

// The firmware's storedFeatureRuns(), minus the pin checks the fixture never
// trips: sensors and actuators by the build's own support switches, unknown
// groups never.
static bool runsHere(const std::string &raw)
{
  const std::string group = stringField(raw, "group");
  if (group == "SENSOR")
    return Sensor::isSupportedOnCurrentTarget(
        static_cast<SensorDriver>(numberField(raw, "driver", INVALID_SENSOR)));
  if (group == "ACTUATOR")
    return supportedActuatorDriver(
        static_cast<ActuatorDriver>(numberField(raw, "driver", ActuatorDriver::INVALID)));
  return false;
}

// --- the device, as far as this test needs it --------------------------------

struct Loaded
{
  std::vector<std::string> running; // what load() puts in the live graph
  bool keptFeatures = false;        // ConfigOnofre::keptFeatures
};

static Loaded load(const std::string &file)
{
  Loaded loaded;
  size_t at = 0;
  std::string element;
  const bool complete = storedfeatures::forEachStoredFeature(
      [&]() -> int { return at < file.size() ? static_cast<unsigned char>(file[at++]) : -1; },
      element,
      [&](const std::string &raw)
      {
        if (runsHere(raw))
          loaded.running.push_back(raw);
        else
          loaded.keptFeatures = true;
        return true;
      });
  CHECK(complete);
  return loaded;
}

// persist(): the head, then the live features as the firmware serializes them
// (here: as they are, with a rename applied), then the kept ones copied from
// the old file unless removed.
static std::string persist(const std::string &oldFile, const Loaded &live,
                           const std::vector<std::string> &forget, bool &stillKept)
{
  std::string out = "{\"templateId\":5,\"nodeId\":\"quadro\",\"features\":[";
  bool first = true;
  for (const auto &raw : live.running)
  {
    out += first ? "" : ",";
    out += raw;
    first = false;
  }
  stillKept = false;
  if (live.keptFeatures)
  {
    size_t at = 0;
    std::string element;
    const bool complete = storedfeatures::forEachStoredFeature(
        [&]() -> int { return at < oldFile.size() ? static_cast<unsigned char>(oldFile[at++]) : -1; },
        element,
        [&](const std::string &raw)
        {
          if (runsHere(raw))
            return true;
          for (const auto &gone : forget)
            if (gone == stringField(raw, "id"))
              return true;
          stillKept = true;
          out += first ? "" : ",";
          out += raw;
          first = false;
          return true;
        });
    CHECK(complete);
  }
  return out + "]}";
}

// GET /backup: the live features as the firmware serializes them (here: as
// they are), then the kept ones exactly as stored, without the "unsupported"
// flag GET /config adds.
static std::string backup(const std::string &file, const Loaded &live)
{
  std::string out = "{\"format\":\"easyiot-backup\",\"version\":1,"
                    "\"target\":{\"mcu\":\"ESP8266\"},\"configuration\":{\"templateId\":5,"
                    "\"nodeId\":\"quadro\",\"features\":[";
  bool first = true;
  for (const auto &raw : live.running)
  {
    out += first ? "" : ",";
    out += raw;
    first = false;
  }
  if (live.keptFeatures)
  {
    size_t at = 0;
    std::string element;
    const bool complete = storedfeatures::forEachStoredFeature(
        [&]() -> int { return at < file.size() ? static_cast<unsigned char>(file[at++]) : -1; },
        element,
        [&](const std::string &raw)
        {
          if (runsHere(raw))
            return true;
          out += first ? "" : ",";
          out += raw;
          first = false;
          return true;
        });
    CHECK(complete);
  }
  return out + "]},\"irrigation\":{\"enabled\":false,\"skipOnRain\":false,\"programs\":[]}}";
}

// POST /restore, then the reboot that applies it: every feature of the backup
// is checked, the ones this build runs as before (the fixture always passes
// those checks) and the others written back as they came, unchecked. The
// result is the configuration file the next boot loads.
static std::string restore(const std::string &backupFile)
{
  const std::string configuration = backupFile.substr(backupFile.find("\"configuration\":") + 16);
  std::string out = "{\"templateId\":5,\"nodeId\":\"quadro\",\"features\":[";
  bool first = true;
  size_t at = 0;
  std::string element;
  const bool complete = storedfeatures::forEachStoredFeature(
      [&]() -> int { return at < configuration.size() ? static_cast<unsigned char>(configuration[at++]) : -1; },
      element,
      [&](const std::string &raw)
      {
        CHECK(!stringField(raw, "id").empty());
        CHECK(raw.find("\"unsupported\"") == std::string::npos);
        out += first ? "" : ",";
        out += raw;
        first = false;
        return true;
      });
  CHECK(complete);
  return out + "]}";
}

static std::string readFile(const char *path)
{
  std::ifstream in(path, std::ios::binary);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

static bool hasId(const std::vector<std::string> &raws, const std::string &id)
{
  for (const auto &raw : raws)
    if (stringField(raw, "id") == id)
      return true;
  return false;
}

static bool hasRaw(const std::vector<std::string> &raws, const std::string &text)
{
  for (const auto &raw : raws)
    if (raw == text)
      return true;
  return false;
}

// --- tests --------------------------------------------------------------------

static void scannerReturnsEveryElementVerbatim()
{
  const std::string file = original();
  size_t at = 0;
  std::string element;
  std::vector<std::string> seen;
  const bool complete = storedfeatures::forEachStoredFeature(
      [&]() -> int { return at < file.size() ? static_cast<unsigned char>(file[at++]) : -1; },
      element, [&](const std::string &raw) { seen.push_back(raw); return true; });
  CHECK(complete);
  CHECK(seen.size() == 4);
  if (seen.size() == 4)
  {
    CHECK(seen[0] == kRelay);
    CHECK(seen[1] == kHan);
    CHECK(seen[2] == kDht);
    CHECK(seen[3] == kFuture);
  }
}

static void scannerFollowsWhitespaceAndRejectsATruncatedFile()
{
  // An older firmware or a person may have written it pretty-printed.
  const std::string pretty = "{\n  \"features\" : [\n    {\"id\": \"a\", \"n\": [1, 2]} ,\n    7,\n    {\"id\":\"b\"}\n  ]\n}\n";
  size_t at = 0;
  std::string element;
  std::vector<std::string> seen;
  bool complete = storedfeatures::forEachStoredFeature(
      [&]() -> int { return at < pretty.size() ? static_cast<unsigned char>(pretty[at++]) : -1; },
      element, [&](const std::string &raw) { seen.push_back(raw); return true; });
  CHECK(complete);
  CHECK(seen.size() == 2);
  if (seen.size() == 2)
  {
    CHECK(seen[0] == "{\"id\": \"a\", \"n\": [1, 2]}");
    CHECK(seen[1] == "{\"id\":\"b\"}");
  }

  // Cut in the middle of a feature: never "complete", so a save fails instead
  // of writing a file without it.
  const std::string cut = original().substr(0, original().find("\"driver\":80"));
  at = 0;
  seen.clear();
  complete = storedfeatures::forEachStoredFeature(
      [&]() -> int { return at < cut.size() ? static_cast<unsigned char>(cut[at++]) : -1; },
      element, [&](const std::string &raw) { seen.push_back(raw); return true; });
  CHECK(!complete);
  CHECK(seen.size() == 1); // only the relay was whole

  // A nested "features" key is not the configuration's.
  const std::string nested = "{\"x\":{\"features\":[{\"id\":\"no\"}]},\"features\":[{\"id\":\"yes\"}]}";
  at = 0;
  seen.clear();
  complete = storedfeatures::forEachStoredFeature(
      [&]() -> int { return at < nested.size() ? static_cast<unsigned char>(nested[at++]) : -1; },
      element, [&](const std::string &raw) { seen.push_back(raw); return true; });
  CHECK(complete);
  CHECK(seen.size() == 1 && seen[0] == "{\"id\":\"yes\"}");
}

static void loadKeepsTheFeatureOutOfTheLiveGraph()
{
  const Loaded loaded = load(original());
  CHECK(hasId(loaded.running, "123luz7") == kActuatorsBuilt);
  CHECK(hasId(loaded.running, "123dht122") == kDhtBuilt);
  CHECK(!hasId(loaded.running, "123future")); // unknown group: kept, never run
  CHECK(hasId(loaded.running, "123hanmeter80") == kHanBuilt);
  CHECK(loaded.keptFeatures); // at least the unknown group

  // Their pins are not claimed: nothing running holds the meter's GPIO 3 or 1,
  // the relay's 12 and 13 or the DHT's 14.
  for (const auto &raw : loaded.running)
    for (unsigned pin : pinsField(raw, "inputs"))
    {
      if (!kHanBuilt)
        CHECK(pin != 3 && pin != 1);
      if (!kActuatorsBuilt)
        CHECK(pin != 13);
      if (!kDhtBuilt)
        CHECK(pin != 14);
    }
}

static void anEditKeepsItByteForByte()
{
  const std::string file = original();
  Loaded loaded = load(file);
  // Rename the light, the way POST /config would.
  for (auto &raw : loaded.running)
    if (stringField(raw, "id") == "123luz7")
      raw.replace(raw.find("\"name\":\"Luz\""), 12, "\"name\":\"Luz da sala\"");
  bool stillKept = false;
  const std::string saved = persist(file, loaded, {}, stillKept);
  CHECK(stillKept);
  // A running light takes the new name; a kept one is written as it was.
  if (kActuatorsBuilt)
    CHECK(saved.find("\"name\":\"Luz da sala\"") != std::string::npos);
  else
    CHECK(saved.find(kRelay) != std::string::npos);
  CHECK(saved.find(kHan) != std::string::npos); // the HAN, either way, exactly
  CHECK(saved.find(kDht) != std::string::npos);
  CHECK(saved.find(kFuture) != std::string::npos);
  // Saving again changes nothing more.
  Loaded again = load(saved);
  bool keptTwice = false;
  CHECK(persist(saved, again, {}, keptTwice) == saved);
}

static void removingItWorks()
{
  const std::string file = original();
  const Loaded loaded = load(file);
  bool stillKept = true;
  const std::string saved = persist(file, loaded, {"123hanmeter80", "123future"}, stillKept);
  if (!kHanBuilt)
  {
    // Kept features are removed by id from the file.
    CHECK(saved.find("123hanmeter80") == std::string::npos);
    CHECK(!stillKept);
  }
  CHECK(saved.find("123future") == std::string::npos);
}

static void aBackupCarriesItAsStored()
{
  const std::string file = original();
  const Loaded loaded = load(file);
  const std::string copy = backup(file, loaded);
  // Running or kept, the meter is in the copy, exactly as stored, and so is
  // the feature from a newer firmware.
  CHECK(copy.find(kHan) != std::string::npos);
  CHECK(copy.find(kFuture) != std::string::npos);
  CHECK(copy.find(kRelay) != std::string::npos);
  CHECK(copy.find("\"unsupported\"") == std::string::npos);
}

static void restoring(const char *path)
{
  // Restore a backup taken on a build without HAN on this build.
  const std::string copy = readFile(path);
  CHECK(copy.find(kHan) != std::string::npos);
  const std::string restored = restore(copy);
  const Loaded loaded = load(restored);
  CHECK(hasId(loaded.running, "123luz7") == kActuatorsBuilt);
  CHECK(hasId(loaded.running, "123dht122") == kDhtBuilt);
  CHECK(!hasId(loaded.running, "123future"));
  CHECK(loaded.keptFeatures);
  bool running = false;
  for (const auto &raw : loaded.running)
    if (raw == kHan)
      running = true;
  // With the reader, the meter runs, unchanged; without it, it is kept.
  CHECK(running == kHanBuilt);
  // And the next edit on this build keeps it again, byte for byte.
  bool stillKept = false;
  const std::string saved = persist(restored, loaded, {}, stillKept);
  CHECK(saved.find(kHan) != std::string::npos);
  CHECK(saved.find(kRelay) != std::string::npos);
  CHECK(saved.find(kDht) != std::string::npos);
  CHECK(saved.find(kFuture) != std::string::npos);
  CHECK(stillKept);
  std::printf("restore: HAN %s\n", running ? "runs" : "kept");
  std::printf("restore: relay %s\n", hasRaw(loaded.running, kRelay) ? "runs" : "kept");
}

static void movingBack(const char *path)
{
  // Read what the other build saved. The meter runs only where the reader is
  // in the image; a generic ESP8266 keeps it and runs the light and the DHT.
  const std::string saved = readFile(path);
  CHECK(!saved.empty());
  const Loaded loaded = load(saved);
  CHECK(hasRaw(loaded.running, kHan) == kHanBuilt);
  CHECK(hasRaw(loaded.running, kDht));
  CHECK(hasId(loaded.running, "123luz7"));
  // A light the other build could not run comes back exactly as it was stored.
  if (saved.find("Luz da sala") == std::string::npos)
    CHECK(hasRaw(loaded.running, kRelay));
  std::printf("moving back: meter %s, light and DHT run\n", kHanBuilt ? "runs" : "kept");
}

int main(int argc, char **argv)
{
  if (argc == 3 && std::string(argv[1]) == "--read-back")
  {
    movingBack(argv[2]);
  }
  else if (argc == 3 && std::string(argv[1]) == "--restore")
  {
    restoring(argv[2]);
  }
  else
  {
    scannerReturnsEveryElementVerbatim();
    scannerFollowsWhitespaceAndRejectsATruncatedFile();
    loadKeepsTheFeatureOutOfTheLiveGraph();
    anEditKeepsItByteForByte();
    removingItWorks();
    aBackupCarriesItAsStored();
    if (argc == 3 && std::string(argv[1]) == "--write-backup")
    {
      // The backup a build without HAN hands out, for both builds to restore.
      const std::string file = original();
      std::ofstream(argv[2], std::ios::binary) << backup(file, load(file));
    }
    if (argc == 3 && std::string(argv[1]) == "--write-saved")
    {
      // The file a build without HAN writes after an edit, for the other build.
      const std::string file = original();
      Loaded loaded = load(file);
      bool stillKept = false;
      std::ofstream(argv[2], std::ios::binary) << persist(file, loaded, {}, stillKept);
    }
  }
  if (failures)
  {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("stored features: all checks passed (HAN %s, actuators %s)\n",
              kHanBuilt ? "built" : "not built", kActuatorsBuilt ? "built" : "not built");
  return 0;
}
