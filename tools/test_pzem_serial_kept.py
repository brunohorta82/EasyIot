#!/usr/bin/env python3
"""The ESP8266 PZEM drivers keep their serial port for the whole boot.

Building it for every reading allocated and freed ~2.5 KB of SoftwareSerial
buffers every five seconds; the heap fragmented, a read found no 2564
contiguous bytes, new[] failed and the board aborted every thirty seconds
(a PZEM, 4 Dec 2026). See pzemV01On / pzemV03On in src/Sensors.cpp.
"""

from __future__ import annotations

from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parent.parent
SENSORS = (ROOT / "src" / "Sensors.cpp").read_text(encoding="utf-8")


class PzemSerialKeptTest(unittest.TestCase):
    def test_no_port_built_per_reading(self) -> None:
        self.assertNotIn("PZEM004T pzem = PZEM004T(inputs[0], inputs[1]);", SENSORS)
        self.assertNotIn("SoftwareSerial softwareSerial = SoftwareSerial(inputs[0], inputs[1]);", SENSORS)

    def test_both_drivers_use_the_kept_port(self) -> None:
        self.assertIn("pzemV01On(inputs[0], inputs[1])", SENSORS)
        self.assertIn("pzemV03On(inputs[0], inputs[1])", SENSORS)

    def test_built_only_when_it_fits(self) -> None:
        # A failed allocation is an abort; a skipped read is not.
        for name in ("PZEM004T *pzemV01On(", "PZEM004Tv30 *pzemV03On("):
            start = SENSORS.index(name)
            body = SENSORS[start:SENSORS.index("\n}\n", start)]
            self.assertIn("ESP.getMaxFreeBlockSize() < kPzemSerialHeapNeed", body)
            self.assertIn("new (std::nothrow)", body)
            self.assertLess(body.index("getMaxFreeBlockSize"), body.index("new (std::nothrow)"))


if __name__ == "__main__":
    unittest.main()
