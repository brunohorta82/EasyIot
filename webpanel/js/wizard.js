/* EasyIot web panel v2 — function editor and «Adicionar função» assistant.
   Loaded on demand by index.js (withWizard); shares its globals. */

(function () {
  if (document.getElementById("css-wizard")) return;
  const s = document.createElement("style");
  s.id = "css-wizard";
  s.textContent = ".ov.wz{background:rgba(0,0,0,.66)}.wbox{width:100%;height:100dvh;display:flex;flex-direction:column;background:var(--bg);overflow:hidden;animation:up .4s var(--e)}@media(min-width:760px){.ov.wz{align-items:center}.wbox{max-width:920px;height:min(780px,92vh);border-radius:28px;border:1px solid var(--ln);background:var(--s1);box-shadow:0 40px 90px -30px #000}}.wh{display:flex;align-items:center;gap:8px;padding:12px 12px 10px;padding-top:max(12px,env(safe-area-inset-top))}.wh .sp b{display:block;font-size:18px;font-weight:900;letter-spacing:-.02em}.wh .sp span{font-size:12.5px;color:var(--dim);font-weight:700}.wh .btn.s{width:40px;padding:0}#wz-b svg{transform:rotate(180deg)}.wpb{height:4px;background:var(--ln);margin:0 14px;border-radius:4px;overflow:hidden}.wpb i{display:block;height:100%;background:var(--lime);border-radius:4px;transition:width .4s var(--e);box-shadow:0 0 12px var(--glow)}.wmn{flex:1;display:flex;min-height:0}.wst{display:none;list-style:none;margin:0;padding:22px 16px;width:220px;border-right:1px solid var(--ln);flex:none;gap:6px;flex-direction:column}@media(min-width:760px){.wst{display:flex}.wpb{display:none}.wh{padding:18px 20px 6px}}.wst li{display:flex;align-items:center;gap:12px;padding:10px 12px;border-radius:14px;color:var(--dim);font-weight:800}.wst li i{width:28px;height:28px;border-radius:50%;border:2px solid var(--ln);display:grid;place-items:center;font-style:normal;font-size:13px;flex:none}.wst li.d i{background:var(--lime);border-color:var(--lime);color:var(--ink)}.wst li.n{background:var(--s2);color:var(--tx)}.wst li.n i{border-color:var(--lime);color:var(--ac)}.wc{flex:1;overflow:auto;padding:16px 16px 24px}@media(min-width:760px){.wc{padding:20px 28px 24px}}.wc h2.t{font-size:clamp(24px,5vw,30px);font-weight:900;letter-spacing:-.035em;text-transform:none;color:var(--tx);margin:4px 0 6px;display:block}.wc .lead{margin-bottom:14px}.wf{display:flex;gap:10px;padding:12px 16px;padding-bottom:max(12px,env(safe-area-inset-bottom));border-top:1px solid var(--ln);background:var(--glass);backdrop-filter:blur(14px)}.wf .btn{flex:1}.wf .btn.g{flex:0 0 auto}.srch{position:relative;margin-bottom:14px}.srch svg{position:absolute;left:14px;top:14px;color:var(--dim)}.srch input{padding-left:44px}.tg{margin:0 0 18px}.tg>h4{font-size:12px;text-transform:uppercase;letter-spacing:.12em;color:var(--dim);font-weight:800;margin:0 0 10px}.tgrid{display:grid;grid-template-columns:1fr;gap:10px}@media(min-width:620px){.tgrid{grid-template-columns:1fr 1fr}}.ty{display:flex;gap:12px;align-items:flex-start;text-align:left;padding:13px;border-radius:18px;border:1.5px solid var(--ln);background:var(--s2);min-height:76px;transition:.2s;position:relative}.ty:hover{border-color:var(--acbd)}.ty .bdg{width:44px;height:44px;flex:none}.ty b{display:block;font-weight:800;letter-spacing:-.01em}.ty span.d{display:block;font-size:12.5px;color:var(--dim);margin-top:2px;line-height:1.3}.ty .chip{margin-top:7px;min-height:22px;padding:1px 9px;font-size:11.5px}.ty[aria-pressed=true]{border-color:var(--lime);background:radial-gradient(100% 140% at 0% 0%,var(--act),transparent 70%),var(--s2);box-shadow:0 0 0 3px color-mix(in srgb,var(--lime) 20%,transparent)}.ty[aria-pressed=true] .bdg{background:var(--lime);color:var(--ink);border-color:var(--lime)}.ty[disabled]{opacity:.5;cursor:not-allowed}.slots{display:flex;flex-direction:column;gap:8px;margin:12px 0}.slot{display:flex;align-items:center;gap:12px;padding:10px 12px;border-radius:16px;border:1.5px solid var(--ln);background:var(--s2);text-align:left;width:100%;min-height:58px}.slot[aria-pressed=true]{border-color:var(--lime)}.slot b{flex:1;font-weight:800}.slot small{display:block;font-weight:600;color:var(--dim)}.slot .chip{min-height:28px}.slot.cf{border-color:var(--bad);background:color-mix(in srgb,var(--bad) 8%,transparent)}.slot.po{border-style:dashed}.cand{display:flex;gap:8px;flex-wrap:wrap;margin-top:8px}.cand button{min-height:44px;min-width:64px;padding:0 14px;border-radius:14px;border:1.5px solid var(--ln);background:var(--s2);font:800 15px var(--mono)}.cand button[aria-pressed=true]{background:var(--lime);border-color:var(--lime);color:var(--ink)}.cand button.wn{border-color:var(--warn)}.cand small{display:block;font:600 11px var(--ui);color:var(--dim)}.cand button[aria-pressed=true] small{color:var(--ink)}.rv{margin:0}.rv>div{display:flex;gap:12px;padding:12px 0;border-top:1px solid var(--ln)}.rv>div:first-child{border-top:0}.rv dt{width:120px;flex:none;color:var(--dim);font-weight:700;font-size:13.5px}.rv dd{margin:0;flex:1;font-weight:800;display:flex;flex-wrap:wrap;gap:6px;align-items:center}.res{text-align:center;padding:26px 6px}.res h2.t{margin-top:10px}.res p{color:var(--dim);max-width:44ch;margin:0 auto}.res .btns{justify-content:center}.opt{display:flex;gap:12px;align-items:center;padding:12px 0;border-top:1px solid var(--ln)}.opt:first-child{border-top:0}.opt>div{flex:1}.opt b{display:block;font-weight:800}.opt small{color:var(--dim);font-size:12.5px}.opt input{width:110px;flex:none}.opt .swt{flex:none}.opt.off{opacity:.55}.tg2{display:inline-block;font-size:11px;font-weight:900;letter-spacing:.08em;text-transform:uppercase;padding:2px 8px;border-radius:99px;background:var(--s2);border:1px solid var(--ln);color:var(--dim);margin-left:8px;vertical-align:2px}.tg2.new{color:var(--info);border-color:color-mix(in srgb,var(--info) 40%,var(--ln))}.cnt{float:right;font-weight:700;color:var(--dim);font-size:12.5px}#ov-del .box{max-width:440px}.spn{width:46px;height:46px;border-radius:50%;border:4px solid var(--ln);border-top-color:var(--lime);margin:0 auto;animation:rot2 .8s linear infinite}@keyframes rot2{to{transform:rotate(360deg)}}.tabbar.t6{grid-template-columns:repeat(6,1fr)}.tabbar.t6 a{font-size:10.5px;letter-spacing:-.01em}.wc .sw-row{border-top:1px solid var(--ln);margin-top:0;padding:10px 0}.wc .sw-row:first-of-type{border-top:0}.note div b{display:block;font-weight:800;color:var(--tx)}.note div span{display:block}.big.warn{background:color-mix(in srgb,var(--warn) 14%,transparent);border-color:transparent}.srch input{width:100%}.srch{display:block;margin-bottom:18px}.srch svg{top:15px}";
  document.head.appendChild(s);
})();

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

/* The tank behind a level meter (TOFSense, SEN0676): two distances, each from
   the sensor to the surface, turn the reading into a percentage. Empty clears
   one, and with it the percentage. Only for a «Tanque»: a «Distância» keeps
   them stored but shows the distance alone. */
function tankEditor(f, i) {
  const v = (x) => (x > 0 ? x : "");
  const tank = levelModeOf(f) === "TANK";
  return '<div class="field"><label>TIPO DE SENSOR</label>' +
    '<select data-f="levelMode" data-i="' + i + '">' +
    '<option value="TANK"' + (tank ? " selected" : "") + ">Tanque</option>" +
    '<option value="DISTANCE"' + (tank ? "" : " selected") + ">Distância</option></select></div>" +
    (tank ? tankDistances(f, i, v) :
      '<p class="note" style="margin:0 2px 10px">Mostra só a distância medida, em cm.</p>');
}

function tankDistances(f, i, v) {
  return '<div class="row2"><div class="field"><label>DISTÂNCIA COM O TANQUE VAZIO (cm)</label>' +
    '<input type="number" step="0.1" min="0" max="5000" placeholder="ex.: 200" data-f="levelEmptyCm" data-i="' + i + '"' +
    ' value="' + v(f.levelEmptyCm) + '"></div>' +
    '<div class="field"><label>DISTÂNCIA COM O TANQUE CHEIO (cm)</label>' +
    '<input type="number" step="0.1" min="0" max="5000" placeholder="ex.: 20" data-f="levelFullCm" data-i="' + i + '"' +
    ' value="' + v(f.levelFullCm) + '"></div></div>' +
    '<p class="note" style="margin:0 2px 10px">Mede do sensor até à superfície. Com as duas ' +
    'distâncias preenchidas a função mostra também o <b>nível do tanque em %</b> ' +
    '(0 % vazio, 100 % cheio). Deixa em branco para ver só a distância.</p>';
}

/* ---------------- the function editor (opened from a row in Funções) ---------------- */
EIOT.editor = function (f, i) {
  const cover = isCover(f);
  return '<div class="field"><label>NOME</label><input data-f="name" data-i="' + i + '" maxlength="23" value="' + esc(f.name) + '"></div>' +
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
        '<b>HF 1L</b>.</p>' + waterCalBlock(f) : "") +
      (f.driver === "TOFSENSE" || f.driver === "SEN0676" ? tankEditor(f, i) : "") +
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
    '<div class="btns"><button class="btn d s keep" type="button" data-del="' + esc(f.id) + '">Remover função</button></div>';
};

/* ---------------- «Adicionar função»: Tipo → Pinos → Nome e opções ---------------- */
(function () {
  const STEPS = ["Tipo", "Pinos", "Nome e opções"];
  const W = { step: 1, d: null, p: [], o: [], showOff: false, q: "", busy: false, done: null, err: "" };
  const GROUP_IC = { "Luzes e tomadas": "i-bulb", "Estores e portões": "i-blind", "Iluminação LED": "i-strip", "Aquecimento e Clima": "i-flame", "Sensores": "i-temp" };
  function offered() { return offeredDrivers(); }
  function ensure() {
    if ($("ov-wz")) return;
    const el = document.createElement("div");
    el.className = "ov wz"; el.id = "ov-wz";
    el.setAttribute("role", "dialog"); el.setAttribute("aria-modal", "true"); el.setAttribute("aria-labelledby", "wz-t");
    el.innerHTML = '<div class="wbox"><div class="wh"><button class="btn s g keep" type="button" id="wz-b" aria-label="Passo anterior">' + ic("i-chev") +
      '</button><div class="sp"><b id="wz-t">Nova função</b><span id="wz-n"></span></div><button class="btn s g keep" type="button" data-wzx aria-label="Fechar">' + ic("i-x") +
      '</button></div><div class="wpb"><i id="wz-pb"></i></div><div class="wmn"><ol class="wst" id="wz-st"></ol><div class="wc" id="wz-c"></div></div><div class="wf" id="wz-f"></div></div>';
    document.body.appendChild(el);
  }
  function roles(d) {
    // Inputs first (what prepareNewFeature() takes as input1/input2), then the
    // relay outputs an actuator may drive (output1/output2; none = virtual).
    if (!d) return [];
    const r = [];
    for (let k = 0; k < d.pins; k++) {
      const lbl = d.l && d.l[k] ? d.l[k] : d.o ? "ENTRADA (botão)" : d.pins > 1 ? (k ? "Segundo pino" : "Pino") : "Pino";
      r.push({ kind: "in", k: k, label: lbl.charAt(0) + lbl.slice(1).toLowerCase() });
    }
    for (let k = 0; k < (d.o || 0); k++) r.push({ kind: "out", k: k, label: outputLabel(d.o, k).replace("SAÍDA (relé)", "Saída (relé)"), optional: true });
    return r;
  }
  function candidates(role) {
    const strip = W.d && W.d.v === 200;
    let pins = role.kind === "out" ? outputPins() : (config.usablePins || []).concat((config.inputOnlyPins || []).filter((p) => (config.usablePins || []).indexOf(p) < 0));
    // A board such as the SP803E drives its strip from its own GPIO (ledStripPin).
    if (strip && config.ledStripPin != null && pins.indexOf(config.ledStripPin) < 0) pins = [config.ledStripPin].concat(pins);
    return pins;
  }
  function chosen() { return W.p.concat(W.o).filter((x) => x != null); }
  function pinsOk() {
    const r = roles(W.d), owner = pinOwners(null), all = chosen();
    for (const x of r) {
      const v = x.kind === "in" ? W.p[x.k] : W.o[x.k];
      if (v == null && !x.optional) return "Escolhe o pino para «" + x.label + "».";
      if (v != null && owner[v]) return "GPIO" + v + " já está ocupado por «" + owner[v] + "».";
    }
    if (all.some((p, k) => all.indexOf(p) !== k)) return "Cada entrada e cada saída precisa do seu pino.";
    const outs = W.o.filter((x) => x != null);
    if (outs.length && W.d.o && outs.length !== W.d.o) return "Um estore com relés precisa das duas saídas (descer e subir), ou de nenhuma.";
    return "";
  }
  function paint() {
    ensure();
    const c = $("wz-c"), foot = $("wz-f"), n = W.d && W.d.pins === 0 && !W.d.o ? [1, 3] : [1, 2, 3];
    $("wz-n").textContent = W.done ? "" : "Passo " + (n.indexOf(W.step) + 1) + " de " + n.length;
    $("wz-pb").style.width = (W.done ? 100 : (n.indexOf(W.step) + 1) / n.length * 100) + "%";
    $("wz-b").style.visibility = W.step > 1 && !W.done ? "visible" : "hidden";
    $("wz-st").innerHTML = STEPS.map((s, k) => n.indexOf(k + 1) < 0 ? "" : '<li class="' + (W.step > k + 1 || W.done ? "d" : W.step === k + 1 ? "n" : "") + '"><i>' +
      (W.step > k + 1 || W.done ? "✓" : n.indexOf(k + 1) + 1) + "</i>" + s + "</li>").join("");
    if (W.done) {
      c.innerHTML = '<div class="res"><span class="big ok">' + ic("i-check") + '</span><h2 class="t">' + esc(W.done) + "</h2><p>" +
        (W.restart ? "O equipamento vai reiniciar para ligar os relés." : "Já aparece em Funções e no Início.") + "</p></div>";
      foot.innerHTML = '<button class="btn p keep" type="button" data-wzx>Fechar</button>';
      return;
    }
    if (W.step === 1) {
      const q = W.q.trim().toLowerCase();
      const groups = offered();
      c.innerHTML = '<h2 class="t">Que função queres criar?</h2><p class="lead">A placa valida a configuração antes de a criar.</p>' +
        '<label class="srch">' + ic("i-search") + '<input type="text" autocomplete="off" id="wz-q" placeholder="Procurar (ex.: estore, DHT22, radar)" value="' + esc(W.q) + '" aria-label="Procurar tipo"></label>' +
        (groups.length ? groups.map((g) => {
          const items = g.items.filter((d) => !q || (d.n + " " + d.t + " " + g.g).toLowerCase().indexOf(q) >= 0);
          if (!items.length) return "";
          return '<div class="tg"><h4>' + esc(g.g) + '</h4><div class="tgrid">' + items.map((d) =>
            '<button type="button" class="ty" data-ty="' + d.v + '" aria-pressed="' + (W.d === d) + '"><span class="bdg">' + ic(GROUP_IC[g.g] || "i-grid") +
            "</span><span><b>" + esc(d.n) + '</b><span class="d">' + (d.pins === 0 ? "Sem pinos" : d.pins + (d.pins > 1 ? " pinos" : " pino")) +
            (d.o ? " · relé opcional" : "") + "</span></span></button>").join("") + "</div></div>";
        }).join("") || '<div class="empty">Nenhum tipo corresponde à pesquisa.</div>' : '<div class="empty">Este firmware não tem funções para adicionar.</div>');
      foot.innerHTML = '<button class="btn g keep" type="button" data-wzx>Cancelar</button><button class="btn p keep" type="button" data-wzn' + (W.d ? "" : " disabled") + ">Continuar</button>";
      return;
    }
    if (W.step === 2) {
      const owner = pinOwners(null);
      c.innerHTML = '<h2 class="t">Que pinos usa?</h2><p class="lead">' + esc(W.d.n) + ". Só aparecem pinos livres desta placa.</p>" +
        roles(W.d).map((r) => {
          const cur = r.kind === "in" ? W.p[r.k] : W.o[r.k];
          const pins = candidates(r);
          const free = pins.filter((p) => !owner[p] && (chosen().indexOf(p) < 0 || p === cur));
          const off = pins.filter((p) => free.indexOf(p) < 0);
          return '<div class="slot' + (cur != null ? '" aria-pressed="true' : "") + '"><b>' + esc(r.label) + (r.optional ? "<small>Opcional · sem relé a função fica virtual</small>" : "") + "</b>" +
            (cur != null ? '<span class="chip ok mono">GPIO' + cur + "</span>" : '<span class="chip">por escolher</span>') + "</div>" +
            '<div class="cand" role="group" aria-label="' + esc(r.label) + '">' +
            (r.optional ? '<button type="button" data-pk="" data-r="' + r.kind + r.k + '" aria-pressed="' + (cur == null) + '">Nenhum</button>' : "") +
            free.map((p) => '<button type="button" data-pk="' + p + '" data-r="' + r.kind + r.k + '" aria-pressed="' + (p === cur) + '">' + p + "</button>").join("") +
            (!free.length ? '<span class="dim">Sem pinos livres para esta ligação.</span>' : "") + "</div>" +
            (off.length ? (W.showOff ? '<div class="cand">' + off.map((p) => '<button type="button" disabled title="' + esc(owner[p] ? "ocupado por " + owner[p] : "já escolhido") + '">' + p +
              "<small>" + esc(owner[p] || "escolhido") + "</small></button>").join("") + "</div>" : "") : "");
        }).join("") +
        '<div class="btns"><button type="button" class="btn s g keep" data-wzoff>' + (W.showOff ? "Esconder pinos indisponíveis" : "Ver pinos indisponíveis e porquê") + "</button></div>" +
        (W.err ? '<div class="note bad">' + ic("i-alert") + "<span>" + esc(W.err) + "</span></div>" : "");
      foot.innerHTML = '<button class="btn g keep" type="button" data-wzx>Cancelar</button><button class="btn p keep" type="button" data-wzn>Continuar</button>';
      return;
    }
    const d = W.d;
    c.innerHTML = '<h2 class="t">Nome e opções</h2><p class="lead">' + esc(d.n) + (chosen().length ? " · GPIO " + chosen().join(", ") : "") + "</p>" +
      '<label class="f"><span>Nome</span><input id="wz-name" maxlength="23" placeholder="ex.: Luz da cozinha" value="' + esc(W.name || "") + '"></label>' +
      (d.v === 200 ? '<label class="f"><span>Número de LEDs</span><input type="number" id="wz-leds" min="1" max="600" value="' + (W.leds || 60) + '"></label>' : "") +
      (d.v === DEYE_DRIVER ? '<div class="r2"><label class="f"><span>IP ou nome do logger</span><input id="wz-deye-host" maxlength="63" placeholder="ex.: 192.168.1.50" autocomplete="off"></label>' +
        '<label class="f"><span>Nº de série do logger</span><input id="wz-deye-serial" inputmode="numeric" maxlength="10" placeholder="ex.: 2712345678" autocomplete="off"></label></div>' +
        '<div class="r2"><label class="f"><span>Modelo</span><select id="wz-deye-model"><option value="3P">Trifásico (…LP3)</option><option value="1P">Monofásico (…LP1)</option></select></label>' +
        '<label class="f"><span>Endereço Modbus</span><input type="number" id="wz-deye-slave" min="1" max="247" value="1"></label>' +
        '<label class="f"><span>Intervalo (s)</span><input type="number" id="wz-deye-interval" min="10" max="3600" value="30"></label></div>' +
        '<div class="note">' + ic("i-info") + "<span>O logger é o módulo Wi-Fi Solarman ligado ao inversor; o número de série está impresso nele.</span></div>" : "") +
      (d.v === DEYE_BLE_DRIVER ? '<div class="r2"><label class="f"><span>Endereço Bluetooth do logger</span><input id="wz-deyeble-address" maxlength="17" placeholder="vazio = procurar" autocomplete="off"></label>' +
        '<label class="f"><span>Nome do logger (opcional)</span><input id="wz-deyeble-name" maxlength="31" placeholder="ex.: nº de série do logger" autocomplete="off"></label></div>' +
        '<div class="r2"><label class="f"><span>Modelo</span><select id="wz-deyeble-model"><option value="3P">Trifásico (…LP3)</option><option value="1P">Monofásico (…LP1)</option></select></label>' +
        '<label class="f"><span>Endereço Modbus</span><input type="number" id="wz-deyeble-slave" min="1" max="247" value="1"></label>' +
        '<label class="f"><span>Intervalo (s)</span><input type="number" id="wz-deyeble-interval" min="10" max="3600" value="30"></label></div>' : "") +
      (W.err ? '<div class="note bad">' + ic("i-alert") + "<span>" + esc(W.err) + "</span></div>" : "");
    foot.innerHTML = '<button class="btn g keep" type="button" data-wzx>Cancelar</button><button class="btn p keep' + (W.busy ? " busy" : "") + '" type="button" data-wzgo>' + (W.busy ? "A criar…" : "Criar função") + "</button>";
  }
  async function create() {
    const d = W.d;
    W.name = ($("wz-name").value || "").trim();
    if (!W.name) { W.err = "Dá um nome à função."; paint(); return; }
    const body = { name: W.name, driver: d.v };
    if (d.pins > 0) body.input1 = W.p[0];
    if (d.pins > 1) body.input2 = W.p[1];
    const outs = W.o.filter((x) => x != null);
    // Without outputs the device makes it virtual, as it always has.
    if (outs.length) body.output1 = outs[0];
    if (outs.length > 1) body.output2 = outs[1];
    if (d.v === 201) { body.dallas = W.p[0]; body.pump = W.p[1]; }
    if (d.v === 200) {
      const n = parseInt($("wz-leds").value, 10);
      if (!(n >= 1 && n <= 600)) { W.err = "O número de LEDs tem de ser entre 1 e 600."; paint(); return; }
      W.leds = n; body.leds = n;
    }
    if (d.v === DEYE_DRIVER) {
      const deye = readDeyeFields((k) => $("wz-deye-" + k).value);
      if (deye.err) { W.err = deye.err; paint(); return; }
      delete body.input1;
      Object.assign(body, deye);
    }
    if (d.v === DEYE_BLE_DRIVER) {
      const deye = readDeyeBleFields((k) => $("wz-deyeble-" + k).value);
      if (deye.err) { W.err = deye.err; paint(); return; }
      delete body.input1;
      Object.assign(body, deye);
    }
    W.err = ""; W.busy = true; paint();
    try {
      const created = await api("/features", { method: "POST", body: JSON.stringify(body) });
      // One with relays starts, like a template, after the restart the device
      // now does; the flag is the reply's, not configuration to send back.
      const restarting = !!(created && created.restartRequired === true);
      if (created) delete created.restartRequired;
      if (created && Array.isArray(created.features)) config = adopt(created);
      else config = adopt(await readConfig());
      W.busy = false; W.done = "«" + W.name + "» criada"; W.restart = restarting;
      paint();
      renderAll(); wireFeatureEvents();
      toast(restarting ? "Função criada — o dispositivo vai reiniciar." : "Função criada", "ok");
      if (restarting) awaitRestart("Função criada.");
    } catch (e) {
      W.busy = false;
      W.err = featureError(e);
      // A pin the device refused sends the person back to the pins.
      const code = e && e.body && e.body.result;
      if ((code === 2 || code === 4 || code === 5) && d.pins > 0) W.step = 2;
      paint();
    }
  }
  function close() { const o = $("ov-wz"); if (o) o.classList.remove("on"); }
  EIOT.wizard = {
    open: function (opts) {
      Object.assign(W, { step: 1, d: null, p: [], o: [], showOff: false, q: "", busy: false, done: null, err: "", name: "", leds: 60, restart: false });
      ensure(); paint();
      $("ov-wz").classList.add("on");
      const pre = opts && opts.pin;
      if (pre != null) W.prePin = pre; else W.prePin = null;
      setTimeout(() => { const q = $("wz-q"); if (q) q.focus(); }, 50);
    },
  };
  document.addEventListener("click", (ev) => {
    const t = ev.target;
    if (!(t instanceof Element) || !t.closest("#ov-wz")) return;
    if (t.closest("[data-wzx]") || t.id === "ov-wz") { close(); return; }
    const ty = t.closest("[data-ty]");
    if (ty) {
      W.d = driverInfo(parseInt(ty.dataset.ty, 10)); W.p = []; W.o = [];
      // A board such as the SP803E: its strip pin, chosen by default.
      if (W.d && W.d.v === 200 && config.ledStripPin != null && !pinOwners(null)[config.ledStripPin]) W.p[0] = config.ledStripPin;
      else if (W.prePin != null && W.d && W.d.pins > 0) W.p[0] = W.prePin;
      paint(); return;
    }
    const pk = t.closest("[data-pk]");
    if (pk) {
      const r = pk.dataset.r, k = parseInt(r.slice(r.length - 1), 10), list = r.indexOf("in") === 0 ? W.p : W.o;
      list[k] = pk.dataset.pk === "" ? null : parseInt(pk.dataset.pk, 10);
      W.err = ""; paint(); return;
    }
    if (t.closest("[data-wzoff]")) { W.showOff = !W.showOff; paint(); return; }
    if (t.closest("#wz-b")) { W.err = ""; W.step = W.step === 3 && W.d && W.d.pins === 0 && !W.d.o ? 1 : W.step - 1; paint(); return; }
    if (t.closest("[data-wzn]")) {
      if (W.step === 1) { if (!W.d) return; W.step = W.d.pins === 0 && !W.d.o ? 3 : 2; }
      else if (W.step === 2) { W.err = pinsOk(); if (W.err) { paint(); return; } W.step = 3; }
      paint(); return;
    }
    if (t.closest("[data-wzgo]")) { if (!W.busy) create(); }
  });
  window.addEventListener("hashchange", close);
  document.addEventListener("input", (ev) => { if (ev.target.id === "wz-q") { W.q = ev.target.value; const pos = ev.target.selectionStart; paint(); const q = $("wz-q"); q.focus(); q.setSelectionRange(pos, pos); } });
})();

/* ---------------- water meter: guided calibration ----------------
   The board measures; the panel only says what to do with the taps and shows
   where the board is. Three steps: all water shut (the noise), one tap open
   (the signal, over five turns of the dial), then the verdict to save. */
const WCAL = { id: null, open: false, st: null, busy: false, err: "", timer: null };
const wcalNum = (n) => String(Math.round(Number(n) || 0)).replace(/\B(?=(\d{3})+(?!\d))/g, " ");
const wcalRatio = (noise, signal) => (noise > 0 && signal > 0 ? Math.floor(signal / noise) : 0);
const wcalBar = (done, of) => '<div class="bar"><i style="width:' + Math.max(4, Math.min(100, Math.round(100 * done / of))) + '%"></i></div>';
const wcalRows = (noise, signal) =>
  '<div class="wcal-rows"><div><span>Parado</span><b>' + wcalNum(noise) + "</b></div>" +
  "<div><span>Com água</span><b>" + wcalNum(signal) + "</b></div>" +
  "<div><span>Margem</span><b>" + wcalRatio(noise, signal) + (wcalRatio(noise, signal) === 1 ? " vez" : " vezes") + "</b></div></div>";
const wcalBtn = (act, label, cls) => '<button type="button" class="btn s' + (cls ? " " + cls : "") + '" data-wcal="' + act + '"' + (WCAL.busy ? " disabled" : "") + ">" + label + "</button>";

function waterCalBody(f) {
  const mine = WCAL.id === f.id, st = mine ? WCAL.st : null, phase = st ? st.phase : "idle";
  const err = mine && WCAL.err ? '<p class="note bad" style="margin:10px 0 0">' + esc(WCAL.err) + "</p>" : "";
  if (mine && WCAL.open && phase === "quiet")
    return '<span class="wcal-k">Passo 1 de 3</span><b class="wcal-t">A medir com a água fechada</b>' +
      "<p>Não abras nenhuma torneira. Demora cerca de 25 segundos.</p>" +
      wcalBar(Math.min(st.elapsed || 0, 25), 25) + '<div class="btns">' + wcalBtn("cancel", "Cancelar") + "</div>" + err;
  if (mine && WCAL.open && phase === "flow")
    return '<span class="wcal-k">Passo 2 de 3</span><b class="wcal-t">Abre uma torneira</b>' +
      "<p>Deixa correr até a roda do contador dar " + (st.turnsNeeded || 5) + " voltas. Voltas detetadas: <b>" + (st.turns || 0) + " de " + (st.turnsNeeded || 5) + "</b>.</p>" +
      wcalBar(st.turns || 0, st.turnsNeeded || 5) + '<div class="btns">' + wcalBtn("cancel", "Cancelar") + "</div>" + err;
  if (mine && WCAL.open && phase === "done") {
    const ok = st.quality === "good" || st.quality === "weak";
    return '<span class="wcal-k">Passo 3 de 3</span><b class="wcal-t">' +
      (st.quality === "good" ? "Sinal bom" : st.quality === "weak" ? "Sinal fraco, mas chega" : "Sinal insuficiente") + "</b>" +
      (st.quality === "good" ? "<p>O sensor distingue bem a roda do ruído.</p>" :
        st.quality === "weak" ? "<p>Funciona, mas com pouca folga. Se puderes, aproxima o sensor da roda do contador e repete.</p>" :
          "<p>O sensor não distingue a roda do ruído, por isso nada foi guardado. Aproxima o sensor da roda do contador, fixa-o bem, afasta o cabo de cabos elétricos e repete.</p>") +
      wcalRows(st.noise, st.signal) +
      '<div class="btns">' + (ok ? wcalBtn("save", "Guardar calibração", "p") : "") + wcalBtn("start", "Repetir") + wcalBtn("cancel", ok ? "Cancelar" : "Fechar") + "</div>" + err;
  }
  if (mine && WCAL.open && phase === "failed")
    return '<span class="wcal-k">Passo 2 de 3</span><b class="wcal-t">Não vi a roda a rodar</b>' +
      "<p>Com a torneira aberta o sensor não contou " + (st.turnsNeeded || 5) + " voltas. Confirma que o sensor está em cima da roda do contador e repete.</p>" +
      '<div class="btns">' + wcalBtn("start", "Repetir") + wcalBtn("cancel", "Fechar") + "</div>" + err;
  if (mine && WCAL.open)
    return '<span class="wcal-k">Passo 1 de 3</span><b class="wcal-t">Fecha toda a água da casa</b>' +
      "<p>Torneiras, máquinas e rega. O sensor vai ouvir o contador parado.</p>" +
      '<div class="btns">' + wcalBtn("start", "A água está fechada", "p") + wcalBtn("close", "Cancelar") + "</div>" + err;
  const done = f.waterNoise > 0 && f.waterSignal > 0;
  return '<span class="wcal-k">Calibração</span>' +
    (done ? "<p>Calibrado neste contador.</p>" + wcalRows(f.waterNoise, f.waterSignal) :
      "<p>Por calibrar. O sensor usa a sensibilidade de origem; se contar água com tudo fechado, calibra-o.</p>") +
    '<div class="btns">' + wcalBtn("open", done ? "Calibrar de novo" : "Calibrar", done ? "" : "p") + (done ? wcalBtn("clear", "Apagar calibração") : "") + "</div>" + err;
}

function waterCalBlock(f) {
  return '<div class="wcal" data-wcal-id="' + esc(f.id) + '">' + waterCalBody(f) + "</div>";
}

function wcalPaint() {
  const box = document.querySelector(".wcal[data-wcal-id]");
  const f = box && config.features.find((x) => x.id === box.dataset.wcalId);
  if (box && f) box.innerHTML = waterCalBody(f);
  return !!(box && f);
}

async function wcalSend(action) {
  const st = await api("/water/calibrate", { method: "POST", body: JSON.stringify({ id: WCAL.id, action: action }) });
  WCAL.st = st;
  const f = config.features.find((x) => x.id === WCAL.id);
  if (f && st) { f.waterNoise = st.savedNoise || 0; f.waterSignal = st.savedSignal || 0; }
  return st;
}

function wcalPoll() {
  clearTimeout(WCAL.timer);
  const active = WCAL.open && WCAL.st && (WCAL.st.phase === "quiet" || WCAL.st.phase === "flow");
  if (!active) return;
  WCAL.timer = setTimeout(async () => {
    // The editor was closed: leave the board to finish or time out by itself.
    if (!document.querySelector('.wcal[data-wcal-id="' + WCAL.id + '"]')) return;
    try { await wcalSend("status"); WCAL.err = ""; } catch (e) { WCAL.err = "Sem resposta da placa. A tentar de novo."; }
    wcalPaint(); wcalPoll();
  }, 1000);
}

document.addEventListener("click", async (ev) => {
  const b = ev.target instanceof Element ? ev.target.closest("[data-wcal]") : null;
  const box = b && b.closest(".wcal[data-wcal-id]");
  if (!box || WCAL.busy) return;
  const act = b.dataset.wcal;
  if (WCAL.id !== box.dataset.wcalId) { WCAL.id = box.dataset.wcalId; WCAL.st = null; }
  WCAL.err = "";
  if (act === "open") { WCAL.open = true; WCAL.st = null; wcalPaint(); return; }
  if (act === "close") { WCAL.open = false; wcalPaint(); return; }
  WCAL.busy = true; wcalPaint();
  try {
    const st = await wcalSend(act);
    if (st && st.applied === false)
      WCAL.err = act === "start" ? "O sensor ainda está a arrancar. Espera um minuto e tenta de novo." : "A placa não aceitou o pedido. Repete a calibração.";
    else if (act === "save") { WCAL.open = false; toast("Calibração guardada"); }
    else if (act === "clear") toast("Calibração apagada");
    else if (act === "cancel") WCAL.open = false;
  } catch (e) {
    WCAL.err = e && e.status === 404 ? "Esta versão do firmware ainda não tem calibração." : "Sem resposta da placa.";
  }
  WCAL.busy = false; wcalPaint(); wcalPoll();
});

/* Edits inside an open function editor (Funções). */
document.addEventListener("change", (ev) => {
  if (!(ev.target instanceof Element)) return;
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
    if (key === "levelMode") {
      // The distances only make sense for a tank: redraw to show or hide them.
      if (config.features[i] && (f.value === "TANK" || f.value === "DISTANCE")) {
        config.features[i].levelMode = f.value;
        markDirty();
        renderFeatures();
      }
      return;
    }
    if (key === "levelEmptyCm" || key === "levelFullCm") {
      // Blank (or nonsense) is «not set», sent as 0.
      if (config.features[i]) {
        const cm = parseFloat(f.value);
        config.features[i][key] = cm > 0 && cm <= 5000 ? Math.round(cm * 10) / 10 : 0;
        markDirty();
      }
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
});
