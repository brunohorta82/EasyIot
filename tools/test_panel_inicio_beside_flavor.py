#!/usr/bin/env python3
"""Início stays in the menu beside a flavor screen when the board drives other accessories.

A gate board that also reads a Deye inverter lost its «Abrir / fechar» tile: the Inversor screen took
Início's place and the gate has no tile anywhere else (Nuno Barradas, 9.281).
"""

from __future__ import annotations

from pathlib import Path
import unittest

JS = (Path(__file__).resolve().parent.parent / "webpanel" / "js" / "index.js").read_text(encoding="utf-8")


def body(name: str) -> str:
    start = JS.index("function " + name + "(")
    return JS[start:JS.index("\n}\n", start)]


class InicioBesideFlavor(unittest.TestCase):
    def test_a_flavor_owns_only_its_own_equipment(self) -> None:
        owns = body("flavorOwns")
        self.assertIn('fl.indexOf("deye") >= 0 && isDeye(f)', owns)
        self.assertIn('fl.indexOf("irrigation") >= 0 && f.driver === "GARDEN_VALVE"', owns)

    def test_only_accessories_bring_inicio_back(self) -> None:
        # A bridge with nothing but the inverter and its probes keeps the flavor as its home.
        self.assertIn("isDashboardAccessory(f) && !flavorOwns(f, fl)", body("inicioBesideFlavors"))

    def test_the_menu_keeps_inicio_and_gives_it_an_address(self) -> None:
        nav = body("navItems")
        self.assertIn("const keepHome = fl.length > 0 && inicioBesideFlavors(fl);", nav)
        self.assertIn('if (n[0] === "dashboard" && fl.length && !keepHome) return;', nav)
        self.assertIn('n[0] === "dashboard" && fl.length ? HOME_ROUTE : ROUTES[n[0]]', nav)
        self.assertIn('const HOME_ROUTE = "inicio";', JS)

    def test_the_address_opens_inicio_only_when_it_is_in_the_menu(self) -> None:
        route = body("parseRoute")
        self.assertIn('if (h === HOME_ROUTE && (!fl.length || inicioBesideFlavors(fl))) return ["dashboard", ""];', route)
        # "#/" still opens the flavor first.
        self.assertIn('return fl.length ? ["flavor", fl[0]] : ["dashboard", ""];', route)


if __name__ == "__main__":
    unittest.main()
