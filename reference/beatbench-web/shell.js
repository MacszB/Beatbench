/* Beatbench shell: windows, knobs and faders, toolbar, browser, menus, hints, keyboard, frame loop, boot */
(() => {
const B = BB, $ = B.$, $$ = B.$$;
B.views = {};
const WINS = {list:'Playlist', rack:'Channel rack', roll:'Piano roll', mix:'Mixer', voc:'Vocal studio', sc:'Sidechain', smp:'Sampler'};
const ws = $('#ws');

/* ---------- render scheduling ---------- */
const dirty = {};
B.dirty = (...ids) => ids.forEach(id => dirty[id] = true);
B.dirtyAll = () => B.dirty(...Object.keys(WINS));

/* ---------- knobs and faders ---------- */
const P = (r, a) => [18 + r * Math.sin(a * Math.PI / 180), 18 - r * Math.cos(a * Math.PI / 180)];
const arc = (r, a0, a1) => { if (a1 < a0) [a0, a1] = [a1, a0]; if (a1 - a0 < .5) a1 = a0 + .5; const [x0, y0] = P(r, a0), [x1, y1] = P(r, a1); return `M${x0.toFixed(2)} ${y0.toFixed(2)}A${r} ${r} 0 ${a1 - a0 > 180 ? 1 : 0} 1 ${x1.toFixed(2)} ${y1.toFixed(2)}`; };
const frac = el => { const mn = +el.dataset.min, mx = +el.dataset.max, v = +(el.dataset.v ?? el.dataset.def); return isFinite(v) ? B.clamp((v - mn) / (mx - mn), 0, 1) : 0; };
function paintCtl(el) {
  const f = frac(el);
  if (el.classList.contains('fader')) { el.style.setProperty('--v', f); return; }
  const a = -135 + 270 * f, bi = el.dataset.bi == '1';
  let svg = el.firstElementChild;
  if (!svg) { el.innerHTML = '<svg viewBox="0 0 36 36"><path class="kt"/><path class="kv"/><circle class="kb" cx="18" cy="18" r="10.5"/><line class="ki"/></svg>'; svg = el.firstElementChild; svg.children[0].setAttribute('d', arc(15, -135, 135)); }
  svg.children[1].setAttribute('d', bi ? arc(15, 0, a) : arc(15, -135, a));
  const [x1, y1] = P(3, a), [x2, y2] = P(8.6, a), ln = svg.children[3];
  ln.setAttribute('x1', x1); ln.setAttribute('y1', y1); ln.setAttribute('x2', x2); ln.setAttribute('y2', y2);
}
B.setCtl = (el, v) => { el.dataset.v = v; el.setAttribute('aria-valuenow', (+v).toFixed(2)); paintCtl(el); };
B.knob = (k, v, o = {}) => `<span class="ctl knob${o.cls ? ' ' + o.cls : ''}" data-k="${k}" data-min="${o.min ?? 0}" data-max="${o.max ?? 1}" data-def="${o.def ?? v}" data-v="${v}"${o.bi ? ' data-bi="1"' : ''}${o.scope ? ` data-scope="${o.scope}"` : ''} data-label="${B.esc(o.label || k)}"${o.color ? ` style="--kc:${o.color}"` : ''} tabindex="0" role="slider" aria-label="${B.esc(o.label || k)}"></span>`;
B.fader = (k, v, o = {}) => `<span class="ctl fader" data-k="${k}" data-min="${o.min ?? 0}" data-max="${o.max ?? 1}" data-def="${o.def ?? v}" data-v="${v}"${o.scope ? ` data-scope="${o.scope}"` : ''} data-label="${B.esc(o.label || k)}" tabindex="0" role="slider" aria-label="${B.esc(o.label || k)}"><i></i></span>`;
B.paintCtls = root => (root || document).querySelectorAll('.ctl').forEach(el => paintCtl(el));

const fmt = (k, v) => {
  if (k == 'pan') return Math.abs(v) < .01 ? 'centered' : Math.round(Math.abs(v) * 100) + '% ' + (v < 0 ? 'left' : 'right');
  if (k.startsWith('eq')) return (v > 0 ? '+' : '') + (+v).toFixed(1) + ' dB';
  if (k == 'swing') return Math.round(v / .6 * 100) + '%';
  if (k == 'tune') return (v > 0 ? '+' : '') + (Math.abs(v % 1) > .01 ? (+v).toFixed(2) : Math.round(v)) + ' semitones';
  if (k == 'att') return Math.round(v * v * 800) + ' ms extra attack';
  if (k == 'rel') return Math.round((.5 + 1.5 * v) * 100) + '% length';
  if (k == 'drel') return Math.round(v * 1000) + ' ms release';
  if (k == 'mwid') return Math.round(v * 100) + '% width';
  if (k == 'ascoff') return Math.abs(v) < .0005 ? 'on the hit' : `${v > 0 ? '+' : '−'}${Math.round(Math.abs(v) * 1000)} ms ${v > 0 ? 'late' : 'early'}`;
  return Math.round(v * 100) + '%';
};
function getParam(scope, k) {
  if (scope == 'g') return k == 'clipdrive' ? B.S.clip.drive : k == 'ascamt' ? B.asc().amt : k == 'ascoff' ? B.asc().off : B.S[k];
  if (scope == 'p') return B.curPat().groove.amt;
  const ch = B.chan(scope); if (!ch) return 0;
  if (k == 'damt') return ch.duck?.amt ?? .7;
  if (k == 'drel') return ch.duck?.rel ?? .22;
  return k.startsWith('eq') ? ch.eq[+k[2]] : ch[k];
}
function setParam(scope, k, v) {
  if (scope == 'g') { if (k == 'clipdrive') B.S.clip.drive = v; else if (k == 'ascamt' || k == 'ascoff') { const a = B.asc(); a[k == 'ascamt' ? 'amt' : 'off'] = v; a.preset = 'Custom'; } else B.S[k] = v; }
  else if (scope == 'p') B.curPat().groove.amt = v;
  else {
    const ch = B.chan(scope); if (!ch) return;
    if (k == 'damt' || k == 'drel') { ch.duck = ch.duck || {src:null, amt:.7, rel:.22}; ch.duck[k == 'damt' ? 'amt' : 'rel'] = v; }
    else if (k.startsWith('eq')) ch.eq[+k[2]] = v; else ch[k] = v;
  }
  B.audio.sync();
  const sel = scope == 'g' || scope == 'p' ? `.ctl[data-scope="${scope}"][data-k="${k}"]` : `[data-ch="${scope}"] .ctl[data-k="${k}"]`;
  $$(sel).forEach(e => { if (+e.dataset.v != v) B.setCtl(e, v); });
  B.emit('param', scope, k, v);
}
B.setParam = setParam;
B.refreshCtls = () => $$('.ctl').forEach(el => { const sc = el.dataset.scope || el.closest('[data-ch]')?.dataset.ch; if (sc) B.setCtl(el, getParam(sc, el.dataset.k)); });
const scopeOf = el => el.dataset.scope || el.closest('[data-ch]')?.dataset.ch;
let toneT = 0;
function ctlInput(el, v, fine) {
  const mn = +el.dataset.min, mx = +el.dataset.max;
  v = B.clamp(v, mn, mx);
  if (el.dataset.k == 'tune' && !fine) v = Math.round(v);
  if (el.dataset.bi == '1' && Math.abs(v) < (mx - mn) * .012) v = 0;
  v = Math.round(v * 1000) / 1000;
  B.c1(); B.setCtl(el, v); setParam(scopeOf(el), el.dataset.k, v);
  B.hint(`<b>${B.esc(el.dataset.label)}</b> ${fmt(el.dataset.k, v)}`, true);
  if (el.dataset.k == 'tone') { clearTimeout(toneT); toneT = setTimeout(() => B.audio.audition(B.chan(scopeOf(el))), 140); }
}
document.addEventListener('pointerdown', e => {
  const el = e.target.closest('.ctl'); if (!el || e.button != 0) return;
  e.preventDefault(); el.setPointerCapture(e.pointerId); el.focus({preventScroll:true, focusVisible:false});
  const y0 = e.clientY, v0 = +el.dataset.v, range = +el.dataset.max - +el.dataset.min, span = el.classList.contains('fader') ? Math.max(40, el.clientHeight - 14) : {slow:300, fast:80}[B.cfg('knob')] || 150;
  const mv = ev => ctlInput(el, v0 + (y0 - ev.clientY) / span * range * (ev.shiftKey ? .2 : 1), ev.shiftKey);
  const up = () => { el.removeEventListener('pointermove', mv); el.removeEventListener('pointerup', up); el.removeEventListener('pointercancel', up); B.endGesture(); B.hintDefault(); };
  el.addEventListener('pointermove', mv); el.addEventListener('pointerup', up); el.addEventListener('pointercancel', up);
});
let wheelT = 0;
document.addEventListener('wheel', e => {
  const el = e.target.closest('.ctl'); if (!el || !B.cfg('wheelKnobs')) return;
  e.preventDefault();
  const range = +el.dataset.max - +el.dataset.min;
  ctlInput(el, +el.dataset.v + (e.deltaY < 0 ? 1 : -1) * range / (e.shiftKey ? 200 : 40));
  clearTimeout(wheelT); wheelT = setTimeout(B.endGesture, 400);
}, {passive:false});
document.addEventListener('dblclick', e => { const el = e.target.closest('.ctl'); if (el) { ctlInput(el, +el.dataset.def); B.endGesture(); } });
B.addAuto = (ch, k) => {
  const ex = B.S.autos.find(a => a.ch == ch && a.k == k);
  if (ex) { B.win.open('list'); B.toast('Already automated: ' + B.autoName(ex)); return ex; }
  B.commit();
  const [lo, hi] = B.PR[k], cur = ch == 'g' ? (k == 'master' ? B.S.master : getParam('g', k)) : getParam(ch, k), v = B.clamp((cur - lo) / (hi - lo), 0, 1);
  const a = {id:B.nid(), ch, k, pts:[{s:0, v}, {s:B.songLen(), v}]};
  B.S.autos.push(a); B.save(); B.win.open('list'); B.dirty('list');
  B.toast('Automation lane added: ' + B.autoName(a) + ' · click the lane to add points');
  return a;
};
document.addEventListener('contextmenu', e => {
  const el = e.target.closest && e.target.closest('.ctl'); if (!el) return;
  e.preventDefault();
  const sc = scopeOf(el), k = el.dataset.k;
  const autoK = sc == 'g' ? (k == 'master' || k == 'ascamt' ? k : null) : sc != 'p' && B.AUTOK.includes(k) ? k : null;
  const items = [{head:el.dataset.label}];
  if (autoK) items.push({label:'Automate in the playlist', act:() => B.addAuto(sc == 'g' ? 'g' : sc, autoK)});
  items.push({label:'Reset to default', act:() => { ctlInput(el, +el.dataset.def); B.endGesture(); }});
  B.menu(e.clientX, e.clientY, items);
});
document.addEventListener('keydown', e => {
  const el = e.target.closest && e.target.closest('.ctl'); if (!el) return;
  const d = {ArrowUp:1, ArrowRight:1, ArrowDown:-1, ArrowLeft:-1}[e.key]; if (!d) return;
  e.preventDefault(); e.stopPropagation();
  ctlInput(el, +el.dataset.v + d * (+el.dataset.max - +el.dataset.min) / (e.shiftKey ? 200 : 40)); B.endGesture();
});

/* ---------- hints ---------- */
const HINTS = {
  rack:'<b>Channel rack</b> · click squares to add steps, scroll over a lit step for velocity. Ctrl-click names to select several. Drag any window edge to resize.',
  roll:'<b>Piano roll</b> · middle-drag moves the view, Ctrl + scroll zooms, Alt + scroll makes notes taller, F fits. Ctrl-drag selects, Shift-drag copies.',
  list:'<b>Playlist</b> · middle-drag moves the view, Ctrl + scroll zooms, Alt + scroll makes tracks taller, F fits the song. Ctrl-drag selects clips.',
  mix:'<b>Mixer</b> · drag faders and knobs (double-click resets). Click a strip to edit its EQ and effects.',
  voc:'<b>Vocal studio</b> · record (noise cancel cleans the take) or import one, then pick a preset or tweak the tabs. Drag notes in the pitch graph to fix them; click it to hear the take from there.',
  sc:'<b>Sidechain</b> · drag the points to shape the dip, double-click to add a point, right-click to remove it. Drag a small circle to bend a segment; Shift snaps to the grid.',
  smp:'<b>Sampler</b> · drag Start, End, the fade dots and the loop handles; drag across the wave to pick the part that plays. Click the wave to hear it, scroll to zoom, Enter plays.'
};
let hintLock = false;
B.hint = (html, lock) => { $('#hintT').innerHTML = html; hintLock = !!lock; };
B.hintDefault = () => { hintLock = false; $('#hintT').innerHTML = HINTS[B.L.front] || '<b>Beatbench</b> · press Space to play'; };
// a pop-up tip near the pointer, after a short rest (Settings, Help on hover)
let tipT = 0, tipFor = null;
const tipHide = () => { clearTimeout(tipT); tipFor = null; $('#tip').hidden = true; };
function tipShow(el, x, y) {
  const t = $('#tip'), txt = el.classList.contains('ctl') ? `${el.dataset.label}: ${fmt(el.dataset.k, +el.dataset.v)}` : el.dataset.h;
  if (!txt) return;
  t.textContent = txt; t.hidden = false;
  const r = t.getBoundingClientRect();
  t.style.left = Math.max(6, Math.min(x + 14, innerWidth - r.width - 6)) + 'px';
  t.style.top = (y + 22 + r.height > innerHeight - 6 ? y - r.height - 12 : y + 22) + 'px';
}
document.addEventListener('pointerover', e => {
  const h = e.target.closest && e.target.closest('[data-h],.ctl'), mode = B.cfg('tips');
  if (h !== tipFor) { tipHide(); if (h && mode != 'bar' && e.pointerType == 'mouse') { tipFor = h; const x = e.clientX, y = e.clientY; tipT = setTimeout(() => { if (tipFor === h && h.isConnected) tipShow(h, x, y); }, 650); } }
  if (hintLock) return;
  if (!h || mode == 'pop') return B.hintDefault();
  if (h.classList.contains('ctl')) $('#hintT').innerHTML = `<b>${B.esc(h.dataset.label)}</b> ${fmt(h.dataset.k, +h.dataset.v)} · drag, scroll or double-click to reset`;
  else $('#hintT').textContent = h.dataset.h;
});
document.addEventListener('pointerdown', tipHide, true);
document.addEventListener('wheel', tipHide, {passive:true, capture:true});
document.addEventListener('keydown', tipHide, true);

/* ---------- menus ---------- */
B.menu = (x, y, items) => {
  const m = $('#menu');
  m.innerHTML = items.map((it, i) => it.sep ? '<hr>' : it.head ? `<div class="mh">${B.esc(it.head)}</div>` : `<button data-i="${i}"${it.color ? ` style="--c:${it.color}"` : ''}>${it.color ? '<i></i>' : ''}${B.esc(it.label)}</button>`).join('');
  m.hidden = false;
  const r = m.getBoundingClientRect();
  m.style.left = Math.max(6, Math.min(x, innerWidth - r.width - 6)) + 'px';
  m.style.top = Math.max(6, Math.min(y, innerHeight - r.height - 6)) + 'px';
  m.onclick = e => { const b = e.target.closest('button[data-i]'); if (!b) return; const it = items[+b.dataset.i]; B.closeMenu(); it.act && it.act(); };
  m.querySelector('button')?.focus({preventScroll:true});
};
B.closeMenu = () => { $('#menu').hidden = true; };
document.addEventListener('pointerdown', e => { if (!e.target.closest('#menu')) B.closeMenu(); }, true);

/* ---------- windows ---------- */
let prevW = 0, prevH = 0;
// windows stack 1..n in the order they were last used, so their layer numbers never climb past the menus and dialogs
function restack(front) {
  const ids = Object.keys(WINS).sort((a, b) => (B.L.wins[a]?.z || 0) - (B.L.wins[b]?.z || 0));
  if (front) { ids.splice(ids.indexOf(front), 1); ids.push(front); }
  // windows kept on top (the pin in the title bar) always stack above the others
  const top = k => !!(B.L.wins[k] && B.L.wins[k].top);
  // and a pinned window never buries another pinned one: a pinned window it would mostly cover stays in front of it
  // (so clicking a big pinned playlist can't swallow a pinned channel rack; windows that only partly overlap still come forward).
  // Built bottom-up, keeping the current order wherever that rule allows.
  const must = (w, x) => B.L.wins[w].open && B.L.wins[x].open && hides(x, w) && !hides(w, x); // w has to sit above x
  const left = ids.filter(top), pinned = [];
  while (left.length) {
    let i = left.findIndex(w => !left.some(x => x != w && must(w, x)));
    if (i < 0) i = 0;
    pinned.push(left.splice(i, 1)[0]);
  }
  [...ids.filter(k => !top(k)), ...pinned].forEach((k, i) => { if (B.L.wins[k]) B.L.wins[k].z = i + 1; });
}
// does window a cover most (85%+) of what can be seen of window b? (parts dragged past the workspace edge don't count)
function hides(a, b) {
  const W = ws.clientWidth, H = ws.clientHeight;
  const r = k => { const w = B.L.wins[k], o = w.max ? {x:0, y:0, w:W, h:H} : w; return {x0:Math.max(0, o.x), y0:Math.max(0, o.y), x1:Math.min(W, o.x + o.w), y1:Math.min(H, o.y + o.h)}; };
  const A = r(a), Q = r(b), area = Math.max(0, Q.x1 - Q.x0) * Math.max(0, Q.y1 - Q.y0); if (!(area > 0)) return false;
  const ix = Math.max(0, Math.min(A.x1, Q.x1) - Math.max(A.x0, Q.x0)), iy = Math.max(0, Math.min(A.y1, Q.y1) - Math.max(A.y0, Q.y0));
  return ix * iy >= .85 * area;
}
const winEl = id => $('#w-' + id);
function defaults() {
  const W = ws.clientWidth, H = ws.clientHeight;
  const box = (w, h, x, y) => { w = Math.min(W - 24, w); h = Math.min(H - 24, h); return {w, h, x:Math.max(12, Math.min(x, W - w - 12)), y:Math.max(12, Math.min(y, H - h - 12))}; };
  return {
    list:{x:0, y:0, w:W, h:H, open:true, z:1},
    rack:{...box(840, 118 + B.S.channels.length * 40 + 52, Math.round(W * .1), Math.min(108, Math.round(H * .14))), open:true, z:4},
    roll:{...box(920, 540, Math.round(W * .07), Math.round(H * .08)), open:false, z:3},
    mix:{...box(1000, 470, Math.round(W * .05), H - 482), open:false, z:2},
    voc:{...box(1060, 720, Math.round(W * .06), Math.round(H * .05)), open:false, z:2},
    sc:{...box(940, 560, Math.round(W * .08), Math.round(H * .07)), open:false, z:2},
    smp:{...box(1000, 660, Math.round(W * .07), Math.round(H * .05)), open:false, z:2}
  };
}
B.resetLayout = () => { const def = defaults(); Object.keys(WINS).forEach(k => { const open = B.L.wins[k] && B.L.wins[k].open; B.L.wins[k] = {...def[k], open:k == 'list' || !!open}; }); restack(null); Object.keys(WINS).forEach(id => { place(id); if (B.L.wins[id].open) B.views[id].render(); }); pickFront(); updBtns(); B.saveL(); };
function place(id) {
  const w = B.L.wins[id], el = winEl(id);
  el.style.left = w.x + 'px'; el.style.top = w.y + 'px'; el.style.width = w.w + 'px'; el.style.height = w.h + 'px'; el.style.zIndex = w.z;
  el.classList.toggle('open', !!w.open); el.classList.toggle('max', !!w.max); el.classList.toggle('pinned', !!w.top);
  const pin = el.querySelector('.wb.pin'); if (pin) { pin.classList.toggle('on', !!w.top); pin.setAttribute('aria-pressed', String(!!w.top)); pin.setAttribute('aria-label', w.top ? 'Stop keeping on top' : 'Keep on top'); }
}
function pickFront() {
  const open = Object.keys(WINS).filter(k => B.L.wins[k].open).sort((a, b) => B.L.wins[b].z - B.L.wins[a].z);
  if (open[0]) B.win.focus(open[0]); else { B.L.front = null; tabs(); }
}
function updBtns() {
  $$('[data-open]').forEach(b => {
    const id = b.dataset.open;
    b.classList.toggle('act', id == 'browser' ? !!B.L.sb : id == 'assist' ? !!B.L.sa : B.win.isOpen(id));
    if (WINS[id]) b.classList.toggle('pinned', !!B.L.wins[id]?.top);
  });
}
// is this window's title bar hidden under windows kept on top? (then its own pin can't be reached)
function buried(id) {
  const w = B.L.wins[id]; if (!w || !w.open || ws.classList.contains('compact')) return false;
  const W = ws.clientWidth, H = ws.clientHeight, rect = o => o.max ? {x:0, y:0, w:W, h:H} : o, r = rect(w);
  const above = Object.keys(WINS).filter(k => k != id && B.L.wins[k].open && B.L.wins[k].z > w.z).map(k => rect(B.L.wins[k]));
  const pts = [.1, .3, .5, .7, .9].map(f => [r.x + r.w * f, r.y + 16]);
  return pts.filter(([x, y]) => above.some(o => x >= o.x && x <= o.x + o.w && y >= o.y && y <= o.y + o.h)).length >= 3;
}

function tabs() {
  $('#tabs').innerHTML = Object.entries(WINS).map(([k, n]) => `<button data-tab="${k}" class="${B.L.front == k ? 'on' : ''}">${n}</button>`).join('');
  $('#tabs .on')?.scrollIntoView({block:'nearest', inline:'nearest'});
}
B.win = {
  el: winEl,
  isOpen: id => !!(B.L && B.L.wins[id] && B.L.wins[id].open), // false until the layout has loaded
  open(id) { const w = B.L.wins[id]; const was = w.open; w.open = true; place(id); B.win.focus(id); if (!was || dirty[id]) { dirty[id] = false; B.views[id].render(); } updBtns(); B.saveL(); },
  close(id) { B.L.wins[id].open = false; B.L.wins[id].max = false; place(id); pickFront(); updBtns(); B.saveL(); },
  toggle(id) {
    if (B.win.isOpen(id) && B.L.front == id && !buried(id)) { B.win.close(id); return; }
    B.win.open(id);
    if (buried(id)) B.toast(`${WINS[id]} is under a window that stays on top · right-click its button up top to keep it on top too`);
  },
  // keep a window above the others (or let it go); it stays pinned after closing and reopening
  pin(id, on) {
    const w = B.L.wins[id]; w.top = on ?? !w.top;
    if (!w.open) B.win.open(id);
    place(id); B.win.focus(id); updBtns(); B.saveL();
    B.toast(w.top ? `${WINS[id]} stays on top` : `${WINS[id]} no longer stays on top`);
  },
  focus(id) {
    restack(id);
    B.L.front = id;
    Object.keys(WINS).forEach(k => { const e = winEl(k); e.style.zIndex = B.L.wins[k].z; e.classList.toggle('front', k == id); });
    tabs(); B.hintDefault();
  }
};
B.side = (which, on) => {
  const k = which == 'browser' ? 'sb' : 'sa';
  B.L[k] = on ?? !B.L[k];
  if (B.L[k] && innerWidth <= 980) { const o = k == 'sb' ? 'sa' : 'sb'; B.L[o] = false; $('#app').classList.remove(o); }
  $('#app').classList.toggle(k, B.L[k]);
  updBtns(); B.saveL();
  if (which == 'assist' && B.L.sa) setTimeout(() => $('#ainput')?.focus({preventScroll:true}), 50);
};
function fitWins() {
  const W = ws.clientWidth, H = ws.clientHeight; if (!W || !H) return;
  if (W < 600 && B.L.sb && B.L.sa && innerWidth > 980) { B.side('browser', false); return; }
  ws.classList.toggle('compact', W < 760);
  Object.keys(WINS).forEach(id => {
    const w = B.L.wins[id];
    const fill = prevW && w.x <= 0 && w.y <= 0 && w.w >= prevW - 2 && w.h >= prevH - 2;
    if (fill) { w.w = W; w.h = H; }
    const m = minOf(id); w.w = B.clamp(w.w, m.w, Math.max(m.w, W)); w.h = B.clamp(w.h, m.h, Math.max(m.h, H));
    w.x = B.clamp(w.x, Math.min(0, 80 - w.w), Math.max(0, W - 80)); w.y = B.clamp(w.y, 0, Math.max(0, H - 40));
    place(id);
  });
  prevW = W; prevH = H; B.saveL();
}
/* window edges: drag any side or corner to resize, with snapping to the workspace and to other windows */
const EOUT = 7, EIN = 5, ECOR = 16, SNAP = 9, CURS = {n:'ns', s:'ns', e:'ew', w:'ew', ne:'nesw', sw:'nesw', nw:'nwse', se:'nwse'};
const MIN = {rack:{w:380, h:190}, roll:{w:420, h:260}, list:{w:420, h:220}, mix:{w:420, h:260}, voc:{w:520, h:360}, sc:{w:480, h:380}, smp:{w:520, h:420}};
const minOf = id => MIN[id] || {w:300, h:170};
// the edge or corner under the pointer; the top-most window wins, and a window covers the edges of windows below it
function edgeAt(cx, cy) {
  if (ws.classList.contains('compact')) return null;
  const R = ws.getBoundingClientRect(), x = cx - R.left, y = cy - R.top;
  const order = Object.keys(WINS).filter(k => B.L.wins[k].open).sort((a, b) => B.L.wins[b].z - B.L.wins[a].z);
  for (const id of order) {
    const w = B.L.wins[id], X1 = w.x + w.w, Y1 = w.y + w.h;
    if (w.max) return null; // a maximized window covers everything below it and has no edges to drag
    if (x < w.x - EOUT || x > X1 + EOUT || y < w.y - EOUT || y > Y1 + EOUT) continue;
    let v = y < w.y + EIN ? 'n' : y > Y1 - EIN ? 's' : '', h = x < w.x + EIN ? 'w' : x > X1 - EIN ? 'e' : '';
    // corners get a bigger target along both sides
    if (v && !h) h = x < w.x + ECOR ? 'w' : x > X1 - ECOR ? 'e' : '';
    if (h && !v) v = y < w.y + ECOR ? 'n' : y > Y1 - ECOR ? 's' : '';
    if (v || h) return {id, e:v + h};
    return null; // inside this window, away from its edges
  }
  return null;
}
let rzHover = null;
function showEdge(hit) {
  const key = hit ? hit.id + hit.e : '';
  if (key == (rzHover ? rzHover.id + rzHover.e : '')) return;
  if (rzHover) delete winEl(rzHover.id).dataset.rze;
  rzHover = hit;
  if (hit) { winEl(hit.id).dataset.rze = hit.e; ws.dataset.rz = CURS[hit.e]; } else delete ws.dataset.rz;
}
// edge lines other windows and the workspace offer for snapping
function snapLines(id) {
  const xs = [0, ws.clientWidth], ys = [0, ws.clientHeight];
  Object.keys(WINS).forEach(k => { const o = B.L.wins[k]; if (k == id || !o.open || o.max) return; xs.push(o.x, o.x + o.w); ys.push(o.y, o.y + o.h); });
  return {xs, ys};
}
const snapTo = (v, lines) => { let best = null; for (const t of lines) if (Math.abs(t - v) <= SNAP && (best == null || Math.abs(t - v) < Math.abs(best - v))) best = t; return best; };
function resizeWin(hit, e) {
  const id = hit.id, w = B.L.wins[id], el = winEl(id), m = minOf(id), W = ws.clientWidth, H = ws.clientHeight;
  const s = {x:e.clientX, y:e.clientY, L:w.x, T:w.y, R:w.x + w.w, B:w.y + w.h}, lines = snapLines(id), E = hit.e;
  ws.setPointerCapture(e.pointerId); document.documentElement.classList.add('rzing'); document.documentElement.dataset.rz = CURS[E]; el.dataset.rze = E;
  B.hint(`<b>Resizing ${WINS[id]}</b> · edges snap to the workspace and other windows; hold Alt to place freely`, true);
  const mv = ev => {
    const dx = ev.clientX - s.x, dy = ev.clientY - s.y, free = ev.altKey;
    let L = s.L, T = s.T, R = s.R, Bt = s.B;
    const sx = v => free ? v : snapTo(v, lines.xs) ?? v, sy = v => free ? v : snapTo(v, lines.ys) ?? v;
    if (E.includes('w')) L = B.clamp(sx(s.L + dx), Math.min(0, s.L), R - m.w);
    if (E.includes('e')) R = B.clamp(sx(s.R + dx), L + m.w, Math.max(W, s.R));
    if (E.includes('n')) T = B.clamp(sy(s.T + dy), 0, Bt - m.h);
    if (E.includes('s')) Bt = B.clamp(sy(s.B + dy), T + m.h, Math.max(H, s.B));
    w.x = Math.round(L); w.y = Math.round(T); w.w = Math.round(R - L); w.h = Math.round(Bt - T); place(id);
  };
  const up = () => {
    ws.removeEventListener('pointermove', mv); ws.removeEventListener('pointerup', up); ws.removeEventListener('pointercancel', up);
    document.documentElement.classList.remove('rzing'); delete document.documentElement.dataset.rz; delete el.dataset.rze; rzHover = null; delete ws.dataset.rz;
    B.win.focus(id); B.hintDefault(); B.saveL(); // a new size can change which pinned window covers which
  };
  ws.addEventListener('pointermove', mv); ws.addEventListener('pointerup', up); ws.addEventListener('pointercancel', up);
}
// double-click an edge: the channel rack fits its channels; otherwise the window stretches to that side of the workspace
function stretchWin(hit) {
  const id = hit.id, w = B.L.wins[id], W = ws.clientWidth, H = ws.clientHeight, m = minOf(id);
  if (id == 'rack' && /^[ns]/.test(hit.e) && hit.e.length == 1) { B.win.fit('rack'); return; }
  const R = w.x + w.w, Bt = w.y + w.h;
  if (hit.e.includes('w')) { w.x = 0; w.w = R; }
  if (hit.e.includes('e')) w.w = Math.max(m.w, W - w.x);
  if (hit.e.includes('n')) { w.y = 0; w.h = Bt; }
  if (hit.e.includes('s')) w.h = Math.max(m.h, H - w.y);
  place(id); B.win.focus(id); B.saveL();
}
// make the channel rack exactly as tall as its channels need (within the workspace)
B.win.fit = id => {
  if (id != 'rack') return;
  const w = B.L.wins.rack; if (!w.open || w.max || ws.classList.contains('compact')) return;
  const sc = $('#rackScroll'), need = $('#rows').offsetHeight + ($('.radd')?.offsetHeight || 0), H = ws.clientHeight;
  const h = B.clamp(Math.round(w.h - sc.clientHeight + need + 2), minOf('rack').h, H);
  if (h == w.h) return;
  w.h = h; if (w.y + h > H) w.y = Math.max(0, H - h);
  place('rack'); B.saveL();
};
ws.addEventListener('pointermove', e => { if (e.buttons || e.pointerType == 'touch') return; showEdge(edgeAt(e.clientX, e.clientY)); }, true);
ws.addEventListener('pointerleave', () => { if (!document.documentElement.classList.contains('rzing')) showEdge(null); });
ws.addEventListener('pointerdown', e => {
  const hit = e.button == 0 ? edgeAt(e.clientX, e.clientY) : null;
  if (hit) { e.preventDefault(); e.stopPropagation(); if (B.L.front != hit.id) B.win.focus(hit.id); resizeWin(hit, e); return; }
  const win = e.target.closest('.win'); if (!win) return;
  const id = win.dataset.win;
  if (B.L.front != id) B.win.focus(id);
  if (ws.classList.contains('compact') || e.button != 0 || e.target.closest('[data-wa]')) return;
  const w = B.L.wins[id], W = ws.clientWidth, H = ws.clientHeight, sx = e.clientX, sy = e.clientY;
  const bar = e.target.closest('.wt'), grip = e.target.closest('.wrs');
  if (bar && !w.max) {
    const x0 = w.x, y0 = w.y, lines = snapLines(id);
    bar.setPointerCapture(e.pointerId); bar.style.cursor = 'grabbing';
    bar.onpointermove = ev => {
      let x = x0 + ev.clientX - sx, y = y0 + ev.clientY - sy;
      // window sides snap to the workspace and to other windows; Alt places freely
      if (!ev.altKey) {
        const a = snapTo(x, lines.xs), b = snapTo(x + w.w, lines.xs), c = snapTo(y, lines.ys), d = snapTo(y + w.h, lines.ys);
        const ddx = [a != null ? a - x : null, b != null ? b - x - w.w : null].filter(v => v != null).sort((p, q) => Math.abs(p) - Math.abs(q))[0];
        const ddy = [c != null ? c - y : null, d != null ? d - y - w.h : null].filter(v => v != null).sort((p, q) => Math.abs(p) - Math.abs(q))[0];
        if (ddx != null) x += ddx; if (ddy != null) y += ddy;
      }
      w.x = B.clamp(x, 80 - w.w, W - 80); w.y = B.clamp(y, 0, H - 32); win.style.transform = `translate(${w.x - x0}px,${w.y - y0}px)`;
    };
    bar.onpointerup = bar.onpointercancel = () => { bar.onpointermove = bar.onpointerup = bar.onpointercancel = null; bar.style.cursor = ''; win.style.transform = ''; place(id); B.win.focus(id); B.saveL(); };
  } else if (grip) resizeWin({id, e:'se'}, e);
}, true);
ws.addEventListener('click', e => {
  const a = e.target.closest('[data-wa]'); if (a) { const id = a.closest('.win').dataset.win; if (a.dataset.wa == 'close') B.win.close(id); else if (a.dataset.wa == 'pin') B.win.pin(id); else { B.L.wins[id].max = !B.L.wins[id].max; place(id); B.win.focus(id); B.saveL(); } return; }
  const t = e.target.closest('[data-tab]'); if (t) B.win.open(t.dataset.tab);
});
ws.addEventListener('dblclick', e => {
  const hit = edgeAt(e.clientX, e.clientY); if (hit) { e.stopPropagation(); stretchWin(hit); return; }
  const bar = e.target.closest('.wt'); if (bar && !e.target.closest('[data-wa]')) { const id = bar.closest('.win').dataset.win; B.L.wins[id].max = !B.L.wins[id].max; place(id); B.win.focus(id); B.saveL(); }
}, true);
ws.addEventListener('contextmenu', e => { if (!e.target.closest('input,textarea,select')) e.preventDefault(); });

/* ---------- toolbar ---------- */
function hdr() {
  $('#mPat').classList.toggle('on', B.S.mode == 'pattern'); $('#mSong').classList.toggle('on', B.S.mode == 'song');
  // the sidechain button opens its window like the other window buttons; a small bar under it shows the sidechain is on
  const asc = !!(B.S.asc && B.S.asc.on), ab = $('#ascBtn'); ab.classList.toggle('scon', asc); ab.setAttribute('aria-label', `Sidechain window · automatic sidechain ${asc ? 'on' : 'off'}`);
  const pl = B.audio.isPlaying();
  $('#play').classList.toggle('on', pl); $('#play').setAttribute('aria-label', pl ? 'Pause' : 'Play');
  $('#playIco').setAttribute('d', pl ? 'M4 2.5h3v11H4zM9 2.5h3v11H9z' : 'M4.5 2.5v11l9-5.5z');
  if (!$('#tempo input')) $('#bpmV').textContent = (+B.S.bpm).toFixed(1);
  B.refreshCtls();
}
B.hdr = hdr;
B.setMode = m => { B.S.mode = m; B.audio.modeChanged(); hdr(); B.dirty('list', 'rack'); B.save(); };
B.setTempo = v => { B.S.bpm = Math.round(B.clamp(v, 40, 240) * 10) / 10; $('#bpmV') && ($('#bpmV').textContent = B.S.bpm.toFixed(1)); B.audio.sync(); B.emit('tempo'); };
$('#play').onclick = () => B.audio.isPlaying() ? B.audio.pause() : B.audio.start();
$('#stop').onclick = () => B.audio.stop();
$('#mPat').onclick = () => B.setMode('pattern');
$('#mSong').onclick = () => B.setMode('song');
const tempo = $('#tempo');
tempo.addEventListener('pointerdown', e => {
  if (e.target.closest('input') || e.button != 0) return;
  e.preventDefault(); tempo.setPointerCapture(e.pointerId);
  const y0 = e.clientY, b0 = B.S.bpm;
  tempo.onpointermove = ev => { B.c1(); const raw = b0 + (y0 - ev.clientY) * (ev.shiftKey ? .05 : .4); B.setTempo(ev.shiftKey ? raw : Math.round(raw)); B.hint(`<b>Tempo</b> ${B.S.bpm.toFixed(1)} BPM`, true); };
  tempo.onpointerup = tempo.onpointercancel = () => { tempo.onpointermove = tempo.onpointerup = tempo.onpointercancel = null; B.endGesture(); B.hintDefault(); };
});
tempo.addEventListener('wheel', e => { e.preventDefault(); B.c1(); B.setTempo(B.S.bpm + (e.deltaY < 0 ? 1 : -1) * (e.shiftKey ? .1 : 1)); clearTimeout(wheelT); wheelT = setTimeout(B.endGesture, 400); }, {passive:false});
tempo.addEventListener('keydown', e => { const d = {ArrowUp:1, ArrowDown:-1}[e.key]; if (d && !e.target.closest('input')) { e.preventDefault(); B.commit(); B.setTempo(B.S.bpm + d); B.save(); } if (e.key == 'Enter' && !e.target.closest('input')) editTempo(); });
tempo.addEventListener('dblclick', editTempo);
function editTempo() {
  if ($('#tempo input')) return;
  tempo.innerHTML = `<input type="number" min="40" max="240" step="0.1" value="${B.S.bpm}" aria-label="Tempo in BPM"><small>BPM</small>`;
  const i = tempo.querySelector('input'); i.focus(); i.select();
  const done = ok => { if (ok && +i.value) { B.commit(); B.setTempo(+i.value); B.save(); } tempo.innerHTML = `<b id="bpmV">${B.S.bpm.toFixed(1)}</b><small>BPM</small>`; };
  i.onkeydown = e => { e.stopPropagation(); if (e.key == 'Enter') done(true); if (e.key == 'Escape') done(false); };
  i.onblur = () => done(true);
}
$$('[data-open]').forEach(b => b.onclick = e => {
  const id = b.dataset.open;
  if (id == 'browser' || id == 'assist') { B.side(id); return; }
  // Shift-click: keep on top or let go; a closed window that's already pinned just opens, still on top
  if (e.shiftKey && !ws.classList.contains('compact')) { if (!B.win.isOpen(id) && B.L.wins[id].top) B.win.open(id); else B.win.pin(id); return; }
  B.win.toggle(id);
});
$$('[data-open]').forEach(b => {
  const id = b.dataset.open; if (!WINS[id]) return;
  b.addEventListener('contextmenu', e => {
    e.preventDefault();
    const w = B.L.wins[id], pinned = Object.keys(WINS).filter(k => B.L.wins[k].top), compact = ws.classList.contains('compact');
    B.menu(e.clientX, e.clientY, [
      {head:WINS[id]},
      ...(compact ? [] : [{label:w.top ? 'Stop keeping on top' : 'Keep on top', act:() => B.win.pin(id)}]),
      {label:!w.open ? 'Open' : B.L.front == id && !buried(id) ? 'Close' : 'Bring to front', act:() => { if (w.open && B.L.front == id && !buried(id)) B.win.close(id); else B.win.open(id); }},
      ...(pinned.length && !compact ? [{sep:1}, {label:`Unpin all (${pinned.map(k => WINS[k]).join(', ')})`, act:() => { pinned.forEach(k => { B.L.wins[k].top = false; place(k); }); B.win.focus(B.L.front || id); updBtns(); B.saveL(); B.toast('No windows stay on top now'); }}] : [])
    ]);
  });
});
/* automatic sidechain: one click and everything melodic ducks under the kick; the Sidechain window shapes it */
const ASC0 = () => ({on:false, src:'auto', trig:[], steps:[1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0], amt:.6, len:2, curve:null, shape:'pump', preset:'Classic duck', base:'Classic duck', vel:false, off:0, band:'full', xover:180, chans:{}, ap:{on:true, locks:{chans:{}}}});
B.asc = () => {
  let a = B.S.asc;
  if (a && a._v == 2) return a;
  a = B.S.asc = Object.assign(ASC0(), a || {});
  // older projects had a named shape with a release time, 'beat' or 'half' triggers, and a list of left-out channels
  if (!Array.isArray(a.curve) || a.curve.length < 2) { a.curve = JSON.parse(JSON.stringify(B.ASC_SHAPES[a.shape] || B.ASC_SHAPES.pump)); if (a.rel != null) a.len = a.rel <= .1 ? 1 : a.rel <= .26 ? 2 : a.rel <= .45 ? 4 : 8; }
  if (a.src == 'beat' || a.src == 'half') { const n = a.src == 'beat' ? 4 : 2; a.steps = Array.from({length:16}, (_, i) => i % n ? 0 : 1); a.src = 'rhythm'; }
  else if (!['auto', 'chans', 'rhythm'].includes(a.src)) { a.trig = a.src ? [a.src] : []; a.src = a.src ? 'chans' : 'auto'; }
  if (!a.chans || typeof a.chans != 'object') a.chans = {};
  if (Array.isArray(a.ex)) { a.ex.forEach(id => { a.chans[id] = {...a.chans[id], on:false}; }); delete a.ex; }
  if (!Array.isArray(a.steps) || a.steps.length != 16) a.steps = ASC0().steps;
  if (!Array.isArray(a.trig)) a.trig = [];
  delete a.rel; a._v = 2;
  return a;
};
B.ascSummary = () => {
  const a = B.asc(), tg = B.ascTargets(), src = B.ascSources(), r = B.ascRhythm(), s = tg.length == 1 ? 's' : '';
  const who = tg.length ? (tg.length <= 4 ? tg.map(c => c.name).join(', ') : `${tg.length} channels`) : 'nothing yet';
  const how = r ? (a.src == 'rhythm' ? `pump${s} to the sidechain's own rhythm` : `pump${s} on every beat (no kick found)`) : src.length ? `duck${s} under ${src.map(c => c.name).join(' and ')}` : `wait${s} for a trigger channel`;
  const band = a.band == 'low' ? ` · lows only, under ${Math.round(a.xover)} Hz` : a.band == 'high' ? ` · highs only, above ${Math.round(a.xover)} Hz` : '';
  return `${who} ${how}${band}`;
};
B.setAsc = (on, o = {}) => {
  B.commit(); const a = B.asc(); a.on = on ?? !a.on; Object.assign(a, o);
  B.audio.ensure(); B.audio.sync(); hdr(); B.dirty('mix', 'rack', 'sc'); B.save();
  B.toast(a.on ? `Automatic sidechain on · ${B.ascSummary()}` : 'Automatic sidechain off');
};
$('#metro').onclick = () => { B.L.metro = !B.L.metro; $('#metro').classList.toggle('act', B.L.metro); B.saveL(); B.toast(B.L.metro ? 'Metronome on' : 'Metronome off'); };
$('#undo').onclick = () => B.undo();
$('#redo').onclick = () => B.redo();
$('#helpBtn').onclick = () => $('#helpOv').classList.add('on');
const BK = 'beatbench.backups';
B.backups = () => { try { return JSON.parse(localStorage.getItem(BK)) || []; } catch (e) { return []; } };
B.backup = manual => {
  if (B.erasing) return false;
  const list = B.backups(), data = B.snap();
  if (!manual && list[0] && list[0].data == data) return false;
  list.unshift({t:Date.now(), n:B.S.patterns.length, c:B.S.channels.length, data});
  while (list.length > (+B.cfg('bkKeep') || 10)) list.pop();
  for (;;) { try { localStorage.setItem(BK, JSON.stringify(list)); return true; } catch (e) { if (list.length <= 1) return false; list.pop(); } }
};
function bkRender() {
  const l = B.backups();
  $('#bkList').innerHTML = l.length ? l.map((b, i) => `<div><b>${B.esc(new Date(b.t).toLocaleString([], {dateStyle:'medium', timeStyle:'short'}))}</b><span>${b.n} patterns · ${b.c} channels</span><button class="tb xs" data-bk="${i}">Restore</button></div>`).join('') : '<div><span>No backups yet. The first one is made a few minutes after you start working.</span></div>';
}
$('#bkList').addEventListener('click', e => {
  const b = e.target.closest('[data-bk]'); if (!b) return;
  const it = B.backups()[+b.dataset.bk]; if (!it) return;
  const m = B.migrate(JSON.parse(it.data)); if (!m) return;
  B.commit(); B.audio.stop(); B.S = m; B.reload(); $('#pjMsg').textContent = 'Backup restored. Ctrl+Z goes back to what you had.';
});
$('#bkNow').onclick = () => { $('#pjMsg').textContent = B.backup(true) ? 'Backup saved.' : 'Could not save a backup: browser storage is full or blocked.'; bkRender(); };
let bkLast = Date.now();
setInterval(() => { const m = +B.cfg('bkEvery'); if (B.S && m > 0 && Date.now() - bkLast >= m * 60000 - 500) { bkLast = Date.now(); B.backup(false); } }, 30000);
document.addEventListener('visibilitychange', () => {
  if (document.hidden && B.S) B.backup(false);
  if (document.hidden && B.cfg('bgPause') && B.audio.isPlaying() && !(B.recording && B.recording())) { B.audio.stop(); B.toast('Paused while Beatbench was hidden'); }
});
$('#projBtn').onclick = () => { $('#pj').value = B.snap(); $('#pjMsg').textContent = ''; $('#pjOffRow').hidden = !B.hosted(); bkRender(); $('#projOv').classList.add('on'); };

/* ---------- project dialog ---------- */
$('#pjCopy').onclick = async () => { try { await navigator.clipboard.writeText($('#pj').value); $('#pjMsg').textContent = 'Copied. Paste it into a .json file to keep it.'; } catch (e) { $('#pj').select(); $('#pjMsg').textContent = 'Copying was blocked: the text is selected, press Ctrl+C.'; } };
function loadData(d, msg) { const m = B.migrate(d); if (!m) { $('#pjMsg').textContent = 'That does not look like a Beatbench project.'; return; } B.commit(); B.audio.stop(); B.S = m; B.reload(); $('#pjMsg').textContent = msg; }
// a saved project file carries its vocal takes too (older files and pasted text are just the project)
async function loadAny(d, msg) {
  if (d && d.beatbench && d.project) {
    const ok = await B.loadBundle(d), n = (d.takes || []).length, ns = (d.samples || []).length;
    $('#pjMsg').textContent = ok ? msg + (n || ns ? ` With ${[n ? `${n} vocal take${n > 1 ? 's' : ''}` : '', ns ? `${ns} sample${ns > 1 ? 's' : ''}` : ''].filter(Boolean).join(' and ')}.` : '') : 'That does not look like a Beatbench project.';
  } else loadData(d, msg);
}
$('#pjLoad').onclick = () => { let d; try { d = JSON.parse($('#pj').value); } catch (e) { $('#pjMsg').textContent = 'Could not read that text as a project.'; return; } loadAny(d, 'Project loaded.'); };
$('#pjFile').onchange = e => { const f = e.target.files[0]; e.target.value = ''; if (!f) return; $('#pjMsg').textContent = 'Opening ' + f.name + '…'; f.text().then(t => { let d; try { d = JSON.parse(t); } catch (x) { $('#pjMsg').textContent = 'Could not read that file.'; return; } loadAny(d, f.name + ' loaded.'); }); };
$('#pjSave').onclick = async () => { $('#pjMsg').textContent = 'Packing the project…'; const r = await B.saveProjectFile(); $('#pjMsg').textContent = r.ok ? 'Saved Beatbench project.json, vocal takes and samples included. Open it in any copy of Beatbench.' : r.msg; };
$('#pjOffline').onclick = () => { $('#projOv').classList.remove('on'); B.recHelp(); };
$('#pjNew').onclick = () => loadData(B.blank(), 'New project started. Undo brings the old one back.');
$('#pjDemo').onclick = () => loadData(B.demo(), 'Demo song loaded.');
document.addEventListener('click', e => { if (e.target.closest('[data-close]') || e.target.classList.contains('ov')) $$('.ov').forEach(o => o.classList.remove('on')); });

/* ---------- browser ---------- */
function browser() {
  const q = B.norm($('#bsearch').value), m = s => !q || B.norm(s).includes(q);
  $('#bSounds').innerHTML = B.soundTree ? B.soundTree($('#bsearch').value.trim()) : '';
  $('#bPats').innerHTML = B.S.patterns.filter(p => m(p.name)).map(p => `<div class="bi${p.id == B.S.cur ? ' on' : ''}" draggable="true" data-pat="${p.id}" style="--c:${B.pcol(p)}" data-h="Click to edit this pattern, double-click to rename it, right-click for more. Drag it onto the playlist to place it."><span class="dot"></span><span class="t">${B.esc(p.name)}<small>${p.len / 16} bar${p.len > 16 ? 's' : ''}</small></span></div>`).join('') || '<div class="bsub">No matching patterns</div>';
  $('#bGrooves').innerHTML = B.GROOVES.map((g, i) => [g, i]).filter(([g]) => m(g.name + g.tag)).map(([g, i]) => `<div class="bi" data-groove="${i}" style="--c:${B.PCOL[i % B.PCOL.length]}" data-h="Adds this drum groove as a new pattern and sets the tempo to ${g.bpm}"><span class="dot"></span><span class="t">${B.esc(g.name)}<small>${B.esc(g.tag)} · ${g.bpm} BPM</small></span></div>`).join('') || '<div class="bsub">No matching grooves</div>';
}
B.browser = browser;
$('#bsearch').oninput = browser;
$('#browser').addEventListener('click', e => {
  const add = e.target.closest('[data-add]'); if (add) { B.addChannel(add.dataset.add); return; }
  const s = e.target.closest('[data-snd]'); if (s) { B.audio.preview(s.dataset.snd); return; }
  const p = e.target.closest('[data-pat]');
  if (p) {
    // a second click within a moment renames it (the list redraws on the first click, so the browser's own double-click never fires)
    const id = p.dataset.pat, now = performance.now();
    if (lastPatClick.id == id && now - lastPatClick.t < 450) { lastPatClick = {}; B.editPattern(id, $(`#bPats [data-pat="${id}"]`)); return; }
    lastPatClick = {id, t:now}; B.selectPattern(id); return;
  }
  const g = e.target.closest('[data-groove]'); if (g) { const gr = B.GROOVES[+g.dataset.groove]; B.commit(); B.applyGroove(gr); B.reload(); B.win.open('rack'); B.toast(`${gr.name} added as a new pattern · ${gr.bpm} BPM`); }
});
let lastPatClick = {};
// double-click a pattern to rename it (see the click handler); right-click for more
$('#browser').addEventListener('contextmenu', e => { const p = e.target.closest('[data-pat]'); if (!p) return; e.preventDefault(); B.patMenu(p.dataset.pat, e.clientX, e.clientY, p); });
$('#browser').addEventListener('dragstart', e => {
  const s = e.target.closest('[data-snd]'), p = e.target.closest('[data-pat]');
  if (s) e.dataTransfer.setData('text/bb-snd', s.dataset.snd);
  else if (p) e.dataTransfer.setData('text/bb-pat', p.dataset.pat);
  e.dataTransfer.effectAllowed = 'copy';
});
$('#bNewPat').onclick = () => B.newPattern(false);

/* ---------- shared project actions ---------- */
B.addChannel = (type, name) => {
  B.commit(); const c = B.mkCh(type); if (name) c.name = name;
  B.S.channels.push(c); B.S.sel = c.id; B.audio.ensure(); B.audio.sync(); B.audio.audition(c);
  B.dirty('rack', 'mix', 'roll'); B.save(); B.toast(c.name + ' added'); B.recent && B.recent(type);
  if (!B.win.isOpen('rack')) B.win.open('rack');
  return c;
};
B.selectPattern = id => { if (!B.pat(id)) return; B.S.cur = id; browser(); B.dirty('rack', 'roll', 'list'); B.save(); };
B.newPattern = clone => {
  B.commit(); const src = B.curPat();
  const p = B.mkPat(clone ? src.name + ' copy' : 'Pattern ' + (B.S.patterns.length + 1), clone ? src.len : +B.cfg('patLen') || 16);
  if (clone) p.data = JSON.parse(JSON.stringify(src.data));
  B.S.patterns.push(p); B.S.cur = p.id; browser(); B.dirty('rack', 'roll', 'list'); B.save(); B.toast(p.name + ' created');
};

/* ---------- patterns: rename and color, clone, delete ---------- */
let pp = null; // the pattern open in the rename popover
B.editPattern = (id, anchor) => {
  const p = B.pat(id) || B.curPat(); if (!p) return;
  if (pp) closePat(true);
  B.closeMenu();
  const pop = $('#patPop'), inp = $('#patName'), auto = B.PCOL[Math.max(0, B.S.patterns.indexOf(p)) % B.PCOL.length];
  pp = {p, color:p.color || null};
  inp.value = p.name;
  $('#patCols').innerHTML = `<button class="auto${pp.color ? '' : ' on'}" data-pc="" style="--c:${auto}" aria-label="Automatic color" title="Automatic color"></button>` +
    B.PCOLS.map(c => `<button data-pc="${c}" style="--c:${c}" class="${pp.color == c ? 'on' : ''}" aria-label="Color ${c}"></button>`).join('');
  pop.hidden = false;
  const r = anchor && anchor.isConnected && anchor.offsetParent ? anchor.getBoundingClientRect() : {left:innerWidth / 2 - 134, top:innerHeight / 3, bottom:innerHeight / 3};
  const pw = pop.offsetWidth, ph = pop.offsetHeight;
  let y = r.bottom + 6; if (y + ph > innerHeight - 8) y = Math.max(8, r.top - ph - 6);
  pop.style.left = B.clamp(r.left, 8, innerWidth - pw - 8) + 'px'; pop.style.top = y + 'px';
  inp.focus(); inp.select();
};
function closePat(save) {
  if (!pp) return;
  const {p, color} = pp; pp = null; $('#patPop').hidden = true;
  if (!save || !B.pat(p.id)) return;
  const name = $('#patName').value.replace(/\s+/g, ' ').trim().slice(0, 40) || p.name;
  if (name == p.name && (color || null) == (p.color || null)) return;
  B.commit(); const was = p.name; p.name = name;
  if (color) p.color = color; else delete p.color;
  browser(); B.dirty('rack', 'roll', 'list'); B.save();
  B.toast(name != was ? `${was} renamed to ${name}` : `${name} recolored`);
}
$('#patPop').addEventListener('click', e => {
  const c = e.target.closest('[data-pc]');
  if (c && pp) { pp.color = c.dataset.pc || null; $$('#patCols button').forEach(b => b.classList.toggle('on', b == c)); $('#patName').focus(); return; }
  const b = e.target.closest('[data-pp]'); if (b) closePat(b.dataset.pp == 'ok');
});
$('#patPop').addEventListener('keydown', e => { e.stopPropagation(); if (e.key == 'Enter') { e.preventDefault(); closePat(true); } else if (e.key == 'Escape') { e.preventDefault(); closePat(false); } });
document.addEventListener('pointerdown', e => { if (pp && !e.target.closest('#patPop')) closePat(true); }, true);
// where the current pattern shows on screen, to open the popover next to it
const patAnchor = id => [`#bPats [data-pat="${id}"]`, '#patSel', '#listPat'].map(q => $(q)).find(el => el && el.offsetParent && (el.id != 'patSel' || B.win.isOpen('rack')) && (el.id != 'listPat' || B.win.isOpen('list')));
B.renameCurrentPattern = () => B.editPattern(B.S.cur, patAnchor(B.S.cur));
B.patMenu = (id, x, y, anchor) => {
  const p = B.pat(id); if (!p) return;
  const n = B.S.clips.filter(k => k.p == id).length;
  B.menu(x, y, [
    {head:p.name},
    {label:'Rename and color… (F2)', act:() => B.editPattern(id, anchor || patAnchor(id))},
    {label:'Open in channel rack', act:() => { B.selectPattern(id); B.win.open('rack'); }},
    {label:'Clone', act:() => { B.selectPattern(id); B.newPattern(true); }},
    {sep:1},
    {label:B.S.patterns.length > 1 ? `Delete pattern${n ? ` and its ${n} clip${n == 1 ? '' : 's'}` : ''}` : 'Delete pattern (it\'s the only one)', act:() => B.deletePattern(id)}
  ]);
};
B.deletePattern = id => {
  const p = B.pat(id); if (!p) return;
  if (B.S.patterns.length < 2) { B.toast('A project needs at least one pattern'); return; }
  B.commit();
  const i = B.S.patterns.indexOf(p), n = B.S.clips.filter(k => k.p == id).length;
  B.S.patterns.forEach(q => { if (!q.color) q.color = B.pcol(q); }); // the other patterns keep their colors
  B.S.patterns.splice(i, 1);
  B.S.clips = B.S.clips.filter(k => k.p != id);
  if (B.S.cur == id) B.S.cur = (B.S.patterns[i] || B.S.patterns[i - 1]).id;
  B.reload(); browser(); B.audio.sync();
  B.toast(`${p.name} deleted${n ? ` with its ${n} clip${n == 1 ? '' : 's'}` : ''} · Ctrl+Z brings it back`);
};

/* ---------- keyboard ---------- */
document.addEventListener('keydown', e => {
  // sliders and switches aren't typing: Space still plays after moving one
  const typing = e.target.matches && e.target.matches('input:not([type=range]):not([type=checkbox]),textarea,select,[contenteditable]');
  if (e.key == 'Escape') {
    // Escape closes the open menu or dialog first; only a second press clears selections
    const open = !$('#menu').hidden || !!document.querySelector('.ov.on');
    B.closeMenu(); $$('.ov').forEach(o => o.classList.remove('on'));
    if (innerWidth <= 980) { if (B.L.sb) B.side('browser', false); }
    if (open) return;
    B.emit('escape');
  }
  const fk = {F5:'list', F6:'rack', F7:'roll', F8:'voc', F9:'mix'}[e.key];
  if (fk) { e.preventDefault(); B.win.toggle(fk); return; }
  if (e.key == 'F2' && !(e.target.matches && e.target.matches('input,textarea,[contenteditable]'))) { e.preventDefault(); B.renameCurrentPattern(); return; }
  if (typing) return;
  const k = e.key.toLowerCase();
  if ((e.ctrlKey || e.metaKey) && k == 'z') { e.preventDefault(); e.shiftKey ? B.redo() : B.undo(); return; }
  if ((e.ctrlKey || e.metaKey) && k == 'y') { e.preventDefault(); B.redo(); return; }
  if (B.views[B.L.front]?.key?.(e)) return;
  if (e.ctrlKey || e.metaKey || e.altKey) return;
  if (e.code == 'Space') { e.preventDefault(); $('#play').click(); return; }
  if (k == 'l') B.setMode(B.S.mode == 'song' ? 'pattern' : 'song');
});

/* ---------- frame loop: renders, playheads, meters ---------- */
const lv = {};
const lvl = (id, i, v) => { const key = id + i; lv[key] = Math.max(v, (lv[key] || 0) * .86); return B.clamp((20 * Math.log10(lv[key] + 1e-6) + 48) / 48, 0, 1); };
let lastStep = -2, fr = 0;
function frame() {
  requestAnimationFrame(frame);
  for (const id in dirty) if (dirty[id]) { dirty[id] = false; if (B.win.isOpen(id)) B.views[id].render(); }
  const pos = B.audio.posNow(), step = pos < 0 ? -1 : Math.floor(pos);
  if (step != lastStep) {
    lastStep = step;
    const p0 = step < 0 ? (B.S.mode == 'song' ? B.S.start * 16 : 0) : step, sec = p0 * B.stepSec();
    $('#timeV').textContent = B.cfg('time') == 'clock' ? `${Math.floor(sec / 60)}:${(sec % 60).toFixed(1).padStart(4, '0')}` : `${(p0 >> 4) + 1}:${((p0 >> 2) & 3) + 1}:${(p0 & 3) + 1}`;
    B.emit('step', step);
  }
  Object.keys(WINS).forEach(id => { if (B.win.isOpen(id)) B.views[id].ph?.(pos); });
  if (pos >= 0 && B.S.mode == 'song' && B.S.autos.length && fr % 2 == 0) for (const a of B.S.autos) {
    const val = B.audio.autoValue(a, pos); if (val == null) continue;
    $$(a.ch == 'g' ? '.ctl[data-scope="g"][data-k="master"]' : `[data-ch="${a.ch}"] .ctl[data-k="${a.k}"]`).forEach(el => { if (Math.abs(+el.dataset.v - val) > .004) B.setCtl(el, +val.toFixed(3)); });
  }
  fr++;
  if (B.audio.ctx() && (B.cfg('meters') != 'light' || fr % 2 == 0)) {
    const m = B.audio.peaks('master');
    if (m) { $('#mmL').firstChild.style.transform = `scaleX(${1 - lvl('m', 0, m[0])})`; $('#mmR').firstChild.style.transform = `scaleX(${1 - lvl('m', 1, m[1])})`; }
    if (B.win.isOpen('mix')) $$('#strips .mtr').forEach(el => {
      const id = el.dataset.m, p = B.audio.peaks(id); if (!p) return;
      el.children[0].firstChild.style.transform = `scaleY(${1 - lvl(id, 0, p[0])})`;
      el.children[1].firstChild.style.transform = `scaleY(${1 - lvl(id, 1, p[1])})`;
    });
  }
  B.emit('frame');
}

/* ---------- boot ---------- */
B.on('reload', () => { B.audio.sync(); hdr(); browser(); B.dirtyAll(); });
B.on('transport', hdr);
B.on('stopped', () => { lastStep = -2; });
B.on('cfg', k => { if (k == 'time' || k == 'flats' || k == 'octave' || k == '*') lastStep = -2; });
B.boot = () => {
  const hot = window.claude?.hot;
  const start = d => {
    let S = d && d.S ? B.migrate(d.S) : null, Lx = d && d.L;
    if (!S) { try { S = B.migrate(JSON.parse(localStorage.getItem('beatbench.v1'))); } catch (e) {} }
    if (!Lx) { try { Lx = JSON.parse(localStorage.getItem('beatbench.layout')); } catch (e) {} }
    B.S = S || B.demo();
    B.L = Object.assign({wins:{}, sb:innerWidth > 980, sa:innerWidth > 1180, zr:1, zl:1, follow:true, snap:1, snapOn:true, lsnap:16, lsnapOn:true, tool:'draw', ltool:'draw', metro:false, research:'auto', selMix:'master'}, Lx || {});
    $('#metro').classList.toggle('act', !!B.L.metro);
    if (innerWidth <= 980 && B.L.sb && B.L.sa) B.L.sb = false;
    $('#app').classList.toggle('sb', !!B.L.sb); $('#app').classList.toggle('sa', !!B.L.sa);
    const def = defaults();
    Object.keys(WINS).forEach(k => { if (!B.L.wins[k] || !(B.L.wins[k].w > 0)) B.L.wins[k] = def[k]; });
    restack(null); // also repairs the big layer numbers older versions saved
    ['#mmL', '#mmR'].forEach(s => $(s).innerHTML = '<i></i>');
    B.paintCtls(); hdr(); browser();
    prevW = ws.clientWidth; prevH = ws.clientHeight;
    fitWins();
    Object.keys(WINS).forEach(id => { place(id); if (B.L.wins[id].open) B.views[id].render(); });
    pickFront(); updBtns();
    new ResizeObserver(fitWins).observe(ws);
    const wro = new ResizeObserver(es => es.forEach(en => B.dirty(en.target.dataset.win)));
    Object.keys(WINS).forEach(id => wro.observe(winEl(id)));
    hot?.snapshot?.(() => ({S:B.S, L:B.L}));
    B.emit('boot');
    requestAnimationFrame(frame);
    try { if (!localStorage.getItem('beatbench.seen2')) { localStorage.setItem('beatbench.seen2', '1'); $('#helpOv').classList.add('on'); } } catch (e) {}
  };
  if (hot?.ready) hot.ready(start); else start(hot?.data ?? null);
};
})();
