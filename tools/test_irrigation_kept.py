#!/usr/bin/env python3
"""A board with an irrigation schedule on an image without the scheduler.

The irrigation scheduler is opt-in (include/Features.h): only the OnOfre Rega
(ESP32C6_IRRIGATION), the generic 8 MB ESP32 and OnOfre C6 (ESP32C6_RELEASE)
carry it (Bruno, 11 and 16 Dec 2026), so an ESP8266 garden
controller (the generic ESP8266 image) is exactly this case. Any other image keeps the board's schedule exactly as stored, shows it
as unavailable, and runs it again once the board is back on an image that has
the scheduler. The garden valves stay plain relays, with the stored limit of
how many may be open at once.

* Every env of platformio.ini, its build flags resolved the way PlatformIO
  does, is compiled against Features.h on the host: the scheduler is in the
  Rega, the generic 8 MB ESP32, OnOfre C6 and nothing else, the generic
  ESP8266 included.
* The kept-schedule code of src/Irrigation.cpp (the branch without
  WITH_IRRIGATION) is compiled on the host with the real ArduinoJson, against
  a file on disk: it reads the limit and the switches, hands out the programs
  as stored, and never writes. Skipped when no ArduinoJson is at hand (it is
  under .pio/libdeps after any firmware build).
* Source contracts for the wiring that test cannot run: GET /config, the
  backup, the restore and the panel.
"""

from __future__ import annotations

import configparser
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest
import firmware_source
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parent.parent

# The images that carry the scheduler; every other env leaves it out.
CARRIERS = {"ESP32C6_IRRIGATION", "ESP32C6_IRRIGATION_DEBUG", "ESP32_RELEASE", "ESP32_TEST", "ESP32_DEBUG",
            "ESP32C6_RELEASE"}
# The images that carry the HAN reader. Every other env leaves it out.
HAN_IMAGES = {"ESP8266-HAN_RELEASE", "ESP8266-HAN_DEBUG", "ESP32C3_HAN",
              "ESP32C6_EASYHAN_RELEASE", "ESP32C6_HAN_RELEASE"}


def _read(*parts: str) -> str:
    return firmware_source.read(ROOT.joinpath(*parts))


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _ini() -> configparser.ConfigParser:
    parser = configparser.ConfigParser(interpolation=None, strict=False, inline_comment_prefixes=(";",))
    parser.read(ROOT / "platformio.ini", encoding="utf-8")
    return parser


def _resolve(ini: configparser.ConfigParser, section: str, key: str, depth: int = 0) -> str:
    """A value as PlatformIO sees it: `extends` followed, ${section.key} expanded."""
    if depth > 10:
        raise AssertionError(f"{section}.{key}: too deep")
    if section in ini and key in ini[section]:
        value = ini[section][key]
    elif section in ini and "extends" in ini[section]:
        return _resolve(ini, ini[section]["extends"].strip(), key, depth + 1)
    else:
        return ""

    def expand(match: re.Match) -> str:
        return _resolve(ini, match.group(1), match.group(2), depth + 1)

    return re.sub(r"\$\{([^.}]+)\.([^}]+)\}", expand, value)


def env_defines(ini: configparser.ConfigParser, env: str) -> list[str]:
    """The -D macros an env compiles with, minus its build_unflags."""
    flags = _resolve(ini, "env:" + env, "build_flags")
    unflags = _resolve(ini, "env:" + env, "build_unflags")
    gone = set(re.findall(r"-D\s*([A-Za-z0-9_]+)", unflags))
    names = []
    for name in re.findall(r"-D\s*([A-Za-z0-9_]+)(?![=A-Za-z0-9_])", flags):
        if name not in gone and name not in names:
            names.append(name)
    return names


class EveryEnvAgainstFeaturesH(unittest.TestCase):
    def test_only_the_named_images_carry_the_scheduler(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        ini = _ini()
        envs = [s[4:] for s in ini.sections() if s.startswith("env:")]
        self.assertTrue(CARRIERS <= set(envs))
        program = ('#include "Features.h"\n#include <cstdio>\nint main() {\n'
                   '#ifdef WITH_IRRIGATION\n  std::puts("IRRIGATION");\n#endif\n'
                   '#ifdef WITH_HAN\n  std::puts("HAN");\n#endif\n'
                   '#ifdef WITH_OLED\n  std::puts("OLED");\n#endif\n'
                   '#ifdef WITH_ACTUATORS\n  std::puts("ACTUATORS");\n#endif\n'
                   "  return 0;\n}\n")
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "probe.cpp"
            source.write_text(program, encoding="utf-8")
            for env in envs:
                with self.subTest(env=env):
                    defines = ["-D" + name for name in env_defines(ini, env)]
                    binary = Path(tmp) / "probe"
                    build = subprocess.run([compiler, "-std=c++11", *defines, "-I", str(ROOT / "include"),
                                            str(source), "-o", str(binary)], capture_output=True, text=True)
                    self.assertEqual(build.returncode, 0, build.stderr)
                    modules = subprocess.run([str(binary)], capture_output=True, text=True).stdout.split()
                    self.assertEqual("IRRIGATION" in modules, env in CARRIERS, modules)
                    self.assertEqual("HAN" in modules, env in HAN_IMAGES, modules)
                    if env in CARRIERS:
                        self.assertIn("ACTUATORS", modules)
                    # The generic ESP8266 has neither the HAN reader nor the
                    # display, and keeps its relays (the garden valves).
                    if env.startswith("ESP8266_"):
                        self.assertNotIn("HAN", modules)
                        self.assertNotIn("OLED", modules)
                        self.assertIn("ACTUATORS", modules)


def _kept_branch() -> str:
    source = _read("src", "Irrigation.cpp")
    start = source.index("#else\n\n// Without WITH_IRRIGATION")
    end = source.rindex("#endif")
    return source[start + len("#else"):end]


HARNESS_PRELUDE = r"""
#include <ArduinoJson.h>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

static std::string g_dir;
static int g_writes = 0;

// LittleFS on a directory: what the kept-schedule code reads through.
struct File
{
  std::string data;
  size_t pos{0};
  int read() { return pos < data.size() ? (unsigned char)data[pos++] : -1; }
  size_t readBytes(char *out, size_t n)
  {
    size_t k = 0;
    while (k < n && pos < data.size())
      out[k++] = data[pos++];
    return k;
  }
  void close() {}
};
struct FS
{
  bool exists(const char *path)
  {
    std::ifstream in(g_dir + path);
    return in.good();
  }
  File open(const char *path, const char *mode)
  {
    File f;
    if (mode[0] != 'r')
      g_writes++;
    std::ifstream in(g_dir + path);
    std::stringstream ss;
    ss << in.rdbuf();
    f.data = ss.str();
    return f;
  }
} LittleFS;

namespace configFilenames
{
constexpr const char *irrigation = "/irrigation.json";
}
constexpr uint8_t kMaxConcurrentZones{5};

struct Irrigation
{
  bool enabled{true};
  bool skipOnRain{true};
  uint8_t maxConcurrentZones{1};
  void load();
  bool save();
  bool update(JsonObject &);
  bool command(const char *);
  bool runProgram(uint8_t);
  bool runZone(const char *, uint16_t);
  void loop();
  bool keptSchedule(JsonVariant &irr) const;
};
"""

HARNESS_MAIN = r"""
int main(int argc, char **argv)
{
  g_dir = argv[1];
  Irrigation irrigation;
  irrigation.load();
  JsonDocument out;
  out["maxConcurrentZones"] = irrigation.maxConcurrentZones;
  out["enabled"] = irrigation.enabled;
  out["skipOnRain"] = irrigation.skipOnRain;
  JsonDocument doc;
  JsonObject edit = doc.to<JsonObject>();
  out["updateRefused"] = !irrigation.update(edit);
  out["runRefused"] = !irrigation.runProgram(1) && !irrigation.command("RUN:1");
  out["saveOk"] = irrigation.save();
  JsonVariant irr = out["irrigation"].to<JsonObject>();
  irr["programs"].to<JsonArray>(); // what jsonBody writes: no programs in memory
  out["kept"] = irrigation.keptSchedule(irr);
  out["writes"] = g_writes;
  std::string text;
  serializeJson(out, text);
  std::fputs(text.c_str(), stdout);
  return 0;
}
"""


def _arduinojson() -> Path | None:
    for found in sorted(ROOT.glob(".pio/libdeps/*/ArduinoJson/src/ArduinoJson.h")):
        return found.parent
    return None


class KeptScheduleOnTheHost(unittest.TestCase):
    STORED = {
        "enabled": False,
        "skipOnRain": True,
        "maxConcurrentZones": 3,
        "programs": [
            {"id": 1, "enabled": True, "startMinute": 390, "weekdays": 42,
             "zones": [{"uniqueId": "12704407valve1", "minutes": 10},
                       {"uniqueId": "12704407valve2", "minutes": 15}]},
            {"id": 2, "enabled": False, "startMinute": 1200, "weekdays": 127,
             "zones": [{"uniqueId": "12704407valve4", "minutes": 5}]},
        ],
    }

    def run_harness(self, stored: str | None) -> dict:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        include = _arduinojson()
        if include is None:
            self.skipTest("no ArduinoJson under .pio/libdeps (build any firmware env first)")
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "kept.cpp"
            source.write_text(HARNESS_PRELUDE + _kept_branch() + HARNESS_MAIN, encoding="utf-8")
            binary = Path(tmp) / "kept"
            build = subprocess.run([compiler, "-std=c++11", "-Wall", "-Werror", "-I", str(include),
                                    str(source), "-o", str(binary)], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            fsdir = Path(tmp) / "fs"
            fsdir.mkdir()
            if stored is not None:
                (fsdir / "irrigation.json").write_text(stored, encoding="utf-8")
            run = subprocess.run([str(binary), str(fsdir)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            if stored is not None:
                self.assertEqual((fsdir / "irrigation.json").read_text(encoding="utf-8"), stored)
            return json.loads(run.stdout)

    def test_a_stored_schedule_is_kept_and_handed_out_as_stored(self) -> None:
        out = self.run_harness(json.dumps(self.STORED, separators=(",", ":")))
        # The valves keep the installation's limit, not the default of one.
        self.assertEqual(out["maxConcurrentZones"], 3)
        self.assertIs(out["enabled"], False)
        self.assertIs(out["skipOnRain"], True)
        # Nothing runs, nothing is edited, nothing is written.
        self.assertIs(out["updateRefused"], True)
        self.assertIs(out["runRefused"], True)
        self.assertIs(out["saveOk"], True)
        self.assertEqual(out["writes"], 0)
        # GET /config and the backup carry the programs exactly as stored.
        self.assertIs(out["kept"], True)
        self.assertEqual(out["irrigation"]["programs"], self.STORED["programs"])

    def test_a_board_without_a_schedule(self) -> None:
        out = self.run_harness(None)
        self.assertEqual(out["maxConcurrentZones"], 1)
        self.assertIs(out["kept"], False)
        self.assertEqual(out["irrigation"]["programs"], [])
        self.assertEqual(out["writes"], 0)

    def test_an_out_of_range_limit_is_clamped(self) -> None:
        out = self.run_harness('{"maxConcurrentZones":9,"programs":[]}')
        self.assertEqual(out["maxConcurrentZones"], 5)
        out = self.run_harness('{"maxConcurrentZones":0}')
        self.assertEqual(out["maxConcurrentZones"], 1)
        self.assertIs(out["kept"], False)

    def test_an_unreadable_file_is_left_alone(self) -> None:
        out = self.run_harness("{not json")
        self.assertEqual(out["maxConcurrentZones"], 1)
        self.assertIs(out["kept"], False)
        self.assertEqual(out["writes"], 0)


class KeptScheduleWiring(unittest.TestCase):
    def test_the_kept_branch_never_writes_the_file(self) -> None:
        kept = _kept_branch()
        self.assertIn("bool Irrigation::save() { return true; }", kept)
        self.assertNotIn('"w"', kept)
        self.assertNotIn("LittleFS.remove", kept)
        self.assertNotIn("persistJson", kept)

    def test_get_config_and_the_backup_carry_the_kept_programs(self) -> None:
        irrigation = _read("src", "Irrigation.cpp")
        json_fn = irrigation[irrigation.index("void Irrigation::json(JsonVariant &root)"):]
        json_fn = json_fn[:json_fn.index("\n}\n")]
        self.assertLess(json_fn.index("jsonBody(irr);"), json_fn.index("keptSchedule(irr);"))
        config = _read("src", "ConfigOnofre.cpp")
        backup = config[config.index('JsonVariant irrigationRoot = root["irrigation"].to<JsonObject>();'):]
        backup = backup[:backup.index("return complete;")]
        self.assertLess(backup.index('irrigationRoot.remove("running");'),
                        backup.index("irrigation.keptSchedule(irrigationRoot);"))
        header = _read("include", "Irrigation.h")
        self.assertRegex(header, r"#ifdef WITH_IRRIGATION\s*\n\s*bool keptSchedule\(JsonVariant &\) const "
                                 r"\{ return false; \}\s*\n#else")

    def test_a_restore_writes_the_schedule_whatever_the_image(self) -> None:
        config = _read("src", "ConfigOnofre.cpp")
        restore = config[config.index("ConfigUpdateResult ConfigOnofre::stageRestore("):]
        restore = restore[:restore.index("ConfigUpdateResult ConfigOnofre::update(")]
        self.assertIn('root["irrigation"]', restore)
        self.assertNotIn("WITH_IRRIGATION", restore)
        self.assertNotIn("WITH_IRRIGATION", _read("src", "Persistence.cpp"))

    def test_the_valve_interlock_reads_the_stored_limit(self) -> None:
        irrigation = _read("src", "Irrigation.cpp")
        limit = irrigation.index("uint8_t Irrigation::openZoneLimit() const")
        # Outside both branches: the interlock exists on every image.
        self.assertGreater(limit, irrigation.index("#endif"))
        self.assertIn("irrigation.openZoneLimit()", _read("src", "Actuatores.cpp"))

    def test_the_panel_shows_the_kept_programs_read_only(self) -> None:
        panel = panel_js()
        tab = panel[panel.index("function renderIrrigationTab()"):]
        tab = tab[:tab.index("\n}\n")]
        self.assertIn('const sched = hasModule("irrigation");', tab)
        self.assertIn('$("irr-prog-btns").classList.toggle("hide", !sched);', tab)
        self.assertIn('$("irr-programs-note").classList.toggle("hide", !sched);', tab)
        for name in ("function renderIrrStatus()", "function renderIrrPrograms()"):
            body = panel[panel.index(name):]
            body = body[:body.index("\n}\n")]
            self.assertIn('if (!hasModule("irrigation")) {', body, name)
            self.assertIn("não está disponível nesta versão do firmware", body, name)
        programs = panel[panel.index("function renderIrrPrograms()"):]
        programs = programs[:programs.index("const list = irrigation.programs || [];\n  $(")
                            if "const list = irrigation.programs || [];\n  $(" in programs else len(programs)]
        self.assertIn("Não disponível nesta versão do firmware", programs)
        # v2 builds the Rega screen in its flavor file, not in index.html.
        html = _read("webpanel", "index.html") + panel
        self.assertIn('id="irr-prog-btns"', html)
        self.assertIn('id="irr-programs-note"', html)


if __name__ == "__main__":
    unittest.main()
