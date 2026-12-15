/* EasyIot web panel v2 — «Pinos». Loaded on demand by index.js (openPins);
   draws GET /api/pins: what this build offers and who uses each pin now. */
(function () {
  if (document.getElementById("css-pins")) return;
  const s = document.createElement("style");
  s.id = "css-pins";
  s.textContent = "body[data-screen=pins] #s-pins{display:block}.ph{display:flex;gap:14px;align-items:flex-start;flex-wrap:wrap;margin-bottom:16px}.ph>.sp{flex:1;min-width:220px}.ph h1{margin-bottom:4px}.seg{display:inline-flex;background:var(--s1);border:1.5px solid var(--ln);border-radius:15px;padding:3px}.seg button{min-height:40px;padding:0 16px;border:0;border-radius:12px;background:none;font-weight:800;color:var(--dim);transition:.2s}.seg button[aria-pressed=true]{background:var(--lime);color:var(--ink);box-shadow:0 8px 20px -10px var(--glow)}.stat{display:flex;flex-wrap:wrap;gap:8px;margin:0 0 14px}.stat .chip b{color:var(--tx);font-weight:900}.pg{display:grid;gap:16px;grid-template-columns:minmax(0,1fr)}@media(min-width:1000px){.pg{grid-template-columns:minmax(0,1fr) 350px;align-items:start}.pside{position:sticky;top:22px}}.pcard{padding:16px 14px 18px}.pcard .hd{padding:0 6px}.bsel{font-size:12.5px;color:var(--dim);display:flex;align-items:center;gap:8px;margin:0 0 12px;flex-wrap:wrap}.bsel select{width:auto;min-height:36px;padding:0 30px 0 12px;font-size:14px;border-radius:11px}.fchips{display:flex;gap:7px;flex-wrap:wrap;margin:2px 0 14px}.fchips button{min-height:36px;padding:0 13px;border-radius:99px;border:1.5px solid var(--ln);background:var(--s2);font-size:13.5px;font-weight:800;color:var(--dim);display:inline-flex;align-items:center;gap:6px}.fchips button[aria-pressed=true]{background:var(--lime);border-color:var(--lime);color:var(--ink)}.leg{display:flex;flex-wrap:wrap;gap:8px 16px;margin:14px 6px 0;font-size:12.5px;color:var(--dim);font-weight:700}.leg i{display:inline-block;width:12px;height:12px;border-radius:50%;border:2px solid var(--ac);margin-right:6px;vertical-align:-2px}.leg .u{background:var(--lime);border-color:var(--lime)}.leg .n{border-color:var(--info)}.leg .r{border:2px dashed var(--ln)}.leg .w{border:2px dashed var(--warn)}.leg .x{background:var(--bad);border-color:var(--bad)}.ptab{width:100%;border-collapse:separate;border-spacing:0}.ptab th{font-size:12px;text-transform:uppercase;letter-spacing:.1em;color:var(--dim);text-align:left;padding:8px 10px;font-weight:800}.ptab td{padding:11px 10px;border-top:1px solid var(--ln);vertical-align:middle}.ptab tr.r{cursor:pointer}.ptab tr.r:hover td,.ptab tr.sel td{background:var(--s2)}.ptab tr.sel td:first-child{box-shadow:inset 3px 0 0 var(--lime)}.ptab .g{font:800 14px var(--mono);white-space:nowrap}.ptab .cs{display:flex;gap:5px;flex-wrap:wrap}.ptab .cs .chip{min-height:22px;padding:1px 8px;font-size:11.5px}.pgrp td{padding:16px 10px 6px!important;border:0!important;font-size:12px;text-transform:uppercase;letter-spacing:.1em;color:var(--dim);font-weight:800;background:none!important}@media(max-width:759px){.ptab thead{display:none}.ptab,.ptab tbody,.ptab tr,.ptab td{display:block}.ptab tr.r{display:grid;grid-template-columns:70px 1fr auto;gap:2px 8px;padding:11px 8px;border-top:1px solid var(--ln);align-items:center}.ptab tr.r td{border:0;padding:0;background:none!important}.ptab td.u{grid-column:2}.ptab td.cs2{grid-column:2/4;grid-row:2}.ptab td.st{grid-column:3;grid-row:1}.ptab tr.sel{box-shadow:inset 3px 0 0 var(--lime);background:var(--s2)}}.dcard h3{font-size:30px;letter-spacing:-.04em}.dcard .eyb{display:flex;gap:8px;align-items:center;flex-wrap:wrap;margin-bottom:8px}.dcard dl{margin:14px 0 0}.dcard .cs{display:flex;gap:6px;flex-wrap:wrap;margin-top:12px}.dcard .own{display:flex;gap:12px;align-items:center;margin-top:14px;padding:12px;border-radius:16px;background:var(--s2);border:1px solid var(--ln)}.dcard .own .bdg{flex:none}.dcard .note{margin-top:10px}.dcard .empty{padding:22px 10px;text-align:center;color:var(--dim)}.wl{display:flex;flex-direction:column;gap:10px;margin-top:12px}.wi{display:flex;gap:11px;align-items:flex-start;padding:12px;border-radius:16px;border:1px solid var(--ln);background:var(--s2);text-align:left;width:100%}.wi svg{margin-top:1px}.wi b{display:block;font-weight:800}.wi span{font-size:13px;color:var(--dim);display:block}.wi.bad{border-color:color-mix(in srgb,var(--bad) 55%,var(--ln));background:color-mix(in srgb,var(--bad) 10%,transparent)}.wi.bad svg{color:var(--bad)}.wi.warn svg{color:var(--warn)}.wi.info svg{color:var(--info)}.psh{display:none}@media(max-width:999px){.pside .dcard{position:fixed;left:10px;right:10px;bottom:calc(84px + env(safe-area-inset-bottom));z-index:35;max-height:56dvh;overflow:auto;box-shadow:0 -10px 44px -10px rgba(0,0,0,.65);display:none}.pside .dcard.on{display:block;animation:up .35s var(--e)}.dcard .x{position:absolute;right:10px;top:10px}}@media(min-width:1000px){.dcard .x{display:none}}.qd{display:block}.qh{display:flex;align-items:center;gap:10px;flex-wrap:wrap;margin:20px 2px 10px;font-size:12px;text-transform:uppercase;letter-spacing:.1em;color:var(--dim);font-weight:800}.qh:first-child{margin-top:4px}.qh b{color:var(--tx);font-weight:900}.qh .chip{min-height:22px;padding:1px 9px;font-size:11.5px;letter-spacing:0}.qh small{font-size:12px;text-transform:none;letter-spacing:0;font-weight:600}.qh .btn{min-height:34px;letter-spacing:0;text-transform:none}.qh.fn{text-transform:none;letter-spacing:0;font-size:15px}.qh.fn .bdg{width:30px;height:30px;flex:none}.qg{display:grid;gap:8px;grid-template-columns:repeat(auto-fill,minmax(116px,1fr))}@media(max-width:519px){.qg{grid-template-columns:repeat(2,minmax(0,1fr))}}@media(min-width:520px) and (max-width:759px){.qg{grid-template-columns:repeat(3,minmax(0,1fr))}}.qm{position:relative;display:flex;flex-direction:column;align-items:flex-start;gap:4px;min-height:94px;padding:15px 11px 10px 12px;border-radius:14px;border:1.5px solid var(--ln);background:var(--s2);text-align:left;color:var(--tx);overflow:hidden;transition:border-color .2s,transform .2s,background .2s;font-family:inherit}.qm:before{content:\"\";position:absolute;left:0;right:0;top:0;height:5px;background:var(--ln)}.qm .g{display:flex;align-items:baseline;gap:4px;width:100%;font:900 23px/1 var(--mono);letter-spacing:-.05em}.qm .g small{font:800 9.5px var(--ui);letter-spacing:.08em;color:var(--dim)}.qm .g small.pd{margin-left:2px;letter-spacing:0}.qm .led{width:9px;height:9px;margin-left:auto;align-self:center;border-radius:50%;border:2px solid var(--ln);flex:none}.qm .nm{font-weight:800;font-size:13px;line-height:1.2;max-width:100%;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.qm .bg{display:flex;flex-wrap:wrap;gap:4px;margin-top:auto;padding-top:5px;min-height:24px}.qm .bg b{font:800 9.5px/1 var(--ui);letter-spacing:.03em;padding:3px 6px;border-radius:6px;background:var(--bg);border:1px solid var(--ln);color:var(--dim)}.qm .bg b.in{color:var(--info);border-color:color-mix(in srgb,var(--info) 45%,var(--ln))}.qm .bg b.w{color:var(--warn);border-color:color-mix(in srgb,var(--warn) 45%,var(--ln))}.qm:hover{border-color:var(--acbd);transform:translateY(-2px)}.qm:focus-visible{outline:2px solid var(--info);outline-offset:2px}.qm.used{border-color:color-mix(in srgb,var(--lime) 42%,var(--ln));background:radial-gradient(120% 140% at 0 0,var(--act),transparent 70%),var(--s2)}.qm.used:before{background:var(--lime)}.qm.used .led{background:var(--lime);border-color:var(--lime);box-shadow:0 0 9px var(--glow)}.qm.free:before{background:color-mix(in srgb,var(--lime) 38%,transparent)}.qm.free .led{border-color:var(--lime)}.qm.free .nm{color:var(--dim)}.qm.ino:before{background:var(--info)}.qm.ino .led{border-color:var(--info)}.qm.ino .nm{color:var(--dim)}.qm.used.ino .nm{color:var(--tx)}.qm.rsv{opacity:.62;background:transparent;border-style:dashed}.qm.rsv:before{background:repeating-linear-gradient(90deg,var(--ln) 0 6px,transparent 6px 10px)}.qm.rsv .nm{color:var(--dim);font-weight:700}.qm.cf{border-color:var(--bad);background:color-mix(in srgb,var(--bad) 10%,var(--s2))}.qm.cf:before{background:var(--bad)}.qm.cf .led{background:var(--bad);border-color:var(--bad);box-shadow:0 0 9px rgba(255,85,85,.7)}.qm.rm{border-style:dashed}.qm.rm .nm{text-decoration:line-through}.qm.wn .led{box-shadow:0 0 0 2px var(--s2),0 0 0 4px var(--warn)}.qm.sel{outline:2.5px solid var(--lime);outline-offset:2px}.qm.pick[aria-pressed=true]{background:var(--lime);border-color:var(--lime);color:var(--ink)}.qm.pick[aria-pressed=true]:before{background:var(--ink)}.qm.pick[aria-pressed=true] .g small,.qm.pick[aria-pressed=true] .nm{color:var(--ink)}.qm.pick[aria-pressed=true] .led{background:var(--ink);border-color:var(--ink);box-shadow:none}.qm.pick[aria-pressed=true] .bg b{background:rgba(0,0,0,.12);border-color:rgba(0,0,0,.25);color:var(--ink)}.qm.no{opacity:.55;cursor:not-allowed;background:transparent;border-style:dashed}.qm.no:hover{transform:none;border-color:var(--ln)}.qm.no .nm{white-space:normal;font-size:12px;font-weight:600;color:var(--dim)}.qm.wn.pick:not([aria-pressed=true]) .nm{color:var(--warn)}@media(min-width:760px){.slots{grid-template-columns:1fr 1fr}.slots{display:grid}}.wc{padding-bottom:36px}.seg.s2{margin:0 0 14px}.seg.s2 button{min-height:34px;padding:0 13px;font-size:13.5px}.idc .hd{align-items:center}.idc .bdg{flex:none}@media(max-width:519px){.idc .hd{flex-wrap:wrap}.idc .hd .sp{flex:1 1 calc(100% - 60px);min-width:0}.idc .hd>.chip{order:3;flex:none;margin-left:56px}}";
  document.head.appendChild(s);
})();
(function () {
  const S = { data: null, view: "map", group: "state", filter: "all", sel: null, showRsv: false, err: "" };
  const FLAG_TXT = {
    strap: ["warn", "Pino de arranque", "Define o modo de arranque: um botão ou relé que o puxe nesse instante pode impedir o equipamento de arrancar."],
    flash: ["bad", "Ligado à flash", "Usar este pino pode bloquear o equipamento."],
    uart: ["warn", "Consola série", "É a consola do arranque: pode mexer durante o arranque e com o registo ligado."],
    usb: ["warn", "USB nativo", "Usá-lo desliga o USB nativo (gravação e consola por cabo)."],
    jtag: ["info", "JTAG", "Também serve o JTAG; sem efeito no uso normal."],
  };
  const ROLE_TXT = { input: "entrada", output: "saída", sensor: "sensor", strip: "fita LED", boiler: "caldeira" };
  const has = (o, f) => (o.flags || []).indexOf(f) >= 0;
  const cap = (o, p) => (o.caps || []).find((c) => c.indexOf(p) === 0);
  function fallback() {
    // An older firmware without /api/pins: the lists /config has always sent.
    const ins = config.inputOnlyPins || [];
    const pins = (config.usablePins || []).concat(ins.filter((p) => (config.usablePins || []).indexOf(p) < 0))
      .sort((a, b) => a - b).map((g) => ({ g: g, io: ins.indexOf(g) >= 0 ? "in" : "io", caps: [], flags: [] }));
    const used = [];
    (config.features || []).forEach((f) => {
      (f.inputs || []).forEach((g) => { if (g != null) used.push({ g: g, by: f.id, name: f.name, role: "input" }); });
      (f.outputs || []).forEach((g) => { if (g != null) used.push({ g: g, by: f.id, name: f.name, role: "output" }); });
    });
    return { pins: pins, pad: {}, used: used, i2c: null, partial: true };
  }
  function model() {
    const d = S.data, i2c = d.i2c ? [d.i2c.sda, d.i2c.scl] : [];
    return d.pins.map((p) => {
      const uses = d.used.filter((u) => u.g === p.g);
      const owners = uses.map((u) => u.by).filter((b, k, a) => a.indexOf(b) === k);
      const o = Object.assign({}, p, { uses: uses, pad: d.pad && d.pad[p.g], ino: p.io === "in" });
      o.cf = owners.length > 1 && i2c.indexOf(p.g) < 0;
      o.rsv = has(p, "flash");
      o.u = uses[0] || null;
      o.wn = has(p, "strap") || has(p, "uart") || has(p, "usb") || has(p, "flash");
      return o;
    });
  }
  function ownerName(u) {
    if (!u) return "";
    const f = (config.features || []).find((x) => x.id === u.by);
    return u.name || (f && f.name) || (u.role === "strip" ? "Fita LED" : u.role === "boiler" ? "Caldeira" : u.by || "");
  }
  function warns(o) {
    const w = [];
    if (o.cf) w.push({ lv: "bad", t: "Conflito", d: "Usado ao mesmo tempo por " + o.uses.map((u) => "«" + ownerName(u) + "»").filter((x, k, a) => a.indexOf(x) === k).join(" e ") + ". Muda um deles em Funções." });
    (o.flags || []).forEach((f) => { if (FLAG_TXT[f]) w.push({ lv: FLAG_TXT[f][0], t: FLAG_TXT[f][1], d: FLAG_TXT[f][2] }); });
    if (o.ino) w.push({ lv: "info", t: "Só entrada", d: "Serve botões e sensores, nunca relés." });
    if (cap(o, "adc2")) w.push({ lv: "info", t: "ADC2", d: "Sem leitura analógica com o Wi-Fi ligado." });
    return w;
  }
  function chips(o) {
    const a = [[o.ino ? "Só entrada" : "Entrada/saída", o.ino ? "in" : ""]];
    if (cap(o, "pwm")) a.push(["PWM", ""]);
    const adc = cap(o, "adc1") || cap(o, "adc2");
    if (adc) a.push([adc.replace(/^adc(\d):(\d+)/, (m, u, ch) => "ADC" + u + " · canal " + ch), adc.indexOf("adc2") === 0 ? "w" : ""]);
    const t = cap(o, "touch"); if (t) a.push(["Touch " + t.slice(5), ""]);
    const dac = cap(o, "dac"); if (dac) a.push(["DAC " + dac.slice(3), ""]);
    if (has(o, "flash")) a.push(["Flash", "w"]);
    if (has(o, "strap")) a.push(["Arranque", "w"]);
    if (has(o, "uart")) a.push(["UART", "w"]);
    if (has(o, "usb")) a.push(["USB", "w"]);
    return a;
  }
  const chipc = (c) => '<span class="chip' + (c[1] === "w" ? " warn" : c[1] === "in" ? " ac2" : "") + '">' + esc(c[0]) + "</span>";
  function badges(o) {
    const a = [];
    if (o.ino) a.push(["IN", "in"]);
    if (cap(o, "pwm")) a.push(["PWM", ""]);
    if (cap(o, "adc2")) a.push(["ADC2", ""]); else if (cap(o, "adc1")) a.push(["ADC", ""]);
    if (cap(o, "touch")) a.push(["Touch", ""]);
    if (has(o, "flash")) a.push(["Flash", "w"]); else if (has(o, "strap")) a.push(["Boot", "w"]); else if (has(o, "uart") || has(o, "usb")) a.push(["UART", "w"]);
    return a.slice(0, 4);
  }
  function label(o) { return o.cf ? "Conflito" : o.u ? ownerName(o.u) : o.rsv ? "Flash: evitar" : o.ino ? "Só entrada" : "Livre"; }
  function match(o, f) {
    if (f === "all") return true;
    if (f === "free") return !o.u && !o.rsv;
    if (f === "used") return !!o.u;
    if (f === "adc") return !!(cap(o, "adc1") || cap(o, "adc2"));
    if (f === "touch") return !!cap(o, "touch");
    if (f === "pwm") return !!cap(o, "pwm");
    if (f === "ino") return o.ino;
    if (f === "warn") return o.cf || ((o.u || o.cf) && o.wn);
    return true;
  }
  function stateChip(o) {
    return o.cf ? '<span class="chip bad"><i class="dot"></i>Em conflito</span>' : o.u ? '<span class="chip ok"><i class="dot"></i>Em uso</span>' :
      o.rsv ? '<span class="chip">Reservado</span>' : o.ino ? '<span class="chip" style="color:var(--info)"><i class="dot"></i>Livre · só entrada</span>' : '<span class="chip ok"><i class="dot"></i>Livre</span>';
  }
  function qm(o, role) {
    const st = o.cf ? "cf" : o.u ? "used" : o.rsv ? "rsv" : o.ino ? "ino" : "free", nm = role || label(o);
    return '<button type="button" class="qm ' + st + (o.wn ? " wn" : "") + (S.sel === o.g ? " sel" : "") + '" data-g="' + o.g + '" aria-label="GPIO' + o.g + ", " + esc(nm) + '">' +
      '<span class="g"><small>GPIO</small>' + o.g + (o.pad ? '<small class="pd">' + esc(o.pad) + "</small>" : "") + '<i class="led"></i></span><span class="nm">' + esc(nm) +
      '</span><span class="bg">' + badges(o).map((c) => "<b" + (c[1] ? ' class="' + c[1] + '"' : "") + ">" + c[0] + "</b>").join("") + "</span></button>";
  }
  const qh = (t, n, s, x) => '<div class="qh"><b>' + t + '</b><span class="chip">' + n + "</span>" + (s ? "<small>" + s + "</small>" : "") + '<span class="sp"></span>' + (x || "") + "</div>";
  const qg = (a, f) => '<div class="qg">' + a.map(f || ((o) => qm(o))).join("") + "</div>";
  function quadro(a) {
    const m = (o) => match(o, S.filter), all = S.filter === "all";
    const used = a.filter((o) => o.u && m(o)), fr = a.filter((o) => !o.u && !o.rsv && !o.ino && m(o)),
      ino = a.filter((o) => !o.u && !o.rsv && o.ino && m(o)), rs = a.filter((o) => !o.u && o.rsv && m(o));
    let h = "";
    if (S.group === "func") {
      const byF = {};
      a.forEach((o) => o.uses.forEach((u) => { if (!m(o)) return; (byF[u.by] = byF[u.by] || { u: u, ps: [] }).ps.push([o, ROLE_TXT[u.role] || u.role]); }));
      Object.keys(byF).forEach((k) => {
        const x = byF[k];
        h += '<div class="qh fn"><span class="bdg on">' + ic("i-grid") + "</span><b>" + esc(ownerName(x.u)) + '</b><span class="chip">' + x.ps.length + (x.ps.length > 1 ? " pinos" : " pino") + '</span><span class="sp"></span></div>' +
          qg(x.ps, (p) => qm(p[0], p[1]));
      });
    } else if (used.length) h += qh("Em uso", used.length, "ligados a uma função") + qg(used);
    if (all || fr.length) h += qh("Livres", fr.length, "entrada e saída") + (fr.length ? qg(fr) : '<div class="note">' + ic("i-alert") + "<span>" + (ino.length ? "Sem pinos livres para saídas (relés). Os que sobram são só de entrada." : "Não há pinos livres nesta placa.") + "</span></div>");
    if (ino.length) h += qh("Só entrada", ino.length, "botões e sensores, nunca relés") + qg(ino);
    if (rs.length) h += qh("Reservados / evitar", rs.length, "flash", all ? '<button type="button" class="btn s g keep" data-prsv>' + (S.showRsv ? "Esconder" : "Mostrar") + "</button>" : "") + (!all || S.showRsv ? qg(rs) : "");
    return h || '<div class="empty">Nenhum pino neste filtro.</div>';
  }
  function list(a) {
    const groups = [["Em uso", a.filter((o) => o.u && match(o, S.filter))], ["Livres", a.filter((o) => !o.u && !o.rsv && match(o, S.filter))], ["Reservados", a.filter((o) => !o.u && o.rsv && match(o, S.filter))]];
    let h = '<table class="ptab"><thead><tr><th>Pino</th><th>Estado</th><th>Usado por</th><th>Capacidades</th></tr></thead><tbody>';
    groups.forEach((x) => {
      if (!x[1].length) return;
      h += '<tr class="pgrp"><td colspan="4">' + x[0] + " · " + x[1].length + "</td></tr>";
      x[1].forEach((o) => {
        h += '<tr class="r' + (S.sel === o.g ? " sel" : "") + '" data-g="' + o.g + '" tabindex="0"><td class="g">GPIO' + o.g + '</td><td class="st">' + stateChip(o) + '</td><td class="u">' +
          (o.u ? "<b>" + esc(ownerName(o.u)) + '</b> <span class="dim">· ' + esc(ROLE_TXT[o.u.role] || o.u.role) + "</span>" : '<span class="dim">' + esc(label(o).toLowerCase()) + "</span>") +
          (o.wn || o.cf ? ' <span style="color:var(--' + (o.cf ? "bad" : "warn") + ')">' + ic("i-alert").replace('class="i"', 'class="i" style="width:15px;height:15px;vertical-align:-3px"') + "</span>" : "") +
          '</td><td class="cs2"><div class="cs">' + chips(o).filter((c) => c[0] !== "Entrada/saída").slice(0, 4).map(chipc).join("") + "</div></td></tr>";
      });
    });
    return h + "</tbody></table>";
  }
  /* What a free pin offers. Where the firmware has nothing to add (fixedBuild(): the
     HAN reader), the only use is moving the meter's own pins, so the way in is the
     meter's editor, not a new function on this pin. */
  function freeAction(o) {
    if (o.u || o.rsv) return "";
    if (!fixedBuild())
      return '<div class="btns"><button class="btn p keep" type="button" data-puse="' + o.g + '">' + ic("i-plus") + "Usar este pino</button></div>";
    const han = (config.features || []).find((f) => /^HAN_MODBUS/.test(f.driver));
    return '<p class="dim" style="margin-top:12px">Livre. Nesta placa só se mudam os pinos do contador HAN.</p>' +
      (han ? '<div class="btns"><button class="btn p keep" type="button" data-popen="' + esc(han.id) + '">' + ic("i-pin") + "Mudar os pinos do contador HAN</button></div>" : "");
  }
  function detail(a) {
    const o = a.find((x) => x.g === S.sel);
    if (!o) return '<div class="empty">' + ic("i-pin").replace('class="i"', 'class="i" style="width:34px;height:34px;opacity:.6"') +
      '<p style="margin-top:10px"><b style="color:var(--tx)">Escolhe um pino</b><br>Toca num pino do quadro para veres o que faz, o que o usa e se tem avisos.</p></div>';
    const w = warns(o);
    return '<button class="btn s g keep x" type="button" data-pclose aria-label="Fechar">' + ic("i-x") + '</button><div class="eyb">' + stateChip(o) + "</div><h3>GPIO" + o.g +
      (o.pad ? ' <span class="dim" style="font-size:16px;font-weight:700">' + esc(o.pad) + "</span>" : "") + "</h3>" +
      o.uses.map((u) => '<div class="own"><span class="bdg on">' + ic("i-grid") + '</span><div style="flex:1;min-width:0"><b>' + esc(ownerName(u)) + '</b><div class="dim" style="font-size:13px">' +
        esc(ROLE_TXT[u.role] || u.role) + "</div></div>" + ((config.features || []).some((f) => f.id === u.by) ? '<button class="btn s keep" type="button" data-popen="' + esc(u.by) + '">Abrir</button>' : "") + "</div>").join("") +
      '<div class="cs">' + chips(o).map(chipc).join("") + "</div>" +
      (w.length ? '<div class="wl">' + w.map((x) => '<div class="wi ' + x.lv + '">' + ic(x.lv === "info" ? "i-info" : "i-alert") + "<div><b>" + esc(x.t) + "</b><span>" + esc(x.d) + "</span></div></div>").join("") + "</div>" : "") +
      freeAction(o);
  }
  function paint(root) {
    if (!S.data) return;
    const a = model(), offered = a, used = a.filter((o) => o.u), free = a.filter((o) => !o.u && !o.rsv), cf = a.filter((o) => o.cf);
    const warnList = [];
    a.forEach((o) => { if (o.u || o.cf) warns(o).forEach((w) => { if (w.lv !== "info") warnList.push([o, w]); }); });
    const fs = [["all", "Todos"], ["free", "Livres"], ["used", "Em uso"], ["adc", "ADC"], ["touch", "Touch"], ["pwm", "PWM"], ["ino", "Só entrada"], ["warn", "Avisos"]];
    root.innerHTML = '<div class="ph"><div class="sp"><h1 id="h-pins">Pinos</h1><p class="dim">O que está ligado a cada pino desta placa — e o que ainda está livre.' + (fixedBuild() ? " Aqui só podes mudar os pinos do contador HAN." : "") + '</p></div>' +
      '<div class="seg" role="group" aria-label="Vista"><button type="button" data-pv="map" aria-pressed="' + (S.view === "map") + '">Quadro</button><button type="button" data-pv="list" aria-pressed="' + (S.view === "list") + '">Lista</button></div></div>' +
      '<div class="stat"><span class="chip"><b>' + offered.length + "</b> " + (offered.length === 1 ? "pino oferecido" : "pinos oferecidos") + '</span><span class="chip ok"><b>' + used.length + '</b> em uso</span><span class="chip"><b>' + free.length + "</b> livres</span>" +
      (warnList.length ? '<span class="chip warn"><b>' + warnList.length + "</b> com aviso</span>" : "") + (cf.length ? '<span class="chip bad"><b>' + cf.length + "</b> em conflito</span>" : "") + "</div>" +
      (S.data.partial ? '<div class="note">' + ic("i-info") + "<span>Este firmware não descreve as capacidades de cada pino; mostra-se só o que está livre e em uso.</span></div>" : "") +
      '<div class="pg"><div><div class="card pcard"><div class="bsel"><span class="mono" style="color:var(--tx);font-weight:800">' + esc(S.data.mcu || config.mcu || "") + '</span><span class="sp"></span></div>' +
      '<div class="fchips" role="group" aria-label="Filtrar pinos">' + fs.map((f) => { const n = a.filter((o) => match(o, f[0])).length; return f[0] !== "all" && !n && f[0] !== "warn" ? "" : '<button type="button" aria-pressed="' + (S.filter === f[0]) + '" data-pf="' + f[0] + '">' + f[1] + " " + n + "</button>"; }).join("") + "</div>" +
      (S.view === "map" ? '<div class="seg s2" role="group" aria-label="Agrupar"><button type="button" data-pg="state" aria-pressed="' + (S.group === "state") + '">Por estado</button><button type="button" data-pg="func" aria-pressed="' + (S.group === "func") + '">Por função</button></div>' +
        '<div class="qd">' + quadro(a) + "</div>" +
        '<div class="leg"><span><i class="u"></i>Em uso</span><span><i></i>Livre</span><span><i class="n"></i>Só entrada</span><span><i class="r"></i>Reservado</span><span><i class="w"></i>Aviso</span><span><i class="x"></i>Conflito</span></div>'
        : list(a)) + "</div>" +
      '<div class="card"><div class="hd"><h3 class="sp">Avisos</h3><span class="chip ' + (warnList.length ? "warn" : "ok") + '">' + (warnList.length || "Sem avisos") + "</span></div>" +
      (warnList.length ? '<div class="wl">' + warnList.map((x) => '<button type="button" class="wi ' + x[1].lv + '" data-g="' + x[0].g + '">' + ic("i-alert") + "<div><b>GPIO" + x[0].g + " · " + esc(x[1].t) + "</b><span>" +
        (x[0].u && x[1].t !== "Conflito" ? "«" + esc(ownerName(x[0].u)) + "» · " : "") + esc(x[1].d) + "</span></div></button>").join("") + "</div>" : '<p class="dim" style="margin-top:8px">Nenhum pino em uso pede cuidado.</p>') + "</div></div>" +
      '<aside class="pside"><div class="card dcard' + (S.sel != null ? " on" : "") + '" id="pdet" aria-live="polite">' + detail(a) + "</div></aside></div>";
  }
  let root = null;
  async function render(el) {
    root = el;
    if (!S.data) el.innerHTML = '<div class="ph"><div class="sp"><h1>Pinos</h1></div></div><div class="card skel" style="height:320px"></div>';
    try {
      const d = await api("/api/pins");
      S.data = d && Array.isArray(d.pins) ? Object.assign({ pad: {}, used: [] }, d) : fallback();
    } catch (e) {
      S.data = fallback();
    }
    paint(el);
  }
  document.addEventListener("click", (ev) => {
    const t = ev.target;
    if (!root || !(t instanceof Element) || !root.contains(t)) return;
    let x;
    if ((x = t.closest("[data-pf]"))) S.filter = x.dataset.pf;
    else if ((x = t.closest("[data-pv]"))) S.view = x.dataset.pv;
    else if ((x = t.closest("[data-pg]"))) S.group = x.dataset.pg;
    else if (t.closest("[data-prsv]")) S.showRsv = !S.showRsv;
    else if (t.closest("[data-pclose]")) S.sel = null;
    else if ((x = t.closest("[data-popen]"))) { EIOT.openFeature(x.dataset.popen); return; }
    else if ((x = t.closest("[data-puse]"))) { const g = parseInt(x.dataset.puse, 10); withWizard(() => EIOT.wizard.open({ pin: g })); return; }
    else if ((x = t.closest("[data-g]"))) {
      S.sel = parseInt(x.dataset.g, 10);
      paint(root);
      if (window.innerWidth < 1000) { const d = $("pdet"); if (d) d.scrollIntoView({ behavior: "smooth", block: "nearest" }); }
      return;
    } else return;
    paint(root);
  });
  document.addEventListener("keydown", (ev) => {
    if (ev.key !== "Enter" && ev.key !== " ") return;
    const r = ev.target.closest && ev.target.closest("#pins-root tr.r");
    if (r) { ev.preventDefault(); S.sel = parseInt(r.dataset.g, 10); paint(root); }
  });
  EIOT.pins = { render: render };
})();
