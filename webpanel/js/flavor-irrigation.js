/* EasyIot web panel v2 — «Rega» flavor screen (irrigation controller, C6).
   Loaded on demand after flavor-base.js; shares index.js's globals. */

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

/* Only the countdown, never the whole card: the card holds a select and two
   checkboxes, and rebuilding them once a second would shut the dropdown under
   the finger of whoever is using it. */
function refreshIrrRunning() {
  const el = $("irr-running-list");
  if (el) el.innerHTML = runningLines(irrigation.running);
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

/* ---------------- Rega: the v2 screen ----------------
   Programs run on the device; this screen edits and shows them. The helpers
   above are v1's, unchanged; the render functions below draw the v2 cards with
   the same ids and data attributes, so the v1 rules (one select that must not be
   rebuilt mid-use, a countdown that only repaints rings and labels) still hold. */
let irrEl = null;
const irrOpen = {};
const ICONS = { play: ic("i-play"), stop: ic("i-stop") };

function irrNext() {
  // The next start among the enabled programs, by the browser's clock.
  const now = new Date(), m = now.getHours() * 60 + now.getMinutes();
  for (let k = 0; k < 8; k++) {
    const d = (now.getDay() + k) % 7;
    const hits = (irrigation.programs || []).map((p, i) => [p, i]).filter((x) => x[0].enabled && (x[0].zones || []).length &&
      ((x[0].weekdays >> d) & 1) && (k > 0 || x[0].startMinute > m)).sort((a, b) => a[0].startMinute - b[0].startMinute);
    if (hits.length) return { p: hits[0][0], i: hits[0][1], k: k, d: d };
  }
  return null;
}
function irrWhen(n) {
  return (n.k === 0 ? "Hoje" : n.k === 1 ? "Amanhã" : WEEKDAY_NAMES[n.d].charAt(0).toUpperCase() + WEEKDAY_NAMES[n.d].slice(1)) + " às " + hhmm(n.p.startMinute);
}
function irrProgLabel(run) {
  if (run.manual) return "MANUAL";
  const i = (irrigation.programs || []).findIndex((p) => p.id === run.programId);
  return i >= 0 ? "PROGRAMA " + (i + 1) : "PROGRAMA";
}
function runningLines(run) {
  if (!run) {
    const n = irrigation.enabled && config.clockSynced ? irrNext() : null;
    const head = !irrigation.enabled ? "PROGRAMAS DESLIGADOS" : !config.clockSynced ? "PROGRAMAS EM PAUSA" : n ? "À ESPERA DO PRÓXIMO PROGRAMA" : "SEM PROGRAMAS";
    const big = !irrigation.enabled ? "Parado" : !config.clockSynced ? "Não sei que horas são" : n ? irrWhen(n) : "Nada agendado";
    const sub = n ? "Programa " + (n.i + 1) + " · " + n.p.zones.length + (n.p.zones.length === 1 ? " zona · " : " zonas · ") + programElapsed(n.p, maxZones()) + " min"
      : "A rega manual está disponível";
    return '<div class="fx-big">' + fxBdg("i-drop") + '<div style="flex:1;min-width:0"><div class="fx-cn">' + head + "</div>" +
      '<div class="irr-bign">' + esc(big) + '</div><div class="dim" style="font-weight:700">' + esc(sub) + "</div></div></div>";
  }
  return runningZones(run).map((z) => {
    const c = zoneClocks[z.zone], f = c && c.total ? z.secondsLeft / c.total : 1;
    return '<div class="fx-big"><div class="fx-dial on" style="width:76px;height:76px;flex:none">' + fxDial(f, ic("i-drop")) + "</div>" +
      '<div style="flex:1;min-width:0"><div class="fx-cn">A REGAR · ' + irrProgLabel(run) + '</div><div class="irr-bign">' + esc(zoneName(z.zone)) + "</div>" +
      '<div class="dim" style="font-weight:700">Faltam <span class="mono">' + mmss(z.secondsLeft) + "</span></div></div></div>";
  }).join("");
}
function irrSwitch(a, on, title, sub) {
  return '<button type="button" class="sw-row" role="switch" aria-checked="' + !!on + '" data-fa="' + a + '"><div>' + title + "<small>" + sub + '</small></div><span class="swt"></span></button>';
}
function renderIrrStatus() {
  if (!hasModule("irrigation")) {
    $("irr-status").innerHTML = '<div class="card fx-card">' + fxNote("info", "", "O agendador de rega não está disponível nesta versão do firmware. " +
      "As válvulas continuam a abrir e fechar à mão, como qualquer relé.") + "</div>";
    return;
  }
  const run = irrigation.running;
  const rain = (config.features || []).find((f) => f.driver === "RAIN");
  const raining = rain ? /rain/i.test(String(rain.state)) : false;
  const noClock = !config.clockSynced;
  $("irr-status").innerHTML =
    (noClock ? fxNote("bad", "Sem hora certa (NTP): os programas não correm", "A rega manual continua disponível. O equipamento não rega por programa sem saber que horas são, em vez de adivinhar.",
      fxLink("Ver Wi-Fi", "#/wifi", "p", "i-wifi") + fxLink("Ver hora no Sistema", "#/sistema", "")) : "") +
    '<div class="card fx-card"><div id="irr-running-list">' + runningLines(run) + "</div>" +
    (run ? '<div class="btns"><button type="button" class="btn d" id="irr-stop">' + ic("i-stop") + "Parar rega</button></div>" : "") +
    '<div class="fx-lbl" style="margin-top:18px">Regras</div>' +
    irrSwitch("ren", irrigation.enabled, "Programas ativos", "Desliga para parar todos os programas sem os apagar.") +
    irrSwitch("rrain", irrigation.skipOnRain, "Saltar o ciclo se estiver a chover" + (raining ? ' <span class="chip warn">está a chover</span>' : ""),
      "Vê-se quando o ciclo começa, não zona a zona.") +
    '<div class="fx-stp"><div><b>Zonas ao mesmo tempo</b><small>As que a pressão da água alimenta. Com um valor alto demais rega-se tudo mal.</small></div>' +
    '<label class="fx-fld" style="margin:0;min-width:84px"><select id="irr-max" aria-label="Zonas ao mesmo tempo">' + [1, 2, 3, 4, 5].map((n) =>
      '<option value="' + n + '"' + (maxZones() === n ? " selected" : "") + ">" + n + "</option>").join("") + "</select></label></div>" +
    (rain ? '<div class="fx-link' + (raining ? " warn" : "") + '" style="margin-top:12px"><span class="dot">●</span><div><b>Sensor de chuva: ' +
      (raining ? "a chover" : "seco") + "</b><span>" + esc(rain.name) + "</span></div></div>" : "") + "</div>";
}
function renderIrrZones() {
  const run = irrigation.running;
  const limit = maxZones();
  $("irr-zones-note").textContent = limit === 1
    ? "Só uma zona rega de cada vez — é o que a pressão da água alimenta. Abrir uma fecha "
      + "a que estiver aberta, venha o comando daqui, do botão na parede ou da app."
    : "Regam até " + limit + " zonas ao mesmo tempo. Abrir mais fecha a que estiver aberta "
      + "há mais tempo, venha o comando daqui, do botão na parede ou da app.";
  zones().forEach(readZoneClock);
  $("irr-zones").innerHTML = zones().map((z) => {
    const on = String(z.state) === "100";
    return '<button type="button" class="fx-z' + (on ? " on" : "") + '" data-zone="' + esc(z.id) + '"' +
      ' aria-label="' + esc((on ? "Fechar " : "Regar ") + z.name) + '">' +
      '<span class="fx-dial' + (on ? " on" : "") + '"><svg class="ring" viewBox="0 0 72 72" aria-hidden="true">' +
      '<circle class="tr" cx="36" cy="36" r="32"></circle>' +
      '<circle class="fl" cx="36" cy="36" r="32" data-zring="' + esc(z.id) + '"' +
      ' stroke-dasharray="' + RING + '" stroke-dashoffset="' + RING + '"></circle></svg>' +
      '<span class="g">' + (on ? ICONS.stop : ICONS.play) + "</span></span>" +
      "<b>" + esc(z.name) + '</b><small data-zsub="' + esc(z.id) + '">' + zoneSubtitle(run, z.id) + "</small></button>";
  }).join("");
  paintZoneClocks();
}
function irrSum(prog) {
  const days = [1, 2, 3, 4, 5, 6, 0].filter((d) => (prog.weekdays >> d) & 1).map((d) => WEEKDAY_NAMES[d].slice(0, 3)).join(", ");
  const n = (prog.zones || []).length;
  return hhmm(prog.startMinute) + " · " + (days || "sem dias") + " · " + n + (n === 1 ? " zona" : " zonas") + " · " + programTotal(prog) + " min" + (prog.enabled ? "" : " · desligado");
}
function irrNoteText(prog) {
  return (!(prog.zones || []).length
    ? "Sem zonas escolhidas — este programa não rega nada."
    : !prog.weekdays
      ? "Sem dias escolhidos — este programa não corre."
      : programSummary(prog)) +
    (prog.enabled ? "" : " Programa desligado.");
}
function renderIrrPrograms() {
  const list = irrigation.programs || [];
  if (!hasModule("irrigation")) {
    $("irr-programs").innerHTML = list.length
      ? list.map((prog, i) => '<div class="fx-prog fx-off"><div class="fx-ph"><div><b>Programa ' + (i + 1) + '</b><small>' +
          ((prog.zones || []).length && prog.weekdays ? esc(irrSum(prog)) : "Sem zonas ou dias.") + '</small></div><span class="chip">Indisponível</span></div></div>').join("") +
        '<p class="sub" style="margin-top:10px">Não disponível nesta versão do firmware. Os programas ficam ' +
        "guardados no equipamento e voltam a correr numa versão com rega.</p>"
      : '<p class="sub">O agendador de rega não está disponível nesta versão do firmware.</p>';
    return;
  }
  const noClock = !config.clockSynced;
  $("irr-programs").innerHTML = list.length ? list.map((prog, i) => {
    const open = !!irrOpen[prog.id], warn = !(prog.zones || []).length || !prog.weekdays;
    return '<div class="fx-prog irr-prog' + (noClock ? " fx-off" : "") + '" data-pi="' + i + '"><div class="fx-ph"><div><b>Programa ' + (i + 1) + '</b><small class="irr-sum">' +
      esc(irrSum(prog)) + "</small></div>" +
      ((prog.zones || []).length && prog.enabled && !noClock ? '<button type="button" class="btn s" data-iprun="' + prog.id + '">Regar agora</button>' : "") +
      '<button type="button" class="btn s g" data-fa="po:' + prog.id + '" aria-expanded="' + open + '" aria-label="Editar programa ' + (i + 1) + '">' + ic(open ? "i-up" : "i-edit") + "</button></div>" +
      (!open ? "" :
        '<label class="fx-chk"><input type="checkbox" data-ip="enabled" data-pi="' + i + '"' + (prog.enabled ? " checked" : "") + "> Programa ativo</label>" +
        '<div class="fx-lbl" style="margin-top:12px">Hora de início</div><label class="fx-fld"><input type="time" data-ip="start" data-pi="' + i + '" value="' +
        hhmm(prog.startMinute) + '" aria-label="Hora de início"></label>' +
        '<div class="fx-lbl">Dias</div><div class="fx-days">' + WEEKDAY_LABELS.map((lbl, d) => '<button type="button" data-ipday="' + i + ":" + d + '" aria-pressed="' +
          (((prog.weekdays >> d) & 1) === 1) + '" title="' + WEEKDAY_NAMES[d] + '" aria-label="' + WEEKDAY_NAMES[d] + '">' + lbl + "</button>").join("") + "</div>" +
        '<div class="fx-lbl">Zonas e duração</div>' + zones().map((z) => {
          const entry = (prog.zones || []).find((x) => x.uniqueId === z.id);
          return '<div class="fx-zl' + (entry ? "" : " dis") + '"><input type="checkbox" class="ck" data-ipz="' + i + ":" + esc(z.id) + '"' + (entry ? " checked" : "") +
            ' aria-label="' + esc(z.name) + '"><b>' + esc(z.name) + '</b><span class="mn"><input type="number" min="1" max="240" inputmode="numeric" data-ipmin="' + i + ":" + esc(z.id) +
            '" value="' + (entry ? entry.minutes : 10) + '"' + (entry ? "" : " disabled") + ' aria-label="Minutos em ' + esc(z.name) + '"> min</span></div>';
        }).join("") +
        '<p class="note irr-note ' + (warn ? "bad" : "ok") + '" style="margin-top:12px">' + esc(irrNoteText(prog)) + "</p>" +
        '<div class="btns"><button type="button" class="btn d s" data-ipdel="' + i + '">' + ic("i-trash") + "Remover programa</button></div>") + "</div>";
  }).join("")
    : '<div class="fx-empty" style="padding:14px 0 6px;margin:0">' + fxBdg("i-clock") + '<h2 style="font-size:20px">Ainda não há programas</h2>' +
      "<p>Cria um para a rega correr sozinha: escolhe a hora, os dias e quantos minutos cada zona rega.</p></div>";
}
/* Editing a field must not rebuild the list it lives in: only the derived bits. */
function refreshProgramNote(i) {
  const card = document.querySelector('.irr-prog[data-pi="' + i + '"]');
  if (!card) return;
  const prog = irrigation.programs[i];
  const sum = card.querySelector(".irr-sum");
  if (sum) sum.textContent = irrSum(prog);
  const note = card.querySelector(".irr-note");
  if (!note) return;
  const dead = !(prog.zones || []).length || !prog.weekdays;
  note.className = "note irr-note " + (dead ? "bad" : "ok");
  note.textContent = irrNoteText(prog);
}
function renderIrrigationTab() {
  if (!irrEl) return;
  const has = zones().length > 0;
  if (!has) {
    irrEl.innerHTML = fxHead("Rega", "Controlador de rega", fxChip("", "Sem zonas")) + fxEmpty("i-drop", "Ainda não há zonas de rega",
      "Cada zona é uma válvula ligada a um relé do equipamento. Adiciona a primeira e depois cria programas para a rega correr sozinha.",
      '<ol class="fx-steps"><li>Escolhe «Válvula de rega» ao adicionar uma função.</li><li>Dá-lhe um nome (por exemplo «Relvado da frente») e escolhe o pino do relé.</li>' +
      "<li>Define quantas zonas a pressão da água alimenta ao mesmo tempo.</li></ol>", fxBtn("Adicionar a primeira zona", "mk", "p", "i-plus"));
    return;
  }
  irrigation = config.irrigation ||
    { enabled: true, skipOnRain: true, maxConcurrentZones: 1, programs: [] };
  irrDirty = false;
  irrEl.innerHTML = fxHead("Rega", zones().length + (zones().length === 1 ? " zona" : " zonas") + " · " + maxZones() + " de cada vez",
    !config.clockSynced && hasModule("irrigation") ? fxChip("warn", "Sem hora certa") : null) +
    '<div class="fx-in"><div id="irr-status"></div>' +
    fxCard("Zonas", '<span class="chip">toque = regar / parar</span>', '<div class="fx-zn" id="irr-zones"></div><p class="sub" style="margin-top:12px" id="irr-zones-note"></p>') +
    fxCard("Programas", '<span id="irr-prog-btns"><button type="button" class="btn s" id="irr-add">' + ic("i-plus") + "Novo programa</button></span>",
      '<p class="sub" id="irr-programs-note" style="margin:-4px 0 12px">Correm no equipamento, mesmo sem Internet nem app.</p><div id="irr-programs"></div>' +
      '<div class="btns" style="margin-top:14px"><button type="button" class="btn p" id="irr-save" disabled>Guardar programas</button></div><p class="sub" id="irr-msg" role="status"></p>') + "</div>";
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
async function saveIrrigation() {
  const body = {
    enabled: !!irrigation.enabled,
    skipOnRain: !!irrigation.skipOnRain,
    maxConcurrentZones: parseInt($("irr-max").value, 10) || 1,
    programs: irrigation.programs || [],
  };
  const msg = $("irr-msg");
  msg.textContent = "A guardar…";
  try {
    irrigation = await api("/irrigation", { method: "POST", body: JSON.stringify(body) });
    config.irrigation = irrigation;
    irrDirty = false;
    $("irr-save").disabled = true;
    msg.textContent = "Programas guardados no equipamento.";
    toast("Programas guardados", "ok");
    renderIrrStatus();
    renderIrrPrograms();
  } catch (e) {
    if (e.auth) return;
    msg.textContent = "O equipamento recusou os programas.";
    toast("O equipamento recusou os programas", "err");
  }
}

/* v1's listeners for the zone dial and the program editor, scoped to this screen. */
document.addEventListener("click", (ev) => {
  if (!irrEl || !irrigation || !(ev.target instanceof Element) || !ev.target.closest("#flv")) return;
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
    day.setAttribute("aria-pressed", String(((prog.weekdays >> Number(parts[1])) & 1) === 1));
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
    if (!armed(pdel, "Confirmar?")) return;
    irrigation.programs.splice(Number(pdel.dataset.ipdel), 1);
    markIrrDirty();
    renderIrrPrograms();
    return;
  }
  if (ev.target.closest("#irr-add")) {
    irrigation.programs = irrigation.programs || [];
    const id = Math.max(0, ...irrigation.programs.map((x) => x.id || 0)) + 1;
    irrigation.programs.push({ id: id, enabled: true, startMinute: 420, weekdays: 0b0111110, zones: [] });
    irrOpen[id] = true;
    markIrrDirty();
    renderIrrPrograms();
  }
});
document.addEventListener("change", (ev) => {
  if (!irrEl || !irrigation || !(ev.target instanceof Element) || !ev.target.closest("#flv")) return;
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
      // The zones run in the order they are stored: keep it equal to the list's.
      const order = zones().map((z) => z.id);
      prog.zones.sort((a, b) => order.indexOf(a.uniqueId) - order.indexOf(b.uniqueId));
    } else {
      prog.zones = prog.zones.filter((z) => z.uniqueId !== zid);
    }
    const mins = document.querySelector('[data-ipmin="' + parts[0] + ":" + zid + '"]');
    if (mins) mins.disabled = !ipz.checked;
    ipz.closest(".fx-zl").classList.toggle("dis", !ipz.checked);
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
  if (ev.target.id === "irr-max") {
    irrigation.maxConcurrentZones = parseInt(ev.target.value, 10) || 1;
    // The zones note and every program summary state the rule in words.
    renderIrrZones();
    (irrigation.programs || []).forEach((_, i) => refreshProgramNote(i));
    markIrrDirty();
  }
});

/* The countdown is kept here so a ring drains every second; the device is
   re-read now and then in case a program moved on to the next zone. */
setInterval(() => {
  if (!irrigation || mountedFlavor !== "irrigation" || !irrEl) return;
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
  if (!irrigation || mountedFlavor !== "irrigation" || !irrEl || irrDirty || document.hidden) return;
  readConfig().then((c) => {
    const before = irrShape(irrigation);
    irrigation = c.irrigation || irrigation;
    config.irrigation = irrigation;
    (c.features || []).forEach((fresh) => {
      const zone = (config.features || []).find((f) => f.id === fresh.id);
      if (!zone || !isZone(zone)) return;
      zone.state = fresh.state;
      zone.value = fresh.value;
      zone.secondsLeft = fresh.secondsLeft;
      zone.totalSeconds = fresh.totalSeconds;
      readZoneClock(zone);
    });
    if (irrShape(irrigation) === before) { refreshIrrRunning(); paintZoneClocks(); }
    else { renderIrrStatus(); renderIrrZones(); }
  }).catch(() => {});
}, 15000);

EIOT.registerFlavor("irrigation", {
  mount(el) { irrEl = el; renderIrrigationTab(); },
  unmount() { irrEl = null; },
  event(id, data) {
    const current = (config.features || []).find((f) => f.id === id);
    if (!irrEl || !irrigation || !current || !isZone(current)) return;
    const open = (parseInt(data, 10) || 0) > 0, run = irrigation.running;
    seedZoneClock(current, open, run);
    if (run && (open ? !isRunningZone(run, current.id) : isRunningZone(run, current.id))) {
      irrigation.running = null;
      renderIrrStatus();
    }
    renderIrrZones();
  },
  act(k, p, b) {
    if (k === "mk") withWizard(() => EIOT.wizard.open());
    else if (k === "ren" || k === "rrain") {
      const key = k === "ren" ? "enabled" : "skipOnRain";
      irrigation[key] = !irrigation[key];
      b.setAttribute("aria-checked", String(irrigation[key]));
      markIrrDirty();
    } else if (k === "po") { irrOpen[p[1]] = !irrOpen[p[1]]; renderIrrPrograms(); }
  },
});
