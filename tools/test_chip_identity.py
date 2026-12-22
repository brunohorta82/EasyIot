#!/usr/bin/env python3
"""Builds and runs the device id host test (tools/test_chip_identity.cpp) and
checks how the id is wired into the firmware.

On the ESP32-C6 the id came from the EUI-64 filler bytes (0xFFFExx), so boards
could share one. Boards already in use keep theirs; new ones take it from the
real MAC, and the choice is kept in NVS so a reset to defaults keeps it too.
"""

from __future__ import annotations

from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
import firmware_source

ROOT = Path(__file__).resolve().parent.parent


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _read(*parts: str) -> str:
    return firmware_source.read(ROOT.joinpath(*parts))


class ChipIdentityHostTest(unittest.TestCase):
    def test_logic(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_chip_identity"
            base = [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                    "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_chip_identity.cpp"),
                    "-o", str(binary)]
            build = subprocess.run(base[:1] + ["-fsanitize=address,undefined"] + base[1:],
                                   capture_output=True, text=True)
            if build.returncode != 0:
                build = subprocess.run(base, capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


class ChipIdentityWiringTest(unittest.TestCase):
    def test_one_source_for_the_id(self) -> None:
        # Both init() and load() take the id from chipidentity::resolve(); the
        # efuse value is read nowhere else.
        config = _read("src", "ConfigOnofre.cpp")
        self.assertEqual(config.count("chipidentity::resolve("), 2)
        self.assertIn("chipidentity::resolve(LittleFS.exists(configFilenames::config))", config)
        self.assertIn("chipidentity::resolve(true)", config)
        for path in (ROOT / "src").glob("*.cpp"):
            if path.name == "ChipIdentity.cpp":
                continue
            self.assertNotIn("getEfuseMac", path.read_text(encoding="utf-8"), path.name)

    def test_nvs_erase_keeps_the_id(self) -> None:
        # Every NVS wipe goes through the helper that writes the id back.
        for path in (ROOT / "src").glob("*.cpp"):
            if path.name == "ChipIdentity.cpp":
                continue
            text = path.read_text(encoding="utf-8")
            code = "\n".join(l for l in text.splitlines() if "Log." not in l)
            self.assertNotIn("nvs_flash_erase()", code, path.name)
        self.assertIn("chipidentity::eraseNvsKeepingId();", _read("src", "main.cpp"))
        self.assertIn("chipidentity::eraseNvsKeepingId();", _read("src", "CoreWiFi.cpp"))


if __name__ == "__main__":
    unittest.main()
