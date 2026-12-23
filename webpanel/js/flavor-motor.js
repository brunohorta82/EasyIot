/* Onofre Motor — the «Motor» flavor screen of panel v2 (/js/flavor-motor.js).
   Loaded by index.js (FLAVOR_FILES) only on a build with ONOFRE_MOTOR; talks to
   GET /motor/state, POST /motor/set, /motor/pins, /motor/create, /motor/remove,
   and follows the SSE event "motor" (the same JSON as MQTT onofre/<chip>/motor/state).
   Based on the gate controller panel Nuno Barradas wrote for 9.271. */
(function () {
  "use strict";
  const E = window.EIOT;
  if (!E || !E.registerFlavor) return;

  const PINS = [
    ["en", "Enable", "R_EN + L_EN", "out", true],
    ["pwmOpen", "PWM abrir", "R_PWM", "out", true],
    ["pwmClose", "PWM fechar", "L_PWM", "out", true],
    ["endOpen", "Fim de curso aberto", "FCA", "in"],
    ["endClose", "Fim de curso fechado", "FCF", "in"],
    ["button", "Botoneira", "passo a passo", "in"],
    ["photo", "Fotocélula", "", "in"],
    ["iOpen", "Corrente a abrir", "R_IS", "adc"],
    ["iClose", "Corrente a fechar", "L_IS", "adc"],
  ];
  const OUT = [0, 4, 5, 12, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33];
  const CHOICES = { out: OUT, in: OUT.concat([34, 35, 36, 39]), adc: [32, 33, 34, 35, 36, 39] };
  const PIN_WARN = {
    0: "GPIO0 é pino de arranque: a placa tem de o manter em HIGH (pull-up) ao ligar.",
    5: "GPIO5 emite PWM durante o arranque.",
    12: "GPIO12 é pino de arranque: em HIGH ao ligar, a flash fica a 1,8 V.",
    14: "GPIO14 emite PWM durante o arranque: no Enable, põe uma resistência pull-down na placa.",
    34: "GPIO34–39 não têm pull-up interno: o contacto precisa de resistência externa.",
  };
  const FAULTS = {
    obstacle: ["Obstáculo detetado", "O anti-esmagamento parou o portão e recuou. Vê se há alguma coisa no caminho antes de comandar de novo."],
    obstacle_reverse: ["Bloqueado no recuo", "Encontrou resistência também ao recuar e ficou parado. Só volta a andar com um comando teu."],
    overcurrent: ["Sobrecorrente", "A corrente chegou ao máximo do sensor: motor preso ou curto-circuito. Ficou bloqueado até novo comando."],
    endstop_timeout: ["Fim de curso não detetado", "Andou mais do que o tempo previsto sem chegar ao fim de curso. A posição mostrada é uma estimativa."],
    endstops_both: ["Os dois fins de curso ativos", "Não é possível: confirma a ligação dos fins de curso e a opção NA/NF em Ligações."],
    wrong_direction: ["Sentido trocado", "Chegou ao fim de curso do lado oposto. Ativa «Inverter sentido do motor» ou troca os fins de curso."],
    current_sensor: ["Sensor de corrente sem leitura", "Lê o máximo com o motor parado. O anti-esmagamento não funciona e o fecho automático fica desligado."],
  };
  const STEPPERS = [
    ["openS", "Tempo de abertura", "De fechado a aberto, medido", 5, 90, 1, "s"],
    ["closeS", "Tempo de fecho", "De aberto a fechado, medido", 5, 90, 1, "s"],
    ["softS", "Arranque suave", "Rampa de 15 % até à velocidade máxima", 0.5, 6, 0.5, "s"],
    ["decelPct", "Abranda a partir de", "Último troço a 30 % da velocidade", 50, 95, 5, "%"],
  ];

  let el = null, ctx = null, st = null, cfg = null, poll = 0, lastEvent = 0, hwOpen = false, hwDraft = null;
  const saveTimers = {};

  const esc = (s) => ctx.esc(s);
  const ic = (n) => ctx.ic(n);
  const $m = (id) => document.getElementById(id);
  const fmt = (v, step) => (step < 1 ? Number(v).toFixed(step < 0.1 ? 2 : 1) : String(Math.round(v))).replace(".", ",");

  function css() {
    if ($m("mo-css")) return;
    const s = document.createElement("style");
    s.id = "mo-css";
    s.textContent =
      ".mo-hd{display:flex;align-items:flex-start;gap:12px;margin-bottom:18px}.mo-hd h1{font-size:clamp(28px,5vw,38px);letter-spacing:-.04em;font-weight:900}" +
      ".mo-grid{display:grid;gap:16px}.mo-col{display:flex;flex-direction:column;gap:16px;min-width:0}.mo-col>.card+.card{margin-top:0}" +
      "@media(min-width:1100px){.mo-grid{grid-template-columns:minmax(0,1.2fr) minmax(0,1fr)}}" +
      ".mo-hero{display:grid;gap:12px}@media(min-width:620px){.mo-hero{grid-template-columns:1.5fr 1fr}}" +
      ".mo-pos{border-radius:22px;padding:18px;border:1px solid var(--ln);background:var(--s2);position:relative;overflow:hidden}" +
      ".mo-pos.run{border-color:var(--acbd);background:radial-gradient(120% 140% at 0% 0%,var(--act),var(--s2) 70%)}" +
      ".mo-pos.bad{border-color:color-mix(in srgb,var(--bad) 60%,var(--ln))}" +
      ".mo-k{font-size:12.5px;font-weight:700;color:var(--dim);display:flex;align-items:center;gap:6px}.mo-k svg.i{width:16px;height:16px}" +
      ".mo-big{font-size:clamp(46px,9vw,64px);font-weight:900;letter-spacing:-.05em;line-height:1;margin-top:8px}.mo-big small{font-size:22px;color:var(--dim);margin-left:4px;font-weight:700}" +
      ".mo-sub{font-weight:700;margin-top:6px}.mo-sub span{color:var(--dim);font-weight:600}" +
      ".mo-track{position:relative;height:42px;margin-top:18px}.mo-rail{position:absolute;left:0;right:0;top:18px;height:6px;border-radius:9px;background:var(--ln)}" +
      ".mo-fill{position:absolute;left:0;top:18px;height:6px;border-radius:9px;background:var(--lime);transition:width .45s}" +
      ".mo-leaf{position:absolute;top:6px;width:30px;height:30px;margin-left:-15px;border-radius:10px;background:var(--s1);border:2px solid var(--lime);display:grid;place-items:center;color:var(--ac);transition:left .45s;box-shadow:0 6px 16px -8px var(--glow)}" +
      ".mo-leaf svg.i{width:16px;height:16px}.mo-ends{display:flex;justify-content:space-between;font-size:12px;color:var(--dim);font-weight:700}.mo-ends b{color:var(--ac)}" +
      ".mo-mini{display:grid;gap:12px}.mo-mini>div{border-radius:20px;padding:14px 16px;border:1px solid var(--ln);background:var(--s2)}.mo-mini b{display:block;font-size:24px;font-weight:900;letter-spacing:-.03em;margin-top:4px}.mo-mini b small{font-size:14px;color:var(--dim);margin-left:3px}.mo-mini p{font-size:12.5px;color:var(--dim);margin-top:2px}" +
      ".mo-ctl{display:grid;grid-template-columns:repeat(3,1fr);gap:10px;margin-top:12px}.mo-ctl button{min-height:84px;border-radius:20px;border:1.5px solid var(--ln);background:var(--s2);display:flex;flex-direction:column;align-items:center;justify-content:center;gap:6px;font-weight:800;transition:.2s}" +
      ".mo-ctl button:active{transform:scale(.96)}.mo-ctl button[aria-pressed=true]{background:var(--lime);border-color:var(--lime);color:var(--ink);box-shadow:0 10px 26px -12px var(--glow)}.mo-ctl button.stop{color:var(--bad)}.mo-ctl button svg.i{width:24px;height:24px}" +
      ".mo-goto{display:flex;gap:12px;align-items:center;margin-top:16px}.mo-goto output{min-width:56px;text-align:right;font-weight:800;font-family:var(--mono)}" +
      ".mo-row{display:flex;align-items:center;gap:12px;padding:12px 0;border-top:1px solid var(--ln)}.mo-row:first-of-type{border-top:0}.mo-row>div:first-child{flex:1;min-width:0}.mo-row b{display:block;font-weight:800}.mo-row small{color:var(--dim);font-size:12.5px}" +
      ".mo-step{display:flex;align-items:center;gap:6px}.mo-step button{width:38px;height:38px;border-radius:12px;border:1.5px solid var(--ln);background:var(--s2);font-size:18px;font-weight:800}.mo-step span{min-width:66px;text-align:center;font-weight:800;font-family:var(--mono);border-radius:12px;padding:8px 4px;background:var(--s2);border:1px solid var(--ln)}" +
      ".mo-io{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:10px;margin-top:12px}.mo-io>div{border-radius:16px;border:1px solid var(--ln);padding:12px;background:var(--s2)}.mo-io .on{border-color:var(--acd);background:var(--act)}.mo-io .warn{border-color:color-mix(in srgb,var(--warn) 55%,var(--ln))}" +
      ".mo-io small{display:block;color:var(--dim);font-size:12px;font-weight:700}.mo-io b{display:flex;align-items:center;gap:6px;margin-top:4px;font-weight:800}.mo-io i{width:9px;height:9px;border-radius:50%;background:var(--ln);flex:none}.mo-io .on i{background:var(--lime);box-shadow:0 0 0 4px var(--glow)}.mo-io .warn i{background:var(--warn)}" +
      ".mo-gauge{margin-top:12px}.mo-gauge .l{display:flex;justify-content:space-between;font-size:12.5px;font-weight:700;color:var(--dim)}.mo-gauge .l b{color:var(--tx);font-family:var(--mono)}" +
      ".mo-bar{position:relative;height:10px;border-radius:9px;background:var(--ln);margin-top:6px;overflow:visible}.mo-bar>i{position:absolute;left:0;top:0;bottom:0;border-radius:9px;background:var(--lime);transition:width .3s}.mo-bar>i.hot{background:var(--bad)}.mo-bar>em{position:absolute;top:-4px;bottom:-4px;width:3px;border-radius:2px;background:var(--tx);margin-left:-1px}" +
      ".mo-pins{display:grid;gap:12px;grid-template-columns:repeat(auto-fill,minmax(180px,1fr));margin-top:12px}.mo-pins .f{margin-top:0}.mo-pins .f>span small{font-weight:600;color:var(--dim);margin-left:4px}" +
      ".mo-acc{display:flex;align-items:center;gap:10px;width:100%;background:none;border:0;padding:0;text-align:left}.mo-acc h3{flex:1}.mo-acc svg.i{transition:transform .25s}.mo-acc[aria-expanded=true] svg.i{transform:rotate(90deg)}" +
      ".mo-empty{text-align:center;padding:34px 20px}.mo-empty .big{margin:0 auto 14px}.mo-empty dl{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:10px;text-align:left;max-width:520px;margin:18px auto 0}.mo-empty dt{font-size:12px;color:var(--dim);font-weight:700}.mo-empty dd{margin:0;font-weight:800;font-family:var(--mono)}" +
      "@media(max-width:619px){.mo-mini{grid-template-columns:1fr 1fr}}@media(max-width:520px){.mo-ctl button{min-height:74px}.mo-io{grid-template-columns:1fr 1fr}.mo-empty dl{grid-template-columns:1fr 1fr}}";
    document.head.appendChild(s);
  }

  /* ---------------- data ---------------- */
  function take(data) {
    if (!data) return;
    if (data.cfg) cfg = data.cfg;
    st = Object.assign(st || {}, data);
    if (cfg) ["openS", "closeS", "autoCloseS", "limitOpenV", "limitCloseV", "antiCrush", "photocell", "autoClose"].forEach((k) => {
      if (data[k] != null && !saveTimers[k]) cfg[k] = data[k];
    });
  }
  function load() {
    return ctx.api("/motor/state").then((d) => { take(d); render(); })
      .catch(() => {
        el.innerHTML = '<div class="card"><p class="dim">Não foi possível ler o motor.</p><div class="btns"><button class="btn p keep" type="button" data-mo="retry">' + ic("i-refresh") + "Tentar de novo</button></div></div>";
        if (ctx.setFlavorError) ctx.setFlavorError("motor", true);
      });
  }
  function send(body, quiet) {
    return ctx.api("/motor/set", { method: "POST", body: JSON.stringify(body) })
      .then((d) => { take(d); renderLive(); if (!quiet) ctx.toast("Guardado", "ok"); })
      .catch((e) => ctx.toast(e && e.status === 409 ? "O motor não está configurado." : "O equipamento recusou o pedido.", "err"));
  }
  function setting(key, value) {
    cfg[key] = value;
    clearTimeout(saveTimers[key]);
    saveTimers[key] = setTimeout(() => {
      delete saveTimers[key];
      const b = {}; b[key] = cfg[key];
      send(b, false);
    }, 600);
  }

  /* ---------------- render ---------------- */
  function stateLine() {
    const pos = Math.round(st.pos || 0);
    if (st.phase === 4) return ["A inverter", "pausa de segurança"];
    if (st.dir === 1) return ["A abrir", st.phaseLabel || ""];
    if (st.dir === 2) return ["A fechar", st.phaseLabel || ""];
    if (st.phase === 6) return ["Bloqueado", "à espera de um comando"];
    if (st.endOpen || pos >= 99) return ["Aberto", st.autoCloseIn ? "fecha sozinho em " + clock(st.autoCloseIn) : "parado"];
    if (st.endClose || pos <= 1) return ["Fechado", "parado"];
    return ["Parado", "a meio do curso"];
  }
  function clock(s) { s = Math.max(0, Math.round(s)); return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0"); }
  function chip() {
    if (st.fault && st.fault !== "current_sensor") return '<span class="chip bad"><i class="dot"></i>' + esc(FAULTS[st.fault] ? FAULTS[st.fault][0] : "Avaria") + "</span>";
    if (st.dir === 1 || st.dir === 2) return '<span class="chip ok"><i class="dot"></i>Em movimento</span>';
    if (st.fault) return '<span class="chip warn"><i class="dot"></i>Sem anti-esmagamento</span>';
    return '<span class="chip"><i class="dot"></i>Pronto</span>';
  }
  function heroHtml() {
    const pos = Math.max(0, Math.min(100, Math.round(st.pos || 0)));
    const line = stateLine();
    const run = st.dir === 1 || st.dir === 2 || st.phase === 4;
    const bad = st.fault && st.fault !== "current_sensor";
    const duty = Math.max(st.dutyOpen || 0, st.dutyClose || 0);
    const halted = !!(st.fault && st.fault !== "current_sensor");
    const ac = !cfg.autoClose ? "Desligado" : st.autoCloseAllowed === false ? "Sem segurança" : halted ? "Em pausa" :
      st.autoCloseIn ? clock(st.autoCloseIn) : clock(cfg.autoCloseS || 0);
    return '<div class="mo-hero"><div class="mo-pos' + (run ? " run" : "") + (bad ? " bad" : "") + '">' +
      '<div class="mo-k">' + ic("i-gate") + "Posição" + (cfg.pins && cfg.pins.endOpen < 0 ? " · estimada pelo tempo" : "") + "</div>" +
      '<div class="mo-big">' + pos + "<small>%</small></div>" +
      '<div class="mo-sub">' + esc(line[0]) + (line[1] ? " <span>· " + esc(line[1]) + "</span>" : "") + "</div>" +
      '<div class="mo-track" aria-hidden="true"><div class="mo-rail"></div><div class="mo-fill" style="width:' + pos + '%"></div><div class="mo-leaf" style="left:' + pos + '%">' +
      ic(st.dir === 2 ? "i-down" : st.dir === 1 ? "i-up" : "i-gate") + "</div></div>" +
      '<div class="mo-ends"><span>' + (st.endClose ? "<b>● Fechado</b>" : "Fechado") + "</span><span>" + (st.endOpen ? "<b>Aberto ●</b>" : "Aberto") + "</span></div></div>" +
      '<div class="mo-mini"><div><div class="mo-k">' + ic("i-bolt") + "Motor</div><b>" + duty + "<small>%</small></b><p>" +
      (st.enable ? "PWM " + (st.dutyOpen ? "a abrir" : "a fechar") : "Ponte desligada") + "</p></div>" +
      '<div><div class="mo-k">' + ic("i-refresh") + "Fecho automático</div><b>" + esc(ac) + "</b><p>" +
      (!cfg.autoClose ? "liga-o em Segurança" : st.autoCloseAllowed === false ? "precisa de fotocélula ou anti-esmagamento" :
        halted ? "não fecha sozinho depois de uma avaria" : "depois de abrir por completo") + "</p></div></div></div>";
  }
  function faultHtml() {
    if (!st.fault) return "";
    const f = FAULTS[st.fault] || ["Avaria", st.fault];
    const soft = st.fault === "current_sensor" || st.fault === "obstacle";
    return '<div class="note ' + (soft ? "warn" : "bad") + '">' + ic("i-alert") + "<span><b>" + esc(f[0]) + ".</b> " + esc(f[1]) + "</span></div>";
  }
  function controlsHtml() {
    const opening = st.dir === 1 || (st.phase === 4 && st.st === "opening");
    const closing = st.dir === 2 || (st.phase === 4 && st.st === "closing");
    const pos = Math.round(st.pos || 0);
    return '<div class="card"><div class="hd"><h3 class="sp">Comando</h3><button class="btn s" type="button" data-mo="pulse">' + ic("i-power") + "Passo a passo</button></div>" +
      '<div class="mo-ctl" role="group" aria-label="Comando do portão">' +
      '<button type="button" data-mo="open" aria-pressed="' + opening + '"' + (st.endOpen ? " disabled" : "") + ">" + ic("i-up") + "Abrir</button>" +
      '<button type="button" class="stop" data-mo="stop" aria-pressed="false">' + ic("i-stop") + "Parar</button>" +
      '<button type="button" data-mo="close" aria-pressed="' + closing + '"' + (st.endClose ? " disabled" : "") + ">" + ic("i-down") + "Fechar</button></div>" +
      '<div class="mo-goto"><label class="sp"><span class="sr">Ir para a posição</span><input type="range" min="0" max="100" step="5" value="' + pos + '" id="mo-goto"></label>' +
      '<output id="mo-goto-v">' + pos + ' %</output><button class="btn s" type="button" data-mo="goto">Ir</button></div>' +
      (st.photo && cfg.photocell ? '<div class="note warn" style="margin-top:14px">' + ic("i-eye") + "<span>Fotocélula interrompida: não fecha enquanto houver alguém no caminho.</span></div>" : "") + "</div>";
  }
  function ioHtml() {
    const has = (k) => cfg.pins && cfg.pins[k] >= 0;
    const cell = (label, on, txt, warn) => '<div class="' + (warn ? "warn" : on ? "on" : "") + '"><small>' + esc(label) + "</small><b><i></i>" + esc(txt) + "</b></div>";
    const gauge = (label, v, lim, side) => {
      const max = 3.1, pct = Math.min(100, (v / max) * 100), lp = Math.min(100, (lim / max) * 100);
      return '<div class="mo-gauge"><div class="l"><span>' + esc(label) + "</span><b>" + fmt(v, 0.01) + " V <span class=\"dim\">/ limite " + fmt(lim, 0.01) + " V</span></b></div>" +
        '<div class="mo-bar" role="meter" aria-valuemin="0" aria-valuemax="3.1" aria-valuenow="' + v + '" aria-label="' + esc(label) + '"><i class="' + (v > lim ? "hot" : "") + '" style="width:' + pct + '%"></i><em style="left:' + lp + '%" title="limite ' + side + '"></em></div></div>';
    };
    return '<div class="card" id="mo-io"><div class="hd"><h3 class="sp">Sensores</h3><span class="chip mono">ao vivo</span></div>' +
      '<div class="mo-io">' +
      (has("endOpen") ? cell("Fim de curso aberto", st.endOpen, st.endOpen ? "Ativo" : "Livre") : cell("Fim de curso aberto", false, "Não ligado")) +
      (has("endClose") ? cell("Fim de curso fechado", st.endClose, st.endClose ? "Ativo" : "Livre") : cell("Fim de curso fechado", false, "Não ligado")) +
      (has("photo") && cfg.photocell ? cell("Fotocélula", false, st.photo ? "Interrompida" : "Livre", st.photo) : cell("Fotocélula", false, has("photo") ? "Desligada" : "Não ligada")) +
      "</div>" +
      (has("iOpen") ? gauge("Corrente a abrir", st.iOpenV || 0, cfg.limitOpenV, "a abrir") + gauge("Corrente a fechar", st.iCloseV || 0, cfg.limitCloseV, "a fechar")
        : '<p class="dim" style="margin-top:12px">Sem sensor de corrente: o anti-esmagamento não está disponível.</p>') + "</div>";
  }
  function swRow(key, title, sub, disabled) {
    return '<div class="sw-row" role="switch" tabindex="0" data-mo-sw="' + key + '" aria-checked="' + !!cfg[key] + '"' + (disabled ? ' aria-disabled="true" style="opacity:.5"' : "") +
      "><div>" + esc(title) + "<small>" + esc(sub) + '</small></div><span class="swt"></span></div>';
  }
  function stepRow(key, title, sub, lo, hi, step, unit) {
    return '<div class="mo-row"><div><b>' + esc(title) + "</b><small>" + esc(sub) + '</small></div><div class="mo-step">' +
      '<button type="button" data-mo-step="' + key + '" data-d="-1" aria-label="Menos">−</button><span id="mo-v-' + key + '">' + fmt(cfg[key], step) + " " + unit +
      '</span><button type="button" data-mo-step="' + key + '" data-d="1" aria-label="Mais">+</button></div></div>';
  }
  function safetyHtml() {
    const hasPhoto = cfg.pins && cfg.pins.photo >= 0, hasI = cfg.pins && cfg.pins.iOpen >= 0;
    const acOk = (cfg.photocell && hasPhoto) || (cfg.antiCrush && hasI && !st.sensorFault);
    return '<div class="card"><h3>Segurança</h3>' +
      swRow("antiCrush", "Anti-esmagamento", hasI ? "Pára e recua se a corrente passar o limite" : "Precisa do sensor de corrente (R_IS/L_IS)", !hasI) +
      swRow("photocell", "Fotocélula no fecho", hasPhoto ? "Não fecha com o feixe cortado; a fechar, reabre" : "Liga uma fotocélula em Ligações", !hasPhoto) +
      swRow("autoClose", "Fecho automático", acOk ? "Fecha sozinho depois de abrir por completo" : "Só com fotocélula ou anti-esmagamento ativos", false) +
      (cfg.autoClose ? stepRow("autoCloseS", "Fechar após", "Conta de novo se a fotocélula for cortada", 10, 600, 10, "s") : "") +
      (cfg.autoClose && !acOk ? '<div class="note warn" style="margin-top:12px">' + ic("i-alert") + "<span>O fecho automático fica parado até haver uma fotocélula ou o anti-esmagamento a funcionar.</span></div>" : "") +
      "</div>";
  }
  function calibrationHtml() {
    const hasI = cfg.pins && cfg.pins.iOpen >= 0;
    return '<div class="card"><h3>Calibração</h3><p class="dim" style="margin:4px 0 6px">Mede os tempos de ponta a ponta. Com o anti-esmagamento, põe o limite um pouco acima da corrente normal a andar.</p>' +
      STEPPERS.map((s) => stepRow.apply(null, s)).join("") +
      (hasI ? stepRow("limitOpenV", "Limite a abrir", "Leitura do R_IS que conta como obstáculo", 0.3, 3, 0.05, "V") +
        stepRow("limitCloseV", "Limite a fechar", "Leitura do L_IS que conta como obstáculo", 0.3, 3, 0.05, "V") : "") + "</div>";
  }
  function pinsHtml() {
    const d = hwDraft;
    const warn = [];
    PINS.forEach((p) => { const v = d.pins[p[0]]; if (v >= 34 && p[3] === "in") warn.push(PIN_WARN[34]); else if (PIN_WARN[v] && v < 34) warn.push(PIN_WARN[v]); });
    const sel = (p) => {
      const v = d.pins[p[0]];
      return '<label class="f"><span>' + esc(p[1]) + (p[2] ? "<small>" + esc(p[2]) + "</small>" : "") + '</span><select data-mo-pin="' + p[0] + '">' +
        (p[4] ? "" : '<option value="-1"' + (v < 0 ? " selected" : "") + ">Não ligado</option>") +
        CHOICES[p[3]].map((g) => '<option value="' + g + '"' + (g === v ? " selected" : "") + ">GPIO" + g + "</option>").join("") + "</select></label>";
    };
    const flag = (k, t, s) => '<div class="sw-row" role="switch" tabindex="0" data-mo-hw="' + k + '" aria-checked="' + !!d[k] + '"><div>' + esc(t) + "<small>" + esc(s) + '</small></div><span class="swt"></span></div>';
    return '<div class="mo-pins">' + PINS.map(sel).join("") + "</div>" +
      [...new Set(warn)].map((w) => '<div class="note warn" style="margin-top:12px">' + ic("i-alert") + "<span>" + esc(w) + "</span></div>").join("") +
      flag("invert", "Inverter sentido do motor", "Para um motor ligado ao contrário") +
      flag("endstopsNC", "Fins de curso NF", "Normalmente fechados (ativos quando abrem)") +
      flag("photocellNC", "Fotocélula NF", "Contacto fechado com o feixe livre") +
      '<div class="btns"><button class="btn p" type="button" data-mo="savehw">' + ic("i-check") + 'Guardar ligações</button><button class="btn d" type="button" data-mo="remove">' + ic("i-trash") + "Remover motor</button></div>" +
      '<p class="hint">Ao guardar, o motor pára e as saídas são reconfiguradas.</p>';
  }
  function wiringHtml() {
    return '<div class="card" id="mo-hw"><button type="button" class="mo-acc" data-mo="hw" aria-expanded="' + hwOpen + '"><h3>Ligações e instalação</h3>' +
      '<span class="chip mono">BTS7960</span>' + ic("i-chev") + "</button>" + (hwOpen ? '<div id="mo-hw-body">' + pinsHtml() + "</div>" : "") + "</div>";
  }
  function emptyHtml() {
    const d = st.defaultPins || {};
    return '<div class="mo-hd"><div class="sp"><h1>Motor</h1><p class="lead">Onofre Motor · portão DC com ponte BTS7960</p></div>' + updateSlot() + "</div>" +
      '<div class="card mo-empty"><span class="big">' + ic("i-gate") + "</span><h3>Motor por configurar</h3>" +
      '<p class="dim" style="max-width:44ch;margin:6px auto 0">Cria o motor com as ligações da placa Onofre Motor. Depois podes mudar os pinos, os tempos e as seguranças aqui.</p>' +
      "<dl>" + PINS.map((p) => "<div><dt>" + esc(p[1]) + "</dt><dd>" + (d[p[0]] >= 0 ? "GPIO" + d[p[0]] : "—") + "</dd></div>").join("") + "</dl>" +
      '<div class="btns" style="justify-content:center"><button class="btn p keep" type="button" data-mo="create">' + ic("i-plus") + "Configurar motor</button></div></div>";
  }
  function render() {
    if (!el || !st) return;
    if (ctx.setFlavorError) ctx.setFlavorError("motor", !!(st.fault && st.fault !== "current_sensor" && st.fault !== "obstacle"));
    if (!st.created || !cfg) { el.innerHTML = emptyHtml(); return; }
    el.innerHTML = '<div class="mo-hd"><div class="sp"><h1>' + esc(cfg.name || "Portão") + '</h1><p class="lead">Onofre Motor · portão DC com ponte BTS7960</p></div>' + updateSlot() + '<span id="mo-chip">' + chip() + "</span></div>" +
      '<div class="mo-grid"><div class="mo-col"><div class="card" id="mo-hero">' + heroHtml() + '</div><div id="mo-fault">' + faultHtml() + '</div><div id="mo-ctl">' + controlsHtml() + "</div>" + safetyHtml() + "</div>" +
      '<div class="mo-col"><div id="mo-io-w">' + ioHtml() + "</div>" + calibrationHtml() + wiringHtml() + "</div></div>";
  }
  function renderLive() {
    if (!el || !st) return;
    if (!st.created || !cfg || !$m("mo-hero")) { render(); return; }
    $m("mo-hero").innerHTML = heroHtml();
    $m("mo-fault").innerHTML = faultHtml();
    $m("mo-chip").innerHTML = chip();
    $m("mo-io-w").innerHTML = ioHtml();
    const g = $m("mo-goto");
    if (!(g && document.activeElement === g)) $m("mo-ctl").innerHTML = controlsHtml();
    if (ctx.setFlavorError) ctx.setFlavorError("motor", !!(st.fault && st.fault !== "current_sensor" && st.fault !== "obstacle"));
  }

  /* ---------------- events ---------------- */
  function onClick(e) {
    const b = e.target.closest("[data-mo],[data-mo-sw],[data-mo-step],[data-mo-hw]");
    if (!b || !el.contains(b)) return;
    if (b.dataset.moSw) {
      if (b.getAttribute("aria-disabled") === "true") return;
      setting(b.dataset.moSw, !cfg[b.dataset.moSw]);
      render();
      return;
    }
    if (b.dataset.moHw) { hwDraft[b.dataset.moHw] = !hwDraft[b.dataset.moHw]; b.setAttribute("aria-checked", String(hwDraft[b.dataset.moHw])); return; }
    if (b.dataset.moStep) {
      const s = STEPPERS.concat([["autoCloseS", "", "", 10, 600, 10, "s"], ["limitOpenV", "", "", 0.3, 3, 0.05, "V"], ["limitCloseV", "", "", 0.3, 3, 0.05, "V"]])
        .find((x) => x[0] === b.dataset.moStep);
      const v = Math.round((Number(cfg[s[0]]) + Number(b.dataset.d) * s[5]) / s[5]) * s[5];
      const nv = Math.min(s[4], Math.max(s[3], Number(v.toFixed(2))));
      setting(s[0], nv);
      const out = $m("mo-v-" + s[0]);
      if (out) out.textContent = fmt(nv, s[5]) + " " + s[6];
      if (s[0].indexOf("limit") === 0) $m("mo-io-w").innerHTML = ioHtml();
      return;
    }
    const a = b.dataset.mo;
    if (a === "open" || a === "close" || a === "stop" || a === "pulse") send({ cmd: a }, true);
    else if (a === "goto") send({ pos: Number($m("mo-goto").value) }, true);
    else if (a === "retry") load();
    else if (a === "hw") { hwOpen = !hwOpen; hwDraft = JSON.parse(JSON.stringify({ pins: cfg.pins, invert: cfg.invert, endstopsNC: cfg.endstopsNC, photocellNC: cfg.photocellNC })); render(); }
    else if (a === "savehw") {
      b.classList.add("busy");
      ctx.api("/motor/pins", { method: "POST", body: JSON.stringify(hwDraft) })
        .then(() => { ctx.toast("Ligações guardadas. O motor foi reconfigurado.", "ok"); setTimeout(load, 400); })
        .catch((err) => {
          const r = err && err.body && err.body.result;
          ctx.toast(r === 5 ? "Há um pino repetido ou já usado por outra função." : r === 2 ? "Esse pino não serve para essa ligação (os fins de curso e as correntes vão aos pares)." : "O equipamento recusou as ligações.", "err");
        })
        .finally(() => b.classList.remove("busy"));
    } else if (a === "remove") {
      if (!window.confirm("Remover o motor? As saídas ficam desligadas e as entidades saem do Home Assistant.")) return;
      ctx.api("/motor/remove", { method: "POST" }).then(() => { ctx.toast("Motor removido", "ok"); cfg = null; hwOpen = false; load(); })
        .catch(() => ctx.toast("Não foi possível remover o motor.", "err"));
    } else if (a === "create") {
      b.classList.add("busy");
      ctx.api("/motor/create", { method: "POST", body: "{}" }).then(() => { ctx.toast("Motor configurado", "ok"); load(); })
        .catch((err) => ctx.toast(err && err.body && err.body.result === 5 ? "Um dos pinos da placa já está usado por outra função." : "Não foi possível configurar o motor.", "err"))
        .finally(() => b.classList.remove("busy"));
    }
  }
  function onInput(e) {
    if (e.target.id === "mo-goto") $m("mo-goto-v").textContent = e.target.value + " %";
    if (e.target.dataset && e.target.dataset.moPin) hwDraft.pins[e.target.dataset.moPin] = Number(e.target.value);
    if (e.target.dataset && e.target.dataset.moPin) { const body = $m("mo-hw-body"); if (body) body.innerHTML = pinsHtml(); }
  }
  function onKey(e) {
    if ((e.key === " " || e.key === "Enter") && e.target.getAttribute && e.target.getAttribute("role") === "switch") { e.preventDefault(); e.target.click(); }
  }

  E.registerFlavor("motor", {
    mount(target, c) {
      el = target; ctx = c; css();
      el.innerHTML = '<div class="card"><div class="skel tile-skel"></div></div>';
      el.addEventListener("click", onClick);
      el.addEventListener("change", onInput);
      el.addEventListener("input", onInput);
      el.addEventListener("keydown", onKey);
      load();
      clearInterval(poll);
      // Without SSE (or between events) the state is read every 2 s while the
      // screen is open, so a closed EventSource never leaves it stale.
      poll = setInterval(() => {
        if (Date.now() - lastEvent > 2500 && !document.hidden) ctx.api("/motor/state").then((d) => { take(d); renderLive(); }).catch(() => {});
      }, 2000);
    },
    unmount() {
      clearInterval(poll);
      if (el) { el.removeEventListener("click", onClick); el.removeEventListener("change", onInput); el.removeEventListener("input", onInput); el.removeEventListener("keydown", onKey); }
      el = null;
    },
    event(name, data) {
      if (name !== "motor") return;
      lastEvent = Date.now();
      try { take(JSON.parse(data)); } catch (e) { return; }
      renderLive();
    },
  });
})();
