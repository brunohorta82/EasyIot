/* EasyIot web panel v2 — «Caldeira» and «Clima» flavor screens (central heating:
   the boiler controller and the room thermostat that feeds it over ESP-NOW).
   Mode and weekly schedule come from firmware 9.272+ (mode, sp, cur/next/ov in
   /boilerstate and /thermostatstate, GET/POST /schedule). An older firmware has
   none of it: the screens feature-detect and fall back to the room target. */
const HT = {};
const HT_URL = { boiler: ["/boilerstate", "/boiler/set"], thermostat: ["/thermostatstate", "/thermostat/set"] };
const HT_MODES = [["off", "Desligado", "i-power"], ["manual", "Manual", "i-sliders"], ["auto", "Horário", "i-cal"], ["away", "Ausente", "i-bag"], ["frost", "Anti-gelo", "i-snow"]];
const HT_DN = ["Segunda-feira", "Terça-feira", "Quarta-feira", "Quinta-feira", "Sexta-feira", "Sábado", "Domingo"];
const HT_DS = ["Seg", "Ter", "Qua", "Qui", "Sex", "Sáb", "Dom"];
const HT_MON = ["jan", "fev", "mar", "abr", "mai", "jun", "jul", "ago", "set", "out", "nov", "dez"];
const HT_AX = '<span class="fx-ax"><i>0</i><i>6</i><i>12</i><i>18</i><i>24 h</i></span>';
let htEl = null, htKind = "";

function htS(k) {
  return HT[k] || (HT[k] = { st: null, dead: false, sc: null, base: "", dirty: false, sel: -1, pi: null, cps: [0, 0, 0, 0, 0, 0, 0], cpo: false,
    err: "", conflict: null, tab: "modo", noSched: false, busy: 0, pend: {}, timer: 0, poll: 0 });
}
const htClone = (o) => JSON.parse(JSON.stringify(o));
const htC = (v, d) => v == null || isNaN(Number(v)) ? "—" : fxN(v, d == null ? 1 : d);
const htHasModes = (s) => !!s && s.mode !== undefined;
const htWater = (s) => !!s && s.spBasis === "water";
function htOwns(k) { const s = htS(k).st; return !htHasModes(s) || !s.owner || s.owner === k; }
function htNow(s) {
  const t = s && s.clockOk && s.now ? new Date(s.now * 1000) : new Date();
  return { d: (t.getDay() + 6) % 7, m: t.getHours() * 60 + t.getMinutes(), t: t };
}
function htWhen(s, at) {
  if (!at) return "";
  const n = htNow(s), t = new Date(at * 1000);
  const days = Math.round((new Date(t.getFullYear(), t.getMonth(), t.getDate()) - new Date(n.t.getFullYear(), n.t.getMonth(), n.t.getDate())) / 864e5);
  const hm = fxHH(t.getHours() * 60 + t.getMinutes());
  return days <= 0 ? "às " + hm : days === 1 ? "amanhã às " + hm : HT_DS[(t.getDay() + 6) % 7].toLowerCase() + " às " + hm;
}
function htDate(at) { const t = new Date(at * 1000); return HT_DS[(t.getDay() + 6) % 7] + " " + t.getDate() + " " + HT_MON[t.getMonth()]; }

/* ---------- reading and sending ---------- */
async function htGet(k) {
  const H = htS(k), at = Date.now();
  try {
    const s = await api(HT_URL[k][0]);
    if (H.busy > at) return;
    H.st = s; H.dead = false;
  } catch (e) { H.dead = true; }
  if (htHasModes(H.st) && !H.dirty && !H.noSched && (!H.sc || (H.st.schRev != null && H.st.schRev !== H.sc.rev))) await htSched(k);
  htPaint(k);
}
async function htSched(k) {
  const H = htS(k);
  try {
    const r = await api("/schedule?dev=" + k);
    H.sc = { rev: r.rev, step: r.step || 15, days: (r.days || []).map((d) => d.map((p) => [p[0], p[1] / 10])) };
    while (H.sc.days.length < 7) H.sc.days.push([]);
    H.base = JSON.stringify(H.sc.days); H.noSched = false;
  } catch (e) { if (e && e.status === 404) H.noSched = true; }
}
/* Steppers send at once but coalesce: a burst of taps is one POST. */
function htSend(k, o, now) {
  const H = htS(k);
  Object.assign(H.pend, o);
  if (H.st) Object.assign(H.st, o.state ? { on: o.state === "ON" } : o);
  H.busy = Date.now();
  clearTimeout(H.timer);
  H.timer = setTimeout(async () => {
    const body = H.pend;
    H.pend = {};
    H.busy = Date.now();
    try {
      const s = await api(HT_URL[k][1], { method: "POST", body: JSON.stringify(body) });
      if (s && typeof s === "object" && Object.keys(s).length > 3) H.st = s;
    } catch (e) {
      toast(e && e.status === 403 ? "O modo e o horário são geridos pelo outro equipamento." : e && e.status === 422 ? "Sem termóstato não há horário."
        : "Não foi possível enviar o comando.", "err");
    }
    setTimeout(() => { H.busy = 0; htGet(k); }, 300);
  }, now ? 0 : 250);
  htPaint(k);
}
async function htSave(k, force) {
  const H = htS(k);
  const body = { baseRev: force != null ? force : H.sc.rev, days: H.sc.days.map((d) => d.map((p) => [p[0], Math.round(p[1] * 10)])) };
  H.err = "";
  try {
    const r = await api("/schedule?dev=" + k, { method: "POST", body: JSON.stringify(body) });
    H.sc.rev = r.rev; H.base = JSON.stringify(H.sc.days); H.dirty = false; H.conflict = null;
    toast("Horário guardado · versão " + r.rev, "ok");
  } catch (e) {
    const b = (e && e.body) || {};
    if (e && e.status === 409) H.conflict = b.rev;
    else if (e && e.status === 403) { H.err = "O horário passou a ser gerido pelo outro equipamento."; H.dirty = false; H.sc = null; }
    else H.err = e && e.status === 422 ? (b.error || "O equipamento recusou o horário.") : e && e.status === 503 ? "O equipamento está ocupado. Tenta outra vez." : "O equipamento não respondeu. O horário anterior continua em vigor.";
  }
  htGet(k);
}

/* ---------- the week ---------- */
function htLast(sc, d) { for (let i = 1; i <= 7; i++) { const L = sc.days[(d + 7 - i) % 7]; if (L.length) return L[L.length - 1][1]; } return null; }
function htSegs(sc, d) {
  const L = sc.days[d], o = [];
  if (!L.length) return [{ s: 0, e: 1440, t: htLast(sc, d) }];
  if (L[0][0] > 0) o.push({ s: 0, e: L[0][0], t: htLast(sc, d) });
  L.forEach((p, i) => o.push({ s: p[0], e: i + 1 < L.length ? L[i + 1][0] : 1440, t: p[1] }));
  return o;
}
const htH = (t) => Math.round(fxClamp((t - 14) / 12, 0.15, 1) * 100);
const htTc = (t) => "color-mix(in srgb,var(--info) " + Math.round((1 - fxClamp((t - 16) / 8, 0, 1)) * 100) + "%,var(--lime))";
function htDesc(sc, d) { const L = sc.days[d]; return L.length ? L.map((p) => fxHH(p[0]) + " " + fxN(p[1], 1) + " °C").join(", ") : "sem períodos"; }
function htRng(sc, d) {
  const s = htSegs(sc, d).filter((x) => x.t != null).map((x) => x.t);
  if (!s.length) return "—";
  const a = Math.min.apply(null, s), b = Math.max.apply(null, s);
  return a === b ? fxN(a, 0) + "°" : fxN(a, 0) + "–" + fxN(b, 0) + "°";
}
function htStrip(k, d, big) {
  const H = htS(k), sc = H.sc, n = htNow(H.st);
  let h = '<span class="fx-s24' + (big ? " big" : "") + '" role="img" aria-label="' + HT_DN[d] + ": " + htDesc(sc, d) + '">';
  if (sc.days[d].length || htLast(sc, d) != null) htSegs(sc, d).forEach((x) => {
    if (x.t != null) h += '<i style="left:' + (x.s / 14.4).toFixed(2) + "%;width:" + ((x.e - x.s) / 14.4).toFixed(2) + "%;height:" + htH(x.t) + "%;background:" + htTc(x.t) + '"></i>';
  });
  if (d === n.d && H.st && H.st.clockOk) h += '<u style="left:' + (n.m / 14.4).toFixed(2) + '%"></u>';
  return h + "</span>";
}
function htWeek(k) {
  const H = htS(k), n = htNow(H.st);
  return '<div class="fx-wkv" role="group" aria-label="Horário da semana">' + HT_DS.map((x, d) => '<button type="button" class="fx-wr' + (d === n.d ? " today" : "") +
    '" data-fa="wd:' + d + '" aria-pressed="' + (H.sel === d) + '" aria-label="' + HT_DN[d] + ", " + htDesc(H.sc, d) + '"><span class="dn">' + x + "</span>" + htStrip(k, d) +
    '<span class="mm">' + htRng(H.sc, d) + "</span></button>").join("") + '<div class="fx-wr ax"><span class="dn"></span>' + HT_AX + '<span class="mm"></span></div></div>' +
    '<p class="sub" style="margin-top:8px">Altura e cor = temperatura · linha = agora · toca num dia para o ver.</p>';
}
function htEditor(k) {
  const H = htS(k), d = H.sel, L = H.sc.days[d], n = htNow(H.st);
  let open = H.pi;
  if (open == null) { open = 0; if (d === n.d) L.forEach((p, i) => { if (p[0] <= n.m) open = i; }); }
  let h = '<div class="fx-t"><h3>' + HT_DN[d] + (d === n.d ? ' <span class="chip">hoje</span>' : "") + "</h3>" + fxBtn("Copiar para…", "cp", "s", "i-copy") + "</div>" + htStrip(k, d, 1) + HT_AX;
  const last = htLast(H.sc, d);
  if (!L.length) h += '<p class="sub" style="margin-top:10px">Sem períodos neste dia: continua com ' + (last == null ? "o objetivo manual" : fxN(last, 1) + " °C, do dia anterior") + ".</p>";
  else {
    if (L[0][0] > 0 && last != null) h += '<div class="fx-pr z"><b>00:00</b><span>continua com ' + fxN(last, 1) + " °C do dia anterior</span></div>";
    L.forEach((p, i) => {
      const o = open === i, e = i + 1 < L.length ? L[i + 1][0] : 1440;
      h += '<div class="fx-pr' + (o ? " on" : "") + '"><button type="button" class="hd" data-fa="pi:' + i + '" aria-expanded="' + o + '"><span class="n">' + (i + 1) + "</span><b>" + fxHH(p[0]) +
        '</b><span class="v">' + fxN(p[1], 1) + " °C</span><small>até " + (e === 1440 ? "24:00" : fxHH(e)) + "</small>" + ic("i-chev") + "</button>" +
        (o ? '<div class="bd">' + fxStp("Início", "De " + H.sc.step + " em " + H.sc.step + " minutos", "pt" + i, fxHH(p[0])) + fxStp("Objetivo", "16 a 30 °C", "pv" + i, fxN(p[1], 1) + " °C") +
          '<div class="btns">' + fxBtn("Remover período", "pdel:" + i, "s d", "i-trash") + "</div></div>" : "") + "</div>";
    });
  }
  return h + '<div class="btns">' + fxBtn("Adicionar período", "padd", "s", "i-plus", L.length >= 6 ? " disabled" : "") + "</div>" +
    (L.length >= 6 ? '<p class="sub">Máximo de 6 períodos por dia.</p>' : "");
}
function htReadOnly(k) {
  const H = htS(k), d = H.sel, L = H.sc.days[d], n = htNow(H.st);
  let h = '<div class="fx-t"><h3>' + HT_DN[d] + (d === n.d ? ' <span class="chip">hoje</span>' : "") + '</h3><span class="chip">Só leitura</span></div>' + htStrip(k, d, 1) + HT_AX;
  if (!L.length) return h + '<p class="sub" style="margin-top:10px">Sem períodos neste dia.</p>';
  return h + '<div class="fx-list" style="margin-top:12px">' + L.map((p, i) => { const e = i + 1 < L.length ? L[i + 1][0] : 1440;
    return '<div><b class="mono">' + fxHH(p[0]) + " · " + fxN(p[1], 1) + ' °C</b><span class="dim" style="font-size:13px;font-weight:600">até ' + (e === 1440 ? "24:00" : fxHH(e)) + "</span></div>"; }).join("") + "</div>";
}
function htSaveBar(k) {
  const H = htS(k), s = H.st;
  if (H.conflict != null) return '<div class="fx-save bad" role="status"><div><b>O horário mudou noutro lado</b><span>Alguém guardou a versão ' + H.conflict +
    ' enquanto editavas. Vê a atual ou guarda a tua por cima.</span></div><div class="btns">' + fxBtn("Ver a atual", "ds", "g s") + fxBtn("Guardar por cima", "svf", "p s") + "</div></div>";
  if (H.dirty || H.err) return '<div class="fx-save' + (H.err ? " bad" : "") + '" role="status"><div><b>' + (H.err ? "Não guardado" : "Alterações por guardar") + "</b><span>" +
    esc(H.err || "Só entram em vigor depois de guardar.") + '</span></div><div class="btns">' + fxBtn("Descartar", "ds", "g s") + fxBtn(H.err ? "Tentar outra vez" : "Guardar horário", "sv", "p s") + "</div></div>";
  if (s && s.schErr === "apply") return '<p class="fx-sv warn">' + ic("i-alert") + " Versão " + H.sc.rev + " guardada · o outro equipamento ainda tem a " + esc(s.schPeerRev) + "</p>";
  return '<p class="fx-sv">' + ic("i-check") + " Guardado e em vigor · versão " + H.sc.rev + "</p>";
}
function htSchedPane(k) {
  const H = htS(k), s = H.st, own = htOwns(k);
  if (!htHasModes(s) || H.noSched) return fxCard("Horário", fxBdg("i-cal"), fxNote("info", "Horário semanal indisponível",
    "Este firmware ainda não tem modos nem horário. Atualiza o equipamento (Sistema › Firmware) para o objetivo da sala mudar sozinho ao longo da semana.",
    fxLink("Ver firmware", "#/sistema", "", "i-cpu")));
  if (!s.schAvail) return fxCard("Horário", fxBdg("i-cal"), fxNote("warn", "O horário precisa da temperatura da sala",
    "Sem termóstato emparelhado a caldeira não sabe se a sala já está quente. Emparelha o termóstato e o horário fica disponível.", fxBtn("Ver ligação ao termóstato", "tab:aj", "p", "i-link")));
  if (!H.sc) return fxCard("Horário", fxBdg("i-cal"), '<p class="sub">A ler o horário…</p>');
  if (H.sel < 0) H.sel = htNow(s).d;
  if (H.sc.days.every((d) => !d.length) && !H.dirty) {
    const txt = own ? "Cria um horário semanal para o objetivo mudar sozinho: por exemplo 21 °C quando estás em casa e 17 °C à noite. Até lá, o modo Horário mantém o objetivo manual (" + htC(s.spMan) + " °C)."
      : "O outro equipamento ainda não tem horário. Quando o criar, este recebe uma cópia sozinho.";
    return '<div class="card fx-card fx-empty" style="margin:0;max-width:none">' + fxBdg("i-cal") + "<h2>" + (own ? "Ainda não há horário" : "Ainda não há horário no outro equipamento") + "</h2><p>" + txt + '</p><div class="btns">' +
      (own ? fxBtn("Criar a partir de um modelo", "mksc:m", "p", "i-plus") + fxBtn("Começar em branco", "mksc:b", "") : fxBtn("Gerir aqui", "own:" + k, "", "i-edit")) + "</div></div>";
  }
  return fxCard("Horário da semana", own ? '<span class="chip ok">Gerido aqui</span>' : '<span class="chip">Gerido ' + (k === "thermostat" ? "pela caldeira" : "pelo termóstato") + "</span>", htWeek(k)) +
    '<div class="card fx-card">' + (own ? htEditor(k) + htSaveBar(k) : htReadOnly(k)) + "</div>";
}
function htCopySheet(k) {
  const H = htS(k), d = H.sel, n = H.cps.filter(Boolean).length;
  return '<div class="fx-sheet" role="dialog" aria-modal="true" aria-label="Copiar dia"><div><h3>Copiar ' + HT_DN[d] + ' para…</h3><p class="dim" style="margin:0 0 14px">Substitui os períodos dos dias escolhidos.</p>' +
    '<div class="fx-chips">' + HT_DS.map((x, i) => '<button type="button" data-fa="cpt:' + i + '" aria-pressed="' + (i === d || !!H.cps[i]) + '"' + (i === d ? " disabled" : "") + ">" + x + "</button>").join("") +
    '</div><div class="fx-qk">' + fxBtn("Dias úteis", "cpq:u", "s g") + fxBtn("Fim de semana", "cpq:w", "s g") + fxBtn("Todos", "cpq:a", "s g") + '</div><div class="btns">' +
    fxBtn("Copiar para " + n + " " + (n === 1 ? "dia" : "dias"), "cpgo", "p", "i-copy", n ? "" : " disabled") + fxBtn("Cancelar", "cpx", "g") + "</div></div></div>";
}

/* ---------- mode ---------- */
function htLim(s, key) { const l = (s.lim || {})[key]; return Array.isArray(l) ? l : key === "frost" ? [5, 12, 0.5] : key === "away" ? [10, 25, 0.5] : [16, 30, 0.5]; }
const htKey = (s, base) => base + (htWater(s) ? "W" : "");
function htSum(s) {
  const t = s.sp == null ? "" : htC(s.sp) + " °C";
  if (s.mode === "off") return "<b>Desligado</b> · sem aquecimento";
  if (s.mode === "manual") return "<b>Manual</b> · " + t;
  if (s.mode === "away") return "<b>Ausente</b> · " + t + (s.awayUntil ? " até " + htDate(s.awayUntil) : "");
  if (s.mode === "frost") return "<b>Anti-gelo</b> · " + t;
  if (!s.clockOk) return "<b>Horário em pausa</b> · mantém " + t;
  if (s.spSrc === "noSchedule") return "<b>Horário</b> · sem períodos, mantém " + t;
  return "<b>Horário" + (s.ov ? " (alterado)" : "") + "</b> · " + t + (s.next ? " até " + htWhen(s, s.next.at) : "");
}
function htModes(k) {
  const s = htS(k).st, ro = !htOwns(k), list = s.modes || HT_MODES.map((m) => m[0]);
  return '<div class="fx-modes' + (ro ? " ro" : "") + '" role="radiogroup" aria-label="Modo">' + HT_MODES.map((m) => {
    const on = s.mode === m[0], dis = ro || list.indexOf(m[0]) < 0;
    return '<button type="button" role="radio" aria-checked="' + on + '"' + (dis ? ' aria-disabled="true" tabindex="' + (on ? 0 : -1) + '"' : ' data-fa="md:' + m[0] + '"') + ">" + ic(m[2]) + "<span>" + m[1] + "</span>" +
      (m[0] === "auto" && !s.clockOk ? '<i class="b" aria-label="sem hora certa"></i>' : "") + "</button>";
  }).join("") + "</div>";
}
function htBig(l, key, txt, sub, ro) {
  return '<div class="fx-lbl" style="margin-top:16px">' + l + "</div>" + (ro ? '<div class="fx-big2">' + txt + "</div>" : '<div class="fx-sp fx-bg"><button type="button" data-fa="s:' + key +
    ':-" aria-label="Baixar">−</button><output>' + txt + '</output><button type="button" data-fa="s:' + key + ':+" aria-label="Subir">+</button></div>') +
    '<p class="sub" style="text-align:center;margin-top:6px">' + sub + "</p>";
}
function htLimTxt(l) { return fxN(l[0], l[2] < 1 ? 0 : 0) + " a " + fxN(l[1], 0) + " °C · passos de " + fxN(l[2], l[2] < 1 ? 1 : 0); }
function htDetail(k) {
  const s = htS(k).st, ro = !htOwns(k), w = htWater(s), basis = w ? "da água" : "da sala";
  if (s.mode === "off") return fxNote("warn", "Sem aquecimento", "A bomba e a resistência ficam paradas e não há proteção anti-gelo. Se vais estar fora no inverno, usa «Anti-gelo».");
  if (s.mode === "manual") return htBig("Objetivo " + basis, "man", htC(s[htKey(s, "spMan")]) + " °C", htLimTxt(htLim(s, "man")) + " · fica assim até mudares", ro);
  if (s.mode === "away") {
    return htBig("Temperatura enquanto estás fora", "away", htC(s[htKey(s, "spAway")]) + " °C", htLimTxt(htLim(s, "away")), ro) +
      '<div class="fx-stp" style="margin-top:6px"><div><b>Regresso</b><small>' + (s.awayUntil ? "Volta ao modo anterior a " + htDate(s.awayUntil) + ", às 00:00" : "Sem data: fica até mudares de modo") + "</small></div>" +
      (ro ? '<output class="mono">' + (s.awayUntil ? htDate(s.awayUntil) : "Sem data") + "</output>" : '<div class="fx-sp"><button type="button" data-fa="s:awayD:-" aria-label="Regresso mais cedo">−</button><output style="min-width:92px;font-size:15px">' +
        (s.awayUntil ? htDate(s.awayUntil) : "Sem data") + '</output><button type="button" data-fa="s:awayD:+" aria-label="Regresso mais tarde">+</button></div>') + "</div>" +
      (ro || w ? "" : '<div class="btns">' + fxBtn("Voltar já ao Horário", "md:auto", "s", "i-undo") + "</div>");
  }
  if (s.mode === "frost") return htBig("Temperatura anti-gelo", "frost", htC(s[htKey(s, "spFrost")]) + " °C", htLimTxt(htLim(s, "frost")) + " · só aquece abaixo disto", ro);
  if (!s.clockOk) return '<div class="fx-now"><div><small>Agora (em pausa)</small><b>' + htC(s.sp) + " °C</b><span>último objetivo</span></div><div><small>Horário</small><b>—</b><span>sem hora certa</span></div></div>";
  if (s.spSrc === "noSchedule") return fxNote("info", "Ainda sem horário", "Enquanto não houver períodos, o modo Horário mantém o objetivo manual (" + htC(s.spMan) + " °C).",
    ro ? "" : fxBtn("Criar horário", "tab:horario", "p", "i-cal"));
  const cur = s.cur || {}, nx = s.next;
  let h = '<div class="fx-now"><div><small>Agora</small><b>' + htC(cur.sp != null ? cur.sp : s.sp) + " °C</b><span>" + (nx ? "até " + htWhen(s, nx.at) : "sem mais mudanças") + "</span></div>" +
    "<div><small>Depois</small><b>" + (nx ? htC(nx.sp) + " °C" : "—") + "</b><span>" + (nx ? htWhen(s, nx.at) : "") + "</span></div></div>";
  if (s.ov) h += '<div class="fx-ov">' + ic("i-clock") + "<div><b>Alterado por agora: " + htC(s.ov.sp) + " °C</b><span>Até à próxima mudança" + (nx ? ", " + htWhen(s, nx.at) : "") + "</span></div>" +
    (ro ? "" : fxBtn("Voltar ao horário", "ovx", "s", "i-undo")) + "</div>";
  if (!ro) h += '<div class="fx-stp" style="margin-top:6px"><div><b>Alterar só por agora</b><small>Volta ao horário ' + (nx ? htWhen(s, nx.at) : "") + "</small></div>" +
    '<div class="fx-sp"><button type="button" data-fa="s:ov:-" aria-label="Baixar por agora">−</button><output>' + htC(s.ov ? s.ov.sp : cur.sp != null ? cur.sp : s.sp) +
    ' °C</output><button type="button" data-fa="s:ov:+" aria-label="Subir por agora">+</button></div></div>';
  return h;
}
function htFollower(k) {
  const s = htS(k).st, th = k === "thermostat";
  return fxNote("info", th ? "Modo e horário geridos pela caldeira" : "Modo e horário geridos pelo termóstato",
    (th ? "A caldeira manda aqui. Este termóstato mostra o que recebe" : "O termóstato da sala manda aqui. Esta caldeira guarda uma cópia") + " (versão " + esc(s.schRev) +
    (s.schSyncAgoSec != null ? ", há " + esc(s.schSyncAgoSec) + " s" : "") + ")" + (th ? " e continua a medir e a enviar a temperatura da sala." : " e só mostra. Se perder a ligação, continua com o último objetivo recebido."),
    fxBtn("Gerir aqui", "own:" + k, "", "i-edit"));
}
function htOwnerCard(k) {
  const s = htS(k).st;
  if (!htHasModes(s) || !s.schAvail) return "";
  return fxCard("Quem gere o modo e o horário", fxBdg("i-link"), '<div class="fx-rad" role="radiogroup" aria-label="Quem gere o modo e o horário">' +
    '<button type="button" role="radio" aria-checked="' + (s.owner === "thermostat") + '" data-fa="own:thermostat"><div><b>Termóstato da sala <span class="chip ok" style="margin-left:6px">Recomendado</span></b>' +
    "<small>Está na sala, onde mexes no objetivo. Envia o modo e o objetivo à caldeira e deixa lá uma cópia do horário.</small></div></button>" +
    '<button type="button" role="radio" aria-checked="' + (s.owner === "boiler") + '" data-fa="own:boiler"><div><b>Caldeira</b><small>O termóstato passa a ser só um sensor de sala (temperatura e humidade).</small></div></button></div>' +
    '<p class="sub" style="margin-top:10px">Só um equipamento manda de cada vez; o outro mostra o que recebe, sem editar. Versão do horário ' + esc(s.schRev) +
    (s.schSyncAgoSec != null ? " · sincronizado há " + esc(s.schSyncAgoSec) + " s" : "") + ".</p>");
}
function htModeCard(k) {
  const s = htS(k).st, own = htOwns(k);
  return fxCard("Modo", own ? "" : '<span class="chip">Só leitura</span>', (own ? "" : '<div style="margin-bottom:14px">' + htFollower(k) + "</div>") + htModes(k) + htDetail(k) +
    (htWater(s) && k === "boiler" ? '<p class="sub" style="margin-top:12px">Sem termóstato emparelhado o objetivo é o da água e o modo Horário não está disponível.</p>' : ""));
}
function htSchedNotes(k) {
  const s = htS(k).st, H = htS(k);
  if (!htHasModes(s)) return "";
  let h = "";
  if (s.schErr === "save") h += fxNote("bad", "Não foi possível guardar o horário", "O equipamento não conseguiu gravar na memória. O horário anterior (versão " + esc(s.schRev) + ") continua a mandar.",
    fxBtn("Tentar outra vez", "sv", "p", "i-refresh"));
  if (s.schErr === "apply") h += fxNote("warn", "Guardado, mas o outro equipamento ainda não o recebeu", "A versão " + esc(s.schRev) + " está guardada aqui; o outro equipamento ainda tem a " + esc(s.schPeerRev) +
    " e segue-a. Volta a tentar sozinho de 10 em 10 segundos.", k === "thermostat" ? fxBtn("Enviar agora", "send", "p", "i-refresh") : "");
  if (s.schErr === "clock" || (!s.clockOk && s.mode === "auto")) h += fxNote("warn", "Sem hora certa (NTP): o horário está em pausa", "Enquanto o equipamento não souber que horas são, mantém o último objetivo (" +
    htC(s.sp) + " °C) e não muda sozinho.", fxLink("Ver hora no Sistema", "#/sistema", "p", "i-cpu") + (htOwns(k) ? fxBtn("Passar a Manual", "md:manual", "") : ""));
  return h + (H.err && !H.dirty ? fxNote("bad", "Horário", esc(H.err)) : "");
}

/* ---------- Caldeira ---------- */
function blBand(lo, hi, z0, z1, cur, l0, l1) {
  const f = (v) => fxClamp((v - lo) / (hi - lo) * 100, 0, 100);
  return '<div class="fx-band">' + (z1 > z0 ? '<i class="z" style="left:' + f(z0) + "%;width:" + (f(z1) - f(z0)) + '%"></i>' : "") + (cur == null ? "" : '<i class="m" style="left:' + f(cur) + '%"></i>') +
    '</div><div class="sc"><span>' + l0 + "</span><span>" + l1 + "</span></div>";
}
function blScreen() {
  const H = htS("boiler"), s = H.st, b = config.boiler;
  if (!b) return fxHead("Caldeira", "Aquecimento central · resistência elétrica + bomba", fxChip("", "Por configurar")) +
    fxEmpty("i-flame", "Ainda não há caldeira configurada", "A caldeira lê a temperatura da água numa sonda e comanda dois relés: a resistência e a bomba de circulação. A temperatura da sala vem de um termóstato por ESP-NOW.",
      '<ol class="fx-steps"><li>Liga uma sonda DS18B20 (1-Wire) à água de saída e, se quiseres, outra ao retorno.</li><li>Liga os relés da bomba e da resistência.</li><li>Opcional: um ecrã LCD 20×4 e os 4 botões na caldeira.</li><li>Emparelha o termóstato da sala (outro equipamento com sensor SHT4x).</li></ol>',
      fxBtn("Criar caldeira", "mk", "p", "i-plus") + fxLink("Ver pinos", "#/pinos", "", "i-pin"));
  if (!s) return fxHead(b.name, "Aquecimento central", H.dead ? fxChip("bad", "Sem resposta") : fxChip("n", "A ler…")) +
    (H.dead ? fxNote("bad", "Sem resposta do controlador da caldeira", "O painel pediu o estado e não teve resposta.", fxBtn("Tentar outra vez", "retry", "p", "i-refresh")) : '<div class="card"><div class="skel tile-skel"></div></div>');
  const M = htHasModes(s), own = htOwns("boiler"), unp = M ? htWater(s) : !s.espNowPairedMac;
  const ag = s.tempWater == null, sa = !unp && s.roomTemp == null;
  const chip = H.dead ? fxChip("bad", "Sem resposta") : ag ? fxChip("bad", "Sonda da água") : sa ? fxChip("warn", "Sem leitura da sala") :
    M && !s.clockOk && s.mode === "auto" ? fxChip("warn", "Sem hora certa") : unp ? fxChip("warn", "Sem termóstato") : null;
  let h = fxHead(b.name, "Aquecimento central · " + (s.on ? "ligada" : "desligada"), chip);
  if (H.dead) h += fxNote("bad", "Sem resposta do controlador da caldeira", "Os valores abaixo são os últimos conhecidos.", fxBtn("Tentar outra vez", "retry", "p", "i-refresh"));
  if (ag) h += fxNote("bad", "Sem leitura da sonda da água", "A resistência e a bomba ficam desligadas por segurança enquanto não houver temperatura da água. Verifica o cabo 1-Wire e a alimentação da sonda DS18B20.",
    fxBtn("Procurar sondas", "scan", "p", "i-search") + fxBtn("Ver ajustes", "tab:aj", "", "i-cpu"));
  if (sa) h += fxNote("warn", "Sem leitura da sala há mais de 10 minutos", "Sem temperatura da sala a bomba pára, para não aquecer às cegas; a resistência continua a manter a água.",
    fxBtn("Ver ligação ao termóstato", "tab:aj", "p", "i-link") + (M && own ? fxBtn("Passar a Manual", "md:manual", "") : ""));
  h += htSchedNotes("boiler");
  const rsp = M ? s.sp : s.spRoom;
  const kp = '<div class="fx-g3">' + fxK("Água", htC(s.tempWater), "°C", ag ? "Erro / desligada" : "sonda de saída", ag ? "bad" : "", "i-temp") +
    fxK("Retorno", htC(s.tempReturn), "°C", s.tempReturn == null ? "sem sonda" : "sonda de retorno", "", "i-temp") +
    fxK("Sala", htC(s.roomTemp), "°C", sa ? "sem leitura" : unp ? "sem termóstato" : !s.on ? "desligada" : "objetivo " + htC(rsp) + " °C", sa ? "warn" : "", "i-home") + "</div>";
  const icon = !M ? "i-power" : ({ off: "i-power", manual: "i-sliders", away: "i-bag", frost: "i-snow" })[s.mode] || "i-cal";
  const sum = '<div class="fx-sum">' + ic(icon) + "<span>" + (M ? htSum(s) : "<b>" + (s.on ? "Ligada" : "Desligada") + "</b> · objetivo da sala " + htC(s.spRoom) + " °C") +
    (ag || sa ? " · <b>a bomba está parada</b>" : "") + "</span></div>";
  const legacy = fxCard("Aquecimento", "", '<button type="button" class="fx-pw" data-fa="pw" aria-pressed="' + !!s.on + '">' + fxBdg("i-power") + "<div>" + (s.on ? "Ligada" : "Desligada") +
    "<small>" + (s.on ? "A resistência e a bomba seguem os objetivos" : "Resistência e bomba paradas") + '</small></div><span class="swt"></span></button>' +
    htBig("Objetivo da sala", "spRoom", htC(s.spRoom) + " °C", "16 a 30 °C · passos de 0,5") + fxNote("info", "", "Os modos (Ausente, Anti-gelo…) e o horário semanal chegam com uma versão mais recente do firmware."));
  const pw = (s.heater ? s.heaterWatts || 0 : 0) + (s.pump ? s.pumpWatts || 0 : 0);
  const why = M && s.mode === "off" || !s.on ? '<ul class="fx-why"><li><span><b>Desligado</b>: a resistência e a bomba estão paradas.</span></li></ul>'
    : '<ul class="fx-why"><li class="' + (s.heater ? "on" : "") + '"><span><b>Resistência</b> liga abaixo de ' + htC(s.spHeater - s.diffHeater, 0) + " °C e desliga aos " + htC(s.spHeater, 0) + " °C.</span></li>" +
      '<li class="' + (s.pump ? "on" : "") + '"><span><b>Bomba</b> liga com a água acima de ' + htC(s.spPump, 0) + " °C e a sala abaixo de " + htC(rsp - s.diffRoom) + " °C; pára se a sala chegar a " + htC(rsp) +
      " °C ou a água descer de " + htC(s.spPump - s.diffPump, 0) + " °C.</span></li></ul>";
  const act = fxCard("Resistência e bomba", '<span class="chip mono">' + fxN(pw / 1000, 2) + " kW agora</span>", '<div class="fx-g2"><div class="fx-act ' + (s.heater ? "on" : "off") + '">' + fxBdg("i-flame") +
    "<div>Resistência<small>" + (s.heater ? "Ligada · " + fxN0(s.heaterWatts) + " W" : "Desligada") + '</small></div></div><div class="fx-act ' + (s.pump ? "on" : "off") + '">' + fxBdg("i-refresh") +
    "<div>Bomba<small>" + (s.pump ? "Ligada · " + fxN0(s.pumpWatts) + " W" : "Desligada") + "</small></div></div></div>" + why +
    '<div class="fx-lbl" style="margin-top:16px">Água entre 20 e 60 °C</div>' + blBand(20, 60, s.spHeater - s.diffHeater, s.spHeater, s.tempWater, "20 °C", "60 °C"));
  const cons = fxCard("Consumo estimado", fxBdg("i-bolt"), '<p class="sub" style="margin:-4px 0 12px">Calculado com o tempo ligado × a potência indicada. Não é uma medição.</p><div class="fx-g3">' +
    fxK("Resistência", htC(s.kwhHeater, 2), "kWh") + fxK("Bomba", htC(s.kwhPump, 2), "kWh") + fxK("Total", htC(s.kwhTotal, 2), "kWh", "", "ok") + '</div><div class="btns">' + fxBtn("Repor contadores", "rs", "s") + "</div>");
  const temps = fxCard("Temperaturas e diferenciais", fxBdg("i-edit"), fxStp("Resistência", "Objetivo da água · 40 a 60 °C", "spHeater", htC(s.spHeater, 0) + " °C") +
    fxStp("Diferencial da resistência", "Volta a ligar abaixo do objetivo · 1 a 10 °C", "diffHeater", htC(s.diffHeater, 0) + " °C") + fxStp("Bomba", "A água tem de passar disto · 20 a 60 °C", "spPump", htC(s.spPump, 0) + " °C") +
    fxStp("Diferencial da bomba", "1 a 10 °C", "diffPump", htC(s.diffPump, 0) + " °C") + fxStp("Diferencial da sala", "0,2 a 3 °C", "diffRoom", htC(s.diffRoom) + " °C") +
    (M ? fxStp("Objetivo da sala", "Vem do modo · já não se define aqui", "", s.sp == null ? "—" : htC(s.sp) + " °C", true) : ""));
  const link = s.espNowPairedMac
    ? '<div class="fx-link' + (sa ? " warn" : "") + '"><span class="dot">●</span><div><b>' + (s.espNowRxAgoSec != null && s.espNowRxAgoSec >= 0 ? "Ligado · ESP-NOW · há " + esc(s.espNowRxAgoSec) + " s" : "Sem pacotes do termóstato") +
      '</b><span class="mono">Emparelhado com ' + esc(s.espNowPairedMac) + "</span></div></div>" + '<div class="btns">' + fxBtn("Desemparelhar", "unpair", "s") + "</div>" +
      '<p class="sub" style="margin-top:10px">Só o termóstato emparelhado é ouvido. Outros ao alcance são ignorados (' + esc(s.espNowRejectedCount || 0) + " pacotes ignorados).</p>"
    : '<div class="fx-link warn"><span class="dot">●</span><div><b>Nenhum termóstato emparelhado</b><span>O primeiro termóstato que falar por ESP-NOW fica emparelhado. MAC desta caldeira ' +
      esc(s.ownMac || "—") + " · canal " + esc(s.wifiChannel || 0) + ".</span></div></div>";
  const tl = fxCard("Termóstato da sala", fxBdg("i-link"), link, "bl-tl");
  // hwKeep: the open block's node is put back after this redraw (htPaint).
  const reuse = !!H.hwKeep;
  H.hwKeep = false;
  const det = '<details class="fx-d" id="bl-aj"' + (H.hwOpen ? " open" : "") + '><summary>Sondas, ligações, potências e ecrã</summary><div class="in" id="bl-hw">' +
    (reuse ? "" : blHardware()) + "</div></details>";
  h += '<div class="fx-in"><div class="card fx-card">' + kp + sum + "</div>" + fxTabs(H.tab, [["modo", "Modo"], ["horario", "Horário"], ["aj", "Ajustes"]]) +
    '<div class="fx-cols"><div class="fx-col">' + fxPane(H.tab, "modo", (M ? htModeCard("boiler") : legacy) + act + cons) + fxPane(H.tab, "aj", temps) + "</div>" +
    '<div class="fx-col">' + fxPane(H.tab, "horario", htSchedPane("boiler")) + fxPane(H.tab, "aj", tl + htOwnerCard("boiler") + det) + "</div></div></div>";
  return h;
}
/* Pins, probes and the LCD: v1's form, inside «Ajustes». Its pin list names each
   pin's owner, which lives in wizard.js. */
function blLcdStatus(s) {
  return s.lcdOk ? ic("i-check") + " Ecrã LCD 20×4 detetado em 0x" +
    ((config.boiler.lcdAddr || 39).toString(16).toUpperCase()) : "Ecrã LCD não detetado (ou sem ligação no barramento I2C).";
}
function blHardware() {
  if (typeof pinOwners !== "function") { loadScript("wizard").then(() => { const x = $("bl-hw"); if (x) x.innerHTML = blHardware(); }).catch(() => {}); return '<p class="sub">A carregar…</p>'; }
  const s = htS("boiler").st || {};
  return '<pre class="lcd" id="bl-lcd">' + esc(boilerLcdLines(s).join("\n")) + "</pre>" + '<p class="sub" id="bl-lcd-st">' + blLcdStatus(s) + "</p>" + '<div class="lg">' + boilerCard() + "</div>";
}
/* The state poll redraws the whole Caldeira screen. This block is a <details>,
   and a new one is closed, so it collapsed a moment after being opened and a
   half-edited pin form went with it. While it is open the form node stays;
   the LCD copy and the probe list are the parts that still move. */
function htKeepHardware() {
  const det = htEl.querySelector("#bl-aj");
  if (!det) return null;
  const hw = det.querySelector("#bl-hw");
  const form = hw && hw.querySelector("#fc-boiler");
  if (det.open && form) hw.remove();
  return { open: det.open, node: det.open && form ? hw : null };
}
function blRefreshHardware() {
  const s = htS("boiler").st || {};
  const lcd = $("bl-lcd");
  if (lcd) lcd.textContent = boilerLcdLines(s).join("\n");
  const st = $("bl-lcd-st");
  if (st) st.innerHTML = blLcdStatus(s);
  boilerUpdateProbeSelects();
}

/* ---------- Clima (termóstato da sala) ---------- */
function thArc(f, sp) {
  const r = 54, L = 2 * Math.PI * r, a = L * 0.75, sa = (135 + sp * 270) * Math.PI / 180;
  return '<svg viewBox="0 0 120 120" aria-hidden="true"><circle cx="60" cy="60" r="54" fill="none" stroke="var(--ln)" stroke-width="9" stroke-linecap="round" stroke-dasharray="' + a.toFixed(1) + " " + L.toFixed(1) +
    '" transform="rotate(135 60 60)"/>' + (f > 0 ? '<circle cx="60" cy="60" r="54" fill="none" stroke="var(--lime)" stroke-width="9" stroke-linecap="round" stroke-dasharray="' + (a * f).toFixed(1) + " " + L.toFixed(1) +
    '" transform="rotate(135 60 60)"/>' : "") + (sp >= 0 ? '<circle cx="' + (60 + 54 * Math.cos(sa)).toFixed(1) + '" cy="' + (60 + 54 * Math.sin(sa)).toFixed(1) + '" r="6.5" fill="var(--tx)" stroke="var(--bg)" stroke-width="3"/>' : "") + "</svg>";
}
function thScreen() {
  const H = htS("thermostat"), s = H.st;
  const name = config.nodeId || "Termóstato da sala";
  if (!s) return fxHead(name, "Sensor SHT4x · envia à caldeira por ESP-NOW", H.dead ? fxChip("bad", "Sem resposta") : fxChip("n", "A ler…")) +
    (H.dead ? fxNote("bad", "Sem resposta do termóstato", "O painel pediu o estado e não teve resposta.", fxBtn("Tentar outra vez", "retry", "p", "i-refresh")) : '<div class="card"><div class="skel tile-skel"></div></div>');
  const M = htHasModes(s), own = htOwns("thermostat"), sh = s.temperature == null, lk = !!s.boilerOnline;
  const sp = M ? s.sp : s.spRoom, fr = (v) => fxClamp((v - 16) / 14, 0, 1);
  const chip = sh ? fxChip("bad", "Erro no sensor") : M && s.schErr === "apply" ? fxChip("warn", "Por aplicar") : M && !s.clockOk && s.mode === "auto" ? fxChip("warn", "Sem hora certa") : !lk ? fxChip("warn", "A aguardar a caldeira") : null;
  let h = fxHead(name, "Sensor SHT4x · envia à caldeira por ESP-NOW", chip);
  if (sh) h += fxNote("bad", "O sensor SHT4x não responde", "Sem temperatura não há nada para enviar à caldeira, e ao fim de 10 minutos a bomba pára. Confirma os fios SDA/SCL e a alimentação do sensor.",
    fxBtn("Ler outra vez", "retry", "p", "i-refresh"));
  h += htSchedNotes("thermostat");
  if (!lk && s.lastTxAgoSec >= 0) h += fxNote("warn", "A caldeira não confirma", "Os pacotes saem (último há " + esc(s.lastTxAgoSec) + " s) mas a caldeira não confirma. Confirma que está ligada, no mesmo canal Wi-Fi, e que o MAC está certo.",
    (s.lastBoilerMac && s.broadcast ? fxBtn("Fixar o MAC da caldeira", "lock", "p", "i-lock") : "") + fxBtn("Enviar agora", "send", "", "i-refresh"));
  const off = sp == null;
  const legacy = htBig("Objetivo da sala", "spRoom", htC(s.spRoom) + " °C", "16 a 30 °C · passos de 0,5") +
    '<label class="fx-chk" style="margin-top:12px"><input type="checkbox" data-fa="sync"' + (s.syncSetpoint ? " checked" : "") + "> Enviar também este objetivo à caldeira</label>" +
    fxNote("info", "", "Os modos e o horário semanal chegam com uma versão mais recente do firmware.");
  const top = '<div class="card fx-card"><div class="fx-th"><div class="fx-ring">' + thArc(sh ? 0 : fr(s.temperature), off ? -1 : fr(sp)) + '<div class="c"><small>' + (sh ? "Temperatura" : "Agora") +
    '</small><span class="s">' + (sh ? "—" : htC(s.temperature)) + "<sup>°C</sup></span><small>" + (off ? "Desligado" : "Objetivo " + htC(sp) + " °C") + "</small></div></div>" +
    '<div class="fx-thr">' + (M ? (own ? "" : '<div style="margin-bottom:14px">' + htFollower("thermostat") + "</div>") + '<div class="fx-lbl">Modo' + (own ? "" : " · só leitura") + "</div>" + htModes("thermostat") + htDetail("thermostat") : legacy) +
    '<div class="fx-g2" style="margin-top:16px">' + fxK("Humidade", sh ? "—" : htC(s.humidity, 0), "%", "", "", "i-drop") +
    fxK("Sensor", sh ? "Erro SHT4x" : "SHT4x · ok", "", "correção " + htC(s.tempOffset) + " °C", sh ? "bad" : "", "i-temp").replace('class="v"', 'class="v" style="font-size:18px"') + "</div></div></div></div>";
  const bo = fxCard("Caldeira", fxBdg("i-flame"), lk
    ? '<div class="fx-link"><span class="dot">●</span><div><b>Ligada · confirmou há ' + esc(s.lastAckAgoSec) + ' s</b><span class="mono">' + esc(s.lastBoilerMac || s.targetMac) + " · " +
      (s.channel ? "canal " + esc(s.channel) : "canal automático") + "</span></div></div>" + '<div class="fx-g3" style="margin-top:12px">' +
      fxK("Caldeira", s.boilerOn ? "Ligada" : "Parada", "", "", s.boilerOn ? "ok" : "").replace('class="v"', 'class="v" style="font-size:19px"') +
      fxK("Bomba", s.boilerPump ? "Ligada" : "Parada", "", "", s.boilerPump ? "ok" : "").replace('class="v"', 'class="v" style="font-size:19px"') +
      fxK("Água", htC(s.boilerWaterTemp), "°C").replace('class="v"', 'class="v" style="font-size:19px"') + "</div>"
    : '<div class="fx-link warn"><span class="dot">●</span><div><b>Ainda sem confirmação da caldeira</b><span>' + (s.lastTxAgoSec >= 0 ? "Enviado há " + esc(s.lastTxAgoSec) + " s (" + esc(s.txCount || 0) + " pacotes)" : "A aguardar o primeiro envio") +
      " · " + (s.broadcast ? "a enviar para todos (broadcast)." : "para " + esc(s.targetMac) + ".") + "</span></div></div>" +
      '<ol class="fx-steps"><li>Liga a caldeira e confirma que tem um termóstato à escuta.</li><li>Deixa ambos no canal «Automático» ou no mesmo canal Wi-Fi.</li><li>Quando a caldeira confirmar, fixa o MAC para só falarem os dois.</li></ol>' +
      '<div class="btns">' + fxBtn("Enviar temperatura agora", "send", "p", "i-refresh") + (s.lastBoilerMac && s.broadcast ? fxBtn("Fixar o MAC", "lock", "") : "") + "</div>");
  const lg = fxCard("Ligação à caldeira", fxBdg("i-link"), fxStp("Enviar a cada", "De 2 a 300 segundos", "sendIntervalSec", esc(s.sendIntervalSec != null ? s.sendIntervalSec : 10) + " s") +
    fxStp("Correção do sensor", "−5 a +5 °C", "tempOffset", (s.tempOffset > 0 ? "+" : "") + htC(s.tempOffset || 0) + " °C") +
    '<div class="fx-r2" style="margin-top:12px"><label class="fx-fld"><span>MAC da caldeira</span><input id="th-tmac" maxlength="17" value="' + esc(s.targetMac || "FF:FF:FF:FF:FF:FF") + '" placeholder="FF:FF:FF:FF:FF:FF"></label>' +
    '<label class="fx-fld"><span>Canal Wi-Fi</span><select id="th-ch">' + [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13].map((c) => '<option value="' + c + '"' + ((s.channel || 0) === c ? " selected" : "") + ">" +
      (c ? "Canal " + c : "Automático") + "</option>").join("") + "</select></label></div>" +
    '<div class="btns">' + fxBtn("Guardar ligação", "thsave", "s p") + '</div><p class="sub" style="margin-top:10px">MAC deste equipamento <span class="mono">' + esc(s.ownMac || "—") + "</span> · canal " + esc(s.wifiChannel || 0) + "</p>");
  h += '<div class="fx-in">' + fxTabs(H.tab, [["modo", "Modo"], ["horario", "Horário"], ["lig", "Ligação"]]) + fxPane(H.tab, "modo", top) +
    '<div class="fx-cols"><div class="fx-col">' + fxPane(H.tab, "horario", htSchedPane("thermostat")) + '</div><div class="fx-col">' + fxPane(H.tab, "lig", bo + htOwnerCard("thermostat") + lg) + "</div></div></div>";
  return h;
}

/* ---------- glue ---------- */
function htPaint(k) {
  if (!htEl || htKind !== k || fxBusy()) return;
  const H = htS(k);
  const kept = k === "boiler" ? htKeepHardware() : null;
  if (kept) H.hwOpen = kept.open;
  H.hwKeep = !!(kept && kept.node);
  htEl.innerHTML = (k === "boiler" ? blScreen() : thScreen()) + (H.cpo && H.sc ? htCopySheet(k) : "");
  if (kept && kept.node) {
    const slot = htEl.querySelector("#bl-hw");
    if (slot && slot.parentNode) {
      slot.parentNode.replaceChild(kept.node, slot);
      blRefreshHardware();
    }
  }
  const s = H.st;
  EIOT.ctx().setFlavorError(k, H.dead || !!(s && (k === "boiler" ? s.tempWater == null && config.boiler : s.temperature == null)) || !!(s && s.schErr === "save"));
}
function htStep(k, key, dir) {
  const H = htS(k), s = H.st, L = H.sc && H.sel >= 0 ? H.sc.days[H.sel] : null;
  let m = /^(pt|pv)(\d)$/.exec(key);
  if (m && L) {
    const i = +m[2];
    if (m[1] === "pt") { const st = H.sc.step; L[i][0] = fxClamp(L[i][0] + dir * st, i > 0 ? L[i - 1][0] + st : 0, i + 1 < L.length ? L[i + 1][0] - st : 1440 - st); }
    else L[i][1] = +fxClamp(L[i][1] + dir * 0.5, 16, 30).toFixed(1);
    H.dirty = true; htPaint(k); return;
  }
  const lim = (n) => htLim(s, n);
  const nudge = (v, l) => +fxClamp((Number(v) || l[0]) + dir * l[2], l[0], l[1]).toFixed(1);
  if (key === "man" || key === "away" || key === "frost") { const n = htKey(s, "sp" + key.charAt(0).toUpperCase() + key.slice(1)), o = {}; o[n] = nudge(s[n], lim(key)); htSend(k, o); }
  else if (key === "ov") { const b = s.ov ? s.ov.sp : s.cur && s.cur.sp != null ? s.cur.sp : s.sp; htSend(k, { ov: +fxClamp(b + dir * 0.5, 16, 30).toFixed(1) }); }
  else if (key === "awayD") {
    const now = s.now || Math.floor(Date.now() / 1000);
    const days = s.awayUntil ? Math.round((s.awayUntil - now) / 86400) : 0, n = fxClamp(days + dir, 0, 14);
    htSend(k, { awayUntil: n ? now + n * 86400 : 0 });
  }
  else if (key === "spRoom") htSend(k, { spRoom: +fxClamp((s.spRoom || 21) + dir * 0.5, 16, 30).toFixed(1) });
  else if (key === "spHeater") htSend(k, { spHeater: fxClamp((s.spHeater || 50) + dir, 40, 60) });
  else if (key === "diffHeater") htSend(k, { diffHeater: fxClamp((s.diffHeater || 3) + dir, 1, 10) });
  else if (key === "spPump") htSend(k, { spPump: fxClamp((s.spPump || 30) + dir, 20, 60) });
  else if (key === "diffPump") htSend(k, { diffPump: fxClamp((s.diffPump || 3) + dir, 1, 10) });
  else if (key === "diffRoom") htSend(k, { diffRoom: +fxClamp((s.diffRoom || 0.5) + dir * 0.1, 0.2, 3).toFixed(1) });
  else if (key === "sendIntervalSec") htSend(k, { sendIntervalSec: fxClamp((s.sendIntervalSec || 10) + dir * (s.sendIntervalSec >= 30 ? 10 : 2), 2, 300) });
  else if (key === "tempOffset") htSend(k, { tempOffset: +fxClamp((s.tempOffset || 0) + dir * 0.1, -5, 5).toFixed(1) });
}
function htTemplate() { const wk = [[390, 21], [510, 17], [1050, 21], [1350, 17]], we = [[480, 21], [1380, 17]]; return [wk, wk, wk, wk, wk, we, we].map(htClone); }
function htAct(k, a, p, b) {
  const H = htS(k), s = H.st;
  if (a === "tab") {
    H.tab = p[1];
    htEl.querySelectorAll(".fx-tabs [data-fa]").forEach((x) => x.setAttribute("aria-pressed", String(x.dataset.fa === "tab:" + H.tab)));
    htEl.querySelectorAll(".fx-pane").forEach((x) => x.classList.toggle("on", x.dataset.pane === H.tab));
    return;
  }
  if (a === "retry") { H.dead = false; htGet(k); return; }
  if (a === "mk") { withWizard(() => EIOT.wizard.open()); return; }
  if (!s) return;
  const L = H.sc && H.sel >= 0 ? H.sc.days[H.sel] : null;
  if (a === "s") { htStep(k, p[1], p[2] === "+" ? 1 : -1); return; }
  if (a === "md") { htSend(k, { mode: p[1] }, true); return; }
  if (a === "ovx") { htSend(k, { ov: null }, true); toast("Voltou ao horário", "ok"); return; }
  if (a === "own") { htSend(k, { owner: p[1] }, true); toast(p[1] === "thermostat" ? "O termóstato passa a gerir o modo e o horário" : "A caldeira passa a gerir o modo e o horário", "ok"); return; }
  if (a === "pw") { htSend(k, { state: s.on ? "OFF" : "ON" }, true); return; }
  if (a === "rs") { if (armed(b, "Repor contadores?")) htSend(k, { resetEnergy: true }, true); return; }
  if (a === "unpair") { if (armed(b, "Desemparelhar?")) htSend(k, { espNowUnpair: true }, true); return; }
  if (a === "scan") { const d = $("bl-aj"); if (d) { d.open = true; H.tab = "aj"; } api("/boiler/scan", { method: "POST" }).then(() => setTimeout(() => htGet(k), 1100)).catch(() => toast("Não foi possível ler o barramento 1-Wire", "err")); return; }
  if (a === "send") { api("/thermostat/send", { method: "POST" }).then((r) => { if (r) H.st = Object.assign(H.st, r); htPaint(k); toast("Temperatura enviada à caldeira", "ok"); }).catch(() => toast("Não foi possível enviar por ESP-NOW", "err")); return; }
  if (a === "lock") { htSend(k, { targetMac: s.lastBoilerMac }, true); toast("MAC da caldeira fixado (" + s.lastBoilerMac + ")", "ok"); return; }
  if (a === "thsave") { htSend(k, { targetMac: ($("th-tmac").value || "FF:FF:FF:FF:FF:FF").trim(), channel: parseInt($("th-ch").value, 10) || 0 }, true); toast("Ligação guardada", "ok"); return; }
  if (a === "wd") { H.sel = +p[1]; H.pi = null; }
  else if (a === "pi") H.pi = H.pi === +p[1] ? -1 : +p[1];
  else if (a === "padd" && L) {
    const last = L.length ? L[L.length - 1] : null, step = H.sc.step;
    let st = last ? Math.min(1440 - step, Math.round((last[0] + (1440 - last[0]) / 2) / step) * step) : 390;
    if (last && st <= last[0]) st = Math.min(1440 - step, last[0] + step);
    if (last && st <= last[0]) return;
    L.push([st, last ? last[1] : 21]); H.pi = L.length - 1; H.dirty = true;
  }
  else if (a === "pdel" && L) { L.splice(+p[1], 1); H.pi = -1; H.dirty = true; }
  else if (a === "sv") { htSave(k); return; }
  else if (a === "svf") { htSave(k, H.conflict); return; }
  else if (a === "ds") { H.dirty = false; H.err = ""; H.conflict = null; H.pi = null; H.sc = null; htSched(k).then(() => htPaint(k)); return; }
  else if (a === "cp") { H.cpo = true; H.cps = [0, 0, 0, 0, 0, 0, 0]; }
  else if (a === "cpt") H.cps[+p[1]] = H.cps[+p[1]] ? 0 : 1;
  else if (a === "cpq") H.cps = HT_DS.map((x, j) => j === H.sel ? 0 : p[1] === "u" ? (j < 5 ? 1 : 0) : p[1] === "w" ? (j > 4 ? 1 : 0) : 1);
  else if (a === "cpx") H.cpo = false;
  else if (a === "cpgo" && L) { const n = H.cps.filter(Boolean).length; H.cps.forEach((v, j) => { if (v && j !== H.sel) H.sc.days[j] = htClone(L); }); H.cpo = false; H.dirty = true; toast("Copiado para " + n + (n === 1 ? " dia" : " dias") + " · por guardar", "ok"); }
  else if (a === "mksc" && H.sc) { H.sc.days = p[1] === "m" ? htTemplate() : [0, 1, 2, 3, 4, 5, 6].map(() => [[0, 21]]); H.pi = null; H.dirty = true; H.tab = "horario"; }
  else return;
  fxTouched = 0;
  htPaint(k);
}
function htMod(k) {
  return {
    mount(el) {
      htEl = el; htKind = k;
      const H = htS(k);
      htPaint(k); htGet(k);
      clearInterval(H.poll);
      H.poll = setInterval(() => { if (!document.hidden && htKind === k && htEl && Date.now() - H.busy > 1500) htGet(k); }, 3000);
    },
    unmount() { clearInterval(htS(k).poll); htEl = null; htKind = ""; },
    act(a, p, b) { htAct(k, a, p, b); },
    change(t) {
      if (t.dataset.fa === "sync") htSend(k, { syncSetpoint: t.checked }, true);
      else if (t.dataset && t.dataset.blPin) boilerCheckPinForm();
    },
  };
}
EIOT.registerFlavor("boiler", htMod("boiler"));
EIOT.registerFlavor("thermostat", htMod("thermostat"));

/* ---------- boiler hardware (v1) ---------- */
function boilerFmtT(v) {
  return (v == null || isNaN(Number(v))) ? "--.-C" : Number(v).toFixed(1) + "C";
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
  if (htS("boiler").st && Array.isArray(htS("boiler").st.probes)) {
    htS("boiler").st.probes.forEach((p) => {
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
  if (info && htS("boiler").st && Array.isArray(htS("boiler").st.probes)) {
    info.textContent = htS("boiler").st.probes.length
      ? htS("boiler").st.probes.length + " sonda(s) detetada(s): " + htS("boiler").st.probes.map((p) => p.rom + " (" + (p.temp != null ? Number(p.temp).toFixed(1) + "°C" : "NaN") + ")").join(" · ")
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

function boilerCard() {
  const b = config.boiler;
  if (!b) return "";
  const owner = pinOwners("__boiler__");
  const i2cPins = boilerI2cPinList();
  const outPins = (config.usablePins || []).slice().sort((a, b2) => a - b2);
  const btnPins = boilerBtnPinList();
  return '<div id="fc-boiler">' +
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
      '<button type="button" class="btn d" data-boiler-del="1">Remover a caldeira</button>' +
    '</div></div>';
}

/* v1's listeners for the boiler hardware form (probes, pins, removal).
   toggle is how <details> tells us it opened or closed, including a close that
   happens with no later redraw (leaving the page). */
document.addEventListener("toggle", (ev) => {
  const d = ev.target;
  // A redraw removes the previous <details>. That is not the user closing it.
  if (!(d instanceof Element) || d.id !== "bl-aj" || !d.isConnected) return;
  htS("boiler").hwOpen = !!d.open;
}, true);
document.addEventListener("click", (ev) => {
  if (!(ev.target instanceof Element) || !ev.target.closest("#flv")) return;
  const bscan = ev.target.closest("[data-boiler-scan]");
  if (bscan) {
    if ($("bl-probes-info")) $("bl-probes-info").textContent = "A ler barramento 1-Wire...";
    api("/boiler/scan", { method: "POST" })
      .then(() => setTimeout(() => api("/boilerstate").then((s) => { htS("boiler").st = s; htPaint("boiler"); toast("Leitura 1-Wire concluída", "ok"); }).catch(() => {}), 1100))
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
        renderAll(); wireFeatureEvents();
        htGet("boiler");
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
        renderAll(); wireFeatureEvents();
        htPaint("boiler");
        toast("Aquecimento central removido", "ok");
      })
      .catch(() => toast("Não foi possível remover a caldeira", "err"));
  }
});
