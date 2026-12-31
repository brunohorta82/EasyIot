/* EasyIot web panel v2 — «Ar condicionado» flavor screen (Samsung NASA bus, Midea UART).
   One card per indoor unit, from GET /nasa/state (polled while open); commands go
   to POST /nasa/command {unit, mode | temperature | fan | swing}. An image that also
   speaks Midea answers the same under /midea: that one is shown while it is switched on. */
(function () {
  const MODES = [["auto", "Auto"], ["cool", "Frio"], ["heat", "Calor"], ["dry", "Seco"], ["fan_only", "Ventilar"]];
  const FANS = [["auto", "Auto"], ["low", "Baixa"], ["medium", "Média"], ["high", "Alta"], ["turbo", "Turbo"], ["silent", "Silêncio"]];
  const SWINGS = [["off", "Parada"], ["vertical", "Vertical"], ["horizontal", "Horizontal"], ["both", "As duas"]];
  let base = null; // "/midea" or "/nasa", settled on the first answer
  let el = null, st = null, timer = null, failed = false;
  const wanted = {}; // unit -> {t, timer}: the temperature being chosen

  const css = document.createElement("style");
  css.textContent = ".ac-g{display:grid;grid-template-columns:repeat(auto-fill,minmax(230px,1fr));gap:14px;align-items:start}.ac-g>.card{margin:0}" +
    ".ac-c.on{border-color:var(--acd)}.ac-h{display:flex;justify-content:space-between;align-items:center}.ac-h h3{margin:0}" +
    ".ac-c button{min-height:40px;border:1px solid var(--ln);border-radius:12px;background:var(--s2);color:var(--tx);font-weight:800;font-size:13px}" +
    ".ac-c button[aria-pressed=true]{background:var(--lime);border-color:var(--lime);color:var(--ink)}" +
    ".ac-c .sq{width:46px}.ac-t{font-size:44px;font-weight:900;letter-spacing:-.04em;line-height:1.1;margin-top:8px}.ac-t small{font-size:18px}" +
    ".ac-s{display:flex;align-items:center;justify-content:space-between;margin-top:14px;text-align:center}.ac-s b{font-size:22px;display:block}" +
    ".ac-h{gap:10px}.ac-h h3{min-width:0}.ac-c .ac-n{display:flex;align-items:center;gap:8px;max-width:100%;padding:0;border:0;background:none;font:inherit}" +
    ".ac-n span{overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.ac-n svg{width:16px;height:16px;flex:none;color:var(--dim)}" +
    ".ac-e{flex:1;min-width:0}.ac-eb{display:grid;grid-template-columns:1fr 1fr;gap:6px;margin-top:6px}" +
    ".ac-m{display:flex;flex-wrap:wrap;gap:10px 36px;margin-bottom:14px}.ac-m b{font-size:22px;display:block}" +
    ".ac-b.two{grid-template-columns:1fr 1fr}.ac-r{display:grid;grid-template-columns:repeat(2,1fr);gap:8px;margin-top:14px}.ac-r b{font-size:18px;display:block}.note+.ac-m{margin-top:14px}" +
    ".ac-o{display:flex;align-items:center;justify-content:space-between;gap:14px;margin-top:14px}.ac-o b{display:block}.ac-o button{min-height:40px;min-width:104px;border:1px solid var(--ln);border-radius:12px;background:var(--s2);color:var(--tx);font-weight:800;font-size:13px}" +
    ".ac-o button[aria-pressed=true]{background:var(--lime);border-color:var(--lime);color:var(--ink)}" +
    ".ac-l{font-size:12px;font-weight:800;color:var(--dim);margin:14px 0 6px}.ac-b{display:grid;grid-template-columns:repeat(3,1fr);gap:6px}";
  document.head.appendChild(css);

  let editing = null; // {unit, text}: the name being written
  let asking = null; // the unit somebody asked to remove, waiting for a yes
  const unitName = (c) => esc(c.name || "AC " + (parseInt(c.unit.slice(-2), 16) + 1));
  const title = (c) => editing && editing.unit === c.unit
    ? '<div class="ac-e"><input type="text" id="ac-name" maxlength="20" aria-label="Nome do ar condicionado" value="' + esc(editing.text) + '">' +
      '<div class="ac-eb"><button type="button" data-fa="cancel:' + c.unit + '">Cancelar</button><button type="button" data-fa="save:' + c.unit + '" aria-pressed="true">Guardar</button></div></div>'
    : '<h3><button type="button" class="ac-n" data-fa="edit:' + c.unit + '" aria-label="Mudar o nome de ' + unitName(c) + '"><span>' + unitName(c) + "</span>" + ic("i-edit") + "</button></h3>";
  const deg = (v) => (v == null ? "—" : fxN(v, v % 1 ? 1 : 0));
  const btn = (unit, act, val, label, on) => '<button type="button" data-fa="' + act + ":" + unit + ":" + val + '" aria-pressed="' + Boolean(on) + '">' + label + "</button>";

  function card(c) {
    if (!c.mode) return '<div class="card ac-c"><div class="ac-h">' + title(c) + '</div><p class="dim">Sem notícias desta unidade desde que a placa arrancou.</p>' +
      '<div class="ac-eb">' + (asking === c.unit
        ? '<button type="button" data-fa="keep:' + c.unit + '">Cancelar</button><button type="button" data-fa="forget:' + c.unit + '" aria-pressed="true">Remover mesmo</button>'
        : '<button type="button" data-fa="ask:' + c.unit + '" aria-label="Remover ' + unitName(c) + '">Remover</button>') + "</div></div>";
    const on = c.mode !== "off";
    const target = wanted[c.unit] ? wanted[c.unit].t : c.target;
    const named = (list, v) => (list.find((x) => x[0] === v) || ["", "—"])[1];
    if (!st.control) return '<div class="card ac-c' + (on ? " on" : "") + '"><div class="ac-h">' + title(c) + fxChip(on ? "ok" : "", on ? "Ligado" : "Desligado") + "</div>" +
      '<div class="ac-t">' + (c.current == null ? "—" : fxN(c.current, 1)) + '<small>°C</small></div><div class="dim">' + (c.current == null ? "só mede a divisão quando está ligado" : "na divisão") + "</div>" +
      (on ? '<div class="ac-r">' + [[deg(target) + " °C", "definida"], [named(MODES, c.mode), "modo"], [named(FANS, c.fan), "ventoinha"]].concat(c.swing ? [[named(SWINGS, c.swing), "oscilação"]] : [])
        .map((x) => "<div><b>" + x[0] + '</b><span class="dim">' + x[1] + "</span></div>").join("") + "</div>" : "") + "</div>";
    let h = '<div class="card ac-c' + (on ? " on" : "") + '"><div class="ac-h">' + title(c) +
      '<button type="button" class="sq" data-fa="power:' + c.unit + '" aria-pressed="' + on + '" aria-label="' +
      (on ? "Desligar " : "Ligar ") + unitName(c) + '">' + ic("i-power") + "</button></div>" +
      '<div class="ac-t">' + (c.current == null ? "—" : fxN(c.current, 1)) + "<small>°C</small></div>" +
      '<div class="dim">' + (c.current == null ? "só mede a divisão quando está ligado" : "na divisão" + (c.outdoor == null ? "" : " · " + fxN(c.outdoor, 1) + " °C lá fora") + (on ? "" : " · desligado")) + "</div>" +
      '<div class="ac-s"><button type="button" class="sq" data-fa="temp:' + c.unit + ':-1" aria-label="Descer temperatura">−</button>' +
      "<div><b>" + deg(target) + ' °C</b><span class="dim">definida</span></div>' +
      '<button type="button" class="sq" data-fa="temp:' + c.unit + ':1" aria-label="Subir temperatura">+</button></div>';
    h += '<div class="ac-l">Modo' + (on ? "" : " · escolher um liga") + '</div><div class="ac-b">' + MODES.map((m) => btn(c.unit, "mode", m[0], m[1], c.mode === m[0])).join("") + "</div>";
    if (on) h += '<div class="ac-l">Ventoinha</div><div class="ac-b">' + FANS.filter((f) => st.fans ? st.fans.includes(f[0]) : f[0] !== "silent").map((f) => btn(c.unit, "fan", f[0], f[1], c.fan === f[0])).join("") + "</div>" + (!c.swing ? "" :
      '<div class="ac-l">Oscilação</div><div class="ac-b two">' + SWINGS.map((s) => btn(c.unit, "swing", s[0], s[1], c.swing === s[0])).join("") + "</div>");
    return h + "</div>";
  }

  // The outdoor unit meters the whole system: there is no figure per indoor unit.
  // Older units give amperes only: the watts are worked out here, for a 230 V mains.
  function meter(o) {
    if (!o) return "";
    const v = (n, u, l) => "<div><b>" + n + " " + u + '</b><span class="dim">' + l + "</span></div>";
    return '<div class="card ac-m">' + (o.power == null ? "" : v(fxN0(o.power), "W", "consumo agora, os " + st.climate.length + " juntos")) +
      (o.current == null ? "" : !o.current ? "<div><b>Compressor parado</b><span class=\"dim\">a unidade exterior está em espera</span></div>"
        : v("≈ " + fxN0(Math.round(o.current * 23) * 10), "W", "estimativa · " + fxN(o.current, 1) + " A a 230 V")) +
      (!o.sinceOn ? "" : v(fxN(o.sinceOn, 1), "kWh", "desde que foi ligado")) +
      (o.energy == null ? "" : v(fxN(o.energy / 1000, 1), "kWh", "total acumulado")) + "</div>";
  }

  function render() {
    if (!el) return;
    const units = ((st && st.climate) || []).slice().sort((a, b) => a.unit.localeCompare(b.unit));
    const chip = failed ? fxChip("bad", "Sem resposta") : !st ? fxChip("", "A ler…") : null;
    let h = fxHead("Ar condicionado", ((st && st.brand) || "Samsung") + (units.length ? " · " + units.length + (units.length === 1 ? " interior" : " interiores") : ""), chip);
    if (st && !st.listening) h += fxNote("warn", "A escuta está parada", esc(st.reason || ""));
    else if (st && base === "/midea" && !st.control) h += fxNote("info", "Só leitura", "Os comandos estão desligados neste equipamento.");
    if (st && st.listening && st.online === false && units.length) h += fxNote("warn", "O aparelho deixou de responder", "Os valores são os últimos que deu.");
    if (st && !units.length) h += '<div class="card"><p class="dim">' + (base === "/midea"
      ? "À espera da resposta do aparelho. Se demorar, troca o RX com o TX." : "À espera das unidades no barramento (F1/F2).") + "</p></div>";
    const old = st && st.control && st.old && st.old.control;
    if (old && old.error) h += fxNote("warn", "A unidade exterior está com um erro", "Código " + old.error.toString(16) + ". A placa não envia comandos enquanto ele durar.");
    else if (old && old.locked) h += fxNote("warn", "A unidade exterior não respondeu", "A placa volta a poder tentar dentro de 5 minutos.");
    else if (old && old.waiting && old.asleep) h += fxNote("info", "A acordar o ar condicionado", "Depois de uns minutos desligado, ele adormece. Pode demorar até um minuto.");
    else if (old && old.waiting) h += fxNote("info", "A enviar o comando", "O primeiro pode demorar até meio minuto.");
    // Where the unit can be told not to beep on each command, the choice is here.
    const beep = st && typeof st.beep === "boolean" && units.length
      ? '<div class="card ac-o"><div><b>Apito do aparelho</b><span class="dim">O aparelho apita sempre que recebe um comando daqui, da app ou do Home Assistant.</span></div>' +
        '<button type="button" data-fa="beep" role="switch" aria-checked="' + st.beep + '" aria-pressed="' + st.beep + '" aria-label="Apito do aparelho">' + (st.beep ? "Ligado" : "Desligado") + "</button></div>" : "";
    el.innerHTML = h + meter(st && st.outdoor) + '<div class="ac-g">' + units.map(card).join("") + "</div>" + beep;
  }

  // Which of the two this board is using; an image without Midea has no /midea.
  function state() {
    if (base) return api(base + "/state");
    // Only a 404 means "no Midea here": a request that failed is asked again, or one
    // slow answer would leave a Midea board on the Samsung screen.
    return api("/midea/state").catch((e) => { if (e && e.status === 404) return null; throw e; })
      .then((d) => { if (d && d.enabled) { base = "/midea"; return d; } base = "/nasa"; return api("/nasa/state"); });
  }

  function poll(delay) {
    clearTimeout(timer);
    timer = setTimeout(() => {
      if (!el) return;
      state().then((d) => { st = d; failed = false; }).catch(() => { failed = true; })
        .then(() => { if (!fxBusy()) render(); poll(3000); });
    }, delay);
  }

  function saveName(c) {
    const text = editing.text.trim();
    api(base + "/config", { method: "POST", body: JSON.stringify({ name: { unit: c.unit, text } }) })
      .then(() => { editing = null; delete c.name; if (text) c.name = text; render(); toast("Nome guardado", "ok"); })
      .catch(() => toast("Não foi possível guardar o nome", "err"))
      .then(() => poll(1200));
  }

  function forget(c) {
    api("/nasa/config", { method: "POST", body: JSON.stringify({ forget: c.unit }) })
      .then(() => { asking = null; st.climate = st.climate.filter((x) => x.unit !== c.unit); render(); toast("Unidade removida", "ok"); })
      .catch(() => toast("Não foi possível remover a unidade", "err"))
      .then(() => poll(1200));
  }

  function send(body) {
    return api(base + "/command", { method: "POST", body: JSON.stringify(body) })
      .catch(() => toast("O comando não foi aceite", "err"))
      .then(() => poll(1200));
  }

  EIOT.registerFlavor("ac", {
    mount(root) {
      el = root;
      root.onkeydown = (ev) => {
        if (!editing || ev.target.id !== "ac-name") return;
        const c = st.climate.find((x) => x.unit === editing.unit);
        if (ev.key === "Enter") saveName(c);
        else if (ev.key === "Escape") { editing = null; render(); }
      };
      base = null; render(); poll(0);
    },
    unmount() { el = null; editing = null; asking = null; clearTimeout(timer); },
    input(t) { if (editing && t.id === "ac-name") editing.text = t.value; },
    act(k, p) {
      if (k === "beep") {
        if (!st) return;
        const on = !st.beep;
        api(base + "/config", { method: "POST", body: JSON.stringify({ beep: on }) })
          .then(() => { st.beep = on; render(); toast(on ? "O aparelho volta a apitar" : "O aparelho deixa de apitar", "ok"); })
          .catch(() => toast("Não foi possível guardar", "err"))
          .then(() => poll(1200));
        return;
      }
      const c = st && st.climate.find((x) => x.unit === p[1]);
      if (!c) return;
      if (k === "edit") {
        editing = { unit: c.unit, text: c.name || "" };
        render();
        $("ac-name").focus();
        $("ac-name").select();
        return;
      }
      if (k === "cancel") { editing = null; render(); return; }
      if (k === "save") { saveName(c); return; }
      if (k === "ask") { asking = c.unit; render(); return; }
      if (k === "keep") { asking = null; render(); return; }
      if (k === "forget") { forget(c); return; }
      if (!st.control) return;
      if (k === "power") send({ unit: c.unit, mode: c.mode === "off" ? c.last || "auto" : "off" });
      else if (k === "mode") send({ unit: c.unit, mode: p[2] });
      else if (k === "fan") send({ unit: c.unit, fan: p[2] });
      else if (k === "swing") send({ unit: c.unit, swing: p[2] });
      else if (k === "temp") {
        // Several taps make one command.
        const w = wanted[c.unit] || (wanted[c.unit] = { t: c.target == null ? 21 : Math.round(c.target) });
        w.t = fxClamp(w.t + Number(p[2]), st.min || 16, st.max || 30);
        clearTimeout(w.timer);
        w.timer = setTimeout(() => send({ unit: c.unit, temperature: w.t }).then(() => setTimeout(() => { delete wanted[c.unit]; }, 2500)), 700);
        render();
      }
    },
  });
})();
