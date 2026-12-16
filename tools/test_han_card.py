#!/usr/bin/env python3
"""The HAN card on Início (panel v2).

* Every class the card's markup uses has a rule in styles.css: the card lost its
  layout once because it kept the v1 markup (.period, .note) while v2 carried no
  CSS for it, and "Vazio4.6 kVA5304.472 kWh" ran together.
* The card, rendered with node on the screenshot values: the contracted power is
  said once when the three registers agree, gets a column only when they differ,
  the energies read to three decimals, and the flow is a pill.
"""

from __future__ import annotations

from pathlib import Path
import json
import re
import shutil
import subprocess
import unittest

ROOT = Path(__file__).resolve().parent.parent
INDEX = (ROOT / "webpanel" / "js" / "index.js").read_text(encoding="utf-8")
CSS = (ROOT / "webpanel" / "css" / "styles.css").read_text(encoding="utf-8")
SLICE = INDEX[INDEX.index("const ENERGY_DRIVERS"):INDEX.index("/* Sensor state arrives")]
CARD = {
    "id": "han", "name": "Contador HAN", "driver": "HAN_MODBUS",
    "state": {"status": "HAN OK", "dateTime": "2026-12-15 23:26:41", "power": 1404, "export": 0,
              "powerImport": 15709.09, "powerExport": 0, "rate1": 5304.472, "rate2": 3243.874,
              "rate3": 7160.747, "tarif": 1, "voltage": 231.4, "current": 6.07, "frequency": 50,
              "powerFactor": 0.998, "demandControlT1": 4.6, "demandControlT2": 4.6, "demandControlT3": 4.6},
}


def render(**changes: object) -> str:
    feature = dict(CARD, state=json.dumps({**CARD["state"], **changes}))
    script = (
        "const esc=(s)=>String(s==null?'':s).replace(/[&<>\"']/g,(c)=>({'&':'&amp;','<':'&lt;','>':'&gt;','\"':'&quot;',\"'\":'&#39;'}[c]));\n"
        + SLICE + "\nconsole.log(energyCard(" + json.dumps(feature) + "));"
    )
    return subprocess.run(["node", "-e", script], check=True, capture_output=True, text=True).stdout


class HanCardStyles(unittest.TestCase):
    def test_every_class_of_the_card_has_a_rule(self) -> None:
        card = INDEX[INDEX.index("function energyCard(f)"):INDEX.index("/* Sensor state arrives")]
        classes = set()
        for value in re.findall(r'class="([^"\']+)', card):
            classes.update(c for c in value.split() if c.startswith("en-") or c in ("period", "kv", "sub"))
        self.assertTrue({"en-flow", "en-sec", "en-p", "en-per", "en-stat", "en-stats", "en-foot"} <= classes, classes)
        for name in sorted(classes):
            self.assertIn("." + name, CSS, name)
        # The v1 rows that v2 never styled are gone from the card.
        self.assertNotIn('class="period', card)
        self.assertNotIn('class="note" style=', card)

    def test_the_flow_is_a_pill_not_a_box(self) -> None:
        self.assertIn('class="en-flow"><span class="chip', INDEX)
        self.assertIn(".tile.energy .en-flow", CSS)


@unittest.skipUnless(shutil.which("node"), "node is needed to render the card")
class HanCardRendered(unittest.TestCase):
    def test_one_contracted_power_is_said_once(self) -> None:
        html = render()
        self.assertEqual(html.count("4.6 kVA"), 1)
        self.assertIn("potência contratada", html)
        self.assertNotIn("<em>", html)
        self.assertNotIn("contratado</em>", html)
        for reading in ("5\u202f304.472", "3\u202f243.874", "7\u202f160.747"):
            self.assertIn(reading, html)
        self.assertIn("15\u202f709.090", html)
        self.assertIn("0.000", html)

    def test_periods_with_their_own_power_get_a_column(self) -> None:
        html = render(demandControlT1=3.45, demandControlT2=6.9, demandControlT3=10.35)
        self.assertNotIn("potência contratada", html)
        for limit in ("3.5 kVA", "6.9 kVA", "10.3 kVA"):
            self.assertIn(limit, html)
        self.assertIn("en-per lim", html)

    def test_a_meter_that_reports_no_contract_shows_none(self) -> None:
        state = {k: v for k, v in CARD["state"].items() if not k.startswith("demandControl")}
        feature = dict(CARD, state=json.dumps(state))
        script = ("const esc=(s)=>String(s);\n" + SLICE + "\nconsole.log(energyCard(" + json.dumps(feature) + "));")
        html = subprocess.run(["node", "-e", script], check=True, capture_output=True, text=True).stdout
        self.assertNotIn("kVA", html)
        self.assertIn("Vazio", html)

    def test_the_flow_pill_follows_the_direction(self) -> None:
        self.assertIn('chip warn"><i class="dot"></i>a consumir da rede', render())
        self.assertIn('chip ok"><i class="dot"></i>a exportar para a rede', render(power=0, export=2310))
        self.assertIn('chip "><i class="dot"></i>sem trânsito', render(power=0, export=0))

    def test_the_current_period_is_marked(self) -> None:
        html = render(tarif=3)
        self.assertEqual(len(re.findall(r'class="en-p now"><i></i><span>Cheias', html)), 1)
        self.assertEqual(html.count("en-p now"), 1)

    def test_the_headline_power_is_not_repeated_in_the_rows(self) -> None:
        html = render()
        self.assertEqual(html.count("1\u202f404"), 1)
        self.assertNotIn("<span>potência</span>", html)


if __name__ == "__main__":
    unittest.main()
