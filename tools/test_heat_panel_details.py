#!/usr/bin/env python3
"""Caldeira «Sondas, ligações, potências e ecrã» stays open across a state redraw.

The screen is rebuilt every few seconds from /boilerstate. That <details> was
created closed, so it collapsed a moment after being opened and a half-edited
pin form was discarded. While it is open the form node is kept; the LCD copy
and the probe list are refreshed in place.

The same full redraw on Fita LED must keep «Geometria e paleta própria» open.
Motor and Rega already remember what is expanded and do not rebuild it on the
live tick.
"""

from __future__ import annotations

from pathlib import Path
import subprocess
import textwrap
import unittest

ROOT = Path(__file__).resolve().parent.parent
HEAT = ROOT / "webpanel" / "js" / "flavor-heat.js"
LED = ROOT / "webpanel" / "js" / "flavor-led.js"
MOTOR = ROOT / "webpanel" / "js" / "flavor-motor.js"
IRR = ROOT / "webpanel" / "js" / "flavor-irrigation.js"

NODE = r"""
const fs = require("fs");
const vm = require("vm");

function el(tag) {
  const node = {
    tagName: tag.toUpperCase(), id: "", open: false, value: "", textContent: "",
    innerHTML: "", children: [], parent: null, parentNode: null,
  };
  node.append = (child) => {
    child.remove();
    child.parent = node;
    child.parentNode = node;
    node.children.push(child);
  };
  node.remove = () => {
    const p = node.parent;
    if (!p) return;
    p.children = p.children.filter((c) => c !== node);
    node.parent = null;
    node.parentNode = null;
  };
  node.querySelector = (sel) => find(node, sel.slice(1));
  node.replaceChild = (neu, old) => {
    const i = node.children.indexOf(old);
    if (i < 0) throw new Error("replaceChild: not a child");
    neu.remove();
    neu.parent = node;
    neu.parentNode = node;
    node.children[i] = neu;
    old.parent = null;
    old.parentNode = null;
  };
  return node;
}
function find(node, id) {
  if (node.id === id) return node;
  for (const c of node.children) {
    const f = find(c, id);
    if (f) return f;
  }
  return null;
}

const root = el("div");
const byId = () => null;
const document = {
  addEventListener() {},
  getElementById(id) { return find(root, id); },
  activeElement: null,
};
const pass = (cur, k, h) => '<div class="fx-pane" data-pane="' + k + '">' + (h || "") + "</div>";
const ctx = {
  console, setTimeout, clearTimeout, setInterval, clearInterval,
  document, Math, Date, JSON, Number, Object, Array, String, RegExp,
  parseInt, isNaN,
  config: {
    boiler: {
      name: "Caldeira", lcdAddr: 39, sda: 21, scl: 22, dallas: 4, pump: 18, heater: 19,
      btnMenu: -1, btnPlus: -1, btnMinus: -1, btnPower: -1,
      heaterWatts: 6500, pumpWatts: 70, romW: "", romR: "",
    },
    usablePins: [4, 18, 19, 21, 22],
    inputOnlyPins: [],
  },
  fxBusy: () => false,
  fxClamp: (v, a, b) => Math.min(b, Math.max(a, v)),
  fxHead: () => "", fxChip: () => "", fxEmpty: () => "", fxBtn: () => "", fxLink: () => "",
  fxK: () => "", fxBdg: () => "", fxNote: () => "", fxTabs: () => "", fxStp: () => "", fxHH: () => "",
  fxCard: (t, r, b) => b || "",
  fxPane: pass,
  fxN: (v) => String(v), fxN0: (v) => String(Math.round(Number(v) || 0)),
  ic: () => "",
  esc: (s) => String(s == null ? "" : s),
  pinOwners: () => ({}),
  loadScript: () => Promise.resolve(),
  $: (id) => document.getElementById(id),
  api: () => Promise.resolve({}),
  toast() {}, armed: () => false, adopt: (c) => c, renderAll() {}, wireFeatureEvents() {},
  readConfig: () => Promise.resolve({}), featureError: () => "", withWizard(fn) { fn(); },
  EIOT: { registerFlavor() {}, ctx: () => ({ setFlavorError() {} }) },
};
vm.createContext(ctx);
const src = fs.readFileSync(process.argv[1], "utf8") + `
globalThis.__heat = {
  paint: htPaint,
  state: htS,
  set(el, k) { htEl = el; htKind = k; },
};
`;
vm.runInContext(src, ctx);
const heat = ctx.__heat;

function tree() {
  root.children = [];
  const det = el("details");
  det.id = "bl-aj";
  det.open = true;
  const hw = el("div");
  hw.id = "bl-hw";
  const lcd = el("pre");
  lcd.id = "bl-lcd";
  lcd.textContent = "OLD";
  const st = el("p");
  st.id = "bl-lcd-st";
  const form = el("div");
  form.id = "fc-boiler";
  const name = el("input");
  name.id = "bl-hw-name";
  name.value = "Sala técnica";
  const watts = el("input");
  watts.id = "bl-hw-hw";
  watts.value = "4200";
  const rom = el("select");
  rom.id = "bl-hw-romW";
  rom.value = "AABB";
  const info = el("span");
  info.id = "bl-probes-info";
  form.append(name);
  form.append(watts);
  form.append(rom);
  form.append(info);
  hw.append(lcd);
  hw.append(st);
  hw.append(form);
  det.append(hw);
  root.append(det);
  return { det, hw, name, watts, rom, lcd };
}

const state = {
  on: true, tempWater: 45.2, tempReturn: 30.1, roomTemp: 21, spRoom: 21,
  heater: true, pump: false, heaterWatts: 6500, pumpWatts: 70,
  spHeater: 50, diffHeater: 3, spPump: 30, diffPump: 3, diffRoom: 0.5,
  kwhHeater: 1, kwhPump: 0.1, kwhTotal: 1.1,
  espNowPairedMac: "", ownMac: "AA:BB:CC:DD:EE:FF", wifiChannel: 6,
  lcdOk: true, menu: 0,
  probes: [{ rom: "AABB", temp: 45.2 }, { rom: "CCDD", temp: 30.1 }],
};

heat.set(root, "boiler");
heat.state("boiler").st = state;
heat.state("boiler").tab = "aj";

let html = "";
Object.defineProperty(root, "innerHTML", {
  set(v) {
    html = String(v);
    root.children = [];
    if (!html.includes('id="bl-aj"')) return;
    const det = el("details");
    det.id = "bl-aj";
    det.open = html.includes('id="bl-aj" open>');
    const hw = el("div");
    hw.id = "bl-hw";
    det.append(hw);
    root.append(det);
  },
  get() { return html; },
});

const open = tree();
heat.paint("boiler");
if (!html.includes('id="bl-aj" open>')) throw new Error("open redraw dropped the open attribute: " + html.slice(html.indexOf("bl-aj"), html.indexOf("bl-aj") + 80));
if (!html.includes('id="bl-hw"></div>')) throw new Error("open redraw rebuilt the hardware form");
if (find(root, "bl-hw") !== open.hw) throw new Error("open redraw replaced the form node");
if (open.watts.value !== "4200") throw new Error("edited power was reset to " + open.watts.value);
if (open.name.value !== "Sala técnica") throw new Error("edited name was reset");
if (!find(root, "bl-aj").open) throw new Error("details is closed after the redraw");
if (!open.lcd.textContent.includes("45.2")) throw new Error("LCD was not refreshed: " + open.lcd.textContent);
if (!String(open.rom.innerHTML).includes("CCDD")) throw new Error("probe list was not refreshed: " + open.rom.innerHTML);

find(root, "bl-aj").open = false;
open.watts.value = "1111";
heat.paint("boiler");
if (html.includes('id="bl-aj" open>')) throw new Error("closed section was forced open");
if (!html.includes('id="fc-boiler"')) throw new Error("closed section did not rebuild the form");
if (!html.includes('value="6500"')) throw new Error("rebuilt form did not use the saved power");
if (html.includes("1111")) throw new Error("a closed section kept an unsaved edit");

console.log("ok");
"""


class HeatDetailsTests(unittest.TestCase):
    def test_open_hardware_block_survives_a_state_redraw(self) -> None:
        script = textwrap.dedent(NODE)
        run = subprocess.run(
            ["node", "-e", script, str(HEAT)],
            check=False, capture_output=True, text=True,
        )
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertIn("ok", run.stdout)

    def test_sources_parse(self) -> None:
        for path in (HEAT, LED):
            subprocess.run(["node", "--check", str(path)], check=True)

    def test_led_geometry_section_remembers_open(self) -> None:
        src = LED.read_text(encoding="utf-8")
        self.assertIn('id="lf-geo"', src)
        self.assertIn("lfGeoOpen", src)
        render = src.split("function lfRender()", 1)[1].split("function lfPaint()", 1)[0]
        self.assertIn("geo.open", render)
        self.assertLess(render.index("geo.open"), render.index("el.innerHTML = lfMarkup()"))

    def test_motor_and_irrigation_do_not_rebuild_an_open_block_on_the_tick(self) -> None:
        motor = MOTOR.read_text(encoding="utf-8")
        self.assertIn('aria-expanded="' + "' + hwOpen", motor)
        live = motor.split("function renderLive()", 1)[1].split("function onClick", 1)[0]
        self.assertNotIn("mo-hw", live)
        irr = IRR.read_text(encoding="utf-8")
        self.assertIn("irrOpen[prog.id]", irr)
        tick = irr.split("setInterval(() => {", 1)[1].split("}, 1000);", 1)[0]
        self.assertNotIn("renderIrrPrograms", tick)
        self.assertNotIn("innerHTML", tick)


if __name__ == "__main__":
    unittest.main()
