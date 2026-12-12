#!/usr/bin/env python3
"""Unit C6L display: host test of include/UnitC6LScreen.h (the strings and the
pixels on the board's 64x48 panel). `-v` prints the screens as ASCII art."""

from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def _build(tmp: str) -> Path | None:
    compiler = next((shutil.which(n) for n in ("g++", "c++", "clang++") if shutil.which(n)), None)
    if compiler is None:
        return None
    binary = Path(tmp) / "test_unit_c6l_screen"
    subprocess.run([compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                    "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_unit_c6l_screen.cpp"),
                    "-o", str(binary)], check=True)
    return binary


class UnitC6LScreenTest(unittest.TestCase):
    def test_screen(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            binary = _build(tmp)
            if binary is None:
                self.skipTest("no host C++ compiler")
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            if "-v" in sys.argv:
                print(subprocess.run([str(binary), "dump"], capture_output=True, text=True).stdout)


if __name__ == "__main__":
    unittest.main()
