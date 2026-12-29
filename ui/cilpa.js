"use strict";
// Cilpa (alpha): the behaviour of the plug-in window. The page supplies the look and,
// if it wants, window.CILPA_LAYOUT with its own knob groups.
const $ = id => document.getElementById(id);
const send = m => { const h = window.webkit && webkit.messageHandlers && webkit.messageHandlers.cilpa; if (h) h.postMessage(m); else if (window.onCilpaMessage) window.onCilpaMessage(m); };

let P = [], ix = {}, val = [], presets = [], presetNo = 0, presetName = "", groups = [], menu = [];
const held = new Set();                      // parameters under the mouse: the host does not overwrite these
let peaks = [], tones = [];
let live = { loop: [0, 1, 0], heads: [], amps: [], notes: [], level: 0, bend: 0, seg: [.1, .4, .8, 1], seconds: 3 };
const grains = [];

// ------------------------------------------------------------ values
const toNorm = (p, v) => p.log ? Math.log(v / p.min) / Math.log(p.max / p.min) : (v - p.min) / (p.max - p.min);
const fromNorm = (p, n) => { n = Math.min(1, Math.max(0, n)); return p.log ? p.min * Math.pow(p.max / p.min, n) : p.min + n * (p.max - p.min); };
function text(p, v) {
  if (p.choices.length) return p.choices[Math.round(v)];
  switch (p.unit) {
    case 0: return String(Math.round(v));
    case 1: return Math.round(v) + " %";
    case 2: return v >= 1000 ? (v / 1000).toFixed(1) + " kHz" : (v < 20 ? v.toFixed(1) : Math.round(v)) + " Hz";
    case 3: return Math.round(v) + " ms";
    case 4: return Math.round(v) + " ct";
    case 5: return Math.round(v) + " st";
    default: return (v <= -47.9 ? "off" : v.toFixed(1) + " dB");
  }
}
function setParam(i, v) {
  const p = P[i]; v = Math.min(p.max, Math.max(p.min, v)); if (p.unit === 0) v = Math.round(v);
  if (v === val[i]) return;
  val[i] = v; send({ t: "set", i, v }); paint(i);
}
const begin = i => { if (!held.has(i)) { held.add(i); send({ t: "begin", i }); } };
const end = i => { if (held.delete(i)) send({ t: "end", i }); };

// Vertical drag, wheel, double-click for the default. Shift is fine control.
function draggable(el, i, pixels) {
  let y0, n0, raw;
  el.addEventListener("pointerdown", e => {
    if (e.button) return; el.setPointerCapture(e.pointerId); begin(i); y0 = e.clientY; raw = n0 = toNorm(P[i], val[i]); el.classList.add("drag");
  });
  el.addEventListener("pointermove", e => {
    if (!el.classList.contains("drag")) return;
    raw = Math.min(1, Math.max(0, raw + (y0 - e.clientY) / pixels * (e.shiftKey ? .2 : 1))); y0 = e.clientY; setParam(i, fromNorm(P[i], raw));
  });
  const stop = () => { if (el.classList.contains("drag")) { el.classList.remove("drag"); end(i); } };
  el.addEventListener("pointerup", stop); el.addEventListener("pointercancel", stop);
  el.addEventListener("dblclick", () => { begin(i); setParam(i, P[i].def); end(i); });
  let acc = 0;
  el.addEventListener("wheel", e => {
    e.preventDefault(); const p = P[i]; begin(i);
    if (p.unit === 0) { acc += e.deltaY; if (Math.abs(acc) > 24) { setParam(i, val[i] - Math.sign(acc)); acc = 0; } }
    else setParam(i, fromNorm(p, toNorm(p, val[i]) - e.deltaY / 900));
    end(i);
  }, { passive: false });
}

// ------------------------------------------------------------ the eight digits
const SEGS = [[1,1,1,0,1,1,1],[0,0,1,0,0,1,0],[1,0,1,1,1,0,1],[1,0,1,1,0,1,1],[0,1,1,1,0,1,0],[1,1,0,1,0,1,1],[1,1,0,1,1,1,1],[1,0,1,0,0,1,0],[1,1,1,1,1,1,1],[1,1,1,1,0,1,1]];
const SEGPOLY = ["5,1 23,1 19,6 9,6", "4,3 8,8 7,20 3,22", "24,3 25,22 21,20 20,8", "4,23 8,21 20,21 24,23 20,26 8,26", "3,25 7,27 6,39 1,44", "24,25 24,44 19,39 20,27", "2,46 7,41 18,41 23,46"];
const DIGITS = [["tone", "tone"], ["attack", "atk"], ["decay", "dec"], ["sustain", "sus"], ["sustime", "time"], ["release", "rel"], ["vibrato", "vib"], ["tremolo", "trem"]];
const painters = {};
function buildDigits() {
  $("digits").innerHTML = "";
  DIGITS.forEach(([key, short]) => {
    const i = ix[key], d = document.createElement("div"); d.className = "dig"; d.title = P[i].name;
    d.innerHTML = `<svg viewBox="0 0 27 47">${SEGPOLY.map(s => `<polygon points="${s}"/>`).join("")}</svg><em>${short}</em>`;
    const polys = d.querySelectorAll("polygon"); let moved = false, y = 0;
    d.addEventListener("pointerdown", e => { moved = false; y = e.clientY; });
    d.addEventListener("pointermove", e => { if (Math.abs(e.clientY - y) > 4) moved = true; });
    draggable(d, i, 130);
    d.addEventListener("click", e => { // a click without a drag steps the digit: upper half up, lower half down
      if (moved) return; const up = e.offsetY < 30 || e.target.closest("svg") && e.clientY - d.getBoundingClientRect().top < 26;
      begin(i); setParam(i, (val[i] + (up ? 1 : 9)) % 10); end(i);
    });
    d.addEventListener("dblclick", e => e.stopImmediatePropagation(), true);
    d.addEventListener("pointerenter", () => $("hint").textContent = P[i].name); d.addEventListener("pointerleave", () => $("hint").textContent = "");
    $("digits").append(d);
    painters[i] = () => { SEGS[Math.round(val[i])].forEach((on, k) => polys[k].classList.toggle("on", !!on)); if (key === "tone") $("toneName").textContent = P[i].choices[val[i]]; };
  });
}

// ------------------------------------------------------------ knobs: small loops with a cut in them
const GROUPS = (window.CILPA_LAYOUT || {}).groups || [
  ["Grain", 6, [["density", "Density"], ["size", "Size"], ["shape", "Shape"], ["spray", "Spray"], ["scatter", "Scatter"], ["seam", "Melt"], ["position", "Position"], ["scan", "Scan"], ["octaves", "Octaves"], ["reverse", "Reverse"], ["spread", "Spread"], ["body", "Body"]]],
  ["Bend", 3, [["drift", "Drift"], ["wow", "Wow"], ["flutter", "Flutter"], ["sag", "Sag"], ["glide", "Glide"], ["bendrange", "Wheel"]]],
  ["Tape", 2, [["age", "Age"], ["filter", "Filter"], ["hiss", "Hiss"], ["level", "Level"]]],
  ["Echo", 2, [["echomix", "Mix"], ["echotime", "Time"], ["echofb", "Repeat"], ["echosync", "Sync"]]],
  ["Space", 1, [["space", "Mix"], ["distance", "Depth"]]],
];
const arc = (a, b) => { const r = 19, f = t => [23 + r * Math.sin(t), 23 - r * Math.cos(t)], [x, y] = f(a), [u, v] = f(b); return `M${x.toFixed(2)} ${y.toFixed(2)}A${r} ${r} 0 ${b - a > Math.PI ? 1 : 0} 1 ${u.toFixed(2)} ${v.toFixed(2)}`; };
const A0 = -2.55, A1 = 2.55;
function buildKnobs() {
  $("panel").innerHTML = "";
  for (const [name, cols, items] of GROUPS) {
    const g = document.createElement("section"); g.className = "grp"; g.innerHTML = `<h2>${name}</h2><div class="grid" style="--cols:${cols}"></div>`;
    for (const [key, label] of items) {
      const i = ix[key], p = P[i], d = document.createElement("div"); d.className = "knob"; d.title = p.name;
      d.innerHTML = `<svg viewBox="0 0 46 46"><path class="bg" d="${arc(A0, A1)}"/><path class="fg"/><circle class="dot" r="3.2"/></svg><label>${label}</label><output></output>`;
      const fg = d.querySelector(".fg"), dot = d.querySelector(".dot"), out = d.querySelector("output");
      draggable(d, i, p.choices.length ? 90 : 170);
      painters[i] = () => {
        const n = toNorm(p, val[i]), zero = p.min < 0 && p.max >= -p.min ? toNorm(p, 0) : 0, a = A0 + n * (A1 - A0), z = A0 + zero * (A1 - A0);
        fg.setAttribute("d", Math.abs(a - z) < .02 ? "" : arc(Math.min(a, z), Math.max(a, z)));
        dot.setAttribute("cx", 23 + 9.5 * Math.sin(a)); dot.setAttribute("cy", 23 - 9.5 * Math.cos(a)); out.textContent = key === "echotime" && val[ix.echosync] ? "synced" : text(p, val[i]);
        if (key === "echosync") paint(ix.echotime);
      };
      g.lastElementChild.append(d);
    }
    $("panel").append(g);
  }
}
function buildModes() {
  const i = ix.loopmode, box = $("modes"); box.innerHTML = "";
  const b = P[i].choices.map((c, n) => { const e = document.createElement("button"); e.textContent = c; e.onclick = () => { begin(i); setParam(i, n); end(i); }; box.append(e); return e; });
  painters[i] = () => b.forEach((e, n) => e.classList.toggle("on", n === Math.round(val[i])));
}

// ------------------------------------------------------------ presets
function showPreset() {
  const p = presets[presetNo] || { title: presetName || "Untitled", line: "yours" };
  $("cardNo").textContent = p.group === undefined ? "YOURS" : (groups[p.group] + ":" + p.no).toUpperCase(); $("cardTitle").textContent = p.title; $("cardLine").textContent = p.line;
  $("list").querySelectorAll("button").forEach(b => b.classList.toggle("on", +b.dataset.n === presetNo));
}
const choose = n => { presetNo = n; send({ t: "preset", i: presetNo }); showPreset(); };
function buildPresets() {
  $("random").onclick = randomize; const go = d => { const at = menu.indexOf(presetNo); choose(menu[at < 0 ? (d > 0 ? 0 : menu.length - 1) : (at + d + menu.length) % menu.length]); };
  $("prev").onclick = () => go(-1); $("next").onclick = () => go(1);
  $("cardTitle").onclick = () => $("list").classList.add("open");
  $("list").innerHTML = ""; $("list").onclick = () => $("list").classList.remove("open");
  menu = [];
  groups.forEach((name, gi) => {
    const box = document.createElement("section"), h = document.createElement("h3"); h.textContent = name; box.append(h); let no = 0;
    presets.forEach((p, n) => {
      if (p.group !== gi) return;
      p.no = String(++no).padStart(2, "0"); menu.push(n);
      const b = document.createElement("button"), s = document.createElement("span"); s.textContent = p.no; b.append(s, p.title); b.dataset.n = n; b.onclick = () => choose(n); box.append(b);
    });
    $("list").append(box);
  });
}
function buildSource() {
  const i = ix.source, n = P[i].choices.length, go = d => { begin(i); setParam(i, (Math.round(val[i]) + d + n) % n); end(i); };
  $("srcPrev").onclick = () => go(-1); $("srcNext").onclick = () => go(1);
  painters[i] = () => { $("srcName").textContent = P[i].choices[Math.round(val[i])]; };
}

// ------------------------------------------------------------ keys
const keyEls = {};
function buildKeys() {
  const box = $("keys"), lo = 36, hi = 84, black = [1, 3, 6, 8, 10]; let w = 0, count = 0, down = null;
  for (let n = lo; n <= hi; n++) if (!black.includes(n % 12)) count++;
  const step = 100 / count;
  for (let n = lo; n <= hi; n++) {
    const b = black.includes(n % 12), e = document.createElement("div"); e.className = "key " + (b ? "b" : "w"); e.dataset.n = n;
    e.style.left = (b ? w * step - step * .32 : w * step) + "%"; e.style.width = (b ? step * .64 : step) + "%"; if (!b) w++;
    box.append(e); keyEls[n] = e;
  }
  const at = e => { const k = document.elementFromPoint(e.clientX, e.clientY); return k && k.dataset && k.classList.contains("key") ? +k.dataset.n : null; };
  const go = n => { if (n === down) return; if (down !== null) send({ t: "note", n: down, v: 0 }); down = n; if (n !== null) send({ t: "note", n, v: 96 }); };
  box.addEventListener("pointerdown", e => { if (e.button) return; e.preventDefault(); box.setPointerCapture(e.pointerId); go(at(e)); });
  box.addEventListener("pointermove", e => { if (down !== null) go(at(e) ?? down); });
  box.addEventListener("pointerup", () => go(null)); box.addEventListener("pointercancel", () => go(null)); window.addEventListener("blur", () => go(null));
}

// ------------------------------------------------------------ the waveform, drawn as SVG
const cv = $("scene"), LEVELS = 10;
let W = 0, H = 0, shapeKey = "", shape = null, t0 = performance.now(), lastFrame = 0;
const el = (tag, cls) => { const e = document.createElementNS("http://www.w3.org/2000/svg", tag); e.setAttribute("class", cls); cv.append(e); e.was = {}; return e; };
const put = (e, k, v) => { if (e.was[k] !== v) { e.was[k] = v; e.setAttribute(k, v); } };   // touch the page only when something moved
const art = { faint: el("path", "faint"), dim: el("path", "dim"), lit: [], spray: el("rect", "spray"), loop: el("path", "line"), pos: el("path", "ink"), heads: [] };
for (let i = 1; i <= LEVELS; i++) { const e = el("path", "ink"); e.setAttribute("opacity", i / LEVELS); art.lit.push(e); }
for (let i = 0; i < 10; i++) { const e = el("rect", "ink"); e.setAttribute("width", 1.5); art.heads.push(e); }
function sizeScene() {
  const r = cv.getBoundingClientRect(); W = r.width; H = r.height; cv.setAttribute("viewBox", `0 0 ${W} ${H}`); shapeKey = "";
  put(art.spray, "height", H); art.heads.forEach(h => put(h, "height", H)); cv.append(art.spray, art.loop, art.pos, ...art.heads);
}
function envAt(x) { // the tape's loudness, 0..1
  const [a, d, s] = live.seg, S = val[ix.sustain] / 9;
  if (x < a) return a > 0 ? x / a : 1;
  if (x < d) { const k = 1 - (x - a) / (d - a); return S + (1 - S) * k * k; }
  if (x < s) return S * (1 - .35 * (x - d) / (s - d));
  const k = 1 - (x - s) / (1 - s); return S * .65 * k * k;
}
// One bar per 3 pixels: [top, bottom] in -1..1
function waveShape() {
  const src = Math.round(val[ix.source]), tone = Math.round(val[ix.tone]), key = [src, tone, ...live.seg.map(v => v.toFixed(3)), val[ix.sustain], W].join();
  if (key === shapeKey) return shape;
  const n = Math.floor(W / 3); shape = [];
  let top = 0; if (!src) for (const v of tones[tone]) top = Math.max(top, Math.abs(v)); else for (const v of peaks[src]) top = Math.max(top, v);
  for (let i = 0; i < n; i++) {
    const x = (i + .5) / n, e = Math.max(.012, envAt(x));
    if (src) { const p = peaks[src], v = Math.pow(p[Math.floor(x * p.length)] / top, .8) * e; shape.push([v, -v * (.82 + .18 * Math.sin(i * 1.7))]); }
    else { const w = tones[tone], a = w[(i * 5) % 64] / top, b = w[(i * 5 + 5) % 64] / top; shape.push([Math.max(a, b, .02) * e, Math.min(a, b, -.02) * e]); }
  }
  shapeKey = key; return shape;
}
// Some hosts report a plug-in window as hidden, which stops requestAnimationFrame.
// update() then draws instead, so the picture keeps moving.
const meter = $("meter"); let meterDb = null;
function drawMeter() { // -48 dB to 0
  if (!meter) return; const db = Math.max(-60, Math.round(20 * Math.log10(Math.max(1e-4, live.level)))); if (db === meterDb) return; meterDb = db;
  meter.querySelector("i").style.clipPath = `inset(0 ${(100 - Math.max(0, (db + 48) / 48) * 100).toFixed(1)}% 0 0)`; meter.querySelector("output").textContent = db < -48 ? "" : db + " dB";
}
function loop(now) { requestAnimationFrame(loop); lastFrame = now; draw(now); }
function draw(now) {
  if (!P.length) return;
  const dt = Math.min(.1, (now - t0) / 1000); t0 = now;
  drawMeter();
  const mid = H / 2, amp = H * .42, n = Math.floor(W / 3), pos = val[ix.position] / 100, sp = val[ix.spray] / 100, wide = sp * sp * .5 + sp * .02;
  const [la, lb, lx] = live.loop, looping = Math.round(val[ix.loopmode]) !== 2;
  const bar = (i, k) => { const [a, b] = shape[i], y = mid - a * amp * k; return `M${i * 3 + .5} ${y.toFixed(1)}h2v${Math.max(1, (a - b) * amp * k).toFixed(1)}h-2z`; };

  // the tape at rest: redrawn only when the sound itself changes
  const was = shapeKey; waveShape(); const key = shapeKey + (looping ? la.toFixed(3) + lb.toFixed(3) : "");
  if (shapeKey !== was || key !== art.key) {
    art.key = key; let dim = "", faint = "";
    for (let i = 0; i < n; i++) { const u = (i + .5) / n; if (!looping || (u >= la && u <= lb)) dim += bar(i, 1); else faint += bar(i, 1); }
    put(art.dim, "d", dim); put(art.faint, "d", faint);
  }

  // light from the grains gathers in the bars under them
  const lit = new Float32Array(n), out = Array(LEVELS).fill("");
  for (let i = grains.length - 1; i >= 0; i--) {
    const q = grains[i]; q.age += dt; const k = q.age / q.life; if (k >= 1) { grains.splice(i, 1); continue; }
    const w = Math.sin(Math.PI * k) * (.35 + .65 * Math.sqrt(q.level)), a = Math.floor(q.pos * n), len = Math.max(2, Math.min(n * .12, q.size * n));
    for (let b = 0; b < len; b++) { const c = a + b; if (c < n) lit[c] = Math.min(1, lit[c] + w * (1 - b / len)); }
  }
  for (let i = 0; i < n; i++) { const v = Math.round(lit[i] * LEVELS); if (v > 0) out[v - 1] += bar(i, 1 + .16 * lit[i]); }
  out.forEach((d, i) => put(art.lit[i], "d", d));

  // the loop: two ends and the slopes where they melt together
  const y = H - 9, X = v => Math.min(W - 1, Math.max(1, v * W)).toFixed(1);
  put(art.loop, "d", looping && lb > la ? `M${X(la - lx)} ${y}L${X(la)} ${y - 9}L${X(lb - lx)} ${y - 9}L${X(lb)} ${y}` : "");
  // where grains are cut: position, and how far the spray reaches
  const l = Math.max(0, pos - wide) * W, px = Math.min(W - 6, Math.max(6, pos * W));
  put(art.spray, "x", l.toFixed(1)); put(art.spray, "width", (Math.min(1, pos + wide) * W - l).toFixed(1)); put(art.pos, "d", `M${(px - 6).toFixed(1)} 0h12l-6 9z`);
  // playheads glide between the host's audio buffers instead of stepping with them
  art.heads.forEach((e, i) => {
    const h = live.heads[i] ?? -1, m = e.m || (e.m = { x: -1, v: 0, at: 0, last: -1 });
    if (h < 0) { m.x = m.last = -1; m.v = 0; put(e, "x", "-9"); return; }
    if (h !== m.last) {
      const gap = (now - m.at) / 1000; if (m.last < 0 || Math.abs(h - m.last) > .08) { m.x = h; m.v = 0; } else if (gap > .004) m.v += ((h - m.last) / gap - m.v) * .3;
      m.last = h; m.at = now;
    } else if (now - m.at > 250) m.v = 0;
    m.x += m.v * dt; m.x += (h + m.v * Math.min(.1, (now - m.at) / 1000) - m.x) * Math.min(1, dt * 12);
    put(e, "x", (Math.min(1, Math.max(0, m.x)) * W - .75).toFixed(2));
  });
  frames++;
}
let frames = 0;
(() => { // drag along the waveform for the position, up and down for the spray
  let on = false, y0 = 0, s0 = 0;
  const move = e => { setParam(ix.position, (e.clientX - cv.getBoundingClientRect().left) / W * 100); setParam(ix.spray, s0 + (y0 - e.clientY) / H * 100); };
  cv.addEventListener("pointerdown", e => { if (e.button) return; on = true; cv.setPointerCapture(e.pointerId); y0 = e.clientY; s0 = val[ix.spray]; begin(ix.position); begin(ix.spray); move(e); });
  cv.addEventListener("pointermove", e => { if (on) move(e); });
  const stop = () => { if (on) { on = false; end(ix.position); end(ix.spray); } }; cv.addEventListener("pointerup", stop); cv.addEventListener("pointercancel", stop);
})();

// ------------------------------------------------------------ randomize
// Wide enough to surprise, but it leaves level, wheel range and glide alone and
// keeps the echo from running away.
function randomize() {
  const R = Math.random, pick = a => a[Math.floor(R() * a.length)], mid = () => (R() + R()) / 2, some = (chance, f) => R() < chance ? f() : 0;
  const v = {
    source: R() < .25 ? 0 : 1 + Math.floor(R() * 12), tone: R() * 9.99 | 0, attack: R() * R() * 8, decay: 2 + R() * 6, sustain: 3 + R() * 6, sustime: 3 + R() * 6, release: 2 + R() * 6, vibrato: some(.5, () => R() * 6), tremolo: some(.35, () => R() * 8),
    density: 6 * Math.pow(16, R()), size: 25 * Math.pow(28, R()), shape: R() * 100, spray: R() * R() * 90, position: some(.5, () => R() * 70), scan: pick([1, 1, 1, -1]) * (5 + R() * 130), loopmode: pick([0, 0, 0, 1]),
    scatter: R() * R() * 45, octaves: some(.55, () => R() * 70), reverse: some(.6, () => R() * 100), spread: 30 + R() * 70, drift: mid() * 80, wow: mid() * 75, flutter: R() * R() * 90, sag: some(.6, () => (R() * 1.5 - .5) * 80),
    age: R() * 85, filter: 1400 * Math.pow(11, R()), hiss: R() * R() * 45, echomix: some(.7, () => R() * 50), echotime: 70 * Math.pow(15, R()), echosync: pick([0, 0, 2, 3, 4, 5]), echofb: 20 + R() * 58,
    space: R() * 65, distance: 30 + R() * 65, body: some(.4, () => R() * 60), seam: 45 + R() * 55 };
  for (const k in v) { const i = ix[k]; begin(i); setParam(i, v[k]); end(i); }
  const title = pick(["Velvet", "Borrowed", "Melting", "Tuesday", "Plastic", "Haunted", "Polite", "Magnetic", "Sleeping", "Salted", "Electric", "Lost", "Second-hand", "Underwater", "Paper", "Nervous"]) + " " + pick(["Abacus", "Weather", "Lighthouse", "Escalator", "Orchard", "Cassette", "Pigeon", "Satellite", "Aquarium", "Birthday", "Staircase", "Mushroom", "Telephone", "Tram", "Horizon", "Vending Machine"]);
  send({ t: "name", name: title }); presetNo = -1; presetName = title; showPreset();
}

// ------------------------------------------------------------ update notice
// Each time the window opens, read the newest version number from the public repository. Offline,
// blocked or unreadable: say nothing. Only a number is taken from there; the plug-in knows the address.
const LATEST = "https://raw.githubusercontent.com/graavis/cilpa/main/latest.json";
function newer(a, b) { // is version a newer than version b?
  const [x, y] = [a, b].map(v => /^\d{1,4}\.\d{1,4}\.\d{1,4}$/.test(v) ? v.split(".").map(Number) : null); if (!x || !y) return false;
  const i = x.findIndex((n, k) => n !== y[k]); return i >= 0 && x[i] > y[i];
}
async function checkForUpdate(mine) {
  const b = $("update"); if (!b || !mine) return;
  try {
    const r = await fetch(LATEST, { credentials: "omit", referrerPolicy: "no-referrer" }); if (!r.ok) return;
    const { version } = await r.json(); if (!newer(version, mine)) return;
    b.title = `You have ${mine}. The newest is ${version}.`; b.onclick = () => send({ t: "update" }); b.hidden = false;
  } catch { }
}

// ------------------------------------------------------------ host connection
const paint = i => painters[i] && painters[i]();
window.cilpa = {
  init(d) { P = d.params; presets = d.presets; groups = d.groups; peaks = d.peaks; tones = d.tones; P.forEach((p, i) => { ix[p.key] = i; val[i] = p.def; }); buildDigits(); buildKnobs(); buildModes(); buildSource(); buildPresets(); buildKeys(); sizeScene(); P.forEach((_, i) => paint(i)); showPreset(); requestAnimationFrame(loop); checkForUpdate(d.version); },
  update(s) {
    if (!P.length) return;
    s.p.forEach((v, i) => { if (!held.has(i) && v !== val[i]) { val[i] = v; paint(i); } });
    live = s; if (s.preset !== presetNo || s.preset < 0 && s.name && s.name !== presetName) { presetNo = Math.max(-1, s.preset); presetName = s.name || presetName; showPreset(); }
    for (const [pos, size, ratio, pan, level] of s.ev) if (grains.length < 400) grains.push({ pos, size, ratio, pan, level, age: 0, life: Math.max(.12, size * s.seconds) });
    if (performance.now() - lastFrame > 60) draw(performance.now()); // no animation frames: draw on every update
    const on = new Set(s.notes); for (const n in keyEls) keyEls[n].classList.toggle("on", on.has(+n));
  }
};
document.addEventListener("contextmenu", e => e.preventDefault());
send({ t: "ready" });
