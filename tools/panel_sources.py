"""The web panel's JavaScript, as the source-contract tests read it.

Since the v2 panel the code is split: js/index.js is the core every page load
carries; js/wizard.js (the function editor and the «Adicionar função»
assistant) and js/pins.js (the «Pinos» screen) are fetched only when opened.
The contracts are about what the panel does, not which file holds it, so they
read the three as one.
"""

from __future__ import annotations

from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PANEL_JS = ("index.js", "wizard.js", "pins.js", "flavor-base.js", "flavor-led.js", "flavor-heat.js",
            "flavor-irrigation.js", "flavor-deye.js")


def panel_js() -> str:
    return "\n".join((ROOT / "webpanel" / "js" / name).read_text(encoding="utf-8") for name in PANEL_JS)
