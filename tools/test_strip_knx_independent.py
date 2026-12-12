#!/usr/bin/env python3
"""The LED strip and KNX build independently of each other.

Until this check existed, include/LedStrip.h stopped any build with LED_STRIP
and NO_KNX (#error), because src/LedStrip.cpp included the KNX stack and called
it with no guard. Now every use of the KNX stack in the strip sits under
`#ifdef WITH_KNX` (include/Features.h), and the KNX callback only calls the
strip under LED_STRIP.

The preprocessor walk below follows #if/#ifdef/#ifndef/#else/#endif and knows
two conditions only: WITH_KNX and LED_STRIP. Anything else is treated as
"either way", so a line counts as guarded only when the guard is certain.
"""

from __future__ import annotations

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parent.parent

DIRECTIVE = re.compile(r"^\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)$")


def guarded_lines(source: str):
    """Yield (line_number, text, knx_needed, strip_needed) for every line.

    knx_needed: the line is only compiled when WITH_KNX is defined.
    strip_needed: the line is only compiled when LED_STRIP is defined.
    """
    # Each frame: (knx_needed, strip_needed) contributed by that #if branch.
    stack: list[tuple[str, bool, bool]] = []
    for number, line in enumerate(source.splitlines(), start=1):
        match = DIRECTIVE.match(line)
        if match:
            kind, rest = match.group(1), match.group(2).split("//")[0].strip()
            if kind in ("ifdef", "ifndef", "if"):
                stack.append((kind + " " + rest, kind == "ifdef" and rest == "WITH_KNX",
                              kind == "ifdef" and rest == "LED_STRIP"))
            elif kind in ("else", "elif"):
                opened, _, _ = stack.pop()
                # The other branch of "#ifndef WITH_KNX" needs KNX, and so on.
                knx = opened == "ifndef WITH_KNX" and kind == "else"
                strip = opened == "ifndef LED_STRIP" and kind == "else"
                stack.append(("else " + opened, knx, strip))
            elif kind == "endif":
                stack.pop()
            continue
        yield (number, line, any(frame[1] for frame in stack), any(frame[2] for frame in stack))
    if stack:
        raise AssertionError(f"unbalanced #if: {stack}")


KNX_STACK = re.compile(r"\bknx\.|esp-knx-ip\.h|knxIdRegister|\bKNX_CT_")


class StripAndKnxBuildIndependently(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.header = (ROOT / "include" / "LedStrip.h").read_text(encoding="utf-8")
        cls.strip = (ROOT / "src" / "LedStrip.cpp").read_text(encoding="utf-8")
        cls.actuators = (ROOT / "src" / "Actuatores.cpp").read_text(encoding="utf-8")

    def test_no_error_ties_the_strip_to_knx(self) -> None:
        self.assertNotRegex(self.header, r"#error[^\n]*NO_KNX")
        self.assertNotRegex(self.header, r"#if[^\n]*LED_STRIP[^\n]*NO_KNX[^\n]*\n\s*#error")

    def test_the_strip_reaches_the_knx_stack_only_with_knx(self) -> None:
        loose = [f"LedStrip.cpp:{n}: {text.strip()}"
                 for n, text, knx, _ in guarded_lines(self.strip)
                 if KNX_STACK.search(text.split("//")[0]) and not knx]
        self.assertEqual(loose, [], "KNX stack used without #ifdef WITH_KNX")

    def test_the_strip_knx_entry_points_exist_only_with_knx(self) -> None:
        for source, name in ((self.header, "LedStrip.h"), (self.strip, "LedStrip.cpp")):
            for n, text, knx, _ in guarded_lines(source):
                if re.search(r"\bledStripKnx(Write|Read)\s*\(", text):
                    self.assertTrue(knx, f"{name}:{n} outside #ifdef WITH_KNX")

    def test_without_knx_the_strip_is_never_on_knx(self) -> None:
        # The stored address stays (loaded, saved, shown), but the strip never
        # claims to be on the bus, and the panel is told so.
        self.assertRegex(self.strip, r"#ifndef WITH_KNX\s*\n\s*constexpr bool knxOn\(\) \{ return false; \}")
        self.assertIn('root["knx"] = knxOn();', self.strip)
        for key in ('doc["ka"] = knxAddr[0];', 'o["area"] = knxAddr[0];', 'a["area"] = knxAddr[0];'):
            self.assertIn(key, self.strip)

    def test_knx_calls_the_strip_only_when_it_is_built(self) -> None:
        calls = [(n, strip) for n, text, _, strip in guarded_lines(self.actuators)
                 if re.search(r"\bledStrip\w*\s*\(", text)]
        self.assertTrue(calls)
        for n, strip in calls:
            self.assertTrue(strip, f"Actuatores.cpp:{n} calls the strip outside #ifdef LED_STRIP")


if __name__ == "__main__":
    unittest.main()
