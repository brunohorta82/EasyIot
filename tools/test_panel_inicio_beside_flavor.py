#!/usr/bin/env python3
"""Início is in every menu, beside a flavor screen too.

A gate board that also reads a Deye inverter lost its «Abrir / fechar» tile when the Inversor screen took
Início's place (Nuno Barradas, 9.281), and an air conditioner board had nowhere to show its network
(Miguel, 9.310): the flavor opens first, and Início keeps an address of its own.
"""

from __future__ import annotations

from pathlib import Path
import unittest

JS = (Path(__file__).resolve().parent.parent / "webpanel" / "js" / "index.js").read_text(encoding="utf-8")


def body(name: str) -> str:
    start = JS.index("function " + name + "(")
    return JS[start:JS.index("\n}\n", start)]


class InicioBesideFlavor(unittest.TestCase):
    def test_the_menu_always_has_inicio_and_gives_it_an_address(self) -> None:
        nav = body("navItems")
        self.assertNotIn('"dashboard" && fl.length &&', nav.replace("? HOME_ROUTE", ""))
        self.assertNotIn("return;", nav)
        self.assertIn('n[0] === "dashboard" && fl.length ? HOME_ROUTE : ROUTES[n[0]]', nav)
        self.assertIn('const HOME_ROUTE = "inicio";', JS)
        self.assertNotIn("inicioBesideFlavors", JS)

    def test_the_address_always_opens_inicio(self) -> None:
        route = body("parseRoute")
        self.assertIn('if (h === HOME_ROUTE) return ["dashboard", ""];', route)
        # "#/" still opens the flavor first.
        self.assertIn('return fl.length ? ["flavor", fl[0]] : ["dashboard", ""];', route)

    def test_on_a_phone_inicio_is_on_the_bar_not_under_mais(self) -> None:
        self.assertIn('["dashboard", "features", "pins", "wifi"].indexOf(i.key) >= 0', body("renderNav"))


if __name__ == "__main__":
    unittest.main()
