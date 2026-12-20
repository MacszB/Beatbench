/* Beatbench sidechain editor: the automatic sidechain's curve, trigger, channels, band and presets */
(() => {
const B = BB, $ = B.$, $$ = B.$$;

const LENS = [[1, '1/16'], [2, '1/8'], [3, '1/8 dotted'], [4, '1/4 (a beat)'], [6, '1/4 dotted'], [8, '1/2'], [16, '1 bar']];
const SHAPES = [['pump', 'Pump'], ['smooth', 'Smooth'], ['hard', 'Hard'], ['gentle', 'Gentle'], ['bounce', 'Bounce'], ['swell', 'Swell'], ['gate', 'Gate'], ['ramp', 'Ramp']];
// rhythm strings: x = a dip, o = a soft one (half as deep), - = nothing
const R = s => s.split('').map(c => c == 'x' || c == 'X' ? 1 : c == 'o' || c == 'O' ? .5 : 0);
// presets set the shape, length, depth and band; a rhythm preset brings its own trigger rhythm
const PRESETS = [
  {name:'Classic duck', shape:'pump', len:2, amt:.6},
  {name:'Big pump', shape:'pump', len:4, amt:.85},
  {name:'Subtle glue', shape:'smooth', len:2, amt:.3},
  {name:'Gentle wave', shape:'gentle', len:4, amt:.6},
  {name:'Hard chop', shape:'hard', len:2, amt:1},
  {name:'Clean low end', shape:'pump', len:2, amt:1, band:'low', xover:160},
  {name:'808 room', shape:'gentle', len:1, amt:.85, band:'low', xover:120},
  {name:'Bouncy', shape:'bounce', len:4, amt:.75},
  {name:'Breathing', shape:'swell', len:4, amt:.7},
  {name:'Airy pulse', shape:'pump', len:2, amt:.8, band:'high', xover:1800},
  {name:'Offbeat pump', shape:'pump', len:4, amt:.85, rhythm:'--x---x---x---x-'},
  {name:'Half-time', shape:'pump', len:8, amt:.8, rhythm:'x-------x-------'},
  {name:'Trance gate', shape:'gate', len:1, amt:1, rhythm:'xxxxxxxxxxxxxxxx'},
  {name:'Trance gate (accents)', shape:'gate', len:1, amt:1, rhythm:'xoxoxoxoxoxoxoxo'},
  {name:'Stutter', shape:'ramp', len:1, amt:.9, rhythm:'xx-xx-x-xx-xx-x-'}
];
B.ASC_PRESETS = PRESETS;
const mine = () => B.L.ascPresets || [];
const allPresets = () => [...PRESETS, ...mine()];
const shapeOf = name => JSON.parse(JSON.stringify(B.ASC_SHAPES[name] || B.ASC_SHAPES.pump));
const changed = () => { B.audio.ensure(); B.audio.sync(); B.dirty('mix', 'rack', 'sc'); B.save(); };
const custom = a => { a.preset = 'Custom'; };
// what the preset menu shows: the preset, or the one it started from with "(edited)"
B.ascLabel = a => allPresets().some(p => p.name == a.preset) ? a.preset : a.preset == 'Autopilot' ? 'Autopilot' : a.base ? a.base + ' (edited)' : 'Custom';
const dB = v => v >= .999 ? 'silent' : v <= .001 ? '0 dB' : `${(20 * Math.log10(1 - v)).toFixed(1).replace('-', '−')} dB`;
// a preset's settings onto the sidechain (no undo step of its own)
B.ascApply = (a, p) => {
  a.curve = p.curve ? JSON.parse(JSON.stringify(p.curve)) : shapeOf(p.shape); a.shape = p.curve ? 'custom' : p.shape;
  a.len = p.len || 2; a.amt = p.amt ?? .6; a.band = p.band || 'full'; if (p.xover) a.xover = p.xover;
  a.vel = !!p.vel; a.off = p.off || 0;
  if (p.rhythm) { a.src = 'rhythm'; a.steps = Array.isArray(p.rhythm) ? p.rhythm.slice() : R(p.rhythm); } else if (a.src == 'rhythm') a.src = 'auto';
  a.preset = p.name; a.base = p.name;
};
B.ascPreset = name => {
  const p = allPresets().find(x => x.name == name); if (!p) return false;
  B.commit(); const a = B.asc(); B.ascApply(a, p); a.on = true; B.ascOwn('shape');
  changed(); B.hdr && B.hdr();
  return true;
};
B.ascSetChan = (id, patch) => { B.commit(); const a = B.asc(); B.ascOwn('chan', id); a.chans[id] = {...a.chans[id], ...patch}; delete a.chans[id].ap; changed(); };
// a depth for every channel from what it is: low end all the way, pads and chords a lot, leads and vocals a little, drums left alone
const SMART = {'808s':1, Bass:1, Pads:.8, 'Strings & Brass':.75, 'Chords & Stabs':.75, Keys:.6, Plucks:.55, 'Mallets & Bells':.5, Leads:.5, Vox:.4, FX:.5};
B.ascSmart = () => {
  const a = B.asc(); a.chans = {};
  B.ascCandidates().forEach(c => { const d = c.type == 'vocal' ? .35 : SMART[B.sndCat(c.type)]; a.chans[c.id] = d != null ? {on:true, depth:d} : {on:false}; });
};
// the gaps between trigger hits, in 16th steps: from the rhythm grid, or from the trigger channels in the current pattern
function gaps() {
  let hits = [], len = 16;
  const rh = B.ascRhythm();
  if (rh) rh.forEach((v, i) => { if (+v) hits.push(i); });
  else {
    const p = B.curPat(), set = new Set(); len = p.len;
    B.ascSources().forEach(c => { const d = p.data[c.id]; if (!d) return; d.steps.forEach((v, i) => { if (+v && i < len) set.add(i); }); d.notes.forEach(n => { const i = Math.floor(n.s); if (i >= 0 && i < len) set.add(i); }); });
    hits = [...set].sort((x, y) => x - y);
  }
  if (!hits.length) return [];
  if (hits.length == 1) return [len];
  return hits.map((h, i) => (i + 1 < hits.length ? hits[i + 1] : hits[0] + len) - h);
}
// fit the length to the usual gap between hits
B.ascFit = () => {
  const g = gaps(); if (!g.length) return 0;
  const n = {}; g.forEach(x => n[x] = (n[x] || 0) + 1);
  const gap = +Object.keys(n).sort((x, y) => n[y] - n[x] || x - y)[0];
  const len = [16, 8, 6, 4, 3, 2, 1].find(v => v <= gap) || 1;
  B.asc().len = len; return len;
};

/* ---------- autopilot: listens to the kick and every channel on its own, then sets the curve, length, split and each depth,
   and keeps them up to date as the beat changes. Anything you set by hand becomes yours and it leaves that alone. ---------- */
const AP = {busy:false, again:false, info:null, msg:'', kick:new Map(), part:new Map(), names:'', why:{}};
const apOf = a => { if (!a.ap || typeof a.ap != 'object') a.ap = {on:false}; a.ap.locks = a.ap.locks || {}; a.ap.locks.chans = a.ap.locks.chans || {}; return a.ap; };
B.ascAp = () => apOf(B.asc());
B.ascOwn = (kind, id) => { const a = B.asc(), p = apOf(a); if (!p.on) return; if (kind == 'chan') { p.locks.chans[id] = true; if (a.chans[id]) delete a.chans[id].ap; } else p.locks[kind] = true; };
const W2048 = Float64Array.from({length:2048}, (_, i) => .5 - .5 * Math.cos(2 * Math.PI * i / 2048));
// the average spectrum of the parts of a signal that make sound, and their level
function spec(x, sr, from = 0, to = x.length) {
  const N = 2048, hop = 1024, P = new Float64Array(N / 2 + 1); let fr = 0, e2 = 0, n2 = 0;
  for (let s = from; s + N <= to; s += hop) {
    let e = 0; for (let i = 0; i < N; i++) e += x[s + i] * x[s + i];
    if (e / N < 1e-7) continue; e2 += e; n2 += N;
    const re = new Float64Array(N), im = new Float64Array(N); for (let i = 0; i < N; i++) re[i] = x[s + i] * W2048[i];
    B.VDSP.fft(re, im, false); for (let i = 0; i <= N / 2; i++) P[i] += re[i] * re[i] + im[i] * im[i]; fr++;
  }
  return fr ? {P, sr, N, rms:Math.sqrt(e2 / n2)} : null;
}
const bandE = (S, f1, f2) => { let e = 0; const lo = Math.max(1, Math.floor(f1 / S.sr * S.N)), hi = Math.min(S.N / 2, Math.ceil(f2 / S.sr * S.N)); for (let i = lo; i <= hi; i++) e += S.P[i]; return e; };
// energy in third-octave bands from 31.5 Hz to 8 kHz, adding up to 1
const thirds = S => { const b = []; for (let k = 0; k < 24; k++) b.push(bandE(S, 31.5 * Math.pow(2, k / 3), 31.5 * Math.pow(2, (k + 1) / 3))); const t = b.reduce((x, y) => x + y, 0) || 1e-12; return b.map(v => v / t); };
const plays = c => B.S.patterns.some(p => { const d = p.data[c.id]; return d && ((d.steps || []).some(v => +v) || (d.notes || []).length); }) || (c.type == 'vocal' && (B.S.takes || []).some(t => t.ch == c.id));
async function listenKick(k) {
  const key = k.type + '|' + (+k.vol).toFixed(3) + '|' + (k.tune || 0) + '|' + (k.tone ?? '') + '|' + (k.rel ?? '');
  if (AP.kick.has(key)) return AP.kick.get(key);
  const buf = await B.audio.renderPart(k, {hit:true}); if (!buf) return null;
  const x = buf.getChannelData(0), sr = buf.sampleRate, fr = Math.round(sr * .005), env = [];
  for (let s = 0; s + fr <= x.length; s += fr) { let e = 0; for (let i = s; i < s + fr; i++) e += x[i] * x[i]; env.push(Math.sqrt(e / fr)); }
  let pk = 0, pi = 0; env.forEach((v, i) => { if (v > pk) { pk = v; pi = i; } });
  if (pk < 1e-5) return null;
  let a6 = pi; while (a6 < env.length && env[a6] > pk * .5) a6++;
  let a30 = a6; while (a30 < env.length && env[a30] > pk * .0316) a30++;
  // the body: the strongest low frequency once the click and pitch sweep of the attack are over
  const N = 4096, re = new Float64Array(N), im = new Float64Array(N), s0 = Math.round(sr * .025), s1 = Math.min(x.length, Math.round(sr * .25)), wn = s1 - s0;
  for (let i = 0; i < Math.min(N, wn); i++) re[i] = x[s0 + i] * (.5 - .5 * Math.cos(2 * Math.PI * i / wn));
  B.VDSP.fft(re, im, false);
  let f0 = 55, best = 0; for (let i = Math.ceil(30 / sr * N); i <= Math.floor(200 / sr * N); i++) { const v = re[i] * re[i] + im[i] * im[i]; if (v > best) { best = v; f0 = i * sr / N; } }
  let e = 0, n = 0; for (let i = Math.round(sr * .01); i < Math.min(x.length, Math.round(sr * .16)); i++) { e += x[i] * x[i]; n++; }
  const SK = spec(x, sr);
  const K = {name:k.name, punch:Math.max(.002, a6 * .005 - .01), tail:Math.max(.03, a30 * .005 - .01), f0, split:B.clamp(Math.round(f0 * 2.2 / 5) * 5, 70, 220), rms:Math.sqrt(e / Math.max(1, n)), bands:SK ? thirds(SK) : null};
  AP.kick.set(key, K); return K;
}
async function listenPart(c) {
  const takes = (B.S.takes || []).filter(t => t.ch == c.id);
  const key = c.type == 'vocal' ? 'v|' + takes.map(t => t.id).join() + '|' + (+c.vol).toFixed(3) + JSON.stringify(c.vox || {}) : JSON.stringify(B.S.patterns.map(p => p.data[c.id] || 0)) + '|' + c.type + '|' + (+c.vol).toFixed(3) + '|' + (c.tune || 0) + '|' + B.S.bpm;
  if (AP.part.has(key)) return AP.part.get(key);
  let S = null;
  if (c.type == 'vocal') { const t = takes.find(t => B.vocalBuffer && B.vocalBuffer(t)), buf = t && B.vocalBuffer(t); if (buf) { S = spec(buf.getChannelData(0), buf.sampleRate); if (S) S.rms *= c.vol * c.vol; } }
  else { const buf = await B.audio.renderPart(c); if (buf) S = spec(buf.getChannelData(0), buf.sampleRate); }
  AP.part.set(key, S); if (AP.part.size > 300) AP.part.delete(AP.part.keys().next().value);
  return S;
}
// how deep a channel ducks: by how much its spectrum overlaps the kick's (third-octave bands), and how loud it is next to the kick
// the feel: Clean only clears room for the kick, Groove adds an audible pulse, Pump is the big EDM breathing
const FEEL = {clean:{floor:0, lift:0, rec:0}, groove:{floor:.4, lift:.2, rec:.6}, pump:{floor:.7, lift:.4, rec:.85}};
const blur = b => b.map((v, i) => .5 * v + .25 * (b[i - 1] ?? v) + .25 * (b[i + 1] ?? v));
function depthFor(c, S, K, feel) {
  const F = FEEL[feel] || FEEL.groove, shape = d => Math.round(B.clamp(Math.max(F.floor, d + (1 - d) * F.lift), .15, 1) * 20) / 20;
  if (!S) return {d:shape(c.type == 'vocal' ? .35 : SMART[B.sndCat(c.type)] ?? .5)};
  const cb = blur(thirds(S)), split = K ? K.split : 120, low = bandE(S, 25, split * 1.15) / (bandE(S, 25, 12000) || 1e-12);
  let ov = 0;
  if (K && K.bands) { const kb = blur(K.bands); for (let i = 0; i < cb.length; i++) ov += Math.min(cb[i], kb[i]); }
  ov = Math.max(ov, Math.pow(low, .8)); // energy right under the kick counts in full, even a few hertz off its pitch
  const rel = K && K.rms > 0 ? S.rms / K.rms : .5, lv = Math.min(1, rel * 1.6);
  return {d:shape(.18 + .82 * Math.sqrt(Math.min(1, ov)) * (.55 + .45 * lv)), ov:Math.min(1, ov), rel};
}
// a dip that stays down while the kick punches and is back up as it fades
function kickCurve(K, L, feel) {
  const F = FEEL[feel] || FEEL.groove, h = B.clamp(K.punch, .006, .07), r = B.clamp(Math.max(K.tail, L * F.rec), h + .03, L * .97), x1 = Math.min(.003 / L, .03);
  const pts = [[0, 1, 0], [x1, 0, 0], [Math.max(h / L, x1 + .005), 0, -.4]];
  if (r / L < .93) pts.push([r / L, .97, 0]);
  pts.push([1, 1, 0]);
  return pts.map(q => [+q[0].toFixed(4), q[1], q[2]]);
}
const lenName = n => (LENS.find(l => l[0] == n) || [0, n + ' steps'])[1].replace(/ \(.*\)/, '');
B.ascAutopilot = async (o = {}) => {
  const a = B.asc(), p = apOf(a);
  if (!p.on || !a.on) return false;
  if (AP.busy) { AP.again = true; return false; }
  AP.busy = true; AP.msg = ''; if (o.fresh) { AP.kick.clear(); AP.part.clear(); }
  const src = B.ascSources(), kick = src.find(plays) || src[0] || B.S.channels.find(c => B.isKick(c) && plays(c)), cands = B.ascCandidates().filter(c => !B.isDrum(c) && plays(c));
  AP.names = [kick, ...cands].filter(Boolean).map(c => c.name).slice(0, 5).join(', ');
  if (B.win.isOpen('sc')) render();
  try {
    const L = p.locks, K = kick ? await listenKick(kick) : null, out = {kick:K, len:null, curve:false, split:null, n:0};
    if (!L.shape && a.src != 'rhythm') {
      const g = gaps();
      if (g.length) { const n = {}; g.forEach(x => n[x] = (n[x] || 0) + 1); const gap = +Object.keys(n).sort((x, y) => n[y] - n[x] || x - y)[0]; a.len = [16, 8, 6, 4, 3, 2, 1].find(v => v <= gap) || 1; out.len = a.len; }
      if (K) { a.curve = kickCurve(K, (a.len || 2) * 60 / B.S.bpm / 4, p.feel); a.shape = 'auto'; a.preset = 'Autopilot'; a.base = 'Autopilot'; out.curve = true; }
    }
    if (!L.xover && K) { a.xover = K.split; out.split = K.split; }
    for (const c of B.ascCandidates()) {
      if (L.chans[c.id] || (c.duck && c.duck.src)) continue;
      if (B.isDrum(c)) { a.chans[c.id] = {on:false, ap:true}; AP.why[c.id] = 'Autopilot leaves drums out so the groove keeps its punch. Click it to duck it anyway.'; continue; }
      const S = plays(c) ? await listenPart(c) : null;
      if (!B.chan(c.id) || apOf(B.asc()).locks.chans[c.id]) continue; // gone or taken over while listening
      const r = depthFor(c, S, K, p.feel); a.chans[c.id] = {on:true, depth:r.d, ap:true}; out.n++;
      AP.why[c.id] = r.ov != null ? `Autopilot: its sound overlaps the kick's by ${Math.round(r.ov * 100)}%, and it's ${r.rel >= 1.95 ? 'over twice as loud as' : Math.round(r.rel * 100) + '% as loud as'} the kick` : 'Autopilot: set from what kind of sound it is';
    }
    AP.info = out;
    B.audio.sync(); B.dirty('mix', 'rack'); B.save();
    return true;
  } catch (e) { console.error(e); AP.msg = "Autopilot couldn't listen this time: " + (e && e.message || e); return false; }
  finally { AP.busy = false; if (B.win.isOpen('sc')) render(); if (AP.again) { AP.again = false; setTimeout(() => B.ascAutopilot(), 60); } }
};
// keep up with the beat: new or changed channels, kick pattern, tempo, takes. Settings autopilot itself writes don't count.
let apSig = '', apT = 0;
const hash = str => { let h = 5381; for (let i = 0; i < str.length; i++) h = (h * 33 ^ str.charCodeAt(i)) >>> 0; return h.toString(36); };
const apSigNow = () => {
  const a = B.S.asc; if (!a || !a.on || !a.ap || !a.ap.on) return '';
  return hash([B.S.bpm, a.src, (a.trig || []).join(), a.band, B.S.channels.map(c => [c.id, c.type, (+c.vol).toFixed(2), c.mute ? 1 : 0, c.tune || 0, c.duck && c.duck.src || ''].join(':')).join(','), JSON.stringify(B.S.patterns.map(p => [p.len, p.data])), (B.S.takes || []).map(t => t.id).join(), JSON.stringify(a.ap.locks || {})].join('#'));
};
setInterval(() => { if (!B.S) return; const s = apSigNow(); if (!s) { apSig = ''; return; } if (s != apSig) { const first = !apSig; apSig = s; clearTimeout(apT); apT = setTimeout(() => B.ascAutopilot(), first ? 60 : 700); } }, 1000);
// depth across the song: lighter where it's sparse, all the way where it's busy, as an automation lane you can edit
B.ascSongDepth = () => {
  const S = B.S, a = B.asc(), bars = Math.max(1, Math.ceil(B.songLen() / 16)), tg = new Set(B.ascTargets().map(c => c.id)), src = new Set(B.ascSources().map(c => c.id));
  if (!S.clips.some(B.clipOk)) return {ok:false, msg:'Put some patterns in the playlist first, then it can follow the song.'};
  const busy = new Array(bars).fill(0), kick = new Array(bars).fill(false);
  for (let b = 0; b < bars; b++) {
    const seen = new Set(), b0 = b * 16, b1 = b0 + 16;
    for (const k of S.clips) {
      if (!B.clipOk(k) || (S.tracks[k.t] && S.tracks[k.t].mute)) continue;
      const s0 = k.s, s1 = k.s + B.clipLen(k); if (s1 <= b0 || s0 >= b1) continue;
      if (k.a) { const t = B.take(k.a); if (t && tg.has(t.ch)) seen.add(t.ch); continue; }
      const p = B.pat(k.p); if (!p) continue;
      for (const id in p.data) {
        const d = p.data[id], ch = B.chan(id); if (!d || !ch || ch.mute || (!tg.has(id) && !src.has(id))) continue;
        for (let st = Math.max(b0, Math.floor(s0)); st < Math.min(b1, s1); st++) {
          const l = ((st - k.s + (k.off || 0)) % p.len + p.len) % p.len;
          if (+d.steps[Math.floor(l)] || d.notes.some(n => n.s < l + 1 && n.s + n.l > l)) { if (tg.has(id)) seen.add(id); if (src.has(id)) kick[b] = true; break; }
        }
      }
    }
    busy[b] = seen.size;
  }
  const top = Math.max(...busy); if (!top) return {ok:false, msg:'Nothing in the song ducks yet.'};
  const amt = a.amt ?? .6, val = busy.map(n => Math.round(amt * (.4 + .6 * n / top) * 20) / 20);
  // where no kick plays the depth doesn't matter, so hold the neighbour's value instead of jumping
  for (let b = 0; b < bars; b++) if (!kick[b] && b) val[b] = val[b - 1];
  for (let b = bars - 1; b >= 0; b--) if (!kick[b] && b < bars - 1 && !kick.slice(0, b).some(Boolean)) val[b] = val[b + 1];
  B.commit();
  const pts = [{s:0, v:val[0]}];
  for (let b = 1; b < bars; b++) if (val[b] != val[b - 1]) pts.push({s:b * 16 - 1, v:val[b - 1]}, {s:b * 16, v:val[b]});
  pts.push({s:bars * 16, v:val[bars - 1]});
  let lane = S.autos.find(x => x.ch == 'g' && x.k == 'ascamt');
  if (lane) lane.pts = pts; else { lane = {id:B.nid(), ch:'g', k:'ascamt', pts}; S.autos.push(lane); }
  B.save(); B.dirty('list');
  const lo = Math.min(...val), hi = Math.max(...val);
  return {ok:true, msg:`Sidechain depth now follows the song: ${Math.round(lo * 100)}% where it's sparse, up to ${Math.round(hi * 100)}% where it's busy. Edit the lane in the playlist.`};
};

/* ---------- the window ---------- */
const w = $('#w-sc'), cv = $('#scCurve');
const lenMs = a => (a.len || 2) * 60 / B.S.bpm / 4 * 1000;
let ghost = null, pencil = false, sel = null;
const snapOn = () => !!B.L.ascSnap;
function render() {
  if (!w) return;
  const a = B.asc(), on = a.on, pv = B.audio.ascPreviewing && B.audio.ascPreviewing();
  $('#scSub').textContent = on ? B.ascSummary() : 'off · switch it on to hear it in the song';
  $$('#scOn [data-scon]').forEach(b => b.classList.toggle('on', (b.dataset.scon == '1') == on));
  $('#scOn [data-scon="1"]').classList.toggle('nudge', !on);
  $('#scPrev').classList.toggle('act', !!pv); $('#scPrev').innerHTML = pv ? '■ Stop preview' : '▶ Preview';
  const lab = B.ascLabel(a);
  $('#scPreset').innerHTML = `<optgroup label="Presets">${PRESETS.map(p => `<option${a.preset == p.name ? ' selected' : ''}>${B.esc(p.name)}</option>`).join('')}</optgroup>` +
    (mine().length ? `<optgroup label="Your presets">${mine().map(p => `<option${a.preset == p.name ? ' selected' : ''}>${B.esc(p.name)}</option>`).join('')}</optgroup>` : '') +
    (allPresets().some(p => p.name == a.preset) ? '' : `<option value="Custom" selected>${B.esc(lab)}</option>`);
  $('#scDel').hidden = !mine().some(p => p.name == a.preset);
  $('#scShapes').innerHTML = `<span>Shape</span>${SHAPES.map(([k, n]) => `<button class="tb xs${a.shape == k ? ' on' : ''}" data-scshape="${k}">${n}</button>`).join('')}<button class="tb xs" data-scflip data-h="Mirror the curve in time">Reverse</button>
    <span class="scsp"></span><button class="tb xs tog${pencil ? ' act' : ''}" id="scPencil" data-h="Draw mode: drag across the curve to sketch it freehand (D)">✎ Draw</button><button class="tb xs tog${snapOn() ? ' act' : ''}" id="scSnap" data-h="Snap points to the grid and to 5% steps. Shift does the opposite while you drag, Alt places freely.">Snap</button>`;
  $('#scCtl').innerHTML = `<div class="sck">${B.knob('ascamt', a.amt, {def:.6, scope:'g', label:'Sidechain depth (right-click to automate it in the playlist)', cls:'lg'})}<span>Depth</span><small id="scDb">${dB(a.amt)}</small></div>
    <button class="tb xs" id="scAuto" data-h="Add a Sidechain depth lane in the playlist, to change the depth over the song (deeper in the drop, lighter in the verse)">Automate</button>
    <label class="scl2" data-h="How long one dip lasts, in time with the song">Length <select id="scLen">${LENS.map(([v, n]) => `<option value="${v}"${a.len == v ? ' selected' : ''}>${n}</option>`).join('')}</select><small id="scMs">${Math.round(lenMs(a))} ms</small><button class="tb xs" id="scFit" data-h="Set the length to the usual gap between hits, so each dip recovers right before the next one">Fit to hits</button></label>
    <div class="sck">${B.knob('ascoff', a.off || 0, {min:-.04, max:.04, def:0, bi:true, scope:'g', label:'Sidechain timing: early ducks before the hit, late after it'})}<span>Timing</span></div>
    <button class="tb sm tog${a.vel ? ' act' : ''}" id="scVel" data-h="Softer hits duck less, harder hits more"${a.src == 'rhythm' ? ' disabled' : ''}>Follow velocity</button>`;
  side(a);
  B.paintCtls(w);
  draw();
}
function apText(a) {
  const P = apOf(a), I = AP.info, ms = v => Math.round(v * 1000) + ' ms';
  if (!P.on) return 'Let it listen to your kick and channels and set the curve, length, split and every depth for you. It keeps them up to date as your beat changes.';
  if (!a.on) return 'Switch the sidechain on and autopilot sets it up.';
  if (AP.busy) return `Listening to ${B.esc(AP.names || 'your channels')}…`;
  if (AP.msg) return B.esc(AP.msg);
  if (!I) return 'About to listen…';
  const set = [];
  if (I.curve) set.push('the curve to match it'); if (I.len) set.push(`length ${lenName(I.len)}`);
  if (I.split) set.push(`the split at ${I.split} Hz${a.band == 'full' ? ' (for Lows only)' : ''}`);
  if (I.n) set.push(`${I.n} depth${I.n == 1 ? '' : 's'} from how much each sound overlaps the kick`);
  return (I.kick ? `${B.esc(I.kick.name)}: ${ms(I.kick.punch)} punch, ${ms(I.kick.tail)} tail, body around ${Math.round(I.kick.f0)} Hz. ` : 'No kick to listen to, so depths come from each sound on its own. ') + (set.length ? `Set ${set.join(', ')}. ` : '') + '<span class="apk">Mint</span> values are autopilot\'s; change one and it\'s yours.';
}
function side(a) {
  const kicks = B.S.channels.filter(B.isKick);
  const trig = a.src == 'chans'
    ? `<div class="scchips">${B.S.channels.map(c => `<button class="chip${(a.trig || []).includes(c.id) ? ' on' : ''}" data-sctrig="${c.id}" style="--c:${c.color}">${B.esc(c.name)}</button>`).join('')}</div><p class="scn">${(a.trig || []).length ? 'Every hit on these channels makes the others duck.' : 'Pick one or more channels to trigger it.'}</p>`
    : a.src == 'rhythm'
    ? `<div class="scsteps" data-g="sc-rhythm" data-h="Click a step for a dip, right-click (or Shift-click) for a soft one, drag to paint">${a.steps.map((v, i) => `<i data-scstep="${i}" class="${(i >> 2) % 2 ? 'g' : ''}${+v >= .99 ? ' x' : +v > 0 ? ' x s' : ''}"></i>`).join('')}</div>
       <div class="scfill">${[['Beats', 'x---x---x---x---'], ['Offbeats', '--x---x---x---x-'], ['8ths', 'x-x-x-x-x-x-x-x-'], ['16ths', 'xxxxxxxxxxxxxxxx'], ['Clear', '----------------']].map(([n, r]) => `<button class="tb xs" data-scfill="${r}">${n}</button>`).join('')}
       <button class="tb xs" data-scrot="-1" aria-label="Shift the rhythm one step earlier" data-h="Shift the rhythm one step earlier">◀</button><button class="tb xs" data-scrot="1" aria-label="Shift the rhythm one step later" data-h="Shift the rhythm one step later">▶</button><button class="tb xs" data-scinv data-h="Swap the steps that dip with the ones that don't">Invert</button></div>`
    : `<p class="scn">${kicks.length ? `Every hit on ${kicks.map(c => B.esc(c.name)).join(' and ')}.` : 'No kick yet, so it pumps on every beat. Add a kick to follow it.'}</p>`;
  const cand = B.ascCandidates().sort((x, y) => B.isDrum(x) - B.isDrum(y));
  const rows = cand.map(c => {
    const man = c.duck && c.duck.src, inn = B.ascIn(c) && !man, d = Math.round(B.ascDepth(c) * 100), o = a.chans[c.id], P = apOf(a), mode = !P.on || man ? '' : P.locks.chans[c.id] ? ' you' : o && o.ap ? ' ap' : '';
    return `<div class="scrow${inn ? ' on' : ''}${mode}" data-scch="${c.id}" style="--c:${c.color}"><button class="chip${inn ? ' on' : ''}${man ? ' man' : ''}" data-scin="${c.id}" data-h="${man ? 'Has its own sidechain in the mixer, which it keeps' : inn ? 'Ducks: click to leave it out' : 'Left out: click to duck it too'}"${man ? ' disabled' : ''}>${B.esc(c.name)}</button>
      <input type="range" min="0" max="100" step="1" value="${d}" data-scdepth="${c.id}" aria-label="${B.esc(c.name)} depth"${inn ? '' : ' disabled'}><b title="${mode == ' ap' ? B.esc(AP.why[c.id] || 'Set by autopilot') : mode == ' you' ? 'Set by you: autopilot leaves it alone' : ''}">${inn ? d + '%' : man ? 'own' : 'off'}</b><span class="scgr" data-scgr="${c.id}"><i></i></span></div>`;
  }).join('');
  const f = Math.round(a.xover || 180);
  const P = apOf(a), mine2 = [P.locks.shape ? 'the curve and length' : '', P.locks.xover ? 'the split' : '', ...Object.keys(P.locks.chans).map(id => B.chan(id)?.name).filter(Boolean)].filter(Boolean);
  const apSec = `<section class="scap${P.on ? ' on' : ''}" data-g="sc-autopilot"><h4 data-h="Autopilot listens to your kick and each channel, then sets the curve, length, split and depths for you, and keeps them up to date">Autopilot<span class="seg sm" id="scAp"><button data-scap="0" class="${P.on ? '' : 'on'}">Off</button><button data-scap="1" class="${P.on ? 'on' : ''}">On</button></span></h4>
    ${P.on ? `<div class="scfeel"><span>Feel</span><span class="seg sm" id="scFeel">${[['clean', 'Clean'], ['groove', 'Groove'], ['pump', 'Pump']].map(([k, n]) => `<button data-scfeel="${k}" class="${(P.feel || 'groove') == k ? 'on' : ''}" data-h="${{clean:'Only clears room for the kick: deep where sounds clash, light elsewhere', groove:'Clears room and adds an audible pulse to everything melodic', pump:'The big EDM breathing: everything ducks hard and swells back late'}[k]}">${n}</button>`).join('')}</span></div>` : ''}
    <p class="scn" id="scApMsg">${apText(a)}</p>
    ${P.on && mine2.length ? `<p class="scn">Left to you: ${B.esc(mine2.join(', '))}. <button class="lnk" id="scHand" data-h="Let autopilot take these over again">Hand back</button></p>` : ''}
    <div class="scfill">${P.on ? `<button class="tb xs" id="scListen" data-h="Listen to everything again and redo the settings it manages"${AP.busy ? ' disabled' : ''}>${AP.busy ? 'Listening…' : 'Listen again'}</button>` : ''}<button class="tb xs" id="scSong" data-h="Make an automation lane so the depth follows the song: lighter where it's sparse, all the way where it's busy">Follow the song</button></div></section>`;
  $('#scSide').innerHTML = apSec + `<section data-g="sc-trigger"><h4>Trigger</h4><span class="seg sm" id="scSrc">${[['auto', 'Kick'], ['chans', 'Channels'], ['rhythm', 'Rhythm']].map(([k, n]) => `<button data-scsrc="${k}" class="${a.src == k ? 'on' : ''}">${n}</button>`).join('')}</span>${trig}</section>
    <section data-g="sc-targets"><h4 data-h="Which channels duck, and how deep each one goes">Ducks<span class="scqa"${P.on ? ' hidden' : ''}><button class="tb xs" data-scqa="smart" data-h="Set a depth for each channel by what it is: bass and 808s all the way, pads and chords a lot, leads and vocals a little, drums left alone">Smart</button><button class="tb xs" data-scqa="all" data-h="Every channel at full depth, drums too">All</button><button class="tb xs" data-scqa="reset" data-h="Back to the start: everything melodic at full depth, drums left out">Reset</button></span></h4>${rows || '<p class="scn">Add some channels first.</p>'}</section>
    <section data-g="sc-band"><h4>Band</h4><span class="seg sm" id="scBand">${[['full', 'Full'], ['low', 'Lows only'], ['high', 'Highs only']].map(([k, n]) => `<button data-scband="${k}" class="${(a.band || 'full') == k ? 'on' : ''}">${n}</button>`).join('')}</span>
      ${a.band == 'low' || a.band == 'high' ? `<label class="scx">Split at <input type="range" min="0" max="1000" value="${Math.round(Math.log(f / 40) / Math.log(4000 / 40) * 1000)}" id="scX" aria-label="Crossover frequency"><b id="scXv">${f} Hz</b></label><p class="scn">${a.band == 'low' ? `Only the part below ${f} Hz dips, so the kick gets room and the rest stays full.` : `Only the part above ${f} Hz dips.`}</p>` : '<p class="scn">The whole sound dips.</p>'}</section>`;
}

/* ---------- the curve editor ---------- */
const M = {l:40, r:14, t:14, b:26};
let G = null, drag = null, hov = null, hx = null, stroke = null, base0 = null;
function geo() {
  const d = devicePixelRatio || 1, W = cv.clientWidth, H = cv.clientHeight;
  if (cv.width != Math.round(W * d) || cv.height != Math.round(H * d)) { cv.width = Math.round(W * d); cv.height = Math.round(H * d); }
  const g = cv.getContext('2d'); g.setTransform(d, 0, 0, d, 0, 0);
  return G = {g, W, H, pw:Math.max(10, W - M.l - M.r), ph:Math.max(10, H - M.t - M.b)};
}
const X = x => M.l + x * G.pw, Y = y => M.t + (1 - y) * G.ph;
const ux = px => (px - M.l) / G.pw, uy = py => 1 - (py - M.t) / G.ph;
const mid = (p, i) => { const a = p[i], b = p[i + 1]; return [(a[0] + b[0]) / 2, a[1] + (b[1] - a[1]) * B.ascBend(.5, a[2] || 0)]; };
const curvePath = (g, p, f) => { const n = Math.max(2, Math.round(G.pw)); g.beginPath(); for (let i = 0; i <= n; i++) { const x = i / n, y = f(B.ascCurve(p, x)); i ? g.lineTo(X(x), Y(y)) : g.moveTo(X(x), Y(y)); } };
function draw() {
  if (!cv || !cv.clientWidth || !B.win.isOpen('sc')) return;
  const a = B.asc(), {g, W, H, pw, ph} = geo(), p = a.curve, amt = a.amt ?? .6, steps = a.len || 2;
  g.clearRect(0, 0, W, H); g.fillStyle = '#171a20'; g.fillRect(0, 0, W, H);
  // grid: a line per 16th, lighter ones in between when there's room
  const sub = pw / steps / 4 > 18 ? 4 : pw / steps / 2 > 18 ? 2 : 1;
  for (let i = 0; i <= steps * sub; i++) { const x = Math.round(X(i / (steps * sub))) + .5; g.fillStyle = i % sub ? '#20242c' : '#2b313b'; g.fillRect(x, M.t, 1, ph); }
  [0, .25, .5, .75, 1].forEach(v => { g.fillStyle = v == 1 || v == 0 ? '#2b313b' : '#20242c'; g.fillRect(M.l, Math.round(Y(v)) + .5, pw, 1); });
  g.font = '500 11px Inter,sans-serif'; g.fillStyle = '#7d8596'; g.textAlign = 'right';
  g.fillText('100%', M.l - 6, Y(1) + 4); g.fillText('50%', M.l - 6, Y(.5) + 4); g.fillText('0%', M.l - 6, Y(0) + 4);
  g.textAlign = 'left'; g.fillText('hit', M.l, H - 8);
  g.textAlign = 'right'; g.fillText(`${LENS.find(l => l[0] == steps)?.[1].replace(/ \(.*\)/, '') || steps + ' steps'} · ${Math.round(lenMs(a))} ms`, W - M.r, H - 8); g.textAlign = 'left';
  // where the next hit cuts the dip short
  const cut = [...new Set(gaps())].sort((x, y) => x - y).filter(v => v < steps);
  if (cut.length) {
    g.fillStyle = 'rgba(8,10,13,.45)'; g.fillRect(X(cut[0] / steps), M.t, pw - (X(cut[0] / steps) - M.l), ph);
    cut.forEach((v, i) => { const x = Math.round(X(v / steps)) + .5; g.setLineDash([3, 4]); g.strokeStyle = i ? 'rgba(255,122,133,.35)' : 'rgba(255,122,133,.8)'; g.lineWidth = 1; g.beginPath(); g.moveTo(x, M.t); g.lineTo(x, M.t + ph); g.stroke(); g.setLineDash([]); });
    g.fillStyle = 'rgba(255,122,133,.9)'; g.font = '600 11px Inter,sans-serif'; g.fillText('next hit', X(cut[0] / steps) + 5, M.t + 12);
  }
  // what you hear: the curve scaled by the depth
  const eff = y => 1 - amt * (1 - y);
  curvePath(g, p, eff); g.lineTo(X(1), Y(0)); g.lineTo(X(0), Y(0)); g.closePath();
  const gr = g.createLinearGradient(0, M.t, 0, M.t + ph); gr.addColorStop(0, B.ac(.30)); gr.addColorStop(1, B.ac(.06));
  g.fillStyle = gr; g.fill();
  curvePath(g, p, eff); g.strokeStyle = B.ac(.9); g.lineWidth = 1.5; g.stroke();
  if (amt < .995) { g.setLineDash([4, 4]); g.strokeStyle = 'rgba(240,198,110,.55)'; g.lineWidth = 1; g.beginPath(); g.moveTo(M.l, Math.round(Y(1 - amt)) + .5); g.lineTo(M.l + pw, Math.round(Y(1 - amt)) + .5); g.stroke(); g.setLineDash([]); g.fillStyle = 'rgba(240,198,110,.8)'; g.font = '500 11px Inter,sans-serif'; g.fillText(`depth ${Math.round(amt * 100)}%`, M.l + 6, Y(1 - amt) - 5); }
  // a shape button under the mouse shows itself here first
  if (ghost) { curvePath(g, ghost, y => y); g.setLineDash([5, 4]); g.strokeStyle = 'rgba(223,227,234,.55)'; g.lineWidth = 1.5; g.stroke(); g.setLineDash([]); }
  // the shape you edit
  curvePath(g, p, y => y); g.strokeStyle = '#dfe3ea'; g.lineWidth = 2; g.stroke();
  if (!pencil) {
    for (let i = 0; i < p.length - 1; i++) {
      if (Math.abs(p[i + 1][1] - p[i][1]) < .02 || X(p[i + 1][0]) - X(p[i][0]) < 16) continue;
      const [mx, my] = mid(p, i), on = (hov && hov.kind == 'ten' && hov.i == i) || (drag && drag.kind == 'ten' && drag.i == i);
      g.beginPath(); g.arc(X(mx), Y(my), on ? 5 : 3.5, 0, Math.PI * 2); g.fillStyle = on ? B.ac() : '#171a20'; g.fill(); g.strokeStyle = on ? B.ac() : '#929bad'; g.lineWidth = 1.5; g.stroke();
    }
    p.forEach((q, i) => {
      const on = (hov && hov.kind == 'node' && hov.i == i) || (drag && drag.kind == 'node' && drag.i == i), s = sel === i;
      if (s) { g.beginPath(); g.arc(X(q[0]), Y(q[1]), 11, 0, Math.PI * 2); g.strokeStyle = B.ac(.6); g.lineWidth = 2; g.stroke(); }
      g.beginPath(); g.arc(X(q[0]), Y(q[1]), on || s ? 7 : 5.5, 0, Math.PI * 2); g.fillStyle = on || s ? B.ac() : '#262b34'; g.fill(); g.strokeStyle = on || s ? '#e9fffa' : '#dfe3ea'; g.lineWidth = 2; g.stroke();
    });
  }
  // where it is right now
  const now = B.audio.ascNow && B.audio.ascNow();
  if (now && (a.on || B.audio.ascPreviewing())) { const x = X(now.phase), y = Y(1 - amt * now.lvl * (1 - B.ascCurve(p, now.phase))); g.fillStyle = 'rgba(255,255,255,.35)'; g.fillRect(Math.round(x), M.t, 1, ph); g.beginPath(); g.arc(x, y, 5, 0, Math.PI * 2); g.fillStyle = '#fff'; g.shadowColor = B.ac(); g.shadowBlur = 10; g.fill(); g.shadowBlur = 0; }
  // readouts: the point being moved or picked, else what the curve does under the mouse
  const label = (txt, x, y) => { g.font = '600 12px Inter,sans-serif'; const tw = g.measureText(txt).width; x = Math.min(Math.max(M.l + 4, x), W - M.r - tw - 8); y = Math.max(M.t + 16, y); g.fillStyle = 'rgba(16,19,26,.85)'; g.fillRect(x - 4, y - 13, tw + 8, 18); g.fillStyle = '#dfe3ea'; g.fillText(txt, x, y); };
  const pt = drag && drag.kind == 'node' ? drag.i : sel;
  if (pt != null && p[pt]) { const q = p[pt]; label(`${Math.round(q[0] * lenMs(a))} ms · ${Math.round(q[1] * 100)}% · ${dB(1 - q[1])}`, X(q[0]) + 12, Y(q[1]) - 12); }
  else if (hx != null && !drag && !stroke) {
    const x = X(hx), v = eff(B.ascCurve(p, hx)); g.fillStyle = 'rgba(223,227,234,.25)'; g.fillRect(Math.round(x), M.t, 1, ph);
    label(`${Math.round(hx * lenMs(a))} ms: ${Math.round(v * 100)}% (${dB(1 - v)})`, x + 8, M.t + 30);
  }
  if (pencil && !stroke) { g.fillStyle = B.ac(.85); g.font = '600 11px Inter,sans-serif'; g.fillText('✎ Drag across to draw', M.l + 8, M.t + ph - 8); }
}
function hit(px, py) {
  const p = B.asc().curve;
  for (let i = p.length - 1; i >= 0; i--) if (Math.hypot(X(p[i][0]) - px, Y(p[i][1]) - py) < 10) return {kind:'node', i};
  for (let i = 0; i < p.length - 1; i++) {
    if (Math.abs(p[i + 1][1] - p[i][1]) < .02 || X(p[i + 1][0]) - X(p[i][0]) < 16) continue;
    const [mx, my] = mid(p, i); if (Math.hypot(X(mx) - px, Y(my) - py) < 9) return {kind:'ten', i};
  }
  return null;
}
const pos = e => { const r = cv.getBoundingClientRect(); return [e.clientX - r.left, e.clientY - r.top]; };
const edited = a => { a.shape = 'custom'; custom(a); B.ascOwn('shape'); };
// snapping: the Snap switch, Shift flips it while dragging, Alt turns it off
const snaps = e => !e.altKey && (snapOn() != !!e.shiftKey);
const snapX = x => { const div = (B.asc().len || 2) * 4; return Math.round(x * div) / div; };
// freehand: the stroke replaces the curve where it was drawn, simplified to a few points
function rdp(pts, eps) {
  if (pts.length < 3) return pts;
  const [ax, ay] = pts[0], [bx, by] = pts[pts.length - 1], dx = bx - ax, dy = by - ay, L = Math.hypot(dx, dy) || 1e-9;
  let mi = 0, md = 0;
  for (let i = 1; i < pts.length - 1; i++) { const d = Math.abs(dy * pts[i][0] - dx * pts[i][1] + bx * ay - by * ax) / L; if (d > md) { md = d; mi = i; } }
  return md > eps ? [...rdp(pts.slice(0, mi + 1), eps).slice(0, -1), ...rdp(pts.slice(mi), eps)] : [pts[0], pts[pts.length - 1]];
}
function applyStroke(a) {
  const N = 120, bins = new Array(N + 1).fill(null);
  stroke.forEach(([x, y]) => { const i = Math.round(Math.max(0, Math.min(1, x)) * N); bins[i] = Math.max(0, Math.min(1, y)); });
  const filled = bins.map((v, i) => v == null ? null : [i / N, v]).filter(Boolean); if (!filled.length) return;
  const x0 = filled[0][0], x1 = filled[filled.length - 1][0];
  const inner = []; for (let i = 0; i < filled.length; i++) { inner.push(filled[i]); const nx = filled[i + 1]; if (nx) for (let j = Math.round(filled[i][0] * N) + 1; j < Math.round(nx[0] * N); j++) { const u = (j / N - filled[i][0]) / (nx[0] - filled[i][0]); inner.push([j / N, filled[i][1] + (nx[1] - filled[i][1]) * u]); } }
  const simp = rdp(inner, .012).map(([x, y]) => [+x.toFixed(4), +y.toFixed(4), 0]);
  const before = base0.filter(q => q[0] < x0 - 1e-6), after = base0.filter(q => q[0] > x1 + 1e-6);
  let pts = [...before, ...simp, ...after].map(q => q.slice());
  if (pts[0][0] > 0) pts.unshift([0, +B.ascCurve(base0, 0).toFixed(4), 0]); else pts[0][0] = 0;
  if (pts[pts.length - 1][0] < 1) pts.push([1, +B.ascCurve(base0, 1).toFixed(4), 0]); else pts[pts.length - 1][0] = 1;
  if (pts.length > 40) pts = rdp(pts, .02).map(q => [q[0], q[1], q[2] || 0]);
  a.curve = pts;
}
cv.addEventListener('pointerdown', e => {
  if (e.button != 0) return;
  geo(); const [px, py] = pos(e);
  cv.focus({preventScroll:true});
  if (pencil) { const a = B.asc(); cv.setPointerCapture(e.pointerId); B.c1(); base0 = JSON.parse(JSON.stringify(a.curve)); stroke = [[ux(px), uy(py)]]; sel = null; applyStroke(a); edited(a); draw(); return; }
  const h = hit(px, py);
  if (!h) { if (sel != null) { sel = null; draw(); } return; }
  if (h.kind == 'node') sel = h.i;
  cv.setPointerCapture(e.pointerId); B.c1(); drag = h; draw();
});
cv.addEventListener('pointermove', e => {
  geo(); const [px, py] = pos(e), a = B.asc(), p = a.curve, inPlot = px >= M.l && px <= M.l + G.pw && py >= M.t - 6 && py <= M.t + G.ph + 6;
  if (stroke) { stroke.push([ux(px), uy(py)]); applyStroke(a); draw(); return; }
  if (!drag) {
    const h = pencil ? null : hit(px, py), nhx = inPlot && !h ? Math.max(0, Math.min(1, ux(px))) : null;
    if ((h && h.kind + h.i) != (hov && hov.kind + hov.i) || nhx != hx) { hov = h; hx = nhx; draw(); }
    cv.style.cursor = pencil ? 'crosshair' : h ? (h.kind == 'ten' ? 'ns-resize' : 'grab') : 'crosshair'; return;
  }
  cv.style.cursor = drag.kind == 'ten' ? 'ns-resize' : 'grabbing';
  if (drag.kind == 'node') {
    const i = drag.i, q = p[i]; let x = ux(px), y = B.clamp(uy(py), 0, 1);
    if (snaps(e)) { x = snapX(x); y = Math.round(y * 20) / 20; }
    else if (!e.altKey) { if (y > .98) y = 1; else if (y < .02) y = 0; else if (Math.abs(y - .5) < .015) y = .5; }
    if (i == 0) x = 0; else if (i == p.length - 1) x = 1; else x = B.clamp(x, p[i - 1][0] + .002, p[i + 1][0] - .002);
    q[0] = +x.toFixed(4); q[1] = +y.toFixed(4);
  } else {
    const i = drag.i, [, y0] = p[i], [, y1] = p[i + 1];
    if (Math.abs(y1 - y0) > .02) {
      const f = B.clamp((uy(py) - y0) / (y1 - y0), .03, .97);
      const t = f <= .5 ? (Math.log(f) / Math.log(.5) - 1) / 3 : (1 - Math.log(1 - f) / Math.log(.5)) / 3;
      p[i][2] = +B.clamp(t, -1, 1).toFixed(3);
    }
  }
  edited(a); draw();
});
const end = () => { if (!drag && !stroke) return; drag = null; stroke = null; base0 = null; B.endGesture(); B.save(); render(); B.dirty('mix'); };
cv.addEventListener('pointerup', end);
cv.addEventListener('pointercancel', end);
cv.addEventListener('pointerleave', () => { if ((hov || hx != null) && !drag) { hov = null; hx = null; draw(); } });
cv.addEventListener('dblclick', e => {
  if (pencil) return;
  geo(); const [px, py] = pos(e), a = B.asc(), p = a.curve, h = hit(px, py);
  B.commit();
  if (h && h.kind == 'node') { if (h.i > 0 && h.i < p.length - 1) { p.splice(h.i, 1); sel = null; } else return; }
  else if (h && h.kind == 'ten') p[h.i][2] = 0;
  else {
    let x = ux(px), y = B.clamp(uy(py), 0, 1); if (x <= 0 || x >= 1) return;
    if (snaps(e)) { x = snapX(x); y = Math.round(y * 20) / 20; }
    const i = p.findIndex(q => q[0] > x); if (i < 1 || Math.abs(p[i - 1][0] - x) < .002) return;
    p.splice(i, 0, [+x.toFixed(4), +y.toFixed(4), 0]); sel = i;
  }
  edited(a); B.save(); render(); B.dirty('mix');
});
cv.addEventListener('contextmenu', e => {
  e.preventDefault(); if (pencil) return; geo();
  const [px, py] = pos(e), a = B.asc(), p = a.curve, h = hit(px, py); if (!h) return;
  if (h.kind == 'node' && (h.i == 0 || h.i == p.length - 1)) return;
  B.commit(); if (h.kind == 'node') { p.splice(h.i, 1); sel = null; } else p[h.i][2] = 0;
  edited(a); B.save(); render(); B.dirty('mix');
});
// keys on the curve: arrows move the picked point (Shift for bigger steps), Delete removes it, Tab picks the next one, D draws
let kt = 0;
cv.addEventListener('keydown', e => {
  const a = B.asc(), p = a.curve, k = e.key;
  if (k == 'd' || k == 'D') { if (e.ctrlKey || e.metaKey || e.altKey) return; e.preventDefault(); e.stopPropagation(); pencil = !pencil; render(); return; }
  if (k == 'Tab') { if (sel == null && e.shiftKey) return; const n = sel == null ? 0 : sel + (e.shiftKey ? -1 : 1); if (n < 0 || n >= p.length) { sel = null; draw(); return; } e.preventDefault(); e.stopPropagation(); sel = n; draw(); return; }
  if (sel == null || !p[sel]) return;
  if (k == 'Escape') { e.stopPropagation(); sel = null; draw(); return; }
  if (k == 'Delete' || k == 'Backspace') { e.preventDefault(); e.stopPropagation(); if (sel > 0 && sel < p.length - 1) { B.commit(); p.splice(sel, 1); sel = Math.min(sel, p.length - 1); edited(a); B.save(); render(); } return; }
  const d = {ArrowLeft:[-1, 0], ArrowRight:[1, 0], ArrowUp:[0, 1], ArrowDown:[0, -1]}[k]; if (!d) return;
  e.preventDefault(); e.stopPropagation();
  B.c1(); const q = p[sel], step = e.shiftKey ? 1 / ((a.len || 2) * 4) : .005;
  if (d[0] && sel > 0 && sel < p.length - 1) q[0] = +B.clamp(q[0] + d[0] * step, p[sel - 1][0] + .002, p[sel + 1][0] - .002).toFixed(4);
  if (d[1]) q[1] = +B.clamp(q[1] + d[1] * (e.shiftKey ? .1 : .01), 0, 1).toFixed(4);
  edited(a); draw(); clearTimeout(kt); kt = setTimeout(() => { B.endGesture(); B.save(); render(); B.dirty('mix'); }, 500);
});
cv.addEventListener('blur', () => { if (sel != null) { sel = null; draw(); } });

/* ---------- controls ---------- */
w.addEventListener('click', e => {
  const a = B.asc(), t = e.target;
  const on = t.closest('[data-scon]'); if (on) { B.setAsc(on.dataset.scon == '1'); return; }
  if (t.closest('#scPrev')) { B.audio.ascPreview(!B.audio.ascPreviewing()); return; }
  const apb = t.closest('[data-scap]');
  if (apb) {
    B.commit(); const P = apOf(a); P.on = apb.dataset.scap == '1';
    if (P.on) { P.locks = {chans:{}}; a.on = true; AP.info = null; } else Object.values(a.chans).forEach(o => delete o.ap);
    changed(); B.hdr && B.hdr();
    if (P.on) { B.toast('Autopilot is listening to your kick and channels'); B.ascAutopilot({fresh:true}); }
    return;
  }
  if (t.closest('#scListen')) { B.ascAutopilot({fresh:true}); return; }
  const fe = t.closest('[data-scfeel]'); if (fe) { B.commit(); apOf(a).feel = fe.dataset.scfeel; changed(); B.ascAutopilot(); return; }
  if (t.closest('#scHand')) { B.commit(); apOf(a).locks = {chans:{}}; changed(); B.ascAutopilot(); return; }
  if (t.closest('#scSong')) { const r = B.ascSongDepth(); B.toast(r.msg); if (r.ok) render(); return; }
  const st = t.closest('[data-scpstep]'); if (st) { const list = allPresets(), i = list.findIndex(p => p.name == (a.preset == 'Custom' ? a.base : a.preset)), n = list[(i + +st.dataset.scpstep + list.length) % list.length]; if (n && B.ascPreset(n.name)) B.hint(`<b>${B.esc(n.name)}</b> · ${B.esc(B.ascSummary())}`, true); return; }
  const sh = t.closest('[data-scshape]'); if (sh) { B.commit(); B.ascOwn('shape'); a.curve = shapeOf(sh.dataset.scshape); a.shape = sh.dataset.scshape; ghost = null; sel = null; custom(a); changed(); return; }
  if (t.closest('[data-scflip]')) { B.commit(); B.ascOwn('shape'); a.curve = a.curve.slice().reverse().map((q, i, r) => [+(1 - q[0]).toFixed(4), q[1], -(r[i + 1] ? r[i + 1][2] || 0 : 0)]); a.shape = 'custom'; sel = null; custom(a); changed(); return; }
  if (t.closest('#scPencil')) { pencil = !pencil; sel = null; render(); cv.focus({preventScroll:true}); return; }
  if (t.closest('#scSnap')) { B.L.ascSnap = !snapOn(); B.saveL(); render(); return; }
  if (t.closest('#scAuto')) { B.addAuto('g', 'ascamt'); return; }
  if (t.closest('#scFit')) { B.commit(); B.ascOwn('shape'); const n = B.ascFit(); if (!n) { B.toast('No hits to fit to yet'); return; } custom(a); changed(); B.toast(`Length set to ${LENS.find(l => l[0] == n)[1]}, the usual gap between hits`); return; }
  const src = t.closest('[data-scsrc]'); if (src) { B.commit(); a.src = src.dataset.scsrc; if (a.src == 'chans' && !(a.trig || []).length) a.trig = B.S.channels.filter(B.isKick).map(c => c.id).slice(0, 1); changed(); return; }
  const tr = t.closest('[data-sctrig]'); if (tr) { B.commit(); const s = new Set(a.trig || []), id = tr.dataset.sctrig; s.has(id) ? s.delete(id) : s.add(id); a.trig = [...s]; changed(); return; }
  const fl = t.closest('[data-scfill]'); if (fl) { B.commit(); a.steps = R(fl.dataset.scfill); custom(a); changed(); return; }
  const rot = t.closest('[data-scrot]'); if (rot) { B.commit(); const d = +rot.dataset.scrot; a.steps = a.steps.map((_, i) => a.steps[(i - d + 16) % 16]); custom(a); changed(); return; }
  if (t.closest('[data-scinv]')) { B.commit(); a.steps = a.steps.map(v => +v ? 0 : 1); custom(a); changed(); return; }
  const qa = t.closest('[data-scqa]');
  if (qa) {
    B.commit(); const k = qa.dataset.scqa;
    if (k == 'smart') B.ascSmart(); else if (k == 'all') { a.chans = {}; B.ascCandidates().forEach(c => a.chans[c.id] = {on:true, depth:1}); } else a.chans = {};
    changed(); B.toast(k == 'smart' ? 'Depths set by instrument: bass all the way, pads a lot, leads and vocals a little' : k == 'all' ? 'Every channel ducks at full depth' : 'Back to the start: melodic channels duck, drums stay out'); return;
  }
  const inn = t.closest('[data-scin]'); if (inn) { const c = B.chan(inn.dataset.scin); if (c) B.ascSetChan(c.id, {on:!B.ascIn(c)}); return; }
  const bd = t.closest('[data-scband]'); if (bd) { B.commit(); a.band = bd.dataset.scband; if (a.band == 'high' && (a.xover || 0) < 600) a.xover = 1800; if (a.band == 'low' && (a.xover || 0) > 600) a.xover = 180; custom(a); changed(); return; }
  if (t.closest('#scVel')) { B.commit(); a.vel = !a.vel; custom(a); changed(); return; }
  if (t.closest('#scSave')) { savePreset(); return; }
  if (t.closest('#scDel')) { B.L.ascPresets = mine().filter(p => p.name != a.preset); B.commit(); custom(a); a.base = null; B.saveL(); B.save(); render(); B.toast('Preset deleted'); }
});
// a shape button shows its curve on the canvas before you click it
w.addEventListener('pointerover', e => { const sh = e.target.closest && e.target.closest('[data-scshape]'); const ng = sh ? shapeOf(sh.dataset.scshape) : null; if (JSON.stringify(ng) != JSON.stringify(ghost)) { ghost = ng; draw(); } });
w.addEventListener('pointerleave', () => { if (ghost) { ghost = null; draw(); } });
// hold to hear the mix without the sidechain
const by = $('#scBy');
const byOff = () => { if (B.audio.ascBypassed()) { B.audio.ascBypass(false); by.classList.remove('act'); } };
by.addEventListener('pointerdown', e => { if (e.button) return; by.setPointerCapture(e.pointerId); B.audio.ascBypass(true); by.classList.add('act'); });
by.addEventListener('pointerup', byOff); by.addEventListener('pointercancel', byOff); by.addEventListener('lostpointercapture', byOff);
by.addEventListener('keydown', e => { if ((e.key == ' ' || e.key == 'Enter') && !e.repeat) { e.preventDefault(); e.stopPropagation(); B.audio.ascBypass(true); by.classList.add('act'); } });
by.addEventListener('keyup', e => { if (e.key == ' ' || e.key == 'Enter') { e.preventDefault(); e.stopPropagation(); byOff(); } });
// the rhythm grid: click a step for a dip, right-click or Shift-click for a soft one, drag to paint
let paint = null;
w.addEventListener('pointerdown', e => {
  const st = e.target.closest('[data-scstep]'); if (!st || (e.button != 0 && e.button != 2)) return;
  const a = B.asc(), i = +st.dataset.scstep, v = +a.steps[i], soft = e.button == 2 || e.shiftKey;
  B.commit(); paint = soft ? (v > 0 && v < .99 ? 1 : .5) : v ? 0 : 1; a.steps[i] = paint; paintStep(st, paint); custom(a); B.audio.sync();
});
w.addEventListener('contextmenu', e => { if (e.target.closest('[data-scstep]')) e.preventDefault(); });
const paintStep = (st, v) => { st.classList.toggle('x', v > 0); st.classList.toggle('s', v > 0 && v < .99); };
w.addEventListener('pointerover', e => { if (paint == null || !e.buttons) return; const st = e.target.closest('[data-scstep]'); if (!st) return; const a = B.asc(), i = +st.dataset.scstep; if (a.steps[i] != paint) { a.steps[i] = paint; paintStep(st, paint); } });
addEventListener('pointerup', () => { if (paint != null) { paint = null; B.save(); render(); B.dirty('mix'); } });
w.addEventListener('input', e => {
  const a = B.asc();
  if (e.target.dataset.scdepth) {
    const id = e.target.dataset.scdepth; B.c1(); B.ascOwn('chan', id); a.chans[id] = {...a.chans[id], depth:+e.target.value / 100}; delete a.chans[id].ap; custom(a); e.target.closest('.scrow').classList.replace('ap', 'you');
    const b = e.target.parentElement.querySelector('b'); if (b) b.textContent = e.target.value + '%'; B.audio.sync(); return;
  }
  if (e.target.id == 'scX') {
    B.c1(); B.ascOwn('xover'); a.xover = Math.round(40 * Math.pow(4000 / 40, +e.target.value / 1000)); custom(a);
    $('#scXv').textContent = a.xover + ' Hz'; B.audio.sync();
  }
});
w.addEventListener('change', e => {
  const a = B.asc();
  if (e.target.dataset.scdepth || e.target.id == 'scX') { B.endGesture(); B.save(); render(); B.dirty('mix'); return; }
  if (e.target.id == 'scLen') { B.commit(); B.ascOwn('shape'); a.len = +e.target.value; custom(a); changed(); return; }
  if (e.target.id == 'scPreset') { if (B.ascPreset(e.target.value)) B.toast(`Sidechain: ${e.target.value} · ${B.ascSummary()}`); }
});
function savePreset() {
  const h = $('#scSave'); if (!h) return;
  const box = document.createElement('span'); box.className = 'vsave';
  box.innerHTML = '<input maxlength="30" placeholder="Preset name" aria-label="Preset name"><button class="tb xs pri">Save</button>';
  h.replaceWith(box); const i = box.querySelector('input'); i.focus();
  const done = ok => {
    const name = i.value.trim(), a = B.asc();
    if (ok && name) {
      if (PRESETS.some(p => p.name.toLowerCase() == name.toLowerCase())) { B.toast('A built-in preset has that name. Pick another.'); i.focus(); return; }
      const p = {name, curve:JSON.parse(JSON.stringify(a.curve)), len:a.len, amt:a.amt, band:a.band, xover:a.xover, vel:a.vel, off:a.off};
      if (a.src == 'rhythm') p.rhythm = a.steps.slice();
      B.L.ascPresets = [...mine().filter(x => x.name != name), p]; B.commit(); a.preset = name; a.base = name; B.saveL(); B.save(); B.toast(`Saved preset ${name}`);
    }
    box.replaceWith(h); render();
  };
  i.onkeydown = ev => { ev.stopPropagation(); if (ev.key == 'Enter') done(true); if (ev.key == 'Escape') done(false); };
  box.querySelector('button').onclick = () => done(true);
}

/* ---------- live: playhead on the curve and the rhythm grid, how far each channel is down, and the toolbar button pumping along ---------- */
let wasLive = false, lastStep = -1;
const red = () => { const now = B.audio.ascNow && B.audio.ascNow(), a = B.S.asc; return now && a && (a.on || B.audio.ascPreviewing()) && !B.audio.ascBypassed() ? (a.amt ?? .6) * now.lvl * (1 - B.ascCurve(a.curve, now.phase)) : 0; };
B.on('frame', () => {
  const r = red(), ab = $('#ascBtn');
  if (r || ab.style.getPropertyValue('--gr')) ab.style.setProperty('--gr', r ? r.toFixed(3) : '');
  if (!B.win.isOpen('sc')) return;
  if (chanSig() != sig) { sig = chanSig(); render(); }
  const live = !!(B.audio.ascNow && B.audio.ascNow());
  if (!live && !wasLive) return;
  wasLive = live; draw();
  const tg = new Set(B.ascTargets().map(c => c.id));
  document.querySelectorAll('#scSide [data-scgr]').forEach(el => { const id = el.dataset.scgr; el.firstChild.style.transform = `scaleX(${tg.has(id) ? Math.min(1, r * B.ascDepth(B.chan(id) || {})) : 0})`; });
  const st = live ? B.audio.ascStep() : -1;
  if (st != lastStep) { document.querySelectorAll('#scSide [data-scstep]').forEach(el => el.classList.toggle('now', +el.dataset.scstep == st)); lastStep = st; }
});
B.on('ascPreview', () => { if (B.win.isOpen('sc')) render(); });
// knobs redraw the curve while they turn (a full render would swap the knob out from under the mouse)
B.on('param', (scope, k) => {
  if (scope != 'g' || (k != 'ascamt' && k != 'ascoff') || !B.win.isOpen('sc')) return;
  const a = B.asc(), sel2 = $('#scPreset');
  if (sel2 && sel2.value != 'Custom') { [...sel2.options].filter(o => o.value == 'Custom').forEach(o => o.remove()); sel2.add(new Option(B.ascLabel(a), 'Custom')); sel2.value = 'Custom'; }
  if (k == 'ascamt') { const d = $('#scDb'); if (d) d.textContent = dB(a.amt); }
  draw();
});
// the channel list, tempo or trigger hits changed: show it
let sig = '';
const chanSig = () => B.S.bpm + '|' + B.S.cur + '|' + B.S.channels.map(c => c.id + c.name + c.color + c.type + (c.duck && c.duck.src || '')).join('|') + '|' + B.ascSources().map(c => { const d = B.curPat().data[c.id]; return d ? d.steps.join('') + d.notes.length : ''; }).join('/');
B.views.sc = {render:() => { sig = chanSig(); render(); }};
B.on('reload', () => { sel = null; if (B.win.isOpen('sc')) render(); });
new ResizeObserver(() => { if (B.win.isOpen('sc')) draw(); }).observe(cv);
})();
