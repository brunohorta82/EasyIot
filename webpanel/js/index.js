let baseUrl = (location.origin && location.origin !== "null") ? location.origin : "";
/* OnOfre device panel.
   The build strips this first line and injects `let baseUrl = ""` so the embedded
   copy talks to whatever address the device was reached at. */

var config = {};          // last config read from the device
var dirty = false;        // unsaved edits in the forms
var removed = [];         // feature ids queued for removal
var heapHistory = [];     // free heap samples, for the sparkline
var climateHistory = {};  // browser-only samples, keyed by feature id
var logPaused = false;
var logLines = [];
var source = null;
var featureEventHandlers = [];

const $ = (id) => document.getElementById(id);
const esc = (s) => String(s == null ? "" : s).replace(/[&<>"']/g,
  (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));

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
    { v: 10, m: "actuators", t: "GARDEN_VALVE", n: "Válvula de rega", pins: 1, o: 1 },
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

/* The firmware refuses anything else; checking here names the field at fault. */
function validDeyeHost(h) {
  return /^[A-Za-z0-9.-]{1,63}$/.test(h) && !/^[.-]|[.-]$/.test(h);
}
function parseDeyeSerial(v) {
  const t = String(v == null ? "" : v).trim();
  if (!/^[0-9]{1,10}$/.test(t)) return null;
  const n = Number(t);
  return n >= 1 && n <= 4294967295 ? n : null;
}
function parseIntIn(v, min, max) {
  const t = String(v == null ? "" : v).trim();
  if (!/^[0-9]+$/.test(t)) return null;
  const n = Number(t);
  return n >= min && n <= max ? n : null;
}
/* Settings from the form fields, or the message naming the bad one. */
function readDeyeFields(get) {
  const host = String(get("host") || "").trim();
  if (!validDeyeHost(host)) return { err: "Indica o IP ou o nome do logger (só letras, números, «.» e «-»)." };
  const serial = parseDeyeSerial(get("serial"));
  if (serial == null) return { err: "O número de série do logger é o número impresso nele (até 10 dígitos)." };
  const model = get("model");
  if (model !== "1P" && model !== "3P") return { err: "Escolhe o modelo do inversor." };
  const slave = parseIntIn(get("slave"), 1, 247);
  if (slave == null) return { err: "O endereço Modbus tem de ser entre 1 e 247." };
  const seconds = parseIntIn(get("interval"), 10, 3600);
  if (seconds == null) return { err: "O intervalo tem de ser entre 10 e 3600 segundos." };
  return { deyeHost: host, deyeSerial: serial, deyeModel: model, deyeSlaveId: slave, delayRead: seconds * 1000 };
}
/* "aa-bb-cc-dd-ee-ff" or "AA:BB:..." -> "AA:BB:CC:DD:EE:FF"; "" stays "" (scan). */
function normDeyeBleAddress(v) {
  const t = String(v == null ? "" : v).trim();
  if (t === "") return "";
  if (!/^[0-9A-Fa-f]{2}([:-])([0-9A-Fa-f]{2}\1){4}[0-9A-Fa-f]{2}$/.test(t)) return null;
  return t.toUpperCase().replace(/-/g, ":");
}
/* Settings of the Bluetooth reader, or the message naming the bad field. */
function readDeyeBleFields(get) {
  const address = normDeyeBleAddress(get("address"));
  if (address == null) return { err: "O endereço Bluetooth do logger tem a forma AA:BB:CC:DD:EE:FF (ou deixa vazio para o procurar)." };
  const name = String(get("name") || "").trim();
  if (name.length > 31 || !/^[\x20-\x7E]*$/.test(name) || /["\\]/.test(name)) return { err: "O nome do logger tem no máximo 31 letras ou números." };
  const model = get("model");
  if (model !== "1P" && model !== "3P") return { err: "Escolhe o modelo do inversor." };
  const slave = parseIntIn(get("slave"), 1, 247);
  if (slave == null) return { err: "O endereço Modbus tem de ser entre 1 e 247." };
  const seconds = parseIntIn(get("interval"), 10, 3600);
  if (seconds == null) return { err: "O intervalo tem de ser entre 10 e 3600 segundos." };
  return { deyeBleAddress: address, deyeBleName: name, deyeBleKeep: get("keep") === "keep",
    deyeModel: model, deyeSlaveId: slave, delayRead: seconds * 1000 };
}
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

/* Inline so the panel keeps working with no network: an icon set is the first
   thing a remote stylesheet would take away. */
const COG = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round">' +
  '<circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.6 1.6 0 0 0 .3 1.8l.1.1a2 2 0 1 1-2.8 2.8l-.1-.1a1.6 1.6 0 0 0-2.7 1.1V21a2 2 0 1 1-4 0v-.1A1.6 1.6 0 0 0 7.5 19l-.1.1a2 2 0 1 1-2.8-2.8l.1-.1A1.6 1.6 0 0 0 3 13.6H3a2 2 0 1 1 0-4h.1A1.6 1.6 0 0 0 4.7 7l-.1-.1a2 2 0 1 1 2.8-2.8l.1.1a1.6 1.6 0 0 0 1.8.3H10a1.6 1.6 0 0 0 1-1.5V3a2 2 0 1 1 4 0v.1a1.6 1.6 0 0 0 2.7 1.1l.1-.1a2 2 0 1 1 2.8 2.8l-.1.1a1.6 1.6 0 0 0-.3 1.8V10a1.6 1.6 0 0 0 1.5 1H21a2 2 0 1 1 0 4h-.1a1.6 1.6 0 0 0-1.5 1Z"/></svg>';
const ICONS = {
  play: '<svg viewBox="0 0 24 24" fill="currentColor"><path d="M8 5.5v13l11-6.5L8 5.5Z"/></svg>',
  stop: '<svg viewBox="0 0 24 24" fill="currentColor"><rect x="7" y="7" width="10" height="10" rx="1.5"/></svg>',
  light: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"><path d="M9 18h6M10 22h4M12 2a7 7 0 0 0-4 12.7V18h8v-3.3A7 7 0 0 0 12 2Z"/></svg>',
  socket: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"><rect x="3" y="3" width="18" height="18" rx="4"/><circle cx="9" cy="10" r="1.4"/><circle cx="15" cy="10" r="1.4"/><path d="M8 16h8"/></svg>',
  cover: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"><rect x="3" y="3" width="18" height="18" rx="2"/><path d="M3 8h18M3 12h18M3 16h18"/></svg>',
  garage: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"><path d="M3 21V9l9-5 9 5v12M7 21v-7h10v7M7 17h10"/></svg>',
  valve: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"><path d="M12 22a5 5 0 0 0 5-5c0-3.5-5-11-5-11S7 13.5 7 17a5 5 0 0 0 5 5Z"/></svg>',
};
function tileIcon(f) {
  const d = String(f.driver || "");
  if (d.indexOf("COVER") === 0) return ICONS.cover;
  if (d.indexOf("GARAGE") === 0) return ICONS.garage;
  if (d.indexOf("GARDEN") === 0) return ICONS.valve;
  if (d.indexOf("LIGHT") === 0) return ICONS.light;
  return ICONS.socket;
}

/* ---------------- irrigation ---------------- */
/* Programs run on the device, not in the cloud: a cycle that stops halfway
   because MQTT dropped would leave one zone soaked and the rest dry. The panel
   only edits and shows them. */
var irrigation = null;      // last state read from the device
var irrDirty = false;

const WEEKDAY_LABELS = ["D", "S", "T", "Q", "Q", "S", "S"];
const WEEKDAY_NAMES = ["domingo", "segunda", "terça", "quarta", "quinta", "sexta", "sábado"];

const isZone = (f) => f.driver === "GARDEN_VALVE";
const zones = () => (config.features || []).filter(isZone);
const zoneName = (id) => (zones().find((z) => z.id === id) || {}).name || id;

function hhmm(minuteOfDay) {
  const m = Math.max(0, Math.min(1439, parseInt(minuteOfDay, 10) || 0));
  return String(Math.floor(m / 60)).padStart(2, "0") + ":" + String(m % 60).padStart(2, "0");
}
function minutesFromHhmm(v) {
  const m = /^(\d{1,2}):(\d{2})$/.exec(String(v || "").trim());
  if (!m) return null;
  const h = parseInt(m[1], 10), min = parseInt(m[2], 10);
  if (h > 23 || min > 59) return null;
  return h * 60 + min;
}

function markIrrDirty() {
  irrDirty = true;
  $("irr-save").disabled = false;
}

/* The tab only exists on a board that has valves, so a light switch panel is
   not cluttered with irrigation it will never use. */
function renderIrrigationTab() {
  const has = zones().length > 0;
  $("tab-irrigation").classList.toggle("hide", !has);
  if (!has) return;
  irrigation = config.irrigation ||
    { enabled: true, skipOnRain: true, maxConcurrentZones: 1, programs: [] };
  irrDirty = false;
  $("irr-save").disabled = true;
  // Without the scheduler in the image the programs are only shown: they stay
  // stored on the board and run again on an image that has it.
  const sched = hasModule("irrigation");
  $("irr-programs-note").classList.toggle("hide", !sched);
  $("irr-prog-btns").classList.toggle("hide", !sched);
  renderIrrStatus();
  renderIrrZones();
  renderIrrPrograms();
}

/* Firmware from before concurrency sends only running.zone/secondsLeft, so treat
   the single pair as a one-element list rather than special-casing every reader. */
function runningZones(run) {
  if (!run) return [];
  return (run.zones && run.zones.length) ? run.zones : [{ zone: run.zone, secondsLeft: run.secondsLeft }];
}

function isRunningZone(run, id) {
  return runningZones(run).some((z) => z.zone === id);
}

function maxZones() {
  const n = parseInt(irrigation.maxConcurrentZones, 10);
  return n >= 1 && n <= 5 ? n : 1;
}

/* Everything about the cycle except how many seconds are left: the countdown is
   redrawn on its own, and treating it as a change would rebuild the card on every
   poll, which is exactly what this is here to avoid. */
function irrShape(irr) {
  const run = (irr || {}).running;
  return JSON.stringify([
    !!(irr || {}).enabled, !!(irr || {}).skipOnRain, (irr || {}).maxConcurrentZones,
    (irr || {}).programs, run ? run.programId : null,
    run ? runningZones(run).map((z) => z.zone) : null,
  ]);
}

function runningLines(run) {
  if (!run) {
    return '<div class="irr-running idle"><b>Parado</b><span>' +
      (irrigation.enabled ? "à espera do próximo programa" : "programas desligados") + "</span></div>";
  }
  return runningZones(run).map((z) =>
    '<div class="irr-running"><b>' + esc(zoneName(z.zone)) + "</b>" +
    '<span>a regar · faltam ' + duration(z.secondsLeft) + "</span></div>").join("");
}

/* Only the countdown, never the whole card: the card holds a select and two
   checkboxes, and rebuilding them once a second would shut the dropdown under
   the finger of whoever is using it. */
function refreshIrrRunning() {
  const el = $("irr-running-list");
  if (el) el.innerHTML = runningLines(irrigation.running);
}

function renderIrrStatus() {
  if (!hasModule("irrigation")) {
    $("irr-status").innerHTML = '<div class="card irr-state"><div class="note" style="margin:0">' +
      "O agendador de rega não está disponível nesta versão do firmware. " +
      "As válvulas continuam a abrir e fechar à mão, como qualquer relé.</div></div>";
    return;
  }
  const run = irrigation.running;
  const rain = (config.features || []).find((f) => f.driver === "RAIN");
  const raining = rain ? /rain/i.test(String(rain.state)) : false;
  // A schedule with no clock is the one failure people cannot guess at, so it
  // leads.
  const noClock = !config.clockSynced;
  $("irr-status").innerHTML =
    '<div class="card irr-state">' +
    (noClock
      ? '<div class="note err" style="margin:0 0 10px">Sem hora certa (NTP), os programas não correm. ' +
        "A rega manual continua disponível.</div>"
      : "") +
    '<div id="irr-running-list">' + runningLines(run) + "</div>" +
    '<div class="irr-toggles">' +
    '<label class="f-check"><input type="checkbox" id="irr-enabled"' + (irrigation.enabled ? " checked" : "") +
      "> programas ativos</label>" +
    '<label class="f-check"><input type="checkbox" id="irr-rain"' + (irrigation.skipOnRain ? " checked" : "") +
      "> saltar o ciclo se estiver a chover" +
      (raining ? ' <span class="irr-chip">está a chover</span>' : "") + "</label>" +
    '<label class="f-row irr-max"><span>setores ao mesmo tempo</span>' +
      '<select id="irr-max">' +
      [1, 2, 3, 4, 5].map((n) =>
        '<option value="' + n + '"' + (maxZones() === n ? " selected" : "") + ">" + n + "</option>").join("") +
      "</select></label>" +
    '<span class="irr-hint">Quantos setores a pressão da água alimenta em simultâneo. ' +
      "Com um valor alto demais rega-se tudo mal.</span>" +
    "</div>" +
    (run ? '<div class="btns" style="margin-top:11px"><button class="btn d" id="irr-stop">Parar rega</button></div>' : "") +
    "</div>";
}

function zoneSubtitle(run, id) {
  const z = zones().find((x) => x.id === id);
  if (!z || String(z.state) !== "100") return "fechada";
  const clock = zoneClocks[id];
  if (!clock) return "aberta";
  // Short enough to stay on one line under the dial: that it is open is already
  // said by the stop glyph and by the lit tile, so the line only carries time.
  const cycle = runningZones(run).some((s) => s.zone === id);
  return (cycle ? "a regar · " : "fecha em ") + mmss(clock.left);
}

/* Minutes and seconds: a ring that drains needs the seconds next to it, and
   "9m" for the last nine minutes of a cycle reads as if nothing is happening. */
function mmss(sec) {
  sec = Math.max(0, Math.floor(sec || 0));
  const h = Math.floor(sec / 3600), m = Math.floor((sec % 3600) / 60), s = sec % 60;
  const mm = h ? String(m).padStart(2, "0") : String(m);
  return (h ? h + ":" : "") + mm + ":" + String(s).padStart(2, "0");
}

function renderIrrZones() {
  const run = irrigation.running;
  // The rule depends on the setting, so it is written from it rather than sitting
  // in the markup saying something that may no longer be true.
  const limit = maxZones();
  $("irr-zones-note").textContent = limit === 1
    ? "Só uma zona rega de cada vez — é o que a pressão da água alimenta. Abrir uma fecha "
      + "a que estiver aberta, venha o comando daqui, do botão na parede ou da app."
    : "Regam até " + limit + " zonas ao mesmo tempo. Abrir mais fecha a que estiver aberta "
      + "há mais tempo, venha o comando daqui, do botão na parede ou da app.";
  zones().forEach(readZoneClock);
  $("irr-zones").innerHTML = zones().map((z) => {
    const on = String(z.state) === "100";
    const pin = (z.outputs || []).length ? "OUT " + z.outputs.join(",") : "";
    const btn = String(z.inputs || "") ? " · IN " + z.inputs.join(",") : "";
    return '<div class="tile-wrap"><div class="tile' + (on ? " on" : "") + '">' +
      '<span class="tile-top">' + ICONS.valve + "</span>" +
      "<b>" + esc(z.name) + "</b>" +
      '<button class="zone-dial' + (on ? " on" : "") + '" data-zone="' + esc(z.id) + '"' +
      ' aria-label="' + esc((on ? "Fechar " : "Regar ") + z.name) + '">' +
      '<svg class="zone-ring" viewBox="0 0 72 72" aria-hidden="true">' +
      '<circle class="zr-track" cx="36" cy="36" r="32"></circle>' +
      '<circle class="zr-fill" cx="36" cy="36" r="32" data-zring="' + esc(z.id) + '"' +
      ' stroke-dasharray="' + RING + '" stroke-dashoffset="' + RING + '"></circle></svg>' +
      '<span class="zone-glyph">' + (on ? ICONS.stop : ICONS.play) + "</span></button>" +
      '<span class="tile-sub" data-zsub="' + esc(z.id) + '">' + zoneSubtitle(run, z.id) + "</span>" +
      '<span class="tile-pins">' + esc(pin + btn) + "</span></div></div>";
  }).join("");
  paintZoneClocks();
}

/* 2*pi*r for the ring drawn above. The dash pattern is one full circumference, so
   the offset is how much of it to hide: none left to water means all of it. */
const RING = (2 * Math.PI * 32).toFixed(2);

/* Seconds left and the length the zone was given, as the device reports them. A
   valve is always on a clock while open — the program's minutes inside a cycle,
   its own autoOff otherwise — and the panel counts the seconds down locally so
   the ring moves every second instead of every poll. */
const zoneClocks = {};

/* A state event says a valve opened, not for how long. Until the next read of
   /config the panel assumes the obvious deadline — the program's minutes for a
   zone the cycle just started, the valve's own autoOff for one opened by hand —
   so the ring starts draining on the click and not fifteen seconds later. */
function seedZoneClock(zone, open, run) {
  if (!open) {
    zone.secondsLeft = 0;
    zone.totalSeconds = 0;
    readZoneClock(zone);
    return;
  }
  let total = 0;
  if (run && isRunningZone(run, zone.id)) {
    const prog = (irrigation.programs || []).find((p) => p.id === run.programId);
    const entry = prog && (prog.zones || []).find((z) => z.uniqueId === zone.id);
    if (entry) total = (parseInt(entry.minutes, 10) || 0) * 60;
  }
  if (!total) total = parseInt(zone.autoOff, 10) || 0;
  zone.totalSeconds = total;
  zone.secondsLeft = total;
  readZoneClock(zone);
}

function readZoneClock(z) {
  const total = parseInt(z.totalSeconds, 10) || 0;
  if (String(z.state) !== "100" || !total) {
    delete zoneClocks[z.id];
    return;
  }
  const left = Math.max(0, Math.min(total, parseInt(z.secondsLeft, 10) || 0));
  zoneClocks[z.id] = { left: left, total: total };
}

/* Only the offset and the label, never the tile: a tile rebuilt once a second is
   a button that cannot be pressed while it is being looked at. */
function paintZoneClocks() {
  zones().forEach((z) => {
    const ring = document.querySelector('[data-zring="' + cssEscape(z.id) + '"]');
    const sub = document.querySelector('[data-zsub="' + cssEscape(z.id) + '"]');
    const clock = zoneClocks[z.id];
    if (ring) {
      const fraction = clock ? clock.left / clock.total : 0;
      ring.setAttribute("stroke-dashoffset", (RING * (1 - fraction)).toFixed(2));
    }
    if (sub) sub.textContent = zoneSubtitle(irrigation.running, z.id);
  });
}

function cssEscape(value) {
  return String(value).replace(/["\\]/g, "\\$&");
}

function renderIrrPrograms() {
  const list = irrigation.programs || [];
  if (!hasModule("irrigation")) {
    $("irr-programs").innerHTML = list.length
      ? list.map((prog, i) => '<div class="card irr-prog unsupported"><div class="irr-prog-head"><b>Programa ' +
          (i + 1) + '</b><span class="feature-badge kind-unsupported">INDISPONÍVEL</span></div>' +
          '<div class="note">' + ((prog.zones || []).length && prog.weekdays ? programSummary(prog) : "Sem zonas ou dias.") +
          "</div></div>").join("") +
        '<p class="note" style="margin:10px 2px 0">Não disponível nesta versão do firmware. Os programas ficam ' +
        "guardados no equipamento e voltam a correr numa versão com rega.</p>"
      : '<div class="note">O agendador de rega não está disponível nesta versão do firmware.</div>';
    return;
  }
  $("irr-programs").innerHTML = list.length ? list.map((prog, i) => {
    // A program with no zones or no days is silently dead; say so where the
    // total would be, which is where the eye already goes.
    const warn = !(prog.zones || []).length || !prog.weekdays;
    return '<div class="card irr-prog" data-pi="' + i + '">' +
    '<div class="irr-prog-head">' +
      '<label class="f-check"><input type="checkbox" data-ip="enabled" data-pi="' + i + '"' +
        (prog.enabled ? " checked" : "") + "> Programa " + (i + 1) + "</label>" +
      '<div class="btns irr-prog-actions">' +
      ((prog.zones || []).length
        ? '<button class="btn" data-iprun="' + prog.id + '">Regar agora</button>' : "") +
      '<span class="irr-actions-gap"></span>' +
      '<button class="btn d" data-ipdel="' + i + '">Remover</button></div>' +
    "</div>" +
    '<div class="row2">' +
      '<div class="field"><label>HORA DE INÍCIO</label>' +
      '<input type="time" data-ip="start" data-pi="' + i + '" value="' + hhmm(prog.startMinute) + '"></div>' +
      '<div class="field"><label>DIAS</label><div class="irr-days">' +
      WEEKDAY_LABELS.map((lbl, d) =>
        '<button type="button" class="irr-day' + ((prog.weekdays >> d) & 1 ? " on" : "") +
        '" data-ipday="' + i + ":" + d + '" title="' + WEEKDAY_NAMES[d] + '">' + lbl + "</button>").join("") +
      "</div></div>" +
    "</div>" +
    '<div class="sub">ZONAS E DURAÇÃO</div>' +
    zones().map((z) => {
      const entry = (prog.zones || []).find((x) => x.uniqueId === z.id);
      return '<div class="irr-zline">' +
        '<label class="f-check"><input type="checkbox" data-ipz="' + i + ":" + esc(z.id) + '"' +
          (entry ? " checked" : "") + "> " + esc(z.name) + "</label>" +
        '<input type="number" min="1" max="240" data-ipmin="' + i + ":" + esc(z.id) + '" value="' +
          (entry ? entry.minutes : 10) + '"' + (entry ? "" : " disabled") + '><span>min</span></div>';
    }).join("") +
    '<div class="note' + (warn ? " err" : "") + '">' +
    (!(prog.zones || []).length
      ? "Sem zonas escolhidas — este programa não rega nada."
      : !prog.weekdays
        ? "Sem dias escolhidos — este programa não corre."
        : programSummary(prog)) +
    (prog.enabled ? "" : " Programa desligado.") + "</div>" +
    "</div>";
  }).join("")
    : '<div class="note">Ainda não há programas. Cria um para a rega correr sozinha.</div>';
}

/* Editing a field must not rebuild the list it lives in: innerHTML replaces the
   input being typed into, so the focus is lost and a half-entered time snaps
   back. Only the derived bits are refreshed in place. */
function refreshProgramNote(i) {
  const card = document.querySelector('.irr-prog[data-pi="' + i + '"]');
  if (!card) return;
  const prog = irrigation.programs[i];
  const note = card.querySelector(".note");
  if (!note) return;
  const dead = !(prog.zones || []).length || !prog.weekdays;
  note.className = "note" + (dead ? " err" : "");
  note.textContent =
    (!(prog.zones || []).length
      ? "Sem zonas escolhidas — este programa não rega nada."
      : !prog.weekdays
        ? "Sem dias escolhidos — este programa não corre."
        : programSummary(prog)) +
    (prog.enabled ? "" : " Programa desligado.");
}

function programTotal(prog) {
  return (prog.zones || []).reduce((a, z) => a + (parseInt(z.minutes, 10) || 0), 0);
}

/* How long the cycle actually takes. With zones in parallel the sum of the
   minutes stops being the answer: each zone starts as a slot frees up, so the
   cycle ends with the slot that finishes last. */
function programElapsed(prog, limit) {
  const slots = new Array(Math.max(1, limit)).fill(0);
  (prog.zones || []).forEach((z) => {
    const first = slots.indexOf(Math.min.apply(null, slots));
    slots[first] += parseInt(z.minutes, 10) || 0;
  });
  return Math.max.apply(null, slots);
}

function programSummary(prog) {
  const limit = maxZones();
  const total = programTotal(prog);
  const elapsed = programElapsed(prog, limit);
  return limit === 1 || elapsed === total
    ? "Total " + total + " min, por esta ordem."
    : total + " min de rega em " + elapsed + " min, até " + limit + " setores ao mesmo tempo.";
}

async function saveIrrigation() {
  const body = {
    enabled: $("irr-enabled").checked,
    skipOnRain: $("irr-rain").checked,
    maxConcurrentZones: parseInt($("irr-max").value, 10) || 1,
    programs: irrigation.programs || [],
  };
  const msg = $("irr-msg");
  msg.className = "note";
  msg.textContent = "A guardar…";
  try {
    irrigation = await api("/irrigation", { method: "POST", body: JSON.stringify(body) });
    config.irrigation = irrigation;
    irrDirty = false;
    $("irr-save").disabled = true;
    msg.className = "note ok";
    msg.textContent = "Programas guardados no equipamento.";
    renderIrrStatus();
    renderIrrPrograms();
  } catch (e) {
    if (e.auth) return;
    msg.className = "note err";
    msg.textContent = "O equipamento recusou os programas.";
  }
}

async function runProgramNow(programId) {
  // The equipment runs its own copy of the program, by id. Asking it to run one
  // it has never been told about cannot work — and reloading afterwards used to
  // throw away the unsaved edits, which looked exactly like the program being
  // deleted by the button that was supposed to start it.
  if (irrDirty) { toast("Guarda os programas primeiro", "err"); return; }
  try {
    irrigation = await api("/irrigation-run", { method: "POST", body: JSON.stringify({ programId: programId }) });
    config.irrigation = irrigation;
    renderIrrStatus();
    renderIrrZones();
  } catch (e) { toast("Não foi possível arrancar o programa", "err"); }
}

async function stopIrrigation() {
  try {
    irrigation = await api("/irrigation-stop", { method: "POST" });
    config.irrigation = irrigation;
    // Only the state and the zones change; the programs on screen are untouched,
    // including anything being edited.
    renderIrrStatus();
    renderIrrZones();
  } catch (e) { toast("Não foi possível parar", "err"); }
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

/* ---------------- theme ---------------- */
/* The choice lives in localStorage, not in the device config: it belongs to
   whoever is looking, and writing it to the device would burn flash on a
   preference the next browser would not share. The <head> applies it before
   the first paint; this only handles the toggle. */
const THEME_KEY = "onofre-theme";
const SUN = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round">' +
  '<circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M2 12h2M20 12h2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M19.1 4.9l-1.4 1.4M6.3 17.7l-1.4 1.4"/></svg>';
const MOON = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">' +
  '<path d="M21 12.8A9 9 0 1 1 11.2 3a7 7 0 0 0 9.8 9.8Z"/></svg>';

function currentTheme() {
  return document.documentElement.getAttribute("data-theme") === "light" ? "light" : "dark";
}
function applyTheme(name) {
  document.documentElement.setAttribute("data-theme", name);
  try { localStorage.setItem(THEME_KEY, name); } catch (e) { /* private mode */ }
  const btn = $("theme-btn");
  if (btn) {
    // Show what the click will do, not what is on screen.
    btn.innerHTML = name === "light" ? MOON : SUN;
    btn.title = name === "light" ? "Tema escuro" : "Tema claro";
  }
  drawSpark("d-heap-spark", heapHistory, accent());
}
/* Charts are drawn, not styled, so they have to read the token themselves. */
function accent() {
  return getComputedStyle(document.documentElement).getPropertyValue("--grn").trim() || "#97d700";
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
/* The save button lives in the header and starts disabled, so both of these
   have to drive it — otherwise there is nothing to press. */
function markDirty() {
  dirty = true;
  $("dirty").classList.remove("hide");
  $("save-btn").disabled = false;
}
function clearDirty() {
  dirty = false;
  $("dirty").classList.add("hide");
  $("save-btn").disabled = true;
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
function unsupportedCard(f, n) {
  return '<div class="card feature-card unsupported" id="fc-' + esc(f.id) + '">' +
    '<div class="feature-card-head"><span class="feature-index">FUNÇÃO ' + n + '</span>' +
    '<div class="feature-badges"><span class="feature-badge kind-unsupported">INDISPONÍVEL</span>' +
    '<span class="feature-badge kind-driver">' + esc(unsupportedDriverLabel(f)) + '</span></div></div>' +
    '<div class="field"><label>NOME</label><input value="' + esc(f.name || f.id || "") + '" disabled></div>' +
    '<p class="note" style="margin:0 2px 10px">Não disponível nesta versão do firmware.</p>' +
    '<div class="feature-card-actions"><button class="btn d" data-del="' + esc(f.id) + '">Remover função</button></div></div>';
}

async function load() {
  try {
    config = adopt(await readConfig());
  } catch (e) {
    // A stalled reply (timeout) is the same shortage seen from the other side.
    const lowMemory = e && (e.status === 507 || e.timeout);
    toast(lowMemory
      ? "O equipamento está sem memória para mostrar a configuração. Tenta de novo daqui a pouco."
      : "Não foi possível ler a configuração", "err");
    // Leave the skeleton for a card that says so and can try again.
    $("ov-actuators").innerHTML = '<div class="card"><p class="note err">' +
      (lowMemory ? "O equipamento está sem memória para mostrar a configuração." : "Não foi possível ler a configuração.") +
      '</p><div class="btns"><button class="btn p" id="ov-retry">Tentar de novo</button></div></div>';
    $("ov-sensors").innerHTML = "";
    $("ov-retry").onclick = () => { window.location.reload(); };
    return;
  }
  removed = [];
  renderHeader();
  renderOverview();
  renderPinout();
  renderFeatures();
  renderDiag();
  fillSystem();
  fillNewFeatureForm();
  renderIrrigationTab();
  wireFeatureEvents();
  ledWizardMaybe();
}

function renderHeader() {
  $("h-name").textContent = config.nodeId || "—";
  $("h-chip").textContent = config.chipId || "";
  // `mcu` is the update folder name (a C3 reports "ESP32"); the real chip is in backupVariant.
  $("h-mcu").textContent = config.backupVariant || config.mcu || "";
  $("h-fw").textContent = config.firmware || "—";
  const w = $("h-wifi");
  w.className = "pill " + rssiClass(config.signal);
  w.innerHTML = "WiFi <b>" + esc(rssiText(config.signal)) + "</b>";
  setMqttPill(config.mqttConnected);
  $("h-up").innerHTML = "ligado há <b>" + duration(config.uptime) + "</b>";
}
function setFirmwareHeaderState(state, latest) {
  const badge = $("h-fw-link");
  const latestLabel = $("h-fw-latest");
  badge.classList.remove("available", "error");
  badge.disabled = true;
  latestLabel.textContent = "";
  if (state === "available") {
    badge.classList.add("available");
    badge.disabled = false;
    latestLabel.textContent = latest;
    badge.title = "Atualização " + latest + " disponível — abrir Firmware";
    badge.setAttribute("aria-label", "Atualização de firmware " + latest + " disponível. Abrir Firmware");
  } else if (state === "error") {
    badge.classList.add("error");
    badge.title = "Não foi possível verificar atualizações";
    badge.setAttribute("aria-label", "Não foi possível verificar atualizações");
  } else {
    badge.title = "Firmware instalado";
    badge.setAttribute("aria-label", "Firmware instalado " + (config.firmware || "desconhecido"));
  }
}
function setStatusBadge(el, state, text) {
  if (!el) return;
  el.className = "status-badge health-badge " + state;
  el.textContent = text;
}
function setMqttPill(on) {
  const configured = Boolean((config.mqttIpDns || "").trim());
  const state = !configured ? "off" : on ? "ok" : "bad";
  const text = !configured ? "desativado" : on ? "ligado" : "sem ligação";
  const m = $("h-mqtt");
  m.className = "pill " + state;
  m.innerHTML = "MQTT <b>" + text + "</b>";
  setStatusBadge($("d-mqtt"), state, text);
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

function setToggleTileState(tile, on) {
  tile.classList.toggle("on", on);
  tile.setAttribute("aria-pressed", String(on));
  const action = tileAction(on);
  const subtitle = tile.querySelector(".tile-sub");
  if (subtitle) subtitle.textContent = action;
  const name = tile.querySelector("b");
  tile.setAttribute("aria-label", action + (name ? " " + name.textContent : " acessório"));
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

/* Jump from a tile straight to that feature's settings, highlighted so it is
   obvious which of a long list was meant. */
function openFeatureConfig(id) {
  document.querySelector('[data-view="features"]').click();
  const idx = (config.features || []).findIndex((f) => f.id === id);
  if (idx < 0) return;
  const card = document.querySelector('[data-fi="' + idx + '"]');
  if (!card) return;
  card.scrollIntoView({ behavior: "smooth", block: "center" });
  card.classList.add("flash");
  setTimeout(() => card.classList.remove("flash"), 1600);
  const name = card.querySelector('[data-f="name"]');
  if (name) name.focus();
}

function renderOverview() {
  const feats = config.features || [];
  const acts = feats.filter(isDashboardAccessory);
  const sens = feats.filter((f) => !isActuator(f));

  // Tiles rather than full-width rows: an accessory is a small thing and reads
  // better as a grid, the way a phone's home app lays them out. Each tile is
  // wrapped because the cog cannot live inside the button that toggles it.
  $("ov-actuators").innerHTML = (acts.length || config.ledStrip || config.boiler) ? '<div class="tiles">' + acts.map((f) => {
    const state = parseInt(f.state, 10) || 0;
    const pins = (f.outputs || []).length ? "OUT " + f.outputs.join(",") : "";
    const ins = (f.inputs || []).length ? "IN " + f.inputs.join(",") : "";
    const meta = '<span class="tile-pins">' + esc([pins, ins].filter(Boolean).join(" · ")) + "</span>";
    const cog = '<button type="button" class="cog" data-config="' + esc(f.id) +
      '" title="Configurar" aria-label="Configurar ' + esc(f.name) + '">' + COG + "</button>";
    // Firmware state for a cover is how CLOSED it is (OFF_OPEN=0, ON_CLOSE=100);
    // the panel speaks in "% open", so convert here and on the way back.
    const openPct = isCover(f) ? 100 - state : state;
    const body = isCover(f)
      ? '<div class="tile cover' + (openPct > 0 ? " on" : "") + '">' +
        '<span class="tile-top">' + tileIcon(f) + "</span>" +
        "<b>" + esc(f.name) + "</b>" +
        '<span class="tile-sub">' + openPct + "% aberto</span>" +
        '<input type="range" min="0" max="100" value="' + openPct + '" data-cover="' + esc(f.id) + '">' +
        meta + "</div>"
      // The tile itself is the switch, so the whole surface is the target.
      : '<button type="button" class="tile tap' + (state > 0 ? " on" : "") + '" data-toggle="' +
        esc(f.id) + '" aria-pressed="' + (state > 0 ? "true" : "false") +
        '" aria-label="' + tileAction(state > 0) + " " + esc(f.name) + '">' +
        '<span class="tile-top">' + tileIcon(f) + "</span>" +
        "<b>" + esc(f.name) + "</b>" +
        '<span class="tile-sub">' + tileAction(state > 0) + "</span>" +
        meta + "</button>";
    return '<div class="tile-wrap">' + body + cog + "</div>";
  }).join("") + ledTile() + (typeof boilerTile === "function" ? boilerTile() : "") + "</div>" : '<div class="note">Sem acessórios configurados.</div>';

  ledSync();
  if (typeof boilerSync === "function") boilerSync();
  if (typeof thermostatSync === "function") thermostatSync();

  $("ov-sensors-title").classList.toggle("hide", !sens.length);
  $("ov-sensors").innerHTML = sens.map((f) => isEnergy(f) ? energyCard(f) :
    isClimate(f) ? climateCard(f, true) :
      // A reading with a unit gets the same room as a climate card; a door or a
      // motion sensor is one word and stays narrow.
      '<div class="card' + (MEASURE_DRIVERS.indexOf(f.driver) >= 0 ? " wide" : "") +
      '"><h4>' + esc(f.name) + '</h4><div class="fval" id="sv-' + esc(f.id) + '">' +
      esc(sensorText(f.state, f.driver)) + "</div></div>").join("");
}


/* ---------------- LED strip (WLED Full Edition: Palettes, 3-Colors, Geometry, Presets, Nightlight, Peek) ---------------- */
const LED_EFFECTS = [
  ["Static", "Fixo"], ["Blink", "Piscar"], ["Breathe", "Respirar"], ["Rainbow", "Arco-íris"],
  ["Color Wipe", "Varrimento"], ["Chase", "Perseguição"], ["Scan", "Scanner"],
  ["Twinkle", "Cintilar"], ["Fire", "Fogo"], ["Meteor", "Meteoro"],
  ["Strobe", "Estroboscópio"], ["Color Cycle", "Ciclo de cor"], ["Theater Rainbow", "Teatro arco-íris"],
  ["Running Lights", "Luzes em movimento"], ["Sparkle", "Faíscas"], ["Plasma", "Plasma"],
  ["Confetti", "Confetti"], ["Lightning", "Relâmpago"], ["Candle", "Vela"], ["Police", "Polícia"],
  ["Heartbeat", "Batimento"], ["Juggle", "Malabarismo"], ["Gradient", "Gradiente"], ["Noise", "Nuvens"],
  ["Sinelon", "Sinelon"], ["Bouncing Balls", "Bolas Saltitantes"], ["Fireworks", "Fogo de Artifício"],
  ["Pacifica", "Pacifica"], ["Colorwaves", "Ondas de Cor"], ["TwinkleFox", "TwinkleFox"], ["TwinkleCat", "TwinkleCat"],
];
// Music-reactive effects: only boards with a microphone (/ledstate carries "audio") list them.
const LED_AUDIO_EFFECTS = [
  ["VU Bar", "VU (volume)"], ["Beat Pulse", "Pulso ao ritmo"], ["Spectrum", "Espetro (graves, médios, agudos)"],
  ["Sound Sparkle", "Faíscas ao som"], ["Sound Wave", "Onda ao som"],
];
// Built-in palette gradients come from the firmware (/ledstate?pal=1, once), which holds the
// same stops: boards without a strip do not carry them in this script.
const LED_PALETTE_GRADIENTS = [];
const LED_CUSTOM_START = 42;
const LED_CUSTOM_COUNT = 4;
const LED_DYN_START = 46;
const LED_ICON = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round">' +
  '<rect x="2" y="8.5" width="20" height="7" rx="3.5"/><circle cx="7" cy="12" r=".9" fill="currentColor"/>' +
  '<circle cx="12" cy="12" r=".9" fill="currentColor"/><circle cx="17" cy="12" r=".9" fill="currentColor"/></svg>';
let ledState = null, ledBusy = 0, ledTimer = null, ledSyncTimer = null, ledOn = false, ledSeg = -1, ledSig = "", ledPeekRaf = 0, ledHwEdit = 0;
const LED_NON_COLOR_FX = ["Rainbow", "Fire", "Color Cycle", "Theater Rainbow", "Plasma", "Confetti", "Police", "Juggle", "Bouncing Balls", "Fireworks", "Pacifica", "Colorwaves"];
const ledHex = (c) => "#" + [c.r, c.g, c.b].map((x) => (x | 0).toString(16).padStart(2, "0")).join("");
const ledRgb = (h) => ({ r: parseInt(h.substr(1, 2), 16), g: parseInt(h.substr(3, 2), 16), b: parseInt(h.substr(5, 2), 16) });
function ledTarget() {
  return ledState && ledState.segs && ledSeg >= 0 && ledSeg < ledState.segs.length ? ledSeg : -1;
}
function ledView() {
  const t = ledTarget(), s = ledState, g = s.segs[t >= 0 ? t : 0];
  return {
    color: g.color, color2: g.color2 || { r: 0, g: 0, b: 0 }, color3: g.color3 || { r: 255, g: 255, b: 255 },
    brightness: t >= 0 ? g.brightness : s.brightness, effect: g.effect,
    palette: g.paletteId || 0, reverse: !!g.reverse, mirror: !!g.mirror,
    grouping: g.grouping || 1, spacing: g.spacing || 0, offset: g.offset || 0,
    speed: g.speed, intensity: g.intensity, on: t >= 0 ? g.on : s.on
  };
}
function ledUpdatePalettePreview(palIdx, col, col2, col3) {
  const bar = $("led-pal-preview");
  if (!bar) return;
  const idx = +palIdx;
  if (idx === 0) {
    bar.style.background = col ? ledHex(col) : "#ffa03c";
  } else if (idx >= LED_DYN_START) {
    const h1 = col ? ledHex(col) : "#ffa03c", h2 = col2 ? ledHex(col2) : "#000000", h3 = col3 ? ledHex(col3) : "#ffffff";
    const di = idx - LED_DYN_START;
    if (di === 0) bar.style.background = "linear-gradient(90deg," + h1 + " 0%," + h2 + " 50%," + h1 + " 100%)";
    else if (di === 1) bar.style.background = "linear-gradient(90deg," + h1 + " 0%," + h2 + " 33%," + h3 + " 66%," + h1 + " 100%)";
    else bar.style.background = "linear-gradient(90deg," + h1 + " 0%,#22160a 50%," + h1 + " 100%)";
  } else {
    const grad = LED_PALETTE_GRADIENTS[idx];
    bar.style.background = grad ? "linear-gradient(90deg, " + grad + ")" : "#ffa03c";
  }
}
const LED_PAL_CACHE = {};
function ledParseStops(idx) {
  if (LED_PAL_CACHE[idx]) return LED_PAL_CACHE[idx];
  const raw = LED_PALETTE_GRADIENTS[idx] || "";
  const out = [];
  raw.split(",").forEach((part) => {
    const m = part.trim().match(/#([0-9a-f]{6})s+(d+)%/i);
    if (m) {
      const n = parseInt(m[1], 16);
      out.push({ t: parseInt(m[2], 10) / 100, r: (n >> 16) & 255, g: (n >> 8) & 255, b: n & 255 });
    }
  });
  out.sort((a, b) => a.t - b.t);
  LED_PAL_CACHE[idx] = out;
  return out;
}
function ledBlend(a, b, t) {
  const k = t < 0 ? 0 : t > 1 ? 1 : t;
  return { r: a.r + (b.r - a.r) * k, g: a.g + (b.g - a.g) * k, b: a.b + (b.b - a.b) * k };
}
function ledScale(c, f) {
  const k = f < 0 ? 0 : f > 1 ? 1 : f;
  return { r: c.r * k, g: c.g * k, b: c.b * k };
}
function ledAddSat(a, b) {
  return { r: Math.min(255, a.r + b.r), g: Math.min(255, a.g + b.g), b: Math.min(255, a.b + b.b) };
}
function ledHsv(h, s, v) {
  const hh = h - Math.floor(h), i = Math.floor(hh * 6), f = hh * 6 - i;
  const p = v * (1 - s), q = v * (1 - f * s), t = v * (1 - (1 - f) * s);
  let r = 0, g = 0, b = 0;
  switch (i % 6) {
    case 0: r = v; g = t; b = p; break; case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break; case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break; default: r = v; g = p; b = q; break;
  }
  return { r: r * 255, g: g * 255, b: b * 255 };
}
function ledHash(n) {
  let x = ((n << 13) ^ n) | 0;
  x = (Math.imul(x, Math.imul(x, 15731) + 789221) + 1376312589) | 0;
  return (x & 0x7fffffff) / 2147483648;
}
function ledPalSample(palIdx, t, c1, c2, c3) {
  if (!palIdx || palIdx <= 0) return c1;
  let w = t - Math.floor(t);
  if (w < 0) w += 1;
  if (palIdx >= LED_DYN_START) {
    const di = palIdx - LED_DYN_START;
    if (di === 0) return w < 0.5 ? ledBlend(c1, c2, w * 2) : ledBlend(c2, c1, (w - 0.5) * 2);
    if (di === 1) {
      if (w < 0.3333) return ledBlend(c1, c2, w * 3);
      if (w < 0.6666) return ledBlend(c2, c3, (w - 0.3333) * 3);
      return ledBlend(c3, c1, (w - 0.6666) * 3);
    }
    const dim = ledScale(c1, 0.18);
    return w < 0.5 ? ledBlend(c1, dim, w * 2) : ledBlend(dim, c1, (w - 0.5) * 2);
  }
  const st = ledParseStops(palIdx);
  if (!st.length) return c1;
  if (w <= st[0].t || st.length === 1) return st[0];
  if (w >= st[st.length - 1].t) return st[st.length - 1];
  for (let i = 0; i < st.length - 1; i++) {
    if (w >= st[i].t && w <= st[i + 1].t) {
      return ledBlend(st[i], st[i + 1], (w - st[i].t) / Math.max(0.001, st[i + 1].t - st[i].t));
    }
  }
  return st[st.length - 1];
}
function ledPeekTick(now) {
  const cv = $("led-peek");
  if (!cv) { ledPeekRaf = 0; return; }
  const ctx = cv.getContext("2d");
  const w = cv.width, h = cv.height;
  ctx.fillStyle = "#0b0e14";
  ctx.fillRect(0, 0, w, h);
  if (ledState && ledState.on) {
    const v = ledView();
    if (v.on) {
      const physN = Math.min(60, Math.max(12, ledState.leds || 30));
      const cell = w / physN;
      const rate = 0.1 + ((v.speed || 0) / 255) * 3.9;
      const ph = (now / 1000) * rate;
      const fr = ph - Math.floor(ph);
      const bri = Math.max(0.15, (v.brightness || 255) / 255);
      const grp = Math.max(1, v.grouping || 1), spc = Math.max(0, v.spacing || 0), str = grp + spc;
      const vn = Math.max(1, Math.ceil(physN / str));
      const c1 = v.color || { r: 255, g: 160, b: 60 }, c2 = v.color2 || { r: 0, g: 0, b: 0 }, c3 = v.color3 || { r: 255, g: 255, b: 255 };
      const pal = v.palette || 0, fx = v.effect || "Static", inten = v.intensity ?? 128;
      const pc = (t) => ledPalSample(pal, t, c1, c2, c3);
      const vpx = new Array(vn);
      for (let i = 0; i < vn; i++) {
        const u = vn > 1 ? i / (vn - 1) : 0;
        let col = c1;
        if (fx === "Static") {
          col = pal === 0 ? c1 : pc(u);
        } else if (fx === "Blink") {
          col = fr < 0.5 ? pc(u) : c2;
        } else if (fx === "Breathe") {
          col = ledBlend(c2, pc(ph * 0.15 + i / (vn * 2)), (Math.sin(ph * 6.283) + 1) * 0.5);
        } else if (fx === "Rainbow") {
          const t = (i / vn) * (1 + Math.floor(inten / 64)) + fr;
          col = pal === 0 ? ledHsv(t, 1, 1) : pc(t);
        } else if (fx === "Color Wipe") {
          const p = fr * 2, lit = Math.round((p < 1 ? p : 2 - p) * vn);
          col = i < lit ? pc(i / vn) : c2;
        } else if (fx === "Chase") {
          const gap = Math.max(2, 6 - Math.floor(inten / 52)), off = Math.floor(ph * 8);
          col = (i + off) % gap === 0 ? pc(i / vn + fr * 0.5) : c2;
        } else if (fx === "Scan") {
          const t = ((ph * 0.5) % 1) * 2, p = t < 1 ? t : 2 - t, sz = 1 + (inten / 255) * (vn / 6 + 2);
          col = ledBlend(c2, pc(p), 1 - Math.abs(i - p * (vn - 1)) / sz);
        } else if (fx === "Twinkle" || fx === "TwinkleFox" || fx === "TwinkleCat") {
          const dens = fx === "Twinkle" ? (0.2 + 0.6 * (inten / 255)) : (0.22 + 0.72 * (inten / 255));
          const hk = ledHash(i * 131 + 29);
          if (hk > dens) col = c2;
          else {
            const fq = 0.55 + ledHash(i * 47 + 11) * 1.1, po = ledHash(i * 71 + 23);
            const tu = (ph * fq + po) % 1;
            const amp = fx === "TwinkleCat"
              ? (tu < 0.12 ? tu / 0.12 : Math.pow(1 - (tu - 0.12) / 0.88, 2.4))
              : Math.max(0, Math.pow(Math.sin(6.283 * tu), 3));
            const base = pal === 0 ? c1 : pc((fx === "TwinkleCat" ? fr * 0.35 : 0) + ledHash(i * 19 + 5));
            col = ledBlend(c2, base, amp);
          }
        } else if (fx === "Fire") {
          const fl = 0.4 + 0.6 * Math.abs(Math.sin(ph * 5.3 + i * 0.7)) * Math.max(0.15, 1 - u * 0.85);
          const hn = Math.min(1, fl * (0.6 + 0.4 * (inten / 255)));
          col = pal === 0 ? { r: Math.min(255, hn * 380), g: Math.max(0, (hn - 0.35) * 320), b: Math.max(0, (hn - 0.75) * 400) } : ledScale(pc(hn), hn * 1.35);
        } else if (fx === "Meteor") {
          const head = (ph * 4) % (vn + 6), dist = head - i;
          const tail = dist >= 0 && dist < 8 ? Math.pow(1 - dist / 8, 1.8) : 0;
          col = ledScale(pc(i / vn), tail);
        } else if (fx === "Strobe") {
          col = (ph * 4) % 1 < (0.05 + 0.3 * (inten / 255)) ? pc(ph * 0.5) : c2;
        } else if (fx === "Color Cycle") {
          col = pal === 0 ? ledHsv(fr, 1, 1) : pc(fr);
        } else if (fx === "Theater Rainbow") {
          const off = Math.floor(ph * 6), t = fr + i / vn;
          col = (i + off) % 3 === 0 ? (pal === 0 ? ledHsv(t, 1, 1) : pc(t)) : c2;
        } else if (fx === "Running Lights") {
          const wv = 1 + Math.floor(inten / 64);
          col = ledBlend(c2, pc(i / vn + fr * 0.3), (Math.sin(6.283 * ((wv * i) / vn - ph)) + 1) * 0.5);
        } else if (fx === "Sparkle") {
          const sp = ((Math.floor(ph * 18) * 37 + i * 17) % 19) === 0 ? 1 : 0;
          col = ledBlend(ledScale(pc(i / vn), 0.22), c3, sp);
        } else if (fx === "Plasma") {
          const t = ph * 6.283, spr = 0.15 + 0.35 * (inten / 255);
          const pv = (Math.sin(i * 0.15 + t) + Math.sin(i * 0.07 - t * 1.3) + Math.sin(i * 0.11 + t * 0.7)) / 3;
          col = pal === 0 ? ledHsv(0.6 + pv * spr, 1, 1) : pc(0.5 + pv * spr * 1.6 + fr * 0.25);
        } else if (fx === "Confetti" || fx === "Fireworks") {
          const tick = Math.floor(ph * 8), h1 = ledHash(i * 31 + tick * 97);
          const on = h1 > (0.78 - 0.3 * (inten / 255));
          col = on ? (pal === 0 ? ledHsv(ledHash(i + tick * 13), 1, 1) : pc(ledHash(i + tick * 13))) : c2;
        } else if (fx === "Lightning") {
          const tick = Math.floor(ph * 10), trig = ledHash(tick * 13) > 0.86;
          col = trig && i > vn * 0.2 && i < vn * 0.75 ? pc(0.85) : c2;
        } else if (fx === "Candle") {
          const fl = 0.65 + 0.35 * Math.sin(ph * 9 + i * 0.9) * Math.cos(ph * 4.3);
          col = ledScale(pc(0.5 + (i / vn) * 0.3), fl);
        } else if (fx === "Police") {
          const f = (ph * 2) % 1, left = f < 0.5, on = ((f * 6) % 1) < 0.6, lh = i < vn / 2;
          col = on && lh === left ? (left ? { r: 255, g: 0, b: 0 } : { r: 0, g: 0, b: 255 }) : { r: 0, g: 0, b: 0 };
        } else if (fx === "Heartbeat") {
          const f = (ph * 0.5) % 1, a = (f - 0.12) / 0.05, b = (f - 0.32) / 0.06;
          col = ledBlend(c2, pc(i / vn), Math.min(1, Math.exp(-a * a) + 0.6 * Math.exp(-b * b)));
        } else if (fx === "Juggle") {
          col = { r: 0, g: 0, b: 0 };
          const dots = 3 + Math.floor(inten / 64);
          for (let k = 0; k < dots; k++) {
            const pos = Math.round(((Math.sin(6.283 * ph * (0.35 + 0.21 * k) + k * 1.3) + 1) * 0.5) * (vn - 1));
            if (pos === i) col = ledAddSat(col, pal === 0 ? ledHsv(k / dots, 1, 1) : pc(k / dots));
          }
        } else if (fx === "Gradient") {
          const wv = 0.5 - 0.5 * Math.cos(6.283 * (i / vn + fr));
          col = pal === 0 ? ledBlend(c1, ledScale(c1, 0.25), wv) : pc(wv);
        } else if (fx === "Noise") {
          const nv = 0.5 + 0.5 * Math.sin(i * (0.15 + 0.25 * (inten / 255)) + ph * 3) * Math.cos(i * 0.13 - ph * 1.7);
          col = pal === 0 ? ledScale(c1, nv) : pc(nv);
        } else if (fx === "Sinelon") {
          const pos = ((Math.sin(ph * 3.1416) + 1) * 0.5) * (vn - 1);
          const d = Math.abs(i - pos);
          col = d < 3 ? ledScale(pc(fr), Math.max(0, 1 - d / 3)) : c2;
        } else if (fx === "Bouncing Balls") {
          col = c2;
          const balls = 1 + Math.floor((inten / 255) * 4);
          for (let b = 0; b < balls; b++) {
            const bf = (ph * (0.65 + 0.14 * b) + b * 0.27) % 1, bu = 1 - Math.abs(2 * bf - 1);
            const idx = Math.round((1 - (1 - bu) * (1 - bu)) * (vn - 1));
            if (idx === i) col = ledAddSat(col, pal === 0 ? ledHsv(b / balls, 1, 1) : pc(balls > 1 ? b / (balls - 1) : 0));
          }
        } else if (fx === "Pacifica") {
          const t = ph * 1.4, sf = 0.6 + (inten / 255) * 1.2;
          const crest = Math.pow(((Math.sin(i * 0.18 + t * 1.1) + 1) * 0.225) + ((Math.sin(i * 0.29 - t * 0.85 * sf) + 1) * 0.175) + ((Math.sin(i * 0.43 + t * 1.7) + 1) * 0.1), 1.5);
          col = pal === 0 ? ledBlend({ r: 2, g: 16, b: 48 }, { r: 165, g: 245, b: 255 }, crest) : pc(crest);
        } else if (fx === "Colorwaves") {
          const wv = 1.5 + (inten / 255) * 3.5;
          const t = 0.5 + 0.32 * Math.sin(u * 6.283 * wv + ph * 2.2) + 0.18 * Math.sin(u * 6.283 * wv * 0.6 - ph * 1.3) + fr;
          col = pal === 0 ? ledHsv(t, 0.9, 1) : pc(t);
        } else {
          col = pal === 0 ? c1 : pc(u);
        }
        vpx[i] = col;
      }
      if (v.mirror && vn > 1) {
        const half = Math.floor((vn + 1) / 2);
        for (let i = 0; i < half; i++) vpx[vn - 1 - i] = vpx[i];
      }
      if (v.reverse && vn > 1) vpx.reverse();
      const ppx = new Array(physN);
      for (let i = 0; i < physN; i++) {
        const vi = Math.floor(i / str), pg = i % str;
        ppx[i] = pg < grp && vi < vn ? vpx[vi] : c2;
      }
      let off = ((v.offset || 0) % physN + physN) % physN;
      for (let i = 0; i < physN; i++) {
        const src = ppx[(i - off + physN) % physN];
        ctx.fillStyle = "rgb(" + Math.round(src.r * bri) + "," + Math.round(src.g * bri) + "," + Math.round(src.b * bri) + ")";
        ctx.beginPath();
        ctx.arc((i + 0.5) * cell, h / 2, Math.max(2, cell * 0.36), 0, Math.PI * 2);
        ctx.fill();
      }
    }
  }
  ledPeekRaf = requestAnimationFrame(ledPeekTick);
}
function ledTile() {
  const led = config.ledStrip;
  if (!led) return "";
  const on = ledState ? !!ledState.on : false;
  ledOn = on;
  const col = on && ledState ? ' style="color:' + ledHex(ledState.color) + '"' : "";
  return '<div class="tile-wrap"><button type="button" class="tile tap' + (on ? " on" : "") +
    '" data-led-toggle="1" aria-pressed="' + on + '" aria-label="' + tileAction(on) + " " + esc(led.name) + '">' +
    '<span class="tile-top"' + col + ">" + LED_ICON + "</span><b>" + esc(led.name) + "</b>" +
    '<span class="tile-sub">' + tileAction(on) + "</span>" +
    '<span class="tile-pins">GPIO' + esc(led.pin) + " · " + esc(led.leds) + " LEDs</span></button>" +
    '<button type="button" class="cog" data-led-cog="1" title="Configurar" aria-label="Configurar ' +
    esc(led.name) + '">' + COG + "</button></div>";
}
function ledSync() {
  if (!config.ledStrip) { ledCloseModal(); ledState = null; return; }
  if (!ledState) ledGet();
}
function ledTileUpdate() {
  const t = document.querySelector("[data-led-toggle]");
  if (!t) return;
  setToggleTileState(t, ledOn);
  const top = t.querySelector(".tile-top");
  if (top) top.style.color = ledOn && ledState ? ledHex(ledState.color) : "";
  const meta = t.querySelector(".tile-pins");
  if (meta && ledState) meta.textContent = "GPIO" + ledState.pin + " · " + ledState.leds + " LEDs";
}
function ledPower(on) {
  ledOn = on;
  if (ledState) ledState.on = on;
  ledTileUpdate();
}
function ledFill(s) {
  if (!$("led-modal") || !s.segs) return;
  if (ledSeg >= s.segs.length) ledSeg = -1;
  const sig = s.segs.map((g) => g.start + "-" + g.stop).join(",") + "|" + s.leds + "|" + ledSeg;
  if (sig !== ledSig || !$("led-segs").children.length) {
    ledSig = sig;
    $("led-seg").innerHTML = '<option value="-1">Todos os segmentos</option>' +
      s.segs.map((g, i) => '<option value="' + i + '">Segmento ' + (i + 1) + " (" + g.start + "–" + g.stop + ")</option>").join("");
    $("led-seg").value = ledSeg;
    $("led-segs").innerHTML = s.segs.map((g, i) =>
      '<div class="led-segrow"><b>' + (i + 1) + "</b>" +
      '<input type="number" min="0" max="' + (s.leds - 1) + '" data-led-seg="' + i + '" data-f="start" value="' + g.start + '">' +
      '<input type="number" min="0" max="' + (s.leds - 1) + '" data-led-seg="' + i + '" data-f="stop" value="' + g.stop + '">' +
      (s.segs.length > 1 ? '<button type="button" class="modal-x" data-led-segdel="' + i + '" aria-label="Remover segmento ' + (i + 1) + '">×</button>' : "<span></span>") +
      "</div>").join("");
  }
  ledHw(s);
  const v = ledView();
  $("led-co").value = ledHex(v.color);
  if ($("led-c2")) $("led-c2").value = ledHex(v.color2);
  if ($("led-c3")) $("led-c3").value = ledHex(v.color3);
  $("led-br").value = v.brightness; $("led-bv").textContent = v.brightness;
  if (s.audio && !$("led-fx").querySelector('option[value="VU Bar"]'))
    $("led-fx").insertAdjacentHTML("beforeend", LED_AUDIO_EFFECTS.map((e) => '<option value="' + e[0] + '">' + e[1] + "</option>").join(""));
  $("led-fx").value = v.effect;
  $("led-audio-box").classList.toggle("hide", !s.audio);
  if (s.audio) {
    const a = s.audio;
    if ($("led-mic") && document.activeElement !== $("led-mic")) $("led-mic").checked = !!a.on;
    if ($("led-mg") && document.activeElement !== $("led-mg")) $("led-mg").value = a.gain;
    $("led-mgv").textContent = a.gain;
    $("led-audio-info").textContent = !a.on ? "Microfone desligado."
      : !a.running ? "O microfone só arranca quando um efeito sonoro está ativo (GPIO" + a.pin + ")."
      : "GPIO" + a.pin + " · " + a.rate + " Hz · base " + a.dc + " · ruído " + a.noise + " · sinal " + a.rms + " · nível " + a.level + "%";
  }
  if (s.customPalettes && Array.isArray(s.customPalettes)) {
    s.customPalettes.forEach((stops, slot) => {
      if (Array.isArray(stops) && stops.length >= 2) {
        LED_PALETTE_GRADIENTS[LED_CUSTOM_START + slot] = stops
          .map((st) => ledHex(st) + " " + Math.round(((st.pos || 0) / 255) * 100) + "%")
          .join(", ");
        delete LED_PAL_CACHE[LED_CUSTOM_START + slot];
      }
    });
  }
  if ($("led-pal")) {
    $("led-pal").value = v.palette;
    ledUpdatePalettePreview(v.palette, v.color, v.color2, v.color3);
  }
  if ($("led-pr") && s.presets) {
    $("led-pr").innerHTML = '<option value="0">Nenhum</option>' +
      s.presets.map((p) => '<option value="' + p.slot + '">' + p.slot + ": " + esc(p.name) + (p.occ ? "" : " (vazio)") + "</option>").join("");
    $("led-pr").value = s.preset || 0;
  }
  if ($("led-bp") && s.presets) {
    $("led-bp").innerHTML = '<option value="0">Último estado</option>' +
      s.presets.map((p) => '<option value="' + p.slot + '">Preset ' + p.slot + ": " + esc(p.name) + "</option>").join("");
    $("led-bp").value = s.bootPreset || 0;
  }
  if ($("led-pat") && s.patterns) {
    const curOpts = $("led-pat").options.length;
    if (curOpts !== s.patterns.length + 1) {
      $("led-pat").innerHTML = '<option value="Nenhum">Nenhum (Manual)</option>' +
        s.patterns.map((p) => '<option value="' + esc(p) + '">' + esc(p) + "</option>").join("");
    }
    $("led-pat").value = s.pattern || "Nenhum";
  }
  if ($("led-rev")) $("led-rev").checked = v.reverse;
  if ($("led-mir")) $("led-mir").checked = v.mirror;
  if ($("led-grp") && document.activeElement !== $("led-grp")) $("led-grp").value = v.grouping;
  if ($("led-spc") && document.activeElement !== $("led-spc")) $("led-spc").value = v.spacing;
  if ($("led-off") && document.activeElement !== $("led-off")) $("led-off").value = v.offset;
  if ($("led-nlmin") && s.nightlight && document.activeElement !== $("led-nlmin")) $("led-nlmin").value = s.nightlight.min || 15;
  if ($("led-nlbtn") && s.nightlight) {
    $("led-nlbtn").textContent = s.nightlight.on
      ? "Parar (" + Math.ceil((s.nightlight.remSec || 0) / 60) + "m)"
      : "Ativar Temporizador";
  }
  $("led-sp").value = v.speed; $("led-it").value = v.intensity;
  if (document.activeElement !== $("led-nl")) $("led-nl").value = s.leds;
  if (document.activeElement !== $("led-tr")) $("led-tr").value = s.transition;
  if (document.activeElement !== $("led-lm")) $("led-lm").value = s.limit ? (s.limit / 1000).toString() : "";
  if (document.activeElement !== $("led-lp")) $("led-lp").value = s.maPerLed;
  $("led-ord").value = s.colorOrder; $("led-gm").value = s.gamma;
  ["cr", "cg", "cb"].forEach((k, i) => {
    if (document.activeElement !== $("led-" + k)) $("led-" + k).value = s.cal[i];
    $("led-" + k + "v").textContent = s.cal[i] + "%";
  });
  const amps = (s.ma / 1000).toFixed(2).replace(".", ",");
  $("led-ma").textContent = "Consumo estimado agora: " + amps + " A" +
    (s.limit ? " (limite " + (s.limit / 1000).toString().replace(".", ",") + " A" + (s.limited ? " — a reduzir o brilho para o respeitar" : "") + ")" : " (sem limite definido)");
  const t = ledTarget();
  $("led-segpw-box").classList.toggle("hide", t < 0);
  if (t >= 0) $("led-segpw").textContent = s.segs[t].on ? "Desligar este segmento" : "Ligar este segmento";
  $("led-info").textContent = "GPIO" + (s.pins || [s.pin]).join("/") + " · " + s.leds + " LEDs · " + s.segs.length + (s.segs.length === 1 ? " segmento" : " segmentos");
  $("led-msg").textContent = ["", "", "Pino que a fita não pode usar.", "", "", "Pino ocupado por outra função.", "", "", "Faltam pinos para este tipo.", "O mesmo pino não pode servir duas vezes (dados e relógio têm de ser diferentes)."][s.hwError] || "";
}
// Strip type, colour order, white channel and the palette list. The labels come from /ledstate,
// so the boards without a strip (ESP8266) do not carry them in the panel's script. The white slider only acts with white mode
// 0 (none) or 3 (dual), as in WLED, so it is shown only then and only on RGBW strips.
function ledHw(s) {
  const fill = (id, l) => { if (l && !$(id).options.length) $(id).innerHTML = l.map((n, i) => '<option value="' + i + '">' + esc(n) + "</option>").join(""); };
  fill("led-type", s.types); fill("led-wm", s.whiteModes); fill("led-ord", s.orders);
  fill("led-pal", s.palettes && ["Default (Cor Única)"].concat(s.palettes.slice(1)));
  if (!ledHwEdit) { $("led-type").value = s.stripType; ledHwPins(s, s.stripType); }
  $("led-wm").value = s.whiteMode;
  const cm = s.colorMode;
  $("led-ct-box").classList.toggle("hide", cm !== "color_temp" && cm !== "rgbww");
  if (document.activeElement !== $("led-ct")) $("led-ct").value = s.cct;
  $("led-ctv").textContent = s.cct + " K";
  $("led-wm-box").classList.toggle("hide", !s.rgbw);
  $("led-w-box").classList.toggle("hide", !s.rgbw || s.whiteMode % 3 > 0);
  if (document.activeElement !== $("led-w")) $("led-w").value = s.white;
  $("led-wv").textContent = s.white;
}
/* Pins and speed for the chosen type: data; data + clock; or one per PWM channel. Nothing is
   sent until "Aplicar": the type, pins and speed go together and the firmware checks them. */
function ledHwPins(s, ty) {
  const ti = (s.typeInfo || [])[ty], box = $("led-hw");
  if (!ti || !box) return;
  const k = ti[0], n = ti[1], same = ty === s.stripType, mine = s.pins || [s.pin];
  const cur = same ? mine : k === 2 && s.pwmPins ? s.pwmPins : mine.slice(0, 1);
  const own = pinOwners(null), list = (config.usablePins || []).slice();
  if (config.ledStripPin != null && list.indexOf(config.ledStripPin) < 0) list.unshift(config.ledStripPin);
  const L = !k ? ["DADOS"] : k < 2 ? ["DADOS", "RELÓGIO"] : n < 2 ? ["CANAL"] : n < 3 ? ["BRANCO QUENTE", "BRANCO FRIO"] : ["R", "G", "B", n > 4 ? "QUENTE" : "W", "FRIO"];
  const sel = (id, opts, v) => '<select id="' + id + '">' + opts.map((o) => '<option value="' + o[0] + '"' + (o[0] === v ? " selected" : "") + ">" + o[1] + "</option>").join("") + "</select>";
  let h = '<div class="row2">';
  for (let i = 0; i < n; i++) h += '<div class="field"><label>GPIO ' + L[i] + "</label>" + sel("led-pin" + i, list.map((p) => [p, "GPIO" + p + (own[p] && mine.indexOf(p) < 0 ? " · " + esc(own[p]) : "")]), cur[i]) + "</div>";
  h += "</div>";
  if (k) h += '<div class="field"><label>' + (k < 2 ? "VELOCIDADE DO RELÓGIO" : "FREQUÊNCIA PWM") + "</label>" + sel("led-bs", ["Mais lenta", "Lenta", "Normal", "Rápida", "Mais rápida"].map((x, i) => [i, x]), same ? s.busSpeed : k * 2 - 2) + "</div>";
  box.innerHTML = h + '<button type="button" class="btn" data-led-hw="' + ty + '">Aplicar tipo e pinos</button>';
  $("led-ord").parentNode.classList.toggle("hide", k > 1);
}
function ledApplyOptimistic(o) {
  if (o.state !== undefined && o.seg === undefined) ledPower(o.state === "ON");
  if (!ledState) return;
  if (o.brightness !== undefined && o.seg === undefined) ledState.brightness = o.brightness;
  if (o.leds !== undefined) ledState.leds = o.leds;
  if (o.pattern !== undefined) ledState.pattern = o.pattern;
  if (o.preset !== undefined) ledState.preset = o.preset;
  if (o.bootPreset !== undefined) ledState.bootPreset = o.bootPreset;
  if (o.transition !== undefined) ledState.transition = o.transition;
  if (o.limit !== undefined) ledState.limit = o.limit;
  if (o.maPerLed !== undefined) ledState.maPerLed = o.maPerLed;
  if (ledState.audio) {
    if (o.mic !== undefined) ledState.audio.on = o.mic;
    if (o.micGain !== undefined) ledState.audio.gain = o.micGain;
  }
  ["colorOrder", "stripType", "whiteMode", "white"].forEach((k) => { if (o[k] !== undefined) ledState[k] = o[k]; });
  if (o.gamma !== undefined) ledState.gamma = o.gamma;
  if (o.cal !== undefined) ledState.cal = o.cal;
  if (Array.isArray(ledState.segs)) {
    const from = o.seg !== undefined ? o.seg : 0;
    const to = o.seg !== undefined ? o.seg : ledState.segs.length - 1;
    const bareColor = o.color !== undefined && o.palette === undefined && o.effect === undefined &&
      o.color2 === undefined && o.color3 === undefined;
    for (let i = from; i <= to; i++) {
      const g = ledState.segs[i];
      if (!g) continue;
      if (o.seg !== undefined && o.state !== undefined) {
        g.on = o.state === "ON";
        if ($("led-segpw") && ledTarget() === i) {
          $("led-segpw").textContent = g.on ? "Desligar este segmento" : "Ligar este segmento";
        }
      }
      if (o.seg !== undefined && o.brightness !== undefined) g.brightness = o.brightness;
      if (o.color !== undefined) g.color = o.color;
      if (o.color2 !== undefined) g.color2 = o.color2;
      if (o.color3 !== undefined) g.color3 = o.color3;
      if (o.speed !== undefined) g.speed = o.speed;
      if (o.intensity !== undefined) g.intensity = o.intensity;
      if (o.reverse !== undefined) g.reverse = !!o.reverse;
      if (o.mirror !== undefined) g.mirror = !!o.mirror;
      if (o.grouping !== undefined) g.grouping = o.grouping;
      if (o.spacing !== undefined) g.spacing = o.spacing;
      if (o.offset !== undefined) g.offset = o.offset;
      if (o.effect !== undefined) g.effect = o.effect;
      if (o.palette !== undefined) g.paletteId = +o.palette;
      if (bareColor) {
        if (g.paletteId > 0 && g.paletteId < LED_DYN_START) g.paletteId = 0;
        if (LED_NON_COLOR_FX.indexOf(g.effect) >= 0) g.effect = "Static";
      }
    }
    if (ledState.segs[0]) {
      ledState.color = ledState.segs[0].color;
      ledState.effect = ledState.segs[0].effect;
      ledState.paletteId = ledState.segs[0].paletteId;
    }
  }
  ledTileUpdate();
}
function ledShow(s, all, force) {
  if (force || Date.now() - ledBusy > 1200) { ledState = s; ledOn = !!s.on; } else if (ledState) { ledState.pin = s.pin; ledState.leds = s.leds; }
  ledTileUpdate();
  if (all) ledFill(s);
}
async function ledGet() {
  const reqAt = Date.now();
  try {
    const s = await api("/ledstate" + (LED_PALETTE_GRADIENTS.length ? "" : "?pal=1"));
    (s.pal || []).forEach((a, i) => {
      const st = [];
      for (let k = 0; k + 3 < a.length; k += 4) st.push({ t: a[k] / 255, r: a[k + 1], g: a[k + 2], b: a[k + 3] });
      LED_PAL_CACHE[i] = st;
      LED_PALETTE_GRADIENTS[i] = st.map((x) => ledHex(x) + " " + Math.round(x.t * 100) + "%").join(", ");
    });
    if (ledBusy > reqAt) return;
    ledShow(s, Date.now() - ledBusy > 1500, false);
  }
  catch (e) { const m = $("led-msg"); if (m) m.textContent = "Sem resposta da fita."; }
}
function ledSend(o, now) {
  clearTimeout(ledTimer);
  clearTimeout(ledSyncTimer);
  ledBusy = Date.now();
  ledApplyOptimistic(o);
  const go = async () => {
    ledBusy = Date.now();
    try {
      ledShow(await api("/led/set", { method: "POST", body: JSON.stringify(o) }), false, false);
      ledSyncTimer = setTimeout(() => { ledBusy = 0; ledGet(); }, 250);
    }
    catch (e) {
      ledBusy = 0;
      ledGet();
      const m = $("led-msg");
      if (m) m.textContent = e && e.status === 409 ? "A fita ainda está a arrancar — tenta daqui a uns segundos." : "Não foi possível comandar a fita.";
    }
  };
  if (now) go(); else ledTimer = setTimeout(go, 90);
}
function ledSendT(o, now) {
  const t = ledTarget();
  if (t >= 0) o.seg = t;
  ledSend(o, now);
}
function ledSendSegments(list) { ledSend({ segments: list }, true); }
function ledSegList() {
  const out = [];
  document.querySelectorAll("#led-segs [data-led-seg]").forEach((el) => {
    const i = +el.dataset.ledSeg;
    out[i] = out[i] || {};
    out[i][el.dataset.f] = parseInt(el.value, 10) || 0;
  });
  return out;
}
function ledOpenModal() {
  if ($("led-modal") || !config.ledStrip) return;
  const bg = document.createElement("div");
  bg.className = "modal-bg";
  bg.id = "led-modal";
  bg.innerHTML =
    '<div class="modal" role="dialog" aria-modal="true" aria-label="' + esc(config.ledStrip.name) + '">' +
    '<div class="modal-head"><b>' + esc(config.ledStrip.name) + '</b>' +
    '<button type="button" class="modal-x" data-led-close="1" aria-label="Fechar">×</button></div>' +
    '<canvas id="led-peek" width="380" height="26" style="width:100%;height:26px;border-radius:8px;border:1px solid rgba(128,128,128,.25);margin-bottom:10px;display:block"></canvas>' +
    '<div class="field"><label>PRESET WLED (GUARDAR / CARREGAR)</label>' +
    '<div class="row2" style="grid-template-columns:1fr auto;gap:6px;align-items:center">' +
    '<select id="led-pr"><option value="0">Nenhum</option></select>' +
    '<button type="button" class="btn" data-led-savepreset="1">Guardar aqui</button></div></div>' +
    '<div class="field"><label>SEGMENTO</label><select id="led-seg"><option value="-1">Todos os segmentos</option></select></div>' +
    '<div class="field hide" id="led-segpw-box"><button type="button" class="btn" id="led-segpw" data-led-segpw="1"></button></div>' +
    '<div class="row2" style="grid-template-columns:1fr 1fr 1fr;gap:8px">' +
    '<div class="field"><label>COR 1</label><input type="color" id="led-co" value="#ffa03c"></div>' +
    '<div class="field"><label>COR 2 (FUNDO)</label><input type="color" id="led-c2" value="#000000"></div>' +
    '<div class="field"><label>COR 3 (REALCE)</label><input type="color" id="led-c3" value="#ffffff"></div></div>' +
    '<div class="field"><label>PALETE DE CORES (WLED)</label><select id="led-pal"></select>' +
    '<div id="led-pal-preview" style="height:8px;border-radius:4px;margin-top:6px;border:1px solid rgba(128,128,128,.25)"></div></div>' +
    '<div class="field"><label>PADRÃO DINÂMICO</label><select id="led-pat"><option value="Nenhum">Nenhum (Manual)</option></select></div>' +
    '<div class="field"><label>BRILHO <span id="led-bv"></span></label><input type="range" id="led-br" min="1" max="255"></div>' +
    '<div class="field hide" id="led-w-box"><label>BRANCO <span id="led-wv"></span></label><input type="range" id="led-w" min="0" max="255"></div>' +
    '<div class="field hide" id="led-ct-box"><label>TEMPERATURA DE COR <span id="led-ctv"></span></label><input type="range" id="led-ct" min="2700" max="6500" step="50"></div>' +
    '<div class="field"><label>EFEITO (31 WLED)</label><select id="led-fx">' +
    LED_EFFECTS.map((e) => '<option value="' + e[0] + '">' + e[1] + "</option>").join("") + "</select></div>" +
    '<div class="field hide" id="led-audio-box"><label class="f-check"><input type="checkbox" id="led-mic"> Microfone ligado (efeitos sonoros)</label>' +
    '<label>SENSIBILIDADE DO MICROFONE <span id="led-mgv"></span></label><input type="range" id="led-mg" min="0" max="255">' +
    '<p class="note" id="led-audio-info" style="margin:6px 0 0"></p></div>' +
    '<div class="row2"><div class="field"><label>VELOCIDADE</label><input type="range" id="led-sp" min="0" max="255"></div>' +
    '<div class="field"><label>INTENSIDADE</label><input type="range" id="led-it" min="0" max="255"></div></div>' +
    '<div class="row2" style="margin-bottom:10px">' +
    '<label class="f-check"><input type="checkbox" id="led-rev"> Inverter direção</label>' +
    '<label class="f-check"><input type="checkbox" id="led-mir"> Espelho simétrico</label></div>' +
    '<div class="row2" style="grid-template-columns:1fr 1fr 1fr;gap:8px">' +
    '<div class="field"><label>GROUPING</label><input type="number" id="led-grp" min="1" max="16" value="1"></div>' +
    '<div class="field"><label>SPACING</label><input type="number" id="led-spc" min="0" max="15" value="0"></div>' +
    '<div class="field"><label>OFFSET</label><input type="number" id="led-off" min="-300" max="300" value="0"></div></div>' +
    '<div class="field"><label>TEMPORIZADOR NIGHTLIGHT (MINUTOS)</label>' +
    '<div class="row2" style="grid-template-columns:1fr auto;gap:6px;align-items:center">' +
    '<input type="number" id="led-nlmin" min="1" max="120" value="15">' +
    '<button type="button" class="btn" id="led-nlbtn" data-led-nl="1">Ativar Temporizador</button></div></div>' +
    '<div class="field"><label>ARRANQUE AUTOMÁTICO (BOOT PRESET)</label><select id="led-bp"><option value="0">Último estado</option></select></div>' +
    '<div class="field"><label>PERSONALIZAR PALETE (SLOTS CUSTOM — 3 CORES)</label>' +
    '<div class="row2" style="grid-template-columns:auto 1fr 1fr 1fr auto;gap:6px;align-items:center">' +
    '<select id="led-cslot" style="padding:8px 6px">' +
    Array.from({ length: LED_CUSTOM_COUNT }, (_, i) => '<option value="' + i + '">Custom ' + (i + 1) + '</option>').join("") + '</select>' +
    '<input type="color" id="led-c1a" value="#97d700"><input type="color" id="led-c1b" value="#00d2ff"><input type="color" id="led-c1c" value="#1e293b">' +
    '<button type="button" class="btn" data-led-savepal="1">Aplicar</button></div></div>' +
    '<div class="field"><label>NÚMERO DE LEDS</label><input type="number" id="led-nl" min="1" max="600"></div>' +
    '<div class="row2"><div class="field"><label>TRANSIÇÃO (ms)</label><input type="number" id="led-tr" min="0" max="3000" step="50"></div>' +
    '<div class="field"><label>LIMITE DA FONTE (A)</label><input type="number" id="led-lm" min="0" max="20" step="0.1" placeholder="0 = sem limite"></div></div>' +
    '<div class="field"><label>CONSUMO DE 1 LED A BRANCO (mA)</label><input type="number" id="led-lp" min="10" max="100"></div>' +
    '<div class="note" id="led-ma"></div>' +
    '<div class="field"><label>AJUSTE DE CORES</label>' +
    '<p class="note" style="margin:0 0 8px">Se o vermelho sair rosado ou a cor não coincidir: liga a correção gama (2,2) e baixa um pouco o verde e o azul. Se o vermelho sair verde ou azul, muda a ordem das cores.</p>' +
    '<div class="field"><label>TIPO DE FITA</label><select id="led-type"></select></div><div id="led-hw"></div>' +
    '<div class="field hide" id="led-wm-box"><label>CANAL BRANCO</label><select id="led-wm"></select></div>' +
    '<div class="row2"><div class="field"><label>ORDEM DAS CORES</label><select id="led-ord"></select></div>' +
    '<div class="field"><label>CORREÇÃO GAMA</label><select id="led-gm"><option value="10">Sem correção</option><option value="22">2,2</option><option value="28">2,8</option></select></div></div>' +
    '<div class="field"><label>VERMELHO <span id="led-crv"></span></label><input type="range" id="led-cr" min="10" max="100"></div>' +
    '<div class="field"><label>VERDE <span id="led-cgv"></span></label><input type="range" id="led-cg" min="10" max="100"></div>' +
    '<div class="field"><label>AZUL <span id="led-cbv"></span></label><input type="range" id="led-cb" min="10" max="100"></div></div>' +
    '<div class="field"><label>SEGMENTOS (LED inicial / final)</label><div id="led-segs"></div>' +
    '<button type="button" class="btn" data-led-segadd="1" style="margin-top:8px">+ Dividir (novo segmento)</button></div>' +
    '<div class="field"><button type="button" class="btn" data-led-test="1">Testar fita (vermelho, verde, azul)</button></div>' +
    '<div class="note" id="led-info"></div><div class="note err" id="led-msg"></div></div>';
  document.body.appendChild(bg);
  ledSig = "";
  ledHwEdit = 0;
  if (!ledPeekRaf) ledPeekRaf = requestAnimationFrame(ledPeekTick);
  if (ledState) ledFill(ledState); else ledGet();
}
function ledCloseModal() {
  const m = $("led-modal");
  if (m) m.remove();
  if (ledPeekRaf) { cancelAnimationFrame(ledPeekRaf); ledPeekRaf = 0; }
  ledSig = "";
}

/* ---------------- first-run strip wizard ---------------- */
/* A strip the firmware made on its own (the SP803E's LED_STRIP_BOARD template) starts as
   a WS2812B with 60 LEDs in GRB and /config says ledSetupDone: false. The panel asks
   once for what differs between strips. Both buttons send setupDone to the strip, so
   the answer is kept on the device and no browser asks again. The data pin is the
   board's own and is not asked: clocked and PWM strips, which need more pins, are
   set from the strip's cog afterwards. */
var ledWizardShown = false;
const LW_MAX_LEDS = 600;
function ledWizardMaybe() {
  if (ledWizardShown || config.ledSupport !== true || !config.ledStrip || config.ledSetupDone !== false) return;
  ledWizardShown = true;
  ledWizardOpen();
}
async function ledWizardOpen() {
  if ($("lw-modal")) return;
  let s;
  try { s = await api("/ledstate"); } catch (e) { ledWizardShown = false; return; }
  if (!s || s.setupDone !== false) return;
  const info = s.typeInfo || [];
  const oneWire = info.map((t, i) => i).filter((i) => info[i][0] === 0);
  const opts = (list, v) => list.map((o) => '<option value="' + o[0] + '"' + (o[0] === v ? " selected" : "") + ">" + esc(o[1]) + "</option>").join("");
  const pin = (s.pins && s.pins.length ? s.pins : [s.pin])[0];
  const bg = document.createElement("div");
  bg.className = "modal-bg";
  bg.id = "lw-modal";
  bg.innerHTML =
    '<div class="modal" role="dialog" aria-modal="true" aria-label="Configura a tua fita">' +
    '<div class="modal-head"><b>Configura a tua fita</b></div>' +
    '<p class="note" style="margin:0 2px 12px">A fita já está criada no GPIO' + esc(pin) + " como " +
    esc((s.types || [])[s.stripType] || "WS2812B") + " com " + esc(s.leds) + " LEDs. Confirma os dados da tua fita " +
    "ou fica com a predefinição; podes mudar tudo depois na roda dentada da fita.</p>" +
    '<div class="field"><label>TIPO DE FITA</label><select id="lw-type">' +
    opts(oneWire.map((i) => [i, (s.types || [])[i] || String(i)]), s.stripType) + "</select></div>" +
    '<div class="row2"><div class="field"><label>NÚMERO DE LEDS</label><input id="lw-n" type="number" min="1" max="' +
    LW_MAX_LEDS + '" inputmode="numeric" value="' + esc(s.leds) + '"></div>' +
    '<div class="field"><label>ORDEM DAS CORES</label><select id="lw-ord">' +
    opts((s.orders || []).map((n, i) => [i, n]), s.colorOrder) + "</select></div></div>" +
    '<div class="field"><label>LIMITE DE CORRENTE (A, VAZIO = SEM LIMITE)</label><input id="lw-lm" inputmode="decimal" placeholder="ex.: 2,5" value="' +
    (s.limit ? String(s.limit / 1000).replace(".", ",") : "") + '"></div>' +
    '<p class="note" id="lw-msg" style="margin:0 2px 10px"></p>' +
    '<div class="btns"><button type="button" class="btn p" data-lw="save">Guardar e concluir</button>' +
    '<button type="button" class="btn" data-lw="skip">Usar predefinição</button></div></div>';
  document.body.appendChild(bg);
  ledWizardInfo = info;
}
var ledWizardInfo = [];
/* The firmware's command for each button: "skip" only marks the question answered. */
function ledWizardCommand(skip) {
  if (skip) return { setupDone: true };
  const n = parseInt($("lw-n").value, 10);
  if (!(n >= 1 && n <= LW_MAX_LEDS)) return { err: "O número de LEDs vai de 1 a " + LW_MAX_LEDS + "." };
  const raw = String($("lw-lm").value || "").trim().replace(",", ".");
  const amps = raw ? parseFloat(raw) : 0;
  if (!(amps >= 0 && amps <= 20)) return { err: "O limite de corrente vai de 0 a 20 A (vazio = sem limite)." };
  return { stripType: +$("lw-type").value, leds: n, colorOrder: +$("lw-ord").value, limit: Math.round(amps * 1000), setupDone: true };
}
async function ledWizardFinish(skip) {
  const msg = $("lw-msg");
  if (!msg) return;
  const o = ledWizardCommand(skip);
  if (o.err) { msg.className = "note err"; msg.textContent = o.err; return; }
  const buttons = document.querySelectorAll("#lw-modal [data-lw]");
  buttons.forEach((b) => { b.disabled = true; });
  msg.className = "note";
  msg.textContent = "A guardar…";
  // The strip starts a few seconds after boot and answers 409 until it has.
  const until = Date.now() + 20000;
  for (;;) {
    try {
      await api("/led/set", { method: "POST", body: JSON.stringify(o) });
      break;
    } catch (e) {
      if (e && e.status === 409 && Date.now() < until) { await new Promise((r) => setTimeout(r, 1500)); continue; }
      buttons.forEach((b) => { b.disabled = false; });
      msg.className = "note err";
      msg.textContent = "Não foi possível guardar na fita — tenta outra vez.";
      return;
    }
  }
  config.ledSetupDone = true;
  if (o.leds !== undefined && config.ledStrip) config.ledStrip.leds = o.leds;
  const m = $("lw-modal");
  if (m) m.remove();
  renderOverview();
  // The reply carries the state before the main loop applied the command.
  setTimeout(() => { ledBusy = 0; ledGet(); }, 400);
  toast(skip ? "Predefinição da fita mantida" : "Fita configurada", "ok");
}
document.addEventListener("click", (ev) => {
  const b = ev.target.closest("[data-lw]");
  if (b && !b.disabled) ledWizardFinish(b.dataset.lw === "skip");
});
document.addEventListener("change", (ev) => {
  // Each chip has a usual colour order; picking the chip suggests it.
  if (ev.target.id !== "lw-type") return;
  const ti = ledWizardInfo[+ev.target.value];
  if (ti && ti[2] != null && $("lw-ord")) $("lw-ord").value = ti[2];
});
document.addEventListener("click", (ev) => {
  if (ev.target.closest("[data-led-cog]")) { ledOpenModal(); return; }
  if (ev.target.closest("[data-led-close]") || ev.target.id === "led-modal") { ledCloseModal(); return; }
  if (ev.target.closest("[data-led-test]")) { ledSend({ test: true }, true); return; }
  const hw = ev.target.closest("[data-led-hw]");
  if (hw && ledState) {
    const ty = +hw.dataset.ledHw, ti = ledState.typeInfo[ty], o = { stripType: ty, pins: [] };
    for (let i = 0; i < ti[1]; i++) o.pins.push(+$("led-pin" + i).value);
    if ($("led-bs")) o.busSpeed = +$("led-bs").value;
    if (ty !== ledState.stripType && ti[0] === 1) o.colorOrder = ti[2]; // clocked chips: their usual order
    ledHwEdit = 0;
    ledSend(o, true);
    return;
  }
  if (ev.target.closest("[data-led-savepreset]")) {
    const cur = $("led-pr") ? (+$("led-pr").value || 1) : 1;
    const slot = cur >= 1 && cur <= 8 ? cur : 1;
    ledSend({ savePreset: slot }, true);
    return;
  }
  if (ev.target.closest("[data-led-nl]")) {
    const active = ledState && ledState.nightlight && ledState.nightlight.on;
    const mins = $("led-nlmin") ? (+$("led-nlmin").value || 15) : 15;
    ledSend({ nightlight: { on: !active, min: mins } }, true);
    return;
  }
  if (ev.target.closest("[data-led-savepal]")) {
    const slot = $("led-cslot") ? (+$("led-cslot").value || 0) : 0;
    const palId = LED_CUSTOM_START + slot;
    const a = ledRgb($("led-c1a").value), b = ledRgb($("led-c1b").value), c = ledRgb($("led-c1c").value);
    const gA = $("led-c1a").value, gB = $("led-c1b").value, gC = $("led-c1c").value;
    LED_PALETTE_GRADIENTS[palId] = gA + " 0%, " + gB + " 50%, " + gC + " 100%";
    delete LED_PAL_CACHE[palId];
    ledSend({ state: "ON", customPalette: { slot: slot, stops: [{ pos: 0, ...a }, { pos: 128, ...b }, { pos: 255, ...c }] }, palette: palId }, true);
    if ($("led-pal")) $("led-pal").value = palId;
    ledUpdatePalettePreview(palId);
    return;
  }
  if (ev.target.closest("[data-led-segpw]")) {
    const t = ledTarget();
    if (t >= 0) ledSend({ seg: t, state: ledState.segs[t].on ? "OFF" : "ON" }, true);
    return;
  }
  const segDel = ev.target.closest("[data-led-segdel]");
  if (segDel) {
    const list = ledState.segs.map((g) => ({ start: g.start, stop: g.stop }));
    const i = +segDel.dataset.ledSegdel;
    if (i > 0) list[i - 1].stop = list[i].stop; else list[1].start = list[0].start;
    list.splice(i, 1);
    ledSeg = -1;
    ledSendSegments(list);
    return;
  }
  if (ev.target.closest("[data-led-segadd]")) {
    const list = ledState.segs.map((g) => ({ start: g.start, stop: g.stop }));
    if (list.length >= 8) { $("led-msg").textContent = "No máximo 8 segmentos."; return; }
    let k = 0;
    list.forEach((g, i) => { if (g.stop - g.start > list[k].stop - list[k].start) k = i; });
    const g = list[k];
    if (g.stop - g.start < 1) { $("led-msg").textContent = "Já não há LEDs para dividir."; return; }
    const mid = g.start + Math.floor((g.stop - g.start) / 2);
    list.splice(k + 1, 0, { start: mid + 1, stop: g.stop });
    g.stop = mid;
    ledSendSegments(list);
    return;
  }
  if (ev.target.closest("[data-led-toggle]")) ledSend({ state: ledOn ? "OFF" : "ON" }, true);
});
document.addEventListener("keydown", (ev) => { if (ev.key === "Escape") ledCloseModal(); });
document.addEventListener("input", (ev) => {
  const id = ev.target.id;
  if (id === "led-co") ledSendT({ state: "ON", color: ledRgb(ev.target.value) });
  else if (id === "led-c2") ledSendT({ color2: ledRgb(ev.target.value) });
  else if (id === "led-c3") ledSendT({ color3: ledRgb(ev.target.value) });
  else if (id === "led-br") { $("led-bv").textContent = ev.target.value; ledSendT({ brightness: +ev.target.value }); }
  else if (id === "led-w") { $("led-wv").textContent = ev.target.value; ledSend({ white: +ev.target.value }); }
  else if (id === "led-ct") { $("led-ctv").textContent = ev.target.value + " K"; ledSend({ cct: +ev.target.value }); }
  else if (id === "led-sp") ledSendT({ speed: +ev.target.value });
  else if (id === "led-it") ledSendT({ intensity: +ev.target.value });
  else if (id === "led-mg") { $("led-mgv").textContent = ev.target.value; ledSend({ micGain: +ev.target.value }); }
  else if (id === "led-cr" || id === "led-cg" || id === "led-cb") {
    const cal = ["led-cr", "led-cg", "led-cb"].map((k) => +$(k).value);
    $(id + "v").textContent = ev.target.value + "%";
    ledSend({ cal: cal });
  }
});
document.addEventListener("change", (ev) => {
  if (ev.target.dataset && ev.target.dataset.ledKnx) {
    const v = (k) => parseInt(document.querySelector('[data-led-knx="' + k + '"]').value, 10) || 0;
    const knx = { area: v("area"), line: v("line"), member: v("member") };
    api("/led/set", { method: "POST", body: JSON.stringify({ knx: knx }) })
      .then(() => { Object.assign(config.ledStrip, knx); toast("KNX guardado", "ok"); })
      .catch(() => toast("Não foi possível guardar o KNX", "err"));
    return;
  }
  const id = ev.target.id;
  if (id === "led-fx") ledSendT({ state: "ON", effect: ev.target.value }, true);
  else if (id === "led-pal") {
    const vw = ledState && ledState.segs ? ledView() : {};
    ledUpdatePalettePreview(ev.target.value, vw.color, vw.color2, vw.color3);
    ledSendT({ state: "ON", palette: +ev.target.value }, true);
  }
  else if (id === "led-pr") { const s = +ev.target.value; if (s > 0) ledSend({ preset: s }, true); }
  else if (id === "led-bp") ledSend({ bootPreset: +ev.target.value }, true);
  else if (id === "led-pat") ledSend({ state: "ON", pattern: ev.target.value }, true);
  else if (id === "led-mic") ledSend({ mic: ev.target.checked }, true);
  else if (id === "led-rev") ledSendT({ reverse: ev.target.checked }, true);
  else if (id === "led-mir") ledSendT({ mirror: ev.target.checked }, true);
  else if (id === "led-grp") ledSendT({ grouping: Math.max(1, Math.min(16, +ev.target.value || 1)) }, true);
  else if (id === "led-spc") ledSendT({ spacing: Math.max(0, Math.min(15, +ev.target.value || 0)) }, true);
  else if (id === "led-off") ledSendT({ offset: Math.max(-300, Math.min(300, +ev.target.value || 0)) }, true);
  else if (id === "led-nl") ledSend({ leds: +ev.target.value }, true);
  else if (id === "led-ord") ledSend({ colorOrder: +ev.target.value }, true);
  else if (id === "led-type") { ledHwEdit = 1; if (ledState) ledHwPins(ledState, +ev.target.value); }
  else if (/^led-(pin|bs)/.test(id)) ledHwEdit = 1;
  else if (id === "led-wm") ledSend({ whiteMode: +ev.target.value }, true);
  else if (id === "led-gm") ledSend({ gamma: +ev.target.value }, true);
  else if (id === "led-tr") ledSend({ transition: Math.max(0, Math.min(3000, parseInt(ev.target.value, 10) || 0)) }, true);
  else if (id === "led-lm") ledSend({ limit: Math.round((parseFloat(String(ev.target.value).replace(",", ".")) || 0) * 1000) }, true);
  else if (id === "led-lp") ledSend({ maPerLed: parseInt(ev.target.value, 10) || 60 }, true);
  else if (id === "led-seg") { ledSeg = parseInt(ev.target.value, 10); ledSig = ""; if (ledState) ledFill(ledState); }
  else if (ev.target.dataset && ev.target.dataset.ledSeg !== undefined) ledSendSegments(ledSegList());
});
setInterval(() => {
  if (typeof config !== "undefined" && config && config.ledStrip && !document.hidden &&
      Date.now() - ledBusy > 1500) ledGet();
}, 3000);
/* ---------------- Aquecimento Central (Caldeira) ---------------- */
var boilerState = null;
var boilerBusy = 0;
var boilerTimer = null;
var boilerSyncTimer = null;
var boilerOn = false;

const BOILER_ICON = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">' +
  '<path d="M12 2c.5 3.5-2.5 5-2.5 8 0 1.8 1.2 3 2.5 3s2.5-1.2 2.5-3c0-1.4-.6-2.5-1.2-3.5 2.5 1.4 4.2 4 4.2 6.8a5.5 5.5 0 1 1-11 0C6.5 9.8 8.8 5.2 12 2Z"/></svg>';

function boilerFmtT(v) {
  return (v == null || isNaN(Number(v))) ? "--.-C" : Number(v).toFixed(1) + "C";
}

function boilerTileSubtitle(s) {
  if (!s) return boilerOn ? "a carregar estado..." : "desligada";
  const parts = [];
  if (s.tempWater != null) parts.push("Água " + Number(s.tempWater).toFixed(1) + "°");
  else parts.push("Água --.-°");
  if (s.tempReturn != null) parts.push("Ret " + Number(s.tempReturn).toFixed(1) + "°");
  if (s.on) {
    parts.push("Bomba " + (s.pump ? "ON" : "OFF"));
    parts.push("Res " + (s.heater ? "ON" : "OFF"));
  } else {
    parts.push("Standby");
  }
  return parts.join(" · ");
}

function boilerTile() {
  const b = config.boiler;
  if (!b) return "";
  const s = boilerState;
  const on = s ? !!s.on : false;
  boilerOn = on;
  const meta = s
    ? Number(s.totalKw || 0).toFixed(2) + " kW · " + Number(s.kwhTotal || 0).toFixed(2) + " kWh · 1W GPIO" + b.dallas
    : "Bomba GPIO" + b.pump + " · Resist GPIO" + b.heater + " · 1W GPIO" + b.dallas;
  return '<div class="tile-wrap"><button type="button" class="tile tap' + (on ? " on" : "") +
    '" data-boiler-toggle="1" aria-pressed="' + on + '" aria-label="' + tileAction(on) + " " + esc(b.name) + '">' +
    '<span class="tile-top">' + BOILER_ICON + "</span><b>" + esc(b.name) + "</b>" +
    '<span class="tile-sub" id="bl-tile-sub">' + esc(boilerTileSubtitle(s)) + "</span>" +
    '<span class="tile-pins" id="bl-tile-pins">' + esc(meta) + "</span></button>" +
    '<button type="button" class="cog" data-boiler-cog="1" title="Configurar Caldeira" aria-label="Configurar ' +
    esc(b.name) + '">' + COG + "</button></div>";
}

function boilerSync() {
  if (!config.boiler) { boilerCloseModal(); boilerState = null; return; }
  if (!boilerState) boilerGet();
}

function boilerTileUpdate() {
  const t = document.querySelector("[data-boiler-toggle]");
  if (!t) return;
  t.classList.toggle("on", boilerOn);
  t.setAttribute("aria-pressed", String(boilerOn));
  const sub = $("bl-tile-sub");
  if (sub) sub.textContent = boilerTileSubtitle(boilerState);
  const pins = $("bl-tile-pins");
  if (pins && boilerState && config.boiler) {
    pins.textContent = Number(boilerState.totalKw || 0).toFixed(2) + " kW · " +
      Number(boilerState.kwhTotal || 0).toFixed(2) + " kWh · 1W GPIO" + config.boiler.dallas;
  }
}

function boilerLcdLines(s) {
  const pad20 = (t) => String(t).slice(0, 20).padEnd(20, " ");
  const menu = s.menu || 0;
  if (menu === 0) {
    const tw = boilerFmtT(s.tempWater), tr = boilerFmtT(s.tempReturn), ts = boilerFmtT(s.roomTemp);
    const l3 = s.on
      ? "Bomba:" + (s.pump ? "ON " : "OFF") + " Resist:" + (s.heater ? "ON " : "OFF")
      : "SISTEMA: STANDBY";
    return [
      pad20("   MENU PRINCIPAL"),
      pad20("Agua:" + tw + " Ret:" + tr),
      pad20("Sala:" + ts + " Set:" + Number(s.spRoom ?? 21).toFixed(1) + "C"),
      pad20(l3),
    ];
  }
  const titles = [
    "",
    "Setpoint Resistencia",
    "Setpoint Bomba",
    "Setpoint Sala",
    "Diferencial Resist.",
    "Diferencial Bomba",
    "Diferencial Sala",
  ];
  const vals = [
    "",
    Number(s.spHeater ?? 50).toFixed(0) + " C",
    Number(s.spPump ?? 30).toFixed(0) + " C",
    Number(s.spRoom ?? 21).toFixed(1) + " C",
    Number(s.diffHeater ?? 3).toFixed(0) + " C",
    Number(s.diffPump ?? 3).toFixed(0) + " C",
    Number(s.diffRoom ?? 0.5).toFixed(1) + " C",
  ];
  return [
    pad20("    CONFIGURACAO"),
    pad20(titles[menu] || ""),
    pad20("Valor: " + (vals[menu] || "")),
    pad20("Botoes: [-]  [+]"),
  ];
}

function boilerFill(s) {
  if (!$("boiler-modal") || !s) return;
  const lcd = $("bl-lcd");
  if (lcd) lcd.textContent = boilerLcdLines(s).join("\n");
  const pw = $("bl-pw-btn");
  if (pw) {
    pw.textContent = s.on ? "Sistema LIGADO (Desligar)" : "Sistema em STANDBY (Ligar)";
    pw.className = "btn " + (s.on ? "p" : "");
  }
  const pb = $("bl-pump-badge");
  if (pb) { pb.textContent = s.pump ? "Bomba LIGADA" : "Bomba Desligada"; pb.className = "feature-badge " + (s.pump ? "kind-actuator" : ""); }
  const hb = $("bl-heat-badge");
  if (hb) { hb.textContent = s.heater ? "Resistência LIGADA" : "Resistência Desligada"; hb.className = "feature-badge " + (s.heater ? "kind-cover" : ""); }
  if ($("bl-tw")) $("bl-tw").textContent = s.tempWater != null ? Number(s.tempWater).toFixed(1) + " °C" : "Erro / Desligada";
  if ($("bl-tr")) $("bl-tr").textContent = s.tempReturn != null ? Number(s.tempReturn).toFixed(1) + " °C" : "Erro / Desligada";
  // null = no reading from the thermostat, the panel or MQTT in the last 10 minutes
  if ($("bl-ts")) $("bl-ts").textContent = s.roomTemp == null ? "—" : Number(s.roomTemp).toFixed(1) + " °C";
  if ($("bl-pwr")) $("bl-pwr").textContent = Number(s.totalKw || 0).toFixed(2) + " kW (" + (s.heaterWatts || 0) + "W + " + (s.pumpWatts || 0) + "W)";
  if ($("bl-kwh")) $("bl-kwh").textContent = "Res: " + Number(s.kwhHeater || 0).toFixed(3) + " kWh · Bomba: " +
    Number(s.kwhPump || 0).toFixed(3) + " kWh · Total: " + Number(s.kwhTotal || 0).toFixed(3) + " kWh";

  const bindNum = (id, lblId, val, dec, unit) => {
    const el = $(id), lb = $(lblId);
    if (el && document.activeElement !== el) el.value = val;
    if (lb) lb.textContent = Number(val).toFixed(dec) + unit;
  };
  bindNum("bl-spH", "bl-spHv", s.spHeater ?? 50, 0, " °C");
  bindNum("bl-dH", "bl-dHv", s.diffHeater ?? 3, 0, " °C");
  bindNum("bl-spP", "bl-spPv", s.spPump ?? 30, 0, " °C");
  bindNum("bl-dP", "bl-dPv", s.diffPump ?? 3, 0, " °C");
  bindNum("bl-spR", "bl-spRv", s.spRoom ?? 21, 1, " °C");
  bindNum("bl-dR", "bl-dRv", s.diffRoom ?? 0.5, 1, " °C");
  if ($("bl-rt") && document.activeElement !== $("bl-rt")) $("bl-rt").value = s.roomTemp == null ? "" : Number(s.roomTemp).toFixed(1);
  if ($("bl-lcd-st")) {
    $("bl-lcd-st").textContent = s.lcdOk
      ? "LCD 20×4 detetado em 0x" + ((config.boiler && config.boiler.lcdAddr) ? config.boiler.lcdAddr.toString(16).toUpperCase() : "27")
      : "LCD I2C não detetado (ou sem ligação no barramento)";
  }
  if ($("bl-espnow-st")) {
    const macTxt = s.ownMac ? ("MAC Caldeira: " + s.ownMac + " · Canal " + (s.wifiChannel || 0)) : "";
    const rxTxt = (s.espNowRxAgoSec != null && s.espNowRxAgoSec >= 0)
      ? (" · ESP-NOW Sala OK há " + s.espNowRxAgoSec + "s (" + (s.espNowSenderMac || "") + ")")
      : " · A aguardar Termostato ESP-NOW";
    // Only the paired thermostat is listened to; anything else in range is counted and ignored.
    const pairTxt = s.espNowPairedMac
      ? (" · Emparelhado com " + s.espNowPairedMac)
      : " · Sem termostato emparelhado (o primeiro que falar fica)";
    const rejTxt = s.espNowRejectedCount > 0
      ? (" · Ignorados " + s.espNowRejectedCount + " pacotes de " + (s.espNowRejectedMac || "outro equipamento"))
      : "";
    $("bl-espnow-st").textContent = macTxt + rxTxt + pairTxt + rejTxt;
    if ($("bl-unpair")) $("bl-unpair").style.display = s.espNowPairedMac ? "" : "none";
  }
  if ($("bl-msg")) $("bl-msg").textContent = "";
}

function boilerApplyOptimistic(o) {
  if (!boilerState) boilerState = Object.assign({ on: boilerOn, spHeater: 50, spPump: 30, spRoom: 21, diffHeater: 3, diffPump: 3, diffRoom: 0.5, roomTemp: 20 }, config.boiler || {});
  if (o.state !== undefined) { boilerOn = o.state === "ON"; boilerState.on = boilerOn; }
  if (o.on !== undefined) { boilerOn = !!o.on; boilerState.on = boilerOn; }
  ["spHeater", "spPump", "spRoom", "diffHeater", "diffPump", "diffRoom", "roomTemp"].forEach((k) => {
    if (o[k] !== undefined) boilerState[k] = Number(o[k]);
  });
  if (o.resetEnergy) { boilerState.kwhHeater = 0; boilerState.kwhPump = 0; boilerState.kwhTotal = 0; }
  boilerTileUpdate();
  boilerFill(boilerState);
}

function boilerShow(s, all, force) {
  if (!s) return;
  if (force || Date.now() - boilerBusy > 1200) {
    boilerState = s;
    boilerOn = !!s.on;
  } else if (boilerState) {
    boilerState.probes = s.probes;
    boilerState.lcdOk = s.lcdOk;
    boilerState.romW = s.romW;
    boilerState.romR = s.romR;
  }
  boilerTileUpdate();
  if (all) boilerFill(boilerState);
  boilerUpdateProbeSelects();
}

async function boilerGet() {
  const reqAt = Date.now();
  try {
    const s = await api("/boilerstate");
    if (boilerBusy > reqAt) return;
    boilerShow(s, Date.now() - boilerBusy > 1500, false);
  } catch (e) {
    if ($("bl-msg")) $("bl-msg").textContent = "Sem resposta do controlador da caldeira.";
  }
}

function boilerSend(o, now) {
  clearTimeout(boilerTimer);
  clearTimeout(boilerSyncTimer);
  boilerBusy = Date.now();
  boilerApplyOptimistic(o);
  const go = async () => {
    boilerBusy = Date.now();
    try {
      boilerShow(await api("/boiler/set", { method: "POST", body: JSON.stringify(o) }), false, false);
      boilerSyncTimer = setTimeout(() => { boilerBusy = 0; boilerGet(); }, 250);
    } catch (e) {
      boilerBusy = 0;
      boilerGet();
      if ($("bl-msg")) $("bl-msg").textContent = "Não foi possível enviar o comando para a caldeira.";
    }
  };
  if (now) go(); else boilerTimer = setTimeout(go, 90);
}

function boilerOpenModal() {
  if ($("boiler-modal") || !config.boiler) return;
  const bg = document.createElement("div");
  bg.className = "modal-bg";
  bg.id = "boiler-modal";
  bg.innerHTML =
    '<div class="modal" role="dialog" aria-modal="true" aria-label="' + esc(config.boiler.name) + '">' +
    '<div class="modal-head"><b>' + esc(config.boiler.name) + ' · Aquecimento Central</b>' +
    '<button type="button" class="modal-x" data-boiler-close="1" aria-label="Fechar">×</button></div>' +
    '<pre id="bl-lcd" style="margin:0 0 10px;padding:10px 12px;border-radius:8px;background:#0a2a1e;color:#7ef9c0;border:2px solid #1b4d3e;font:600 13px/1.35 ui-monospace,SFMono-Regular,Menlo,monospace;overflow-x:auto">   MENU PRINCIPAL\nAgua:--.-C Ret:--.-C\nSala:--.-C Set:21.0C\nSISTEMA: STANDBY</pre>' +
    '<div class="note" id="bl-lcd-st" style="margin:0 0 4px"></div>' +
    '<div class="note" id="bl-espnow-st" style="margin:0 0 6px;font-family:ui-monospace,monospace"></div>' +
    '<button type="button" class="btn" id="bl-unpair" style="display:none;margin:0 0 10px">Esquecer termostato</button>' +
    '<div style="display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin-bottom:12px">' +
      '<button type="button" class="btn" id="bl-pw-btn" data-boiler-toggle="1">Ligar / Desligar</button>' +
      '<span class="feature-badge" id="bl-pump-badge">Bomba —</span>' +
      '<span class="feature-badge" id="bl-heat-badge">Resistência —</span>' +
    '</div>' +
    '<div class="row2" style="grid-template-columns:1fr 1fr 1fr;gap:8px;margin-bottom:10px">' +
      '<div class="card" style="padding:10px"><div class="sub" style="margin:0 0 2px">ÁGUA CALDEIRA</div><b id="bl-tw">—</b></div>' +
      '<div class="card" style="padding:10px"><div class="sub" style="margin:0 0 2px">ÁGUA RETORNO</div><b id="bl-tr">—</b></div>' +
      '<div class="card" style="padding:10px"><div class="sub" style="margin:0 0 2px">SALA</div><b id="bl-ts">—</b></div>' +
    '</div>' +
    '<div class="card" style="padding:10px 12px;margin-bottom:12px">' +
      '<div style="display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap">' +
        '<div><div class="sub" style="margin:0">POTÊNCIA & ENERGIA HOJE</div>' +
        '<div style="font-size:13px;font-weight:600" id="bl-pwr">0.00 kW</div>' +
        '<div class="note" id="bl-kwh" style="margin:2px 0 0"></div></div>' +
        '<button type="button" class="btn d" data-boiler-reset="1">Zerar Energia Hoje</button>' +
      '</div>' +
    '</div>' +
    '<div class="row2">' +
      '<div class="field"><label>SETPOINT RESISTÊNCIA <span id="bl-spHv"></span></label><input type="range" id="bl-spH" min="40" max="60" step="1"></div>' +
      '<div class="field"><label>DIFERENCIAL RESISTÊNCIA <span id="bl-dHv"></span></label><input type="range" id="bl-dH" min="1" max="10" step="1"></div>' +
    '</div>' +
    '<div class="row2">' +
      '<div class="field"><label>SETPOINT BOMBA <span id="bl-spPv"></span></label><input type="range" id="bl-spP" min="20" max="60" step="1"></div>' +
      '<div class="field"><label>DIFERENCIAL BOMBA <span id="bl-dPv"></span></label><input type="range" id="bl-dP" min="1" max="10" step="1"></div>' +
    '</div>' +
    '<div class="row2">' +
      '<div class="field"><label>SETPOINT SALA <span id="bl-spRv"></span></label><input type="range" id="bl-spR" min="16" max="30" step="0.5"></div>' +
      '<div class="field"><label>DIFERENCIAL SALA <span id="bl-dRv"></span></label><input type="range" id="bl-dR" min="0.2" max="3.0" step="0.1"></div>' +
    '</div>' +
    '<div class="field"><label>TEMPERATURA DA SALA (°C · MQTT / MANUAL)</label>' +
    '<input type="number" id="bl-rt" min="0" max="50" step="0.1" value="20.0"></div>' +
    '<div class="note err" id="bl-msg"></div></div>';
  document.body.appendChild(bg);
  if (boilerState) boilerFill(boilerState); else boilerGet();
}

function boilerCloseModal() {
  const m = $("boiler-modal");
  if (m) m.remove();
}

function boilerPinSelect(id, label, pinList, current, owner, allowNone) {
  let opts = allowNone ? '<option value="-1"' + (current < 0 || current === 255 ? " selected" : "") + ">Desativado</option>" : "";
  opts += pinList.map((p) =>
    '<option value="' + p + '"' + (p === current ? " selected" : "") + ">GPIO" + p +
    (owner[p] ? " · ocupado (" + esc(owner[p]) + ")" : "") + "</option>").join("");
  return '<div class="field"><label>' + label + '</label><select id="' + id + '" data-bl-pin="1">' + opts + "</select></div>";
}

function boilerI2cPinList() {
  const base = (config.usablePins || []).slice();
  [32, 33].forEach((p) => { if (base.indexOf(p) < 0) base.push(p); });
  return base.sort((a, b) => a - b);
}

function boilerBtnPinList() {
  return (config.usablePins || []).concat(config.inputOnlyPins || []).sort((a, b) => a - b);
}

function boilerProbeOptions(selectedRom) {
  const seen = {};
  const list = [];
  if (boilerState && Array.isArray(boilerState.probes)) {
    boilerState.probes.forEach((p) => {
      if (!p.rom || seen[p.rom]) return;
      seen[p.rom] = true;
      const t = p.temp != null ? Number(p.temp).toFixed(1) + " °C" : "erro";
      list.push({ rom: p.rom, label: p.rom + " (" + t + ")" });
    });
  }
  if (selectedRom && !seen[selectedRom]) {
    list.push({ rom: selectedRom, label: selectedRom + " (guardada)" });
  }
  let html = '<option value="">Automático (primeira disponível)</option>';
  html += list.map((x) =>
    '<option value="' + esc(x.rom) + '"' + (x.rom === selectedRom ? " selected" : "") + ">" + esc(x.label) + "</option>").join("");
  return html;
}

function boilerUpdateProbeSelects() {
  const w = $("bl-hw-romW"), r = $("bl-hw-romR"), info = $("bl-probes-info");
  if (!w && !r && !info) return;
  const curW = w ? w.value : ((config.boiler && config.boiler.romW) || "");
  const curR = r ? r.value : ((config.boiler && config.boiler.romR) || "");
  if (w) w.innerHTML = boilerProbeOptions(curW);
  if (r) r.innerHTML = boilerProbeOptions(curR);
  if (info && boilerState && Array.isArray(boilerState.probes)) {
    info.textContent = boilerState.probes.length
      ? boilerState.probes.length + " sonda(s) detetada(s): " + boilerState.probes.map((p) => p.rom + " (" + (p.temp != null ? Number(p.temp).toFixed(1) + "°C" : "NaN") + ")").join(" · ")
      : "Nenhuma sonda DS18B20 detetada ainda no pino 1-Wire.";
  }
}

function boilerCheckPinForm() {
  const warn = $("bl-hw-warn");
  if (!warn || !config.boiler) return;
  const fields = [
    ["bl-hw-sda", "SDA LCD"], ["bl-hw-scl", "SCL LCD"], ["bl-hw-dallas", "1-Wire DS18B20"],
    ["bl-hw-pump", "Bomba"], ["bl-hw-heater", "Resistência"],
    ["bl-hw-btnMenu", "Botão Menu"], ["bl-hw-btnPlus", "Botão +"],
    ["bl-hw-btnMinus", "Botão -"], ["bl-hw-btnPower", "Botão ON/OFF"],
  ];
  const owner = pinOwners("__boiler__");
  const seen = {};
  const msgs = [];
  fields.forEach(([id, lbl], idx) => {
    const el = $(id);
    if (!el) return;
    const v = parseInt(el.value, 10);
    if (isNaN(v) || v < 0 || v === 255) return;
    if (seen[v]) msgs.push("GPIO" + v + " repetido em " + seen[v] + " e " + lbl);
    seen[v] = lbl;
    if (owner[v] && !(idx < 2 && (v === 32 || v === 33))) {
      msgs.push("GPIO" + v + " (" + lbl + ") ocupado por " + owner[v]);
    }
  });
  warn.className = "note" + (msgs.length ? " err" : " hide");
  warn.textContent = msgs.join(" · ");
}

function boilerCard(idxNum) {
  const b = config.boiler;
  if (!b) return "";
  const owner = pinOwners("__boiler__");
  const i2cPins = boilerI2cPinList();
  const outPins = (config.usablePins || []).slice().sort((a, b2) => a - b2);
  const btnPins = boilerBtnPinList();
  return '<div class="card feature-card" id="fc-boiler">' +
    '<div class="feature-card-head"><span class="feature-index">FUNÇÃO ' + idxNum + '</span>' +
    '<div class="feature-badges"><span class="feature-badge kind-actuator">TERMOSTATO</span>' +
    '<span class="feature-badge kind-driver">Aquecimento Central</span></div></div>' +
    '<div class="row2">' +
      '<div class="field"><label>NOME</label><input id="bl-hw-name" maxlength="23" value="' + esc(b.name || "Caldeira") + '"></div>' +
      '<div class="field"><label>ENDEREÇO I2C LCD 20×4</label><select id="bl-hw-addr">' +
        '<option value="39"' + ((b.lcdAddr || 39) === 39 ? " selected" : "") + '>0x27 (PCF8574 padrão)</option>' +
        '<option value="63"' + (b.lcdAddr === 63 ? " selected" : "") + '>0x3F (PCF8574A)</option>' +
      '</select></div>' +
    '</div>' +
    '<div class="row2">' +
      boilerPinSelect("bl-hw-sda", "LCD SDA (I2C)", i2cPins, b.sda, owner, false) +
      boilerPinSelect("bl-hw-scl", "LCD SCL (I2C)", i2cPins, b.scl, owner, false) +
    '</div>' +
    '<div class="row2" style="grid-template-columns:1fr 1fr 1fr;gap:8px">' +
      boilerPinSelect("bl-hw-dallas", "SONDAS DS18B20 (1-WIRE)", outPins, b.dallas, owner, false) +
      boilerPinSelect("bl-hw-pump", "RELÉ BOMBA", outPins, b.pump, owner, false) +
      boilerPinSelect("bl-hw-heater", "RELÉ RESISTÊNCIA", outPins, b.heater, owner, false) +
    '</div>' +
    '<div class="row2">' +
      boilerPinSelect("bl-hw-btnMenu", "BOTÃO MENU", btnPins, b.btnMenu, owner, true) +
      boilerPinSelect("bl-hw-btnPlus", "BOTÃO MAIS (+)", btnPins, b.btnPlus, owner, true) +
    '</div>' +
    '<div class="row2">' +
      boilerPinSelect("bl-hw-btnMinus", "BOTÃO MENOS (-)", btnPins, b.btnMinus, owner, true) +
      boilerPinSelect("bl-hw-btnPower", "BOTÃO ON/OFF", btnPins, b.btnPower, owner, true) +
    '</div>' +
    '<div class="row2">' +
      '<div class="field"><label>POTÊNCIA RESISTÊNCIA (W)</label><input type="number" id="bl-hw-hw" min="0" max="30000" value="' + (b.heaterWatts ?? 6500) + '"></div>' +
      '<div class="field"><label>POTÊNCIA BOMBA (W)</label><input type="number" id="bl-hw-pw" min="0" max="5000" value="' + (b.pumpWatts ?? 70) + '"></div>' +
    '</div>' +
    '<div class="field"><label>SONDAS 18B20 NO BARRAMENTO (ENDEREÇO ROM)</label>' +
      '<div class="row2">' +
        '<div class="field"><label>SONDA ÁGUA (CALDEIRA)</label><select id="bl-hw-romW">' + boilerProbeOptions(b.romW || "") + '</select></div>' +
        '<div class="field"><label>SONDA RETORNO</label><select id="bl-hw-romR">' + boilerProbeOptions(b.romR || "") + '</select></div>' +
      '</div>' +
      '<div style="display:flex;gap:8px;align-items:center;flex-wrap:wrap">' +
        '<button type="button" class="btn" data-boiler-scan="1">Detetar sondas DS18B20</button>' +
        '<span class="note" id="bl-probes-info" style="margin:0"></span>' +
      '</div>' +
    '</div>' +
    '<div class="note hide" id="bl-hw-warn"></div>' +
    '<div class="feature-card-actions" style="display:flex;gap:8px;flex-wrap:wrap">' +
      '<button type="button" class="btn p" data-boiler-savehw="1">Aplicar pinos e sondas</button>' +
      '<button type="button" class="btn d" data-boiler-del="1">Remover função</button>' +
    '</div></div>';
}

document.addEventListener("click", (ev) => {
  if (ev.target.closest("[data-boiler-cog]")) { boilerOpenModal(); return; }
  if (ev.target.closest("[data-boiler-close]") || ev.target.id === "boiler-modal") { boilerCloseModal(); return; }
  if (ev.target.closest("[data-boiler-toggle]")) { boilerSend({ state: boilerOn ? "OFF" : "ON" }, true); return; }
  const brst = ev.target.closest("[data-boiler-reset]");
  if (brst) {
    if (!armed(brst, "Zerar contadores?")) return;
    boilerSend({ resetEnergy: true }, true);
    return;
  }
  const bscan = ev.target.closest("[data-boiler-scan]");
  if (bscan) {
    if ($("bl-probes-info")) $("bl-probes-info").textContent = "A ler barramento 1-Wire...";
    api("/boiler/scan", { method: "POST" })
      .then(() => setTimeout(() => api("/boilerstate").then((s) => { boilerShow(s, true, true); toast("Leitura 1-Wire concluída", "ok"); }).catch(() => {}), 1100))
      .catch(() => toast("Não foi possível ler o barramento 1-Wire", "err"));
    return;
  }
  const bsave = ev.target.closest("[data-boiler-savehw]");
  if (bsave) {
    const body = {
      name: ($("bl-hw-name").value || "Caldeira").trim(),
      lcdAddr: parseInt($("bl-hw-addr").value, 10) || 39,
      sda: parseInt($("bl-hw-sda").value, 10),
      scl: parseInt($("bl-hw-scl").value, 10),
      dallas: parseInt($("bl-hw-dallas").value, 10),
      pump: parseInt($("bl-hw-pump").value, 10),
      heater: parseInt($("bl-hw-heater").value, 10),
      btnMenu: parseInt($("bl-hw-btnMenu").value, 10),
      btnPlus: parseInt($("bl-hw-btnPlus").value, 10),
      btnMinus: parseInt($("bl-hw-btnMinus").value, 10),
      btnPower: parseInt($("bl-hw-btnPower").value, 10),
      heaterWatts: parseInt($("bl-hw-hw").value, 10) || 6500,
      pumpWatts: parseInt($("bl-hw-pw").value, 10) || 70,
      romW: $("bl-hw-romW").value || "",
      romR: $("bl-hw-romR").value || "",
    };
    api("/boiler/pins", { method: "POST", body: JSON.stringify(body) })
      .then((c) => {
        config = adopt(c);
        renderOverview(); renderPinout(); renderFeatures(); fillNewFeatureForm(); wireFeatureEvents();
        boilerGet();
        toast("Pinos e sondas da caldeira aplicados", "ok");
      })
      .catch((e) => toast(featureError(e), "err"));
    return;
  }
  const bdel = ev.target.closest("[data-boiler-del]");
  if (bdel) {
    if (!armed(bdel, "Confirmar?")) return;
    api("/boiler/remove", { method: "POST" })
      .then(() => readConfig())
      .then((c) => {
        config = adopt(c);
        boilerCloseModal();
        renderOverview(); renderPinout(); renderFeatures(); fillNewFeatureForm(); wireFeatureEvents();
        toast("Aquecimento central removido", "ok");
      })
      .catch(() => toast("Não foi possível remover a caldeira", "err"));
  }
});

document.addEventListener("keydown", (ev) => { if (ev.key === "Escape") boilerCloseModal(); });

document.addEventListener("input", (ev) => {
  const id = ev.target.id;
  if (id === "bl-spH") { $("bl-spHv").textContent = ev.target.value + " °C"; boilerSend({ spHeater: +ev.target.value }); }
  else if (id === "bl-dH") { $("bl-dHv").textContent = ev.target.value + " °C"; boilerSend({ diffHeater: +ev.target.value }); }
  else if (id === "bl-spP") { $("bl-spPv").textContent = ev.target.value + " °C"; boilerSend({ spPump: +ev.target.value }); }
  else if (id === "bl-dP") { $("bl-dPv").textContent = ev.target.value + " °C"; boilerSend({ diffPump: +ev.target.value }); }
  else if (id === "bl-spR") { $("bl-spRv").textContent = Number(ev.target.value).toFixed(1) + " °C"; boilerSend({ spRoom: +ev.target.value }); }
  else if (id === "bl-dR") { $("bl-dRv").textContent = Number(ev.target.value).toFixed(1) + " °C"; boilerSend({ diffRoom: +ev.target.value }); }
});

document.addEventListener("click", (ev) => {
  // The next thermostat heard over ESP-NOW becomes the paired one.
  if (ev.target.id === "bl-unpair") boilerSend({ espNowUnpair: true }, true);
});

document.addEventListener("change", (ev) => {
  if (ev.target.id === "bl-rt") { boilerSend({ roomTemp: +ev.target.value }, true); return; }
  if (ev.target.dataset && ev.target.dataset.blPin) { boilerCheckPinForm(); }
});

setInterval(() => {
  if (typeof config !== "undefined" && config && config.boiler && !document.hidden &&
      Date.now() - boilerBusy > 1500) boilerGet();
}, 3000);
/* ---------------- Ligação ESP-NOW para SHT4x Auto-Detetado -> Aquecimento Central ---------------- */
var thermostatState = null;
var thermostatBusy = 0;
var thermostatTimer = null;

function isThermostatMode() {
  return typeof config !== "undefined" && config && config.boilerSupport === true &&
    Number(config.templateId) === 10 &&
    (config.features || []).some((f) => f.driver === "SHT4X");
}

function thBadgeHtml(s) {
  if (!isThermostatMode()) return "";
  const status = !s
    ? "ESP-NOW a aguardar estado..."
    : (s.boilerOnline
        ? ("ESP-NOW Caldeira OK (" + (s.lastBoilerMac || s.targetMac) + ") · Bomba " +
            (s.boilerPump ? "ON" : "OFF") + " · Água " + (s.boilerWaterTemp != null ? Number(s.boilerWaterTemp).toFixed(1) + "°C" : "--"))
        : (s.lastTxAgoSec >= 0 ? "ESP-NOW TX há " + s.lastTxAgoSec + "s · à espera da Caldeira" : "ESP-NOW ativo · Caldeira"));
  return '<div style="display:flex;align-items:center;justify-content:space-between;gap:8px;flex-wrap:wrap;margin-top:8px;padding-top:8px;border-top:1px solid rgba(128,128,128,.2)">' +
    '<span class="note" id="th-card-link" style="margin:0;font-size:11px">' + esc(status) + '</span>' +
    '<button type="button" class="btn" data-th-open="1" style="padding:5px 10px;font-size:11px">ESP-NOW Caldeira</button></div>';
}

function thermostatSync() {
  if (!isThermostatMode()) { thermostatCloseModal(); thermostatState = null; return; }
  if (!thermostatState) thermostatGet();
}

function thermostatFill(s) {
  if (!s) return;
  const linkCard = $("th-card-link");
  if (linkCard) {
    linkCard.textContent = s.boilerOnline
      ? ("ESP-NOW Caldeira OK (" + (s.lastBoilerMac || s.targetMac) + ") · Bomba " +
          (s.boilerPump ? "ON" : "OFF") + " · Água " + (s.boilerWaterTemp != null ? Number(s.boilerWaterTemp).toFixed(1) + "°C" : "--"))
      : (s.lastTxAgoSec >= 0 ? "ESP-NOW TX há " + s.lastTxAgoSec + "s · à espera da Caldeira" : "ESP-NOW ativo · Caldeira");
  }
  if (!$("th-modal")) return;
  if ($("th-temp")) $("th-temp").textContent = s.temperature != null ? Number(s.temperature).toFixed(1) + " °C" : "Erro SHT4x";
  if ($("th-hum")) $("th-hum").textContent = s.humidity != null ? Number(s.humidity).toFixed(1) + " %" : "—";
  if ($("th-mac")) $("th-mac").textContent = (s.ownMac || "—") + " · Canal " + (s.wifiChannel || 0);
  if ($("th-link")) {
    $("th-link").textContent = s.boilerOnline
      ? "Ligado à Caldeira (" + (s.lastBoilerMac || s.targetMac) + ") · ACK há " + s.lastAckAgoSec + "s · " +
        (s.boilerOn ? ("Caldeira ON · Bomba " + (s.boilerPump ? "ON" : "OFF") + " · Res " + (s.boilerHeater ? "ON" : "OFF")) : "Caldeira STANDBY")
      : (s.lastTxAgoSec >= 0 ? "Enviado há " + s.lastTxAgoSec + "s (" + s.txCount + " pct) · à espera de ACK da Caldeira" : "A aguardar envio ESP-NOW");
  }
  const macEl = $("th-tmac");
  if (macEl && document.activeElement !== macEl) macEl.value = s.targetMac || "FF:FF:FF:FF:FF:FF";
  const chEl = $("th-ch");
  if (chEl && document.activeElement !== chEl) chEl.value = s.channel || 0;
  const ivEl = $("th-iv");
  if (ivEl && document.activeElement !== ivEl) ivEl.value = s.sendIntervalSec ?? 10;
  const offEl = $("th-off");
  if (offEl && document.activeElement !== offEl) offEl.value = Number(s.tempOffset ?? 0).toFixed(1);
  const spEl = $("th-sp"), spLbl = $("th-spv");
  if (spEl && document.activeElement !== spEl) spEl.value = s.spRoom ?? 21;
  if (spLbl) spLbl.textContent = Number(s.spRoom ?? 21).toFixed(1) + " °C";
  if ($("th-syncsp")) $("th-syncsp").checked = !!s.syncSetpoint;
  const lockBtn = $("th-lockmac");
  if (lockBtn) {
    const canLock = s.lastBoilerMac && s.broadcast;
    lockBtn.classList.toggle("hide", !canLock);
    if (canLock) lockBtn.dataset.mac = s.lastBoilerMac;
  }
}

async function thermostatGet() {
  const reqAt = Date.now();
  try {
    const s = await api("/thermostatstate");
    if (thermostatBusy > reqAt) return;
    thermostatState = s;
    thermostatFill(s);
  } catch (e) {
    if ($("th-msg")) $("th-msg").textContent = "Sem resposta do serviço ESP-NOW.";
  }
}

function thermostatSend(o, now) {
  clearTimeout(thermostatTimer);
  thermostatBusy = Date.now();
  const go = async () => {
    thermostatBusy = Date.now();
    try {
      const s = await api("/thermostat/set", { method: "POST", body: JSON.stringify(o) });
      thermostatState = s;
      thermostatFill(s);
    } catch (e) {
      if ($("th-msg")) $("th-msg").textContent = "Não foi possível atualizar a ligação ESP-NOW.";
    } finally {
      setTimeout(() => { thermostatBusy = 0; }, 400);
    }
  };
  if (now) go(); else thermostatTimer = setTimeout(go, 120);
}

function thermostatOpenModal() {
  if ($("th-modal")) return;
  const bg = document.createElement("div");
  bg.className = "modal-bg";
  bg.id = "th-modal";
  bg.innerHTML =
    '<div class="modal" role="dialog" aria-modal="true" aria-label="ESP-NOW Termostato">' +
    '<div class="modal-head"><b>SHT4x ⇄ Aquecimento Central (ESP-NOW)</b>' +
    '<button type="button" class="modal-x" data-th-close="1" aria-label="Fechar">×</button></div>' +
    '<div class="row2" style="margin-bottom:10px">' +
      '<div class="card" style="padding:12px"><div class="sub" style="margin:0 0 4px">TEMPERATURA SALA (SHT4x)</div><b style="font-size:22px" id="th-temp">—</b></div>' +
      '<div class="card" style="padding:12px"><div class="sub" style="margin:0 0 4px">HUMIDADE RELATIVA</div><b style="font-size:22px" id="th-hum">—</b></div>' +
    '</div>' +
    '<div class="card" style="padding:10px 12px;margin-bottom:10px">' +
      '<div class="sub" style="margin:0 0 2px">MAC DESTE ESP32 & CANAL WI-FI</div>' +
      '<div style="font:600 12px/1.4 ui-monospace,monospace" id="th-mac">—</div>' +
      '<div class="sub" style="margin:8px 0 2px">ESTADO DA LIGAÇÃO COM A CALDEIRA</div>' +
      '<div class="note" id="th-link" style="margin:0">—</div>' +
      '<div style="display:flex;gap:8px;flex-wrap:wrap;margin-top:8px">' +
        '<button type="button" class="btn p" data-th-sendnow="1">Enviar Temperatura Agora</button>' +
        '<button type="button" class="btn hide" id="th-lockmac" data-th-lockmac="1">Fixar MAC da Caldeira (Unicast)</button>' +
      '</div>' +
    '</div>' +
    '<div class="row2">' +
      '<div class="field"><label>MAC DA CALDEIRA</label><input id="th-tmac" maxlength="17" value="FF:FF:FF:FF:FF:FF" placeholder="FF:FF:FF:FF:FF:FF"></div>' +
      '<div class="field"><label>CANAL WI-FI ESP-NOW</label><select id="th-ch">' +
        '<option value="0">Automático (canal Wi-Fi)</option>' +
        [1,2,3,4,5,6,7,8,9,10,11,12,13].map((c) => '<option value="' + c + '">Canal ' + c + '</option>').join("") +
      '</select></div>' +
    '</div>' +
    '<div class="row2">' +
      '<div class="field"><label>INTERVALO DE ENVIO (s)</label><input type="number" id="th-iv" min="2" max="300" value="10"></div>' +
      '<div class="field"><label>OFFSET CALIBRAÇÃO (°C)</label><input type="number" id="th-off" min="-5" max="5" step="0.1" value="0.0"></div>' +
    '</div>' +
    '<div class="field"><label>SETPOINT SALA <span id="th-spv">21.0 °C</span></label>' +
    '<input type="range" id="th-sp" min="16" max="30" step="0.5" value="21.0"></div>' +
    '<label class="f-check" style="margin-bottom:8px"><input type="checkbox" id="th-syncsp"> Enviar também este Setpoint Sala para a Caldeira via ESP-NOW</label>' +
    '<div style="display:flex;gap:8px;justify-content:flex-end;margin-top:6px">' +
      '<button type="button" class="btn p" data-th-save="1">Guardar Ligação ESP-NOW</button>' +
    '</div>' +
    '<div class="note err" id="th-msg"></div></div>';
  document.body.appendChild(bg);
  if (thermostatState) thermostatFill(thermostatState); else thermostatGet();
}

function thermostatCloseModal() {
  const m = $("th-modal");
  if (m) m.remove();
}

document.addEventListener("click", (ev) => {
  if (ev.target.closest("[data-th-open]")) { thermostatOpenModal(); return; }
  if (ev.target.closest("[data-th-close]") || ev.target.id === "th-modal") { thermostatCloseModal(); return; }
  if (ev.target.closest("[data-th-sendnow]")) {
    api("/thermostat/send", { method: "POST" })
      .then((s) => { thermostatState = s; thermostatFill(s); toast("Temperatura enviada para a Caldeira via ESP-NOW", "ok"); })
      .catch(() => toast("Não foi possível enviar via ESP-NOW", "err"));
    return;
  }
  const lockBtn = ev.target.closest("[data-th-lockmac]");
  if (lockBtn && lockBtn.dataset.mac) {
    thermostatSend({ targetMac: lockBtn.dataset.mac }, true);
    toast("MAC da Caldeira fixado (" + lockBtn.dataset.mac + ")", "ok");
    return;
  }
  if (ev.target.closest("[data-th-save]")) {
    thermostatSend({
      targetMac: ($("th-tmac").value || "FF:FF:FF:FF:FF:FF").trim(),
      channel: parseInt($("th-ch").value, 10) || 0,
      sendIntervalSec: parseInt($("th-iv").value, 10) || 10,
      tempOffset: parseFloat($("th-off").value) || 0,
      syncSetpoint: $("th-syncsp").checked,
      spRoom: parseFloat($("th-sp").value) || 21,
    }, true);
    toast("Ligação ESP-NOW guardada", "ok");
  }
});

document.addEventListener("keydown", (ev) => { if (ev.key === "Escape") thermostatCloseModal(); });

document.addEventListener("input", (ev) => {
  if (ev.target.id === "th-sp") {
    if ($("th-spv")) $("th-spv").textContent = Number(ev.target.value).toFixed(1) + " °C";
    thermostatSend({ spRoom: +ev.target.value });
  }
});

document.addEventListener("change", (ev) => {
  if (ev.target.id === "th-syncsp") { thermostatSend({ syncSetpoint: ev.target.checked }, true); }
});

setInterval(() => {
  if (typeof config !== "undefined" && config && isThermostatMode() && !document.hidden &&
      Date.now() - thermostatBusy > 1500) thermostatGet();
}, 3000);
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
  { k: "rate2", n: "cheias", u: " kWh", d: 1 },
  { k: "rate3", n: "ponta", u: " kWh", d: 1 },
];
const TARIFF = { 1: "vazio", 2: "cheias", 3: "ponta" };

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
  { k: "rate2", n: "Cheias", t: 2 },
  { k: "rate3", n: "Ponta", t: 3 },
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
    metric(Math.round(imp), "W", "importado", imp > 0 ? "hot" : "") +
    '<div class="metric health">' +
      '<b class="' + (bad ? "red" : "grn") + '">' + (bad ? "!" : "OK") + "</b>" +
      '<span>' + esc(bad || "medidor") + "</span></div>" +
    metric(Math.round(exp), "W", "exportado", exporting ? "grn" : "") +
    "</div>";

  const periods = TARIFF_PERIODS.filter((p) => o[p.k] != null);
  // Contracted power beside the real reading, as the meter's own panel shows it:
  // the pair only means something read together.
  const contracted = o.demandControlT1 != null || o.demandControlT2 != null || o.demandControlT3 != null;
  const periodBlock = periods.length
    ? '<div class="sub">Contrato e leituras</div>' +
      '<div class="period head"><i></i><span></span>' +
      (contracted ? "<em>contratado</em>" : "") + "<b>consumo real</b></div>" +
      periods.map((p) => {
        const limit = o["demandControlT" + p.t];
        return '<div class="period' + (o.tarif === p.t ? " now" : "") + '">' +
          '<i></i><span>' + p.n + "</span>" +
          (contracted ? "<em>" + (limit != null ? Number(limit).toFixed(1) + " kVA" : "—") + "</em>" : "") +
          '<b>' + Number(o[p.k]).toFixed(3) + "<small> kWh</small></b></div>";
      }).join("")
    : "";

  const totals = fieldRows(o, TOTALS_FIELDS);
  const advanced = fieldRows(o, ADVANCED_FIELDS);
  const phases = phaseRows(o);

  return '<div class="card energy"><h4>' + esc(f.name) +
    (o.tarif != null ? '<span class="chip">' + esc(TARIFF[o.tarif] || o.tarif) + "</span>" : "") +
    "</h4>" +
    // Kept for the live handler, which addresses the card by this id.
    '<span class="hide" id="sv-' + esc(f.id) + '"></span>' +
    head +
    '<div class="note" style="margin:0 0 10px">' +
      (exporting ? "a exportar para a rede" : imp > 0 ? "a consumir da rede" : "sem trânsito") +
    "</div>" +
    periodBlock +
    (totals ? '<div class="sub">Acumulado</div>' + totals : "") +
    (advanced ? '<div class="sub">Instantâneo</div>' + advanced : "") +
    (phases ? '<div class="sub">Por fase</div>' + phases : "") +
    (o.dateTime ? '<div class="note">leitura de ' + esc(o.dateTime) + "</div>" : "") +
    (f.driver === "PZEM_004T_V03"
      ? '<div class="btns" style="margin-top:10px">' +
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

/* Numeric readings deserve the width; binary states do not. */
const MEASURE_DRIVERS = ["LTR303", "HCSR04", "LD2410", "LD2420", "LD2412", "TMF882X", "LDC1612", "TOFSENSE"];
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

function renderPinout() {
  const usable = config.usablePins || [];
  const inputOnly = config.inputOnlyPins || [];
  const used = {};
  for (const f of config.features || []) {
    for (const o of f.outputs || []) used[o] = { n: f.name, k: "out" };
    for (const i of f.inputs || []) used[i] = { n: f.name, k: "in" };
  }
  if (config.ledStrip && config.ledStrip.pin != null) used[config.ledStrip.pin] = { n: config.ledStrip.name, k: "out" };
  if (config.boiler) {
    const b = config.boiler, bn = b.name || "Caldeira";
    if (b.pump >= 0) used[b.pump] = { n: bn + " (Bomba)", k: "out" };
    if (b.heater >= 0) used[b.heater] = { n: bn + " (Resistência)", k: "out" };
    if (b.dallas >= 0) used[b.dallas] = { n: bn + " (DS18B20)", k: "in" };
    if (b.btnMenu >= 0) used[b.btnMenu] = { n: bn + " (Menu)", k: "in" };
    if (b.btnPlus >= 0) used[b.btnPlus] = { n: bn + " (+)", k: "in" };
    if (b.btnMinus >= 0) used[b.btnMinus] = { n: bn + " (-)", k: "in" };
    if (b.btnPower >= 0) used[b.btnPower] = { n: bn + " (ON/OFF)", k: "in" };
  }
  const all = usable.concat(inputOnly).sort((a, b) => a - b);
  const half = Math.ceil(all.length / 2);
  const draw = (pins, right) => pins.map((p) => {
    const u = used[p];
    const only = inputOnly.indexOf(p) >= 0;
    const pinState = u ? u.k : "free";
    const tag = pinState === "out" ? '<span class="tag t-out">SAÍDA</span>' :
      pinState === "in" ? '<span class="tag t-in">ENTRADA</span>' : '<span class="tag t-free">LIVRE</span>';
    const what = u ? esc(u.n) : (only ? "livre · só entrada" : "livre");
    return '<div class="pin pin-' + pinState + (right ? " r" : "") + '"><span class="n">GPIO' + p + '</span>' +
      '<span class="u">' + what + "</span>" + tag + "</div>";
  }).join("");
  $("pin-left").innerHTML = draw(all.slice(0, half), false);
  $("pin-right").innerHTML = draw(all.slice(half), true);
  $("pin-board").textContent = config.backupVariant || config.mcu || "—";
  $("pin-mcu").textContent = (usable.length + inputOnly.length) + " pinos";
  $("tpl-btns").innerHTML = TEMPLATES.filter(templateOffered).map((t) =>
    '<button class="btn" data-tpl="' + t.v + '">' + esc(t.n) + "</button>").join("");
}

/* Which feature drives a given pin, ignoring the one being edited. Every pin
   stays on the menu — an occupied one is named, not hidden, so it is obvious
   what has to be freed first. */
const I2C_SHARED_DRIVERS = ["SHT4X", "LTR303", "TMF882X", "LDC1612"];
const isI2cShared = (f) => !!(f && I2C_SHARED_DRIVERS.indexOf(String(f.driver || "")) >= 0);
function pinOwners(selfId, selfIsI2c) {
  const owner = {};
  for (const o of config.features || []) {
    if (o.id === selfId) continue;
    if (selfIsI2c && isI2cShared(o)) continue;
    for (const p of o.outputs || []) owner[p] = o.name;
    for (const p of o.inputs || []) owner[p] = o.name;
  }
  if (config.ledStrip) [].concat(config.ledStrip.pins || config.ledStrip.pin).forEach((p) => { if (p != null) owner[p] = config.ledStrip.name; });
  if (config.boiler && selfId !== "__boiler__") {
    const b = config.boiler, bn = b.name || "Caldeira";
    [b.dallas, b.pump, b.heater, b.btnMenu, b.btnPlus, b.btnMinus, b.btnPower].forEach((p) => { if (p >= 0 && p !== 255) owner[p] = bn; });
    if (b.sda >= 0 && b.sda !== 32) owner[b.sda] = bn;
    if (b.scl >= 0 && b.scl !== 33) owner[b.scl] = bn;
  }
  return owner;
}

function pinSelect(f, fi, kind, slot, current, owner) {
  const pins = (config.usablePins || []).slice();
  if (current != null && current >= 0 && pins.indexOf(current) < 0) pins.push(current);
  if (isI2cShared(f)) {
    (f.inputs || []).forEach((p) => { if (p != null && p >= 0 && pins.indexOf(p) < 0) pins.push(p); });
  }
  pins.sort((a, b) => a - b);
  const opts = pins.map((p) =>
    '<option value="' + p + '"' + (p === current ? " selected" : "") + ">GPIO" + p +
    (owner[p] ? " · ocupado (" + esc(owner[p]) + ")" : "") + "</option>").join("");
  return '<select data-pin="' + kind + '" data-i="' + fi + '" data-k="' + slot + '">' + opts + "</select>";
}

/* Editable wiring. The device refuses a pin it cannot give away, so a clash is
   flagged here rather than letting the save look like it worked. */
/* An actuator's relay outputs: «Nenhuma» (virtual) or a GPIO this board can
   drive, one select per relay it needs. Shown even when it has none, so a
   virtual function can be given a relay and a relay function made virtual. */
function outputSelect(f, fi, slot, current, owner) {
  const opts = outputPins().map((p) =>
    '<option value="' + p + '"' + (p === current ? " selected" : "") + ">GPIO" + p +
    (owner[p] ? " · ocupado (" + esc(owner[p]) + ")" : "") + "</option>").join("");
  const none = current == null ? NO_OUTPUT.replace("<option ", "<option selected ") : NO_OUTPUT;
  return '<select data-pin="out" data-i="' + fi + '" data-k="' + slot + '">' + none + opts + "</select>";
}
function outputBlock(f, i, owner) {
  const outs = f.outputs || [];
  const n = Math.max(relayCount(f.driver), outs.length);
  const slots = [];
  for (let k = 0; k < n; k++) slots.push(outs[k] == null ? null : outs[k]);
  return '<div class="field"><label>SAÍDAS (relé)' + (n > 1 ? " · descer, subir" : "") + "</label>" +
    '<div class="row2" style="grid-template-columns:repeat(' + Math.min(n, 3) + ',1fr)">' +
    slots.map((p, k) => outputSelect(f, i, k, p, owner)).join("") + "</div></div>";
}

function pinEditor(f, i) {
  const outs = (f.outputs || []).filter((p) => p != null);
  const ins = f.inputs || [];
  if (!outs.length && !ins.length && !isActuator(f)) return "";
  const owner = pinOwners(f.id, isI2cShared(f));
  const block = (label, kind, pins) => !pins.length ? "" :
    '<div class="field"><label>' + label + "</label>" +
    '<div class="row2" style="grid-template-columns:repeat(' + Math.min(pins.length, 3) + ',1fr)">' +
    pins.map((p, k) => pinSelect(f, i, kind, k, p, owner)).join("") + "</div></div>";
  // The edit cards' own pins count too: an output on this function's input.
  const mine = {};
  ins.forEach((p) => { mine[p] = (mine[p] || 0) + 1; });
  outs.forEach((p) => { mine[p] = (mine[p] || 0) + 1; });
  const twice = Object.keys(mine).filter((p) => mine[p] > 1);
  const clashes = outs.concat(ins).filter((p) => owner[p]);
  const warn = clashes.length
    ? '<div class="note err">GPIO' + clashes.join(", GPIO") + " já " +
      (clashes.length > 1 ? "estão a ser usados" : "está a ser usado") +
      " por <b>" + esc(owner[clashes[0]]) + "</b>. O dispositivo recusa a alteração até libertares " +
      (clashes.length > 1 ? "esses pinos" : "esse pino") + ".</div>"
    : "";
  const self = twice.length
    ? '<div class="note err">GPIO' + twice.join(", GPIO") + " está escolhido mais de uma vez nesta função: " +
      "cada entrada e cada saída precisa do seu pino.</div>"
    : "";
  return (isActuator(f) ? outputBlock(f, i, owner) : block("SAÍDAS (relé)", "out", outs)) +
    block("ENTRADAS (botão/sensor)", "in", ins) + warn + self;
}

/* How the physical input behaves. An omitted value preserves the current
   driver; an explicit value is validated against the actuator family. Keep a
   one-button cover on mode 2 because changing its topology also needs another
   input pin. */
const INPUT_MODES = [
  { v: 0, n: "botão de pressão (momentâneo)" },
  { v: 1, n: "interruptor (mantém posição)" },
];
const COVER_SINGLE_MODE = { v: 2, n: "botão único (rodar / parar)" };
function inputModes(f) {
  const driver = String(f.driver || "");
  if (driver === "COVER_SINGLE_PUSH") return [COVER_SINGLE_MODE];
  if (driver.indexOf("COVER_DUAL") === 0) return INPUT_MODES;
  if (driver === "GARAGE_PUSH" || driver === "GARDEN_VALVE") return [];
  return INPUT_MODES;
}
function inputModeField(f, i) {
  if (!isActuator(f) || f.inputMode == null) return "";
  const modes = inputModes(f);
  if (!modes.length) return "";
  const opts = modes.map((m) =>
    '<option value="' + m.v + '"' + (m.v === f.inputMode ? " selected" : "") + ">" +
    m.n + "</option>").join("");
  return '<div class="field"><label>MODO DE ENTRADA</label>' +
    '<select data-f="inputMode" data-i="' + i + '" data-num="1">' + opts + "</select></div>";
}

function featureKind(f) {
  if (isCover(f)) return { label: "ESTORE", cls: "kind-cover" };
  if (isActuator(f)) return { label: "ATUADOR", cls: "kind-actuator" };
  return { label: "SENSOR", cls: "kind-sensor" };
}

/* The logger settings are the inverter's wiring: edited in place, checked on
   change, sent with the rest of the configuration on save. */
function deyeEditor(f, i) {
  const attr = (k) => 'data-f="' + k + '" data-i="' + i + '"';
  return '<div class="row2"><div class="field"><label>IP OU NOME DO LOGGER</label>' +
    '<input maxlength="63" ' + attr("deyeHost") + ' value="' + esc(f.deyeHost || "") + '"></div>' +
    '<div class="field"><label>Nº DE SÉRIE DO LOGGER</label>' +
    '<input inputmode="numeric" maxlength="10" ' + attr("deyeSerial") + ' value="' + esc(f.deyeSerial || "") + '"></div></div>' +
    '<div class="row2" style="grid-template-columns:1fr 1fr 1fr"><div class="field"><label>MODELO</label>' +
    "<select " + attr("deyeModel") + ">" +
    '<option value="3P"' + (f.deyeModel !== "1P" ? " selected" : "") + ">Trifásico (…LP3)</option>" +
    '<option value="1P"' + (f.deyeModel === "1P" ? " selected" : "") + ">Monofásico (…LP1)</option></select></div>" +
    '<div class="field"><label>ENDEREÇO MODBUS</label>' +
    '<input type="number" min="1" max="247" ' + attr("deyeSlaveId") + ' value="' + esc(f.deyeSlaveId || 1) + '"></div>' +
    '<div class="field"><label>INTERVALO (s)</label>' +
    '<input type="number" min="10" max="3600" ' + attr("deyeInterval") + ' value="' + Math.round((f.delayRead || 30000) / 1000) + '"></div></div>' +
    '<p class="note" style="margin:0 2px 10px">O número de série é o que está impresso no logger Solarman. ' +
    "Sem resposta, confirma o IP e o número de série.</p>";
}
const DEYE_FIELDS = { deyeHost: "host", deyeSerial: "serial", deyeModel: "model", deyeSlaveId: "slave", deyeInterval: "interval" };

/* The Bluetooth reader: the logger is found by its address, or by scanning
   when that is empty. Read-and-disconnect is the default because the stick
   takes one Bluetooth client at a time and the Deye app needs it too. */
// A presence sensor can switch outputs of this same device by itself, with no
// broker or cloud in between. Only lights and switches are offered: presence
// must never move a cover, a gate or a valve.
const PRESENCE_DRIVERS = ["PIR", "LD2410", "LD2420", "LD2412"];
const MOTION_MAX_OUTPUTS = 4;
function motionTargets() {
  return (config.features || []).filter((o) => isActuator(o) && o.id && /^(LIGHT|SWITCH)_/.test(String(o.driver)));
}
function motionEditor(f, i) {
  const outs = motionTargets();
  const chosen = Array.isArray(f.motionOutputs) ? f.motionOutputs : [];
  if (!outs.length) {
    return '<p class="note" style="margin:0 2px 10px">Este dispositivo não tem luzes nem interruptores que este sensor possa ligar.</p>';
  }
  const full = chosen.length >= MOTION_MAX_OUTPUTS;
  return '<div class="field"><label>AO DETETAR PRESENÇA, LIGAR</label>' +
    outs.map((o) => {
      const on = chosen.indexOf(o.id) >= 0;
      return '<label class="f-check"><input type="checkbox" data-f="motionOutput" data-i="' + i +
        '" data-out="' + esc(o.id) + '"' + (on ? " checked" : "") + (!on && full ? " disabled" : "") + '> ' + esc(o.name) + '</label>';
    }).join("") + '</div>' +
    '<div class="field"><label>DESLIGAR AO FIM DE (segundos sem presença, 0 = não desligar)</label>' +
    '<input type="number" min="0" max="86400" data-f="motionOffDelay" data-i="' + i + '" value="' + (f.motionOffDelay || 0) + '"></div>' +
    '<p class="note" style="margin:0 2px 10px">Funciona no próprio dispositivo, sem rede nem cloud. ' +
    'Só desliga o que foi este sensor a ligar: uma luz que já estava acesa fica como estava. Até ' + MOTION_MAX_OUTPUTS + ' saídas.</p>';
}

// The LD2410 / LD2412's own tuning, kept in the radar's flash. Every field
// starts as «Não mexer»: the radar keeps what it has. The firmware reads the
// radar at start-up (radarReported) and writes only what differs.
const RADAR_DRIVERS = ["LD2410", "LD2412"];
const RADAR_PRESETS = [["", "Não mexer"], ["normal", "Normal (de fábrica)"],
  ["sensitive", "Sensível (limiares −5)"], ["outdoor", "Exterior (+10 a partir de 4,5 m)"]];
function radarMetres(gate, cm) {
  return (gate * cm / 100).toLocaleString("pt-PT", { minimumFractionDigits: 2, maximumFractionDigits: 2 }) + " m";
}
function radarEditor(f, i) {
  const r = f.radarReported;
  if (!r) return "";
  const cm = r.gateCm || 75;
  const attr = (k) => 'data-f="' + k + '" data-i="' + i + '"';
  const gateSet = f.radarMaxGate > 0 ? f.radarMaxGate : 0;
  const nowRange = r.read ? " (agora " + radarMetres(r.maxMovingGate, cm) + ")" : "";
  let range = '<option value="0"' + (gateSet ? "" : " selected") + ">Não mexer" + nowRange + "</option>";
  for (let g = r.minMaxGate || 2; g <= (r.maxMaxGate || 8); g++) {
    range += '<option value="' + g + '"' + (g === gateSet ? " selected" : "") + ">" + radarMetres(g, cm) + "</option>";
  }
  const idleSet = f.radarIdle != null && f.radarIdle >= 0;
  const presets = f.driver === "LD2410" ?
    '<div class="field"><label>SENSIBILIDADE</label><select ' + attr("radarPreset") + ">" +
    RADAR_PRESETS.map((p) => '<option value="' + p[0] + '"' + ((f.radarPreset || "") === p[0] ? " selected" : "") + ">" + p[1] + "</option>").join("") +
    "</select></div>" : "";
  let html = '<div class="row2"><div class="field"><label>ALCANCE MÁXIMO</label><select data-num="1" ' + attr("radarMaxGate") + ">" + range + "</select></div>" +
    '<div class="field"><label>TEMPO SEM PRESENÇA (s, vazio = não mexer)</label>' +
    '<input type="number" min="0" max="65535" ' + attr("radarIdle") + ' placeholder="' + (r.read ? "agora " + r.idle + " s" : "não mexer") + '" value="' + (idleSet ? f.radarIdle : "") + '"></div></div>' +
    presets +
    '<div class="field"><label class="f-check"><input type="checkbox" ' + attr("radarAdvanced") + (f.radarAdvanced ? " checked" : "") + (r.read || f.radarAdvanced ? "" : " disabled") +
    "> Avançado: limiares por zona</label></div>";
  if (f.radarAdvanced) {
    const gates = r.gates || 9;
    const move = Array.isArray(f.radarMove) ? f.radarMove : (r.move || []);
    const still = Array.isArray(f.radarStill) ? f.radarStill : (r.still || []);
    let rows = "";
    for (let g = 0; g < gates; g++) {
      const cell = (k, v) => '<input type="number" min="0" max="100" data-f="radarGate" data-i="' + i + '" data-g="' + g + '" data-k="' + k + '" value="' + (v != null ? v : 0) + '">';
      rows += '<div class="row2" style="grid-template-columns:1.2fr 1fr 1fr;align-items:center"><span class="note" style="margin:0">' +
        radarMetres(g, cm) + " – " + radarMetres(g + 1, cm) + "</span>" + cell("move", move[g]) + cell("still", still[g]) + "</div>";
    }
    html += '<div class="field"><label>LIMIAR POR ZONA (0–100: movimento · parado; mais alto = menos sensível)</label>' + rows + "</div>";
  }
  html += '<p class="note" style="margin:0 2px 10px">' + (r.read ?
    "O radar tem agora: alcance " + radarMetres(r.maxMovingGate, cm) + ", " + r.idle + " s sem presença" +
    (r.move ? ", limiares de movimento " + r.move.join("/") + ", parado " + r.still.join("/") : "") + ". " :
    "O radar ainda não respondeu à leitura da configuração. ") +
    "Só é escrito no radar o que for diferente do que ele já tem.</p>";
  return html;
}

function deyeBleEditor(f, i) {
  const attr = (k) => 'data-f="' + k + '" data-i="' + i + '"';
  return '<div class="row2"><div class="field"><label>ENDEREÇO BLUETOOTH DO LOGGER</label>' +
    '<input maxlength="17" placeholder="vazio = procurar" autocomplete="off" ' + attr("deyeBleAddress") + ' value="' + esc(f.deyeBleAddress || "") + '"></div>' +
    '<div class="field"><label>NOME DO LOGGER (OPCIONAL)</label>' +
    '<input maxlength="31" placeholder="ex: nº de série do logger" autocomplete="off" ' + attr("deyeBleName") + ' value="' + esc(f.deyeBleName || "") + '"></div></div>' +
    '<div class="row2" style="grid-template-columns:1fr 1fr 1fr"><div class="field"><label>MODELO</label>' +
    "<select " + attr("deyeBleModel") + ">" +
    '<option value="3P"' + (f.deyeModel !== "1P" ? " selected" : "") + ">Trifásico (…LP3)</option>" +
    '<option value="1P"' + (f.deyeModel === "1P" ? " selected" : "") + ">Monofásico (…LP1)</option></select></div>" +
    '<div class="field"><label>ENDEREÇO MODBUS</label>' +
    '<input type="number" min="1" max="247" ' + attr("deyeBleSlaveId") + ' value="' + esc(f.deyeSlaveId || 1) + '"></div>' +
    '<div class="field"><label>INTERVALO (s)</label>' +
    '<input type="number" min="10" max="3600" ' + attr("deyeBleInterval") + ' value="' + Math.round((f.delayRead || 30000) / 1000) + '"></div></div>' +
    '<div class="field"><label>LIGAÇÃO AO LOGGER</label><select ' + attr("deyeBleKeep") + ">" +
    '<option value="read"' + (f.deyeBleKeep ? "" : " selected") + ">Ler e desligar (a app Deye continua a funcionar)</option>" +
    '<option value="keep"' + (f.deyeBleKeep ? " selected" : "") + ">Manter ligado (a app e a cloud Deye deixam de atualizar)</option></select></div>" +
    '<p class="note" style="margin:0 2px 10px">O logger só aceita uma ligação Bluetooth de cada vez. ' +
    "Sem resposta, fecha a app Deye no telemóvel e confirma que a placa está perto do logger.</p>";
}
const DEYE_BLE_FIELDS = { deyeBleAddress: "address", deyeBleName: "name", deyeBleModel: "model", deyeBleSlaveId: "slave", deyeBleInterval: "interval", deyeBleKeep: "keep" };

// The firmware sets knxFull on a feature whose KNX group addresses did not fit
// in the KNX library's table (16 features with distinct lines and areas).
const KNX_FULL_NOTE = '<p class="note err" style="margin:6px 2px 0">' +
  'O KNX desta função não ficou ativo: a placa já ouve o máximo de endereços KNX. ' +
  'Põe as funções na mesma área e linha, ou tira o KNX a uma delas, e reinicia.</p>';

function renderFeatures() {
  const feats = config.features || [];
  const led = config.ledStrip || null;
  const hasBoiler = !!config.boiler;
  const unsupported = config.unsupportedFeatures || [];
  const total = feats.length + (led ? 1 : 0) + (hasBoiler ? 1 : 0) + unsupported.length;
  const bCard = (hasBoiler && typeof boilerCard === "function") ? boilerCard(total - unsupported.length - (led ? 1 : 0)) : "";
  $("feat-count").textContent = total + (total === 1 ? " função" : " funções");
  const ledCard = !led ? "" :
    '<div class="card feature-card">' +
    '<div class="feature-card-head"><span class="feature-index">FUNÇÃO ' + (total - unsupported.length) + '</span>' +
    '<div class="feature-badges"><span class="feature-badge kind-driver">Fita LED</span></div></div>' +
    '<div class="field"><label>NOME</label><input value="' + esc(led.name) + '" disabled></div>' +
    '<div class="row2"><div class="field"><label>PINO DE DADOS</label><input value="GPIO' + esc(led.pin) + '" disabled></div>' +
    '<div class="field"><label>LEDS</label><input value="' + esc(led.leds) + '" disabled></div></div>' +
    '<div class="field"><label>ENDEREÇO KNX (área / linha / membro)</label><div class="row2" style="grid-template-columns:1fr 1fr 1fr">' +
    '<input type="number" min="0" max="31" data-led-knx="area" value="' + (led.area || 0) + '">' +
    '<input type="number" min="0" max="7" data-led-knx="line" value="' + (led.line || 0) + '">' +
    '<input type="number" min="0" max="255" data-led-knx="member" value="' + (led.member || 0) + '"></div>' +
    '<p class="note" style="margin:6px 2px 0">Liga/desliga a fita e devolve o estado ao bus. 0 / 0 / 0 = sem KNX.</p>' +
    (led.knxFull ? KNX_FULL_NOTE : "") + '</div>' +
    '<p class="note" style="margin:0 2px 10px">Liga e desliga-se no mosaico da Visão geral; a rodinha desse mosaico abre a cor, o brilho e os efeitos. ' +
    'Para mudar o pino, remove a função e cria-a de novo.</p>' +
    '<div class="feature-card-actions"><button class="btn d" data-led-del="1">Remover função</button></div></div>';
  const unsupportedCards = unsupported.map((f, i) => unsupportedCard(f, total - unsupported.length + i + 1)).join("");
  $("feat-list").innerHTML = (feats.length || led || hasBoiler || unsupported.length) ? feats.map((f, i) => {
    const cover = isCover(f);
    const kind = featureKind(f);
    const hasState = hasBinaryFunctionState(f);
    const stateOn = hasState && (parseInt(f.state, 10) || 0) > 0;
    const stateBadge = hasState ? '<span class="feature-badge feature-state ' + (stateOn ? "on" : "off") +
      '" id="fs-' + esc(f.id) + '">' + (stateOn ? "LIGADO" : "DESLIGADO") + "</span>" : "";
    return '<div class="card feature-card' + (stateOn ? " on" : "") + '" id="fc-' + esc(f.id) + '" data-fi="' + i + '">' +
      '<div class="feature-card-head"><span class="feature-index">FUNÇÃO ' + (i + 1) + '</span>' +
      '<div class="feature-badges">' + stateBadge + '<span class="feature-badge ' + kind.cls + '">' + kind.label + '</span>' +
      '<span class="feature-badge kind-driver">' + esc(driverLabel(f.driver)) + '</span></div></div>' +
      '<div class="field"><label>NOME</label><input data-f="name" data-i="' + i + '" maxlength="23" value="' + esc(f.name) + '"></div>' +
      inputModeField(f, i) +
      pinEditor(f, i) +
      (cover ? '<div class="row2"><div class="field"><label>SUBIDA (s)</label>' +
        '<input type="number" min="1" max="300" data-f="upCourseTime" data-i="' + i + '" value="' + (f.upCourseTime || 0) + '"></div>' +
        '<div class="field"><label>DESCIDA (s)</label>' +
        '<input type="number" min="1" max="300" data-f="downCourseTime" data-i="' + i + '" value="' + (f.downCourseTime || 0) + '"></div></div>' : "") +
      (f.driver === "LDC1612" ?
        // The coil counts turns of a target; it cannot know what ran through the
        // meter before it was fitted. Typing the dial's own reading here is what
        // makes the total mean something, and it is the one field that must be
        // editable after installation.
        // Two fields because the dial has two registers, in two colours. A single
        // field in m3 asked people to divide the red digits by a thousand in their
        // head, and the note telling them to copy every digit contradicted the
        // unit on the label — so a reading of 400 m3 and 450 L was entered as
        // 400450 m3, a thousandfold error that looks perfectly reasonable.
        '<div class="row2"><div class="field"><label>M³ · DÍGITOS PRETOS</label>' +
        '<input type="number" step="1" min="0" data-f="waterCubicWhole" data-i="' + i + '"' +
        ' value="' + Math.floor((f.waterLiters || 0) / 1000) + '"></div>' +
        '<div class="field"><label>LITROS · DÍGITOS VERMELHOS</label>' +
        '<input type="number" step="1" min="0" max="999" data-f="waterLitresPart" data-i="' + i + '"' +
        ' value="' + Math.round((f.waterLiters || 0) % 1000) + '"></div></div>' +
        '<div class="field"><label>LITROS POR VOLTA</label>' +
        '<input type="number" step="0.1" min="0.1" data-f="litersPerTurn" data-i="' + i + '"' +
        ' value="' + (f.litersPerTurn || 1) + '"></div>' +
        '<p class="note" style="margin:0 2px 10px">Copia os dígitos tal como estão no ' +
        'mostrador: os <b>pretos</b> são metros cúbicos, os <b>vermelhos</b> são litros. ' +
        'Os litros por volta estão marcados na face do contador — no Itron Aquadis+ é ' +
        '<b>HF 1L</b>.</p>' : "") +
      (PRESENCE_DRIVERS.indexOf(f.driver) >= 0 ? motionEditor(f, i) : "") +
      (RADAR_DRIVERS.indexOf(f.driver) >= 0 ? radarEditor(f, i) : "") +
      (f.driver === "DEYE_SOLARMAN" ? deyeEditor(f, i) : "") +
      (f.driver === "DEYE_BLE" ? deyeBleEditor(f, i) : "") +
      (f.driver === "GARAGE_PUSH" ? '<div class="field"><label class="f-check"><input type="checkbox" data-f="sensorInverted" data-i="' + i + '"' +
        (f.sensorInverted ? " checked" : "") + '> Inverter o sensor do portão</label>' +
        '<p class="note" style="margin:6px 2px 0">Liga isto se a app mostra o portão aberto quando está fechado (e ao contrário).</p></div>' : "") +
      (isActuator(f) ? '<div class="field"><label>DESLIGAR SOZINHO (segundos, 0 = nunca)</label>' +
        '<input type="number" min="0" data-f="autoOff" data-i="' + i + '" value="' + (f.autoOff || 0) + '"></div>' +
        '<div class="field"><label>ENDEREÇO KNX (área / linha / membro)</label><div class="row2" style="grid-template-columns:1fr 1fr 1fr">' +
        '<input type="number" min="0" max="31" data-f="area" data-i="' + i + '" value="' + (f.area || 0) + '">' +
        '<input type="number" min="0" max="7" data-f="line" data-i="' + i + '" value="' + (f.line || 0) + '">' +
        '<input type="number" min="0" max="255" data-f="member" data-i="' + i + '" value="' + (f.member || 0) + '">' +
        "</div>" + (f.knxFull ? KNX_FULL_NOTE : "") + "</div>" : "") +
      '<div class="feature-card-actions"><button class="btn d" data-del="' + esc(f.id) + '">Remover função</button></div></div>';
  }).join("") + bCard + ledCard + unsupportedCards : '<div class="note">Ainda não há funções configuradas.</div>';
}

function renderDiag() {
  const heap = config.freeHeap;
  if (heap != null) {
    heapHistory.push(heap);
    if (heapHistory.length > 40) heapHistory.shift();
    $("d-heap").innerHTML = (heap / 1024).toFixed(1) + "<small>KB</small>";
    drawSpark("d-heap-spark", heapHistory, accent());
    const frag = config.heapFrag;
    $("d-heap-note").textContent = frag != null
      ? "fragmentação " + frag + "% · maior bloco livre " + Math.round((config.maxFreeBlock || 0) / 1024) + " KB"
      : "";
  }
  $("d-reset").textContent = config.resetReason || "—";
  $("d-uptime").textContent = duration(config.uptime);
  $("d-fw").textContent = (config.firmware || "—") + (config.buildDate ? " · " + config.buildDate : "");
  $("d-sketch").textContent = config.sketchSize
    ? Math.round(config.sketchSize / 1024) + " KB · livre " + Math.round((config.freeSketchSpace || 0) / 1024) + " KB" : "—";
  $("d-ssid").textContent = config.wifiSSID || "—";
  $("d-rssi").textContent = rssiText(config.signal);
  const netState = config.signal == null ? "off" : rssiClass(config.signal);
  const netLabel = netState === "ok" ? "bom" : netState === "warn" ?
    (config.signal < -80 ? "muito fraco" : "fraco") : "desconhecido";
  $("d-net-card").className = "card status-card " + netState;
  setStatusBadge($("d-net-status"), netState, netLabel);
  $("d-ip").textContent = config.wifiIp || "—";
  $("d-net").textContent = (config.wifiMask || "—") + " / " + (config.wifiGw || "—");
  setMqttPill(config.mqttConnected);
  $("d-broker").textContent = (config.mqttIpDns || "—") + ":" + (config.mqttPort || "");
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
  setStatusBadge($("d-clock"),
    clockState,
    config.clockSynced ? (config.clockNow || "certo").replace("T", " ") : "sem hora (NTP)");
  // The card edge summarizes the worst active condition while the badges keep
  // the cause visible. Intentionally disabled services are excluded so an
  // unused local MQTT broker cannot turn an otherwise healthy card red.
  const linkStates = [clockState, cloudState];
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
    (i / (values.length - 1) * 200).toFixed(1) + "," + (34 - (v - min) / span * 30).toFixed(1)).join(" ");
  el.innerHTML = '<polyline fill="none" stroke="' + colour + '" stroke-width="1.5" points="' + pts + '"/>';
}

function fillSystem() {
  $("s-nodeId").value = config.nodeId || "";
  $("s-ssid").value = config.wifiSSID || "";
  $("s-wpw").value = "";
  $("s-dhcp").checked = config.dhcp !== false;
  $("s-static").classList.toggle("hide", $("s-dhcp").checked);
  $("s-ip").value = config.wifiIp || "";
  $("s-mask").value = config.wifiMask || "";
  $("s-gw").value = config.wifiGw || "";
  // Only C6 builds can drive the XIAO's RF switch.
  $("s-antenna-box").classList.toggle("hide", !config.antennaSwitch);
  $("s-antenna").value = String(config.wifiAntenna || 0);
  $("s-mqttHost").value = config.mqttIpDns || "";
  $("s-mqttPort").value = config.mqttPort || 1883;
  $("s-mqttUser").value = config.mqttUsername || "";
  $("s-mqttPw").value = "";
  $("s-apiUser").value = config.apiUser || "";
  $("s-apiPw").value = "";
  // Name the variant on the upload warning so the right .bin is picked.
  $("u-mcu").textContent = config.mcu || "desconhecida";
  updateNameDirty();
}

function updateNameDirty() {
  const changed = $("s-nodeId").value.trim() !== (config.nodeId || "");
  $("s-name-dirty").classList.toggle("hide", !changed);
}

function showSystemPane(name) {
  document.querySelectorAll(".system-tab").forEach((tab) => {
    const on = tab.dataset.systemView === name;
    tab.classList.toggle("on", on);
    tab.setAttribute("aria-selected", String(on));
  });
  document.querySelectorAll(".system-pane").forEach((pane) =>
    pane.classList.toggle("on", pane.id === "system-" + name));
}

function openFirmwareSettings() {
  const systemTab = document.querySelector('[data-view="system"]');
  const firmwareTab = document.querySelector('[data-system-view="firmware"]');
  if (systemTab) systemTab.click();
  if (firmwareTab) firmwareTab.click();
  window.scrollTo({ top: 0, behavior: "auto" });
}

function fillNewFeatureForm() {
  const sel = $("nf-driver");
  // The strip is offered only by firmwares that carry it; the ESP8266 has no memory for it.
  const drivers = DRIVERS.filter((g) => (config.ledSupport === true || !g.items.some((d) => d.v === 200)) && (config.boilerSupport === true || !g.items.some((d) => d.v === 201)))
    // The inverter reader is ESP32-only: an ESP8266 reports no deyeSupport.
    .map((g) => ({ g: g.g, items: g.items.filter((d) => (d.v !== DEYE_DRIVER || config.deyeSupport === true) &&
      // The Bluetooth reader only where the firmware carries the Bluetooth stack.
      (d.v !== DEYE_BLE_DRIVER || config.deyeBleSupport === true) &&
      // Only the modules this image carries (the HAN image has none to add).
      hasModule(d.m)) }))
    .filter((g) => g.items.length > 0);
  sel.innerHTML = drivers.map((g) => '<optgroup label="' + esc(g.g) + '">' +
    g.items.map((d) => '<option value="' + d.v + '">' + esc(d.n) + "</option>").join("") + "</optgroup>").join("");
  // Nothing this image can add: no form, rather than one that only fails.
  const canAdd = drivers.length > 0;
  $("nf-sec").classList.toggle("hide", !canAdd);
  $("nf-card").classList.toggle("hide", !canAdd);
  if (!canAdd) return;
  // Every usable pin is listed; an occupied one names its owner instead of
  // disappearing, so it is clear what is in the way.
  fillNewFeaturePins(false);
  onDriverChange();
  onNewPinChange();
}
/* The pin lists of the new-feature form. A board such as the SP803E drives its strip
   from a GPIO that no other feature may use (config.ledStripPin); it is listed only
   while the strip is the chosen function, and chosen by default. */
function fillNewFeaturePins(isStrip) {
  const owner = pinOwners(null);
  const pins = (config.usablePins || []).slice();
  const boardPin = config.ledStripPin;
  const p1Pins = isStrip && boardPin != null && pins.indexOf(boardPin) < 0 ? [boardPin].concat(pins) : pins;
  const label = (p) => '<option value="' + p + '">GPIO' + p +
    (owner[p] ? " · ocupado (" + esc(owner[p]) + ")" : "") + "</option>";
  const keep = $("nf-p1").value;
  $("nf-p1").innerHTML = p1Pins.map(label).join("");
  $("nf-p2").innerHTML = pins.map(label).join("");
  const preferred = isStrip && boardPin != null && !owner[boardPin] ? boardPin : null;
  const first = preferred != null ? preferred : p1Pins.find((p) => !owner[p]);
  if (preferred != null) $("nf-p1").value = String(preferred);
  else if (keep && p1Pins.indexOf(parseInt(keep, 10)) >= 0) $("nf-p1").value = keep;
  else if (first != null) $("nf-p1").value = String(first);
  // Relay outputs: «Nenhuma (virtual)» first and by default, then the pins this
  // board can drive, the busy ones named as above.
  const outs = outputPins();
  ["nf-o1", "nf-o2"].forEach((id) => {
    const el = $(id), was = el.value;
    el.innerHTML = NO_OUTPUT + outs.map(label).join("");
    el.value = was && outs.indexOf(parseInt(was, 10)) >= 0 ? was : "";
  });
}
function onDriverChange() {
  const d = driverInfo(parseInt($("nf-driver").value, 10));
  fillNewFeaturePins(!!d && d.v === 200);
  const singlePin = !d || d.pins < 2;
  const pinless = !!d && d.pins === 0;
  $("nf-p1-box").classList.toggle("hide", pinless);
  $("nf-deye-box").classList.toggle("hide", !d || d.v !== DEYE_DRIVER);
  $("nf-deyeble-box").classList.toggle("hide", !d || d.v !== DEYE_BLE_DRIVER);
  $("nf-p2-box").classList.toggle("hide", singlePin);
  $("nf-leds-box").classList.toggle("hide", !d || d.v !== 200);
  $("nf-fields").classList.toggle("two-pins", !singlePin);
  // UART drivers name the pins by their role; an actuator's pin is its input,
  // next to the relay outputs it may drive. The rest keep the generic labels.
  const relays = d && d.o ? d.o : 0;
  $("nf-p1-lbl").textContent = d && d.l ? d.l[0] : relays ? "ENTRADA (botão)" : "PINO";
  $("nf-p2-lbl").textContent = d && d.l && d.l[1] ? d.l[1] : relays ? "ENTRADA (botão)" : "SEGUNDO PINO";
  $("nf-outs").classList.toggle("hide", !relays);
  $("nf-o2-box").classList.toggle("hide", relays < 2);
  $("nf-o1-lbl").textContent = outputLabel(relays, 0);
  $("nf-o2-lbl").textContent = outputLabel(relays, 1);
  onNewPinChange();
}

/* The relay outputs chosen in the form, «Nenhuma» left out. */
function newOutputs(d) {
  const relays = d && d.o ? d.o : 0;
  const out = [];
  for (let k = 1; k <= relays; k++) {
    const v = $("nf-o" + k).value;
    if (v !== "") out.push(parseInt(v, 10));
  }
  return out;
}

/* Warn before the device refuses the pin, rather than after. */
function onNewPinChange() {
  const d = driverInfo(parseInt($("nf-driver").value, 10));
  const owner = pinOwners(null);
  const chosen = d && d.pins === 0 ? [] : [parseInt($("nf-p1").value, 10)];
  if (d && d.pins > 1) chosen.push(parseInt($("nf-p2").value, 10));
  chosen.push(...newOutputs(d));
  const busy = chosen.filter((p) => !isNaN(p) && owner[p]);
  const twice = chosen.filter((p, k) => !isNaN(p) && chosen.indexOf(p) !== k);
  const msg = $("nf-msg");
  if (busy.length) {
    msg.className = "note err";
    msg.innerHTML = "GPIO" + busy.join(", GPIO") + " já " +
      (busy.length > 1 ? "estão ocupados" : "está ocupado") +
      " por <b>" + esc(owner[busy[0]]) + "</b>. Escolhe outro ou liberta-o primeiro.";
  } else if (twice.length) {
    msg.className = "note err";
    msg.textContent = "GPIO" + twice[0] + " está escolhido duas vezes: cada entrada e cada saída precisa do seu pino.";
  } else if (msg.className.indexOf("err") >= 0) {
    msg.className = "note";
    msg.textContent = "";
  }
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

async function addFeature() {
  const name = $("nf-name").value.trim();
  const driver = parseInt($("nf-driver").value, 10);
  const d = driverInfo(driver);
  const msg = $("nf-msg");
  if (!name) { msg.className = "note err"; msg.textContent = "Dá um nome à função."; return; }
  const p1 = parseInt($("nf-p1").value, 10);
  const p2 = d && d.pins > 1 ? parseInt($("nf-p2").value, 10) : undefined;
  if (d && d.pins > 1 && p1 === p2) {
    msg.className = "note err"; msg.textContent = "Os dois pinos têm de ser diferentes."; return;
  }
  const outs = newOutputs(d);
  if (outs.length && outs.length !== d.o) {
    msg.className = "note err"; msg.textContent = "Um estore com relés precisa das duas saídas (descer e subir), ou de nenhuma."; return;
  }
  const all = [p1].concat(p2 !== undefined ? [p2] : [], outs);
  if (all.some((p, k) => all.indexOf(p) !== k)) {
    msg.className = "note err"; msg.textContent = "Cada entrada e cada saída precisa do seu pino."; return;
  }
  msg.className = "note"; msg.textContent = "A criar…";
  const body = { name: name, driver: driver, input1: p1 };
  if (p2 !== undefined) body.input2 = p2;
  // Without outputs the device makes it virtual, as it always has.
  if (outs.length) body.output1 = outs[0];
  if (outs.length > 1) body.output2 = outs[1];
  if (driver === 201) { body.dallas = p1; body.pump = p2; }
  if (driver === 200) {
    const n = parseInt($("nf-leds").value, 10);
    if (!(n >= 1 && n <= 600)) { msg.className = "note err"; msg.textContent = "O número de LEDs tem de ser entre 1 e 600."; return; }
    body.leds = n;
  }
  if (driver === DEYE_DRIVER) {
    const deye = readDeyeFields((k) => $("nf-deye-" + k).value);
    if (deye.err) { msg.className = "note err"; msg.textContent = deye.err; return; }
    delete body.input1;
    Object.assign(body, deye);
  }
  if (driver === DEYE_BLE_DRIVER) {
    const deye = readDeyeBleFields((k) => $("nf-deyeble-" + k).value);
    if (deye.err) { msg.className = "note err"; msg.textContent = deye.err; return; }
    delete body.input1;
    Object.assign(body, deye);
  }
  try {
    const created = await api("/features", { method: "POST", body: JSON.stringify(body) });
    // One with relays starts, like a template, after the restart the device
    // now does; the flag is the reply's, not configuration to send back.
    const restarting = !!(created && created.restartRequired === true);
    if (created) delete created.restartRequired;
    config = adopt(created);
    $("nf-name").value = "";
    $("nf-o1").value = ""; $("nf-o2").value = "";
    msg.className = "note ok"; msg.textContent = restarting ? "Criada — o dispositivo vai reiniciar." : "Criada.";
    renderOverview(); renderPinout(); renderFeatures(); fillNewFeatureForm();
    wireFeatureEvents();
    toast(restarting ? "Função criada — o dispositivo vai reiniciar." : "Função criada", "ok");
    if (restarting) awaitRestart("Função criada.");
  } catch (e) {
    msg.className = "note err";
    msg.textContent = featureError(e);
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

async function save() {
  const body = JSON.parse(JSON.stringify(config));
  READ_ONLY_CONFIG_FIELDS.forEach((k) => { delete body[k]; });
  body.nodeId = $("s-nodeId").value.trim();
  body.wifiSSID = $("s-ssid").value.trim();
  if ($("s-wpw").value) body.wifiSecret = $("s-wpw").value;
  body.dhcp = $("s-dhcp").checked;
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
  if ($("s-apiPw").value) body.apiPassword = $("s-apiPw").value;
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

  const btn = $("save-btn");
  btn.disabled = true;
  btn.textContent = "A guardar…";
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
    renderHeader(); renderOverview(); renderPinout(); renderFeatures(); renderDiag(); fillSystem(); fillNewFeatureForm();
    wireFeatureEvents();
    if (restartRequired) awaitRestart("Guardado.");
  } catch (e) {
    toast(configError(e), "err");
  } finally {
    // Always restore the button: leaving it disabled strands the page with no
    // way to retry, which is how a failed save looked like a silent one.
    btn.textContent = "Guardar";
    btn.disabled = !dirty;
  }
}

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
    setFirmwareHeaderState("error");
    return;
  }
  if (isNewer(latest, config.firmware)) {
    note.className = "note ok";
    note.textContent = "Está disponível a versão " + latest + ".";
    btn.textContent = "Atualizar para a " + latest;
    btn.classList.add("p");
    setFirmwareHeaderState("available", latest);
  } else {
    note.className = "note";
    note.textContent = latest
      ? "Já tens a versão mais recente (" + latest + ")."
      : "";
    btn.textContent = "Procurar atualização";
    btn.classList.remove("p");
    setFirmwareHeaderState("current");
  }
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

function connectEvents() {
  if (!window.EventSource) return;
  source = new EventSource(baseUrl + "/events");
  source.addEventListener("mqtt_health", (e) => {
    const on = e.data === "online";
    config.mqttConnected = on;
    setMqttPill(on);
    addLog("i", "[mqtt] " + (on ? "ligado" : "desligado"));
  });
  // Every feature publishes its state under its own id.
  source.onmessage = () => {};
  source.addEventListener("error", () => addLog("i", "[aviso] ligação de eventos interrompida"));
  // Feature events are named after the uniqueId, so they are wired per feature.
  wireFeatureEvents();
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
          const sw = document.querySelector('[data-toggle="' + current.id + '"]');
          if (sw) {
            const on = (parseInt(e.data, 10) || 0) > 0;
            setToggleTileState(sw, on);
          }
          const rng = document.querySelector('[data-cover="' + current.id + '"]');
          if (rng) rng.value = 100 - (parseInt(e.data, 10) || 0);
          // A valve tile carries more than a switch position (open/closed plus
          // the countdown), so redraw the strip instead of poking one node.
          if (isZone(current) && irrigation) {
            // The device cancels the cycle when a valve is taken over by hand,
            // so the state card must not keep counting down a dead program.
            const run = irrigation.running;
            const open = (parseInt(e.data, 10) || 0) > 0;
            seedZoneClock(current, open, run);
            // Any valve of the cycle closing, or a valve outside it opening, means
            // the device cancelled the cycle: it must not keep counting down.
            if (run && (open ? !isRunningZone(run, current.id) : isRunningZone(run, current.id))) {
              irrigation.running = null;
              renderIrrStatus();
            }
            renderIrrZones();
          }
        } else if (isEnergy(current)) {
          // The whole card is derived from the payload, so redraw it in place.
          const el = $("sv-" + current.id);
          const card = el && el.closest(".card");
          if (card) card.outerHTML = energyCard(current);
        } else if (isClimate(current)) {
          recordClimate(current);
          const card = $("climate-" + current.id);
          if (card) card.outerHTML = climateCard(current, false);
        } else {
          const el = $("sv-" + current.id);
          if (el) el.textContent = sensorText(e.data, current.driver);
        }
        addLog("i", "[" + current.name + "] " + String(e.data).slice(0, 90));
      };
      source.addEventListener(feat.id, handler);
      featureEventHandlers.push({ id: feat.id, handler: handler });
    })(f);
  }
}

/* ---------------- wiring ---------------- */
document.addEventListener("click", (ev) => {
  const systemTab = ev.target.closest("[data-system-view]");
  if (systemTab) {
    showSystemPane(systemTab.dataset.systemView);
    return;
  }
  const tab = ev.target.closest("[data-view]");
  if (tab) {
    document.querySelectorAll(".tab").forEach((t) => t.classList.toggle("on", t === tab));
    document.querySelectorAll(".view").forEach((v) => v.classList.toggle("on", v.id === "v-" + tab.dataset.view));
    // Do not rebuild the form: that would destroy unsaved edits. Reconcile only
    // runtime state when Functions opens, covering events missed while Safari
    // throttled the background EventSource connection.
    if (tab.dataset.view === "features") refreshFeatureStates();
    // Read once on arrival, so nobody has to know there is a button for it.
    if (tab.dataset.view === "diag") loadDeviceLog();
    return;
  }
  // The cog is inside the tile, so it must claim the click before the toggle.
  const cfg = ev.target.closest("[data-config]");
  if (cfg) {
    openFeatureConfig(cfg.dataset.config);
    return;
  }
  const sw = ev.target.closest("[data-toggle]");
  if (sw) {
    const on = sw.classList.toggle("on");
    setToggleTileState(sw, on);
    control(sw.dataset.toggle, 102, on ? 100 : 0);
    return;
  }
  const tpl = ev.target.closest("[data-tpl]");
  if (tpl) {
    if (armed(tpl, "Substituir tudo?")) applyTemplate(parseInt(tpl.dataset.tpl, 10));
    return;
  }
  // Irrigation: zone command, day toggle, add/remove program, stop, save.
  const zbtn = ev.target.closest("[data-zone]");
  if (zbtn) {
    const z = zones().find((x) => x.id === zbtn.dataset.zone);
    if (z) control(z.id, String(z.state) === "100" ? 0 : 100);
    return;
  }
  if (ev.target.closest("#irr-stop")) { stopIrrigation(); return; }
  if (ev.target.closest("#irr-save")) { saveIrrigation(); return; }
  const day = ev.target.closest("[data-ipday]");
  if (day) {
    const parts = day.dataset.ipday.split(":");
    const prog = irrigation.programs[Number(parts[0])];
    prog.weekdays ^= (1 << Number(parts[1]));
    day.classList.toggle("on", ((prog.weekdays >> Number(parts[1])) & 1) === 1);
    markIrrDirty();
    refreshProgramNote(Number(parts[0]));
    return;
  }
  const prun = ev.target.closest("[data-iprun]");
  if (prun) {
    // Forcing a cycle waters the whole garden, so it asks first.
    if (armed(prun, "Regar tudo?")) runProgramNow(parseInt(prun.dataset.iprun, 10));
    return;
  }
  const pdel = ev.target.closest("[data-ipdel]");
  if (pdel) {
    irrigation.programs.splice(Number(pdel.dataset.ipdel), 1);
    markIrrDirty();
    renderIrrPrograms();
    return;
  }
  if (ev.target.closest("#irr-add")) {
    irrigation.programs = irrigation.programs || [];
    irrigation.programs.push({
      id: Math.max(0, ...irrigation.programs.map((x) => x.id || 0)) + 1,
      enabled: true, startMinute: 420, weekdays: 0b0111110, zones: [],
    });
    markIrrDirty();
    renderIrrPrograms();
    return;
  }
  const rst = ev.target.closest("[data-reset]");
  if (rst) {
    if (!armed(rst, "Repor a zero?")) return;
    api("/sensors/reset-energy", { method: "POST", body: JSON.stringify({ id: rst.dataset.reset }) })
      .then(() => toast("Pedido de reposição em fila — confirme o valor na próxima leitura", "ok"))
      .catch(() => toast("Não foi possível repor o contador", "err"));
    return;
  }
  const ledDel = ev.target.closest("[data-led-del]");
  if (ledDel) {
    if (!armed(ledDel, "Confirmar?")) return;
    api("/led/remove", { method: "POST" })
      .then(() => readConfig())
      .then((c) => {
        config = adopt(c);
        renderOverview(); renderPinout(); renderFeatures(); fillNewFeatureForm(); wireFeatureEvents();
        toast("Fita LED removida", "ok");
      })
      .catch(() => toast("Não foi possível remover a fita", "err"));
    return;
  }
  const del = ev.target.closest("[data-del]");
  if (del) {
    if (!armed(del, "Confirmar?")) return;
    removed.push(del.dataset.del);
    config.features = (config.features || []).filter((f) => f.id !== del.dataset.del);
    config.unsupportedFeatures = (config.unsupportedFeatures || []).filter((f) => f.id !== del.dataset.del);
    renderFeatures(); renderOverview(); renderPinout(); markDirty();
    return;
  }
});

document.addEventListener("change", (ev) => {
  const cover = ev.target.closest("[data-cover]");
  if (cover) {
    // Slider is % open; the device wants % closed.
    control(cover.dataset.cover, 100 - (parseInt(cover.value, 10) || 0));
    return;
  }
  const pin = ev.target.closest("[data-pin]");
  if (pin) {
    const feat = config.features[parseInt(pin.dataset.i, 10)];
    if (feat) {
      // A virtual actuator has no outputs list yet; «Nenhuma» is kept as null
      // here and dropped when the configuration is sent (save()).
      if (pin.dataset.pin === "out" && !Array.isArray(feat.outputs)) feat.outputs = [];
      const list = pin.dataset.pin === "out" ? feat.outputs : feat.inputs;
      list[parseInt(pin.dataset.k, 10)] = pin.value === "" ? null : parseInt(pin.value, 10);
      renderFeatures();   // other selects must drop the pin just claimed
      markDirty();
    }
    return;
  }
  const f = ev.target.closest("[data-f]");
  if (f) {
    const i = parseInt(f.dataset.i, 10);
    const key = f.dataset.f;
    // A <select> reports type "select-one", so numeric ones say so explicitly;
    // the firmware validates inputMode as an unsigned integer when it is sent.
    const numeric = f.type === "number" || f.dataset.num === "1";
    // The dial reads in two registers and the firmware counts one total, so the
    // two inputs are combined here. Both are read from the DOM rather than from
    // the model: whichever one was just typed is not in the model yet.
    if (key === "waterCubicWhole" || key === "waterLitresPart") {
      if (config.features[i]) {
        const readField = function (name) {
          const el = document.querySelector(
            '[data-f="' + name + '"][data-i="' + i + '"]');
          return el ? Math.max(0, Math.floor(parseFloat(el.value) || 0)) : 0;
        };
        const litres = Math.min(999, readField("waterLitresPart"));
        config.features[i].waterLiters = readField("waterCubicWhole") * 1000 + litres;
        markDirty();
      }
      return;
    }
    if (DEYE_FIELDS[key]) {
      // Validate all five together, read from the DOM: the one just typed is
      // not in the model yet. A bad value stays out of the model, so a save
      // keeps sending the last good settings.
      const feat = config.features[i];
      if (!feat) return;
      const byName = {};
      Object.keys(DEYE_FIELDS).forEach((k) => {
        const el = document.querySelector('[data-f="' + k + '"][data-i="' + i + '"]');
        byName[DEYE_FIELDS[k]] = el ? el.value : "";
      });
      const deye = readDeyeFields((k) => byName[k]);
      f.setAttribute("aria-invalid", deye.err ? "true" : "false");
      if (deye.err) { toast(deye.err, "err"); return; }
      Object.assign(feat, deye);
      markDirty();
      return;
    }
    if (DEYE_BLE_FIELDS[key]) {
      // Same pattern as the Wi-Fi reader: validate the whole set from the DOM.
      const feat = config.features[i];
      if (!feat) return;
      const byName = {};
      Object.keys(DEYE_BLE_FIELDS).forEach((k) => {
        const el = document.querySelector('[data-f="' + k + '"][data-i="' + i + '"]');
        byName[DEYE_BLE_FIELDS[k]] = el ? el.value : "";
      });
      const deye = readDeyeBleFields((k) => byName[k]);
      f.setAttribute("aria-invalid", deye.err ? "true" : "false");
      if (deye.err) { toast(deye.err, "err"); return; }
      Object.assign(feat, deye);
      markDirty();
      return;
    }
    if (key === "motionOutput") {
      // One checkbox per output; the model is the list of chosen ids.
      const feat = config.features[i];
      if (feat) {
        const id = f.dataset.out;
        const list = (Array.isArray(feat.motionOutputs) ? feat.motionOutputs : []).filter((x) => x !== id);
        if (f.checked && list.length < MOTION_MAX_OUTPUTS) list.push(id);
        feat.motionOutputs = list;
        markDirty();
        renderFeatures();   // the limit greys out the rest
      }
      return;
    }
    if (key === "radarMaxGate" || key === "radarIdle" || key === "radarPreset" || key === "radarAdvanced" || key === "radarGate") {
      const feat = config.features[i];
      if (!feat) return;
      if (key === "radarMaxGate") {
        // 0 tells the firmware to stop touching the range.
        feat.radarMaxGate = parseInt(f.value, 10) || 0;
      } else if (key === "radarIdle") {
        // Empty is «não mexer», sent as -1.
        feat.radarIdle = f.value === "" ? -1 : Math.min(65535, Math.max(0, parseInt(f.value, 10) || 0));
      } else if (key === "radarPreset") {
        feat.radarPreset = f.value;
      } else if (key === "radarAdvanced") {
        feat.radarAdvanced = f.checked;
        if (f.checked) {
          // Start from what the radar has, so turning it on changes nothing yet.
          const r = feat.radarReported || {};
          if (!Array.isArray(feat.radarMove)) feat.radarMove = (r.move || []).slice();
          if (!Array.isArray(feat.radarStill)) feat.radarStill = (r.still || []).slice();
        }
        markDirty();
        renderFeatures();
        return;
      } else {
        const list = f.dataset.k === "still" ? "radarStill" : "radarMove";
        if (!Array.isArray(feat[list])) feat[list] = [];
        feat[list][parseInt(f.dataset.g, 10)] = Math.min(100, Math.max(0, parseInt(f.value, 10) || 0));
      }
      markDirty();
      return;
    }
    if (key === "motionOffDelay") {
      if (config.features[i]) {
        config.features[i].motionOffDelay = Math.min(86400, Math.max(0, parseInt(f.value, 10) || 0));
        markDirty();
      }
      return;
    }
    if (f.type === "checkbox") {
      if (config.features[i]) { config.features[i][key] = f.checked; markDirty(); }
      return;
    }
    if (key === "litersPerTurn") {
      if (config.features[i]) {
        config.features[i].litersPerTurn = Math.max(0.1, parseFloat(f.value) || 1);
        markDirty();
      }
      return;
    }
    const val = numeric ? (parseInt(f.value, 10) || 0) : f.value;
    if (config.features[i]) { config.features[i][key] = val; markDirty(); }
    return;
  }
  // Irrigation edits: start time, zone selection, per-zone duration.
  const ip = ev.target.closest("[data-ip]");
  if (ip) {
    const prog = irrigation.programs[Number(ip.dataset.pi)];
    if (ip.dataset.ip === "enabled") prog.enabled = ip.checked;
    if (ip.dataset.ip === "start") {
      const m = minutesFromHhmm(ip.value);
      if (m == null) { toast("Hora inválida", "err"); return; }
      prog.startMinute = m;
    }
    markIrrDirty();
    refreshProgramNote(Number(ip.dataset.pi));
    return;
  }
  const ipz = ev.target.closest("[data-ipz]");
  if (ipz) {
    const parts = ipz.dataset.ipz.split(":");
    const prog = irrigation.programs[Number(parts[0])], zid = parts[1];
    prog.zones = prog.zones || [];
    if (ipz.checked) {
      if (!prog.zones.some((z) => z.uniqueId === zid)) prog.zones.push({ uniqueId: zid, minutes: 10 });
      // The zones run in the order they are stored, so keep that equal to the
      // order they are listed in: the screen says "por esta ordem" and has to
      // mean it, whatever order the boxes were ticked in.
      const order = zones().map((z) => z.id);
      prog.zones.sort((a, b) => order.indexOf(a.uniqueId) - order.indexOf(b.uniqueId));
    } else {
      prog.zones = prog.zones.filter((z) => z.uniqueId !== zid);
    }
    // The minutes box belongs to the zone next to it, so it follows the tick.
    const mins = document.querySelector('[data-ipmin="' + parts[0] + ":" + zid + '"]');
    if (mins) mins.disabled = !ipz.checked;
    markIrrDirty();
    refreshProgramNote(Number(parts[0]));
    return;
  }
  const ipmin = ev.target.closest("[data-ipmin]");
  if (ipmin) {
    const parts = ipmin.dataset.ipmin.split(":");
    const entry = (irrigation.programs[Number(parts[0])].zones || []).find((z) => z.uniqueId === parts[1]);
    if (entry) entry.minutes = Math.max(1, Math.min(240, parseInt(ipmin.value, 10) || 1));
    markIrrDirty();
    refreshProgramNote(Number(parts[0]));
    return;
  }
  if (ev.target.id === "irr-enabled" || ev.target.id === "irr-rain" || ev.target.id === "irr-max") {
    // Keep the model in step: the status card is redrawn on every SSE event and
    // would otherwise put the select back to the stored value mid-edit.
    if (ev.target.id === "irr-max") {
      irrigation.maxConcurrentZones = parseInt(ev.target.value, 10) || 1;
      // Both the zones note and every program summary state the rule in words, so
      // they have to follow the number the moment it changes, not only on save.
      renderIrrZones();
      (irrigation.programs || []).forEach((_, i) => refreshProgramNote(i));
    }
    markIrrDirty();
    return;
  }
  if (ev.target.id === "nf-driver") { onDriverChange(); return; }
  if (["nf-p1", "nf-p2", "nf-o1", "nf-o2"].indexOf(ev.target.id) >= 0) { onNewPinChange(); return; }
  if (ev.target.id === "s-dhcp") { $("s-static").classList.toggle("hide", ev.target.checked); markDirty(); return; }
  if (ev.target.closest("#v-system")) markDirty();
});

document.addEventListener("input", (ev) => {
  if (ev.target.id === "s-nodeId") updateNameDirty();
});

window.addEventListener("beforeunload", (e) => {
  if (dirty) { e.preventDefault(); e.returnValue = ""; }
});

document.addEventListener("DOMContentLoaded", () => {
  applyTheme(currentTheme());        // paints the button for the theme already applied
  $("toast-close").onclick = dismissToast;
  $("theme-btn").onclick = () => applyTheme(currentTheme() === "light" ? "dark" : "light");
  $("h-fw-link").onclick = openFirmwareSettings;
  $("save-btn").onclick = save;
  $("nf-add").onclick = addFeature;
  $("a-export").onclick = exportConfig;
  $("r-file").onchange = () => {
    const file = ($("r-file").files || [])[0];
    $("r-msg").className = "note";
    $("r-msg").textContent = file
      ? "Pronto para validar e aplicar " + file.name + "."
      : "Escolhe uma cópia JSON EasyIot da mesma variante de equipamento.";
  };
  $("d-log-pause").onclick = (e) => {
    logPaused = !logPaused;
    e.target.textContent = logPaused ? "Retomar" : "Pausar";
  };
  $("d-log-clear").onclick = () => { logLines = []; $("d-log").innerHTML = ""; };
  $("d-log-copy").onclick = () => {
    navigator.clipboard.writeText(logLines.join("\n")).then(
      () => toast("Registo copiado", "ok"), () => toast("Não foi possível copiar", "err"));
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
  $("a-reboot").onclick = async (e) => {
    if (!armed(e.currentTarget, "Reiniciar?")) return;
    try { await api("/reboot", { method: "POST" }); awaitRestart(); } catch (err) { toast("Falhou", "err"); }
  };
  $("a-update").onclick = async (e) => {
    if (!armed(e.currentTarget, "Atualizar?")) return;
    try {
      await api("/auto-update", { method: "POST" });
      followUpdate();
    } catch (err) { toast("Falhou o pedido de atualização", "err"); }
  };
  $("a-defaults").onclick = async (e) => {
    if (!armed(e.currentTarget, "Apagar tudo?")) return;
    try { await api("/load-defaults", { method: "POST" }); awaitRestart("A repor de origem. O equipamento pode voltar em modo de configuração (rede própria)."); } catch (err) { toast("Falhou", "err"); }
  };
  // Announce an available update on arrival; the old panel did and people
  // relied on it to know a fix existed.
  load().then(connectEvents).then(checkForUpdate);
  $("d-devlog-refresh").onclick = loadDeviceLog;
  $("d-devlog-copy").onclick = async (e) => {
    try {
      await navigator.clipboard.writeText($("d-devlog").innerText);
      toast("Registo copiado", "ok");
    } catch (err) {
      toast("O browser não deixou copiar — seleciona e copia à mão", "err");
    }
  };

  // Diagnostics are a snapshot; refresh them while the tab is open.
  setInterval(() => {
    if ($("v-diag").classList.contains("on")) {
      readConfig().then((c) => { applyDiagnosticsSnapshot(c); renderHeader(); renderDiag(); }).catch(() => {});
      // Left to the buttons otherwise: re-reading it under someone's cursor every
      // ten seconds would move the text they are trying to select.
    }
  }, 10000);
  // The remaining time is counted down here so the tile does not need a push
  // every second; the device is re-asked now and then in case a program
  // advanced to the next zone on its own.
  setInterval(() => {
    if (!irrigation || !$("v-irrigation").classList.contains("on")) return;
    const run = irrigation.running;
    let ticked = false;
    if (run) {
      runningZones(run).forEach((z) => {
        if (z.secondsLeft > 0) {
          z.secondsLeft -= 1;
          ticked = true;
        }
      });
      if (ticked) refreshIrrRunning();
    }
    Object.keys(zoneClocks).forEach((id) => {
      if (zoneClocks[id].left > 0) {
        zoneClocks[id].left -= 1;
        ticked = true;
      }
    });
    if (ticked) paintZoneClocks();
  }, 1000);
  setInterval(() => {
    if (!irrigation || !$("v-irrigation").classList.contains("on") || irrDirty) return;
    readConfig().then((c) => {
      const before = irrShape(irrigation);
      irrigation = c.irrigation || irrigation;
      config.irrigation = irrigation;
      // The device is the clock; the panel only counts between reads. Nothing
      // else of a feature is copied over, so an unsaved edit in FUNÇÕES is safe.
      (c.features || []).forEach((fresh) => {
        const zone = (config.features || []).find((f) => f.id === fresh.id);
        if (!zone || !isZone(zone)) return;
        zone.state = fresh.state;
        zone.value = fresh.value;
        zone.secondsLeft = fresh.secondsLeft;
        zone.totalSeconds = fresh.totalSeconds;
        readZoneClock(zone);
      });
      // Valve states travel by event; only the cycle itself is re-read. Rebuilding
      // the card costs nothing to look at and everything to use — it holds a
      // select — so the countdown alone is corrected unless the shape moved.
      if (irrShape(irrigation) === before) { refreshIrrRunning(); paintZoneClocks(); }
      else { renderIrrStatus(); renderIrrZones(); }
    }).catch(() => {});
  }, 15000);
});

/* ---------------- MQTT broker search ----------------
   "Procurar servidores" in the local MQTT card. The device looks for brokers
   advertised over mDNS and on any Home Assistant it finds, checks each with an
   MQTT CONNECT, and lists the ones that answered. Picking one fills the server
   and port; nothing is saved until the user saves. When nothing turns up, the
   ESP32 family can also try port 1883 across the whole network. */
let mqttFindTimer = null;

function mqttFindRender(s) {
  const box = $("s-mqttFound");
  box.classList.remove("hide");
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

document.addEventListener("click", (ev) => {
  const t = ev.target;
  if (!(t instanceof Element)) return;
  if (t.id === "s-mqttFind") { mqttFindStart(false); return; }
  if (t.id === "s-mqttSweep") { mqttFindStart(true); return; }
  const pick = t.closest("[data-mqtt-pick]");
  if (!pick) return;
  $("s-mqttHost").value = pick.getAttribute("data-mqtt-pick");
  $("s-mqttPort").value = pick.getAttribute("data-mqtt-port") || 1883;
  markDirty();
  if (pick.getAttribute("data-mqtt-auth") === "anonymous") {
    toast("Servidor escolhido. Carrega em Guardar.", "ok");
  } else {
    toast("Servidor escolhido. Mete o utilizador e a palavra-passe e carrega em Guardar.", "ok");
    $("s-mqttUser").focus();
  }
});

/* ---------------- restart: reopen by itself ----------------
   Every action that restarts the device (Reiniciar, a save that changes pins or
   outputs, a template, defaults, a restore, a firmware file) used to end on a
   toast and a dead page: people reloaded by hand, often too early, and saw an
   error. The overlay polls /config (1.5 s, then 3 s after 15 s, up to 90 s) and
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
  if (reason) $("rb-d").textContent = reason + " Esta página reabre sozinha.";
  $("rb-fail").classList.add("hide");
  ov.classList.remove("failed", "hide");
  $("rb-s2").className = "now"; $("rb-s3").className = "";
  local.textContent = name ? "Abrir " + name + ".local" : "Abrir o painel";
  local.href = name ? "http://" + name + ".local/" : baseUrl + "/";
  const reopen = () => { $("rb-s2").className = "done"; $("rb-s3").className = "now"; setTimeout(() => window.location.replace(baseUrl + "/"), 400); };
  const fail = () => {
    ov.classList.add("failed");
    $("rb-s2").className = "";
    $("rb-secs").textContent = "";
    $("rb-fail").classList.remove("hide");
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
document.addEventListener("DOMContentLoaded", () => {
  $("rb-retry").onclick = () => awaitRestart();
  $("rb-close").onclick = () => {
    if (restartWatch) clearTimeout(restartWatch.timer);
    restartWatch = null;
    $("rb-ov").classList.add("hide");
  };
});
