#!/usr/bin/env python3
"""The HTTP reason phrases of our AsyncWebServer fork live in flash.

The pinned fork returns them as PSTR literals and copies the phrase into a
small buffer before formatting the status line. This checks, at the pinned
commit, that every phrase fits that buffer and that each status code keeps
the phrase it had before the change (8fc2448), so the status line every
response starts with is byte-identical.

The library is fetched with git. Without network it is skipped locally and
fails on CI.
"""

from __future__ import annotations

import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PIN = re.compile(r"AsyncWebServer=(https://github\.com/brunohorta82/ESPAsyncWebServer\.git)#([0-9a-f]{40})")
BEFORE = "8fc244820f2c64fee371692db4cc9c95743cf129"


def _fetch(url: str, commit: str, into: Path) -> str | None:
    try:
        for command in (["git", "init", "-q", str(into)],
                        ["git", "-C", str(into), "fetch", "-q", "--depth", "1", url, commit],
                        ["git", "-C", str(into), "checkout", "-q", "FETCH_HEAD"]):
            subprocess.run(command, check=True, capture_output=True, timeout=120)
    except (OSError, subprocess.SubprocessError):
        return None
    source = into / "src" / "WebResponses.cpp"
    return source.read_text(encoding="utf-8") if source.is_file() else None


def _phrases(source: str) -> dict[int, tuple[str, bool]]:
    start = source.index("AsyncWebServerResponse::_responseCodeToString(int code)")
    body = source[start:source.index("\n}\n", start)]
    found = {}
    for code, flash, plain in re.findall(r'case (\d+): return (?:PSTR\("([^"]*)"\)|"([^"]*)");', body):
        found[int(code)] = (flash or plain, bool(flash))
    return found


class ReasonPhrasesInFlash(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        pins = set(PIN.findall((ROOT / "platformio.ini").read_text(encoding="utf-8")))
        if len(pins) != 1:
            raise AssertionError(f"every env must pin the same AsyncWebServer commit: {pins}")
        url, commit = pins.pop()
        cls.tmp = tempfile.TemporaryDirectory()
        cls.now = _fetch(url, commit, Path(cls.tmp.name) / "now")
        cls.before = _fetch(url, BEFORE, Path(cls.tmp.name) / "before")
        if cls.now is None or cls.before is None:
            cls.tmp.cleanup()
            if os.environ.get("CI"):
                raise AssertionError("could not fetch the pinned AsyncWebServer fork")
            raise unittest.SkipTest("no network to fetch the AsyncWebServer fork")

    @classmethod
    def tearDownClass(cls) -> None:
        cls.tmp.cleanup()

    def test_every_code_keeps_its_phrase(self) -> None:
        now = {code: text for code, (text, _) in _phrases(self.now).items()}
        before = {code: text for code, (text, _) in _phrases(self.before).items()}
        self.assertGreater(len(before), 30)
        self.assertEqual(now, before)

    def test_every_phrase_is_in_flash_and_fits_the_buffer(self) -> None:
        size = int(re.search(r"char reason\[(\d+)\];", self.now).group(1))
        for code, (text, flash) in _phrases(self.now).items():
            self.assertTrue(flash, f"{code} is not in flash")
            self.assertLess(len(text), size, f"{code} {text!r} does not fit char reason[{size}]")
        self.assertIn("strncpy_P(reason, _responseCodeToString(_code), sizeof(reason) - 1);", self.now)
        self.assertIn('snprintf(buf, bufSize, "HTTP/1.%d %d %s\\r\\n", version, _code, reason);', self.now)


if __name__ == "__main__":
    unittest.main(verbosity=0, argv=[sys.argv[0]])
