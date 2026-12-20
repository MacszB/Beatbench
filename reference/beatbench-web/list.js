/* Beatbench playlist: clips on tracks, snap on/off, draw and slice tools, trimming and repeating clips, loop range */
(() => {
const B = BB, $ = B.$;
const RU = 26, AH = 46, TLW = 112; // ruler height, automation lane height, track name column
let TH = 50; // track height: Alt + scroll changes it
const scroll = $('#listScroll'), cv = $('#plist'), gw = cv.parentElement, ph = $('#listPh'), cut = $('#listCut');
let G = {BW:64, sw:4, W:0, H:0, VW:1, VH:1, sx:0, sy:0}, drag = null, hover = null, ruler = null, mq = null, phd = null;
const lsel = new Set(); // selected clips
function pruneL() { if (!lsel.size) return; const live = new Set(B.S.clips); for (const k of lsel) if (!live.has(k)) lsel.delete(k); }

function size(c, w, h) {
  const d = devicePixelRatio || 1;
  if (c.width != Math.round(w * d) || c.height != Math.round(h * d)) { c.width = Math.round(w * d); c.height = Math.round(h * d); c.style.width = w + 'px'; c.style.height = h + 'px'; }
  const g = c.getContext('2d'); g.setTransform(d, 0, 0, d, 0, 0); return g;
}
const rr = (g, x, y, w, h, r) => { g.beginPath(); if (g.roundRect) g.roundRect(x, y, w, h, r); else g.rect(x, y, w, h); g.fill(); };
const snapOn = () => B.L.lsnapOn !== false;
const snapSize = () => +B.L.lsnap || 16;
const snapOf = e => (e && e.altKey) || !snapOn() ? 1 : snapSize();
const tool = () => B.L.ltool || 'draw';
const len = B.clipLen;
const ZL = [.125, 8], THR = [28, 140];
function geom() {
  const BW = B.clamp(64 * (B.L.zl || 1), 64 * ZL[0], 64 * ZL[1]);
  TH = Math.round(B.clamp(+B.L.lth || 50, THR[0], THR[1]));
  const LY = RU + B.S.tracks.length * TH, VW = Math.max(1, scroll.clientWidth - TLW), VH = Math.max(1, scroll.clientHeight);
  G = {BW, sw:BW / 16, W:B.S.bars * BW, LY, H:LY + B.S.autos.length * AH, VW, VH, sx:G.sx, sy:G.sy};
  gw.style.width = Math.max(G.W, VW) + 'px'; gw.style.height = Math.max(G.H, VH) + 'px';
  return G;
}
// grid rows and bar lines for the part of the song that's on screen
function drawBg(g, sx, sy, vw, vh) {
  const {BW, W, H, LY} = G, n = B.S.tracks.length, x1 = Math.min(W, sx + vw), y0 = Math.max(RU, sy), y1 = Math.min(H, sy + vh);
  g.fillStyle = '#1b1e24'; g.fillRect(sx, sy, vw, vh);
  for (let t = Math.max(0, Math.floor((y0 - RU) / TH)); t < n && RU + t * TH < y1; t++) {
    g.fillStyle = t % 2 ? '#242932' : '#272c36'; g.fillRect(sx, RU + t * TH, x1 - sx, TH);
    g.fillStyle = '#1d2128'; g.fillRect(sx, RU + t * TH + TH - 1, x1 - sx, 1);
  }
  for (let i = 0; i < B.S.autos.length; i++) { const y = LY + i * AH; if (y > y1 || y + AH < y0) continue; g.fillStyle = i % 2 ? '#1e2229' : '#20252d'; g.fillRect(sx, y, x1 - sx, AH); g.fillStyle = '#16191e'; g.fillRect(sx, y + AH - 1, x1 - sx, 1); }
  if (B.S.autos.length) { g.fillStyle = '#111418'; g.fillRect(sx, LY, x1 - sx, 2); }
  const sw = G.sw, b0 = Math.max(0, Math.floor(sx / BW)), b1 = Math.min(B.S.bars, Math.ceil(x1 / BW));
  for (let b = b0; b <= b1; b++) {
    const x = Math.round(b * BW);
    if (sw >= 12) for (let q = 1; q < 16; q++) if (q % 4) { g.fillStyle = '#252a32'; g.fillRect(Math.round(x + q * sw), y0, 1, y1 - y0); }
    if (BW >= 32) for (let q = 1; q < 4; q++) { g.fillStyle = '#2b303a'; g.fillRect(Math.round(x + q * BW / 4), y0, 1, y1 - y0); }
    g.fillStyle = b % 4 == 0 ? '#4a5265' : '#323846'; g.fillRect(Math.min(x, W - 1), y0, 1, y1 - y0);
  }
}
// the bar ruler stays at the top while tracks scroll under it
function drawRuler(g, sx, vw) {
  const {BW, W} = G, x1 = Math.min(W, sx + vw);
  g.fillStyle = '#1a1e25'; g.fillRect(sx, 0, vw, RU);
  const lp = B.S.loop;
  if (lp) { g.fillStyle = B.ac(.28); g.fillRect(lp.a * G.sw, 2, (lp.b - lp.a) * G.sw, RU - 4); }
  const every = BW >= 28 ? 1 : BW >= 14 ? 4 : BW >= 7 ? 8 : 16;
  g.font = '500 13px Inter,sans-serif';
  for (let b = Math.max(0, Math.floor(sx / BW)); b <= Math.min(B.S.bars, Math.ceil(x1 / BW)); b++) {
    const x = Math.round(b * BW);
    g.fillStyle = b % 4 == 0 ? '#4a5265' : '#323846'; g.fillRect(Math.min(x, W - 1), b % 4 == 0 ? 8 : 15, 1, RU - (b % 4 == 0 ? 8 : 15));
    if (b < B.S.bars && b % every == 0) { g.fillStyle = b % 4 == 0 ? '#c9ced8' : '#7d8596'; g.fillText(b + 1, x + 5, 18); }
  }
  const sxm = B.S.start * BW;
  g.fillStyle = B.ac(); g.beginPath(); g.moveTo(sxm, RU - 11); g.lineTo(sxm + 11, RU - 11); g.lineTo(sxm, RU); g.fill();
  g.fillStyle = '#111418'; g.fillRect(sx, RU - 1, vw, 1);
}
function patEvents(p) {
  const used = B.S.channels.filter(c => { const d = p.data[c.id]; return d && (d.notes.length || d.steps.some(v => +v)); });
  const ev = Array.from({length:p.len}, () => []);
  used.forEach((c, j) => {
    const d = p.data[c.id];
    d.steps.forEach((v, s) => { if (+v && s < p.len) ev[s].push([j, 0, c.color, 0]); });
    d.notes.forEach(n => { const s = Math.floor(n.s); if (s >= 0 && s < p.len) ev[s].push([j, n.l, c.color, n.s - s]); });
  });
  return {ev, rows:used.length};
}
const selOutline = (g, x, y, w, h) => {
  g.globalAlpha = 1; g.fillStyle = B.ac(.16); rr(g, x, y, w, h, 5);
  g.strokeStyle = B.ac(); g.lineWidth = 2.5; g.beginPath(); g.roundRect ? g.roundRect(x + 1.25, y + 1.25, w - 2.5, h - 2.5, 5) : g.rect(x + 1, y + 1, w - 2, h - 2); g.stroke();
};
// a vocal take in the playlist: its waveform, in its channel's color
function drawAudioClip(g, k) {
  const take = B.take(k.a); if (!take) return;
  const ch = B.chan(take.ch), col = ch ? ch.color : '#ff8fc8', L = len(k), sw = G.sw;
  const x = k.s * sw + 1, y = RU + k.t * TH + 3, w = Math.max(3, L * sw - 2), h = TH - 6, muted = (B.S.tracks[k.t] && B.S.tracks[k.t].mute) || (ch && ch.mute);
  g.globalAlpha = muted ? .35 : 1;
  g.fillStyle = col; g.globalAlpha *= k == hover ? .3 : .2; rr(g, x, y, w, h, 5);
  g.globalAlpha = muted ? .35 : 1;
  g.fillStyle = col; rr(g, x, y, w, 17, 5); g.fillRect(x, y + 9, w, 8);
  g.save(); g.beginPath(); g.rect(x, y, w - 2, h); g.clip();
  g.fillStyle = '#10131a'; g.font = '600 13px Inter,sans-serif'; g.fillText((ch ? ch.name + ' · ' : '') + take.name, x + 6, y + 13);
  const pk = B.takePeaks && B.takePeaks(take), top = y + 19, hh = h - 21, mid = top + hh / 2;
  if (pk && hh > 2) {
    const off = k.off || 0, sps = B.stepSec(), px0 = Math.floor(Math.max(x, G.sx)), px1 = Math.min(x + w, G.sx + G.VW), d = pk.data;
    g.fillStyle = col;
    for (let px = px0; px < px1; px++) {
      const i0 = Math.floor((off + (px - x) / sw * sps) * pk.rate), i1 = Math.max(i0 + 1, Math.floor((off + (px + 1 - x) / sw * sps) * pk.rate));
      let m = 0; for (let i = Math.max(0, i0); i < i1 && i < d.length; i++) if (d[i] > m) m = d[i];
      const a = Math.min(1, m * 1.35) * hh / 2; if (a > .35) g.fillRect(px, mid - a, 1, a * 2);
    }
  } else if (hh > 8) { g.fillStyle = 'rgba(255,255,255,.6)'; g.font = '500 12px Inter,sans-serif'; g.fillText(B.takeMissing && B.takeMissing(k.a) ? "Audio isn't in this browser" : 'Loading…', x + 6, mid + 4); }
  g.restore();
  if (lsel.has(k)) selOutline(g, x, y, w, h);
  g.globalAlpha = 1;
}
function drawClip(g, k, cache) {
  if (k.a) { drawAudioClip(g, k); return; }
  const p = B.pat(k.p); if (!p) return;
  if (!cache.has(p.id)) cache.set(p.id, patEvents(p));
  const {ev, rows} = cache.get(p.id);
  const L = len(k), off = k.off || 0, sw = G.sw;
  const x = k.s * sw + 1, y = RU + k.t * TH + 3, w = Math.max(3, L * sw - 2), h = TH - 6, col = B.pcol(p), muted = B.S.tracks[k.t] && B.S.tracks[k.t].mute;
  g.globalAlpha = muted ? .35 : 1;
  g.fillStyle = col; g.globalAlpha *= k == hover ? .34 : .24; rr(g, x, y, w, h, 5);
  g.globalAlpha = muted ? .35 : 1;
  g.fillStyle = col; rr(g, x, y, w, 17, 5); g.fillRect(x, y + 9, w, 8);
  g.save(); g.beginPath(); g.rect(x, y, w - 2, h); g.clip();
  g.fillStyle = '#10131a'; g.font = '600 13px Inter,sans-serif'; g.fillText(p.name + (L != p.len || off ? ' ·' : ''), x + 6, y + 13);
  const rh = Math.min(5, (h - 22) / Math.max(rows, 1)), bh = Math.max(rh - 1, 1);
  const i0 = Math.max(0, Math.floor((G.sx - x) / sw) - 1), i1 = Math.min(L, Math.ceil((G.sx + G.VW - x) / sw) + 1);
  for (let i = i0; i < i1; i++) {
    const lc = (off + i) % p.len, xx = x + i * sw;
    if (lc == 0 && i > 0) { g.fillStyle = 'rgba(255,255,255,.22)'; g.fillRect(xx - 1, y + 18, 1, h - 18); }
    for (const [j, l, color, fr] of ev[lc]) {
      g.fillStyle = color;
      if (!l) g.fillRect(xx, y + 20 + j * rh, Math.max(2, sw - 1), bh);
      else g.fillRect(xx + fr * sw, y + 20 + j * rh, Math.max(2, Math.min(l, L - i) * sw - 1), bh);
    }
  }
  g.restore();
  if (k.p == B.S.cur) { g.strokeStyle = 'rgba(255,255,255,.85)'; g.lineWidth = 1.5; g.beginPath(); g.roundRect ? g.roundRect(x + .75, y + .75, w - 1.5, h - 1.5, 5) : g.rect(x, y, w, h); g.stroke(); }
  if (lsel.has(k)) selOutline(g, x, y, w, h);
  g.globalAlpha = 1;
}
function draw() {
  if (!B.win.isOpen('list')) return;
  const vw = G.VW, vh = G.VH, g = B.sizeCanvas(cv, vw, vh), sx = scroll.scrollLeft, sy = scroll.scrollTop;
  G.sx = sx; G.sy = sy;
  g.save(); g.translate(-sx, -sy);
  drawBg(g, sx, sy, vw, vh);
  const {BW, H, sw} = G, lp = B.S.loop;
  if (lp) {
    g.fillStyle = B.ac(.05); g.fillRect(lp.a * sw, RU, (lp.b - lp.a) * sw, H - RU);
    g.fillStyle = B.ac(.5); g.fillRect(lp.a * sw, RU, 1, H - RU); g.fillRect(lp.b * sw - 1, RU, 1, H - RU);
  }
  g.fillStyle = B.ac(.12); g.fillRect(B.S.start * BW, RU, 1, H - RU);
  // only clips that are on screen
  const cache = new Map(), s0 = sx / sw, s1 = (sx + vw) / sw, t0 = Math.floor((sy - RU) / TH) - 1, t1 = Math.ceil((sy + vh - RU) / TH);
  B.S.clips.forEach(k => { if (k.t >= t0 && k.t <= t1 && k.s < s1 && k.s + len(k) > s0) drawClip(g, k, cache); });
  B.S.autos.forEach((a, i) => { const y = G.LY + i * AH; if (y < sy + vh && y + AH > sy) drawLane(g, a, i); });
  if (mq && mq.moved) {
    const x0 = Math.min(mq.x0, mq.x1), y0 = Math.max(RU, Math.min(mq.y0, mq.y1)), w = Math.abs(mq.x1 - mq.x0), h = Math.min(G.LY, Math.max(mq.y0, mq.y1)) - y0;
    g.fillStyle = B.ac(.12); g.fillRect(x0, y0, w, h); g.strokeStyle = B.ac(.85); g.lineWidth = 1; g.strokeRect(x0 + .5, y0 + .5, w, h);
  }
  g.restore();
  g.save(); g.translate(-sx, 0); drawRuler(g, sx, vw); g.restore();
  nav.draw(); vbar.draw();
}
const laneY = (i, v) => G.LY + i * AH + 6 + (1 - v) * (AH - 12);
function drawLane(g, a, i) {
  const col = a.ch == 'g' ? '#dfe3ea' : (B.chan(a.ch)?.color || '#888'), sw = G.sw, pts = a.pts; if (!pts.length) return;
  const y0 = G.LY + i * AH;
  g.beginPath(); g.moveTo(0, laneY(i, pts[0].v));
  pts.forEach(p => g.lineTo(p.s * sw, laneY(i, p.v)));
  g.lineTo(G.W, laneY(i, pts[pts.length - 1].v));
  g.strokeStyle = col; g.lineWidth = 2; g.stroke();
  g.lineTo(G.W, y0 + AH - 1); g.lineTo(0, y0 + AH - 1); g.closePath(); g.globalAlpha = .12; g.fillStyle = col; g.fill(); g.globalAlpha = 1;
  pts.forEach(p => { g.fillStyle = '#16191e'; g.beginPath(); g.arc(p.s * sw, laneY(i, p.v), 4.5, 0, Math.PI * 2); g.fill(); g.strokeStyle = col; g.lineWidth = 2; g.stroke(); });
}
function tracks() {
  $('#tl').innerHTML = `<div class="th ru" style="height:${RU}px;border-bottom-color:#111418"></div>` + B.S.tracks.map((t, i) =>
    `<div class="th" data-tr="${i}" style="height:${TH}px"><button class="led${t.mute ? '' : ' on'}" data-tm="${i}" aria-label="Mute ${B.esc(t.name)}" data-h="Track on or off"></button><span class="tn" data-h="Double-click to rename">${B.esc(t.name)}</span></div>`).join('') +
    B.S.autos.map((a, i) => `<div class="th al" style="height:${AH}px;--c:${a.ch == 'g' ? '#dfe3ea' : (B.chan(a.ch)?.color || '#888')}" data-h="Automation lane: click to add points, drag to move them, right-click a point to delete it. Plays in Song mode."><i></i><span>${B.esc(B.autoName(a))}</span><button class="wb cls" data-adel="${i}" aria-label="Delete automation lane"></button></div>`).join('');
}
function chips() {
  const p = B.curPat();
  $('#listPat').style.setProperty('--c', B.pcol(p));
  $('#listPat span').textContent = p.name;
  const lp = B.S.loop, lc = $('#loopChip');
  lc.hidden = !lp;
  if (lp) {
    const f = s => s % 16 ? `bar ${(s >> 4) + 1} beat ${((s & 15) >> 2) + 1}` : `bar ${s / 16 + 1}`;
    lc.textContent = lp.a % 16 == 0 && lp.b % 16 == 0 ? (lp.b - lp.a == 16 ? `Loop bar ${lp.a / 16 + 1}` : `Loop bars ${lp.a / 16 + 1}–${lp.b / 16}`) : `Loop ${f(lp.a)} to ${f(lp.b)}`;
  }
}
function render() {
  geom(); tracks(); chips();
  $('#listSnap').value = String(snapSize());
  $('#listSnapOn').classList.toggle('act', snapOn());
  $('#listSnap').disabled = !snapOn();
  document.querySelectorAll('#listTool button').forEach(b => b.classList.toggle('on', b.dataset.tool == tool()));
  $('#follow').classList.toggle('act', !!B.L.follow);
  pruneL();
  $('#listSub').textContent = `${B.S.clips.length} clip${B.S.clips.length == 1 ? '' : 's'} · ${B.songLen() / 16} bars${B.S.autos.length ? ` · ${B.S.autos.length} automation lane${B.S.autos.length == 1 ? '' : 's'}` : ''}${lsel.size ? ` · ${lsel.size} selected` : ''}`;
  draw();
}
let navPh = -1, navK = 1;
function phFn(pos) {
  const on = pos >= 0 && B.S.mode == 'song';
  if (on) {
    const x = pos * G.sw;
    ph.style.display = 'block'; ph.style.transform = `translateX(${x}px)`;
    if (B.L.follow && !drag && !mq && !phd && !B.navRecent()) { const v0 = scroll.scrollLeft, vw = G.VW; if (x < v0 || x > v0 + vw - 24) setScroll(Math.max(0, x - 24), null); }
  } else ph.style.display = 'none';
  const np = on ? pos : -1;
  if ((np < 0) != (navPh < 0) || Math.abs(np - navPh) * navK >= 1) { navPh = np; nav.draw(); }
}

/* interaction */
const xy = e => { const r = gw.getBoundingClientRect(); return [e.clientX - r.left, e.clientY - r.top]; };
const inRuler = e => e.clientY - cv.getBoundingClientRect().top < RU;
/* the playhead (while the song plays) and the start marker (its triangle in the ruler) can be dragged.
   Dragging the playhead holds playback there; letting go plays on from that spot. */
// a moving line is hard to hit: on the ruler (where its cap is) a press a little behind it still catches it, as far as it travels in
// about a third of a second; on the grid only a little, so drawing clips while the song plays isn't disturbed
const phNear = (e, x) => {
  const p = B.audio.posNow(); if (p < 0 || B.S.mode != 'song') return false;
  const lx = p * G.sw, lag = B.audio.held() ? 0 : Math.min(160, G.sw / B.stepSec() * .3);
  return inRuler(e) ? x >= lx - lag - 8 && x <= lx + 8 : x >= lx - Math.min(16, lag) - 5 && x <= lx + 5;
};
const startNear = (e, x) => inRuler(e) && x >= B.S.start * G.BW - 5 && x <= B.S.start * G.BW + 13;
const phKind = (e, x) => e.button == 0 && !(e.ctrlKey || e.metaKey || e.shiftKey) ? (phNear(e, x) ? 'play' : startNear(e, x) ? 'start' : null) : null;
function phMove(e, x) {
  if (!phd.moved && Math.abs(x - phd.x0) < 3) return;
  if (!phd.moved && phd.kind == 'play' && B.recording && B.recording()) { B.toast('Stop recording before moving the playhead'); phd = null; return; }
  phd.moved = true;
  const sn = snapOf(e), sp = Math.max(0, Math.round(x / G.sw / sn) * sn), alt = snapOn() ? ' · hold Alt to ignore the snap' : '';
  if (phd.kind == 'play') {
    const s = Math.min(sp, B.songLen() - 1); phd.s = s; B.audio.hold(s); ph.classList.add('drag');
    B.hint(`<b>Playhead</b> ${B.posText(s)} · let go to play from here${alt}`, true);
  } else {
    const s = Math.min(sp, (B.S.bars - 1) * 16); B.S.start = s / 16; draw();
    if (!B.audio.isPlaying()) $('#timeV').textContent = B.posText(s);
    B.hint(`<b>Start marker</b> ${B.posText(s)} · Play starts here${alt}`, true);
  }
}
function phEnd() {
  const d = phd; phd = null; phEdge.stop(); ph.classList.remove('drag');
  if (!d || !d.moved) return;
  if (d.kind == 'play') { if (B.audio.isPlaying() && B.audio.held()) B.audio.seek(d.s); }
  else B.save();
  B.hintDefault(); draw();
}
const clipAt = (x, y) => {
  if (y >= G.LY) return null;
  const t = Math.floor((y - RU) / TH), s = x / G.sw;
  for (let i = B.S.clips.length - 1; i >= 0; i--) { const k = B.S.clips[i]; if (B.clipOk(k) && k.t == t && s >= k.s && s < k.s + len(k)) return k; }
  return null;
};
const edgeOf = (k, x) => {
  const L = len(k), px = L * G.sw, ex = Math.min(7, px / 4);
  if (x - k.s * G.sw < ex) return 'L';
  if ((k.s + L) * G.sw - x < ex) return 'R';
  return null;
};
const showCut = s => { if (s == null) { cut.style.display = 'none'; return; } cut.style.display = 'block'; cut.style.transform = `translateX(${s * G.sw}px)`; };
const grow = k => { if ((k.s + len(k)) / 16 > B.S.bars - 2) { B.S.bars = Math.ceil((k.s + len(k)) / 16) + 8; geom(); } };
const tidy = k => {
  if (k.a) { const t = B.take(k.a); if (t && !((k.off || 0) > 1e-4) && (k.len == null || Math.abs(k.len - t.dur) < 1e-4)) { delete k.len; delete k.off; } return; }
  const p = B.pat(k.p); if (p && (k.off || 0) == 0 && k.len == p.len) { delete k.len; delete k.off; }
};
// a vocal clip's take becomes the one the vocal studio shows
function pickClip(k) {
  if (!k.a) { pickPattern(k.p); return; }
  const t = B.take(k.a); if (!t) return;
  if (B.L.vocTake != t.id || B.L.vocCh != t.ch) { B.L.vocCh = t.ch; B.L.vocTake = t.id; B.dirty('voc'); }
  if (B.S.sel != t.ch) { B.S.sel = t.ch; B.dirty('rack', 'mix'); }
}
// with snap off (or Alt held) vocal clips move in 1/16 steps so they can sit exactly where they belong
const fineOf = (e, k) => k && k.a && ((e && e.altKey) || !snapOn()) ? 1 / 16 : snapOf(e);
/* automation lanes */
let adrag = null;
function ptAt(x, y) {
  const i = Math.floor((y - G.LY) / AH), a = B.S.autos[i]; if (!a) return null;
  const j = a.pts.findIndex(p => Math.abs(p.s * G.sw - x) < 7 && Math.abs(laneY(i, p.v) - y) < 7);
  return j < 0 ? null : {a, i, j};
}
const vAt = (i, y) => B.clamp(1 - (y - G.LY - i * AH - 6) / (AH - 12), 0, 1);
function autoDown(e, x, y) {
  const i = Math.floor((y - G.LY) / AH), a = B.S.autos[i]; if (!a) return;
  const hit = ptAt(x, y);
  if (e.button == 2) { if (hit && a.pts.length > 1) { B.commit(); a.pts.splice(hit.j, 1); draw(); B.save(); } return; }
  if (e.button != 0) return;
  B.commit();
  let j = hit ? hit.j : -1;
  if (j < 0) { const s = e.altKey ? Math.round(x / G.sw * 4) / 4 : Math.max(0, Math.round(x / G.sw)); a.pts.push({s, v:vAt(i, y)}); a.pts.sort((p, q) => p.s - q.s); j = a.pts.findIndex(p => p.s == s); }
  adrag = {a, i, pt:a.pts[j]};
  autoMove(e, x, y);
}
function autoMove(e, x, y) {
  const {a, i, pt} = adrag, j = a.pts.indexOf(pt), lo = j > 0 ? a.pts[j - 1].s : 0, hi = j < a.pts.length - 1 ? a.pts[j + 1].s : G.W / G.sw;
  pt.s = B.clamp(e.altKey ? Math.round(x / G.sw * 4) / 4 : Math.round(x / G.sw), lo, hi);
  pt.v = Math.round(vAt(i, y) * 1000) / 1000;
  const [mn, mx] = B.PR[a.k], val = mn + pt.v * (mx - mn);
  B.hint(`<b>${B.esc(B.autoName(a))}</b> ${a.k.startsWith('eq') ? (val > 0 ? '+' : '') + val.toFixed(1) + ' dB' : a.k == 'pan' ? Math.round(val * 100) + '%' : Math.round(val * 100) + '%'} at bar ${+(pt.s / 16 + 1).toFixed(2)}`, true);
  draw();
}
function pickPattern(id) { if (B.S.cur == id) return; B.S.cur = id; B.browser(); chips(); B.dirty('rack', 'roll'); }
function sliceAt(k, s) {
  const L = len(k), p = B.pat(k.p);
  if (s <= k.s || s >= k.s + L) return false;
  B.commit();
  if (k.a) {
    const sec = (s - k.s) * B.stepSec(), tot = B.clipSec(k);
    B.S.clips.push({t:k.t, s, a:k.a, off:(k.off || 0) + sec, len:tot - sec}); k.len = sec;
    return true;
  }
  const first = s - k.s, nk = {t:k.t, s, p:k.p, off:((k.off || 0) + first) % p.len, len:L - first};
  k.len = first; tidy(k); tidy(nk);
  B.S.clips.push(nk);
  return true;
}
cv.addEventListener('pointerdown', e => {
  const [x, y] = xy(e);
  cv.setPointerCapture(e.pointerId);
  const pk = phKind(e, x); if (pk) { phd = {kind:pk, x0:x, moved:false, s:null}; return; }
  if (inRuler(e)) { ruler = {x0:x, moved:false}; return; }
  if (y >= G.LY) { autoDown(e, x, y); return; }
  const t = Math.floor((y - RU) / TH); if (t < 0 || t >= B.S.tracks.length) return;
  const hit = clipAt(x, y), mod = e.ctrlKey || e.metaKey;
  if (e.button == 2) { if (hit) { B.commit(); B.S.clips.splice(B.S.clips.indexOf(hit), 1); lsel.delete(hit); render(); if (hit.a) B.audio.refreshClips(); } drag = {erase:1}; return; }
  if (e.button != 0) return;
  if (tool() == 'slice' && !mod) {
    if (hit) { const sn = fineOf(e, hit), s = Math.round(x / G.sw / sn) * sn; if (sliceAt(hit, s)) { B.toast('Clip cut in two'); render(); B.save(); if (hit.a) B.audio.refreshClips(); } }
    return;
  }
  // box select: Ctrl-drag from anywhere, or drag on empty space with the Select tool or Shift; Ctrl-click a clip adds or removes it
  if (mod || (!hit && (e.shiftKey || tool() == 'select'))) { mq = {x0:x, y0:y, x1:x, y1:y, add:e.shiftKey, prev:new Set(lsel), hit, mod, moved:false}; return; }
  B.commit();
  if (hit) {
    if (!lsel.has(hit)) { lsel.clear(); lsel.add(hit); }
    pickClip(hit);
    const edge = !e.shiftKey && edgeOf(hit, x);
    // dragging an edge trims every selected clip by the same amount
    if (edge) { drag = {edge, prime:hit, group:[...lsel].map(k => ({k, s0:k.s, off0:k.off || 0, len0:len(k), sec0:k.a ? B.clipSec(k) : 0}))}; render(); return; }
    let prime = hit, orig = null;
    // Shift-drag: the originals stay put and copies follow the mouse
    if (e.shiftKey) { orig = [...lsel]; const copies = orig.map(k => { const c = {...k}; B.S.clips.push(c); if (k == hit) prime = c; return c; }); lsel.clear(); copies.forEach(c => lsel.add(c)); }
    drag = {prime, group:[...lsel].map(k => ({k, s:k.s, t:k.t})), off:x / G.sw - prime.s, t0:prime.t, orig};
    if (orig) B.hint(`<b>Copying ${lsel.size} clip${lsel.size == 1 ? '' : 's'}</b> · drop the copy where you want it`, true);
  } else {
    lsel.clear();
    const sn = snapOf(e), k = {t, s:Math.max(0, Math.floor(x / G.sw / sn) * sn), p:B.curPat().id};
    B.S.clips.push(k); grow(k); pickPattern(k.p);
    drag = {prime:k, group:[{k, s:k.s, t:k.t}], off:x / G.sw - k.s, t0:t};
  }
  render();
});
function boxSelect() {
  const s0 = Math.min(mq.x0, mq.x1) / G.sw, s1 = Math.max(mq.x0, mq.x1) / G.sw;
  const t0 = Math.max(0, Math.floor((Math.min(mq.y0, mq.y1) - RU) / TH)), t1 = Math.floor((Math.min(G.LY - 1, Math.max(mq.y0, mq.y1)) - RU) / TH);
  lsel.clear(); if (mq.add) mq.prev.forEach(k => lsel.add(k));
  B.S.clips.forEach(k => { if (B.clipOk(k) && k.t >= t0 && k.t <= t1 && k.s < s1 && k.s + len(k) > s0) lsel.add(k); });
}
function onMove(e) {
  if (phd) { phEdge.update(e); phMove(e, xy(e)[0]); return; }
  if (ruler || adrag || mq || drag) edge.update(e);
  const [x, y] = xy(e);
  if (ruler) {
    if (Math.abs(x - ruler.x0) > 5) ruler.moved = true;
    if (ruler.moved) {
      const sn = snapOn() ? Math.max(4, snapSize()) : 4, a = Math.max(0, Math.round(Math.min(ruler.x0, x) / G.sw / sn) * sn), b = Math.max(a + sn, Math.round(Math.max(ruler.x0, x) / G.sw / sn) * sn);
      B.S.loop = {a, b}; chips(); draw();
    }
    return;
  }
  if (adrag) { autoMove(e, x, y); return; }
  if (mq) {
    mq.x1 = x; mq.y1 = y;
    if (!mq.moved && Math.hypot(x - mq.x0, y - mq.y0) < 4) return;
    mq.moved = true; boxSelect(); draw(); return;
  }
  if (!drag) {
    if (!e.ctrlKey && !e.metaKey && !e.shiftKey && (phNear(e, x) || startNear(e, x))) { cv.style.cursor = 'ew-resize'; if (hover) { hover = null; draw(); } return; }
    if (y >= G.LY) { cv.style.cursor = ptAt(x, y) ? 'grab' : 'crosshair'; if (hover) { hover = null; draw(); } return; }
    const rul = inRuler(e), h = !rul ? clipAt(x, y) : null;
    if (tool() == 'slice') { const sn = fineOf(e, h); showCut(h ? Math.round(x / G.sw / sn) * sn : null); cv.style.cursor = h ? 'col-resize' : 'default'; }
    else cv.style.cursor = rul ? 'pointer' : h ? (edgeOf(h, x) ? 'ew-resize' : 'grab') : tool() == 'select' ? 'default' : 'copy';
    if (h != hover) { hover = h; draw(); }
    return;
  }
  if (drag.erase) { const h = clipAt(x, y); if (h) { B.S.clips.splice(B.S.clips.indexOf(h), 1); lsel.delete(h); draw(); } return; }
  const sn = fineOf(e, drag.prime), pr = drag.prime, P = drag.group.find(o => o.k == pr), many = drag.group.length > 1, sps = B.stepSec();
  if (drag.edge == 'R') {
    const d = Math.round(x / G.sw / sn) * sn - (P.s0 + P.len0);
    drag.group.forEach(o => {
      // a vocal clip can't run past the end of its take
      if (o.k.a) { const t = B.take(o.k.a); o.k.len = B.clamp((o.len0 + d) * sps, .05, Math.max(.05, (t ? t.dur : o.sec0) - (o.k.off || 0))); }
      else o.k.len = Math.max(sn == 1 ? 1 : Math.min(sn, o.len0), o.len0 + d);
      grow(o.k);
    });
    if (pr.a) B.hint(`<b>${many ? drag.group.length + ' clips' : 'Vocal clip'}</b> ${B.clipSec(pr).toFixed(2)} s`, true);
    else { const pp = B.pat(pr.p); B.hint(`<b>${many ? drag.group.length + ' clips' : 'Clip length'}</b> ${+(pr.len / 16).toFixed(2)} bars${pr.len > pp.len ? ' · repeats the pattern' : ''}`, true); }
  } else if (drag.edge == 'L') {
    const d0 = Math.round(x / G.sw / sn) * sn - P.s0;
    drag.group.forEach(o => {
      if (o.k.a) {
        // the start can move back only as far as the take's beginning
        const d = B.clamp(Math.max(d0, -o.s0), -o.off0 / sps, (o.sec0 - .05) / sps);
        o.k.s = o.s0 + d; o.k.off = Math.max(0, o.off0 + d * sps); o.k.len = o.sec0 - d * sps; return;
      }
      const p = B.pat(o.k.p), ns = B.clamp(o.s0 + d0, 0, o.s0 + o.len0 - 1), d = ns - o.s0; o.k.s = ns; o.k.len = o.len0 - d; o.k.off = (((o.off0 + d) % p.len) + p.len) % p.len;
    });
    B.hint(`<b>${many ? drag.group.length + ' clips start' : 'Clip start'}</b> bar ${+(pr.s / 16 + 1).toFixed(2)}`, true);
  } else {
    let ds = Math.max(0, Math.round((x / G.sw - drag.off) / sn) * sn) - P.s;
    ds = Math.max(ds, -Math.min(...drag.group.map(o => o.s)));
    const minT = Math.min(...drag.group.map(o => o.t)), maxT = Math.max(...drag.group.map(o => o.t));
    const dt = B.clamp(B.clamp(Math.floor((y - RU) / TH), 0, B.S.tracks.length - 1) - drag.t0, -minT, B.S.tracks.length - 1 - maxT);
    if (ds === drag.ds && dt === drag.dt) return;
    drag.ds = ds; drag.dt = dt;
    drag.group.forEach(o => { o.k.s = o.s + ds; o.k.t = o.t + dt; grow(o.k); });
    if (many || drag.orig) B.hint(`<b>${drag.orig ? 'Copying' : 'Moving'} ${drag.group.length} clip${many ? 's' : ''}</b> · bar ${+(pr.s / 16 + 1).toFixed(2)}${dt ? ` · ${dt > 0 ? '+' : ''}${dt} track${Math.abs(dt) == 1 ? '' : 's'}` : ''}`, true);
  }
  draw();
}
cv.addEventListener('pointermove', onMove);
const end = e => {
  if (phd) { phEnd(); return; }
  edge.stop();
  if (adrag) { adrag = null; B.save(); B.hintDefault(); return; }
  if (ruler) {
    const r = ruler; ruler = null;
    if (!r.moved) { B.S.start = B.clamp(Math.floor(r.x0 / G.BW), 0, B.S.bars - 1); if (!B.audio.isPlaying()) $('#timeV').textContent = B.posText(B.S.start * 16); }
    draw(); B.save(); return;
  }
  if (mq) {
    const m = mq; mq = null;
    if (!m.moved) {
      if (m.mod && m.hit) { lsel.clear(); m.prev.forEach(k => lsel.add(k)); lsel.has(m.hit) ? lsel.delete(m.hit) : lsel.add(m.hit); }
      else if (!m.add) lsel.clear();
    }
    render(); return;
  }
  if (drag) {
    const d = drag; drag = null;
    // a Shift-click without moving makes no copy
    if (d.orig && !d.ds && !d.dt) { d.group.forEach(o => { const i = B.S.clips.indexOf(o.k); if (i >= 0) B.S.clips.splice(i, 1); }); lsel.clear(); d.orig.forEach(k => lsel.add(k)); }
    else if (d.group) d.group.forEach(o => tidy(o.k));
    B.save(); B.hintDefault(); render();
    if (d.group && d.group.some(o => o.k.a)) B.audio.refreshClips();
  }
};
cv.addEventListener('pointerup', end);
cv.addEventListener('pointercancel', end);
cv.addEventListener('pointerleave', () => { showCut(null); if (hover && !drag) { hover = null; draw(); } });
cv.addEventListener('dblclick', e => {
  const [x, y] = xy(e);
  if (inRuler(e)) { B.S.loop = null; chips(); draw(); B.save(); return; }
  const k = clipAt(x, y); if (!k) return;
  if (k.a) { const t = B.take(k.a); if (t) B.openVocal(t.ch, t.id); return; }
  pickPattern(k.p); B.win.open('rack');
});
/* navigation: the playlist scrolls itself so the canvas, ruler and track names move together in the same frame */
function setScroll(x, y) {
  if (x != null) scroll.scrollLeft = Math.max(0, x);
  if (y != null) scroll.scrollTop = Math.max(0, y);
  if (scroll.scrollLeft != G.sx || scroll.scrollTop != G.sy) draw();
}
const sc = B.scroller((dx, dy) => setScroll(scroll.scrollLeft + dx, scroll.scrollTop + dy));
let rq = 0;
scroll.addEventListener('scroll', () => { if (!rq && (scroll.scrollLeft != G.sx || scroll.scrollTop != G.sy)) rq = requestAnimationFrame(() => { rq = 0; draw(); }); });
// zoom around a point: the bar under the mouse stays under the mouse
function zoomX(f, cx, step) {
  const r = cv.getBoundingClientRect(), vx = step != null ? B.clamp(step * G.sw - scroll.scrollLeft, 0, G.VW) : cx == null ? G.VW / 2 : B.clamp(cx - r.left, 0, G.VW);
  const at = (scroll.scrollLeft + vx) / G.sw;
  B.L.zl = B.clamp((B.L.zl || 1) * f, ZL[0], ZL[1]); geom();
  setScroll(at * G.sw - vx, null); draw(); B.saveL(); B.touchNav();
}
function zoomY(f, cy) {
  const r = cv.getBoundingClientRect(), vy = cy == null ? G.VH / 2 : B.clamp(cy - r.top, RU, G.VH);
  const row = (scroll.scrollTop + vy - RU) / TH;
  B.L.lth = B.clamp((+B.L.lth || TH) * f, THR[0], THR[1]); geom(); tracks();
  setScroll(null, row * TH + RU - vy); draw(); B.saveL(); B.touchNav();
  B.hint(`<b>Track height</b> ${TH} px`, true); clearTimeout(zoomY.t); zoomY.t = setTimeout(B.hintDefault, 900);
}
const songEnd = () => Math.max(0, ...B.S.clips.filter(B.clipOk).map(k => k.s + len(k)));
// show the whole song: every clip across, every used track down
function fit() {
  const end = songEnd();
  if (!end) { B.L.zl = 1; B.L.lth = 50; }
  else {
    B.L.zl = B.clamp(G.VW / (Math.ceil(end / 16) * 64) * .97, ZL[0], ZL[1]);
    const used = Math.max(4, ...B.S.clips.map(k => k.t + 1));
    B.L.lth = B.clamp((G.VH - RU - B.S.autos.length * AH - 6) / used, THR[0], THR[1]);
  }
  geom(); tracks(); setScroll(0, 0); draw(); B.saveL(); B.touchNav();
  B.toast(end ? 'Showing the whole song' : 'Nothing placed yet · showing the start');
}
scroll.addEventListener('wheel', e => {
  e.preventDefault(); pan.stop();
  if (e.ctrlKey || e.metaKey) { if (e.shiftKey) zoomY(B.wheelZoom(e), e.clientY); else zoomX(B.wheelZoom(e), e.clientX); return; }
  if (e.altKey) { zoomY(B.wheelZoom(e), e.clientY); return; }
  let [dx, dy] = B.wheelPx(e, G.VH);
  if (e.shiftKey && !dx) { dx = dy; dy = 0; }
  sc.by(dx, dy, B.isNotch(e));
}, {passive:false});
const pan = B.pan(scroll, (dx, dy) => setScroll(scroll.scrollLeft + dx, scroll.scrollTop + dy), {before:() => sc.stop(), touch:t => !!t.closest('#tl') && !t.closest('button,input')});
// dragging clips, boxes, loop ranges or automation points near an edge scrolls that way
const edge = B.edgeScroll(() => { const r = cv.getBoundingClientRect(); return {left:r.left, right:r.right, top:r.top + RU, bottom:r.bottom}; },
  (dx, dy) => { const ox = scroll.scrollLeft, oy = scroll.scrollTop; setScroll(ox + dx, oy + dy); return scroll.scrollLeft != ox || scroll.scrollTop != oy; },
  e => onMove(e));
const phEdge = B.edgeScroll(() => cv.getBoundingClientRect(),
  dx => { const ox = scroll.scrollLeft; setScroll(ox + dx, null); return scroll.scrollLeft != ox; },
  e => onMove(e));
addEventListener('blur', () => { if (phd) phEnd(); });
const nav = B.navStrip($('#listNav'), {
  total:() => ({w:B.S.bars * 16, h:Math.max(G.H, G.VH) / TH}),
  view:() => ({x:scroll.scrollLeft / G.sw, y:scroll.scrollTop / TH, w:G.VW / G.sw, h:G.VH / TH}),
  paint(g, kx, ky, W, H) {
    navK = kx;
    for (let b = 0; b <= B.S.bars; b += 4) { g.fillStyle = b % 16 ? '#1f232b' : '#2a2f39'; g.fillRect(Math.round(b * 16 * kx), 0, 1, H); }
    const lp = B.S.loop; if (lp) { g.fillStyle = B.ac(.16); g.fillRect(lp.a * kx, 0, (lp.b - lp.a) * kx, H); }
    const ry = RU / TH;
    B.S.clips.forEach(k => { const p = k.a ? null : B.pat(k.p), t = k.a ? B.take(k.a) : null; if (!p && !t) return; g.globalAlpha = lsel.has(k) ? 1 : .78; g.fillStyle = lsel.has(k) ? B.ac() : p ? B.pcol(p) : (B.chan(t.ch)?.color || '#ff8fc8'); g.fillRect(k.s * kx, (ry + k.t) * ky + .5, Math.max(1, len(k) * kx - .5), Math.max(1, ky - 1)); });
    g.globalAlpha = 1;
    B.S.autos.forEach((a, i) => { g.fillStyle = '#3a4150'; g.fillRect(0, (G.LY + i * AH + AH / 2) / TH * ky, W, 1); });
    g.fillStyle = B.ac(); g.fillRect(Math.round(B.S.start * 16 * kx), 0, 1, H);
    if (navPh >= 0) { g.fillStyle = '#fff'; g.fillRect(Math.round(navPh * kx), 0, 1.5, H); }
  },
  scrollTo:(x, y) => setScroll(x == null ? null : x * G.sw, y == null ? null : y * TH),
  zoomRange:(s0, s1) => { B.L.zl = B.clamp(G.VW / Math.max(1, s1 - s0) / 4, ZL[0], ZL[1]); geom(); setScroll(s0 * G.sw, null); draw(); B.saveL(); },
  zoomAt:(f, step) => zoomX(f, null, step),
  fit
});
const vbar = B.vbar($('#listVbar'), {
  total:() => ({h:Math.max(G.H, G.VH)}),
  view:() => ({y:scroll.scrollTop, h:G.VH}),
  scrollTo:(x, y, smooth) => smooth ? sc.by(0, y - scroll.scrollTop, true) : setScroll(null, y)
});
const lw = $('#w-list');
lw.addEventListener('dragover', e => { if (e.dataTransfer.types.includes('text/bb-pat')) e.preventDefault(); });
lw.addEventListener('drop', e => {
  const id = e.dataTransfer.getData('text/bb-pat'); if (!id || !B.pat(id)) return;
  e.preventDefault();
  const [x, y] = xy(e), t = B.clamp(Math.floor((y - RU) / TH), 0, B.S.tracks.length - 1), sn = snapOf(e);
  B.commit(); const k = {t, s:Math.max(0, Math.floor(Math.max(0, x) / G.sw / sn) * sn), p:id}; B.S.clips.push(k); grow(k);
  pickPattern(id); render(); B.save();
});
const setTool = t => { B.L.ltool = t; showCut(null); render(); B.saveL(); };
lw.addEventListener('click', e => {
  const ad = e.target.closest('[data-adel]');
  if (ad) { const a = B.S.autos[+ad.dataset.adel]; if (!a) return; B.commit(); B.S.autos.splice(+ad.dataset.adel, 1); B.audio.sync(); render(); B.save(); B.toast(B.autoName(a) + ' automation removed'); return; }
  if (e.target.closest('#addAuto')) {
    const r = $('#addAuto').getBoundingClientRect(), ch = B.selCh();
    B.menu(r.left, r.bottom + 4, [...(ch ? [{head:'Automate ' + ch.name}, ...B.AUTOK.map(k => ({label:B.PNAME[k], color:ch.color, act:() => B.addAuto(ch.id, k)}))] : []), {sep:1}, {label:'Master volume', act:() => B.addAuto('g', 'master')}, {label:'Sidechain depth', act:() => B.addAuto('g', 'ascamt')}]);
    return;
  }
  const m = e.target.closest('[data-tm]');
  if (m) { B.commit(); const t = B.S.tracks[+m.dataset.tm]; t.mute = !t.mute; render(); B.save(); B.audio.refreshClips(); return; }
  const tb = e.target.closest('#listTool [data-tool]'); if (tb) { setTool(tb.dataset.tool); return; }
  if (e.target.closest('#listSnapOn')) { B.L.lsnapOn = !snapOn(); render(); B.saveL(); B.toast(snapOn() ? 'Snap on' : 'Snap off: clips move in single steps'); return; }
  if (e.target.closest('#loopChip')) { B.S.loop = null; render(); B.save(); B.toast('Loop removed'); return; }
  const z = e.target.closest('[data-zoom^="list"]');
  if (z) { const v = z.dataset.zoom.split(':')[1]; if (v == 'fit') fit(); else zoomX(v == '-1' ? 1 / 1.3 : 1.3); return; }
  if (e.target.closest('#follow')) { B.L.follow = !B.L.follow; render(); B.saveL(); return; }
  if (e.target.closest('#addBars')) { B.commit(); B.S.bars += 8; render(); B.save(); return; }
  if (e.target.closest('#listPat')) {
    const r = $('#listPat').getBoundingClientRect();
    B.menu(r.left, r.bottom + 4, [{head:'Paint with'}, ...B.S.patterns.map(p => ({label:p.name, color:B.pcol(p), act:() => { pickPattern(p.id); draw(); B.save(); }})), {sep:1}, {label:'Rename and color… (F2)', act:() => B.editPattern(B.S.cur, $('#listPat'))}, {label:'New pattern', act:() => B.newPattern(false)}]);
  }
});
$('#listPat').addEventListener('contextmenu', e => { e.preventDefault(); B.patMenu(B.S.cur, e.clientX, e.clientY, $('#listPat')); });
lw.addEventListener('change', e => { if (e.target.id == 'listSnap') { B.L.lsnap = +e.target.value; B.saveL(); } });
$('#tl').addEventListener('dblclick', e => {
  const th = e.target.closest('[data-tr]'); if (!th) return;
  const i = +th.dataset.tr, t = B.S.tracks[i], span = th.querySelector('.tn');
  span.innerHTML = `<input value="${B.esc(t.name)}" style="width:68px;height:24px" aria-label="Track name">`;
  const inp = span.firstChild; inp.focus(); inp.select();
  const done = ok => { if (ok && inp.value.trim()) { B.commit(); t.name = inp.value.trim(); B.save(); } tracks(); };
  inp.onkeydown = ev => { ev.stopPropagation(); if (ev.key == 'Enter') done(true); if (ev.key == 'Escape') done(false); };
  inp.onblur = () => done(true);
});
/* editing commands for selected clips (FL-style keys) */
const nClips = n => `${n} clip${n == 1 ? '' : 's'}`;
const spanOf = a => { const s0 = Math.min(...a.map(k => k.s)), sp = Math.max(...a.map(k => k.s + len(k))) - s0; return [s0, snapOn() ? B.musSpan(sp, snapSize()) : Math.max(1, sp)]; };
function copyClips(cut) {
  const a = B.S.clips.filter(k => lsel.has(k));
  if (!a.length) { B.toast('Select clips first: Ctrl-drag around them, or Ctrl-click each one'); return; }
  const [s0, span] = spanOf(a);
  B.CB.clips = {items:a.map(k => ({...k})), s0, span, last:null};
  if (cut) { B.commit(); B.S.clips = B.S.clips.filter(k => !lsel.has(k)); lsel.clear(); render(); B.save(); }
  B.toast(`${cut ? 'Cut' : 'Copied'} ${nClips(a.length)} · Ctrl+V pastes at the start marker`);
}
// pastes at the start marker (click the ruler to move it); pasting again tiles forward
function pasteClips() {
  const cb = B.CB.clips, items = cb ? cb.items.filter(B.clipOk) : [];
  if (!items.length) { B.toast('Nothing to paste · select clips and press Ctrl+C first'); return; }
  let at = B.S.start * 16;
  const there = at == cb.s0 && items.every(c => B.S.clips.some(k => k.p == c.p && k.a == c.a && k.t == c.t && k.s == c.s));
  if (at === cb.last || there) at = (cb.last ?? cb.s0) + cb.span;
  B.commit(); lsel.clear();
  items.forEach(c => { const k = {...c, s:c.s + at - cb.s0}; B.S.clips.push(k); grow(k); lsel.add(k); });
  cb.last = at; render(); B.save();
  B.toast(`Pasted ${nClips(items.length)} at bar ${+(at / 16 + 1).toFixed(2)}`);
}
function dupClips() {
  const a = B.S.clips.filter(k => lsel.has(k)); if (!a.length) { B.toast('Select clips to duplicate first'); return; }
  const [, span] = spanOf(a);
  B.commit(); lsel.clear();
  a.forEach(k => { const c = {...k, s:k.s + span}; B.S.clips.push(c); grow(c); lsel.add(c); });
  render(); B.save(); B.toast(`Duplicated ${nClips(a.length)} after the selection`);
}
function delClips() {
  const n = lsel.size, aud = [...lsel].some(k => k.a); B.commit(); B.S.clips = B.S.clips.filter(k => !lsel.has(k)); lsel.clear(); render(); B.save(); if (aud) B.audio.refreshClips();
  B.toast(`Deleted ${nClips(n)} · Ctrl+Z brings them back`);
}
function key(e) {
  pruneL();
  const k = e.key, kl = k.toLowerCase(), mod = e.ctrlKey || e.metaKey;
  if (!mod && !e.altKey) { const t = {p:'draw', c:'slice', e:'select'}[kl]; if (t) { setTool(t); return true; } }
  if (mod && kl == 'a') { e.preventDefault(); lsel.clear(); B.S.clips.forEach(c => lsel.add(c)); render(); return true; }
  if (mod && kl == 'd') { e.preventDefault(); lsel.clear(); render(); return true; }
  if (k == 'Escape' && lsel.size) { lsel.clear(); render(); return true; }
  if (mod && (kl == 'c' || kl == 'x')) { e.preventDefault(); copyClips(kl == 'x'); return true; }
  if (mod && kl == 'v') { e.preventDefault(); pasteClips(); return true; }
  if (!mod && !e.altKey && kl == 'f') { fit(); return true; }
  if (!mod && (k == '+' || k == '=')) { zoomX(1.3); return true; }
  if (!mod && (k == '-' || k == '_')) { zoomX(1 / 1.3); return true; }
  if (k == 'Home') { e.preventDefault(); sc.by(-scroll.scrollLeft, 0, true); return true; }
  if (k == 'End') { e.preventDefault(); sc.by(Math.max(0, songEnd() * G.sw - G.VW + 60) - scroll.scrollLeft, 0, true); return true; }
  if (k == 'PageUp' || k == 'PageDown') { e.preventDefault(); sc.by(0, (k == 'PageUp' ? -1 : 1) * G.VH * .85, true); return true; }
  if (!lsel.size) {
    const v = {ArrowLeft:[-1, 0], ArrowRight:[1, 0], ArrowUp:[0, -1], ArrowDown:[0, 1]}[k];
    if (v && !mod) { e.preventDefault(); const m = e.shiftKey ? 4 : 1; sc.by(v[0] * G.BW * m, v[1] * TH * m, true); return true; }
    return false;
  }
  if (mod && kl == 'b') { e.preventDefault(); dupClips(); return true; }
  if (k == 'Delete' || k == 'Backspace') { e.preventDefault(); delClips(); return true; }
  const d = {ArrowLeft:[-1, 0], ArrowRight:[1, 0], ArrowUp:[0, -1], ArrowDown:[0, 1]}[k];
  if (d) {
    e.preventDefault();
    const a = [...lsel], ds = d[0] * (snapOn() && !e.altKey ? snapSize() : 1) * (e.shiftKey ? 4 : 1), dt = d[1];
    if (!a.every(c => c.s + ds >= 0 && c.t + dt >= 0 && c.t + dt < B.S.tracks.length)) { B.toast('The selection is already at the edge'); return true; }
    B.commit(); a.forEach(c => { c.s += ds; c.t += dt; grow(c); }); render(); B.save(); return true;
  }
  return false;
}
B.on('reload', () => { lsel.clear(); mq = null; });
B.on('escape', () => { if (lsel.size) { lsel.clear(); render(); } });
B.listPos = e => { geom(); const [x, y] = xy(e), sn = snapOf(e); return {t:B.clamp(Math.floor((y - RU) / TH), 0, B.S.tracks.length - 1), s:Math.max(0, Math.floor(Math.max(0, x) / G.sw / sn) * sn)}; };
B.views.list = {render, ph:phFn, key};
})();
