"""Firmware source text as the source contracts compare it.

The ESP8266 keeps literal JSON keys, values and route paths in flash: written
F("key"), ROUTE("/path") and deviceLogP(PSTR("text")). What a contract checks
is the key, the path or the text, not where the literal is stored, so the
contracts that read those files see them as plain literals: F("key") reads as
"key" and deviceLogP(PSTR("text")) as deviceLog("text").
"""

from __future__ import annotations

import re
from pathlib import Path

_LITERAL = r'("(?:[^"\\\n]|\\.)*")'
_WRAPPED = re.compile(r"\b(?:F|ROUTE)\(" + _LITERAL + r"\)")
_LOG_P = re.compile(r"\bdeviceLogP\(PSTR\(" + _LITERAL + r"\)")


def plain(text: str) -> str:
    text = _LOG_P.sub(r"deviceLog(\1", text)
    return _WRAPPED.sub(r"\1", text)


def read(path: Path | str) -> str:
    return plain(Path(path).read_text(encoding="utf-8"))
