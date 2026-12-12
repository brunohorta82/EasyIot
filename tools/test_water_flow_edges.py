#!/usr/bin/env python3
"""Water meter flow from half turns: host test of Sensor::noteWaterEdge.

The function body is taken from src/Sensors.cpp as written and compiled into a
stand-in struct, so the test runs the real arithmetic rather than a copy of it.
"""

from __future__ import annotations

import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCE = (ROOT / "src" / "Sensors.cpp").read_text(encoding="utf-8")


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _body() -> str:
    match = re.search(r"bool Sensor::noteWaterEdge\(unsigned long now\)\n(\{.*?\n\})\n", SOURCE, re.S)
    if not match:
        raise AssertionError("noteWaterEdge not found in src/Sensors.cpp")
    return match.group(1)


HARNESS = r"""
#include <cstdio>
struct Meter {
  double waterFlow = 0.0;
  double litersPerTurn = 1.0;
  unsigned long waterLastEdge = 0ul;
  unsigned long waterEdgeBefore = 0ul;
  bool noteWaterEdge(unsigned long now) BODY
};
int main() {
  Meter m;
  // Each line: time of a crossing; prints whether it announced and the flow.
  unsigned long t;
  while (std::scanf("%lu", &t) == 1) {
    if (t == 0ul) { m.waterFlow = 0.0; m.waterLastEdge = m.waterEdgeBefore = 0ul; std::printf("reset\n"); continue; }
    const bool first = m.noteWaterEdge(t);
    std::printf("%d %.2f\n", first ? 1 : 0, m.waterFlow);
  }
  return 0;
}
"""


class WaterFlowEdgesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        compiler = _compiler()
        if compiler is None:
            raise unittest.SkipTest("no host C++ compiler")
        cls.tmp = tempfile.TemporaryDirectory()
        src = Path(cls.tmp.name) / "edges.cpp"
        src.write_text(HARNESS.replace("BODY", _body()), encoding="utf-8")
        cls.exe = Path(cls.tmp.name) / "edges"
        subprocess.run([compiler, "-std=c++11", "-O0", "-o", str(cls.exe), str(src)], check=True)

    @classmethod
    def tearDownClass(cls) -> None:
        cls.tmp.cleanup()

    def run_edges(self, times: list[int]) -> list[str]:
        out = subprocess.run([str(self.exe)], input="\n".join(map(str, times)) + "\n",
                             capture_output=True, text=True, check=True).stdout
        return out.split("\n")[:-1]

    def test_flow_after_half_a_turn(self) -> None:
        # 10 L/min: a litre every 6 s, a crossing every 3 s.
        self.assertEqual(self.run_edges([100000, 103000, 106000, 109000]),
                         ["0 0.00", "1 10.00", "0 10.00", "0 10.00"])

    def test_uneven_halves_settle_on_whole_turns(self) -> None:
        # Halves of 2 s and 4 s: the first figure is from half a turn, the rest
        # span a whole turn and do not alternate.
        self.assertEqual(self.run_edges([100000, 102000, 106000, 108000, 112000]),
                         ["0 0.00", "1 15.00", "0 10.00", "0 10.00", "0 10.00"])

    def test_previous_draw_is_not_a_rate(self) -> None:
        # The last crossing of a draw an hour ago gives no figure.
        self.assertEqual(self.run_edges([100000, 3700000]), ["0 0.00", "0 0.00"])

    def test_glitch_above_overload_is_ignored(self) -> None:
        # Two crossings 0.2 s apart would be 150 L/min: not water, no figure.
        self.assertEqual(self.run_edges([100000, 100200]), ["0 0.00", "0 0.00"])

    def test_draw_after_stop_starts_afresh(self) -> None:
        self.assertEqual(self.run_edges([100000, 103000, 0, 110000, 113000]),
                         ["0 0.00", "1 10.00", "reset", "0 0.00", "1 10.00"])


class WaterFlowContractsTest(unittest.TestCase):
    def test_falling_crossing_announces_first_flow(self) -> None:
        self.assertRegex(SOURCE, r"waterAbove = false;\s*(//[^\n]*\n\s*)*if \(noteWaterEdge\(millis\(\)\)\)\s*publishWaterState\(\);")

    def test_rising_crossing_times_the_edge(self) -> None:
        self.assertIn("noteWaterEdge(now);\n        waterLastTurn = now;", SOURCE)

    def test_stop_follows_the_pace(self) -> None:
        self.assertIn("3ul * (waterLastEdge - waterEdgeBefore)", SOURCE)
        self.assertIn("paced < 6000ul ? 6000ul : (paced > 20000ul ? 20000ul : paced)", SOURCE)
        self.assertIn("waterLastEdge = waterEdgeBefore = 0ul;", SOURCE)


if __name__ == "__main__":
    unittest.main()
