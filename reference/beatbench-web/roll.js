/* Beatbench piano roll: cached grid, notes, snap on/off, draw/slice/select tools, note tools, velocity lane */
(() => {
const B = BB, $ = B.$;
const HI = 96, LO = 24, KW = 64, VH = 84, FREE = .125;
let RH = 16; // note row height: Alt + scroll changes it
const scroll = $('#rollScroll'), grid = $('#grid'), gw = grid.parentElement, keys = $('#keys'), vel = $('#vel'), box = $('#rollBox'), ph = $('#rollPh'), cut = $('#rollCut');
const isBlack = n => [1, 3, 6, 8, 10].includes(((n % 12) + 12) % 12);
const q8 = v => Math.round(v / FREE) * FREE;
const sel = new Set();
let G = {SW:24, W:0, H:0, len:16, vw:1, vh:1, sx:0, sy:0}, lastPair = '', pressed = -1, drag = null, slice = null, lastLen = 2, rph = null;

function size(cv, w, h) {
  const d = devicePixelRatio || 1;
  if (cv.width != Math.round(w * d) || cv.height != Math.round(h * d)) { cv.width = Math.round(w * d); cv.height = Math.round(h * d); cv.style.width = w + 'px'; cv.style.height = h + 'px'; }
  const g = cv.getContext('2d'); g.setTransform(d, 0, 0, d, 0, 0); return g;
}
const rr = (g, x, y, w, h, r) => { g.beginPath(); if (g.roundRect) g.roundRect(x, y, w, h, r); else g.rect(x, y, w, h); g.fill(); };
const snapOn = () => B.L.snapOn !== false;
const snapSize = () => +B.L.snap || 1;
const snapOf = e => (e && e.altKey) || !snapOn() ? FREE : snapSize();
const tool = () => B.L.tool || 'draw';
const ZR = [.35, 16], RHR = [8, 40];
function geom() {
  const p = B.curPat(), vw = Math.max(1, scroll.clientWidth - KW), vh = Math.max(1, scroll.clientHeight), base = Math.max(14, Math.floor((vw - 6) / p.len));
  RH = Math.round(B.clamp(+B.L.rrh || 16, RHR[0], RHR[1]));
  const SW = B.clamp(base * (B.L.zr || 1), 4, 240);
  G = {p, len:p.len, SW, base, W:p.len * SW, H:(HI - LO + 1) * RH, vw, vh, sx:G.sx, sy:G.sy};
  gw.style.width = Math.max(G.W, vw) + 'px'; gw.style.height = Math.max(G.H, vh) + 'px';
  return G;
}
// rows, scale highlights and step lines for the part that's on screen
function drawBg(g, sx, sy, vw, vh) {
  const {SW, W, H, len} = G, sn = snapOn() ? snapSize() : 0, sc = B.S.scale && B.S.scale != 'off';
  const x1 = Math.min(W, sx + vw), y1 = Math.min(H, sy + vh);
  g.fillStyle = '#191c22'; g.fillRect(sx, sy, vw, vh);
  for (let n = HI - Math.max(0, Math.floor(sy / RH)); n >= LO && (HI - n) * RH < y1; n--) {
    const y = (HI - n) * RH, inS = B.inScale(n), root = sc && (((n - B.S.key) % 12) + 12) % 12 == 0;
    g.fillStyle = root ? '#2c3a3d' : sc ? (inS ? '#2a303a' : '#1d2129') : (isBlack(n) ? '#20242c' : '#282d36');
    g.fillRect(sx, y, x1 - sx, RH);
    g.fillStyle = n % 12 == 0 ? '#3a4253' : '#1a1d23'; g.fillRect(sx, y + RH - 1, x1 - sx, 1);
  }
  const s0 = Math.max(0, Math.floor(sx / SW)), s1 = Math.min(len, Math.ceil(x1 / SW));
  if (sn == .5 && SW >= 16) for (let s = s0 + .5; s < s1; s++) { g.fillStyle = '#242830'; g.fillRect(Math.round(s * SW), sy, 1, y1 - sy); }
  if (SW >= 40) for (let s = s0; s < s1; s++) for (let q = 1; q < 4; q++) { g.fillStyle = '#23272f'; g.fillRect(Math.round((s + q / 4) * SW), sy, 1, y1 - sy); }
  for (let s = s0; s <= s1; s++) { g.fillStyle = s % 16 == 0 ? '#5d6679' : s % 4 == 0 ? '#3b4252' : '#2a2f39'; g.fillRect(Math.min(Math.round(s * SW), W - 1), sy, 1, y1 - sy); }
}
function drawKeys() {
  const g = size(keys, KW, G.H), sc = B.selCh(), sl = sc && sc.type == 'sampler' && sc.smp.sl.on ? {root:sc.smp.root, n:sc.smp.sl.pts.length + 1} : null;
  for (let n = HI; n >= LO; n--) {
    const y = (HI - n) * RH, b = isBlack(n), on = n == pressed;
    g.fillStyle = on && !b ? '#8fe6d3' : '#d8dce3'; g.fillRect(0, y, KW, RH);
    if (b) { g.fillStyle = on ? '#4fcfb4' : '#1a1d23'; rr(g, 0, y + 1, KW * .62, RH - 2, 2); }
    g.fillStyle = '#aab0bb'; g.fillRect(0, y + RH - 1, KW, 1);
    if (n % 12 == 0) { g.fillStyle = '#4a5160'; g.font = '600 12px Inter,sans-serif'; g.fillText(B.noteName(n), KW - 26, y + RH - 4); }
    if (sl && n >= sl.root && n < sl.root + sl.n && RH >= 9) { g.fillStyle = b ? '#f2b84b' : '#8a5a12'; g.font = `600 ${Math.min(11, RH - 3)}px Inter,sans-serif`; g.fillText(String(n - sl.root + 1), 4, y + RH - 3); }
  }
}
function draw() {
  if (!B.win.isOpen('roll')) return;
  const {SW, p, vw, vh} = G, g = B.sizeCanvas(grid, vw, vh), ch = B.selCh(), sx = scroll.scrollLeft, sy = scroll.scrollTop;
  G.sx = sx; G.sy = sy;
  g.save(); g.translate(-sx, -sy);
  drawBg(g, sx, sy, vw, vh);
  if (!ch) { g.restore(); sel.clear(); status(); drawVel(); nav.draw(); vbar.draw(); return; }
  pruneSel();
  const s0 = sx / SW, s1 = (sx + vw) / SW, pTop = HI - Math.floor(sy / RH) + 1, pBot = HI - Math.ceil((sy + vh) / RH) - 1;
  const vis = n => n.p >= LO && n.p <= HI && n.p <= pTop && n.p >= pBot && n.s < s1 && n.s + n.l > s0;
  B.S.channels.forEach(o => { if (o.id == ch.id) return; const d = p.data[o.id]; if (d) d.notes.forEach(n => { if (!vis(n)) return; g.fillStyle = 'rgba(255,255,255,.07)'; rr(g, n.s * SW + 1, (HI - n.p) * RH + 1, n.l * SW - 2, RH - 2, 3); }); });
  const c = p.data[ch.id];
  if (c) c.notes.forEach(n => {
    if (!vis(n)) return;
    const x = n.s * SW, y = (HI - n.p) * RH, w = Math.max(3, n.l * SW), s = sel.has(n);
    g.globalAlpha = .55 + .45 * (n.v ?? .8);
    g.fillStyle = s ? B.ac() : ch.color; rr(g, x + 1, y + 1, w - 2, RH - 2, 4); // selected notes turn mint, like selected clips and channels
    g.globalAlpha = 1;
    g.fillStyle = 'rgba(255,255,255,.28)'; g.fillRect(x + 4, y + 2, Math.max(0, w - 8), 1);
    if (w > 12) { g.fillStyle = 'rgba(0,0,0,.35)'; g.fillRect(x + w - 6, y + 4, 2, RH - 8); }
    if (s) { g.strokeStyle = '#e9fffa'; g.lineWidth = 1.5; g.beginPath(); g.roundRect ? g.roundRect(x + 1.5, y + 1.5, w - 3, RH - 3, 4) : g.rect(x + 1.5, y + 1.5, w - 3, RH - 3); g.stroke(); }
    if (w > 36) { g.fillStyle = 'rgba(16,19,26,.85)'; g.font = '600 13px Inter,sans-serif'; g.fillText(B.noteName(n.p), x + 6, y + RH - 3.5); }
    if (n.b) {
      const ey = y + RH / 2 - n.b * RH;
      g.strokeStyle = ch.color; g.globalAlpha = .9; g.lineWidth = 2; g.setLineDash([4, 3]);
      g.beginPath(); g.moveTo(x + 4, y + RH / 2); g.lineTo(x + w - 2, ey); g.stroke(); g.setLineDash([]); g.globalAlpha = 1;
      g.fillStyle = ch.color; g.beginPath(); g.arc(x + w - 2, ey, 3, 0, Math.PI * 2); g.fill();
    }
  });
  g.restore();
  if (ch.type == 'vocal') {
    // vocal tracks have takes, not notes
    g.fillStyle = 'rgba(23,26,32,.82)'; g.fillRect(0, 0, vw, vh);
    g.fillStyle = '#dfe3ea'; g.font = '600 15px Inter,sans-serif'; g.textAlign = 'center';
    g.fillText(`${ch.name} is a vocal track`, vw / 2, vh / 2 - 10);
    g.fillStyle = '#929bad'; g.font = '500 13px Inter,sans-serif';
    g.fillText('Pick an instrument in the Channel list above, or open the vocal studio (F8) for its takes.', vw / 2, vh / 2 + 14);
    g.textAlign = 'left';
  }
  drawVel(); status(); nav.draw(); vbar.draw();
}
function status() { const ch = B.selCh(); $('#rollSub').textContent = `${ch ? ch.name : 'No channel'} · ${G.p ? G.p.name : ''}${sel.size ? ` · ${sel.size} selected` : ''}`; }
const PMID = VH / 2, PSPAN = VH / 2 - 8;
function drawVel() {
  const {SW, W, p, vw} = G, g = B.sizeCanvas(vel, vw, VH), ch = B.selCh(), sx = G.sx;
  g.fillStyle = '#1b1f26'; g.fillRect(0, 0, vw, VH);
  g.save(); g.translate(-sx, 0);
  try { drawVelIn(g, SW, W, p, ch, sx, vw); } finally { g.restore(); }
}
function drawVelIn(g, SW, W, p, ch, sx, vw) {
  for (let s = Math.max(0, Math.floor(sx / SW / 4) * 4); s <= G.len && s * SW <= sx + vw; s += 4) { g.fillStyle = s % 16 == 0 ? '#3b4252' : '#262b34'; g.fillRect(Math.min(Math.round(s * SW), W - 1), 0, 1, VH); }
  const c = ch && p.data[ch.id]; if (!c) return;
  if (B.L.lane == 'pitch') {
    g.fillStyle = '#323846'; g.fillRect(sx, PMID, vw, 1);
    g.font = '500 13px Inter,sans-serif';
    c.notes.forEach(n => {
      const x = n.s * SW + 3, b = n.b || 0, y = PMID - b / 12 * PSPAN, s = sel.has(n);
      g.fillStyle = s ? B.ac() : ch.color; g.globalAlpha = b ? .9 : .45;
      g.fillRect(x, Math.min(y, PMID), 2, Math.abs(PMID - y) || 1);
      g.beginPath(); g.arc(x + 1, y, 4, 0, Math.PI * 2); g.fill(); g.globalAlpha = 1;
      if (b && n.l * SW > 30) { g.fillStyle = '#c9ced8'; g.fillText((b > 0 ? '+' : '') + (+b.toFixed(1)), x + 8, B.clamp(y + 4, 12, VH - 3)); }
    });
    return;
  }
  c.notes.forEach(n => {
    const x = n.s * SW + 3, y = VH - 6 - (n.v ?? .8) * (VH - 14), s = sel.has(n);
    g.fillStyle = s ? B.ac() : ch.color; g.globalAlpha = s ? 1 : .85;
    g.fillRect(x, y, 2, VH - 6 - y + 2);
    g.beginPath(); g.arc(x + 1, y, 4, 0, Math.PI * 2); g.fill(); g.globalAlpha = 1;
  });
}
function render() {
  const S = B.S, ch = B.selCh(), p = B.curPat();
  $('#rollCh').innerHTML = S.channels.map(c => `<option value="${c.id}"${ch && c.id == ch.id ? ' selected' : ''}>${B.esc(c.name)}${c.type == 'vocal' ? ' (vocal)' : ''}</option>`).join('');
  $('#rollKey').innerHTML = B.NN.map((n, i) => `<option value="${i}"${i == S.key ? ' selected' : ''}>${n}</option>`).join('');
  $('#rollScale').innerHTML = `<option value="off">No scale</option>` + Object.keys(B.SCALES).map(s => `<option value="${s}"${s == S.scale ? ' selected' : ''}>${s[0].toUpperCase() + s.slice(1)}</option>`).join('');
  $('#rollKey').disabled = S.scale == 'off';
  $('#rollSnap').value = String(snapSize());
  $('#rollSnapOn').classList.toggle('act', snapOn());
  $('#rollSnap').disabled = !snapOn();
  document.querySelectorAll('#rollTool button').forEach(b => b.classList.toggle('on', b.dataset.tool == tool()));
  document.querySelector('.vlab').style.width = KW + 'px';
  $('#laneVel').classList.toggle('on', B.L.lane != 'pitch'); $('#lanePitch').classList.toggle('on', B.L.lane == 'pitch');
  geom(); drawKeys();
  const pair = (ch && ch.id) + p.id;
  if (pair != lastPair) {
    lastPair = pair; sel.clear();
    const c = ch && p.data[ch.id], root = B.rootOf(ch), ps = c && c.notes.length ? c.notes.map(n => n.p) : [root == 60 ? 72 : root + 6];
    const mid = (Math.min(...ps) + Math.max(...ps)) / 2;
    scroll.scrollTop = Math.max(0, (HI - mid) * RH - G.vh / 2);
  }
  draw();
}
function phFn(pos) {
  const l = pos < 0 ? -1 : B.localStep(Math.floor(pos));
  if (l < 0) { ph.style.display = 'none'; if (navPh >= 0) { navPh = -1; nav.draw(); } return; }
  const x = (l + pos % 1) * G.SW;
  ph.style.display = 'block'; ph.style.transform = `translateX(${x}px)`;
  if (B.L.follow && !drag && !rph && !B.navRecent()) { const v0 = scroll.scrollLeft, vw = G.vw; if (x < v0 || x > v0 + vw - 30) setScroll(Math.max(0, x - 30), null); }
  const np = l + pos % 1;
  if (Math.abs(np - navPh) * navK >= 1) { navPh = np; nav.draw(); }
}
let navPh = -1, navK = 1;

/* hit testing */
const xy = (e, el) => { const r = el.getBoundingClientRect(); return [e.clientX - r.left, e.clientY - r.top]; };
const gxy = e => { const r = gw.getBoundingClientRect(); return [e.clientX - r.left, e.clientY - r.top]; };
const notesOf = () => { const ch = B.selCh(); return ch ? B.cell(G.p, ch.id).notes : null; };
function pruneSel() { if (!sel.size) return; const ch = B.selCh(), c = ch && G.p && G.p.data[ch.id], live = new Set(c ? c.notes : []); for (const n of sel) if (!live.has(n)) sel.delete(n); }
const SW = () => G.SW;
const noteAt = (x, y) => { const ns = notesOf(); if (!ns) return null; const p = HI - Math.floor(y / RH); for (let i = ns.length - 1; i >= 0; i--) { const n = ns[i]; if (n.p == p && x >= n.s * SW() && x < (n.s + n.l) * SW()) return n; } return null; };
const showCut = s => { if (s == null) { cut.style.display = 'none'; return; } cut.style.display = 'block'; cut.style.transform = `translateX(${s * SW()}px)`; };
const cutPos = (e, x) => { const sn = snapOf(e); return B.clamp(Math.round(x / SW() / sn) * sn, 0, G.len); };

/* the playhead can be dragged while this pattern plays: playback waits where it's held and plays on from where it's let go.
   In Song mode it moves within the clip that's playing, so the song stays on this pattern. */
const phLocal = () => { const p = B.audio.posNow(); if (p < 0) return null; const l = B.localStep(Math.floor(p)); return l < 0 ? null : l + p % 1; };
// a moving line is hard to hit: near its cap at the top of the view a press a little behind it still catches it (as far as it
// travels in about a third of a second); elsewhere only a little, so drawing notes while the pattern plays isn't disturbed
const phNear = (e, x, y) => {
  if (e.ctrlKey || e.metaKey || e.shiftKey) return false;
  const l = phLocal(); if (l == null) return false;
  const lx = l * SW(), lag = B.audio.held() ? 0 : Math.min(160, SW() / B.stepSec() * .3);
  return y - scroll.scrollTop < 22 ? x >= lx - lag - 8 && x <= lx + 8 : x >= lx - Math.min(16, lag) - 5 && x <= lx + 5;
};
function phMove(e, x) {
  if (!rph.moved && Math.abs(x - rph.x0) < 3) return;
  if (!rph.moved && B.recording && B.recording()) { B.toast('Stop recording before moving the playhead'); rph = null; return; }
  rph.moved = true;
  const sn = snapOf(e), l = B.clamp(Math.round(x / SW() / sn) * sn, 0, G.len - .001);
  const s = B.S.mode == 'song' ? B.clamp(rph.base + l - rph.l0, rph.a, rph.b - .001) : l;
  rph.s = s; B.audio.hold(s); ph.classList.add('drag');
  B.hint(`<b>Playhead</b> step ${+(B.localStep(Math.floor(s)) + 1)} of ${G.len} · let go to play from here${snapOn() ? ' · hold Alt to ignore the snap' : ''}`, true);
}
function phEnd() {
  const r = rph; rph = null; phEdge.stop(); ph.classList.remove('drag');
  if (!r || !r.moved) return;
  if (B.audio.isPlaying() && B.audio.held()) B.audio.seek(r.s);
  B.hintDefault();
}
grid.addEventListener('pointerdown', e => {
  if (e.button == 0) {
    const [x, y] = gxy(e);
    if (phNear(e, x, y)) {
      // where the song is now, and the stretch of the clip being played (Song mode)
      const base = B.audio.posNow(), p = B.curPat(), k = B.S.mode == 'song' ? B.S.clips.find(k => k.p == p.id && base >= k.s && base < k.s + B.clipLen(k)) : null;
      grid.setPointerCapture(e.pointerId);
      rph = {x0:x, moved:false, base, l0:phLocal(), a:k ? k.s : 0, b:k ? k.s + B.clipLen(k) : p.len, s:null};
      return;
    }
  }
  const ch = B.selCh(); if (!ch) return;
  if (ch.type == 'vocal') { if (e.button == 0) B.openVocal(ch.id); return; }
  const [x, y] = gxy(e), ns = notesOf(), hit = noteAt(x, y), mod = e.ctrlKey || e.metaKey;
  grid.setPointerCapture(e.pointerId);
  if (e.button == 2) { B.commit(); if (hit) { ns.splice(ns.indexOf(hit), 1); sel.delete(hit); } drag = {erase:1}; draw(); return; }
  if (e.button != 0) return;
  if (tool() == 'slice' && !mod) { slice = {s:cutPos(e, x), y0:y, y1:y}; showCut(slice.s); return; }
  // box select: Ctrl-drag from anywhere, or drag on empty space with the Select tool or Shift; Ctrl-click a note adds or removes it
  if (mod || (!hit && (e.shiftKey || tool() == 'select'))) { drag = {box:1, x0:x, y0:y, add:e.shiftKey, prev:new Set(sel), hit, mod, moved:false}; return; }
  B.commit();
  let prime = hit, orig = null;
  if (hit && e.shiftKey) {
    // Shift-drag a note: the originals stay put and a copy of the selection follows the mouse
    if (!sel.has(hit)) { sel.clear(); sel.add(hit); }
    orig = [...sel];
    const copies = orig.map(n => { const c = {...n}; ns.push(c); if (n == hit) prime = c; return c; });
    sel.clear(); copies.forEach(c => sel.add(c));
  } else if (!hit) {
    sel.clear();
    const sn = snapOf(e), s = q8(Math.floor(x / SW() / sn) * sn), p = HI - Math.floor(y / RH);
    if (s < 0 || s >= G.len || p < LO || p > HI) { drag = null; return; }
    prime = {p, s, l:Math.min(lastLen, G.len - s), v:.8}; ns.push(prime);
  }
  if (!sel.has(prime)) { sel.clear(); sel.add(prime); }
  const group = [...sel].map(n => ({n, s:n.s, p:n.p, l:n.l}));
  const edge = hit && !orig && x > (hit.s + hit.l) * SW() - Math.min(8, hit.l * SW() / 3);
  drag = {mode:edge ? 'len' : 'move', prime, group, x0:x, y0:y, lastP:prime.p, orig};
  if (orig) B.hint(`<b>Copying ${group.length} note${group.length == 1 ? '' : 's'}</b> · drop the copy where you want it`, true);
  else if (group.length > 1 && !edge) B.hint(`<b>Moving ${group.length} notes</b> · hold Alt to ignore snap`, true);
  if (B.cfg('audition')) B.audio.audition(ch, prime.p);
  draw();
});
function onMove(e) {
  if (rph) { phEdge.update(e); phMove(e, gxy(e)[0]); return; }
  if (drag || slice) edge.update(e);
  const [x, y] = gxy(e);
  if (slice) { slice.s = cutPos(e, x); slice.y1 = y; showCut(slice.s); return; }
  if (!drag) {
    if (phNear(e, x, y)) { grid.style.cursor = 'ew-resize'; showCut(null); return; }
    if (tool() == 'slice') { showCut(cutPos(e, x)); grid.style.cursor = 'col-resize'; return; }
    const h = noteAt(x, y); grid.style.cursor = h ? (x > (h.s + h.l) * SW() - Math.min(8, h.l * SW() / 3) ? 'ew-resize' : 'grab') : (tool() == 'select' ? 'default' : 'crosshair'); return;
  }
  if (drag.erase) { const h = noteAt(x, y); if (h) { const ns = notesOf(); ns.splice(ns.indexOf(h), 1); sel.delete(h); draw(); } return; }
  if (drag.box) {
    if (!drag.moved && Math.hypot(x - drag.x0, y - drag.y0) < 4) return;
    drag.moved = true;
    const x0 = Math.min(drag.x0, x), y0 = Math.min(drag.y0, y), w = Math.abs(x - drag.x0), h = Math.abs(y - drag.y0);
    Object.assign(box.style, {display:'block', left:x0 + 'px', top:y0 + 'px', width:w + 'px', height:h + 'px'});
    const s0 = x0 / SW(), s1 = (x0 + w) / SW(), p0 = HI - Math.floor((y0 + h) / RH), p1 = HI - Math.floor(y0 / RH);
    sel.clear(); if (drag.add) drag.prev.forEach(n => sel.add(n));
    notesOf().forEach(n => { if (n.s < s1 && n.s + n.l > s0 && n.p >= p0 && n.p <= p1) sel.add(n); });
    draw(); return;
  }
  const sn = snapOf(e);
  if (drag.mode == 'len') {
    const dl = Math.round((x - drag.x0) / SW() / sn) * sn, minL = Math.max(FREE, Math.min(sn, 1));
    drag.group.forEach(o => { o.n.l = q8(B.clamp(o.l + dl, minL, G.len - o.s)); });
    lastLen = drag.prime.l;
    B.hint(`<b>Length</b> ${+(drag.prime.l).toFixed(3)} steps`, true);
  } else {
    let ds = Math.round((x - drag.x0) / SW() / sn) * sn, dp = -Math.round((y - drag.y0) / RH);
    const minS = Math.min(...drag.group.map(o => o.s)), maxE = Math.max(...drag.group.map(o => o.s + o.l));
    const minP = Math.min(...drag.group.map(o => o.p)), maxP = Math.max(...drag.group.map(o => o.p));
    ds = B.clamp(ds, -minS, G.len - maxE); dp = B.clamp(dp, LO - minP, HI - maxP);
    drag.group.forEach(o => { o.n.s = q8(o.s + ds); o.n.p = o.p + dp; });
    if (drag.prime.p != drag.lastP) { drag.lastP = drag.prime.p; if (B.cfg('audition')) B.audio.audition(B.selCh(), drag.prime.p); }
  }
  draw();
}
grid.addEventListener('pointermove', onMove);
function doSlice() {
  const sl = slice; slice = null; if (tool() != 'slice') showCut(null);
  const ns = notesOf(); if (!ns) return;
  const p0 = HI - Math.floor(Math.max(sl.y0, sl.y1) / RH), p1 = HI - Math.floor(Math.min(sl.y0, sl.y1) / RH);
  const hits = ns.filter(n => n.p >= p0 && n.p <= p1 && sl.s > n.s + FREE / 2 && sl.s < n.s + n.l - FREE / 2);
  if (!hits.length) return;
  B.commit();
  hits.forEach(n => { const end = n.s + n.l; n.l = q8(sl.s - n.s); ns.push({p:n.p, s:q8(sl.s), l:q8(end - sl.s), v:n.v}); });
  B.toast(hits.length == 1 ? 'Note cut in two' : `${hits.length} notes cut`);
  draw(); B.dirty('rack', 'list'); B.save();
}
const endDrag = () => {
  if (rph) { phEnd(); return; }
  edge.stop();
  if (slice) { doSlice(); return; }
  if (!drag) return; const was = drag; drag = null; box.style.display = 'none';
  if (was.box) {
    if (!was.moved) {
      if (was.mod && was.hit) { sel.clear(); was.prev.forEach(n => sel.add(n)); sel.has(was.hit) ? sel.delete(was.hit) : sel.add(was.hit); }
      else if (!was.add) sel.clear();
    }
    draw(); return;
  }
  if (was.orig) {
    const g0 = was.group.find(o => o.n == was.prime);
    // a Shift-click without moving makes no copy
    if (g0 && was.prime.s == g0.s && was.prime.p == g0.p) { const ns = notesOf(); was.group.forEach(o => { const i = ns.indexOf(o.n); if (i >= 0) ns.splice(i, 1); }); sel.clear(); was.orig.forEach(n => sel.add(n)); draw(); B.hintDefault(); return; }
  }
  if (!was.erase) draw();
  B.save(); B.dirty('rack', 'list'); B.hintDefault();
};
grid.addEventListener('pointerup', endDrag);
grid.addEventListener('pointercancel', endDrag);
grid.addEventListener('pointerleave', () => { if (!slice) showCut(null); });
/* velocity lane */
let vdrag = null;
const setVelAt = (x, y, e) => {
  const ns = notesOf(); if (!ns) return;
  const near = ns.filter(n => Math.abs(n.s * SW() + 4 - x) < Math.max(6, SW() / 2));
  const targets = near.some(n => sel.has(n)) ? [...sel] : near;
  if (!targets.length) return;
  if (B.L.lane == 'pitch') {
    const raw = B.clamp((PMID - y) / PSPAN * 12, -12, 12), b = e && e.shiftKey ? Math.round(raw * 10) / 10 : Math.round(raw);
    targets.forEach(n => { if (b) n.b = b; else delete n.b; });
    B.hint(`<b>Pitch bend</b> ${b > 0 ? '+' : ''}${b} semitones over the note`, true);
  } else {
    const v = B.clamp((VH - 6 - y) / (VH - 14), .05, 1);
    targets.forEach(n => n.v = Math.round(v * 100) / 100);
    B.hint(`<b>Velocity</b> ${Math.round(v * 100)}%`, true);
  }
  draw();
};
const vxy = e => { const [x, y] = xy(e, vel); return [x + scroll.scrollLeft, y]; };
vel.addEventListener('pointerdown', e => { if (!B.selCh() || B.selCh().type == 'vocal' || e.button != 0) return; vel.setPointerCapture(e.pointerId); B.commit(); vdrag = 1; const [x, y] = vxy(e); setVelAt(x, y, e); });
vel.addEventListener('pointermove', e => { if (vdrag) { const [x, y] = vxy(e); setVelAt(x, y, e); } });
vel.addEventListener('pointerup', () => { if (vdrag) { vdrag = null; B.save(); B.hintDefault(); } });

/* keys */
keys.addEventListener('pointerdown', e => { const [, y] = xy(e, keys); pressed = HI - Math.floor(y / RH); B.audio.audition(B.selCh(), pressed); drawKeys(); keys.setPointerCapture(e.pointerId); });
keys.addEventListener('pointermove', e => { if (pressed < 0) return; const [, y] = xy(e, keys), p = HI - Math.floor(y / RH); if (p != pressed) { pressed = p; B.audio.audition(B.selCh(), p); drawKeys(); } });
keys.addEventListener('pointerup', () => { pressed = -1; drawKeys(); });

/* navigation: the piano roll scrolls itself so grid, keys and velocity lane move together in the same frame */
function setScroll(x, y) {
  if (x != null) scroll.scrollLeft = Math.max(0, x);
  if (y != null) scroll.scrollTop = Math.max(0, y);
  if (scroll.scrollLeft != G.sx || scroll.scrollTop != G.sy) draw();
}
const sc = B.scroller((dx, dy) => setScroll(scroll.scrollLeft + dx, scroll.scrollTop + dy));
let rq = 0;
scroll.addEventListener('scroll', () => { if (!rq && (scroll.scrollLeft != G.sx || scroll.scrollTop != G.sy)) rq = requestAnimationFrame(() => { rq = 0; draw(); }); });
// zoom around the mouse: the step under it stays under it
function zoomX(f, cx, step) {
  const r = grid.getBoundingClientRect(), vx = step != null ? B.clamp(step * G.SW - scroll.scrollLeft, 0, G.vw) : cx == null ? G.vw / 2 : B.clamp(cx - r.left, 0, G.vw);
  const at = (scroll.scrollLeft + vx) / G.SW;
  B.L.zr = B.clamp((B.L.zr || 1) * f, Math.max(ZR[0], 4 / G.base), Math.min(ZR[1], 240 / G.base)); geom();
  setScroll(at * G.SW - vx, null); draw(); B.saveL(); B.touchNav();
}
function zoomY(f, cy) {
  const r = grid.getBoundingClientRect(), vy = cy == null ? G.vh / 2 : B.clamp(cy - r.top, 0, G.vh);
  const row = (scroll.scrollTop + vy) / RH;
  B.L.rrh = B.clamp((+B.L.rrh || RH) * f, RHR[0], RHR[1]); geom(); drawKeys();
  setScroll(null, row * RH - vy); draw(); B.saveL(); B.touchNav();
  B.hint(`<b>Note height</b> ${RH} px`, true); clearTimeout(zoomY.t); zoomY.t = setTimeout(B.hintDefault, 900);
}
// show all the notes of this channel: their pitch range fills the height, and across either the whole pattern or just the notes
function fit() {
  const ch = B.selCh(), c = ch && G.p.data[ch.id], ns = c ? c.notes.filter(n => n.p >= LO && n.p <= HI) : [];
  if (!ns.length) {
    B.L.zr = 1; B.L.rrh = 16; geom(); drawKeys();
    const root = B.rootOf(ch);
    setScroll(0, (HI - (root == 60 ? 72 : root + 6)) * RH - G.vh / 2); draw(); B.saveL();
    B.toast('No notes yet · showing the middle of the keyboard'); return;
  }
  const s0 = Math.min(...ns.map(n => n.s)), s1 = Math.max(...ns.map(n => n.s + n.l)), p0 = Math.min(...ns.map(n => n.p)), p1 = Math.max(...ns.map(n => n.p));
  const whole = s1 - s0 > G.len * .6, span = whole ? G.len : Math.min(G.len, s1 - s0 + 2);
  B.L.zr = B.clamp(G.vw / span / G.base, ZR[0], ZR[1]);
  B.L.rrh = B.clamp((G.vh - 6) / (p1 - p0 + 5), RHR[0], RHR[1]);
  geom(); drawKeys();
  setScroll(whole ? 0 : Math.max(0, s0 - 1) * G.SW, Math.max(0, ((HI - p1) + (HI - p0 + 1)) / 2 * RH - G.vh / 2)); draw(); B.saveL(); B.touchNav();
  B.toast(`Showing ${ns.length} note${ns.length == 1 ? '' : 's'}`);
}
const wheel = (e, onlyX) => {
  e.preventDefault(); pan.stop();
  if (e.ctrlKey || e.metaKey) { if (e.shiftKey && !onlyX) zoomY(B.wheelZoom(e), e.clientY); else zoomX(B.wheelZoom(e), e.clientX); return; }
  if (e.altKey && !onlyX) { zoomY(B.wheelZoom(e), e.clientY); return; }
  let [dx, dy] = B.wheelPx(e, G.vh);
  if ((e.shiftKey || onlyX) && !dx) { dx = dy; dy = 0; }
  sc.by(dx, onlyX ? 0 : dy, B.isNotch(e));
};
scroll.addEventListener('wheel', e => wheel(e, false), {passive:false});
$('#velScroll').addEventListener('wheel', e => wheel(e, true), {passive:false});
const byPan = (dx, dy) => setScroll(scroll.scrollLeft + dx, scroll.scrollTop + dy);
const pan = B.pan(scroll, byPan, {before:() => sc.stop()});
B.pan($('#velScroll'), dx => byPan(dx, 0), {before:() => sc.stop()});
// dragging notes, boxes or a slice near an edge scrolls that way
const edge = B.edgeScroll(() => grid.getBoundingClientRect(),
  (dx, dy) => { const ox = scroll.scrollLeft, oy = scroll.scrollTop; setScroll(ox + dx, oy + dy); return scroll.scrollLeft != ox || scroll.scrollTop != oy; },
  e => onMove(e));
const phEdge = B.edgeScroll(() => grid.getBoundingClientRect(),
  dx => { const ox = scroll.scrollLeft; setScroll(ox + dx, null); return scroll.scrollLeft != ox; },
  e => onMove(e));
addEventListener('blur', () => { if (rph) phEnd(); });
const nav = B.navStrip($('#rollNav'), {
  total:() => ({w:G.len, h:Math.max(G.H, G.vh) / RH}),
  view:() => ({x:scroll.scrollLeft / G.SW, y:scroll.scrollTop / RH, w:G.vw / G.SW, h:G.vh / RH}),
  paint(g, kx, ky, W, H) {
    navK = kx;
    for (let n = HI; n >= LO; n--) if (n % 12 == 0) { g.fillStyle = '#232830'; g.fillRect(0, Math.round((HI - n + 1) * ky), W, 1); }
    for (let s = 0; s <= G.len; s += 16) { g.fillStyle = '#2f3540'; g.fillRect(Math.round(s * kx), 0, 1, H); }
    const ch = B.selCh(), p = G.p; if (!ch || !p) return;
    B.S.channels.forEach(o => { if (o.id == ch.id) return; const d = p.data[o.id]; if (d) { g.fillStyle = 'rgba(255,255,255,.16)'; d.notes.forEach(n => g.fillRect(n.s * kx, (HI - n.p) * ky, Math.max(1, n.l * kx - .5), Math.max(1, ky))); } });
    const c = p.data[ch.id];
    if (c) c.notes.forEach(n => { g.fillStyle = sel.has(n) ? B.ac() : ch.color; g.fillRect(n.s * kx, (HI - n.p) * ky, Math.max(1.5, n.l * kx - .5), Math.max(1.5, ky)); });
    if (navPh >= 0) { g.fillStyle = '#fff'; g.fillRect(Math.round(navPh * kx), 0, 1.5, H); }
  },
  scrollTo:(x, y) => setScroll(x == null ? null : x * G.SW, y == null ? null : y * RH),
  zoomRange:(s0, s1) => { B.L.zr = B.clamp(G.vw / Math.max(.5, s1 - s0) / G.base, ZR[0], ZR[1]); geom(); setScroll(s0 * G.SW, null); draw(); B.saveL(); },
  zoomAt:(f, step) => zoomX(f, null, step),
  fit
});
const vbar = B.vbar($('#rollVbar'), {
  total:() => ({h:Math.max(G.H, G.vh)}),
  view:() => ({y:scroll.scrollTop, h:G.vh}),
  scrollTo:(x, y, smooth) => smooth ? sc.by(0, y - scroll.scrollTop, true) : setScroll(null, y)
});

/* editing commands */
const changed = () => { draw(); B.dirty('rack', 'list'); B.save(); };
const plural = (n, w) => `${n} ${w}${n == 1 ? '' : 's'}`;
function selectAll() { const ns = notesOf(); if (!ns) return; sel.clear(); ns.forEach(n => sel.add(n)); draw(); }
function deselect() { if (!sel.size) return false; sel.clear(); draw(); return true; }
const jump = span => snapOn() ? B.musSpan(span, snapSize()) : Math.max(FREE, span);
function copyNotes(cut) {
  const ns = notesOf(), ch = B.selCh(); if (!ns) return;
  const a = sel.size ? [...sel] : cut ? [] : ns.slice();
  if (!a.length) { B.toast(cut ? 'Select notes to cut first (Ctrl-drag around them)' : 'No notes to copy'); return; }
  const s0 = Math.min(...a.map(n => n.s)), e0 = Math.max(...a.map(n => n.s + n.l));
  B.CB.notes = {notes:a.map(n => ({...n})), ch:ch.id, pat:G.p.id, span:jump(e0 - s0), n:0};
  if (cut) { B.commit(); a.forEach(n => ns.splice(ns.indexOf(n), 1)); sel.clear(); changed(); }
  B.toast(`${cut ? 'Cut' : 'Copied'} ${plural(a.length, 'note')} · Ctrl+V pastes`);
}
// pastes where the notes came from; pasting again over the originals tiles them forward
function pasteNotes() {
  const cb = B.CB.notes, ns = notesOf(); if (!ns) return;
  if (!cb || !cb.notes.length) { B.toast('Nothing to paste · copy notes with Ctrl+C first'); return; }
  const same = cb.ch == B.selCh().id && cb.pat == G.p.id && cb.notes.every(c => ns.some(n => n.p == c.p && Math.abs(n.s - c.s) < 1e-6 && Math.abs(n.l - c.l) < 1e-6));
  const off = same ? cb.span * (cb.n + 1) : 0, fit = cb.notes.filter(c => c.s + off < G.len - FREE / 2);
  if (!fit.length) { B.toast('No room left in this pattern · make it longer, or paste into another pattern or channel'); return; }
  if (same) cb.n++;
  B.commit(); sel.clear();
  fit.forEach(c => { const s = q8(c.s + off), n = {...c, s, l:q8(Math.min(c.l, G.len - s))}; ns.push(n); sel.add(n); });
  changed();
  B.toast(`Pasted ${plural(fit.length, 'note')}${fit.length < cb.notes.length ? ` · ${cb.notes.length - fit.length} didn't fit` : ''}`);
}
function dupNotes() {
  const ns = notesOf(); if (!ns || !sel.size) return B.toast('Select notes to duplicate first');
  const a = [...sel], s0 = Math.min(...a.map(n => n.s)), off = jump(Math.max(...a.map(n => n.s + n.l)) - s0), fit = a.filter(n => n.s + off + n.l <= G.len + 1e-6);
  if (!fit.length) return B.toast('No room after the selection · make the pattern longer');
  B.commit(); sel.clear();
  fit.forEach(n => { const c = {...n, s:q8(n.s + off)}; ns.push(c); sel.add(c); });
  changed();
}
function deleteNotes() { const ns = notesOf(); if (!ns || !sel.size) return; B.commit(); for (const n of sel) ns.splice(ns.indexOf(n), 1); const k = sel.size; sel.clear(); changed(); B.toast(`Deleted ${plural(k, 'note')} · Ctrl+Z brings them back`); }
function quantize() {
  const ns = notesOf(); if (!ns) return; const t = sel.size ? [...sel] : ns.slice(); if (!t.length) return;
  const sz = snapSize(); B.commit(); t.forEach(n => { n.s = q8(B.clamp(Math.round(n.s / sz) * sz, 0, G.len - Math.min(n.l, G.len))); }); changed();
  B.toast(`Quantized ${sel.size ? plural(t.length, 'selected note') : 'all notes'} to the grid`);
}

/* note tools */
function noteTools() {
  const ns = notesOf(); if (!ns) return []; pruneSel();
  const tg = () => sel.size ? [...sel] : ns.slice(), sz = snapSize(), len = G.len;
  const apply = (fn, msg) => { const t = tg(); if (!t.length) return B.toast('No notes to change'); B.commit(); fn(t); draw(); B.dirty('rack', 'list'); B.save(); B.toast(msg); };
  const label = sel.size ? `${sel.size} selected note${sel.size == 1 ? '' : 's'}` : 'All notes in this pattern';
  return [
    {head:label + ` · grid ${$('#rollSnap').selectedOptions[0].textContent}`},
    {label:'Quantize starts (Ctrl+Q)', act:() => apply(t => t.forEach(n => { n.s = q8(B.clamp(Math.round(n.s / sz) * sz, 0, len - Math.min(n.l, len))); }), 'Starts quantized')},
    {label:'Quantize starts and lengths', act:() => apply(t => t.forEach(n => { n.s = q8(B.clamp(Math.round(n.s / sz) * sz, 0, len - sz)); n.l = q8(B.clamp(Math.round(n.l / sz) * sz || sz, sz, len - n.s)); }), 'Quantized')},
    {label:'Humanize timing and velocity', act:() => apply(t => t.forEach(n => { n.v = B.clamp(Math.round((n.v ?? .8) * (.82 + Math.random() * .3) * 100) / 100, .1, 1); n.s = q8(B.clamp(n.s + (Math.random() - .5) * .3, 0, len - n.l)); }), 'Humanized')},
    {label:'Legato (stretch to the next note)', act:() => apply(t => { const starts = [...new Set(ns.map(n => n.s))].sort((a, b) => a - b); t.forEach(n => { const nx = starts.find(s => s > n.s + FREE / 2); n.l = q8((nx ?? len) - n.s); }); }, 'Legato')},
    {label:`Chop into ${$('#rollSnap').selectedOptions[0].textContent} pieces`, act:() => apply(t => { const add = []; t.forEach(n => { if (n.l <= sz + FREE / 2) return; const end = n.s + n.l; n.l = sz; for (let s = n.s + sz; s < end - FREE / 2; s += sz) add.push({p:n.p, s:q8(s), l:q8(Math.min(sz, end - s)), v:n.v}); }); ns.push(...add); }, 'Chopped')},
    {label:'Strum chords', act:() => apply(t => { const by = {}; t.forEach(n => (by[n.s] = by[n.s] || []).push(n)); Object.values(by).forEach(g => g.sort((a, b) => a.p - b.p).forEach((n, i) => { const d = i * .25; if (n.l > d + FREE) { n.s = q8(n.s + d); n.l = q8(n.l - d); } })); }, 'Strummed')},
    {label:'Octave up', act:() => apply(t => { if (t.every(n => n.p + 12 <= HI)) t.forEach(n => n.p += 12); }, 'Up an octave')},
    {label:'Octave down', act:() => apply(t => { if (t.every(n => n.p - 12 >= LO)) t.forEach(n => n.p -= 12); }, 'Down an octave')},
    {sep:1},
    {label:'Select all (Ctrl+A)', act:selectAll},
    {label:'Deselect (Ctrl+D)', act:deselect},
    {label:'Copy (Ctrl+C)', act:() => copyNotes(false)},
    {label:'Cut (Ctrl+X)', act:() => copyNotes(true)},
    {label:'Paste (Ctrl+V)', act:pasteNotes},
    {label:'Duplicate after itself (Ctrl+B)', act:dupNotes},
    {sep:1},
    {label:'Import MIDI notes into this channel…', act:() => B.pickMidi && B.pickMidi({mode:'channel'})},
    {sep:1},
    {label:'Delete all notes of this channel', act:() => { if (!ns.length) return; B.commit(); ns.length = 0; sel.clear(); draw(); B.dirty('rack', 'list'); B.save(); B.toast('Notes cleared · Ctrl+Z brings them back'); }}
  ];
}

/* toolbar */
const w = $('#w-roll');
const setTool = t => { B.L.tool = t; showCut(null); render(); B.saveL(); };
w.addEventListener('change', e => {
  const t = e.target;
  if (t.id == 'rollCh') { B.S.sel = t.value; B.dirty('rack'); render(); B.save(); }
  if (t.id == 'rollSnap') { B.L.snap = +t.value; lastLen = Math.max(lastLen, Math.min(+t.value, 4)); draw(); B.saveL(); }
  if (t.id == 'rollKey' || t.id == 'rollScale') { B.commit(); B.S.key = +$('#rollKey').value; B.S.scale = $('#rollScale').value; render(); B.save(); }
});
w.addEventListener('click', e => {
  const tb = e.target.closest('[data-tool]'); if (tb) { setTool(tb.dataset.tool); return; }
  if (e.target.closest('#laneVel, #lanePitch')) { B.L.lane = e.target.closest('#lanePitch') ? 'pitch' : 'vel'; $('#laneVel').classList.toggle('on', B.L.lane != 'pitch'); $('#lanePitch').classList.toggle('on', B.L.lane == 'pitch'); drawVel(); B.saveL(); return; }
  if (e.target.closest('#rollSnapOn')) { B.L.snapOn = !snapOn(); render(); B.saveL(); B.toast(snapOn() ? 'Snap on' : 'Snap off: notes place freely'); return; }
  if (e.target.closest('#rollFx')) { const r = $('#rollFx').getBoundingClientRect(); B.menu(r.left, r.bottom + 4, noteTools()); return; }
  const z = e.target.closest('[data-zoom^="roll"]'); if (z) { const v = z.dataset.zoom.split(':')[1]; if (v == 'fit') fit(); else zoomX(v == '-1' ? 1 / 1.3 : 1.3); return; }
  if (e.target.id == 'rollClear') { const ch = B.selCh(); if (!ch) return; B.commit(); B.cell(B.curPat(), ch.id).notes = []; sel.clear(); draw(); B.dirty('rack', 'list'); B.save(); }
});

/* keyboard, when the piano roll is in front (FL-style: Ctrl+A/D/C/X/V/B/Q, Delete, arrows) */
function key(e) {
  const ns = notesOf(); if (!ns) return false; pruneSel();
  const k = e.key, kl = k.toLowerCase(), mod = e.ctrlKey || e.metaKey;
  if (!mod && !e.altKey) { const t = {p:'draw', c:'slice', e:'select'}[kl]; if (t) { setTool(t); return true; } }
  if (!mod && !e.altKey && kl == 'f') { fit(); return true; }
  if (!mod && (k == '+' || k == '=')) { zoomX(1.3); return true; }
  if (!mod && (k == '-' || k == '_')) { zoomX(1 / 1.3); return true; }
  if (k == 'Home') { e.preventDefault(); sc.by(-scroll.scrollLeft, 0, true); return true; }
  if (k == 'End') { e.preventDefault(); sc.by(G.W - G.vw - scroll.scrollLeft, 0, true); return true; }
  if (k == 'PageUp' || k == 'PageDown') { e.preventDefault(); sc.by(0, (k == 'PageUp' ? -1 : 1) * G.vh * .85, true); return true; }
  if (mod && kl == 'a') { e.preventDefault(); selectAll(); return true; }
  if (mod && kl == 'd') { e.preventDefault(); deselect(); return true; }
  if (k == 'Escape') return deselect();
  if (mod && (kl == 'c' || kl == 'x')) { e.preventDefault(); copyNotes(kl == 'x'); return true; }
  if (mod && kl == 'v') { e.preventDefault(); pasteNotes(); return true; }
  if (e.ctrlKey && kl == 'q') { e.preventDefault(); quantize(); return true; }
  if (mod && kl == 'b') { e.preventDefault(); dupNotes(); return true; }
  if (!sel.size) {
    const v = {ArrowLeft:[-1, 0], ArrowRight:[1, 0], ArrowUp:[0, -1], ArrowDown:[0, 1]}[k];
    if (v && !mod) { e.preventDefault(); const m = e.shiftKey ? 4 : 1; sc.by(v[0] * 4 * G.SW * m, v[1] * 3 * RH * m, true); return true; }
    return false;
  }
  if (k == 'Delete' || k == 'Backspace') { e.preventDefault(); deleteNotes(); return true; }
  const d = {ArrowUp:[0, 1], ArrowDown:[0, -1], ArrowLeft:[-1, 0], ArrowRight:[1, 0]}[k];
  if (d) {
    e.preventDefault();
    const a = [...sel], big = e.shiftKey || mod, dp = d[1] * (big ? 12 : 1), ds = d[0] * (big ? 4 : snapOn() && !e.altKey ? snapSize() : FREE);
    if (!a.every(n => n.p + dp >= LO && n.p + dp <= HI && n.s + ds >= -1e-6 && n.s + ds + n.l <= G.len + 1e-6)) { B.toast('The selection is already at the edge'); return true; }
    B.commit(); a.forEach(n => { n.p += dp; n.s = q8(n.s + ds); });
    if (dp && B.cfg('audition')) B.audio.audition(B.selCh(), a[0].p);
    changed(); return true;
  }
  return false;
}
B.on('reload', () => { sel.clear(); lastPair = ''; });
B.on('escape', () => { if (sel.size) { sel.clear(); draw(); } });
B.views.roll = {render, ph:phFn, key};
})();
