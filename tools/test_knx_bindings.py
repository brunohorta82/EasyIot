#!/usr/bin/env python3
"""KNX group-address bindings: host test of include/KnxBindings.h against the
real esp-knx-ip library, and the source contracts around it.

Up to 9.256 the library kept 10 assignments, every KNX feature took three
(a/l/m, a/l/0, a/0/0) and nothing removed repeats, so the 4th KNX feature was
silently deaf. Now the library (our fork, pinned in platformio.ini) returns the
existing slot for a repeated address, the table holds knxbind::kMaxFeatures
features, and a feature that still does not fit is written to the device log
and flagged to the panel (`knxFull`).

The C++ test builds the library at the pinned commit, fetched with git. Without
network it is skipped locally and fails on CI.
"""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
import firmware_source
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parent.parent
KNX_PIN = re.compile(r"ESP KNX IP Library=(https://github\.com/brunohorta82/esp-knx-ip\.git)#([0-9a-f]{40})")


def _read(*parts: str) -> str:
    return firmware_source.read(ROOT.joinpath(*parts))


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _pins() -> set[tuple[str, str]]:
    return set(KNX_PIN.findall(_read("platformio.ini")))


def _table_size() -> int:
    sizes = re.findall(r"-D MAX_CALLBACK_ASSIGNMENTS=(\d+)", _read("platformio.ini"))
    if len(sizes) != 1:
        raise AssertionError(f"expected one MAX_CALLBACK_ASSIGNMENTS in platformio.ini, found {sizes}")
    return int(sizes[0])


def _fetch_library(url: str, commit: str, into: Path) -> bool:
    try:
        for command in (["git", "init", "-q", str(into)],
                        ["git", "-C", str(into), "fetch", "-q", "--depth", "1", url, commit],
                        ["git", "-C", str(into), "checkout", "-q", "FETCH_HEAD"]):
            subprocess.run(command, check=True, capture_output=True, timeout=120)
    except (OSError, subprocess.SubprocessError):
        return False
    return (into / "esp-knx-ip.cpp").is_file()


class KnxBindingsHostTest(unittest.TestCase):
    def test_against_the_pinned_library(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        pins = _pins()
        self.assertEqual(len(pins), 1, f"every env must pin the same esp-knx-ip commit: {pins}")
        url, commit = pins.pop()
        with tempfile.TemporaryDirectory() as tmp:
            library = Path(tmp) / "esp-knx-ip"
            if not _fetch_library(url, commit, library):
                if os.environ.get("CI"):
                    self.fail(f"could not fetch {url} at {commit}")
                self.skipTest("esp-knx-ip could not be fetched (no network?)")
            binary = Path(tmp) / "test_knx_bindings"
            # gnu++17 and no -Werror for the library: it is third-party code with
            # GNU designated initialisers, built as the ESP8266 core builds it.
            subprocess.run(
                [compiler, "-std=gnu++17", "-O1", "-w", "-DESP8266",
                 f"-DMAX_CALLBACK_ASSIGNMENTS={_table_size()}",
                 "-I", str(ROOT / "tools" / "host_stubs" / "knx"), "-I", str(library),
                 "-I", str(ROOT / "include"),
                 str(ROOT / "tools" / "test_knx_bindings.cpp"), str(library / "esp-knx-ip.cpp"),
                 "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_header_builds_as_cxx11_without_warnings(self) -> None:
        # The ESP32 and ESP32-C3 builds compile the firmware as gnu++11.
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "knx.cpp"
            source.write_text('#include "KnxBindings.h"\n'
                              "int main() { knxbind::GroupAddress a[3];"
                              " return knxbind::addressesOf(1, 1, 1, a) == 3 ? 0 : 1; }\n",
                              encoding="utf-8")
            subprocess.run([compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-fsyntax-only",
                            "-I", str(ROOT / "include"), str(source)], check=True)


class KnxBindingContracts(unittest.TestCase):
    def test_table_size_matches_the_header(self) -> None:
        header = _read("include", "KnxBindings.h")
        features = int(re.search(r"constexpr uint8_t kMaxFeatures = (\d+);", header).group(1))
        per = int(re.search(r"constexpr uint8_t kAddressesPerFeature = (\d+);", header).group(1))
        self.assertEqual(_table_size(), features * per)
        # Compile-time guard in the firmware as well.
        self.assertIn("static_assert(MAX_CALLBACK_ASSIGNMENTS >= knxbind::kAssignments",
                      _read("src", "Actuatores.cpp"))

    def test_the_size_reaches_the_library(self) -> None:
        # Global flags: PlatformIO builds the libraries with the env's build_flags.
        ini = _read("platformio.ini")
        default_flags = ini[ini.index("default_flags="):ini.index("\n\n\n", ini.index("default_flags="))]
        self.assertIn("-D MAX_CALLBACK_ASSIGNMENTS=", default_flags)

    def test_unused_library_tables_are_at_their_minimum(self) -> None:
        # One callback, no configs, no feedbacks: the firmware never registers
        # more, so the library's default tables (2,288 B on ESP8266) stay empty.
        ini = _read("platformio.ini")
        for flag in ("-D MAX_CALLBACKS=1", "-D MAX_CONFIGS=1", "-D MAX_FEEDBACKS=1", "-D MAX_CONFIG_SPACE=0x10"):
            self.assertEqual(ini.count(flag), 1, flag)
        sources = "".join(p.read_text(encoding="utf-8") for p in sorted((ROOT / "src").glob("*.cpp")))
        self.assertEqual(len(re.findall(r"\bknx\.callback_register\(", sources)), 1)
        self.assertIsNone(re.search(r"\bknx\.(config|feedback)_\w+\(", sources))

    def test_every_binding_goes_through_knx_bind_feature(self) -> None:
        for name in ("Actuatores.cpp", "LedStrip.cpp", "ConfigOnofre.cpp", "CoreWiFi.cpp", "main.cpp"):
            source = _read("src", name)
            calls = re.findall(r"\bknx\.callback_assign\(", source)
            if name == "Actuatores.cpp":
                body = source[source.index("bool knxBindFeature("):]
                body = body[:body.index("\n}\n")]
                self.assertEqual(len(calls), 1)
                self.assertIn("knx.callback_assign(", body)
                self.assertIn("deviceLog(", body)
            else:
                self.assertEqual(calls, [], f"{name} binds a KNX address by hand")
        self.assertIn("knxUnbound = !knxBindFeature(name, knxAddress[0], knxAddress[1], knxAddress[2]);",
                      _read("src", "Actuatores.cpp"))
        self.assertIn("knxUnbound = !knxBindFeature(fname, knxAddr[0], knxAddr[1], knxAddr[2]);",
                      _read("src", "LedStrip.cpp"))

    def test_the_flag_is_additive_and_panel_only(self) -> None:
        # Absent unless a binding failed, so every existing payload is unchanged;
        # never in the cloud payload; never stored.
        config = _read("src", "ConfigOnofre.cpp")
        self.assertEqual(config.count('"knxFull"'), 1)
        self.assertIn('if (allFields && s.knxUnbound)\n      a["knxFull"] = true;', config)
        self.assertNotIn("knxUnbound", config.replace("if (allFields && s.knxUnbound)", ""))
        strip = _read("src", "LedStrip.cpp")
        self.assertEqual(strip.count('"knxFull"'), 1)
        self.assertIn('if (knxUnbound)\n        o["knxFull"] = true;', strip)
        panel = panel_js()
        self.assertIn("f.knxFull ? KNX_FULL_NOTE", panel)
        # The strip's card (led.knxFull) comes back with the flavor screens (HANDOFF 5b).
        # The constant is declared before the editor that uses it.
        self.assertLess(panel.index("const KNX_FULL_NOTE"), panel.index("EIOT.editor = function"))


if __name__ == "__main__":
    unittest.main()
