#!/usr/bin/env python3
"""The local panel words a door the way Home Assistant reads it.

The firmware publishes the reed contact's state: "open" while the magnet holds it
shut (door closed), "closed" once the door moves away. Discovery maps "closed" to
ON, and for a door ON means open. The panel must say the same as Home Assistant.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
js = (ROOT / "webpanel/js/index.js").read_text(encoding="utf-8")
consts = (ROOT / "include/Constants.h").read_text(encoding="utf-8")
disco = (ROOT / "src/HomeAssistantMqttDiscovery.cpp").read_text(encoding="utf-8")

fails = []
on = re.search(r'windowDoornOnPayload\{"(\w+)"\}', consts).group(1)
off = re.search(r'windowDoornOffPayload\{"(\w+)"\}', consts).group(1)
if 'object[F("pl_on")] = Payloads::windowDoornOnPayload' not in disco:
    fails.append("discovery no longer maps the ON payload as this test assumes")
for driver in ("DOOR", "WINDOW"):
    m = re.search(driver + r":\s*\{([^}]*)\}", js)
    words = dict(re.findall(r'(\w+):\s*"(\w+)"', m.group(1))) if m else {}
    if words.get(on) != "aberta":
        fails.append(f"{driver}: the ON payload '{on}' must read 'aberta', got {words.get(on)!r}")
    if words.get(off) != "fechada":
        fails.append(f"{driver}: the OFF payload '{off}' must read 'fechada', got {words.get(off)!r}")

for f in fails:
    print("FAIL:", f)
print("door words:", "FAILED" if fails else "ok")
sys.exit(1 if fails else 0)
