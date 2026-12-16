#!/usr/bin/env python3
"""The HAN meter's tariff registers, pinned to the E-Redes convention.

E-Redes (DEF-C44-509, and the display's OBIS codes 1.8.1/1.8.2/1.8.3) numbers
the periods 1 = Vazio, 2 = Ponta, 3 = Cheias: rate1/rate2/rate3 (registers
0x0026..0x0028) and "tarif" (register 0x000B) both use those numbers. The panel
once read rate2 as Cheias and rate3 as Ponta, so Ponta showed the Cheias reading
(7160 kWh) and vice versa. They are shown in the order Vazio, Ponta, Cheias.
The Home Assistant entities keep their unique_ids (rate1/rate2/rate3) so the
history is not lost, and their names follow the same convention.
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
DISCOVERY = (ROOT / "src" / "HomeAssistantMqttDiscovery.cpp").read_text(encoding="utf-8")
SLICE = INDEX[INDEX.index("const ENERGY_DRIVERS"):INDEX.index("/* Sensor state arrives")]
STATE = {"status": "HAN OK", "power": 1404, "export": 0, "powerImport": 15709.09, "powerExport": 0,
         "rate1": 5304.472, "rate2": 3243.874, "rate3": 7160.747, "tarif": 1,
         "demandControlT1": 4.6, "demandControlT2": 4.6, "demandControlT3": 4.6}
EXPECTED = {1: ("rate1", "Vazio"), 2: ("rate2", "Ponta"), 3: ("rate3", "Cheias")}


def node(expr: str) -> str:
    script = ("const esc=(s)=>String(s==null?'':s);\n" + SLICE + "\nconsole.log(JSON.stringify(" + expr + "));")
    return json.loads(subprocess.run(["node", "-e", script], check=True, capture_output=True, text=True).stdout)


def card(**changes: object) -> str:
    feature = {"id": "han", "name": "Contador HAN", "driver": "HAN_MODBUS", "state": json.dumps({**STATE, **changes})}
    return node("energyCard(" + json.dumps(feature) + ")")


@unittest.skipUnless(shutil.which("node"), "node is needed to evaluate the panel")
class HanTariffMapping(unittest.TestCase):
    def test_periods_follow_e_redes_and_read_vazio_ponta_cheias(self) -> None:
        periods = node("TARIFF_PERIODS")
        self.assertEqual([(p["t"], p["k"], p["n"]) for p in periods],
                         [(t, k, n) for t, (k, n) in sorted(EXPECTED.items())])

    def test_the_tariff_chip_uses_the_same_numbers(self) -> None:
        self.assertEqual(node("TARIFF"), {"1": "vazio", "2": "ponta", "3": "cheias"})

    def test_the_flat_energy_rows_agree(self) -> None:
        rows = {r["k"]: r["n"] for r in node("ENERGY_FIELDS") if r["k"].startswith("rate")}
        self.assertEqual(rows, {k: n.lower() for k, n in EXPECTED.values()})

    def test_the_card_shows_each_reading_under_its_period_in_order(self) -> None:
        html = card()
        rows = re.findall(r'<div class="en-p(?: now)?"><i></i><span>([^<]+)</span>(?:<em>[^<]*</em>)?<b>([^<]+)<small>', html)
        self.assertEqual(rows, [("Vazio", "5\u202f304.472"), ("Ponta", "3\u202f243.874"), ("Cheias", "7\u202f160.747")])

    def test_the_current_period_and_chip(self) -> None:
        for tarif, (_, name) in EXPECTED.items():
            html = card(tarif=tarif)
            self.assertEqual(re.findall(r'class="en-p now"><i></i><span>([^<]+)', html), [name], tarif)
            self.assertIn('<span class="chip">' + name.lower() + "</span>", html)

    def test_a_contracted_power_per_period_goes_with_its_period(self) -> None:
        html = card(demandControlT1=3.45, demandControlT2=6.9, demandControlT3=10.35)
        rows = re.findall(r'<div class="en-p(?: now)?"><i></i><span>([^<]+)</span><em>([^<]*)</em>', html)
        self.assertEqual(rows, [("Vazio", "3.5 kVA"), ("Ponta", "6.9 kVA"), ("Cheias", "10.3 kVA")])


class HanTariffHomeAssistant(unittest.TestCase):
    def test_entities_keep_their_ids_and_follow_the_convention(self) -> None:
        names = dict(re.findall(r'object\["name"\] = "([^"]+)";\s*object\["uniq_id"\] = "(rate[123])" \+ chip;', DISCOVERY))
        self.assertEqual({v: k for k, v in names.items()}, {"rate1": "Off Peak", "rate2": "Peak", "rate3": "Middle"})
        for rate in ("rate1", "rate2", "rate3"):
            self.assertIn('"{{value_json.' + rate + '}}"', DISCOVERY)


if __name__ == "__main__":
    unittest.main()
