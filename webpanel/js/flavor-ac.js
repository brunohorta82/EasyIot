/* EasyIot web panel v2 — «Ar condicionado» flavor screen (Samsung NASA bus).
   One card per indoor unit, from GET /nasa/state (polled while open); commands go
   to POST /nasa/command {unit, mode | temperature | fan}. */
(function () {
  const MODES = [["auto", "Auto"], ["cool", "Frio"], ["heat", "Calor"], ["dry", "Seco"], ["fan_only", "Ventilar"]];
  const FANS = [["auto", "Auto"], ["low", "Baixa"], ["medium", "Média"], ["high", "Alta"], ["turbo", "Turbo"]];
  let el = null, st = null, timer = null, failed = false;
  const wanted = {}; // unit -> {t, timer}: the temperature being chosen

  const css = document.createElement("style");
  css.textContent = ".ac-g{display:grid;grid-template-columns:repeat(auto-fill,minmax(230px,1fr));gap:14px;align-items:start}.ac-g>.card{margin:0}" +
    ".ac-c.on{border-color:var(--acd)}.ac-h{display:flex;justify-content:space-between;align-items:center}.ac-h h3{margin:0}" +
    ".ac-c button{min-height:40px;border:1px solid var(--ln);border-radius:12px;background:var(--s2);color:var(--tx);font-weight:800;font-size:13px}" +
    ".ac-c button[aria-pressed=true]{background:var(--lime);border-color:var(--lime);color:var(--ink)}" +
    ".ac-c .sq{width:46px}.ac-t{font-size:44px;font-weight:900;letter-spacing:-.04em;line-height:1.1;margin-top:8px}.ac-t small{font-size:18px}" +
    ".ac-s{display:flex;align-items:center;justify-content:space-between;margin-top:14px;text-align:center}.ac-s b{font-size:22px;display:block}" +
    ".ac-l{font-size:12px;font-weight:800;color:var(--dim);margin:14px 0 6px}.ac-b{display:grid;grid-template-columns:repeat(3,1fr);gap:6px}";
  document.head.appendChild(css);

  const unitName = (u) => "AC " + (parseInt(u.slice(-2), 16) + 1);
  const deg = (v) => (v == null ? "—" : fxN(v, v % 1 ? 1 : 0));
  const btn = (unit, act, val, label, on) => '<button type="button" data-fa="' + act + ":" + unit + ":" + val + '" aria-pressed="' + Boolean(on) + '">' + label + "</button>";

  function card(c) {
    if (!c.mode) return '<div class="card ac-c"><div class="ac-h"><h3>' + unitName(c.unit) + '</h3></div><p class="dim">A ler…</p></div>';
    const on = c.mode !== "off";
    const target = wanted[c.unit] ? wanted[c.unit].t : c.target;
    let h = '<div class="card ac-c' + (on ? " on" : "") + '"><div class="ac-h"><h3>' + unitName(c.unit) + "</h3>" +
      '<button type="button" class="sq" data-fa="power:' + c.unit + '" aria-pressed="' + on + '" aria-label="' +
      (on ? "Desligar " : "Ligar ") + unitName(c.unit) + '">' + ic("i-power") + "</button></div>" +
      '<div class="ac-t">' + (c.current == null ? "—" : fxN(c.current, 1)) + "<small>°C</small></div>" +
      '<div class="dim">na divisão' + (on ? "" : " · desligado") + "</div>" +
      '<div class="ac-s"><button type="button" class="sq" data-fa="temp:' + c.unit + ':-1" aria-label="Descer temperatura">−</button>' +
      "<div><b>" + deg(target) + ' °C</b><span class="dim">pedidos</span></div>' +
      '<button type="button" class="sq" data-fa="temp:' + c.unit + ':1" aria-label="Subir temperatura">+</button></div>';
    if (on) h += '<div class="ac-l">Modo</div><div class="ac-b">' + MODES.map((m) => btn(c.unit, "mode", m[0], m[1], c.mode === m[0])).join("") + "</div>" +
      '<div class="ac-l">Ventoinha</div><div class="ac-b">' + FANS.map((f) => btn(c.unit, "fan", f[0], f[1], c.fan === f[0])).join("") + "</div>";
    return h + "</div>";
  }

  function render() {
    if (!el) return;
    const units = ((st && st.climate) || []).slice().sort((a, b) => a.unit.localeCompare(b.unit));
    const chip = failed ? fxChip("bad", "Sem resposta") : !st ? fxChip("", "A ler…") : null;
    let h = fxHead("Ar condicionado", "Samsung" + (units.length ? " · " + units.length + (units.length === 1 ? " interior" : " interiores") : ""), chip);
    if (st && !st.listening) h += fxNote("warn", "A escuta está parada", esc(st.reason || ""));
    else if (st && !st.control) h += fxNote("info", "Só leitura", "Os comandos estão desligados neste equipamento.");
    if (st && !units.length) h += '<div class="card"><p class="dim">À espera das unidades no barramento (F1/F2).</p></div>';
    el.innerHTML = h + '<div class="ac-g">' + units.map(card).join("") + "</div>";
  }

  function poll(delay) {
    clearTimeout(timer);
    timer = setTimeout(() => {
      if (!el) return;
      api("/nasa/state").then((d) => { st = d; failed = false; }).catch(() => { failed = true; })
        .then(() => { if (!fxBusy()) render(); poll(3000); });
    }, delay);
  }

  function send(body) {
    return api("/nasa/command", { method: "POST", body: JSON.stringify(body) })
      .catch(() => toast("O comando não foi aceite", "err"))
      .then(() => poll(1200));
  }

  EIOT.registerFlavor("ac", {
    mount(root) { el = root; render(); poll(0); },
    unmount() { el = null; clearTimeout(timer); },
    act(k, p) {
      const c = st && st.climate.find((x) => x.unit === p[1]);
      if (!c || !st.control) return;
      if (k === "power") send({ unit: c.unit, mode: c.mode === "off" ? c.last || "auto" : "off" });
      else if (k === "mode") send({ unit: c.unit, mode: p[2] });
      else if (k === "fan") send({ unit: c.unit, fan: p[2] });
      else if (k === "temp") {
        // Several taps make one command.
        const w = wanted[c.unit] || (wanted[c.unit] = { t: c.target == null ? 21 : Math.round(c.target) });
        w.t = fxClamp(w.t + Number(p[2]), 16, 30);
        clearTimeout(w.timer);
        w.timer = setTimeout(() => send({ unit: c.unit, temperature: w.t }).then(() => setTimeout(() => { delete wanted[c.unit]; }, 2500)), 700);
        render();
      }
    },
  });
})();
