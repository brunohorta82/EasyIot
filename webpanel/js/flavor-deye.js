/* EasyIot web panel v2 — «Inversor» flavor screen (Deye over Solarman or WiBLE).
   Reads the inverter feature's state (the JSON the firmware publishes after each
   poll) and redraws on its events. A failed poll carries no figures, so the last
   good reading stays on screen, dated. */
let dyEl = null;
const dyGood = {};    // feature id -> { o: last reading with figures, at: ms }
// "Porta GEN" only comes from an inverter that uses the port: the firmware
// then sends a seventh counter.
const DY_COUNTERS = ["Produção", "Consumo", "Comprada", "Injetada", "Bateria carga", "Bateria descarga", "Porta GEN"];

function dyFeatures() { return (config.features || []).filter(isDeye); }
function dyAgo(ms) {
  const s = Math.max(0, Math.round((Date.now() - ms) / 1000));
  return s < 90 ? s + " s" : s < 5400 ? Math.round(s / 60) + " min" : Math.round(s / 3600) + " h";
}
function dyFlow(icon, n, sub, w, bi, lab, max, cls) {
  const a = Math.abs(Number(w) || 0), f = a / max * 100;
  const bar = bi ? '<u></u><i class="' + (w < 0 ? "l" : "r") + '" style="width:' + Math.min(50, f / 2).toFixed(1) + '%"></i>'
    : '<i style="left:0;width:' + Math.min(100, f).toFixed(1) + '%"></i>';
  return '<div class="fx-bar ' + (cls || "") + '"><div class="n">' + fxBdg(icon) + '<div style="min-width:0">' + n + "<small>" + sub + "</small></div></div>" +
    '<div class="t" role="img" aria-label="' + n + ": " + fxN0(a) + " W, " + lab + '">' + bar + '</div><div class="w">' + fxN0(a) + "<small>W · " + lab + "</small></div></div>";
}
const dyNum = (v, d, u) => v == null || isNaN(Number(v)) ? "—" : fxN(v, d) + (u ? " " + u : "");
function dyTable(head, rows) {
  return '<table class="fx-tbl"><thead><tr>' + head.map((x) => "<th>" + x + "</th>").join("") + "</tr></thead><tbody>" +
    rows.map((r) => "<tr>" + r.map((x) => "<td>" + x + "</td>").join("") + "</tr>").join("") + "</tbody></table>";
}
const dyKv = (rows) => '<dl class="kv" style="margin:0">' + rows.map((r) => "<div><dt>" + r[0] + '</dt><dd class="mono">' + r[1] + "</dd></div>").join("") + "</dl>";

function dyScreen(f) {
  const now = parseState(f.state) || {};
  if (now.status === "OK" && now.pv != null) dyGood[f.id] = { o: now, at: Date.now() };
  const g = dyGood[f.id], o = g ? g.o : now, bad = now.status && now.status !== "OK";
  const ble = f.driver === DEYE_BLE_DRIVER, d = o.detail || {};
  const phases = (d.gridV || []).length || (o.voltageL2 != null ? 3 : 1);
  const where = ble ? "Bluetooth" + (o.logger ? " · " + esc(o.logger) : "") : "logger " + esc(f.deyeHost || "—");
  const run = o.runState == null ? "" : (DEYE_RUN_STATES[o.runState] || "estado " + o.runState);
  const stopped = o.runState != null && o.runState !== 2;
  // A logger misses a request now and then: one or two failed polls after a good reading are a
  // retry, not an outage. failStreak is the failures in a row (firmware before it only sent
  // errorCount, every failure since boot, which is not said to be «seguidas»).
  const streak = now.failStreak != null ? Number(now.failStreak) : null;
  const blip = bad && !!g && streak != null && streak < 3;
  let chip = blip ? fxChip("warn", "A tentar outra vez") : bad ? fxChip("bad", "Sem resposta") : !now.status ? fxChip("n", "A aguardar") : stopped ? fxChip("warn", esc(run)) : fxChip("ok", "Normal");
  let h = fxHead(f.name || "Inversor Deye", (o.model ? "Deye " + esc(o.model) + " · " : "") + (phases === 3 ? "trifásico" : "monofásico") + " · " + where, chip);
  if (!g && !bad) return h + fxNote("info", "Sem dados ainda", "A primeira leitura do inversor demora até " + Math.round((Number(f.delayRead) || 30000) / 1000) + " s. As potências e os contadores aparecem a seguir.");
  if (blip) h += fxNote("warn", "Uma leitura falhou", "O logger não respondeu ao último pedido (" + esc(now.status) + "). O painel mostra a última leitura boa, de há " + dyAgo(g.at) +
    ", e o equipamento volta a tentar sozinho. Acontece de vez em quando com os loggers.");
  else if (bad) h += fxNote("bad", "Sem resposta do inversor", (g ? "O painel mostra a última leitura boa, de há " + dyAgo(g.at) + ". " : "") +
    "O equipamento volta a tentar sozinho (" + (streak != null ? esc(streak) + (streak === 1 ? " falha seguida" : " falhas seguidas") : esc(now.errorCount || 0) + " falhas desde o arranque") + "): " + esc(now.status) + ". Confirma " + (ble ? "que o logger está ao alcance do Bluetooth." : "o IP e o número de série do logger e se o inversor está ligado."),
    fxLink("Editar a ligação", "#/funcoes", "", "i-edit"));
  if (!g) return h;
  if (o.gridStop) h += fxNote("warn", "Inversor fora da rede", "O inversor desligou-se da rede (por exemplo por sobretensão). Lê carga 0 W; costuma voltar sozinho ao fim de alguns minutos.",
    fxBtn("Ver tensões", "ph", ""));
  if (stopped && !bad) h += fxNote("warn", "O inversor diz que está " + esc(run), "O consumo e a rede a zero não são medições." +
    (Array.isArray(o.faults) && o.faults.length ? " Falhas: " + o.faults.map((c) => "F" + (c < 10 ? "0" : "") + c).join(", ") + "." : ""));
  const pv = Number(o.pv) || 0, load = Number(o.power) || 0, grid = Number(o.grid) || 0, bat = Number(o.batteryPower) || 0;
  // GEN port: shown when the inverter reports it in use (seven totals). The
  // live figures (genW, genV, genP) may be missing from a reading.
  const hasGen = (d.total || []).length > 6, genLive = d.genW != null, genW = Number(d.genW) || 0;
  const genV = d.genV || [], genP = d.genP || [];
  const mx = Math.max(pv, Math.abs(load), Math.abs(grid), Math.abs(bat), Math.abs(genW), 1000);
  const mppt = (d.pvP || []).map((p, i) => [p, (d.pvV || [])[i], (d.pvI || [])[i], i]).filter((x, i) => i < 2 || Number(x[0]) || Number(x[1]));
  h += '<div class="fx-in"><div class="card fx-card"><div class="fx-g3">' + fxK("Casa", fxN0(load), "W", "", "ok", "i-home") + fxK("Painéis", fxN0(pv), "W", "", "", "i-sun") +
    fxK("Bateria", o.soc == null ? "—" : esc(o.soc), "%", "", "", "i-bat") + "</div>" +
    '<div style="' + (bad ? "opacity:.55" : "") + '">' +
    dyFlow("i-sun", "Painéis", mppt.length + (mppt.length === 1 ? " conjunto" : " conjuntos"), pv, 0, pv ? "a produzir" : "sem sol", mx) +
    dyFlow("i-bat", "Bateria", dyNum(o.batteryVoltage, 1, "V") + " · " + dyNum(o.batteryCurrent, 1, "A"), bat, 1, bat < 0 ? "a carregar" : bat > 0 ? "a descarregar" : "parada", mx, "bt") +
    dyFlow("i-pylon", "Rede", dyNum(o.voltage, 0, "V") + " · " + dyNum(o.frequency, 1, "Hz"), grid, 1, grid < 0 ? "a injetar" : grid > 0 ? "a comprar" : "parada", mx) +
    (hasGen && genLive ? dyFlow("i-bolt", "Porta GEN", genV.length ? dyNum(genV[0], 0, "V") : "gerador / auxiliar", genW, 1, genW > 0 ? "a entrar" : genW < 0 ? "a sair" : "parada", mx) : "") + "</div>" +
    '<p class="sub" style="margin-top:6px">Rede: compra à direita, injeção à esquerda. Bateria: descarga à direita, carga à esquerda.' +
    (hasGen && genLive ? " Porta GEN: entrada à direita, saída à esquerda." : "") + "</p>" +
    (bad ? '<p class="sub" style="color:var(--warn);font-weight:800">Dados de há ' + dyAgo(g.at) + "</p>" : "") + "</div>";
  const today = d.today || [], total = d.total || [];
  const hoje = fxCard("Hoje", '<span class="chip">repõe à meia-noite</span>',
    (today.length ? '<div class="fx-g3">' + DY_COUNTERS.slice(0, today.length).map((n, i) => fxK(n, dyNum(today[i], 1), "kWh")).join("") + "</div>" : '<p class="sub">Este inversor não envia os contadores do dia.</p>') +
    '<div class="fx-lbl" style="margin-top:18px">Desde sempre</div>' + dyKv([["Produzido", fxN0(total[0] != null ? total[0] : o.production) + " kWh"],
      ["Comprado", fxN0(total[2] != null ? total[2] : o.powerImport) + " kWh"], ["Injetado", fxN0(total[3] != null ? total[3] : o.powerExport) + " kWh"]].concat(hasGen ? [["Porta GEN", fxN0(total[6]) + " kWh"]] : [])));
  const pan = mppt.length ? fxCard("Painéis", '<span class="chip">MPPT ' + mppt.map((x) => x[3] + 1).join(" e ") + "</span>",
    dyTable(["Conjunto", "Tensão", "Corrente", "Potência"], mppt.map((x) => ["MPPT " + (x[3] + 1), dyNum(x[1], 0, "V"), dyNum(x[2], 1, "A"), fxN0(x[0]) + " W"]))) : "";
  const gv = d.gridV || [];
  const fas = gv.length ? fxCard("Fases", '<span class="chip">' + (gv.length === 3 ? "trifásico" : gv.length + (gv.length === 1 ? " fase" : " fases")) + "</span>",
    dyTable(["", "Tensão", "Casa", "Rede (− injeta)"], gv.map((v, i) => ["L" + (i + 1), dyNum(v, 0, "V"), (d.loadP || [])[i] == null ? "—" : fxN0(d.loadP[i]) + " W",
      (d.gridP || [])[i] == null ? "—" : fxN0(d.gridP[i]) + " W"])), "dy-ph") : "";
  const gen = hasGen ? fxCard("Porta GEN", '<span class="chip">' + (o.genRelay == null ? "gerador / auxiliar" : o.genRelay ? "relé fechado" : "relé aberto") + "</span>",
    !genLive ? '<p class="sub">O inversor não respondeu aos valores da porta nesta leitura.</p>' :
    genV.length > 1 ? dyTable(["", "Tensão", "Potência"], genV.map((v, i) => ["L" + (i + 1), dyNum(v, 0, "V"), genP[i] == null ? "—" : fxN0(genP[i]) + " W"]).concat([["Total", "", fxN0(genW) + " W"]])) :
    '<div class="fx-g2">' + fxK("Potência", fxN0(genW), "W", "", genW ? "ok" : "", "i-bolt") + fxK("Tensão", dyNum(genV[0], 0), "V") + "</div>") : "";
  const t = d.temp || [];
  const est = fxCard("Estado do inversor", fxBdg("i-cpu"), '<div class="fx-g2">' + fxK("Funcionamento", run ? esc(run.charAt(0).toUpperCase() + run.slice(1)) : "—", "", "", stopped ? "warn" : "ok") +
    fxK("Ligado à rede", o.gridRelay == null ? "—" : o.gridRelay ? "Sim" : "Não", "", "", o.gridRelay === false ? "warn" : "ok") + "</div>" +
    '<div style="margin-top:14px">' + dyKv([["Temp. DC", dyNum(t[0], 0, "°C")], ["Temp. AC", dyNum(t[1], 0, "°C")], ["Temp. bateria", dyNum(t[2], 0, "°C")],
      ["Alarmes e falhas", Array.isArray(o.faults) && o.faults.length ? o.faults.map((c) => "F" + (c < 10 ? "0" : "") + c).join(", ") : "Nenhum"]]) + "</div>" +
    '<p class="sub" style="margin-top:12px">' + (o.serial ? "Nº de série " + esc(o.serial) + " · " : "") + "última leitura há " + dyAgo(g.at) +
    (o.pollMs ? " · demorou " + fxN0(o.pollMs) + " ms" : "") + "</p>");
  h += '<div class="fx-cols"><div class="fx-col">' + hoje + pan + '</div><div class="fx-col">' + fas + gen + est + "</div></div></div>";
  return h;
}
function dyRender() {
  if (!dyEl) return;
  const list = dyFeatures();
  if (!list.length) {
    dyEl.innerHTML = fxHead("Inversor Deye", "Leitura por Solarman (rede) ou WiBLE (Bluetooth)", fxChip("", "Por configurar")) +
      '<div class="fx-cols"><div class="fx-col">' + fxCard("Pela rede (Solarman)", fxBdg("i-wifi"), '<p class="sub" style="margin:-4px 0 14px">O logger Wi-Fi do inversor responde na tua rede: precisas do IP e do número de série do logger.</p>' +
        '<div class="btns">' + fxBtn("Ligar ao inversor", "mk", "p", "i-link") + "</div>") + "</div>" +
      '<div class="fx-col">' + fxCard("Por Bluetooth (WiBLE)", fxBdg("i-motion"), '<p class="sub" style="margin:-4px 0 14px">Para quem não tem o logger na rede. O equipamento procura o logger sozinho se deixares o endereço vazio.</p>' +
        '<div class="btns">' + fxBtn("Procurar logger", "mk", "", "i-search") + "</div>") + "</div></div>" +
      fxNote("info", "Sem dados ainda", "Depois de ligar, a primeira leitura demora até 30 s. As potências e os contadores aparecem a seguir.");
    return;
  }
  dyEl.innerHTML = list.map(dyScreen).join('<hr style="border:0;border-top:1px solid var(--ln);margin:24px 0">');
  const bad = list.some((f) => { const o = parseState(f.state); return o && o.status && o.status !== "OK"; });
  EIOT.ctx().setFlavorError("deye", bad);
}
EIOT.registerFlavor("deye", {
  mount(el) { dyEl = el; dyRender(); },
  unmount() { dyEl = null; },
  event(id) { if (dyFeatures().some((f) => f.id === id) && !fxBusy()) dyRender(); },
  act(k) {
    if (k === "mk") withWizard(() => EIOT.wizard.open());
    else if (k === "ph") { const p = $("dy-ph"); if (p) p.scrollIntoView({ behavior: "smooth" }); }
  },
});
