let baseUrl = (location.origin && location.origin !== "null") ? location.origin : "";
/* OnOfre device panel v2 — núcleo (Início, Funções, Wi-Fi, MQTT, Sistema).
   The build strips this first line and injects `let baseUrl = ""` so the embedded
   copy talks to whatever address the device was reached at.

   Lazy parts, fetched only when needed (Content-Encoding: gzip, own ETag):
   - /js/pins.js   the «Pinos» screen (the board as a breaker panel, GET /api/pins);
   - /js/wizard.js «Adicionar função» and the function editor (pins, KNX, radar…).
   Flavor screens (LED, Caldeira, Rega, Clima, Inversor) plug in through
   EIOT.flavors: see FLAVOR_FILES and showFlavor() below. */

var config = {};          // last config read from the device
var dirty = false;        // unsaved edits in the forms
var dirtyKeys = {};       // what is unsaved, for "N alterações por guardar"
var removed = [];         // feature ids queued for removal
var heapHistory = [];     // free heap samples, for the sparkline
var climateHistory = {};  // browser-only samples, keyed by feature id
var logPaused = false;
var logLines = [];
var source = null;
var featureEventHandlers = [];
var screen = "dashboard"; // the screen on show (body[data-screen])
var activeFlavor = "";    // the flavor screen on show, when screen === "flavor"
var featFilter = "all";
var openFeature = null;   // id of the expanded row in Funções
var bootSeen = "";        // bootId of the first answer: a change means a restart

const $ = (id) => document.getElementById(id);
const esc = (s) => String(s == null ? "" : s).replace(/[&<>"']/g,
  (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
const ic = (n) => '<svg class="i"><use href="#' + n + '"/></svg>';

/* ---------------- shared helpers (unchanged from v1) ---------------- */
/* Drivers the firmware can create, grouped for the picker. `pins` is how many
   GPIOs prepareNewFeature() expects — the form follows it. `m` is the firmware
   module the driver needs (include/Features.h): see hasModule(). `o` marks an
   actuator: the relay outputs it drives when it has any (two for a cover:
   down, up — the order prepareCover() uses); with none it is virtual. */
const DRIVERS = [
  { g: "Luzes e tomadas", items: [
    { v: 7, m: "actuators", t: "LIGHT_PUSH", n: "Luz · botão de pressão", pins: 1, o: 1 },
    { v: 8, m: "actuators", t: "LIGHT_LATCH", n: "Luz · interruptor", pins: 1, o: 1 },
    { v: 1, m: "actuators", t: "SWITCH_PUSH", n: "Tomada · botão de pressão", pins: 1, o: 1 },
    { v: 2, m: "actuators", t: "SWITCH_LATCH", n: "Tomada · interruptor", pins: 1, o: 1 },
  ]},
  { g: "Estores e portões", items: [
    { v: 3, m: "actuators", t: "COVER_SINGLE_PUSH", n: "Estore · um botão", pins: 1, o: 2 },
    // inputs[0] opens (subir), inputs[1] closes (descer): Actuator::rebuildInputHandlers().
    { v: 4, m: "actuators", t: "COVER_DUAL_PUSH", n: "Estore · dois botões", pins: 2, o: 2, l: ["ENTRADA (botão) · subir", "ENTRADA (botão) · descer"] },
    { v: 5, m: "actuators", t: "COVER_DUAL_LATCH", n: "Estore · dois interruptores", pins: 2, o: 2, l: ["ENTRADA (botão) · subir", "ENTRADA (botão) · descer"] },
    // A gate's input is its open/closed sensor once it drives a relay.
    { v: 9, m: "actuators", t: "GARAGE_PUSH", n: "Portão", pins: 1, o: 1, l: ["ENTRADA (sensor)"] },
    { v: 10, m: "valves", t: "GARDEN_VALVE", n: "Válvula de rega", pins: 1, o: 1 },
  ]},
  { g: "Iluminação LED", items: [
    { v: 200, t: "LED_STRIP", n: "Fita LED (WS2812 / WS2813 / WS2815)", pins: 1 },
  ]},
  { g: "Aquecimento e Clima", items: [
    { v: 201, t: "BOILER", n: "Aquecimento Central (Caldeira)", pins: 2, l: ["PINO 1-WIRE (DS18B20)", "PINO BOMBA (RELÉ)"] },
  ]},
  { g: "Sensores", items: [
    { v: 111, m: "sensors_basic", t: "DHT_11", n: "DHT11 · temperatura e humidade", pins: 1 },
    { v: 121, m: "sensors_basic", t: "DHT_21", n: "DHT21 · temperatura e humidade", pins: 1 },
    { v: 122, m: "sensors_basic", t: "DHT_22", n: "DHT22 · temperatura e humidade", pins: 1 },
    { v: 90, m: "sensors_basic", t: "DS18B20", n: "DS18B20 · temperatura", pins: 1 },
    { v: 84, m: "sensors_basic", t: "DOOR", n: "Sensor de porta", pins: 1 },
    { v: 85, m: "sensors_basic", t: "WINDOW", n: "Sensor de janela", pins: 1 },
    { v: 82, m: "sensors_basic", t: "PIR", n: "Movimento (PIR)", pins: 1 },
    { v: 83, m: "sensors_basic", t: "RAIN", n: "Chuva", pins: 1 },
    { v: 93, m: "sensors_basic", t: "HCSR04", n: "Distância (HC-SR04)", pins: 2 },
    { v: 95, m: "water_meter", t: "LDC1612", n: "Contador de água (LDC1612)", pins: 2 },
    { v: 94, m: "ld2410", t: "LD2410", n: "Presença (LD2410)", pins: 2, l: ["PINO RX", "PINO TX"] },
    { v: 96, m: "presence_ld", t: "LD2420", n: "Presença (LD2420)", pins: 2, l: ["PINO RX", "PINO TX"] },
    { v: 100, m: "presence_ld", t: "LD2412", n: "Presença (LD2412)", pins: 2, l: ["PINO RX", "PINO TX"] },
    { v: 97, m: "tofsense", t: "TOFSENSE", n: "Distância laser (TOFSense)", pins: 2, l: ["PINO RX", "PINO TX"] },
    { v: 101, m: "tofsense", t: "SEN0676", n: "Nível por radar (SEN0676)", pins: 2, l: ["PINO RX", "PINO TX"] },
    { v: 71, m: "pzem", t: "PZEM_004T_V03", n: "Contador PZEM v3", pins: 2 },
    { v: 72, m: "pzem", t: "PZEM_004T_V01", n: "Contador PZEM v1", pins: 2 },
    // No pins: it reads the inverter's Solarman logger over the LAN (ESP32 only).
    { v: 98, t: "DEYE_SOLARMAN", n: "Inversor Deye (por IP)", pins: 0 },
    // No pins either: it reads the inverter's WiBLE logger over Bluetooth
    // (only the firmwares that carry the Bluetooth stack offer it).
    { v: 99, t: "DEYE_BLE", n: "Inversor Deye (por Bluetooth)", pins: 0 },
  ]},
];

const DEYE_DRIVER = 98;

const DEYE_BLE_DRIVER = 99;

const driverInfo = (v) => {
  for (const g of DRIVERS) for (const d of g.items) if (d.v === v) return d;
  return null;
};

/* The GPIOs this board can drive a relay from (validOutputPin()): outInPins
   leaves out what the antenna reserves; older firmware only reports usablePins. */
const outputPins = () => (config.outInPins || config.usablePins || []).slice().sort((a, b) => a - b);

const NO_OUTPUT = '<option value="">Nenhuma (virtual)</option>';

/* How many relays an actuator of this driver name drives: two for a cover. */
const relayCount = (driver) => String(driver || "").indexOf("COVER") === 0 ? 2 : 1;

const outputLabel = (n, k) => n > 1 ? "SAÍDA (relé) · " + (k === 0 ? "descer" : "subir") : "SAÍDA (relé)";

/* Drivers a device may report but the panel cannot create — a template or an
   older firmware put them there, and they still deserve a readable name. */
const EXTRA_DRIVER_LABELS = {
  HAN_MODBUS: "Contador de energia HAN",
  HAN_MODBUS_8N2: "Contador de energia HAN (8N2)",
  SHT4X: "SHT4x · temperatura e humidade",
  LTR303: "Sensor de luminosidade",
  TMF882X: "Distância (TMF882x)",
  LOCK_PUSH: "Fechadura",
  INVALID: "desconhecido",
};

/* /config reports the driver as a token; show it in the words the apps use. */
function driverLabel(token) {
  if (!token) return "—";
  for (const g of DRIVERS) for (const d of g.items) if (d.t === token) return d.n;
  return EXTRA_DRIVER_LABELS[token] || token;
}

const TEMPLATES = [
  { v: 1, m: "actuators", n: "Duas luzes" }, { v: 2, m: "actuators", n: "Duas tomadas" },
  { v: 3, m: "actuators", n: "Estore" }, { v: 4, m: "actuators", n: "Portão" },
  { v: 5, m: "han", n: "Contador HAN" }, { v: 6, m: "irrigation", n: "Rega" },
  { v: 7, m: "water_meter", n: "Contador de água" }, { v: 9, n: "Aquecimento Central" }, { v: 10, n: "Termostato" },
  { v: 11, n: "Fita LED" },
];

/* Which presets this firmware can apply: the boiler ones need BOILER_SUPPORT, and
   "Fita LED" a board whose strip pin is its own (ledStripPin, the SP803E). */
function templateOffered(t) {
  if (!hasModule(t.m)) return false;
  if (t.v === 9 || t.v === 10) return typeof config !== "undefined" && config && config.boilerSupport === true;
  if (t.v === 11) return typeof config !== "undefined" && config && config.ledSupport === true && config.ledStripPin != null;
  return true;
}

/* Whether this firmware image carries a module. A newer /config lists the
   modules of the image (`modules`); an older firmware does not, and carries
   them all. A driver or template with no `m` belongs to the base. */
function hasModule(m) {
  if (!m) return true;
  const mods = typeof config !== "undefined" && config && Array.isArray(config.modules) ? config.modules : null;
  return !mods || mods.indexOf(m) >= 0;
}

/* The drivers this firmware can create: the image's modules (/config "modules")
   and the hardware it reports (LED strip, boiler, Deye). Shared by the
   «Adicionar função» assistant and by whoever decides to show its button. */
function offeredDrivers() {
  // The strip is offered only by firmwares that carry it; the ESP8266 has no memory for it.
  return DRIVERS.filter((g) => (config.ledSupport === true || !g.items.some((d) => d.v === 200)) && (config.boilerSupport === true || !g.items.some((d) => d.v === 201)))
    // The inverter reader is ESP32-only: an ESP8266 reports no deyeSupport.
    .map((g) => ({ g: g.g, items: g.items.filter((d) => (d.v !== DEYE_DRIVER || config.deyeSupport === true) &&
      // The Bluetooth reader only where the firmware carries the Bluetooth stack.
      (d.v !== DEYE_BLE_DRIVER || config.deyeBleSupport === true) &&
      // Only the modules this image carries (the HAN image has none to add).
      // "valves" is separate from "actuators": Motor, Climate and LED keep relays.
      hasModule(d.m)) }))
    .filter((g) => g.items.length > 0);
}

/* A build with a fixed purpose: no driver left to offer (the HAN reader). */
const fixedBuild = () => typeof config !== "undefined" && !!config && offeredDrivers().length === 0;

/* Why «Adicionar função» cannot lead anywhere, or "" when it can: an image
   with a fixed purpose (the HAN reader carries no module to add), or every
   GPIO already taken while each driver left needs one. */
function addBlock() {
  if (typeof config === "undefined" || !config) return "";
  const items = offeredDrivers().reduce((all, g) => all.concat(g.items), []);
  if (fixedBuild()) return "Este equipamento tem uma função fixa: não há outras para adicionar.";
  if (items.every((d) => d.pins > 0)) {
    const used = {};
    (config.features || []).forEach((f) => (f.inputs || []).concat(f.outputs || []).forEach((g) => { if (g != null) used[g] = 1; }));
    const pins = (config.usablePins || []).concat(config.inputOnlyPins || []);
    if (pins.length && pins.every((g) => used[g])) return "Não há pinos livres para novas funções.";
  }
  return "";
}

/* ---------------- helpers ---------------- */
function toast(msg, kind) {
  const t = $("toast");
  const isError = kind === "err";
  t.setAttribute("role", isError ? "alert" : "status");
  t.setAttribute("aria-live", isError ? "assertive" : "polite");
  $("toast-msg").textContent = msg;
  t.className = "on " + (kind || "");
  clearTimeout(toast._t);
  // Errors need enough time to be read on a phone; every toast can also be
  // dismissed immediately without stealing keyboard focus from the form.
  toast._t = setTimeout(dismissToast, isError ? 9000 : 4200);
}

function dismissToast() {
  clearTimeout(toast._t);
  $("toast").className = "";
}

/* A diagnostics refresh returns the complete config, including features. Those
   feature objects may contain unsaved name, pin, or timing edits, so replacing
   them here would make the later Save silently send the old device values. */
function applyDiagnosticsSnapshot(snapshot) {
  Object.keys(snapshot || {}).forEach((key) => {
    if (key !== "features") config[key] = snapshot[key];
  });
}

function duration(sec) {
  sec = Math.floor(sec || 0);
  const d = Math.floor(sec / 86400), h = Math.floor(sec % 86400 / 3600), m = Math.floor(sec % 3600 / 60);
  if (d) return d + "d " + String(h).padStart(2, "0") + "h";
  if (h) return h + "h " + String(m).padStart(2, "0") + "m";
  return m + "m";
}

function rssiText(dbm) {
  if (dbm == null) return "—";
  const q = dbm >= -60 ? "bom" : dbm >= -70 ? "razoável" : dbm >= -80 ? "fraco" : "muito fraco";
  return dbm + " dBm · " + q;
}

function rssiClass(dbm) {
  const signal = Number(dbm);
  if (dbm == null || !Number.isFinite(signal) || signal === 0) return "off";
  // A weak station link is degraded, not disconnected. Reserve red for an
  // actual failed service/link instead of alarming on a connected -81 dBm AP.
  return signal >= -70 ? "ok" : "warn";
}

/* How long a request may take before the panel gives up on it. A device short
   of memory can start a reply and never finish it (the web server stops
   sending when it cannot allocate the next chunk); without a deadline the page
   waits forever on "A guardar…" or a configuration that never loads. */
const API_TIMEOUT_MS = 20000;

async function fetchWithDeadline(url, opts) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), API_TIMEOUT_MS);
  try {
    const res = await fetch(url, Object.assign({}, opts, { signal: controller.signal }));
    // The body can stall as well as the headers, so the deadline covers both.
    const txt = await res.text();
    return { res: res, txt: txt };
  } catch (e) {
    if (e && e.name === "AbortError") {
      const err = new Error("timeout");
      err.timeout = true;
      throw err;
    }
    throw e;
  } finally {
    clearTimeout(timer);
  }
}

async function api(path, opts) {
  let res, txt;
  const busyDeadline = Date.now() + 2000;
  for (;;) {
    ({ res, txt } = await fetchWithDeadline(baseUrl + path, Object.assign(
      { headers: { "Content-Type": "application/json", "Accept": "application/json" } }, opts || {})));
    if (res.status !== 409 || Date.now() >= busyDeadline) break;
    // A failed acquisition reserves the next lease for foreground work. Retry
    // beyond the 100 ms handoff window so a long-running current owner can
    // finish without making a transient feature-loop collision user-visible.
    await new Promise(resolve => setTimeout(resolve, 120));
  }
  let body = null;
  try { body = txt ? JSON.parse(txt) : null; } catch (e) { /* not JSON */ }
  if (!res.ok) {
    // A refusal carries {result:<code>}; keep it so callers can explain why.
    const err = new Error("HTTP " + res.status);
    err.status = res.status;
    err.body = body;
    throw err;
  }
  return body;
}

/* ---------------- load & render ---------------- */
// Reads the configuration, retrying a few times: a device short of memory or
// busy with its features answers 507/409 now and fine a moment later. An empty
// or non-object body is a failure too, never a configuration.
async function readConfig() {
  let lastError = null;
  for (let attempt = 0; attempt < 4; attempt++) {
    if (attempt > 0) await new Promise(resolve => setTimeout(resolve, 1500 * attempt));
    try {
      const body = await api("/config");
      if (body && typeof body === "object" && !Array.isArray(body)) return body;
      lastError = new Error("empty configuration");
    } catch (e) {
      lastError = e;
      if (e.status === 401 || e.status === 403) break;
    }
  }
  throw lastError;
}

/* A stored feature this firmware cannot run comes flagged `unsupported`, as it
   is stored. It lives apart from config.features, which every other view reads
   as working features: it is only listed, greyed out, and can be removed. */
function adopt(c) {
  if (c && Array.isArray(c.features)) {
    c.unsupportedFeatures = c.features.filter((f) => f && f.unsupported === true);
    c.features = c.features.filter((f) => !(f && f.unsupported === true));
  }
  return c;
}

function unsupportedDriverLabel(f) {
  for (const g of DRIVERS) for (const d of g.items) if (d.v === f.driver) return d.n;
  if (f.driver === 80) return "Contador HAN";
  return f.driver != null ? "Driver " + f.driver : "—";
}

function setStatusBadge(el, state, text) {
  if (!el) return;
  el.className = "status-badge health-badge " + state;
  el.textContent = text;
}

const isActuator = (f) => f.group === "ACTUATOR";

const isCover = (f) => (f.driver || "").indexOf("COVER") === 0;

/* ActuatorControlType::VIRTUAL. A virtual switch drives no output of its own: it
   is a wall button that commands other relays over KNX. Showing it among the
   accessories offers a switch whose state reflects nothing in the house, so the
   dashboard leaves it out. It stays visible where it belongs — in FUNÇÕES, where
   it is configured, and in the pinout, where its input is spoken for. */
const isVirtual = (f) => f.typeControl === 2;

const isDashboardAccessory = (f) => isActuator(f) && !isVirtual(f);

const tileAction = (on) => on ? "desligar" : "ligar";

const BINARY_STATE_DRIVERS = ["LIGHT_PUSH", "LIGHT_LATCH", "SWITCH_PUSH", "SWITCH_LATCH"];

const hasBinaryFunctionState = (f) => isActuator(f) && !isVirtual(f) &&
  BINARY_STATE_DRIVERS.indexOf(f.driver) >= 0;

function applyFeatureState(id, state) {
  const feature = (config.features || []).find((f) => f.id === id);
  if (!feature) return null;
  feature.state = state;
  setFeatureCardState(feature);
  return feature;
}

async function refreshFeatureStates() {
  try {
    const snapshot = await api("/config?featureState=" + Date.now(), { cache: "no-store" });
    (snapshot.features || []).forEach((fresh) => applyFeatureState(fresh.id, fresh.state));
  } catch (e) {
    // EventSource still carries live updates. A transient refresh failure must
    // not block navigation or discard edits already made in the Function form.
  }
}

const ENERGY_DRIVERS = ["HAN_MODBUS", "HAN_MODBUS_8N2", "PZEM_004T_V03", "PZEM_004T_V01", "DEYE_SOLARMAN", "DEYE_BLE"];

const isDeye = (f) => f.driver === "DEYE_SOLARMAN" || f.driver === "DEYE_BLE";

/* The inverter's own run state (holding register 500 on the three-phase). */
const DEYE_RUN_STATES = { 0: "em espera", 1: "autoteste", 2: "a funcionar", 3: "alarme", 4: "avaria" };

const isEnergy = (f) => ENERGY_DRIVERS.indexOf(f.driver) >= 0;

const ENERGY_FIELDS = [
  { k: "voltage", n: "tensão", u: " V", d: 1 },
  { k: "current", n: "corrente", u: " A", d: 2 },
  { k: "powerFactor", n: "fator de potência", u: "", d: 2 },
  { k: "frequency", n: "frequência", u: " Hz", d: 1 },
  { k: "energy", n: "energia", u: " kWh", d: 2 },
  { k: "powerImport", n: "importado", u: " kWh", d: 1 },
  { k: "powerExport", n: "exportado", u: " kWh", d: 1 },
  { k: "rate1", n: "vazio", u: " kWh", d: 1 },
  { k: "rate2", n: "ponta", u: " kWh", d: 1 },
  { k: "rate3", n: "cheias", u: " kWh", d: 1 },
];

/* The meter's tariff registers follow the E-Redes HAN convention (DEF-C44-509,
   the same as the display's OBIS codes 1.8.1/1.8.2/1.8.3): rate 1 is Vazio,
   rate 2 is Ponta and rate 3 is Cheias, and "tarif" (register 0x000B) uses the
   same numbers. They are shown in that order: Vazio, Ponta, Cheias. */
const TARIFF = { 1: "vazio", 2: "ponta", 3: "cheias" };

function parseState(state) {
  if (state == null || state === "") return null;
  let o = state;
  if (typeof o === "string") { try { o = JSON.parse(o); } catch (e) { return null; } }
  return typeof o === "object" ? o : null;
}

/* Importing reads positive; exporting to the grid reads negative and green. */
/* A meter reads as three things at once — what it draws, what it returns, and
   which period it is billing — so the card leads with those instead of burying
   them in a list. Import and export sit either side of the meter's own health,
   the tariff periods carry a traffic light against the contracted power, and the
   raw instantaneous values follow for whoever wants them. */
const TARIFF_PERIODS = [
  { k: "rate1", n: "Vazio", t: 1 },
  { k: "rate2", n: "Ponta", t: 2 },
  { k: "rate3", n: "Cheias", t: 3 },
];

const ADVANCED_FIELDS = [
  { k: "power", n: "potência", u: " W", d: 0 },
  { k: "voltage", n: "tensão", u: " V", d: 1 },
  { k: "current", n: "corrente", u: " A", d: 2 },
  { k: "frequency", n: "frequência", u: " Hz", d: 1 },
  { k: "powerFactor", n: "fator de potência", u: "", d: 3 },
  { k: "energy", n: "energia", u: " kWh", d: 2 },
];

const TOTALS_FIELDS = [
  { k: "powerImport", n: "energia importada", u: " kWh", d: 2 },
  { k: "powerExport", n: "energia exportada", u: " kWh", d: 2 },
  { k: "production", n: "produção solar", u: " kWh", d: 1 },
];

/* The HAN meter counts in watt-hours, so its energy reads to the third decimal.
   Thousands are grouped with a narrow no-break space: 15 709.093 stays one word. */
const HAN_TOTALS = [
  { k: "powerImport", n: "importada", u: " kWh", d: 3 },
  { k: "powerExport", n: "exportada", u: " kWh", d: 3 },
];

function grp(n, d) {
  const p = Number(n).toFixed(d).split(".");
  return p[0].replace(/\B(?=(\d{3})+(?!\d))/g, "\u202f") + (p[1] ? "." + p[1] : "");
}

/* Inverter-only readings; the shared ones (voltage, frequency) come from ADVANCED_FIELDS. */
const BATTERY_FIELDS = [
  { k: "batteryVoltage", n: "tensão da bateria", u: " V", d: 2 },
  { k: "batteryCurrent", n: "corrente da bateria", u: " A", d: 2 },
];

/* A three-phase meter (EB3, EasyHAN board) also reports each phase; L1 is the
   meter's plain voltage/current. Net power per phase: import minus export. */
function phaseRows(o) {
  if (o.voltageL2 == null) return "";
  return [1, 2, 3].map((n) => {
    const v = n === 1 ? o.voltage : o["voltageL" + n];
    const a = n === 1 ? o.current : o["currentL" + n];
    const w = o["powerL" + n] != null ? Number(o["powerL" + n]) - Number(o["exportL" + n] || 0) : null;
    return '<div class="kv"><span>L' + n + "</span><b>" +
      [v != null ? Number(v).toFixed(1) + " V" : "", a != null ? Number(a).toFixed(1) + " A" : "",
       w != null ? Math.round(w) + " W" : ""].filter(Boolean).join(" · ") + "</b></div>";
  }).join("");
}

function metric(value, unit, label, cls) {
  return '<div class="metric ' + (cls || "") + '">' +
    '<b>' + esc(value) + '<small>' + unit + "</small></b>" +
    '<span>' + esc(label) + "</span></div>";
}

function fieldRows(o, fields) {
  return fields.filter((x) => o[x.k] != null).map((x) =>
    '<div class="kv"><span>' + x.n + "</span><b>" +
    Number(o[x.k]).toFixed(x.d) + x.u + "</b></div>").join("");
}

/* Same rows as fieldRows, thousands grouped. */
function enRows(o, fields) {
  return fields.filter((x) => o[x.k] != null).map((x) =>
    '<div class="kv"><span>' + x.n + "</span><b>" + grp(o[x.k], x.d) + x.u + "</b></div>").join("");
}

/* A hybrid inverter answers four questions at once: what the house uses, what
   the panels make, what crosses the meter and what the battery does. Signs are
   the inverter's: grid > 0 buys, batteryPower > 0 discharges into the house. */
function deyeHead(o, bad) {
  const grid = Number(o.grid || 0);
  const batt = Number(o.batteryPower || 0);
  return '<div class="metrics">' +
    metric(Math.round(Number(o.power || 0)), "W", "consumo", "") +
    '<div class="metric health">' +
      '<b class="' + (bad ? "red" : "grn") + '">' + (bad ? "!" : "OK") + "</b>" +
      '<span>' + esc(bad || "inversor") + "</span></div>" +
    metric(Math.round(Number(o.pv || 0)), "W", "solar", Number(o.pv || 0) > 0 ? "grn" : "") +
    "</div>" +
    '<div class="metrics">' +
    metric(Math.round(Math.abs(grid)), "W", grid < 0 ? "a vender à rede" : "da rede", grid > 0 ? "hot" : grid < 0 ? "grn" : "") +
    '<div class="metric health"><b>' + (o.soc != null ? esc(o.soc) + "%" : "—") + "</b><span>bateria</span></div>" +
    metric(Math.round(Math.abs(batt)), "W", batt < 0 ? "a carregar" : batt > 0 ? "a descarregar" : "bateria parada", batt < 0 ? "grn" : "") +
    "</div>";
}

function energyCard(f) {
  const o = parseState(f.state) || {};
  if (isDeye(f)) {
    const bad = o.status && o.status !== "OK" ? o.status : "";
    const totals = fieldRows(o, TOTALS_FIELDS);
    const advanced = fieldRows(o, ADVANCED_FIELDS.filter((x) => x.k === "voltage" || x.k === "frequency").concat(BATTERY_FIELDS));
    // A stopped inverter reads zero load and zero grid; the run state is what
    // says it stopped. Absent on firmwares or inverters that do not report it.
    const run = o.runState == null ? "" : (DEYE_RUN_STATES[o.runState] || "estado " + o.runState);
    const faults = Array.isArray(o.faults) && o.faults.length
      ? " · " + o.faults.map((c) => "F" + (c < 10 ? "0" : "") + c).join(", ") : "";
    const stopped = o.runState != null && o.runState !== 2;
    const state = run ? '<div class="kv"><span>estado do inversor</span><b class="' + (stopped ? "red" : "") + '">' +
      esc(run + faults) + "</b></div>" : "";
    const logger = o.logger ? '<div class="kv"><span>logger</span><b>' + esc(o.logger) + "</b></div>" : "";
    return '<div class="card energy"><h4>' + esc(f.name) +
      (o.model ? '<span class="chip">Deye ' + esc(o.model) + "</span>" : "") +
      (stopped && !bad ? '<span class="chip">parado</span>' : "") + "</h4>" +
      '<span class="hide" id="sv-' + esc(f.id) + '"></span>' +
      (o.status ? deyeHead(o, bad) : '<div class="note">À espera da primeira leitura do inversor…</div>') +
      (stopped && !bad ? '<div class="note err">O inversor diz que está parado (' + esc(run + faults) +
        "): o consumo e a rede a zero não são medições.</div>" : "") +
      (totals ? '<div class="sub">Acumulado</div>' + totals : "") +
      (advanced || state || logger ? '<div class="sub">Instantâneo</div>' + state + advanced + logger : "") +
      "</div>";
  }
  const imp = Number(o.power || 0);
  const exp = Number(o.export || 0);
  const exporting = exp > 0 && imp <= 0;
  const bad = o.status && o.status !== "HAN OK" ? o.status : (o.error ? "erro de leitura" : "");

  // Headline: drawn, health, returned. The live value the SSE handler tracks is
  // whichever direction is active.
  const head = '<div class="metrics">' +
    metric(grp(imp, 0), "W", "importado", imp > 0 ? "hot" : "") +
    '<div class="metric health">' +
      '<b class="' + (bad ? "red" : "grn") + '">' + (bad ? "!" : "OK") + "</b>" +
      '<span>' + esc(bad || "medidor") + "</span></div>" +
    metric(grp(exp, 0), "W", "exportado", exporting ? "grn" : "") +
    "</div>" +
    // Which way the energy flows, as a pill: green when it goes back to the grid,
    // amber while the house draws from it.
    '<div class="en-flow"><span class="chip ' + (exporting ? "ok" : imp > 0 ? "warn" : "") + '"><i class="dot"></i>' +
      (exporting ? "a exportar para a rede" : imp > 0 ? "a consumir da rede" : "sem trânsito") + "</span></div>";

  // The contracted power beside what each period has used. A meter has one
  // contracted power in practice (the three registers hold the same value), so
  // then it is said once; only when the periods really differ does it get a
  // column of its own.
  const limits = [1, 2, 3].map((t) => o["demandControlT" + t])
    .filter((v) => v != null && isFinite(Number(v)) && Number(v) > 0).map((v) => Number(v).toFixed(2));
  const sameLimit = limits.length > 0 && limits.every((v) => v === limits[0]);
  const perPeriod = limits.length > 0 && !sameLimit;
  const periods = TARIFF_PERIODS.filter((p) => o[p.k] != null);
  const periodBlock = periods.length || limits.length
    ? '<div class="en-sec"><div class="sub">Contrato e leituras</div>' +
      (sameLimit ? '<div class="kv"><span>potência contratada</span><b>' + Number(limits[0]).toFixed(1) + " kVA</b></div>" : "") +
      (periods.length
        ? '<div class="en-per' + (perPeriod ? " lim" : "") + '">' +
          (perPeriod ? '<div class="en-p head"><i></i><span>período</span><em>contratado</em><b>consumo</b></div>' : "") +
          periods.map((p) => {
            const limit = o["demandControlT" + p.t];
            return '<div class="en-p' + (o.tarif === p.t ? " now" : "") + '"><i></i><span>' + p.n + "</span>" +
              (perPeriod ? "<em>" + (limit != null && Number(limit) > 0 ? Number(limit).toFixed(1) + " kVA" : "—") + "</em>" : "") +
              "<b>" + grp(o[p.k], 3) + "<small> kWh</small></b></div>";
          }).join("") + "</div>"
        : "") + "</div>"
    : "";

  const totals = HAN_TOTALS.filter((x) => o[x.k] != null).map((x) =>
    '<div class="en-stat"><span>' + x.n + "</span><b>" + grp(o[x.k], x.d) + "<small>" + x.u + "</small></b></div>").join("");
  // The headline already says how many watts; the rest of the instantaneous
  // readings are rows.
  const advanced = enRows(o, ADVANCED_FIELDS.filter((x) => x.k !== "power"));
  const phases = phaseRows(o);

  return '<div class="card energy"><h4>' + esc(f.name) +
    (o.tarif != null ? '<span class="chip">' + esc(TARIFF[o.tarif] || o.tarif) + "</span>" : "") +
    "</h4>" +
    // Kept for the live handler, which addresses the card by this id.
    '<span class="hide" id="sv-' + esc(f.id) + '"></span>' +
    head +
    periodBlock +
    (totals ? '<div class="en-sec"><div class="sub">Acumulado</div><div class="en-stats">' + totals + "</div></div>" : "") +
    (advanced ? '<div class="en-sec"><div class="sub">Instantâneo</div>' + advanced + "</div>" : "") +
    (phases ? '<div class="en-sec"><div class="sub">Por fase</div>' + phases + "</div>" : "") +
    (o.dateTime ? '<div class="en-foot">leitura de ' + esc(o.dateTime) + "</div>" : "") +
    (f.driver === "PZEM_004T_V03"
      ? '<div class="btns" style="margin-top:12px">' +
        '<button class="btn" data-reset="' + esc(f.id) + '">Repor energia</button></div>'
      : "") +
    "</div>";
}

/* Sensor state arrives as JSON whose shape depends on the driver, and each
   deserves its own words: a door is open or closed, not "active". The payload
   values are the firmware's own (constants.h: "closed"/"open", "detected"/
   "clear", "rain"/"clear"). */
const BINARY_WORDS = {
  DOOR: { closed: "fechada", open: "aberta" },
  WINDOW: { closed: "fechada", open: "aberta" },
};

function sensorText(state, driver) {
  const o = parseState(state);
  if (o == null) {
    // Not an object: a bare value, or nothing yet.
    if (state == null || state === "") return "—";
    return typeof state === "string" ? state : String(state);
  }
  const bits = [];
  if (o.temperature != null) bits.push(Number(o.temperature).toFixed(1) + "°C");
  if (o.humidity != null) bits.push(Math.round(o.humidity) + "%");
  if (o.power != null) bits.push(Math.round(o.power) + "W");
  // A level meter with its tank set up: the fill first, it is the answer.
  if (o.level != null && isFinite(Number(o.level))) bits.push(Math.round(Number(o.level)) + "%");
  if (o.distance != null) bits.push(Math.round(o.distance) + " cm");
  const luxVal = o.illuminance != null ? o.illuminance : o.lux;
  if (luxVal != null && isFinite(Number(luxVal))) bits.push((Math.round(Number(luxVal) * 100) / 100) + " lx");
  if (o.liters != null) {
    // Cubic metres are how a water bill and the meter's own dial read; litres are
    // what the last three digits say. Show both rather than making anyone divide.
    const m3 = Number(o.liters) / 1000;
    bits.push(m3.toFixed(3) + " m³");
    if (Number(o.flow) > 0) bits.push(Number(o.flow).toFixed(1) + " L/min");
  }
  if (o.motion != null) bits.push(o.motion === "detected" ? "movimento" : "sem movimento");
  if (o.rain != null) bits.push(o.rain === "rain" ? "a chover" : "sem chuva");
  if (o.state != null && !bits.length) {
    const words = BINARY_WORDS[driver];
    bits.push(words && words[o.state] ? words[o.state] : String(o.state));
  }
  if (o.error && !bits.length) bits.push("erro de leitura");
  return bits.length ? bits.join(" · ") : "—";
}

/* A level meter (TOFSense, SEN0676) is a «Tanque» or a «Distância». The
   firmware always sends the mode; the fallback mirrors its default for a
   configuration saved before the mode existed: calibrated means a tank. */
const LEVEL_DRIVERS = ["TOFSENSE", "SEN0676"];
const isLevelMeter = (f) => LEVEL_DRIVERS.indexOf(f.driver) >= 0;
function levelModeOf(f) {
  if (f.levelMode === "TANK" || f.levelMode === "DISTANCE") return f.levelMode;
  const e = Number(f.levelEmptyCm), u = Number(f.levelFullCm);
  const ok = (x) => x > 0 && x <= 5000;
  return ok(e) && ok(u) && Math.abs(e - u) >= 1 ? "TANK" : "DISTANCE";
}

/* A tank shows its fill big and the distance small; a distance only the cm. */
function levelHtml(f, state) {
  const o = parseState(state);
  if (!o) return esc(sensorText(state, f.driver));
  const cm = o.distance != null && isFinite(Number(o.distance)) ? Math.round(Number(o.distance)) + " cm" : "";
  if (levelModeOf(f) === "TANK" && o.level != null && isFinite(Number(o.level)))
    return Math.round(Number(o.level)) + "<small>%</small>" + (cm ? '<small class="lvl-cm">' + cm + "</small>" : "");
  return cm ? esc(cm) : esc(sensorText(state, f.driver));
}

/* Numeric readings deserve the width; binary states do not. */
const MEASURE_DRIVERS = ["LTR303", "HCSR04", "LD2410", "LD2420", "LD2412", "TMF882X", "LDC1612", "TOFSENSE", "SEN0676"];

const CLIMATE_DRIVERS = ["DS18B20", "SHT4X", "DHT_11", "DHT_21", "DHT_22"];

const CLIMATE_MAX_SAMPLES = 360;

const isClimate = (f) => CLIMATE_DRIVERS.indexOf(f.driver) >= 0;

function climateReading(state) {
  const o = parseState(state);
  if (!o || typeof o !== "object") return null;
  const temperature = Number(o.temperature);
  const humidity = Number(o.humidity);
  const hasTemperature = o.temperature != null && isFinite(temperature);
  const hasHumidity = o.humidity != null && isFinite(humidity);
  if (!hasTemperature && !hasHumidity) return null;
  return {
    temperature: hasTemperature ? temperature : null,
    humidity: hasHumidity ? humidity : null,
  };
}

function recordClimate(f) {
  const reading = climateReading(f.state);
  if (!reading) return null;
  const now = Date.now();
  const history = climateHistory[f.id] || { samples: [], truncated: false };
  const last = history.samples[history.samples.length - 1];
  // renderOverview() can run again after a save; do not duplicate the reading
  // that the live event just recorded.
  if (!last || now - last.at > 1000) {
    history.samples.push({ at: now, temperature: reading.temperature, humidity: reading.humidity });
    if (history.samples.length > CLIMATE_MAX_SAMPLES) {
      history.samples.shift();
      history.truncated = true;
    }
  }
  climateHistory[f.id] = history;
  return history;
}

function climateSeries(samples, key, label, unit, digits, cls) {
  const validSamples = samples.filter((sample) => sample[key] != null && isFinite(sample[key]));
  const values = validSamples.map((sample) => sample[key]);
  if (values.length < 2) return "";
  const rawMin = Math.min.apply(null, values), rawMax = Math.max.apply(null, values);
  const padding = Math.max((rawMax - rawMin) * .12, key === "temperature" ? .2 : 1);
  const min = rawMin - padding, max = rawMax + padding, span = max - min || 1;
  const plotted = values.map((value, i) => ({
    x: i / (values.length - 1) * 300,
    y: 50 - (value - min) / span * 44,
  }));
  const points = plotted.map((point) => point.x.toFixed(1) + "," + point.y.toFixed(1)).join(" ");
  const area = "0,54 " + points + " 300,54";
  const latest = plotted[plotted.length - 1];
  const range = rawMin === rawMax
    ? "estável · " + rawMax.toFixed(digits) + unit
    : "mín " + rawMin.toFixed(digits) + unit + " · máx " + rawMax.toFixed(digits) + unit;
  const clock = (sample) => new Date(sample.at).toLocaleTimeString([], {
    hour: "2-digit", minute: "2-digit", second: "2-digit",
  });
  return '<div class="climate-series"><div class="climate-series-head"><span class="' + cls + '">' +
    label + '</span><span>' + range +
    '</span></div><svg class="climate-chart" viewBox="0 0 300 56" preserveAspectRatio="none" role="img" aria-label="' +
    esc(label + " desde que a página foi aberta") + '"><line class="guide" x1="0" y1="14" x2="300" y2="14"></line>' +
    '<line class="guide" x1="0" y1="38" x2="300" y2="38"></line>' +
    '<polygon class="climate-area ' + cls + '" points="' + area + '"></polygon>' +
    '<polyline class="climate-line ' + cls + '" points="' + points + '"></polyline>' +
    '<line class="climate-latest ' + cls + '" x1="298" y1="' + (latest.y - 4).toFixed(1) +
    '" x2="298" y2="' + (latest.y + 4).toFixed(1) + '"></line></svg>' +
    '<div class="climate-time"><span>' + clock(validSamples[0]) + '</span><span>' +
    clock(validSamples[validSamples.length - 1]) + '</span></div></div>';
}

function climateCard(f, shouldRecord) {
  const reading = climateReading(f.state);
  const history = shouldRecord ? recordClimate(f) : climateHistory[f.id];
  const samples = history ? history.samples : [];
  const temperature = reading && reading.temperature != null
    ? '<span class="climate-value temperature">' + reading.temperature.toFixed(1) + '<small>°C</small></span>' : "";
  const humidity = reading && reading.humidity != null
    ? '<span class="climate-value humidity">' + Math.round(reading.humidity) + '<small>%</small></span>' : "";
  const temperatureGraph = climateSeries(samples, "temperature", "temperatura", "°C", 1, "temperature");
  const humidityGraph = climateSeries(samples, "humidity", "humidade", "%", 0, "humidity");
  const collecting = !temperatureGraph && !humidityGraph
    ? '<div class="climate-collecting">A recolher leituras…</div>' : "";
  const scope = history && history.truncated ? "leituras recentes" : "desde que abriu esta página";
  return '<div class="card climate-card" id="climate-' + esc(f.id) + '"><h4>' + esc(f.name) + '</h4>' +
    '<div class="climate-values" id="sv-' + esc(f.id) + '">' + (temperature || humidity || "—") + '</div>' +
    collecting + temperatureGraph + humidityGraph +
    '<div class="climate-caption">' + scope + (samples.length ? " · " + samples.length +
      (samples.length === 1 ? " leitura" : " leituras") : "") + "</div>" +
    (f.driver === "SHT4X" && typeof thBadgeHtml === "function" ? thBadgeHtml(thermostatState) : "") + "</div>";
}

/* ---------------- actions ---------------- */
async function control(id, state, confirmedState) {
  try {
    await api("/actuators/control", { method: "POST", body: JSON.stringify({ id: id, state: state }) });
    // The Overview tile moves optimistically. Persist the state in the shared
    // model after the device accepts the command as well, so a delayed/missed
    // Safari EventSource message cannot leave Functions stale until reload.
    if (confirmedState != null) applyFeatureState(id, confirmedState);
  }
  catch (e) {
    // "Applied but not saved" is a different answer from "did not happen": the
    // output moved, the state did not reach flash.
    if (e && e.body && e.body.result === 6 && e.body.applied === true) {
      toast("Comando executado, mas o estado não ficou guardado", "err");
    } else {
      toast("Não foi possível comandar", "err");
    }
  }
}

/* prepareNewFeature() refuses with a numeric code; say which one it was. */
function featureError(e) {
  if (e && e.timeout) return "O dispositivo não respondeu a tempo — pode estar sem memória. Recarrega a página antes de tentar outra vez.";
  const code = e && e.body && e.body.result;
  if (code === 1) return "Dá um nome à função.";
  if (code === 2) return "Esse pino não serve nesta placa — escolhe outro.";
  if (code === 3) return "Tipo de função inválido para este firmware.";
  if (code === 4) return "Este tipo precisa de dois pinos válidos.";
  if (code === 5) return "Esse pino já está a ser usado por outra função.";
  if (code === 6) return "Não foi possível guardar na memória do dispositivo; a função não será mantida.";
  if (code === 7) return "Já existe uma fita LED. Remove-a primeiro para criar outra.";
  if (code === 8) return "Os dados do inversor não são válidos (logger, modelo, endereço Modbus ou intervalo).";
  if (code === 9) return "Já existe uma função com esse nome. Escolhe outro.";
  return "O dispositivo recusou a função.";
}

/* ConfigOnofre::update() returns stable result codes for rejected saves. */
function configError(e) {
  if (e && e.timeout) return "O dispositivo não respondeu a tempo — pode estar sem memória. Recarrega a página antes de tentar outra vez.";
  const code = e && e.body && e.body.result;
  if (code === 1) return "A configuração enviada é inválida.";
  if (code === 2) return "Um dos pinos não é válido nesta placa.";
  if (code === 3) return "A quantidade de pinos não corresponde ao tipo de função.";
  if (code === 4) return "Um dos pinos já está a ser usado por outra função.";
  if (code === 5) return "O dispositivo está ocupado — tenta guardar novamente.";
  if (code === 6) return "Não foi possível guardar na memória do dispositivo; a configuração anterior será reposta.";
  return "Não foi possível guardar.";
}

/* What GET /config reports for diagnosis and POST /config never reads. Sent
   back they only make the save bigger, and an ESP8266 holds the whole request
   in memory while it saves. */
const READ_ONLY_CONFIG_FIELDS = ["chipId", "mqttConnected", "cloudConfigured", "cloudConnected",
  "clockSynced", "clockNow", "ota", "freeHeap", "heapFrag", "maxFreeBlock", "uptime", "bootId",
  "resetReason", "sketchSize", "freeSketchSpace", "usablePins", "inputOnlyPins", "outInPins",
  "ledSupport", "ledStripPin", "ledSetupDone", "boilerSupport", "deyeSupport", "deyeBleSupport", "modules", "firmware", "buildDate", "mcu",
  "mac", "signal", "backupVariant", "irrigation", "unsupportedFeatures"];

/* confirm() is silently blocked inside sandboxed frames and is easy to misfire
   on a phone, so destructive buttons ask for a second click on themselves. */
function armed(btn, label) {
  if (btn.dataset.armed === "1") {
    clearTimeout(btn._disarm);
    btn.dataset.armed = "";
    btn.textContent = btn.dataset.label;
    btn.classList.remove("d");
    return true;
  }
  btn.dataset.label = btn.textContent;
  btn.dataset.armed = "1";
  btn.textContent = label;
  btn.classList.add("d");
  clearTimeout(btn._disarm);
  btn._disarm = setTimeout(() => {
    btn.dataset.armed = "";
    btn.textContent = btn.dataset.label;
    btn.classList.remove("d");
  }, 4000);
  return false;
}

async function applyTemplate(v) {
  try {
    await api("/templates/change?t=" + v, { method: "POST" });
    toast("Predefinição aceite · a reiniciar", "ok");
    awaitRestart("Predefinição aceite.");
  } catch (e) { toast("Não foi possível aplicar", "err"); }
}

/* Update availability. The device only knows its own version, so the panel asks
   the release server and offers the update when there is one — otherwise nobody
   discovers a fix exists. Compared component by component as numbers: string
   comparison would rank 9.99 above 9.100. */
const UPDATE_HOST = "https://update.bhonofre.pt";

function versionParts(v) {
  return String(v == null ? "" : v).trim().split("-")[0].split(".")
    .map((p) => parseInt(p.replace(/[^0-9]/g, ""), 10) || 0);
}

function isNewer(candidate, current) {
  const a = versionParts(candidate), b = versionParts(current);
  for (let i = 0; i < Math.max(a.length, b.length); i++) {
    const x = a[i] || 0, y = b[i] || 0;
    if (x !== y) return x > y;
  }
  return false;
}

/* Every published build for THIS board, newest first, each a direct download.
   Filtering by the device's own MCU is the point: handing someone the wrong
   variant's image is the one mistake here that costs a USB recovery. */
async function listFirmwareVersions(btn) {
  const box = $("u-versions");
  if (!config.mcu) return;
  if (box.dataset.open === "1") {          // second press closes it again
    box.dataset.open = "";
    box.innerHTML = "";
    btn.textContent = "Ver versões disponíveis";
    return;
  }
  btn.disabled = true;
  box.innerHTML = '<div class="note">A consultar…</div>';
  let list;
  try {
    const res = await fetch(UPDATE_HOST + "/firmware/all-versions/" + encodeURIComponent(config.mcu),
      { mode: "cors" });
    list = await res.json();
  } catch (e) {
    box.innerHTML = '<div class="note err">Não foi possível obter a lista. ' +
      "Verifica se o dispositivo tem acesso à internet.</div>";
    btn.disabled = false;
    return;
  }
  btn.disabled = false;
  if (!Array.isArray(list) || !list.length) {
    box.innerHTML = '<div class="note">Não há binários publicados para ' + esc(config.mcu) + ".</div>";
    return;
  }
  box.dataset.open = "1";
  btn.textContent = "Esconder versões";
  box.innerHTML = '<div class="sub">' + esc(config.mcu) + " · " + list.length +
    " versões, mais recente primeiro</div>" +
    list.map((v) => {
      const installed = v.version === config.firmware;
      return '<div class="fwrow' + (installed ? " now" : "") + '">' +
        "<b>" + esc(v.version) + "</b>" +
        '<span>' + (installed ? "instalada" : "") + "</span>" +
        // A plain link: the server answers application/octet-stream, so the
        // browser saves it instead of trying to render it.
        '<a class="btn" href="' + esc(v.url) + '" download>Descarregar</a></div>';
    }).join("") +
    '<div class="note">Descarrega o ficheiro e escolhe-o abaixo em "Escolher ficheiro".</div>';
}

/* Manual firmware upload — the recovery path when the cloud is unreachable.
   POST /update takes a multipart body and reboots the device when it ends. */
function uploadFirmware(btn) {
  const file = ($("u-file").files || [])[0];
  const msg = $("u-msg");
  if (!file) {
    msg.className = "note err";
    msg.textContent = "Escolhe primeiro o ficheiro .bin.";
    return;
  }
  // Both ESP8266 and ESP32 application images start with 0xE9. Refusing anything
  // else here costs nothing and saves a USB recovery after an accidental pick.
  const head = new FileReader();
  head.onload = () => {
    if (new Uint8Array(head.result)[0] !== 0xe9) {
      msg.className = "note err";
      msg.textContent = "Isto não parece uma imagem de firmware. Envio cancelado.";
      return;
    }
    if (!armed(btn, "Confirmar envio?")) return;
    send();
  };
  head.readAsArrayBuffer(file.slice(0, 1));

  function send() {
    const bar = $("u-bar");
    const fill = bar.querySelector("i");
    bar.classList.remove("hide");
    $("u-send").disabled = true;
    msg.className = "note";
    msg.textContent = "A enviar… não desligues o dispositivo.";

    const form = new FormData();
    form.append("update", file, file.name);
    const xhr = new XMLHttpRequest();
    xhr.open("POST", baseUrl + "/update");
    // fetch() reports no upload progress, and this can be a slow minute on WiFi.
    xhr.upload.onprogress = (e) => {
      if (e.lengthComputable) fill.style.width = Math.round(e.loaded / e.total * 100) + "%";
    };
    const done = (ok) => {
      $("u-send").disabled = false;
      msg.className = ok ? "note ok" : "note err";
      msg.textContent = ok
        ? "Enviado. O dispositivo está a reiniciar — esta página reabre sozinha."
        : "O envio falhou. O firmware anterior continua ativo; tente novamente.";
      if (ok) awaitRestart("Firmware enviado.");
    };
    // The backend now returns a truthful status before scheduling a restart.
    // Sending every byte is not proof that flash finalization succeeded.
    xhr.onload = () => {
      done(xhr.status === 200);
      // 500 is the device refusing the image at the end. It says why (an image
      // for another chip, an incomplete file), and "try again" alone would send
      // the same wrong file a second time.
      if (xhr.status !== 500) return;
      readConfig().then((c) => {
        if (c.ota && c.ota.error)
          msg.textContent = "O envio falhou: " + c.ota.error + ". O firmware anterior continua ativo.";
      }).catch(() => {});
    };
    xhr.onerror = () => done(false);
    xhr.send(form);
  }
}

/* The firmware constructs the backup from persisted fields, not from the
   diagnostic /config response. Credentials never enter the browser payload. */
async function exportConfig() {
  const msg = $("r-msg");
  let snapshot;
  try {
    snapshot = await api("/backup", { cache: "no-store" });
  } catch (e) {
    msg.className = "note err";
    msg.textContent = "Não foi possível criar a cópia de configuração.";
    return;
  }
  const blob = new Blob([JSON.stringify(snapshot, null, 2)], { type: "application/json" });
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob);
  a.download = "BACKUP_" + (config.nodeId || "onofre") + "_ONOFRE_" + (config.firmware || "") + ".json";
  a.click();
  URL.revokeObjectURL(a.href);
  msg.className = "note ok";
  msg.textContent = "Cópia criada sem palavras-passe.";
}

async function restoreConfig(file, btn) {
  const msg = $("r-msg");
  if (!armed(btn, "Confirmar recuperação?")) {
    msg.className = "note err";
    msg.textContent = "A recuperação substitui todas as funções e programas. Carrega novamente para confirmar.";
    return;
  }
  btn.disabled = true;
  msg.className = "note";
  msg.textContent = "A validar a cópia…";
  try {
    if (!file || file.size >= 16 * 1024)
      throw new Error("O ficheiro não é uma cópia JSON válida ou é demasiado grande.");
    let snapshot;
    try { snapshot = JSON.parse(await file.text()); }
    catch (e) { throw new Error("Não foi possível ler este ficheiro JSON."); }
    if (!snapshot || typeof snapshot !== "object" || Array.isArray(snapshot))
      throw new Error("O ficheiro não contém uma configuração válida.");
    if (snapshot.format !== "easyiot-backup" || snapshot.version !== 1 ||
        !snapshot.target || !snapshot.configuration || !snapshot.irrigation)
      throw new Error("Este ficheiro não é uma cópia de configuração EasyIot.");
    // Only when the panel knows this device's variant: without a loaded
    // configuration it compared against "" and refused every backup. The
    // firmware checks the variant again before applying anything.
    const variant = String(config.backupVariant || config.mcu || "");
    if (variant && String(snapshot.target.mcu || "") !== variant)
      throw new Error("Esta cópia foi criada para outra variante de hardware.");
    const forbidden = ["mqttPassword", "wifiSecret", "accessPointPassword",
      "apiPassword", "cloudIOPassword"];
    if (forbidden.some((field) => Object.prototype.hasOwnProperty.call(snapshot.configuration, field)))
      throw new Error("A cópia contém credenciais e foi recusada por segurança.");

    await api("/restore", { method: "POST", body: JSON.stringify(snapshot) });
    msg.className = "note ok";
    msg.textContent = "Recuperação validada. O equipamento vai reiniciar e aplicar a cópia completa.";
    toast("Recuperação aceite · a reiniciar", "ok");
    awaitRestart("Recuperação aceite.");
  } catch (e) {
    msg.className = "note err";
    msg.textContent = e && e.body ? configError(e) : (e.message || "Não foi possível restaurar a configuração.");
  } finally {
    btn.disabled = false;
  }
}

/* ---------------- live updates ---------------- */
function addLog(kind, text) {
  if (logPaused) return;
  const now = new Date().toTimeString().slice(0, 8);
  logLines.push(now + "  " + text);
  if (logLines.length > 200) logLines.shift();
  const el = $("d-log");
  const atBottom = el.scrollTop + el.clientHeight >= el.scrollHeight - 20;
  el.innerHTML = logLines.map((l) => {
    const k = l.indexOf("[erro]") >= 0 ? "e" : l.indexOf("[aviso]") >= 0 ? "w" : "i";
    return '<div><span class="t">' + esc(l.slice(0, 8)) + '</span> <span class="' + k + '">' +
      esc(l.slice(10)) + "</span></div>";
  }).join("");
  if (atBottom) el.scrollTop = el.scrollHeight;
}

/* The device answers first and performs the update in its main loop. The safe
   updater temporarily stops the web server, so a missed poll means only "still
   unavailable" — never success. Success is confirmed only after the restarted
   firmware answers; a failure is shown after the controlled recovery reboot
   restores the journaled error, on every target. */
function followUpdate() {
  const bar = $("ota-bar");
  const fill = bar.querySelector("i");
  const msg = $("ota-msg");
  const startingVersion = String(config.firmware || "");
  const startingBuildDate = String(config.buildDate || "");
  const startingBootId = String(config.bootId || "");
  const deadline = Date.now() + 180000;
  bar.classList.remove("hide");
  bar.classList.add("indeterminate");
  bar.removeAttribute("aria-valuenow");
  bar.setAttribute("aria-valuetext", "A descarregar e instalar");
  fill.style.width = "0";
  msg.className = "note";
  msg.textContent = "A descarregar e instalar — o painel ficará temporariamente indisponível. Não desligues o equipamento.";
  $("a-update").disabled = true;

  let finished = false;
  const setProgress = (percent) => {
    const value = Math.max(0, Math.min(100, Number(percent) || 0));
    bar.classList.remove("indeterminate");
    fill.style.width = value + "%";
    bar.setAttribute("aria-valuenow", String(value));
    bar.setAttribute("aria-valuetext", value + "%");
  };
  const finish = (ok, text, percent) => {
    finished = true;
    bar.classList.remove("indeterminate");
    if (percent != null) setProgress(percent);
    else bar.setAttribute("aria-valuetext", text);
    msg.className = ok ? "note ok" : "note err";
    msg.textContent = text;
    $("a-update").disabled = false;
  };
  const confirmAndReload = (version) => {
    finish(true, "Atualização confirmada · versão " + version + ". A reabrir o painel…", 100);
    // Do not let the old page reconnect its EventSource while the new firmware
    // is loading. replace() performs a real document navigation and keeps the
    // Back button from returning to this stale pre-update panel.
    $("a-update").disabled = true;
    if (source) {
      source.close();
      source = null;
    }
    setTimeout(() => window.location.replace(baseUrl + "/"), 900);
  };

  const poll = async () => {
    if (finished) return;
    let snapshot;
    try {
      // Safari may otherwise reuse the pre-reboot snapshot and leave the bar
      // waiting at the end even though the new firmware is already online.
      snapshot = await api("/config?otaPoll=" + Date.now(), { cache: "no-store" });
    } catch (e) {
      if (Date.now() >= deadline) {
        finish(false, "Não foi possível confirmar o resultado. Volta a abrir a página e verifica a versão instalada.");
        return;
      }
      setTimeout(poll, 1500);
      return;
    }

    const ota = snapshot.ota || null;
    const versionChanged = startingVersion && snapshot.firmware &&
      String(snapshot.firmware) !== startingVersion;
    const buildChanged = startingBuildDate && snapshot.buildDate &&
      String(snapshot.buildDate) !== startingBuildDate;
    const bootChanged = startingBootId && snapshot.bootId &&
      String(snapshot.bootId) !== startingBootId;
    if (versionChanged || buildChanged) {
      confirmAndReload(snapshot.firmware);
      return;
    }
    if (!ota) {
      if (Date.now() >= deadline)
        finish(false, "O equipamento respondeu, mas não confirmou a atualização.");
      else
        setTimeout(poll, 1500);
      return;
    }
    if (ota.state === "running" && ota.percent > 0) setProgress(ota.percent);
    if (ota.state === "failed") {
      if (ota.percent > 0) setProgress(ota.percent);
      finish(false, "A atualização falhou: " + (ota.error || "sem detalhe do equipamento"));
    } else if (bootChanged) {
      finish(false, "O equipamento reiniciou, mas continua na versão " + snapshot.firmware + ". A atualização falhou.");
    } else if (ota.state === "done") {
      // Flash completion is not the end of the user-visible operation. Keep
      // polling until the restarted device answers with a different version;
      // otherwise a failed restart would be presented as a successful update.
      setProgress(100);
      msg.textContent = "Firmware gravado. A aguardar reinício e confirmação…";
      setTimeout(poll, 1500);
    } else if (Date.now() >= deadline) {
      finish(false, "A atualização não terminou dentro do tempo esperado. Verifica a versão antes de repetir.");
    } else {
      setTimeout(poll, 1500);
    }
  };
  setTimeout(poll, 1500);
}

/* The device keeps its own short log; this is the only way to read it without a
   cable, which is the whole point. Plain text on purpose: it goes straight into a
   message. */
async function loadDeviceLog() {
  const box = $("d-devlog");
  box.textContent = "";
  try {
    const res = await fetch(baseUrl + "/logs", { headers: { Accept: "text/plain" } });
    if (!res.ok) throw new Error("HTTP " + res.status);
    const text = (await res.text()).trim();
    if (!text) {
      box.innerHTML = '<div class="dim">o equipamento ainda não registou nada</div>';
      return;
    }
    box.innerHTML = text.split("\n").map((l) => "<div>" + esc(l) + "</div>").join("");
    box.scrollTop = box.scrollHeight;
  } catch (e) {
    box.innerHTML = '<div class="e">não foi possível ler o registo do equipamento</div>';
  }
}

/* ---------------- MQTT broker search ----------------
   "Procurar servidores" in the local MQTT card. The device looks for brokers
   advertised over mDNS and on any Home Assistant it finds, checks each with an
   MQTT CONNECT, and lists the ones that answered. Picking one fills the server
   and port; nothing is saved until the user saves. When nothing turns up, the
   ESP32 family can also try port 1883 across the whole network. */
let mqttFindTimer = null;

function mqttFindRender(s) {
  const box = $("s-mqttFound");
  box.hidden = false;
  if (!s || s.state === "offline") {
    box.innerHTML = '<div class="note err">A placa não está ligada ao Wi-Fi: não há rede onde procurar.</div>';
    return;
  }
  const list = Array.isArray(s.brokers) ? s.brokers : [];
  let h = "";
  if (list.length) {
    h += '<div class="note">Encontrei ' + (list.length === 1 ? "este servidor" : "estes servidores") +
      '. Toca num para o escolher e depois guarda.</div><div class="btns" style="margin-top:8px">';
    list.forEach((b) => {
      const label = (b.name ? b.name + " · " : "") + b.host + ":" + b.port +
        (b.auth === "anonymous" ? " · sem palavra-passe" : " · pede utilizador");
      h += '<button type="button" class="btn" data-mqtt-pick="' + esc(b.host) + '" data-mqtt-port="' +
        esc(b.port) + '" data-mqtt-auth="' + esc(b.auth) + '">' + esc(label) + "</button>";
    });
    h += "</div>";
  }
  if (s.state === "searching") {
    const steps = { mdns: "a procurar na rede", homeassistant: "a procurar o Home Assistant",
      sweep: "a experimentar todos os endereços (" + (s.progress || 0) + "%)", probe: "a confirmar os servidores" };
    h += '<div class="note">' + esc(steps[s.step] || "a procurar") + "…</div>";
  } else if (!list.length) {
    h += '<div class="note">' + (s.sweep
      ? "Não encontrei nenhum servidor MQTT na rede. Escreve o endereço à mão."
      : "Não encontrei nenhum servidor anunciado na rede.") + "</div>";
  }
  if (s.state === "done" && s.canSweep && !s.sweep) {
    h += '<div class="btns" style="margin-top:8px"><button type="button" class="btn" id="s-mqttSweep">' +
      "Procurar em toda a rede</button></div>" +
      '<div class="note">Experimenta a porta 1883 em todos os endereços da rede; demora uns dez segundos.</div>';
  }
  box.innerHTML = h;
}

async function mqttFindStart(sweep) {
  clearTimeout(mqttFindTimer);
  const btn = $("s-mqttFind");
  btn.disabled = true;
  try {
    let s = await api("/mqtt/discover" + (sweep ? "?sweep=1" : ""), { method: "POST" });
    mqttFindRender(s);
    // A search is a few seconds (a sweep about ten); poll until it ends, with
    // a ceiling so a board that stops answering does not keep the page busy.
    const deadline = Date.now() + 40000;
    while (s && s.state === "searching" && Date.now() < deadline) {
      await new Promise((resolve) => { mqttFindTimer = setTimeout(resolve, 700); });
      s = await api("/mqtt/discover");
      mqttFindRender(s);
    }
  } catch (e) {
    toast("Não consegui procurar servidores: " + (e.message || e), "err");
  } finally {
    btn.disabled = false;
  }
}

/* ---------------- theme ---------------- */
/* The choice lives in localStorage, not in the device config: it belongs to
   whoever is looking. Without a choice the page follows prefers-color-scheme. */
const THEME_KEY = "onofre-theme";
function currentTheme() {
  const t = document.documentElement.getAttribute("data-theme");
  if (t === "light" || t === "dark") return t;
  return matchMedia("(prefers-color-scheme: light)").matches ? "light" : "dark";
}
function applyTheme(name) {
  document.documentElement.setAttribute("data-theme", name);
  try { localStorage.setItem(THEME_KEY, name); } catch (e) { /* private mode */ }
  document.querySelectorAll("[data-theme-btn]").forEach((b) => {
    b.title = name === "light" ? "Tema escuro" : "Tema claro";
  });
  drawSpark("d-heap-spark", heapHistory, accent());
}
/* Charts are drawn, not styled, so they have to read the token themselves. */
function accent() {
  return getComputedStyle(document.documentElement).getPropertyValue("--lime").trim() || "#97d700";
}

/* ---------------- unsaved edits: one bar for every screen ---------------- */
function markDirty(key) {
  dirtyKeys[key || "features"] = true;
  dirty = true;
  paintSavebar();
}
function clearDirty() {
  dirty = false;
  dirtyKeys = {};
  paintSavebar();
}
function paintSavebar() {
  const n = Object.keys(dirtyKeys).length;
  $("savebar").classList.toggle("on", dirty);
  $("sv-t").textContent = n === 1 ? "1 alteração por guardar" : n + " alterações por guardar";
  $("sv-s").disabled = !dirty;
}

/* ---------------- navigation ----------------
   Hash routes (#/funcoes…) so a reload keeps the screen and no server route is
   needed. A device with a flavor shows that flavor's screen where «Início» was
   (Termostato as «Clima»); with several flavors each gets its own entry
   (BRIEF §13.12). Mobile tab bar: up to 3 flavors, then Funções, Pinos and
   Wi-Fi; whatever does not fit in 6 goes to «Mais». */
const ROUTES = { dashboard: "", features: "funcoes", pins: "pinos", wifi: "wifi", mqtt: "mqtt", sistema: "sistema" };
const HOME_ROUTE = "inicio";   // Início's own address while a flavor screen owns "#/"
const NAV = [["dashboard", "Início", "i-home"], ["features", "Funções", "i-grid"], ["pins", "Pinos", "i-pin"],
  ["wifi", "Wi-Fi", "i-wifi"], ["mqtt", "MQTT", "i-link"], ["sistema", "Sistema", "i-cpu"]];
const FLAVORS = {
  led: ["Fita LED", "i-strip"], boiler: ["Caldeira", "i-flame"], thermostat: ["Clima", "i-temp"],
  irrigation: ["Rega", "i-drop"], deye: ["Inversor", "i-sun"], motor: ["Motor", "i-gate"], ac: ["Ar condicionado", "i-snow"],
};
/* Flavor screens this build of the panel carries, and the /js/ file each one
   lives in (after flavor-base.js, the shared helpers and styles). The firmware
   only routes the files its build needs; a flavor without a file shows the
   generic Início under the flavor's name. */
const FLAVOR_FILES = { led: "flavor-led", boiler: "flavor-heat", thermostat: "flavor-heat", irrigation: "flavor-irrigation", deye: "flavor-deye", motor: "flavor-motor", ac: "flavor-ac" };
function loadFlavor(name) {
  // The strip and the boiler reuse the assistant's pin and KNX helpers.
  // The motor screen carries its own styles and helpers: no flavor-base.
  const deps = name === "motor" ? [] : [loadScript("flavor-base")];
  if (name === "led" || name === "boiler") deps.push(loadScript("wizard"));
  return Promise.all(deps).then(() => loadScript(FLAVOR_FILES[name]));
}
const EIOT = window.EIOT = window.EIOT || { flavors: {} };

/* Which flavor screens this device shows: "flavorUi" from /config (firmware
   9.272+). An older firmware does not say; guess from what it has set up. */
function deviceFlavors() {
  if (Array.isArray(config.flavorUi)) return config.flavorUi.filter((f) => FLAVORS[f]);
  const feats = config.features || [];
  const list = [];
  if (config.ledStrip) list.push("led");
  if (config.boiler) list.push("boiler");
  else if (config.boilerSupport && Number(config.templateId) === 10) list.push("thermostat");
  if (feats.some((f) => f.driver === "GARDEN_VALVE")) list.push("irrigation");
  if (feats.some((f) => isDeye(f))) list.push("deye");
  return list;
}
/* A flavor screen shows its own equipment (the inverter, the valves). Whatever else the board
   drives (a gate, a relay, another sensor) only has a tile on Início. A gate board that also
   reads a Deye inverter lost its «Abrir / fechar» button when the Inversor screen took Início's
   place (Nuno Barradas, 9.281). */
function flavorOwns(f, fl) {
  return (fl.indexOf("deye") >= 0 && isDeye(f)) || (fl.indexOf("irrigation") >= 0 && f.driver === "GARDEN_VALVE");
}
function inicioBesideFlavors(fl) {
  // Accessories only (relays, covers, gates): a board that is all flavor plus its own probes keeps the flavor as its home.
  return (config.features || []).some((f) => isDashboardAccessory(f) && !flavorOwns(f, fl));
}
function navItems() {
  const fl = deviceFlavors();
  const keepHome = fl.length > 0 && inicioBesideFlavors(fl);
  const items = fl.map((f) => ({ key: "f:" + f, label: FLAVORS[f][0], icon: FLAVORS[f][1], href: "#/f/" + f, flavor: f }));
  NAV.forEach((n) => {
    // The flavor replaces Início, unless the board has accessories the flavor screen does not show.
    if (n[0] === "dashboard" && fl.length && !keepHome) return;
    // With a flavor "#/" opens the flavor, so Início needs an address of its own.
    items.push({ key: n[0], label: n[1], icon: n[2], href: "#/" + (n[0] === "dashboard" && fl.length ? HOME_ROUTE : ROUTES[n[0]]) });
  });
  return items;
}
function currentKey() { return screen === "flavor" ? "f:" + activeFlavor : screen; }
/* A newer firmware is published for this board. */
function updateAvailable() { return Boolean(fwLatest) && isNewer(fwLatest, config.firmware); }
function updateChip() {
  return updateAvailable()
    ? '<a class="chip ac" href="#/sistema"><i class="dot"></i>' + esc(fwLatest) + " disponível</a>" : "";
}
/* Flavor screens stand in for Início, so their headers carry the notice too.
   The slot is filled on render and refreshed once the version check answers. */
function updateSlot() { return '<span class="upd-slot">' + updateChip() + "</span>"; }
const UPDATE_DOT = '<i class="udot" aria-label="atualização disponível"></i>';
function navLink(it, cur, err) {
  const dot = err ? '<i class="edot" aria-label="com erro"></i>'
    : it.key === "sistema" && updateAvailable() ? UPDATE_DOT : "";
  return '<a href="' + it.href + '"' + (it.key === cur ? ' aria-current="page"' : "") + ">" + ic(it.icon) +
    "<span>" + esc(it.label) + "</span>" + dot + "</a>";
}
function flavorError(f) { return !!(EIOT.flavorErrors && EIOT.flavorErrors[f]); }
function renderNav() {
  const items = navItems();
  const cur = currentKey();
  const flv = items.filter((i) => i.flavor);
  // Desktop: flavors on top, a rule, then the rest (all fit, tested with 5).
  $("nav-side").innerHTML = flv.map((i) => navLink(i, cur, flavorError(i.flavor))).join("") +
    (flv.length > 1 ? "<hr>" : "") + items.filter((i) => !i.flavor).map((i) => navLink(i, cur, false)).join("");
  // Mobile: ≤ 6 slots. One flavor (or none): the six items. More: up to 3
  // flavors, Funções, Pinos, Wi-Fi, then «Mais» with the rest.
  let bar = items, more = [];
  if (items.length > 6) {
    const lead = flv.slice(0, 3).concat(items.filter((i) => ["features", "pins", "wifi"].indexOf(i.key) >= 0));
    bar = lead.slice(0, 5);
    more = items.filter((i) => bar.indexOf(i) < 0);
  }
  const moreOn = more.some((i) => i.key === cur);
  const moreErr = more.some((i) => i.flavor && flavorError(i.flavor));
  const tab = $("nav-tab");
  tab.style.setProperty("--n", String(bar.length + (more.length ? 1 : 0)));
  tab.className = "tabbar t6";
  tab.innerHTML = bar.map((i) => navLink(i, cur, i.flavor && flavorError(i.flavor))).join("") +
    (more.length ? '<button type="button" data-more' + (moreOn ? ' aria-current="page"' : "") + ">" + ic("i-more") +
      "<span>Mais</span>" + (moreErr ? '<i class="edot" aria-label="com erro"></i>'
        : updateAvailable() && more.some((i) => i.key === "sistema") ? UPDATE_DOT : "") + "</button>" : "");
  $("nav-more").innerHTML = more.map((i) => navLink(i, cur, i.flavor && flavorError(i.flavor))).join("");
}
function parseRoute() {
  const h = (location.hash || "").replace(/^#\/?/, "");
  if (h.indexOf("f/") === 0) {
    const f = h.slice(2);
    if (deviceFlavors().indexOf(f) >= 0) return ["flavor", f];
  }
  for (const k in ROUTES) if (ROUTES[k] === h && h) return [k, ""];
  const fl = deviceFlavors();
  if (h === HOME_ROUTE && (!fl.length || inicioBesideFlavors(fl))) return ["dashboard", ""];
  return fl.length ? ["flavor", fl[0]] : ["dashboard", ""];
}
function show() {
  const r = parseRoute();
  const was = screen;
  screen = r[0]; activeFlavor = r[1];
  document.body.dataset.screen = screen;
  $("ov-more").classList.remove("on");
  renderNav();
  const h = screen === "flavor" ? (FLAVORS[activeFlavor] || [""])[0] : (NAV.find((n) => n[0] === screen) || ["", "Painel"])[1];
  document.title = "OnOfre · " + h;
  if (was !== screen) window.scrollTo(0, 0);
  // Do not rebuild the form: that would destroy unsaved edits. Reconcile only
  // runtime state when Functions opens, covering events missed while Safari
  // throttled the background EventSource connection.
  if (screen === "features") refreshFeatureStates();
  if (screen === "pins") openPins();
  if (screen === "flavor") showFlavor(activeFlavor);
  if (screen === "sistema") loadDeviceLog();
}

/* ---------------- lazy parts ---------------- */
const lazy = {};
function loadScript(name) {
  if (!lazy[name]) {
    lazy[name] = new Promise((resolve, reject) => {
      const s = document.createElement("script");
      s.src = baseUrl + "/js/" + name + ".js?v=" + encodeURIComponent(config.firmware || "");
      s.onload = () => resolve();
      s.onerror = () => { delete lazy[name]; reject(new Error(name)); };
      document.head.appendChild(s);
    });
  }
  return lazy[name];
}
function openPins() {
  loadScript("pins").then(() => EIOT.pins.render($("pins-root")))
    .catch(() => { $("pins-root").innerHTML = loadFailCard("pins"); });
}
function withWizard(fn) {
  return loadScript("wizard").then(fn).catch(() => toast("Não foi possível abrir o assistente. Tenta de novo.", "err"));
}
function loadFailCard(what) {
  return '<div class="card"><p class="dim">Não foi possível carregar esta parte do painel.</p>' +
    '<div class="btns"><button class="btn p keep" type="button" data-reload="' + what + '">' + ic("i-refresh") + "Tentar de novo</button></div></div>";
}

/* Flavor hook. A flavor file calls EIOT.registerFlavor(name, { mount(el, ctx),
   unmount?(), event?(id, data) }); ctx gives it the shared plumbing so it does
   not duplicate it. Until a device's flavor file exists, its entry shows the
   generic Início content (accessories and sensors) under the flavor's name. */
EIOT.registerFlavor = (name, mod) => { EIOT.flavors[name] = mod; if (screen === "flavor" && activeFlavor === name) showFlavor(name); };
EIOT.ctx = () => ({ config: config, api: api, toast: toast, esc: esc, ic: ic, control: control, markDirty: markDirty,
  setFlavorError: (f, on) => { EIOT.flavorErrors = EIOT.flavorErrors || {}; EIOT.flavorErrors[f] = !!on; renderNav(); } });
let mountedFlavor = null;
function showFlavor(name) {
  const el = $("flv");
  if (mountedFlavor && mountedFlavor !== name && EIOT.flavors[mountedFlavor] && EIOT.flavors[mountedFlavor].unmount) EIOT.flavors[mountedFlavor].unmount();
  const mod = EIOT.flavors[name];
  if (mod) { mountedFlavor = name; mod.mount(el, EIOT.ctx()); return; }
  // Hand the dashboard body back if the generic fallback had borrowed it.
  const db = $("s-dashboard-body");
  if (db && el.contains(db)) $("s-dashboard").appendChild(db);
  if (FLAVOR_FILES[name]) {
    mountedFlavor = null;
    el.innerHTML = '<div class="card"><div class="skel tile-skel"></div></div>';
    const fail = () => { if (activeFlavor === name) el.innerHTML = loadFailCard(FLAVOR_FILES[name]); };
    loadFlavor(name).then(() => { if (!EIOT.flavors[name]) { delete lazy[FLAVOR_FILES[name]]; fail(); } }).catch(fail);
    return;
  }
  // No screen of its own yet: the dashboard content, titled with the flavor.
  mountedFlavor = null;
  el.innerHTML = '<h1 class="sr">' + esc(FLAVORS[name][0]) + "</h1>";
  el.appendChild($("s-dashboard-body"));
}

/* ---------------- header, hero and status ---------------- */
function setConn() {
  const st = document.body.dataset.state;
  document.querySelectorAll(".conn").forEach((c) => {
    c.className = "conn " + (st === "offline" ? "warn" : st === "erro" ? "bad" : st === "loading" ? "n" : "");
    c.querySelector(".ct").textContent = st === "offline" ? "Sem ligação" : st === "erro" ? "Com erro" : st === "loading" ? "A ligar…" : "Ao vivo";
  });
}
function setState(st) {
  document.body.dataset.state = st;
  setConn();
}
function ring(id, pct) {
  const el = $(id);
  if (el) el.style.strokeDasharray = Math.max(0, Math.min(100, pct)).toFixed(1) + " 100";
}
function identityLabel() { return config.flavorLabel || config.backupVariant || config.mcu || "—"; }
function renderHeader() {
  const name = config.nodeId || "Equipamento";
  $("sd-name").textContent = name;
  $("sd-label").textContent = identityLabel();
  // With two or more flavors the footer names the chip, not one flavor (§13.12).
  $("sd-raw").textContent = deviceFlavors().length > 1 ? (config.chip || config.mcu || "") : (config.flavor || config.mcu || "—");
  $("sd-fw").textContent = config.firmware || "—";
  $("hv-name").textContent = name;
  $("hv-id").textContent = [config.chipId, config.chip || config.backupVariant || config.mcu].filter(Boolean).join(" · ");
  $("hv-ip").textContent = config.wifiIp || "—";
  $("hv-ssid").textContent = config.wifiSSID || "—";
  $("hv-fw").textContent = config.firmware || "—";
  $("hv-up").textContent = duration(config.uptime);
  const s = config.signal;
  $("hv-rssi").textContent = s == null ? "—" : String(s).replace("-", "−");
  $("hv-rssi-t").innerHTML = "dBm · sinal<br>" + esc(s == null ? "—" : rssiText(s).split(" · ")[1]);
  ring("rgp-s", s == null ? 0 : (s + 100) * 2);
  const heap = config.freeHeap;
  $("hv-heap").textContent = heap == null ? "—" : Math.round(heap / 1024);
  // The ring is the share of the heap still free at boot-ish levels: a board
  // reports no total, so the largest value seen in this session is 100 %.
  const top = Math.max.apply(null, heapHistory.concat([heap || 0]));
  ring("rgp-m", top ? (heap || 0) / top * 100 : 0);
  renderChips();
}
function renderChips() {
  const mq = (config.mqttIpDns || "").trim();
  const chip = (cls, txt, href) => (href ? '<a class="chip ' + cls + '" href="' + href + '">' : '<span class="chip ' + cls + '">') +
    '<i class="dot"></i>' + txt + (href ? "</a>" : "</span>");
  let h = chip(!mq ? "" : config.mqttConnected ? "ok" : "bad", "MQTT", "#/mqtt");
  h += chip(!config.cloudConfigured ? "" : config.cloudConnected ? "ok" : "bad", "Cloud");
  h += updateChip();
  $("hv-chips").innerHTML = h;
}
function setMqttPill(on) {
  const configured = Boolean((config.mqttIpDns || "").trim());
  const state = !configured ? "off" : on ? "ok" : "bad";
  const text = !configured ? "desativado" : on ? "ligado" : "sem ligação";
  setStatusBadge($("d-mqtt"), state, text);
  $("mq-card").className = "card status-card " + state;
  renderChips();
}
/* The uptime counts here between reads, so the hero does not need a push. */
function tickUptime() {
  if (config.uptime == null || document.body.dataset.state !== "ok") return;
  config.uptime += 1;
  $("hv-up").textContent = duration(config.uptime);
}

/* ---------------- Início: accessories and sensors ---------------- */
const tileIc = (f) => {
  const d = String(f.driver || "");
  return d.indexOf("COVER") === 0 ? "i-blind" : d.indexOf("GARAGE") === 0 ? "i-gate" : d.indexOf("GARDEN") === 0 ? "i-drop" :
    d.indexOf("LIGHT") === 0 ? "i-bulb" : d.indexOf("LOCK") === 0 ? "i-lock" : "i-plug";
};
const isGate = (f) => String(f.driver || "").indexOf("GARAGE") === 0;
const sensIc = (f) => isEnergy(f) ? "i-bolt" : isClimate(f) ? "i-temp" :
  ["DOOR", "WINDOW"].indexOf(f.driver) >= 0 ? "i-door" : ["PIR", "LD2410", "LD2420", "LD2412"].indexOf(f.driver) >= 0 ? "i-motion" :
  f.driver === "RAIN" || f.driver === "LDC1612" ? "i-drop" : "i-ruler";
function stateText(f, on) {
  const d = String(f.driver || "");
  if (d.indexOf("LIGHT") === 0) return on ? "Ligada" : "Desligada";
  if (d.indexOf("GARDEN") === 0) return on ? "Aberta" : "Fechada";
  return on ? "Ligada" : "Desligada";
}
function toggleTile(f) {
  const on = (parseInt(f.state, 10) || 0) > 0;
  return '<button type="button" class="tile" data-toggle="' + esc(f.id) + '" aria-pressed="' + on + '" aria-label="' +
    tileAction(on) + " " + esc(f.name) + '"><span class="tl"><span class="bdg">' + ic(tileIc(f)) + '</span><i class="swt"></i></span>' +
    '<span class="nm">' + esc(f.name) + '</span><span class="st"><b class="live tile-sub">' + stateText(f, on) + "</b></span></button>";
}
function coverTile(f) {
  // Firmware state for a cover is how CLOSED it is (OFF_OPEN=0, ON_CLOSE=100);
  // the panel speaks in "% open", so convert here and on the way back.
  const open = 100 - (parseInt(f.state, 10) || 0);
  return '<div class="tile cv" data-cv-tile="' + esc(f.id) + '"><span class="row2"><span class="blind"><i style="height:' + (100 - open) + '%"></i></span>' +
    '<span style="flex:1;min-width:0"><span class="nm" style="display:block">' + esc(f.name) + '</span><span class="st" style="margin:4px 0 6px">' +
    '<b class="live">' + open + ' % aberto</b></span><input type="range" min="0" max="100" value="' + open + '" data-cover="' + esc(f.id) +
    '" aria-label="Abertura de ' + esc(f.name) + '"></span></span><span class="row">' +
    '<button class="btn s keep" type="button" data-cvcmd="0" data-id="' + esc(f.id) + '" aria-label="Abrir">' + ic("i-chev").replace("<svg", '<svg style="transform:rotate(-90deg)"') + "</button>" +
    '<button class="btn s keep" type="button" data-cvcmd="101" data-id="' + esc(f.id) + '" aria-label="Parar">' + ic("i-stop") + "</button>" +
    '<button class="btn s keep" type="button" data-cvcmd="100" data-id="' + esc(f.id) + '" aria-label="Fechar">' + ic("i-chev").replace("<svg", '<svg style="transform:rotate(90deg)"') + "</button></span></div>";
}
function gateTile(f) {
  // With a sensor the state is real (0 open, 100 closed); without one the
  // relay only pulses and there is nothing truthful to show.
  const sensed = (f.inputs || []).length > 0 && (f.outputs || []).length > 0;
  const st = sensed ? ((parseInt(f.state, 10) || 0) >= 100 ? "Fechado" : "Aberto") : "Impulso";
  return '<div class="tile cv" data-gate-tile="' + esc(f.id) + '"><span class="tl"><span class="bdg">' + ic("i-gate") + '</span></span>' +
    '<span class="nm">' + esc(f.name) + '</span><span class="st"><b class="live tile-sub">' + st + "</b></span>" +
    '<button class="btn s keep" type="button" data-gate="' + esc(f.id) + '" style="width:100%">Abrir / fechar</button></div>';
}
/* Readings keep the v1 cards (energy, Deye, HAN, climate history): the same
   markup in a tile, so every unit and rule they encode stays as it was. */
const asTile = (html) => html.replace('<div class="card', '<div class="tile sx lg');
function sensorTile(f) {
  if (isEnergy(f)) return asTile(energyCard(f));
  if (isClimate(f)) return asTile(climateCard(f, true));
  return '<div class="tile sx lg sens' + (MEASURE_DRIVERS.indexOf(f.driver) >= 0 ? " wide" : "") + '"><h4>' + ic(sensIc(f)) + esc(f.name) +
    '</h4><div class="fval" id="sv-' + esc(f.id) + '">' +
    (isLevelMeter(f) ? levelHtml(f, f.state) : esc(sensorText(f.state, f.driver))) + "</div></div>";
}
function renderOverview() {
  const feats = config.features || [];
  const acts = feats.filter(isDashboardAccessory);
  const sens = feats.filter((f) => !isActuator(f));
  $("n-act").textContent = acts.length;
  $("tiles-act").removeAttribute("aria-busy");
  // A fixed-purpose build (the HAN reader) has no accessories and cannot add any:
  // no empty section, no button to a form that leads nowhere.
  const fixed = !acts.length && !!addBlock();
  $("h-act").hidden = fixed; $("tiles-act").hidden = fixed;
  $("tiles-act").innerHTML = acts.length ? acts.map((f) => isCover(f) ? coverTile(f) : isGate(f) ? gateTile(f) : toggleTile(f)).join("") :
    '<div class="empty" style="grid-column:1/-1">Sem acessórios configurados. <a class="btn s keep" href="#/funcoes">Adicionar função</a></div>';
  $("n-sen").textContent = sens.length;
  $("h-sen").hidden = !sens.length;
  $("tiles-sen").innerHTML = sens.map(sensorTile).join("");
}
function setToggleTileState(tile, on) {
  tile.setAttribute("aria-pressed", String(on));
  const action = tileAction(on);
  const name = tile.querySelector(".nm");
  tile.setAttribute("aria-label", action + (name ? " " + name.textContent : " acessório"));
  const f = (config.features || []).find((x) => x.id === tile.dataset.toggle);
  const sub = tile.querySelector(".tile-sub");
  if (sub && f) sub.textContent = stateText(f, on);
}
function paintCover(id, closed) {
  const t = document.querySelector('[data-cv-tile="' + id + '"]');
  if (!t) return;
  const open = 100 - (parseInt(closed, 10) || 0);
  t.querySelector("input").value = open;
  t.querySelector(".st b").textContent = open + " % aberto";
  t.querySelector(".blind i").style.height = (100 - open) + "%";
}

/* ---------------- Funções ---------------- */
function featureKindLabel(f) {
  return isActuator(f) ? (isVirtual(f) ? "Virtual" : "Atuador") : "Sensor";
}
function pinChips(f) {
  const o = (f.outputs || []).filter((p) => p != null), i = (f.inputs || []).filter((p) => p != null);
  return (o.length ? '<span class="chip mono">OUT ' + o.join(", ") + "</span>" : "") +
    (i.length ? '<span class="chip mono">IN ' + i.join(", ") + "</span>" : "");
}
function setFeatureCardState(feature) {
  if (!hasBinaryFunctionState(feature)) return;
  const on = (parseInt(feature.state, 10) || 0) > 0;
  const card = $("fc-" + feature.id);
  if (card) card.classList.toggle("on", on);
  const badge = $("fs-" + feature.id);
  if (badge) {
    badge.className = "feature-badge feature-state " + (on ? "on" : "off");
    badge.textContent = on ? "LIGADO" : "DESLIGADO";
  }
}
function renderFeatures() {
  const feats = config.features || [];
  const unsupported = config.unsupportedFeatures || [];
  const nA = feats.filter(isActuator).length, nS = feats.length - nA;
  const noAdd = addBlock();
  $("feat-count").textContent = feats.length + (feats.length === 1 ? " função." : " funções.") + (noAdd ? " " + noAdd : "");
  document.querySelector('[data-act="add"]').hidden = !!noAdd;
  $("chips").innerHTML = [["all", "Todas", feats.length + unsupported.length], ["a", "Atuadores", nA], ["s", "Sensores", nS]]
    .map((c) => '<button type="button" aria-pressed="' + (featFilter === c[0]) + '" data-flt="' + c[0] + '">' + c[1] + " " + c[2] + "</button>").join("");
  const rows = feats.map((f, i) => {
    if (featFilter === "a" && !isActuator(f) || featFilter === "s" && isActuator(f)) return "";
    const open = openFeature === f.id;
    const hasState = hasBinaryFunctionState(f);
    const on = hasState && (parseInt(f.state, 10) || 0) > 0;
    return '<div class="fr feature-card' + (on ? " on" : "") + '" id="fc-' + esc(f.id) + '" data-fi="' + i + '"' + (open ? " data-open" : "") + ">" +
      '<button type="button" aria-expanded="' + open + '" data-row="' + esc(f.id) + '"><span class="bdg' + (on ? " on" : "") + '">' + ic(isActuator(f) ? tileIc(f) : sensIc(f)) + "</span>" +
      '<span class="mt"><b>' + esc(f.name) + "</b><span>" + esc(driverLabel(f.driver)) + " · " + featureKindLabel(f) +
      (hasState ? ' · <span class="feature-badge feature-state ' + (on ? "on" : "off") + '" id="fs-' + esc(f.id) + '">' + (on ? "LIGADO" : "DESLIGADO") + "</span>" : "") +
      '</span></span><span class="pins">' + pinChips(f) + '</span><span class="cv">' + ic("i-chev") + "</span></button>" +
      '<div class="bd lg" id="fb-' + esc(f.id) + '">' + (open ? editorBody(f, i) : "") + "</div></div>";
  }).join("");
  const unsup = featFilter === "s" ? "" : unsupported.map((f) =>
    '<div class="fr feature-card unsupported" id="fc-' + esc(f.id) + '"><button type="button" disabled><span class="bdg">' + ic("i-alert") + '</span><span class="mt"><b>' +
    esc(f.name || f.id || "") + "</b><span>" + esc(unsupportedDriverLabel(f)) + " · Não disponível nesta versão do firmware.</span></span></button>" +
    '<div class="bd" style="display:block"><button class="btn d s keep" type="button" data-del="' + esc(f.id) + '">Remover função</button></div></div>').join("");
  $("fl").innerHTML = (rows + unsup) || '<div class="empty">' + (feats.length ? "Nenhuma função neste filtro." :
    (noAdd ? "Ainda não há funções configuradas." : "Ainda não há funções configuradas. Toca em «Adicionar» para criar a primeira.")) + "</div>";
}
/* The editor (pins, input mode, KNX, radar, Deye…) lives in wizard.js and is
   fetched the first time a row opens. */
function editorBody(f, i) {
  if (EIOT.editor) return EIOT.editor(f, i);
  withWizard(() => { const b = $("fb-" + f.id); if (b && openFeature === f.id) b.innerHTML = EIOT.editor(f, i); });
  return '<div class="skel" style="height:120px;border-radius:14px;margin-top:14px"></div>';
}
/* Jump from a tile or a pin straight to that feature's settings. */
function openFeatureConfig(id) {
  openFeature = id;
  featFilter = "all";
  if (location.hash !== "#/funcoes") location.hash = "#/funcoes"; else show();
  renderFeatures();
  const row = $("fc-" + id);
  if (row) setTimeout(() => row.scrollIntoView({ behavior: "smooth", block: "center" }), 60);
}
EIOT.openFeature = openFeatureConfig;

/* ---------------- Wi-Fi, MQTT, Sistema ---------------- */
// Like a Shelly, the panel asks for no password unless the user turns this on.
// /config's apiAuth says whether it does; the password itself never comes back.
function setApiAuth(on) {
  $("s-apiAuth").setAttribute("aria-checked", String(on));
  $("s-apiBox").hidden = !on;
}
function setDhcp(on) {
  $("s-dhcp").setAttribute("aria-checked", String(on));
  $("s-static").hidden = on;
}
function sigLevel(dbm) { return dbm == null ? 0 : dbm >= -60 ? 4 : dbm >= -67 ? 3 : dbm >= -75 ? 2 : 1; }
function renderWifi() {
  $("w-ssid").textContent = config.wifiSSID || "—";
  $("w-rssi").textContent = rssiText(config.signal);
  $("w-sig").className = "sig n" + sigLevel(config.signal);
  $("w-ip").textContent = config.wifiIp || "—";
  $("w-mask").textContent = config.wifiMask || "—";
  $("w-gw").textContent = config.wifiGw || "—";
  $("w-mac").textContent = config.mac || "—";
  const st = config.signal == null ? "" : rssiClass(config.signal);
  $("w-chip").className = "chip " + st;
  $("w-chip").innerHTML = '<i class="dot"></i>' + (config.signal == null ? "Sem ligação" : "Ligado");
}
function renderMqtt() {
  const configured = Boolean((config.mqttIpDns || "").trim());
  $("mq-empty").hidden = configured || !!dirtyKeys.mqtt;
  $("mq-on").hidden = !configured && !dirtyKeys.mqtt;
  $("mq-server").textContent = configured ? config.mqttIpDns + ":" + (config.mqttPort || 1883) : "—";
  $("mq-user").textContent = config.mqttUsername || "sem utilizador";
  setMqttPill(config.mqttConnected);
}
function renderIdentity() {
  $("id-label").textContent = identityLabel();
  $("id-raw").textContent = config.flavor || config.mcu || "—";
  $("id-chip").textContent = config.chip || config.backupVariant || config.mcu || "—";
  $("id-fw").textContent = config.firmware || "—";
  $("id-mac").textContent = config.mac || "—";
  $("fw-inst").innerHTML = esc(config.firmware || "—") + (config.buildDate ? " <small>· " + esc(config.buildDate) + "</small>" : "");
  // «Atualizar por ficheiro» names the raw id the OTA validates (e.g. ESP32-SP803E).
  $("u-mcu").textContent = config.flavor || config.mcu || "desconhecida";
  $("tpl-btns").innerHTML = TEMPLATES.filter(templateOffered).map((t) =>
    '<button class="btn keep" type="button" data-tpl="' + t.v + '">' + esc(t.n) + "</button>").join("");
  $("tpl-card").hidden = !TEMPLATES.some(templateOffered);
}
function fillSystem() {
  $("s-nodeId").value = config.nodeId || "";
  $("s-ssid").value = config.wifiSSID || "";
  $("s-wpw").value = "";
  setDhcp(config.dhcp !== false);
  $("s-ip").value = config.wifiIp || "";
  $("s-mask").value = config.wifiMask || "";
  $("s-gw").value = config.wifiGw || "";
  // Only C6 builds can drive the XIAO's RF switch.
  $("s-antenna-box").hidden = !config.antennaSwitch;
  $("s-antenna").value = String(config.wifiAntenna || 0);
  $("s-mqttHost").value = config.mqttIpDns || "";
  $("s-mqttPort").value = config.mqttPort || 1883;
  $("s-mqttUser").value = config.mqttUsername || "";
  $("s-mqttPw").value = "";
  $("s-apiUser").value = config.apiUser || "";
  $("s-apiPw").value = "";
  $("s-apiPw").placeholder = config.apiAuth ? "•••••••• (mantida)" : "Nova";
  $("s-apiPwHint").textContent = config.apiAuth ? "Deixa em branco para manter a atual." : "Obrigatória para proteger o painel.";
  setApiAuth(!!config.apiAuth);
  updateNameDirty();
}
function updateNameDirty() {
  const changed = $("s-nodeId").value.trim() !== (config.nodeId || "");
  $("s-name-dirty").hidden = !changed;
}
function renderDiag() {
  const heap = config.freeHeap;
  if (heap != null) {
    heapHistory.push(heap);
    if (heapHistory.length > 40) heapHistory.shift();
    $("d-heap").textContent = (heap / 1024).toFixed(1) + " KB";
    drawSpark("d-heap-spark", heapHistory, accent());
  }
  $("d-frag").textContent = config.heapFrag != null ? config.heapFrag + " %" : "—";
  $("d-block").textContent = config.maxFreeBlock != null ? Math.round(config.maxFreeBlock / 1024) + " KB" : "—";
  $("d-reset").textContent = config.resetReason || "—";
  $("d-fw").textContent = (config.firmware || "—") + (config.buildDate ? " · " + config.buildDate : "");
  $("d-sketch").textContent = config.sketchSize
    ? Math.round(config.sketchSize / 1024) + " KB · livre " + Math.round((config.freeSketchSpace || 0) / 1024) + " KB" : "—";
  const netState = config.signal == null ? "off" : rssiClass(config.signal);
  const netLabel = netState === "ok" ? "bom" : netState === "warn" ?
    (config.signal < -80 ? "muito fraco" : "fraco") : "desconhecido";
  setStatusBadge($("d-net-status"), netState, netLabel);
  setMqttPill(config.mqttConnected);
  const cloud = config.cloudConfigured;
  // Three distinct states, because "não configurada" on a working device sent
  // people looking for a problem that was not there.
  const cloudState = !cloud ? "off" : config.cloudConnected ? "ok" : "bad";
  const cloudText = !cloud ? "sem credenciais (não adotado)" :
    config.cloudConnected ? "ligada" : "adotado, sem ligação";
  setStatusBadge($("d-cloud"), cloudState, cloudText);
  // Without a synced clock the device refuses to run a schedule rather than
  // guess the hour, so the panel has to be able to say that out loud.
  const clockState = config.clockSynced ? "ok" : "warn";
  setStatusBadge($("d-clock"), clockState,
    config.clockSynced ? (config.clockNow || "certo").replace("T", " ") : "sem hora (NTP)");
  // The card edge summarizes the worst active condition while the badges keep
  // the cause visible. Intentionally disabled services are excluded so an
  // unused local MQTT broker cannot turn an otherwise healthy card red.
  const linkStates = [clockState, cloudState, netState];
  if ((config.mqttIpDns || "").trim()) linkStates.push(config.mqttConnected ? "ok" : "bad");
  const linksState = linkStates.includes("bad") ? "bad" :
    linkStates.includes("warn") ? "warn" : linkStates.includes("ok") ? "ok" : "off";
  $("d-links-card").className = "card status-card " + linksState;
}
function drawSpark(id, values, colour) {
  const el = $(id);
  if (!el || values.length < 2) return;
  const min = Math.min.apply(null, values), max = Math.max.apply(null, values);
  const span = (max - min) || 1;
  const pts = values.map((v, i) =>
    (i / (values.length - 1) * 200).toFixed(1) + "," + (36 - (v - min) / span * 32).toFixed(1)).join(" ");
  el.innerHTML = '<polyline fill="none" stroke="' + colour + '" stroke-width="1.8" vector-effect="non-scaling-stroke" points="' + pts + '"/>';
}
function renderAll() {
  renderHeader(); renderOverview(); renderFeatures(); renderWifi(); renderMqtt(); renderIdentity(); renderDiag();
  renderNav();
  if (EIOT.pins && screen === "pins") EIOT.pins.render($("pins-root"));
  if (screen === "flavor") showFlavor(activeFlavor);
}

/* First run of a strip whose firmware asks for it: the LED file's questions. */
let ledWizardShown = false;
function ledWizardMaybe() {
  if (ledWizardShown || config.ledSupport !== true || !config.ledStrip || config.ledSetupDone !== false) return;
  ledWizardShown = true;
  loadFlavor("led").then(() => ledWizardOpen()).catch(() => { ledWizardShown = false; });
}

/* ---------------- load ---------------- */
async function load() {
  setState("loading");
  try {
    config = adopt(await readConfig());
  } catch (e) {
    // A stalled reply (timeout) is the same shortage seen from the other side.
    const lowMemory = e && (e.status === 507 || e.timeout);
    setState("erro");
    $("ov-err-t").textContent = lowMemory
      ? "O equipamento está sem memória para mostrar a configuração (HTTP 507). Tenta de novo daqui a pouco."
      : e && (e.status === 401 || e.status === 403) ? "O equipamento recusou o acesso: confirma o utilizador e a palavra-passe."
        : "Não foi possível ler a configuração.";
    toast(lowMemory ? "O equipamento está sem memória para mostrar a configuração. Tenta de novo daqui a pouco."
      : "Não foi possível ler a configuração", "err");
    return false;
  }
  bootSeen = String(config.bootId || "");
  removed = [];
  setState("ok");
  fillSystem();
  show();
  renderAll();
  ledWizardMaybe();
  return true;
}

/* ---------------- save ---------------- */
async function save() {
  const body = JSON.parse(JSON.stringify(config));
  READ_ONLY_CONFIG_FIELDS.forEach((k) => { delete body[k]; });
  body.nodeId = $("s-nodeId").value.trim();
  body.wifiSSID = $("s-ssid").value.trim();
  if ($("s-wpw").value) body.wifiSecret = $("s-wpw").value;
  body.dhcp = $("s-dhcp").getAttribute("aria-checked") === "true";
  if (body.dhcp) {
    // GET /config reports the live DHCP lease for diagnostics. It is not a
    // static-address edit and must not make an unrelated save restart Wi-Fi.
    delete body.wifiIp;
    delete body.wifiMask;
    delete body.wifiGw;
  } else {
    body.wifiIp = $("s-ip").value.trim();
    body.wifiMask = $("s-mask").value.trim();
    body.wifiGw = $("s-gw").value.trim();
  }
  if (config.antennaSwitch) body.wifiAntenna = parseInt($("s-antenna").value, 10) || 0;
  body.mqttIpDns = $("s-mqttHost").value.trim();
  body.mqttPort = parseInt($("s-mqttPort").value, 10) || 1883;
  body.mqttUsername = $("s-mqttUser").value.trim();
  if ($("s-mqttPw").value) body.mqttPassword = $("s-mqttPw").value;
  body.apiUser = $("s-apiUser").value.trim();
  body.apiAuth = $("s-apiAuth").getAttribute("aria-checked") === "true";
  if (body.apiAuth && $("s-apiPw").value) body.apiPassword = $("s-apiPw").value;
  if (body.apiAuth && !config.apiAuth && !body.apiPassword) {
    toast("Para proteger o painel, escolhe uma palavra-passe.", "err");
    return;
  }
  if (removed.length) body.featuresToRemove = removed;
  // An actuator's outputs as the device takes them: «Nenhuma» dropped, so none
  // left makes it virtual and a full set gives it relays (typeControl follows,
  // for the copy kept while the device restarts). A cover needs both or none.
  for (const f of body.features || []) {
    if (!isActuator(f) || !Array.isArray(f.outputs)) continue;
    f.outputs = f.outputs.filter((p) => p != null);
    if (f.outputs.length && f.outputs.length < relayCount(f.driver)) {
      toast("«" + (f.name || f.id) + "»: um estore com relés precisa das duas saídas (descer e subir), ou de nenhuma.", "err");
      return;
    }
    f.typeControl = f.outputs.length ? 1 : 2;
  }

  const btn = $("sv-s");
  btn.disabled = true;
  btn.classList.add("busy");
  btn.textContent = "A guardar…";
  $("sv-x").disabled = true;
  $("feat-err").hidden = true;
  try {
    const saved = await api("/config", { method: "POST", body: JSON.stringify(body) });
    // The save went through (non-2xx throws); an empty reply only lost the
    // echo, so read the stored configuration back instead of keeping null.
    // An ESP8266 answers only {result, restartRequired} (it has no memory to
    // echo the configuration); anything without the features is not one.
    const echoed = saved && typeof saved === "object" && Array.isArray(saved.features);
    const restartRequired = !!(saved && saved.restartRequired === true);
    // A device about to restart cannot be read back: show what was saved.
    config = echoed ? adopt(saved) : restartRequired ? Object.assign({}, config, body) : adopt(await readConfig());
    removed = [];
    clearDirty();
    toast(restartRequired ? "Guardado — o dispositivo vai reiniciar." : "Guardado", "ok");
    fillSystem(); renderAll();
    wireFeatureEvents();
    if (restartRequired) awaitRestart("Guardado.");
  } catch (e) {
    toast(configError(e), "err");
    if (screen === "features") { $("feat-err").hidden = false; $("feat-err").querySelector("span").innerHTML = "<b>Não foi possível guardar.</b> " + esc(configError(e)); }
  } finally {
    // Always restore the button: leaving it disabled strands the page with no
    // way to retry, which is how a failed save looked like a silent one.
    btn.textContent = "Guardar";
    btn.classList.remove("busy");
    btn.disabled = !dirty;
    $("sv-x").disabled = false;
  }
}
/* Discard: the device copy is the truth, so read it again. */
async function discard() {
  removed = [];
  clearDirty();
  try { config = adopt(await readConfig()); } catch (e) { /* keep the last copy */ }
  fillSystem(); renderAll(); wireFeatureEvents();
  toast("Alterações descartadas", "ok");
}

/* ---------------- firmware update availability ---------------- */
var fwLatest = "";
async function checkForUpdate() {
  const btn = $("a-update");
  const note = $("u-avail");
  if (!config.mcu) return;
  let latest = "";
  try {
    // Cross-origin by design; an https fetch from this http page is allowed.
    const res = await fetch(UPDATE_HOST + "/firmware/latest-version/" + encodeURIComponent(config.mcu),
      { mode: "cors" });
    if (!res.ok) throw new Error("HTTP " + res.status);
    latest = (await res.text()).trim();
  } catch (e) {
    // Offline, or no route to the release server — say so instead of implying
    // the firmware is current.
    note.className = "note";
    note.textContent = "Não foi possível verificar se há atualização.";
    $("fw-avail").textContent = "—";
    $("fw-chip").className = "chip";
    $("fw-chip").textContent = "Sem verificação";
    return;
  }
  fwLatest = latest;
  $("fw-avail").textContent = latest || "—";
  if (isNewer(latest, config.firmware)) {
    note.className = "note ok";
    note.textContent = "Está disponível a versão " + latest + ".";
    btn.textContent = "Instalar " + latest;
    btn.classList.add("p");
    btn.dataset.mode = "install";
    $("fw-chip").className = "chip ac";
    $("fw-chip").textContent = "Atualização disponível";
    $("fw").classList.add("hot");
  } else {
    note.className = "note";
    note.textContent = latest ? "Já tens a versão mais recente (" + latest + ")." : "";
    btn.textContent = "Procurar atualização";
    btn.classList.remove("p");
    btn.dataset.mode = "";
    $("fw-chip").className = "chip ok";
    $("fw-chip").textContent = "Atualizado";
    $("fw").classList.remove("hot");
  }
  renderChips();
  renderNav();
  document.querySelectorAll(".upd-slot").forEach((el) => { el.innerHTML = updateChip(); });
}

/* ---------------- live updates ---------------- */
function connectEvents() {
  if (!window.EventSource) return;
  source = new EventSource(baseUrl + "/events");
  source.addEventListener("open", () => {
    if (document.body.dataset.state === "offline") { setState("ok"); toast("Ligação restabelecida", "ok"); reconcile(); }
  });
  source.addEventListener("mqtt_health", (e) => {
    const on = e.data === "online";
    config.mqttConnected = on;
    setMqttPill(on);
    addLog("i", "[mqtt] " + (on ? "ligado" : "desligado"));
  });
  // Every feature publishes its state under its own id.
  source.onmessage = () => {};
  // The motor sends its live state as an event named "motor"; the mounted Motor
  // screen gets it through event(name, data). The other flavors follow their
  // features' own events.
  ["motor"].forEach((f) => source.addEventListener(f, (e) => {
    const mod = screen === "flavor" && activeFlavor === f && EIOT.flavors[f];
    if (mod && mod.event) mod.event(f, e.data);
  }));
  source.addEventListener("error", () => {
    addLog("i", "[aviso] ligação de eventos interrompida");
    // The browser retries by itself; only a connection that stays down is
    // "offline" (commands disabled, banner on).
    clearTimeout(connectEvents.t);
    connectEvents.t = setTimeout(() => {
      if (source && source.readyState !== 1 && document.body.dataset.state === "ok") {
        setState("offline");
        $("banner-t").textContent = "Sem ligação ao equipamento. A tentar de novo…";
      }
    }, 6000);
  });
  // Feature events are named after the uniqueId, so they are wired per feature.
  wireFeatureEvents();
}
/* After a gap (offline, a hidden tab), the device copy is re-read; features
   keep unsaved edits. A different bootId means it restarted meanwhile. */
function reconcile() {
  readConfig().then((c) => {
    if (bootSeen && c.bootId != null && String(c.bootId) !== bootSeen) toast("O equipamento reiniciou", "ok");
    bootSeen = String(c.bootId || bootSeen);
    applyDiagnosticsSnapshot(c);
    (c.features || []).forEach((fresh) => applyFeatureState(fresh.id, fresh.state));
    renderHeader(); renderDiag(); renderWifi();
    if (!dirty) renderOverview();
  }).catch(() => {});
}
function wireFeatureEvents() {
  if (!source) return;
  // Config responses replace the feature objects. Remove the old closures so
  // events update the current objects and newly added/restored ids are wired.
  for (const entry of featureEventHandlers) {
    source.removeEventListener(entry.id, entry.handler);
  }
  featureEventHandlers = [];
  for (const f of config.features || []) {
    (function (feat) {
      const handler = (e) => {
        // Always resolve the current object. Saving or restoring configuration
        // replaces config.features, and an older closure must not update a
        // detached object that only becomes visible after a full page reload.
        const current = applyFeatureState(feat.id, e.data) || feat;
        if (isActuator(current)) {
          const on = (parseInt(e.data, 10) || 0) > 0;
          const sw = document.querySelector('[data-toggle="' + current.id + '"]');
          if (sw) setToggleTileState(sw, on);
          if (isCover(current)) paintCover(current.id, e.data);
          const gate = document.querySelector('[data-gate-tile="' + current.id + '"]');
          if (gate) gate.outerHTML = gateTile(current);
        } else if (isEnergy(current)) {
          // The whole card is derived from the payload, so redraw it in place.
          const el = $("sv-" + current.id);
          const card = el && el.closest(".tile");
          if (card) card.outerHTML = asTile(energyCard(current));
        } else if (isClimate(current)) {
          recordClimate(current);
          const card = $("climate-" + current.id);
          if (card) card.outerHTML = asTile(climateCard(current, false));
        } else {
          const el = $("sv-" + current.id);
          if (el && isLevelMeter(current)) el.innerHTML = levelHtml(current, e.data);
          else if (el) el.textContent = sensorText(e.data, current.driver);
        }
        // A flavor screen may want the same events (e.g. a Deye feature).
        const mod = mountedFlavor && EIOT.flavors[mountedFlavor];
        if (mod && mod.event) mod.event(current.id, e.data);
        addLog("i", "[" + current.name + "] " + String(e.data).slice(0, 90));
      };
      source.addEventListener(feat.id, handler);
      featureEventHandlers.push({ id: feat.id, handler: handler });
    })(f);
  }
}
EIOT.events = () => source;

/* ---------------- restart: reopen by itself ----------------
   Every action that restarts the device (Reiniciar, a save that changes pins or
   outputs, a template, defaults, a restore, a firmware file) ends on this
   overlay: it polls /config (1.5 s, then 3 s after 15 s, up to 90 s) and
   reloads the panel once the device answers with a different bootId. If it
   does not come back, it says so and offers to try again or open name.local
   (a device whose Wi-Fi changed comes back elsewhere, or in setup mode). */
let restartWatch = null;
function awaitRestart(reason) {
  const startingBootId = String((config && config.bootId) || "");
  const name = String((config && config.nodeId) || "");
  const ov = $("rb-ov");
  const local = $("rb-local");
  if (restartWatch) clearTimeout(restartWatch.timer);
  if (source) { source.close(); source = null; }
  const watch = { started: Date.now(), timer: 0, sawDown: false };
  restartWatch = watch;
  $("rb-d").textContent = (reason ? reason + " " : "") + "A aguardar que o equipamento volte. Esta página reabre sozinha.";
  $("rb-fail").hidden = true;
  ov.classList.add("on");
  $("rb-s2").className = "now"; $("rb-s3").className = "";
  local.textContent = name ? "Abrir " + name + ".local" : "Abrir o painel";
  local.href = name ? "http://" + name + ".local/" : baseUrl + "/";
  const reopen = () => { $("rb-s2").className = "done"; $("rb-s3").className = "now"; setTimeout(() => window.location.replace(baseUrl + "/"), 400); };
  const fail = () => {
    $("rb-s2").className = "";
    $("rb-secs").textContent = "";
    $("rb-fail").hidden = false;
    $("rb-retry").focus();
  };
  const poll = async () => {
    if (restartWatch !== watch) return;
    const elapsed = Date.now() - watch.started;
    $("rb-secs").textContent = "· " + Math.round(elapsed / 1000) + " s";
    try {
      // A short deadline of its own: while the device is down a request can
      // hang until the 20 s API timeout and the countdown would stall.
      const ctl = new AbortController();
      const cut = setTimeout(() => ctl.abort(), 4000);
      let res;
      try {
        const r = await fetch(baseUrl + "/config?boot=" + Date.now(), { cache: "no-store", headers: { "Accept": "application/json" }, signal: ctl.signal });
        res = { res: r, txt: await r.text() };
      } finally { clearTimeout(cut); }
      if (res.res.ok) {
        let snap = null;
        try { snap = JSON.parse(res.txt); } catch (e) { /* not JSON yet */ }
        const boot = snap && snap.bootId != null ? String(snap.bootId) : "";
        // Back with a new boot, or answering after having been down when the
        // firmware does not report a bootId.
        if ((boot && boot !== startingBootId) || (!boot && watch.sawDown)) { reopen(); return; }
      } else if (res.res.status === 401) { reopen(); return; }
    } catch (e) {
      watch.sawDown = true;
    }
    if (elapsed >= 90000) { fail(); return; }
    watch.timer = setTimeout(poll, elapsed < 15000 ? 1500 : 3000);
  };
  // Give the device a moment to actually go down before the first poll.
  watch.timer = setTimeout(poll, 2500);
}

/* ---------------- wiring ---------------- */
function offline() {
  if (document.body.dataset.state !== "ok") { toast("Sem ligação ao equipamento. Comando não enviado.", "err"); return true; }
  return false;
}
function closeOverlays() { document.querySelectorAll(".ov.on").forEach((o) => { if (o.id !== "rb-ov") o.classList.remove("on"); }); }
document.addEventListener("click", (ev) => {
  const t = ev.target;
  if (!(t instanceof Element)) return;
  if (t.closest("[data-theme-btn]")) { applyTheme(currentTheme() === "light" ? "dark" : "light"); return; }
  if (t.closest("[data-more]")) { $("ov-more").classList.add("on"); return; }
  if (t.closest("[data-close]") || t.classList.contains("ov")) { closeOverlays(); return; }
  const rl = t.closest("[data-reload]");
  if (rl) { delete lazy[rl.dataset.reload]; show(); return; }
  const sw = t.closest("[data-toggle]");
  if (sw) {
    if (offline()) return;
    const on = sw.getAttribute("aria-pressed") !== "true";
    setToggleTileState(sw, on);
    sw.classList.remove("pop"); void sw.offsetWidth; if (on) sw.classList.add("pop");
    control(sw.dataset.toggle, 102, on ? 100 : 0);
    return;
  }
  const cv = t.closest("[data-cvcmd]");
  if (cv) {
    if (offline()) return;
    const v = parseInt(cv.dataset.cvcmd, 10);
    if (v !== 101) paintCover(cv.dataset.id, v);
    control(cv.dataset.id, v);
    return;
  }
  const gate = t.closest("[data-gate]");
  if (gate) {
    if (offline()) return;
    control(gate.dataset.gate, 102).then(() => toast("Impulso enviado ao portão", "ok"));
    return;
  }
  const row = t.closest("[data-row]");
  if (row) {
    const id = row.dataset.row;
    const fr = $("fc-" + id);
    if (openFeature === id) {
      openFeature = null; fr.removeAttribute("data-open"); row.setAttribute("aria-expanded", "false");
    } else {
      const prev = openFeature && $("fc-" + openFeature);
      if (prev) { prev.removeAttribute("data-open"); prev.querySelector("[data-row]").setAttribute("aria-expanded", "false"); }
      openFeature = id; fr.setAttribute("data-open", ""); row.setAttribute("aria-expanded", "true");
      const i = (config.features || []).findIndex((f) => f.id === id);
      if (i >= 0) $("fb-" + id).innerHTML = editorBody(config.features[i], i);
    }
    return;
  }
  const flt = t.closest("[data-flt]");
  if (flt) { featFilter = flt.dataset.flt; renderFeatures(); return; }
  const tpl = t.closest("[data-tpl]");
  if (tpl) {
    if (armed(tpl, "Substituir tudo?")) applyTemplate(parseInt(tpl.dataset.tpl, 10));
    return;
  }
  const rst = t.closest("[data-reset]");
  if (rst) {
    if (!armed(rst, "Repor a zero?")) return;
    api("/sensors/reset-energy", { method: "POST", body: JSON.stringify({ id: rst.dataset.reset }) })
      .then(() => toast("Pedido de reposição em fila — confirme o valor na próxima leitura", "ok"))
      .catch(() => toast("Não foi possível repor o contador", "err"));
    return;
  }
  const del = t.closest("[data-del]");
  if (del) {
    if (!armed(del, "Confirmar?")) return;
    removed.push(del.dataset.del);
    config.features = (config.features || []).filter((f) => f.id !== del.dataset.del);
    config.unsupportedFeatures = (config.unsupportedFeatures || []).filter((f) => f.id !== del.dataset.del);
    if (openFeature === del.dataset.del) openFeature = null;
    renderFeatures(); renderOverview(); markDirty("rm:" + del.dataset.del);
    return;
  }
  const eye = t.closest("[data-eye]");
  if (eye) { const i = eye.parentNode.querySelector("input"); i.type = i.type === "password" ? "text" : "password"; return; }
  if (t.closest("#s-apiAuth")) { setApiAuth($("s-apiAuth").getAttribute("aria-checked") !== "true"); markDirty("api"); return; }
  if (t.closest("#s-dhcp")) { setDhcp($("s-dhcp").getAttribute("aria-checked") !== "true"); markDirty("wifi"); return; }
  if (t.closest("#sv-s")) { save(); return; }
  if (t.closest("#sv-x")) { discard(); return; }
  if (t.closest("#retry") || t.closest("#ov-retry")) { load().then((ok) => { if (ok && !source) connectEvents(); }); return; }
  if (t.id === "s-mqttFind" || t.closest("#s-mqttFind")) { mqttFindStart(false); return; }
  if (t.id === "s-mqttSweep") { mqttFindStart(true); return; }
  const pick = t.closest("[data-mqtt-pick]");
  if (pick) {
    $("s-mqttHost").value = pick.getAttribute("data-mqtt-pick");
    $("s-mqttPort").value = pick.getAttribute("data-mqtt-port") || 1883;
    markDirty("mqtt");
    if (pick.getAttribute("data-mqtt-auth") === "anonymous") {
      toast("Servidor escolhido. Carrega em Guardar.", "ok");
    } else {
      toast("Servidor escolhido. Mete o utilizador e a palavra-passe e carrega em Guardar.", "ok");
      $("s-mqttUser").focus();
    }
    return;
  }
  const a = t.closest("[data-act]");
  if (!a) return;
  const k = a.dataset.act;
  if (k === "add") withWizard(() => EIOT.wizard.open());
  else if (k === "reboot") $("ov-rb").classList.add("on");
  else if (k === "reset") { $("ov-rs").classList.add("on"); $("rsin").value = ""; $("a-defaults").disabled = true; $("rsin").focus(); }
  else if (k === "mqon") { $("mq-empty").hidden = true; $("mq-on").hidden = false; $("s-mqttHost").focus(); }
});

document.addEventListener("input", (ev) => {
  const t = ev.target;
  if (t.id === "s-nodeId") updateNameDirty();
  if (t.id === "rsin") { $("a-defaults").disabled = t.value.trim().toUpperCase() !== "REPOR"; return; }
  if (t.dataset && t.dataset.dirty) markDirty(t.dataset.dirty);
  if (t.dataset && t.dataset.cover) {
    const tile = t.closest("[data-cv-tile]");
    tile.querySelector(".st b").textContent = t.value + " % aberto";
    tile.querySelector(".blind i").style.height = (100 - t.value) + "%";
  }
});
document.addEventListener("change", (ev) => {
  const cover = ev.target.closest && ev.target.closest("[data-cover]");
  if (cover) {
    if (offline()) return;
    // Slider is % open; the device wants % closed.
    control(cover.dataset.cover, 100 - (parseInt(cover.value, 10) || 0));
  }
});
document.addEventListener("keydown", (ev) => { if (ev.key === "Escape") closeOverlays(); });
window.addEventListener("hashchange", show);
window.addEventListener("beforeunload", (e) => {
  if (dirty) { e.preventDefault(); e.returnValue = ""; }
});
document.addEventListener("visibilitychange", () => { if (!document.hidden && config.features) reconcile(); });

document.addEventListener("DOMContentLoaded", () => {
  document.querySelectorAll("[data-theme-btn]").forEach((b) => { b.title = currentTheme() === "light" ? "Tema escuro" : "Tema claro"; });
  $("toast-close").onclick = dismissToast;
  $("a-export").onclick = exportConfig;
  $("r-file").onchange = () => {
    const file = ($("r-file").files || [])[0];
    $("r-msg").className = "note";
    $("r-msg").textContent = file
      ? "Pronto para validar e aplicar " + file.name + "."
      : "Escolhe uma cópia JSON EasyIot da mesma variante de equipamento.";
  };
  $("u-send").onclick = (e) => uploadFirmware(e.currentTarget);
  $("u-list").onclick = (e) => listFirmwareVersions(e.currentTarget);
  $("r-send").onclick = (e) => {
    const f = ($("r-file").files || [])[0];
    if (!f) {
      $("r-msg").className = "note err";
      $("r-msg").textContent = "Escolhe primeiro o ficheiro .json.";
      return;
    }
    restoreConfig(f, e.currentTarget);
  };
  $("a-reboot").onclick = async () => {
    closeOverlays();
    try { await api("/reboot", { method: "POST" }); awaitRestart(); } catch (err) { toast("Falhou", "err"); }
  };
  $("a-update").onclick = async (e) => {
    if (e.currentTarget.dataset.mode !== "install") { checkForUpdate(); return; }
    if (!armed(e.currentTarget, "Atualizar?")) return;
    try {
      await api("/auto-update", { method: "POST" });
      followUpdate();
    } catch (err) { toast("Falhou o pedido de atualização", "err"); }
  };
  $("a-defaults").onclick = async () => {
    closeOverlays();
    try { await api("/load-defaults", { method: "POST" }); awaitRestart("A repor de origem. O equipamento pode voltar em modo de configuração (rede própria)."); } catch (err) { toast("Falhou", "err"); }
  };
  $("d-devlog-refresh").onclick = loadDeviceLog;
  $("d-devlog-copy").onclick = async () => {
    try {
      await navigator.clipboard.writeText($("d-devlog").innerText);
      toast("Registo copiado", "ok");
    } catch (err) {
      toast("O browser não deixou copiar — seleciona e copia à mão", "err");
    }
  };
  $("rb-retry").onclick = () => awaitRestart();
  $("rb-close").onclick = () => {
    if (restartWatch) clearTimeout(restartWatch.timer);
    restartWatch = null;
    $("rb-ov").classList.remove("on");
  };
  // Announce an available update on arrival; the old panel did and people
  // relied on it to know a fix existed.
  load().then((ok) => { if (ok) { connectEvents(); checkForUpdate(); } });
  setInterval(tickUptime, 1000);
  // Diagnostics are a snapshot; refresh them while Início or Sistema is open
  // and the tab is visible. Features keep their unsaved edits.
  let lastSnap = Date.now();
  setInterval(() => {
    if (document.hidden || document.body.dataset.state !== "ok") return;
    if (screen !== "sistema" && screen !== "dashboard" && screen !== "flavor") return;
    if (Date.now() - lastSnap < (screen === "sistema" ? 10000 : 30000)) return;
    lastSnap = Date.now();
    readConfig().then((c) => { applyDiagnosticsSnapshot(c); renderHeader(); renderDiag(); renderWifi(); }).catch(() => {});
  }, 5000);
});
