/* Beatbench sampler: the window where a sampler channel's sample is trimmed, faded, tuned, fitted to the tempo, looped, chopped
   and shaped. The waveform shows the sample as it plays (reversed when Reverse is on); every marker is a position in it. */
(() => {
const B = BB, $ = B.$, $$ = B.$$;
const w = $('#w-smp'), cv = $('#smpCv'), ov = $('#smpOv');
const views = {}; // zoom per channel: the part of the sample on screen, as fractions
let hits = [], drag = null, hover = -1, sel = null;

const curCh = () => {
  const c = B.chan(B.L && B.L.smpCh); if (c && c.type == 'sampler') return c;
  const s = B.selCh(); if (s && s.type == 'sampler') return s;
  return B.S.channels.find(x => x.type == 'sampler') || null;
};
B.smpCh = curCh;
const vw = ch => views[ch.id] || (views[ch.id] = {v0:0, v1:1});
const info = ch => ch && ch.smp && ch.smp.sid ? B.smpInfo(ch.smp.sid) : null;
const dur0 = ch => { const i = info(ch); return i ? i.dur : 1; };
const regSec = ch => (ch.smp.e - ch.smp.s) * dur0(ch);
const loopSec = ch => (ch.smp.lb - ch.smp.la) * dur0(ch);
const fmtS = s => s < 1 ? Math.round(s * 1000) + ' ms' : s < 10 ? s.toFixed(2) + ' s' : s.toFixed(1) + ' s';
const pct = v => Math.round(v * 100) + '%';
const hz = f => f >= 1000 ? (f / 1000).toFixed(f >= 10000 ? 0 : 1) + ' kHz' : Math.round(f) + ' Hz';
const snapOn = () => B.L.smpSnap !== false;
const zero = (m, f) => snapOn() ? B.smpZero(m, f) : f;

/* ---------- controls: sliders, switches, choices ---------- */
const sq = max => ({to:v => Math.sqrt(B.clamp(v / max, 0, 1)), from:x => x * x * max});
const lin = (lo, hi) => ({to:v => (v - lo) / (hi - lo), from:x => lo + x * (hi - lo)});
const getK = (o, k) => k.split('.').reduce((a, p) => a && a[p], o);
const setK = (o, k, v) => { const p = k.split('.'), last = p.pop(), t = p.reduce((a, q) => a[q], o); t[last] = v; };
const SLD = {
  fi:{label:'Fade in', map:c => sq(Math.max(.002, Math.min(5, regSec(c)))), fmt:fmtS, help:'Fades the sample in from where it starts, so a cut in the middle of a sound starts smoothly. You can also drag the dot at the top of the start line.'},
  fo:{label:'Fade out', map:c => sq(Math.max(.002, Math.min(5, regSec(c)))), fmt:fmtS, help:'Fades the end of the sample out, so it stops without a click. You can also drag the dot at the top of the end line.'},
  gain:{label:'Volume', map:() => lin(-24, 24), round:.1, fmt:v => (v > 0 ? '+' : '') + v.toFixed(1) + ' dB', help:'Turns the sample up or down before the channel volume'},
  tune:{label:'Tune', ch:true, map:() => lin(-24, 24), round:1, fmt:v => (v > 0 ? '+' : '') + Math.round(v) + ' semitones', help:'Moves every note up or down in semitones (the same as the Tune knob under the channel rack)'},
  fine:{label:'Fine tune', map:() => lin(-100, 100), round:1, fmt:v => (v > 0 ? '+' : '') + Math.round(v) + ' cents', help:'Small pitch corrections, in hundredths of a semitone. Detect sets it for you.'},
  'env.a':{label:'Attack', map:() => sq(4), fmt:fmtS, help:'How long each note takes to fade up'},
  'env.d':{label:'Decay', map:() => sq(4), fmt:fmtS, help:'How long it takes to fall from full volume to the sustain level'},
  'env.s':{label:'Sustain', map:() => lin(0, 1), fmt:pct, help:'The level while you hold the note'},
  'env.r':{label:'Release', map:() => sq(4), fmt:fmtS, help:'How long the sound fades after the note ends'},
  'flt.cut':{label:'Cutoff', map:() => lin(0, 1), fmt:v => hz(20 * Math.pow(1000, v)), help:'Where the filter starts working'},
  'flt.res':{label:'Resonance', map:() => lin(0, 1), fmt:pct, help:'A peak at the cutoff: more makes the filter sing'},
  xf:{label:'Loop crossfade', map:c => sq(Math.max(.002, Math.min(1, loopSec(c) / 2))), fmt:fmtS, help:'Blends the end of the loop into what comes just before its start, so the jump back is smooth'},
  'sl.sens':{label:'Sensitivity', map:() => lin(0, 1), fmt:pct, help:'Higher finds softer hits'}
};
const val = (c, k) => SLD[k].ch ? c[k] || 0 : getK(c.smp, k);
function slider(c, k, dis) {
  const d = SLD[k], v = val(c, k), x = Math.round(B.clamp(d.map(c).to(v), 0, 1) * 1000);
  return `<label class="vsl${dis ? ' dis' : ''}" data-h="${B.esc(d.help)}"><span>${d.label}</span><input type="range" data-sk="${k}" min="0" max="1000" value="${x}" aria-label="${d.label}"${dis ? ' tabindex="-1"' : ''}><b data-sv="${k}">${d.fmt(v)}</b></label>`;
}
const seg = (k, cur, opts, help = '') => `<span class="seg sm"${help ? ` data-h="${B.esc(help)}"` : ''}>${opts.map(([v, l]) => `<button data-sg="${k}" data-v="${v}" class="${String(cur) == String(v) ? 'on' : ''}">${l}</button>`).join('')}</span>`;
const tog = (k, on, label, help) => `<button class="tb sm tog${on ? ' act' : ''}" data-tg="${k}" aria-pressed="${!!on}" data-h="${B.esc(help)}">${label}</button>`;
const ROOTS = () => Array.from({length:97}, (_, i) => i + 12);
const FITS = [[0, 'Off'], [-1, 'Auto'], [1, '1 beat'], [2, '2 beats'], [4, '1 bar'], [8, '2 bars'], [16, '4 bars'], [32, '8 bars']];

function controls(c) {
  const m = c.smp, i = info(c), has = !!i, env = m.env, f = m.flt, sl = m.sl;
  const beats = has ? B.smpFitBeats(m, regSec(c)) : 0, rs = has ? regSec(c) : 0;
  const fitNote = !has ? '' : beats ? `${fmtS(rs)} fits ${beats >= 4 && beats % 4 == 0 ? beats / 4 + ' bar' + (beats > 4 ? 's' : '') : beats + ' beat' + (beats == 1 ? '' : 's')} at ${B.S.bpm} BPM${m.fit.mode == 'resample' ? ' (pitch follows the speed)' : ' (pitch stays; tune keeps the length)'}` : `${fmtS(rs)} · plays at its own speed`;
  const nSl = sl.pts.length + 1;
  return `
  <div class="smcard" data-g="smp-trim"><h4>Sample</h4>
    <div class="smrow smpos"><span>Plays <b>${has ? fmtS(m.s * dur0(c)) : '–'}</b> to <b>${has ? fmtS(m.e * dur0(c)) : '–'}</b> <small>(${has ? fmtS(rs) : '–'})</small></span></div>
    ${slider(c, 'fi')}${slider(c, 'fo')}
    <div class="smrow">${tog('rev', m.rev, 'Reverse', 'Play the sample backwards')}${tog('norm', m.norm, 'Normalize', 'Bring the part that plays up to full volume')}${tog('snap', snapOn(), 'Snap', 'Markers you drag land on the nearest zero crossing, so cuts never click')}</div>
    <div class="smrow"><button class="tb sm" data-sa="trim" data-h="Move the start and end in to where the sound begins and ends, skipping silence">Trim silence</button><button class="tb sm" data-sa="whole" data-h="Play the whole sample again: start and end back at the edges">Whole sample</button><button class="tb sm" data-sa="bake" data-g="smp-bake" data-h="Save the part that plays, the way it sounds here (trim, fades, reverse, pitch, stretch, envelope, filter), as a new sound in My sounds">Save as new sound</button></div>
  </div>
  <div class="smcard" data-g="smp-pitch"><h4>Pitch</h4>
    <div class="smrow"><label data-h="The note at which the sample plays at its own pitch. A step in the channel rack plays this note.">Root note <select data-ss="root" aria-label="Root note">${ROOTS().map(n => `<option value="${n}"${n == m.root ? ' selected' : ''}>${B.noteName(n)}</option>`).join('')}</select></label>
      <button class="tb sm" data-sa="detect" data-g="smp-detect" data-h="Listen for the sample's note and set the root note and fine tune, so it plays in tune with the piano roll">Detect</button></div>
    ${slider(c, 'tune')}${slider(c, 'fine')}
    <div class="smrow"><label data-h="Fit the part that plays to a number of beats at the song's tempo, so loops stay in time when the tempo changes. Auto picks the nearest 1, 2, 4, 8… beats.">Fit to tempo <select data-ss="fit.beats" aria-label="Fit to tempo">${FITS.map(([v, l]) => `<option value="${v}"${v == m.fit.beats ? ' selected' : ''}>${l}${v == -1 && beats ? ` (${beats} beat${beats == 1 ? '' : 's'})` : ''}</option>`).join('')}</select></label>
      ${seg('fit.mode', m.fit.mode, [['stretch', 'Stretch'], ['resample', 'Resample']], 'Stretch keeps the pitch while changing the length. Resample speeds the sample up or slows it down, so the pitch follows (the classic way).')}</div>
    <p class="smnote" id="smpFitNote">${fitNote}</p>
  </div>
  <div class="smcard${env.on ? ' live' : ''}" data-g="smp-env"><h4>Playback ${seg('env.on', env.on ? 1 : 0, [[0, 'One-shot'], [1, 'Envelope']], 'One-shot plays the whole sample on every note, however long the note is. Envelope follows the note: attack, decay, sustain while held, release after.')}</h4>
    ${slider(c, 'gain')}
    <div class="smenv">${slider(c, 'env.a', !env.on)}${slider(c, 'env.d', !env.on)}${slider(c, 'env.s', !env.on)}${slider(c, 'env.r', !env.on)}</div>
    <div class="smrow">${tog('cut', m.cut, 'Cut itself', 'A new note stops the one still playing on this channel (open hats, vocal chops, 808s)')}</div>
  </div>
  <div class="smcard${f.type != 'off' ? ' live' : ''}" data-g="smp-filter"><h4>Filter ${seg('flt.type', f.type, [['off', 'Off'], ['lp', 'Low'], ['hp', 'High'], ['bp', 'Band']], 'Low-pass keeps the lows (darker), high-pass keeps the highs (thinner), band keeps a slice in between (telephone)')}</h4>
    ${slider(c, 'flt.cut', f.type == 'off')}${slider(c, 'flt.res', f.type == 'off')}
  </div>
  <div class="smcard${m.loop ? ' live' : ''}" data-g="smp-loop"><h4>Loop ${seg('loop', m.loop ? 1 : 0, [[0, 'Off'], [1, 'On']], 'Held notes keep playing the part between the loop markers')}</h4>
    ${slider(c, 'xf', !m.loop)}
    <div class="smrow"><button class="tb sm" data-sa="loopall" data-h="Loop everything between the start and the end"${m.loop ? '' : ' disabled'}>Loop the whole part</button></div>
    <p class="smnote">${m.loop ? `Loops ${fmtS(loopSec(c))}. Drag the orange handles at the top to move the loop; notes play for as long as you hold them.` : 'Turn it on for pads, drones and sustained sounds.'}</p>
  </div>
  <div class="smcard${sl.on ? ' live' : ''}" data-g="smp-chop"><h4>Chop ${seg('sl.on', sl.on ? 1 : 0, [[0, 'Off'], [1, 'On']], 'Cut the sample into slices, each on its own note')}</h4>
    <div class="smrow">${seg('sl.by', sl.by, [['equal', 'Equal'], ['beats', 'Beats'], ['trans', 'Hits']], 'Equal parts, every beat at the tempo, or at each hit (drum loops)')}
      ${sl.by == 'equal' ? `<label>Slices <select data-ss="sl.n" aria-label="Number of slices">${[2, 3, 4, 6, 8, 12, 16, 24, 32].map(n => `<option${n == sl.n ? ' selected' : ''}>${n}</option>`).join('')}</select></label>` : ''}
      ${sl.by == 'beats' ? `<label>Every <select data-ss="sl.div" aria-label="Slice length">${[[1, 'beat'], [2, '½ beat'], [4, '¼ beat'], [8, '⅛ beat']].map(([v, l]) => `<option value="${v}"${v == sl.div ? ' selected' : ''}>${l}</option>`).join('')}</select></label>` : ''}</div>
    ${sl.by == 'trans' ? slider(c, 'sl.sens', !sl.on) : ''}
    <div class="smrow"><button class="tb sm" data-sa="slpat" data-g="smp-slpat" data-h="Write the slices into this channel's notes in the current pattern, in their original order, then open the piano roll to rearrange them"${sl.on ? '' : ' disabled'}>Make a pattern</button><button class="tb sm" data-sa="reslice" data-h="Chop again with these settings (your own slice edits go)"${sl.on ? '' : ' disabled'}>Re-chop</button><button class="tb sm" data-sa="bakeslices" data-h="Save every slice as its own sound, in a new folder in My sounds"${sl.on ? '' : ' disabled'}>Save slices</button></div>
    <p class="smnote">${sl.on ? `${nSl} slices on ${B.noteName(m.root)} to ${B.noteName(m.root + nSl - 1)}. Click a slice to hear it; drag a line to move it, double-click to add one, right-click one to remove it.` : 'Turn it on to chop loops and vocals into pieces you can play from the piano roll.'}</p>
  </div>`;
}

/* ---------- the window ---------- */
function render() {
  const ch = curCh(), list = B.S.channels.filter(c => c.type == 'sampler');
  B.smpPrepare(ch);
  $('#smpCh').innerHTML = list.length ? list.map(c => `<option value="${c.id}"${ch && c.id == ch.id ? ' selected' : ''}>${B.esc(c.name)}</option>`).join('') : '<option value="">No sampler channels</option>';
  $('#smpCh').disabled = !list.length;
  const m = ch && ch.smp, i = info(ch), it = m && m.sid ? B.lib.bySid(m.sid) : null;
  $('#smpName').textContent = m && m.sid ? (it ? it.name : m.name || 'Sample') : 'Pick a sound';
  $('#smpPick').querySelector('i').style.background = ch ? ch.color : '#5d6575';
  $('#smpPick').disabled = !ch;
  ['#smpPrev', '#smpNext', '#smpPlay'].forEach(s => $(s).disabled = !i);
  $('#smpSave').hidden = !(m && m.sid && i && !it);
  $('#smpSub').textContent = ch ? `${ch.name}${i ? ` · ${fmtS(i.dur)} · ${i.chs == 2 ? 'stereo' : 'mono'} · ${Math.round(i.sr / 100) / 10} kHz` : ''}` : '';
  // the empty states
  const em = $('#smpEmpty');
  if (!ch) { em.hidden = false; em.innerHTML = `<b>No sampler channels yet</b><p>A sampler plays a sound of your own: a one-shot, a loop to chop, a vocal, anything.</p><div><button class="tb sm" data-sa="new">+ Add a sampler</button></div><small>Or drop audio files here, on the channel rack, or on My sounds in the browser.</small>`; }
  else if (!m.sid || B.smpMissing(m.sid)) {
    em.hidden = false;
    em.innerHTML = `${B.smpMissing(m.sid) ? `<b>${B.esc(m.name || 'This sample')} isn't in this browser</b><p>It was saved somewhere else. Open the project file that carries it (Project, Open a file), or pick another sound.</p>` : `<b>Give ${B.esc(ch.name)} a sound</b><p>Drop an audio file here, or:</p>`}
      <div><button class="tb sm" data-sa="pick">Choose from My sounds</button><button class="tb sm" data-sa="file">Load a file…</button><button class="tb sm" data-sa="bounce">Sample a Beatbench sound…</button></div>`;
  } else em.hidden = true;
  $('#smpCtl').innerHTML = ch ? controls(ch) : '';
  $('#smpCtl').classList.toggle('off', !i);
  keys(ch);
  draw(); drawOv(); busy();
}
const busy = () => { const ch = curCh(); $('#smpBusy').hidden = !(ch && ch.smp.sid && B.smpBusy(ch.smp.sid)); };

/* ---------- the waveform ---------- */
const RU = 18, PADX = 12; // ruler at the top, room at the sides
function geo() {
  const ch = curCh(), m = ch && ch.smp, v = m && m.sid ? B.smpView(m.sid, m.rev) : null, r = cv.getBoundingClientRect();
  if (!v || !r.width) return null;
  // a little room at both sides, so markers at the very start or end aren't on the window's edge
  const V = vw(ch), span = V.v1 - V.v0, P = PADX, IW = Math.max(10, r.width - 2 * P);
  return {ch, m, v, W:r.width, H:r.height, r, V, X:f => P + (f - V.v0) / span * IW, F:x => V.v0 + (x - P) / IW * span};
}
function draw() {
  const r = cv.getBoundingClientRect(), dpr = window.devicePixelRatio || 1;
  if (!r.width || !r.height) return;
  if (cv.width != Math.round(r.width * dpr) || cv.height != Math.round(r.height * dpr)) { cv.width = Math.round(r.width * dpr); cv.height = Math.round(r.height * dpr); }
  const g = cv.getContext('2d'); g.setTransform(dpr, 0, 0, dpr, 0, 0);
  const W = r.width, H = r.height;
  g.fillStyle = '#14171c'; g.fillRect(0, 0, W, H);
  hits = [];
  const q = geo(); if (!q) return;
  const {m, v, X, F, V} = q, n = v.n, sr = v.sr, lanes = v.d.length, top = RU, lh = (H - top) / lanes, D = n / sr;
  // the edges of the sample
  g.fillStyle = '#101216'; if (X(0) > 0) g.fillRect(0, top, X(0), H - top); if (X(1) < W) g.fillRect(X(1), top, W - X(1), H - top);
  // ruler: seconds (or beats when the sample is fitted to the tempo)
  g.fillStyle = '#1b1f26'; g.fillRect(0, 0, W, top);
  const secs = (V.v1 - V.v0) * D, stepS = [.001, .002, .005, .01, .02, .05, .1, .2, .5, 1, 2, 5, 10, 30, 60].find(s => s / secs * (W - 2 * PADX) >= 70) || 60;
  g.font = '11px Inter, sans-serif'; g.textBaseline = 'middle';
  for (let t = Math.ceil(V.v0 * D / stepS) * stepS; t <= V.v1 * D + 1e-9; t += stepS) {
    const x = Math.round(X(t / D)) + .5; g.fillStyle = '#3a414e'; g.fillRect(x, top - 6, 1, 6);
    g.fillStyle = '#7d8699'; g.fillText(stepS < 1 ? (t < 1 ? Math.round(t * 1000) + ' ms' : t.toFixed(stepS < .1 ? 2 : 1) + ' s') : t.toFixed(0) + ' s', x + 3, top / 2);
  }
  // lanes and the wave: bright where it plays, dim outside
  const acc = B.ac(), dim = '#4a5160', scale = .94 / Math.max(.02, v.peak), spp = n * (V.v1 - V.v0) / W;
  for (let c = 0; c < lanes; c++) {
    const y0 = top + c * lh, mid = y0 + lh / 2, A = lh / 2 * scale, x = v.d[c], {mn, mx} = v.blk[c], BL = v.BL;
    g.fillStyle = '#1f242c'; g.fillRect(0, mid, W, 1);
    if (c) { g.fillStyle = '#262b34'; g.fillRect(0, y0, W, 1); }
    if (spp < 1.5) {
      // close enough to see the samples: a line through them
      const i0 = Math.max(0, Math.floor(V.v0 * n) - 1), i1 = Math.min(n - 1, Math.ceil(V.v1 * n) + 1);
      for (const [col, lo, hi] of [[dim, 0, m.s], [acc, m.s, m.e], [dim, m.e, 1]]) {
        g.strokeStyle = col; g.lineWidth = 1.2; g.beginPath(); let first = true;
        for (let i = Math.max(i0, Math.floor(lo * n)); i <= Math.min(i1, Math.ceil(hi * n)); i++) { const px = X(i / n), py = mid - x[i] * A; if (first) { g.moveTo(px, py); first = false; } else g.lineTo(px, py); }
        g.stroke();
      }
    } else {
      for (let px = 0; px < W; px++) {
        const f0 = F(px), f1 = F(px + 1), i0 = Math.max(0, Math.floor(f0 * n)), i1 = Math.min(n, Math.max(i0 + 1, Math.floor(f1 * n)));
        if (i0 >= n || f1 <= 0 || f0 >= 1) continue;
        let lo = 1, hi = -1, i = i0;
        while (i < i1) { if (i % BL == 0 && i + BL <= i1) { const b = i / BL; if (mn[b] < lo) lo = mn[b]; if (mx[b] > hi) hi = mx[b]; i += BL; } else { const s = x[i]; if (s < lo) lo = s; if (s > hi) hi = s; i++; } }
        if (hi < lo) continue;
        const fm = (f0 + f1) / 2; g.fillStyle = fm >= m.s && fm <= m.e ? acc : dim;
        const y1 = mid - hi * A, y2 = mid - lo * A; g.fillRect(px, y1, 1, Math.max(1, y2 - y1));
      }
    }
  }
  // outside the part that plays: darker
  g.fillStyle = 'rgba(10,12,15,.5)';
  if (X(m.s) > 0) g.fillRect(0, top, Math.max(0, X(m.s)), H - top);
  if (X(m.e) < W) g.fillRect(X(m.e), top, W - X(m.e), H - top);
  // fades: a line from silent to full, with a handle to drag
  const fiF = m.fi / D, foF = m.fo / D;
  g.strokeStyle = 'rgba(255,255,255,.55)'; g.lineWidth = 1.2; g.setLineDash([]);
  g.beginPath(); g.moveTo(X(m.s), H - 1); g.lineTo(X(Math.min(m.e, m.s + fiF)), top + 2); g.stroke();
  g.beginPath(); g.moveTo(X(Math.max(m.s, m.e - foF)), top + 2); g.lineTo(X(m.e), H - 1); g.stroke();
  const dot = (x, y, col) => { g.fillStyle = col; g.beginPath(); g.arc(x, y, 5, 0, 7); g.fill(); g.strokeStyle = '#14171c'; g.lineWidth = 2; g.stroke(); };
  const fix = X(Math.min(m.e, m.s + fiF)), fox = X(Math.max(m.s, m.e - foF));
  // the loop: an orange band in the ruler with a handle at each end
  if (m.loop) {
    const a = X(m.la), b = X(m.lb);
    g.fillStyle = 'rgba(245,160,91,.18)'; g.fillRect(a, top, b - a, H - top);
    g.fillStyle = 'rgba(245,160,91,.85)'; g.fillRect(a, 2, b - a, top - 4);
    g.fillStyle = '#2a1706'; g.font = '600 11px Inter, sans-serif'; if (b - a > 40) g.fillText('Loop', a + (b - a) / 2 - 13, top / 2);
    g.fillStyle = '#f5a05b'; g.fillRect(Math.round(a), top, 1.5, H - top); g.fillRect(Math.round(b) - 1, top, 1.5, H - top);
    g.fillRect(a - 3, 0, 7, top); g.fillRect(b - 4, 0, 7, top);
    hits.push({k:'la', x:a, y0:0, y1:H, pr:3}, {k:'lb', x:b, y0:0, y1:H, pr:3});
  }
  // slices: a line at each cut with its number
  if (m.sl.on) {
    const cuts = [m.s, ...m.sl.pts];
    g.font = '600 10px Inter, sans-serif';
    cuts.forEach((p, i) => {
      const x = X(p); if (x < -30 || x > W + 2) return;
      if (i) { g.fillStyle = hover == i ? '#fff' : 'rgba(255,255,255,.62)'; g.fillRect(Math.round(x), top, 1, H - top); hits.push({k:'sl', i:i - 1, x, y0:top, y1:H, pr:2}); }
      const lab = String(i + 1), tw = g.measureText(lab).width + 8; g.fillStyle = i % 2 ? '#3b4252' : '#4a5263'; g.fillRect(x, top, tw, 14); g.fillStyle = '#e8ecf2'; g.fillText(lab, x + 4, top + 7);
    });
  }
  // start and end: lines with tabs at the bottom
  g.font = '600 11px Inter, sans-serif';
  const tab = (x, label, left) => { const tw = g.measureText(label).width + 10, tx = left ? x - tw : x; g.fillStyle = acc; g.fillRect(Math.round(x) - (left ? 1 : 0), top, 2, H - top); g.fillRect(tx, H - 16, tw, 16); g.fillStyle = '#0d1a17'; g.fillText(label, tx + 5, H - 8); return [tx, tw]; };
  const [sx, sw] = tab(X(m.s), 'Start', false), [ex, ew] = tab(X(m.e), 'End', true);
  hits.push({k:'s', x:X(m.s), y0:top, y1:H, pr:1, rect:[sx, H - 16, sw, 16]}, {k:'e', x:X(m.e), y0:top, y1:H, pr:1, rect:[ex, H - 16, ew, 16]});
  dot(fix, top + 7, '#fff'); dot(fox, top + 7, '#fff');
  hits.push({k:'fi', x:fix, y:top + 7, pr:4}, {k:'fo', x:fox, y:top + 7, pr:4});
  // dragging out a selection
  if (sel) { g.fillStyle = 'rgba(255,255,255,.12)'; const a = X(Math.min(sel.a, sel.b)), b = X(Math.max(sel.a, sel.b)); g.fillRect(a, top, b - a, H - top); }
}
// the whole sample, small, with the zoomed part outlined (drag it to scroll)
function drawOv() {
  const r = ov.getBoundingClientRect(), dpr = window.devicePixelRatio || 1; if (!r.width) return;
  if (ov.width != Math.round(r.width * dpr) || ov.height != Math.round(r.height * dpr)) { ov.width = Math.round(r.width * dpr); ov.height = Math.round(r.height * dpr); }
  const g = ov.getContext('2d'); g.setTransform(dpr, 0, 0, dpr, 0, 0);
  const W = r.width, H = r.height; g.clearRect(0, 0, W, H); g.fillStyle = '#14171c'; g.fillRect(0, 0, W, H);
  const ch = curCh(), m = ch && ch.smp, v = m && m.sid ? B.smpView(m.sid, m.rev) : null; if (!v) return;
  const n = v.n, sc = (H / 2 - 2) / Math.max(.02, v.peak), V = vw(ch);
  g.fillStyle = B.ac(.55);
  for (let x = 0; x < W; x++) {
    const b0 = Math.floor(x / W * n / v.BL), b1 = Math.max(b0 + 1, Math.floor((x + 1) / W * n / v.BL)); let hi = 0;
    for (let c = 0; c < v.d.length; c++) for (let b = b0; b < Math.min(b1, v.blk[c].mx.length); b++) hi = Math.max(hi, v.blk[c].mx[b], -v.blk[c].mn[b]);
    g.fillRect(x, H / 2 - hi * sc, 1, Math.max(1, hi * sc * 2));
  }
  g.fillStyle = 'rgba(10,12,15,.55)'; g.fillRect(0, 0, m.s * W, H); g.fillRect(m.e * W, 0, W - m.e * W, H);
  if (V.v1 - V.v0 < .999) { g.strokeStyle = '#dfe3ea'; g.lineWidth = 1.5; g.strokeRect(V.v0 * W + .75, .75, Math.max(3, (V.v1 - V.v0) * W) - 1.5, H - 1.5); }
}

/* ---------- zoom and scroll ---------- */
function zoomAt(ch, f, factor) {
  const V = vw(ch), info0 = info(ch), minSpan = info0 ? Math.min(1, 48 / info0.n) : .001;
  const span = B.clamp((V.v1 - V.v0) / factor, minSpan, 1), a = B.clamp(f - (f - V.v0) / (V.v1 - V.v0) * span, 0, 1 - span);
  V.v0 = a; V.v1 = a + span; draw(); drawOv();
}
function scrollBy(ch, d) { const V = vw(ch), span = V.v1 - V.v0, a = B.clamp(V.v0 + d * span, 0, 1 - span); V.v0 = a; V.v1 = a + span; draw(); drawOv(); }
const fitView = ch => { views[ch.id] = {v0:0, v1:1}; draw(); drawOv(); };
// show the part that plays, with a little room around it
const showPart = ch => { const m = ch.smp, pad = (m.e - m.s) * .04; views[ch.id] = {v0:Math.max(0, m.s - pad), v1:Math.min(1, m.e + pad)}; draw(); drawOv(); };
cv.addEventListener('wheel', e => {
  const q = geo(); if (!q) return; e.preventDefault();
  if (e.shiftKey || Math.abs(e.deltaX) > Math.abs(e.deltaY)) scrollBy(q.ch, (e.deltaX || e.deltaY) / 600);
  else zoomAt(q.ch, q.F(e.clientX - q.r.left), e.deltaY < 0 ? 1.25 : 1 / 1.25);
}, {passive:false});
ov.addEventListener('pointerdown', e => {
  const ch = curCh(); if (!ch || !info(ch) || e.button != 0) return;
  e.preventDefault(); ov.setPointerCapture(e.pointerId);
  const r = ov.getBoundingClientRect(), V = vw(ch), span = V.v1 - V.v0, f = (e.clientX - r.left) / r.width;
  const off = f >= V.v0 && f <= V.v1 ? f - V.v0 : span / 2;
  const mv = ev => { const g = (ev.clientX - r.left) / r.width, a = B.clamp(g - off, 0, 1 - span); V.v0 = a; V.v1 = a + span; draw(); drawOv(); };
  mv(e);
  const up = () => { ov.removeEventListener('pointermove', mv); ov.removeEventListener('pointerup', up); ov.removeEventListener('pointercancel', up); };
  ov.addEventListener('pointermove', mv); ov.addEventListener('pointerup', up); ov.addEventListener('pointercancel', up);
});
$('#smpZoom').addEventListener('click', e => {
  const b = e.target.closest('[data-z]'), ch = curCh(); if (!b || !ch || !info(ch)) return;
  const z = +b.dataset.z, V = vw(ch);
  if (z == 0) fitView(ch); else if (z == 2) showPart(ch); else zoomAt(ch, (V.v0 + V.v1) / 2, z > 0 ? 1.6 : 1 / 1.6);
});

/* ---------- dragging markers, clicking to listen, dragging out the part that plays ---------- */
function hitAt(x, y) {
  let best = null, bd = 1e9;
  for (const h of hits) if (h.rect && x >= h.rect[0] && x <= h.rect[0] + h.rect[2] && y >= h.rect[1] && y <= h.rect[1] + h.rect[3]) return h;
  for (const h of hits) {
    const d = h.y != null ? Math.hypot(x - h.x, y - h.y) : (y >= h.y0 && y <= h.y1 ? Math.abs(x - h.x) : 1e9);
    const lim = h.y != null ? 8 : h.k == 'sl' ? 5 : 6;
    if (d <= lim && (d < bd - .5 || (Math.abs(d - bd) <= .5 && best && h.pr > best.pr))) { best = h; bd = d; }
  }
  return best;
}
function after(ch, {slices = false, redraw = true} = {}) {
  const m = ch.smp;
  Object.assign(m, B.smpFill(m));
  if (slices && m.sl.on && !m.sl.man) B.smpAutoSlice(m);
  if (redraw) { draw(); drawOv(); }
}
function setFrom(ch, k, f) {
  const m = ch.smp, eps = 1 / Math.max(64, info(ch).n);
  if (k == 's') m.s = B.clamp(zero(m, f), 0, m.e - eps * 32);
  else if (k == 'e') m.e = B.clamp(zero(m, f), m.s + eps * 32, 1);
  else if (k == 'la') m.la = B.clamp(zero(m, f), m.s, m.lb - eps * 32);
  else if (k == 'lb') m.lb = B.clamp(zero(m, f), m.la + eps * 32, m.e);
  else if (k == 'fi') m.fi = B.clamp((f - m.s) * dur0(ch), 0, regSec(ch));
  else if (k == 'fo') m.fo = B.clamp((m.e - f) * dur0(ch), 0, regSec(ch));
  if (k == 's' || k == 'e') { m.la = B.clamp(m.la, m.s, m.e); m.lb = B.clamp(m.lb, m.la, m.e); }
}
cv.addEventListener('pointerdown', e => {
  const q = geo(); if (!q || (e.button != 0 && e.button != 2)) return;
  const x = e.clientX - q.r.left, y = e.clientY - q.r.top, h = hitAt(x, y), ch = q.ch, m = ch.smp;
  if (e.button == 2) {
    e.preventDefault();
    if (h && h.k == 'sl') { B.commit(); m.sl.pts.splice(h.i, 1); m.sl.man = true; after(ch); B.save(); render(); B.toast('Slice removed'); return; }
    const f = B.clamp(q.F(x), 0, 1);
    B.menu(e.clientX, e.clientY, [
      {head:'Sample'},
      {label:'Start here', act:() => { B.commit(); setFrom(ch, 's', f); after(ch, {slices:true}); B.save(); render(); }},
      {label:'End here', act:() => { B.commit(); setFrom(ch, 'e', f); after(ch, {slices:true}); B.save(); render(); }},
      ...(m.loop ? [{label:'Loop from here', act:() => { B.commit(); setFrom(ch, 'la', f); after(ch); B.save(); render(); }}, {label:'Loop to here', act:() => { B.commit(); setFrom(ch, 'lb', f); after(ch); B.save(); render(); }}] : []),
      ...(m.sl.on ? [{label:'Add a slice here', act:() => addSlice(ch, f)}] : []),
      {sep:1},
      {label:'Trim silence', act:() => act('trim')},
      {label:'Show the part that plays', act:() => showPart(ch)},
      {label:'Show the whole sample', act:() => fitView(ch)}
    ]);
    return;
  }
  e.preventDefault(); cv.setPointerCapture(e.pointerId);
  const x0 = e.clientX; let moved = false;
  if (h) drag = {k:h.k, i:h.i};
  else drag = {k:'sel', a:B.clamp(q.F(x), 0, 1)};
  const mv = ev => {
    if (!moved && Math.abs(ev.clientX - x0) < 3) return;
    if (!moved) { moved = true; if (drag.k != 'sel') B.c1(); }
    const f = B.clamp(q.F(ev.clientX - q.r.left), 0, 1);
    if (drag.k == 'sel') { sel = {a:drag.a, b:f}; draw(); return; }
    if (drag.k == 'sl') { const p = m.sl.pts, lo = drag.i ? p[drag.i - 1] : m.s, hi = drag.i < p.length - 1 ? p[drag.i + 1] : m.e; p[drag.i] = B.clamp(zero(m, f), lo + .0005, hi - .0005); m.sl.man = true; draw(); return; }
    setFrom(ch, drag.k, f); after(ch, {slices:drag.k == 's' || drag.k == 'e'});
    liveLabels(ch);
  };
  const up = ev => {
    cv.removeEventListener('pointermove', mv); cv.removeEventListener('pointerup', up); cv.removeEventListener('pointercancel', up);
    const d = drag; drag = null;
    if (d.k == 'sel') {
      const s = sel; sel = null;
      if (moved && s && Math.abs(q.X(s.a) - q.X(s.b)) >= 4) { B.commit(); m.s = zero(m, Math.min(s.a, s.b)); m.e = zero(m, Math.max(s.a, s.b)); after(ch, {slices:true}); B.save(); render(); B.toast('The part that plays is set · double-click empty space to show the whole sample'); }
      else { draw(); if (ev.type == 'pointerup') listen(ch, d.a); }
      return;
    }
    if (moved) { B.endGesture(); render(); }
  };
  cv.addEventListener('pointermove', mv); cv.addEventListener('pointerup', up); cv.addEventListener('pointercancel', up);
});
cv.addEventListener('contextmenu', e => e.preventDefault());
cv.addEventListener('dblclick', e => {
  const q = geo(); if (!q) return;
  const f = B.clamp(q.F(e.clientX - q.r.left), 0, 1), m = q.m;
  if (m.sl.on && f > m.s && f < m.e) { addSlice(q.ch, f); return; }
  const V = vw(q.ch); if (V.v1 - V.v0 < .999) fitView(q.ch); else showPart(q.ch);
});
function addSlice(ch, f) {
  const m = ch.smp; f = zero(m, f); if (f <= m.s || f >= m.e || m.sl.pts.some(p => Math.abs(p - f) < .0005)) return;
  B.commit(); m.sl.pts.push(f); m.sl.pts.sort((a, b) => a - b); m.sl.man = true; after(ch); B.save(); render();
}
// a click on the waveform: hear it from there (with chop on, the slice under the pointer)
function listen(ch, f) {
  const m = ch.smp;
  if (m.sl.on) { const cuts = [m.s, ...m.sl.pts, m.e]; let i = cuts.findIndex((c, j) => j < cuts.length - 1 && f >= c && f < cuts[j + 1]); if (i < 0) i = 0; B.audio.smpNote(ch, {p:m.root + i}); return; }
  B.audio.smpNote(ch, {from:f < m.s || f >= m.e ? null : f, hold:m.loop || m.env.on, dur:m.loop ? 8 : 600});
}
// hover: the time under the pointer, and which marker would move
cv.addEventListener('pointermove', e => {
  if (drag) return;
  const q = geo(); if (!q) { cv.style.cursor = ''; return; }
  const x = e.clientX - q.r.left, y = e.clientY - q.r.top, h = hitAt(x, y), lab = $('#smpHov'), f = B.clamp(q.F(x), 0, 1);
  cv.style.cursor = h ? (h.y != null ? 'grab' : 'ew-resize') : 'crosshair';
  const nh = h && h.k == 'sl' ? h.i + 1 : -1; if (nh != hover) { hover = nh; draw(); }
  const names = {s:'Start', e:'End', la:'Loop start', lb:'Loop end', fi:'Fade in', fo:'Fade out', sl:'Slice'};
  lab.hidden = false; lab.textContent = (h ? names[h.k] + ' · ' : '') + fmtS(f * q.v.n / q.v.sr);
  lab.style.left = Math.min(q.W - lab.offsetWidth - 4, x + 10) + 'px';
});
cv.addEventListener('pointerleave', () => { $('#smpHov').hidden = true; if (hover != -1) { hover = -1; draw(); } });
function liveLabels(ch) {
  const m = ch.smp, el = w.querySelector('.smpos'); if (el) el.innerHTML = `<span>Plays <b>${fmtS(m.s * dur0(ch))}</b> to <b>${fmtS(m.e * dur0(ch))}</b> <small>(${fmtS(regSec(ch))})</small></span>`;
  ['fi', 'fo', 'xf'].forEach(k => { const i = w.querySelector(`[data-sk="${k}"]`), b = w.querySelector(`[data-sv="${k}"]`); if (i) i.value = Math.round(B.clamp(SLD[k].map(ch).to(val(ch, k)), 0, 1) * 1000); if (b) b.textContent = SLD[k].fmt(val(ch, k)); });
}

/* ---------- the little keyboard: play the channel, see the root note and the slices ---------- */
let held = null;
function keys(ch) {
  const el = $('#smpKeys'); if (!ch) { el.innerHTML = ''; return; }
  const m = ch.smp, lo = Math.max(0, Math.floor(m.root / 12) * 12 - 12), hi = Math.min(127, lo + 47), nSl = m.sl.on ? m.sl.pts.length + 1 : 0;
  const whites = []; for (let p = lo; p <= hi; p++) if (![1, 3, 6, 8, 10].includes(p % 12)) whites.push(p);
  const wW = 100 / whites.length;
  let html = '';
  whites.forEach((p, i) => { const sl = nSl && p >= m.root && p < m.root + nSl ? p - m.root + 1 : 0; html += `<button class="wk${p == m.root ? ' root' : ''}${sl ? ' slk' : ''}" data-p="${p}" style="left:${i * wW}%;width:${wW}%" aria-label="${B.noteName(p)}">${sl ? `<em>${sl}</em>` : ''}${p % 12 == 0 || p == m.root ? `<small>${B.noteName(p)}</small>` : ''}</button>`; });
  for (let p = lo; p <= hi; p++) if ([1, 3, 6, 8, 10].includes(p % 12)) { const i = whites.indexOf(p - 1), sl = nSl && p >= m.root && p < m.root + nSl ? p - m.root + 1 : 0; html += `<button class="bk${p == m.root ? ' root' : ''}${sl ? ' slk' : ''}" data-p="${p}" style="left:${(i + 1) * wW - wW * .3}%;width:${wW * .6}%" aria-label="${B.noteName(p)}">${sl ? `<em>${sl}</em>` : ''}</button>`; }
  el.innerHTML = html;
}
$('#smpKeys').addEventListener('pointerdown', e => {
  const k = e.target.closest('[data-p]'), ch = curCh(); if (!k || !ch || !info(ch) || e.button != 0) return;
  e.preventDefault();
  if (e.altKey) { B.commit(); ch.smp.root = +k.dataset.p; B.save(); render(); B.toast(`Root note: ${B.noteName(ch.smp.root)}`); return; }
  const m = ch.smp; held = {v:B.audio.smpNote(ch, {p:+k.dataset.p, hold:true, dur:600}), gated:m.env.on || m.loop, el:k};
  k.classList.add('on');
});
const letGo = () => { if (!held) return; if (held.gated) B.audio.smpRelease(held.v); held.el.classList.remove('on'); held = null; };
addEventListener('pointerup', letGo); addEventListener('pointercancel', letGo);

/* ---------- playheads: where the channel's notes are in the sample ---------- */
function ph() {
  const ch = curCh(), box = $('#smpPh'); if (!ch || !info(ch)) { if (box.childElementCount) box.innerHTML = ''; return; }
  const q = geo(), pos = B.audio.smpPos(ch.id), V = vw(ch);
  while (box.childElementCount < pos.length) box.appendChild(document.createElement('i'));
  [...box.children].forEach((el, i) => { const f = pos[i]; if (f == null || !q || f < V.v0 || f > V.v1) { el.hidden = true; return; } el.hidden = false; el.style.left = q.X(f) + 'px'; });
  const on = pos.length > 0; if (on != $('#smpPlay').classList.contains('on')) { $('#smpPlay').classList.toggle('on', on); $('#smpPlay').textContent = on ? '■ Stop' : '▶ Play'; }
}

/* ---------- changing things ---------- */
w.addEventListener('input', e => {
  const k = e.target.dataset.sk, ch = curCh(); if (!k || !ch) return;
  B.c1();
  const d = SLD[k], x = +e.target.value / 1000; let v = d.map(ch).from(x); if (d.round) v = Math.round(v / d.round) * d.round;
  if (d.ch) B.setParam(ch.id, k, v); else setK(ch.smp, k, v);
  if (k == 'sl.sens') { B.smpAutoSlice(ch.smp); ch.smp.sl.man = false; keys(ch); }
  after(ch, {redraw:true});
  const lab = w.querySelector(`[data-sv="${k}"]`); if (lab) lab.textContent = d.fmt(val(ch, k));
  if (k == 'xf' || k == 'fi' || k == 'fo') liveLabels(ch);
});
w.addEventListener('change', e => {
  const ch = curCh();
  if (e.target.dataset.sk) { B.endGesture(); if (ch && e.target.dataset.sk == 'sl.sens') render(); return; }
  if (e.target.id == 'smpCh') { B.L.smpCh = e.target.value; B.saveL(); render(); return; }
  if (e.target.id == 'smpFile') { const fs = [...e.target.files]; e.target.value = ''; if (fs.length) loadFiles(fs, ch); return; }
  const ss = e.target.dataset.ss; if (!ss || !ch) return;
  B.commit(); const m = ch.smp, v = +e.target.value;
  setK(m, ss, v);
  if (ss == 'fit.beats' || ss == 'sl.n' || ss == 'sl.div') { m.sl.man = false; after(ch, {slices:true}); }
  else after(ch);
  B.save(); render();
  if (ss == 'root') { B.dirty('roll'); B.audio.smpNote(ch, {p:m.root, max:1.5}); }
});
w.addEventListener('click', e => {
  const ch = curCh(), t = e.target;
  const sg = t.closest('[data-sg]');
  if (sg && ch) {
    const k = sg.dataset.sg, raw = sg.dataset.v, m = ch.smp, v = raw == '0' ? false : raw == '1' ? true : raw;
    if (String(getK(m, k)) == String(v)) return;
    B.commit(); setK(m, k, v);
    if (k == 'loop' && v && (m.lb - m.la < .002 || (m.la <= m.s && m.lb >= m.e))) { m.la = m.s; m.lb = m.e; }
    if (k == 'sl.on' || k == 'sl.by') { m.sl.man = false; if (m.sl.on) B.smpAutoSlice(m); if (k == 'sl.on' && v) m.cut = true; }
    after(ch); B.save(); render(); B.dirty('roll'); return;
  }
  const tg = t.closest('[data-tg]');
  if (tg && ch) {
    const k = tg.dataset.tg, m = ch.smp;
    if (k == 'snap') { B.L.smpSnap = !snapOn(); B.saveL(); render(); return; }
    B.commit();
    if (k == 'rev') {
      // flip every marker too, so the same part of the sound stays selected
      const fl = x => 1 - x;
      [m.s, m.e] = [fl(m.e), fl(m.s)]; [m.la, m.lb] = [fl(m.lb), fl(m.la)]; [m.fi, m.fo] = [m.fo, m.fi];
      m.sl.pts = m.sl.pts.map(fl).reverse(); m.rev = !m.rev;
      const V = vw(ch); [V.v0, V.v1] = [fl(V.v1), fl(V.v0)];
    } else m[k] = !m[k];
    after(ch); B.save(); render(); return;
  }
  const a = t.closest('[data-sa]'); if (a) { act(a.dataset.sa); return; }
});
async function act(a) {
  const ch = curCh();
  if (a == 'new') { B.addSampler(); render(); return; }
  if (!ch) return;
  const m = ch.smp;
  if (a == 'pick') { B.pickSound({ch, cat:'__my'}); return; }
  if (a == 'file') { $('#smpFile').click(); return; }
  if (a == 'bounce') { B.pickSound({ch, mode:'bounce'}); return; }
  if (!info(ch)) return;
  if (a == 'trim') { const b = B.smpBounds(m); if (!b) { B.toast('The sample is silent'); return; } B.commit(); m.s = zero(m, b.s); m.e = b.e; after(ch, {slices:true}); B.save(); render(); showPart(ch); B.toast('Trimmed to where the sound is'); return; }
  if (a == 'whole') { B.commit(); m.s = 0; m.e = 1; after(ch, {slices:true}); B.save(); render(); fitView(ch); return; }
  if (a == 'loopall') { B.commit(); m.la = m.s; m.lb = m.e; after(ch); B.save(); render(); return; }
  if (a == 'reslice') { B.commit(); m.sl.man = false; B.smpAutoSlice(m); after(ch); B.save(); render(); B.toast(`${m.sl.pts.length + 1} slices`); return; }
  if (a == 'slpat') { B.commit(); const n = B.smpSlicePattern(ch); if (!n) { B.toast('No slices to write'); return; } B.S.sel = ch.id; B.dirty('rack', 'roll', 'list'); B.save(); B.win.open('roll'); B.toast(`${n} slices written into ${B.curPat().name} · move the notes to rearrange the loop`); return; }
  if (a == 'bake' || a == 'bakeslices') {
    const b = w.querySelector(`[data-sa="${a}"]`); if (b) { b.disabled = true; b.textContent = 'Saving…'; }
    try {
      const r = await B.smpBake(ch, {slices:a == 'bakeslices'});
      B.lib.open(r.folder, true); B.browser();
      B.toast(a == 'bake' ? `${r.made[0] ? r.made[0].name : 'The sound'} saved in ${r.folder ? B.lib.path(r.folder) : 'My sounds'}` : `${r.made.length} slices saved in ${B.lib.path(r.folder)}`);
    } catch (x) { B.toast('Saving failed: ' + (x && x.message || x)); }
    render(); return;
  }
  if (a == 'save') { const it = B.lib.addItem(m.sid, m.name || ch.name, null, {dur:info(ch).dur, chs:info(ch).chs}); render(); B.toast(`${it.name} is in My sounds`); return; }
  if (a == 'detect') {
    const b = w.querySelector('[data-sa="detect"]'); if (b) { b.disabled = true; b.textContent = 'Listening…'; }
    const r = await B.smpDetectRoot(m);
    if (!r) { B.toast("Couldn't hear a clear note in this sample (drums and noises have none)"); render(); return; }
    B.commit(); m.root = r.root; m.fine = r.fine; B.save(); render(); B.dirty('roll');
    B.toast(`Sounds like ${B.noteName(r.root)}${Math.abs(r.fine) >= 3 ? `, ${Math.abs(r.fine)} cents ${r.fine > 0 ? 'flat' : 'sharp'} (fine tune corrects it)` : ''}`);
    B.audio.smpNote(ch, {p:r.root, max:1.5});
  }
}
// files dropped or picked: into My sounds, and the first one onto this channel (or new sampler channels when there is none)
async function loadFiles(files, ch) {
  const got = await B.importSamples(files, null, {quiet:true}); if (!got.length) { B.toast("Those files couldn't be read as audio"); return; }
  if (ch) { B.useLibItem(got[0].item, ch); got.slice(1).forEach(g => B.addSampler(g.sid, g.name, {quiet:true})); }
  else got.forEach(g => B.addSampler(g.sid, g.name, {quiet:true}));
  B.toast(got.length == 1 ? `${got[0].name} loaded · it's in My sounds too` : `${got.length} sounds loaded · they're in My sounds too`);
  render();
}
B.smpLoadFiles = loadFiles;
// the arrows by the sample's name: the previous or next sound in the same My sounds folder
let burstT = 0;
B.stepSample = (ch, d) => {
  if (!ch || ch.type != 'sampler') return;
  const it = ch.smp.sid && B.lib.bySid(ch.smp.sid), list = B.lib.items(it ? it.folder : null).length ? B.lib.items(it ? it.folder : null) : B.lib.deep(null);
  if (!list.length) { B.toast('Import sounds into My sounds to flip through them here'); return; }
  const i = it ? list.findIndex(x => x.id == it.id) : -1, nx = list[((i < 0 ? (d > 0 ? -1 : 0) : i) + d + list.length) % list.length];
  B.c1(); B.setSample(ch, nx.sid, nx.name, {keep:true});
  B.smpLoad(nx.sid).then(() => { if (!B.audio.isPlaying()) B.audio.audition(ch); });
  clearTimeout(burstT); burstT = setTimeout(() => { B.endGesture(); B.hintDefault(); }, 900);
  B.hint(`<b>${B.esc(nx.name)}</b> · ${B.esc(nx.folder ? B.lib.path(nx.folder) : 'My sounds')} ${list.indexOf(nx) + 1} of ${list.length}`, true);
  B.audio.sync(); B.dirty('rack', 'mix', 'roll', 'smp');
};
$('#smpPrev').onclick = () => B.stepSample(curCh(), -1);
$('#smpNext').onclick = () => B.stepSample(curCh(), 1);
$('#smpPick').onclick = () => act('pick');
$('#smpImport').onclick = () => $('#smpFile').click();
$('#smpNew').onclick = () => { B.addSampler(); render(); };
$('#smpSave').onclick = () => act('save');
$('#smpPlay').onclick = () => {
  const ch = curCh(); if (!ch || !info(ch)) return;
  if (B.audio.smpPos(ch.id).length) { B.audio.smpStop(ch.id); return; }
  const m = ch.smp; B.audio.smpNote(ch, {hold:m.loop || m.env.on, dur:m.loop ? 600 : regSec(ch) / Math.max(.05, Math.pow(2, ((ch.tune || 0) + m.fine / 100) / 12)) + .05});
};
// drop audio files or a sound from My sounds on the window
w.addEventListener('dragover', e => { const t = e.dataTransfer.types; if (t.includes('Files') || t.includes('text/bb-lib') || t.includes('text/bb-snd')) { e.preventDefault(); w.classList.add('dropping'); } });
w.addEventListener('dragleave', e => { if (!e.relatedTarget || !w.contains(e.relatedTarget)) w.classList.remove('dropping'); });
w.addEventListener('drop', e => {
  w.classList.remove('dropping');
  const ch = curCh(), lid = e.dataTransfer.getData('text/bb-lib'), snd = e.dataTransfer.getData('text/bb-snd');
  if (lid) { e.preventDefault(); const it = B.lib.item(lid.split(',')[0]); if (it) { B.useLibItem(it, ch); B.L.smpCh = (ch || B.selCh()).id; render(); } return; }
  if (snd && B.SOUNDS[snd]) { e.preventDefault(); bounceInto(ch, snd); return; }
  const fs = B.audioFiles(e.dataTransfer.files); if (!fs.length) return;
  e.preventDefault(); e.stopPropagation(); loadFiles(fs, ch);
}, true);
// one of Beatbench's own sounds, rendered into this sampler (or a new one)
async function bounceInto(ch, type) {
  B.toast(`Sampling ${B.SOUNDS[type].name}…`);
  const r = await B.bounceSound(type); if (!r) return;
  let f = B.lib.data().folders.find(x => !x.parent && x.name == 'Sampled from Beatbench'); if (!f) f = B.lib.newFolder(null, 'Sampled from Beatbench');
  const it = B.lib.addItem(r.sid, r.name, f.id, {dur:r.dur, chs:1});
  if (ch) { B.commit(); B.setSample(ch, r.sid, r.name, {root:r.root, keep:true}); B.audio.sync(); B.dirty('rack', 'mix', 'roll'); B.save(); }
  else ch = B.addSampler(r.sid, r.name, {root:r.root, quiet:true});
  B.L.smpCh = ch.id; render();
  B.toast(`${it.name} sampled into ${ch.name} · it's in My sounds, Sampled from Beatbench`);
}
B.bounceInto = bounceInto;
B.openSampler = chId => { if (chId) { B.L.smpCh = chId; B.saveL(); } B.win.open('smp'); render(); };
function key(e) {
  const ch = curCh(); if (!ch || !info(ch) || e.ctrlKey || e.metaKey || e.altKey) return false;
  if (e.key == 'Enter') { if (document.activeElement && document.activeElement.closest('button,[role=button],a,[data-lib],[data-lf]')) return false; $('#smpPlay').click(); return true; }
  const k = e.key.toLowerCase();
  if (k == 'f') { fitView(ch); return true; }
  if (k == '+' || k == '=') { const V = vw(ch); zoomAt(ch, (V.v0 + V.v1) / 2, 1.6); return true; }
  if (k == '-' || k == '_') { const V = vw(ch); zoomAt(ch, (V.v0 + V.v1) / 2, 1 / 1.6); return true; }
  return false;
}
B.views.smp = {render, ph, key};
B.on('smpReady', sid => { const ch = curCh(); if (ch && ch.smp.sid == sid && B.win.isOpen('smp')) { busy(); B.dirty('smp'); } });
B.on('smpBusy', busy);
B.on('lib', () => { if (B.win.isOpen('smp')) B.dirty('smp'); });
B.on('cfg', k => { if ((k == 'flats' || k == 'octave' || k == 'accent' || k == '*') && B.win.isOpen('smp')) B.dirty('smp'); });
B.on('param', (scope, k) => { const ch = curCh(); if (ch && scope == ch.id && k == 'tune' && B.win.isOpen('smp')) { const i = w.querySelector('[data-sk="tune"]'), b = w.querySelector('[data-sv="tune"]'); if (i && document.activeElement != i) i.value = Math.round(SLD.tune.map(ch).to(ch.tune || 0) * 1000); if (b) b.textContent = SLD.tune.fmt(ch.tune || 0); } });
new ResizeObserver(() => { if (B.win.isOpen('smp')) { draw(); drawOv(); } }).observe(cv);
// tempo changes move what "fit to tempo" means
let bpmT = 0; B.on('tempo', () => { clearTimeout(bpmT); bpmT = setTimeout(() => { if (B.win.isOpen('smp')) B.dirty('smp'); }, 200); });
})();
