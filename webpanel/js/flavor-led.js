/* EasyIot web panel v2 — «Fita LED» flavor screen (addressable strip, SP803E).
   Loaded on demand after flavor-base.js; shares index.js's globals. The strip
   logic is v1's (WLED-style effects, palettes, segments, presets, nightlight,
   live preview, strip types and pins, first-run questions); the screen is v2. */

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

function ledPower(on) {
  ledOn = on;
  if (ledState) ledState.on = on;
  ledTileUpdate();
}

function ledFill(s) {
  if (!$("led-adv") || !s.segs) return;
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
  $("led-br").value = v.brightness; $("led-bv").textContent = Math.round(v.brightness / 2.55) + " %";
  if (s.audio && $("led-fx") && !$("led-fx").querySelector('option[value="VU Bar"]'))
    $("led-fx").insertAdjacentHTML("beforeend", LED_AUDIO_EFFECTS.map((e) => '<option value="' + e[0] + '">' + e[1] + "</option>").join(""));
  if ($("led-fx")) $("led-fx").value = v.effect;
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
      ? "Parar (faltam " + Math.ceil((s.nightlight.remSec || 0) / 60) + " min)"
      : "Iniciar temporizador";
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
  const fill = (id, l) => { if (l && $(id) && !$(id).options.length) $(id).innerHTML = l.map((n, i) => '<option value="' + i + '">' + esc(n) + "</option>").join(""); };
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
  const own = (typeof pinOwners === "function" ? pinOwners(null) : {}), list = (config.usablePins || []).slice();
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
    lfFail(false);
    ledShow(s, Date.now() - ledBusy > 1500, false);
  }
  catch (e) { lfFail(true); const m = $("led-msg"); if (m) m.textContent = "Sem resposta da fita."; }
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

const LW_MAX_LEDS = 600;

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
  bg.className = "ov on";
  bg.id = "lw-modal";
  bg.innerHTML =
    '<div class="box lg" role="dialog" aria-modal="true" aria-label="Configura a tua fita">' +
    '<h3 style="font-size:20px;margin-bottom:8px">Configura a tua fita</h3>' +
    '<p class="note" style="margin:0 2px 12px">A fita já está criada no GPIO' + esc(pin) + " como " +
    esc((s.types || [])[s.stripType] || "WS2812B") + " com " + esc(s.leds) + " LEDs. Confirma os dados da tua fita " +
    "ou fica com a predefinição; podes mudar tudo depois em Fita LED › Ajustes.</p>" +
    '<div class="field"><label>TIPO DE FITA</label><select id="lw-type">' +
    opts(oneWire.map((i) => [i, (s.types || [])[i] || String(i)]), s.stripType) + "</select></div>" +
    '<div class="row2"><div class="field"><label>NÚMERO DE LEDS</label><input id="lw-n" type="number" min="1" max="' +
    LW_MAX_LEDS + '" inputmode="numeric" value="' + esc(s.leds) + '"></div>' +
    '<div class="field"><label>ORDEM DAS CORES</label><select id="lw-ord">' +
    opts((s.orders || []).map((n, i) => [i, n]), s.colorOrder) + "</select></div></div>" +
    '<div class="field"><label>LIMITE DE CORRENTE (A, VAZIO = SEM LIMITE)</label><input id="lw-lm" inputmode="decimal" placeholder="ex.: 2,5" value="' +
    (s.limit ? String(s.limit / 1000).replace(".", ",") : "") + '"></div>' +
    '<p class="note" id="lw-msg" style="margin:0 2px 10px"></p>' +
    '<div class="btns"><button type="button" class="btn p keep" data-lw="save">Guardar e concluir</button>' +
    '<button type="button" class="btn g keep" data-lw="skip">Usar predefinição</button></div></div>';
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
  if (lfEl) lfRender();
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
});

document.addEventListener("input", (ev) => {
  const id = ev.target.id;
  if (id === "led-co") ledSendT({ state: "ON", color: ledRgb(ev.target.value) });
  else if (id === "led-c2") ledSendT({ color2: ledRgb(ev.target.value) });
  else if (id === "led-c3") ledSendT({ color3: ledRgb(ev.target.value) });
  else if (id === "led-br") { $("led-bv").textContent = Math.round(ev.target.value / 2.55) + " %"; ledSendT({ brightness: +ev.target.value }); }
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
  if (typeof config !== "undefined" && config && config.ledStrip && mountedFlavor === "led" && !document.hidden &&
      Date.now() - ledBusy > 1500) ledGet();
}, 3000);

/* ---------------- Fita LED: the v2 screen ----------------
   The controls keep the v1 ids (led-br, led-co, led-sp…) so ledFill and the v1
   listeners above drive them unchanged; the v2 parts (power, effect chips,
   palettes, scenes, patterns) are painted from ledState by lfPaint. */
const LF_FAV = ["Static", "Rainbow", "Breathe", "Color Wipe", "Chase", "Twinkle", "Fire", "Meteor", "Pacifica", "Colorwaves"];
const LF_SW = [[255, 175, 95, "Branco quente"], [255, 40, 40, "Vermelho"], [255, 120, 0, "Laranja"], [255, 215, 0, "Amarelo"], [40, 220, 80, "Verde"],
  [0, 200, 220, "Ciano"], [40, 90, 255, "Azul"], [150, 60, 255, "Roxo"], [255, 60, 160, "Rosa"]];
const LF_HW_ERR = ["", "", "Pino que a fita não pode usar.", "", "", "Pino ocupado por outra função.", "", "", "Faltam pinos para este tipo.",
  "O mesmo pino não pode servir duas vezes (dados e relógio têm de ser diferentes)."];
let lfEl = null, lfTab = "cor", lfAll = false, lfDead = false, lfSig = "", lfGeoOpen = false;

function lfFail(dead) {
  if (lfDead === dead) return;
  lfDead = dead;
  if (lfEl) lfRender();
}
function lfName(e) { const x = LED_EFFECTS.concat(LED_AUDIO_EFFECTS).find((f) => f[0] === e); return x ? x[1] : e; }
function lfPalName(s, i) { return i === 0 ? "Cor única" : ((s.palettes || [])[i] || "Paleta " + i); }
function lfPalBg(i, v) {
  const h = (c, d) => c ? ledHex(c) : d;
  const c1 = h(v.color, "#ffa03c"), c2 = h(v.color2, "#000000"), c3 = h(v.color3, "#ffffff");
  if (i === 0) return c1;
  if (i >= LED_DYN_START) {
    const di = i - LED_DYN_START;
    return "linear-gradient(90deg," + (di === 0 ? c1 + "," + c2 + "," + c1 : di === 1 ? c1 + "," + c2 + "," + c3 + "," + c1 : c1 + ",#22160a," + c1) + ")";
  }
  return LED_PALETTE_GRADIENTS[i] ? "linear-gradient(90deg, " + LED_PALETTE_GRADIENTS[i] + ")" : "var(--s2)";
}
function lfHsv(h) {
  const f = (n) => { const k = (n + h / 60) % 6; return Math.round(255 * (1 - Math.max(0, Math.min(k, 4 - k, 1)))); };
  return { r: f(5), g: f(3), b: f(1) };
}
const lfSel = (id, cls) => '<label class="fx-fld' + (cls ? " " + cls : "") + '"><select id="' + id + '"></select></label>';

function lfMarkup() {
  const led = config.ledStrip, s = ledState, sp = config.ledStripPin != null;
  const pins = s ? (s.pins || [s.pin]).map((p) => "GPIO" + p).join("/") : "GPIO" + led.pin;
  const n = s ? s.leds : led.leds;
  const hwe = s && LF_HW_ERR[s.hwError];
  let chip = null;
  if (lfDead) chip = fxChip("bad", "Sem resposta");
  else if (hwe) chip = fxChip("bad", "Configuração");
  let h = fxHead(led.name, (sp ? "SP803E · " : "") + esc(pins) + " · " + esc(n) + " LEDs", chip);
  if (lfDead) h += fxNote("bad", "A fita não respondeu", "O painel pediu o estado à fita e não teve resposta. Os controlos ficam em pausa e mostram o último estado conhecido, a cinzento.",
    fxBtn("Tentar outra vez", "retry", "p", "i-refresh") + fxBtn("Testar fita (R, G, B)", "test", "") + fxLink("Reiniciar o equipamento", "#/sistema", "g", "i-power"));
  else if (hwe) h += fxNote("bad", hwe, "A fita não arranca com estes pinos. Escolhe outro pino ou outro tipo de fita em Ajustes.",
    fxLink("Ver pinos", "#/pinos", "p", "i-pin") + fxBtn("Abrir Ajustes", "tab:aj", "", "i-ruler"));
  const fx = (s && s.audio ? LED_EFFECTS.concat(LED_AUDIO_EFFECTS) : LED_EFFECTS).length;
  h += '<div class="' + (lfDead ? "fx-off" : "") + '" id="led-adv"><div class="fx-in">';
  // Hero: the live preview the v1 modal drew, power and brightness.
  h += '<div class="card fx-card"><canvas id="led-peek" class="fx-strip" width="600" height="40" aria-hidden="true"></canvas>' +
    '<div style="margin-top:14px"><button type="button" class="fx-pw" id="lf-pw" data-fa="pw" aria-pressed="false">' + fxBdg("i-power") +
    '<div id="lf-pwt">—<small></small></div><span class="swt"></span></button></div>' +
    fxSl("Brilho", "led-br", 1, 255, 1, "") .replace('id="led-brv"', 'id="led-bv"') + '<div class="fx-chips" id="lf-nl"></div></div>';
  h += fxTabs(lfTab, [["cor", "Cor"], ["fx", "Efeitos"], ["cenas", "Cenas"], ["aj", "Ajustes"]]);
  const cor = fxCard("Cor", fxBdg("i-bulb"),
    '<div id="lf-seg"><div class="fx-lbl">Segmento</div>' + lfSel("led-seg") +
    '<div class="btns hide" id="led-segpw-box" style="margin:0 0 12px"><button type="button" class="btn s" id="led-segpw" data-led-segpw="1"></button></div></div>' +
    '<div class="fx-lbl">Matiz</div><input class="fx-hue" type="range" min="0" max="360" value="190" data-fa="hue" aria-label="Matiz">' +
    '<div class="fx-sws">' + LF_SW.map((c, i) => '<button type="button" class="fx-sw' + (i ? "" : " wm") + '" style="' + (i ? "background:rgb(" + c.slice(0, 3).join(",") + ")" : "") +
      '" data-fa="sw:' + i + '" aria-label="' + c[3] + '"></button>').join("") + "</div>" +
    '<div class="fx-mini lf-cols"><label><input type="color" id="led-co" value="#ffa03c">Cor 1</label><label><input type="color" id="led-c2" value="#000000">Cor 2 · fundo</label>' +
    '<label><input type="color" id="led-c3" value="#ffffff">Cor 3 · realce</label></div>' +
    '<div class="hide" id="led-w-box">' + '<label class="fx-sl"><span>Branco<output id="led-wv"></output></span><input type="range" id="led-w" min="0" max="255" step="1" aria-label="Branco"></label>' + "</div>" +
    '<div class="hide" id="led-ct-box">' + '<label class="fx-sl"><span>Temperatura de cor<output id="led-ctv"></output></span><input type="range" id="led-ct" min="2700" max="6500" step="50" aria-label="Temperatura de cor"></label>' + "</div>");
  // The v1 listeners read "led-ctv" for the CCT label; fxSl writes led-ctv already.
  const efx = fxCard("Efeito", '<span class="chip" id="lf-fxn">—</span>',
    '<div class="fx-chips" id="lf-fx"></div>' +
    '<div class="fx-lbl" style="margin-top:20px" id="lf-paln">Paleta</div><div class="fx-pals" id="lf-pal"></div>' +
    fxSl("Velocidade", "led-sp", 0, 255, 1, "") + fxSl("Intensidade", "led-it", 0, 255, 1, "") +
    '<div class="fx-chips"><button type="button" id="led-rev" data-fa="rev" aria-pressed="false">Inverter direção</button>' +
    '<button type="button" id="led-mir" data-fa="mir" aria-pressed="false">Espelho</button></div>' +
    '<details class="fx-d" id="lf-geo"' + (lfGeoOpen ? " open" : "") + '><summary>Geometria e paleta própria</summary><div class="in lg">' +
    '<div class="row2" style="grid-template-columns:1fr 1fr 1fr;gap:8px">' +
    '<div class="field"><label>AGRUPAR</label><input type="number" id="led-grp" min="1" max="16" value="1"></div>' +
    '<div class="field"><label>ESPAÇAR</label><input type="number" id="led-spc" min="0" max="15" value="0"></div>' +
    '<div class="field"><label>DESLOCAR</label><input type="number" id="led-off" min="-300" max="300" value="0"></div></div>' +
    '<div class="field"><label>PALETA PRÓPRIA (3 CORES)</label>' +
    '<div class="row2" style="grid-template-columns:auto 1fr 1fr 1fr auto;gap:6px;align-items:center">' +
    '<select id="led-cslot" style="padding:8px 6px">' + Array.from({ length: LED_CUSTOM_COUNT }, (_, i) => '<option value="' + i + '">Própria ' + (i + 1) + "</option>").join("") + "</select>" +
    '<input type="color" id="led-c1a" value="#97d700"><input type="color" id="led-c1b" value="#00d2ff"><input type="color" id="led-c1c" value="#1e293b">' +
    '<button type="button" class="btn s" data-led-savepal="1">Aplicar</button></div></div></div></details>') +
    '<div class="card fx-card hide" id="led-audio-box"><div class="fx-t"><h3>Microfone</h3>' + fxBdg("i-motion") + '</div><div class="lg"><div class="field">' +
    '<label class="f-check"><input type="checkbox" id="led-mic"> Microfone ligado (efeitos sonoros)</label></div>' +
    fxSl("Sensibilidade", "led-mg", 0, 255, 1, "").replace('id="led-mgv"', 'id="led-mgv"') +
    '<p class="note" id="led-audio-info" style="margin:6px 0 0"></p></div></div>';
  const cenas = fxCard("Cenas", '<span class="chip" id="lf-prn">8 lugares</span>', '<div class="fx-pre" id="lf-pre"></div>' +
    '<div class="fx-lbl" style="margin-top:20px">Padrões dinâmicos</div><div class="fx-list" id="lf-pat"></div>') +
    fxCard("Temporizador", fxBdg("i-clock"), '<p class="sub" style="margin:-4px 0 12px">Vai baixando o brilho e desliga a fita ao fim do tempo.</p>' +
      '<div class="fx-stp"><div><b>Duração</b><small>De 1 a 120 minutos</small></div><div class="fx-sp"><button type="button" data-fa="nl:-" aria-label="Menos tempo">−</button>' +
      '<input type="number" class="lf-num" id="led-nlmin" min="1" max="120" value="15" aria-label="Minutos"><button type="button" data-fa="nl:+" aria-label="Mais tempo">+</button></div></div>' +
      '<div class="btns" style="margin-top:6px"><button type="button" class="btn p" id="led-nlbtn" data-led-nl="1">Iniciar temporizador</button></div>' +
      '<div class="fx-lbl" style="margin-top:20px">Ao ligar a corrente</div>' + lfSel("led-bp"));
  const aj = fxCard("Ajustes da fita", fxBdg("i-ruler"), '<div class="lg">' +
    '<div class="row2"><div class="field"><label>NÚMERO DE LEDS</label><input type="number" id="led-nl" min="1" max="600"></div>' +
    '<div class="field"><label>TRANSIÇÃO (ms)</label><input type="number" id="led-tr" min="0" max="3000" step="50"></div></div>' +
    '<div class="row2"><div class="field"><label>LIMITE DA FONTE (A)</label><input type="number" id="led-lm" min="0" max="20" step="0.1" placeholder="0 = sem limite"></div>' +
    '<div class="field"><label>1 LED A BRANCO (mA)</label><input type="number" id="led-lp" min="10" max="100"></div></div>' +
    '<div class="note" id="led-ma"></div>' +
    '<div class="field" style="margin-top:12px"><label>TIPO DE FITA</label><select id="led-type"></select></div><div id="led-hw"></div>' +
    '<div class="field hide" id="led-wm-box"><label>CANAL BRANCO</label><select id="led-wm"></select></div>' +
    '<div class="row2"><div class="field"><label>ORDEM DAS CORES</label><select id="led-ord"></select></div>' +
    '<div class="field"><label>CORREÇÃO GAMA</label><select id="led-gm"><option value="10">Sem correção</option><option value="22">2,2</option><option value="28">2,8</option></select></div></div>' +
    '<p class="note" style="margin:0 0 8px">Se o vermelho sair rosado: liga a correção gama (2,2) e baixa um pouco o verde e o azul. Se sair verde ou azul, muda a ordem das cores.</p>' +
    '<div class="field"><label>VERMELHO <span id="led-crv"></span></label><input type="range" id="led-cr" min="10" max="100"></div>' +
    '<div class="field"><label>VERDE <span id="led-cgv"></span></label><input type="range" id="led-cg" min="10" max="100"></div>' +
    '<div class="field"><label>AZUL <span id="led-cbv"></span></label><input type="range" id="led-cb" min="10" max="100"></div>' +
    '<div class="field"><label>SEGMENTOS (LED INICIAL / FINAL)</label><div id="led-segs"></div>' +
    '<button type="button" class="btn s" data-led-segadd="1" style="margin-top:8px">' + ic("i-plus") + "Dividir (novo segmento)</button></div>" +
    '<div class="note" id="led-info"></div><div class="note err" id="led-msg"></div></div>' +
    (sp ? fxNote("info", "Sem medição de energia", "O SP803E não mede consumo. O limite da fonte usa só uma estimativa por LED e por isso o painel não mostra watts nem kWh.") : "") +
    '<div class="btns"><button type="button" class="btn s" data-led-test="1">Testar fita (vermelho, verde, azul)</button></div>') + lfFunctionCard(led);
  h += '<div class="fx-cols"><div class="fx-col">' + fxPane(lfTab, "cor", cor) + fxPane(lfTab, "fx", efx) + "</div>" +
    '<div class="fx-col">' + fxPane(lfTab, "cenas", cenas) + fxPane(lfTab, "aj", aj) + "</div></div></div></div>";
  return h;
}
/* Name, KNX address and removal: what Funções showed for the strip in v1. */
function lfFunctionCard(led) {
  return fxCard("Função", '<span class="chip">Fita LED</span>', '<div class="lg">' +
    '<div class="field"><label>ENDEREÇO KNX (área / linha / membro)</label><div class="row2" style="grid-template-columns:1fr 1fr 1fr">' +
    '<input type="number" min="0" max="31" data-led-knx="area" value="' + (led.area || 0) + '">' +
    '<input type="number" min="0" max="7" data-led-knx="line" value="' + (led.line || 0) + '">' +
    '<input type="number" min="0" max="255" data-led-knx="member" value="' + (led.member || 0) + '"></div>' +
    '<p class="note" style="margin:6px 2px 0">Liga/desliga a fita e devolve o estado ao bus. 0 / 0 / 0 = sem KNX.</p>' +
    (led.knxFull ? KNX_FULL_NOTE : "") + "</div></div>" +
    '<p class="sub">Para mudar o pino de dados, remove a função e cria-a de novo.</p>' +
    '<div class="btns"><button type="button" class="btn d s" data-led-del="1">' + ic("i-trash") + "Remover função</button></div>");
}

function lfRender() {
  const el = lfEl;
  if (!el) return;
  // A full redraw (the strip went quiet, or came back) must not close this.
  // The 3 s state read does not come through here: it fills the inputs in place.
  const geo = el.querySelector("#lf-geo");
  if (geo) lfGeoOpen = geo.open;
  if (!config.ledStrip) {
    const sp = config.ledStripPin != null;
    el.innerHTML = fxHead("Fita LED", sp ? "SP803E · saída da fita no GPIO" + esc(config.ledStripPin) : "Fita endereçável", fxChip("", "Sem fita")) +
      fxEmpty("i-strip", "Ainda não há uma fita configurada", sp
        ? "O SP803E tem a saída da fita no GPIO" + esc(config.ledStripPin) + " (fixo). Diz quantos LEDs tem e dá-lhe um nome; o tipo de fita e a ordem das cores ajustam-se depois."
        : "Liga a fita a um pino livre e cria a função «Fita LED»: nome, pino e número de LEDs. O tipo de fita e a ordem das cores ajustam-se depois.",
      "", fxBtn("Criar fita", "mk", "p", "i-plus") + fxLink("Ver pinos", "#/pinos", "", "i-pin"));
    return;
  }
  el.innerHTML = lfMarkup();
  lfSig = "";
  ledSig = "";
  ledHwEdit = 0;
  if (!ledPeekRaf) ledPeekRaf = requestAnimationFrame(ledPeekTick);
  if (ledState) { ledFill(ledState); lfPaint(); } else ledGet();
}

/* The v2 parts, from ledState. Rebuilt only when what they show changed. */
function lfPaint() {
  const s = ledState;
  if (!lfEl || !s || !s.segs || !$("lf-pw")) return;
  const v = ledView();
  const nl = s.nightlight || {};
  const pre = (s.presets || []).find((p) => p.slot === s.preset && p.occ);
  const pat = s.pattern && s.pattern !== "Nenhum" ? s.pattern : "";
  const pw = $("lf-pw");
  pw.setAttribute("aria-pressed", String(!!s.on));
  $("lf-pwt").innerHTML = (s.on ? "Ligada" : "Desligada") + "<small>" + esc(s.on ? (pat ? "Padrão «" + pat + "»" : pre ? "Cena «" + pre.name + "»" : lfName(v.effect) +
    " · " + lfPalName(s, v.palette)) : "Último estado: " + lfName(v.effect)) + "</small>";
  if ($("led-bv")) $("led-bv").textContent = Math.round(v.brightness / 2.55) + " %";
  $("lf-nl").innerHTML = nl.on ? fxChip("warn", "Temporizador · desliga em " + Math.max(1, Math.ceil((nl.remSec || 0) / 60)) + " min") : "";
  $("lf-seg").classList.toggle("hide", s.segs.length < 2);
  ["sp", "it"].forEach((k) => { const o = $("led-" + k + "v"), i = $("led-" + k); if (o && i) o.textContent = Math.round(i.value / 2.55) + " %"; });
  $("led-rev").setAttribute("aria-pressed", String(v.reverse));
  $("led-mir").setAttribute("aria-pressed", String(v.mirror));
  const sig = [v.effect, v.palette, lfAll, !!s.audio, s.preset, pat, JSON.stringify(s.presets || []), (s.patterns || []).length,
    (s.palettes || []).length, ledHex(v.color), ledHex(v.color2), ledHex(v.color3), LED_PALETTE_GRADIENTS.length].join("|");
  if (sig === lfSig) return;
  lfSig = sig;
  const all = s.audio ? LED_EFFECTS.concat(LED_AUDIO_EFFECTS) : LED_EFFECTS;
  const list = lfAll ? all : all.filter((e) => LF_FAV.indexOf(e[0]) >= 0 || e[0] === v.effect);
  $("lf-fxn").textContent = lfName(v.effect);
  $("lf-fx").innerHTML = list.map((e) => '<button type="button" data-fa="fx:' + esc(e[0]) + '" aria-pressed="' + (v.effect === e[0]) + '">' + esc(e[1]) + "</button>").join("") +
    '<button type="button" class="more" data-fa="all">' + (lfAll ? "Menos efeitos" : "Todos os " + all.length) + "</button>";
  const pals = s.palettes && s.palettes.length ? s.palettes : ["Default"];
  $("lf-paln").textContent = "Paleta · " + lfPalName(s, v.palette);
  $("lf-pal").innerHTML = pals.map((_, i) => '<button type="button" data-fa="pal:' + i + '" aria-pressed="' + (v.palette === i) + '"><i style="background:' +
    lfPalBg(i, v) + '"></i>' + esc(lfPalName(s, i)) + "</button>").join("");
  const slots = s.presets || [];
  $("lf-prn").textContent = slots.length + " lugares";
  $("lf-pre").innerHTML = slots.map((p) => p.occ
    ? '<button type="button" data-fa="pre:' + p.slot + '" aria-pressed="' + (s.preset === p.slot) + '"><i style="background:var(--lime)"></i>' + esc(p.name) +
      "<small>Cena " + p.slot + "</small></button>"
    : '<button type="button" class="em" data-fa="save:' + p.slot + '" aria-label="Guardar a cena atual no lugar ' + p.slot + '">' + ic("i-plus") + "Guardar aqui</button>").join("") ||
    '<p class="sub">Esta fita não guarda cenas.</p>';
  const pats = s.patterns || [];
  $("lf-pat").innerHTML = pats.map((p, i) => '<button type="button" data-fa="pat:' + i + '" aria-pressed="' + (pat === p) + '">' + ic(pat === p ? "i-stop" : "i-play") +
    "<b>" + esc(p) + "</b><small>" + (pat === p ? "A correr · toca para parar" : "Muda sozinho") + "</small></button>").join("") || '<p class="sub">Sem padrões nesta fita.</p>';
}

/* v1 called these from the tile on Início; v2 has no tile, only this screen. */
function ledTileUpdate() { lfPaint(); }
function ledCloseModal() {
  if (ledPeekRaf) { cancelAnimationFrame(ledPeekRaf); ledPeekRaf = 0; }
  ledSig = "";
}

EIOT.registerFlavor("led", {
  mount(el) {
    lfEl = el;
    // The type selector names the owner of each pin; that table lives in wizard.js.
    if (typeof pinOwners !== "function") loadScript("wizard").then(() => { ledHwEdit = 0; if (ledState && $("led-hw")) ledHwPins(ledState, ledState.stripType); }).catch(() => {});
    lfRender();
  },
  unmount() { ledCloseModal(); lfEl = null; },
  act(k, p, b) {
    const s = ledState;
    if (k === "tab") {
      lfTab = p[1];
      lfEl.querySelectorAll(".fx-tabs [data-fa]").forEach((x) => x.setAttribute("aria-pressed", String(x.dataset.fa === "tab:" + lfTab)));
      lfEl.querySelectorAll(".fx-pane").forEach((x) => x.classList.toggle("on", x.dataset.pane === lfTab));
      return;
    }
    if (k === "retry") { lfDead = false; lfRender(); return; }
    if (k === "test") { ledSend({ test: true }, true); return; }
    if (k === "mk") { withWizard(() => EIOT.wizard.open()); return; }
    if (!s) return;
    if (k === "pw") ledSend({ state: s.on ? "OFF" : "ON" }, true);
    else if (k === "sw") { const c = LF_SW[+p[1]]; ledSendT({ state: "ON", color: { r: c[0], g: c[1], b: c[2] } }, true); }
    else if (k === "fx") ledSendT({ state: "ON", effect: p.slice(1).join(":") }, true);
    else if (k === "all") { lfAll = !lfAll; lfPaint(); }
    else if (k === "pal") ledSendT({ state: "ON", palette: +p[1] }, true);
    else if (k === "rev") ledSendT({ reverse: b.getAttribute("aria-pressed") !== "true" }, true);
    else if (k === "mir") ledSendT({ mirror: b.getAttribute("aria-pressed") !== "true" }, true);
    else if (k === "pre") ledSend({ preset: +p[1] }, true);
    else if (k === "save") { ledSend({ savePreset: +p[1] }, true); toast("Cena guardada no lugar " + p[1], "ok"); }
    else if (k === "pat") { const name = (s.patterns || [])[+p[1]]; ledSend({ state: "ON", pattern: s.pattern === name ? "Nenhum" : name }, true); }
    else if (k === "nl") { const i = $("led-nlmin"); i.value = fxClamp((+i.value || 15) + (p[1] === "+" ? 5 : -5), 1, 120); }
    else return;
    setTimeout(lfPaint, 0);
  },
  input(t) {
    if (t.dataset.fa === "hue") ledSendT({ state: "ON", color: lfHsv(+t.value) });
    else if (t.id === "led-sp" || t.id === "led-it") $(t.id + "v").textContent = Math.round(t.value / 2.55) + " %";
  },
});

/* Removing the strip (Funções showed this in v1). */
document.addEventListener("click", (ev) => {
  const ledDel = ev.target instanceof Element && ev.target.closest("[data-led-del]");
  if (!ledDel) return;
  if (!armed(ledDel, "Confirmar?")) return;
  api("/led/remove", { method: "POST" })
    .then(() => readConfig())
    .then((c) => {
      config = adopt(c);
      ledState = null;
      renderAll(); wireFeatureEvents();
      if (lfEl) lfRender();
      toast("Fita LED removida", "ok");
    })
    .catch(() => toast("Não foi possível remover a fita", "err"));
});
