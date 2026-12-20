/* Beatbench navigation: middle-drag panning that glides, smooth wheel scrolling, edge auto-scroll while dragging,
   a slim scrollbar and the overview strip. The piano roll and playlist draw themselves, so every view change goes
   through their own scroll function and is drawn in the same frame. */
(() => {
const B = BB;

// follow mode waits a moment after you move the view by hand
B.navT = 0;
B.touchNav = () => { B.navT = performance.now(); };
B.navRecent = () => performance.now() - B.navT < 1600;

// wheel deltas in pixels, whatever unit the device reports
B.wheelPx = (e, page = 800) => { const k = e.deltaMode == 1 ? 18 : e.deltaMode == 2 ? page : 1; return [e.deltaX * k, e.deltaY * k]; };
// zoom factor for one wheel event: a mouse notch is about 20%, trackpad pinches glide in small steps
B.wheelZoom = e => {
  const [dx, dy] = B.wheelPx(e), d = Math.abs(dy) >= Math.abs(dx) ? dy : dx;
  return Math.exp(-B.clamp(d, -30, 30) * .0075);
};
const dpr = () => devicePixelRatio || 1;
function size(cv, w, h) {
  const d = dpr();
  if (cv.width != Math.round(w * d) || cv.height != Math.round(h * d)) { cv.width = Math.round(w * d); cv.height = Math.round(h * d); cv.style.width = w + 'px'; cv.style.height = h + 'px'; }
  const g = cv.getContext('2d'); g.setTransform(d, 0, 0, d, 0, 0); return g;
}
B.sizeCanvas = size;

// scrolling for views that draw themselves: trackpads move instantly, mouse-wheel notches glide over a few frames
B.scroller = apply => {
  let tx = 0, ty = 0, raf = 0, last = 0;
  const run = now => {
    const ms = Math.min(50, now - last); last = now;
    const k = 1 - Math.pow(.72, ms / 16.7);
    let dx = tx * k, dy = ty * k;
    if (Math.abs(tx) < 1.5) dx = tx; if (Math.abs(ty) < 1.5) dy = ty;
    tx -= dx; ty -= dy; apply(dx, dy);
    raf = Math.abs(tx) >= .5 || Math.abs(ty) >= .5 ? requestAnimationFrame(run) : 0;
  };
  return {
    by(dx, dy, smooth) {
      B.touchNav();
      if (!smooth || !B.motion()) { apply(dx, dy); return; }
      tx += dx; ty += dy;
      if (!raf) { last = performance.now(); raf = requestAnimationFrame(run); }
    },
    stop() { cancelAnimationFrame(raf); raf = 0; tx = ty = 0; }
  };
};
// a wheel event from a mouse notch (big, discrete) rather than a trackpad (small, continuous)
B.isNotch = e => e.deltaMode != 0 || Math.abs(e.deltaY) + Math.abs(e.deltaX) >= 50;

// hold the middle mouse button and drag to move the view; let go mid-flick and it glides to a stop
B.pan = (el, by, {before, touch} = {}) => {
  let st = null, glide = 0;
  const stop = () => { cancelAnimationFrame(glide); glide = 0; };
  el.addEventListener('mousedown', e => { if (e.button == 1) e.preventDefault(); }); // no auto-scroll circle on Windows
  el.addEventListener('auxclick', e => { if (e.button == 1) e.preventDefault(); });
  el.addEventListener('pointerdown', e => {
    stop();
    // the middle button pans anywhere; on touch screens a finger pans where the view allows it (like the track names)
    if (e.button != 1 && !(e.pointerType == 'touch' && touch && touch(e.target))) return;
    e.preventDefault(); e.stopPropagation();
    before && before();
    el.setPointerCapture(e.pointerId);
    st = {x:e.clientX, y:e.clientY, hist:[[performance.now(), e.clientX, e.clientY]]};
    document.documentElement.classList.add('panning');
    B.touchNav();
  }, true);
  el.addEventListener('pointermove', e => {
    if (!st) return;
    e.stopPropagation();
    by(st.x - e.clientX, st.y - e.clientY);
    st.x = e.clientX; st.y = e.clientY;
    const now = performance.now(); st.hist.push([now, e.clientX, e.clientY]);
    while (st.hist.length > 2 && now - st.hist[0][0] > 80) st.hist.shift();
    B.touchNav();
  }, true);
  const up = e => {
    if (!st) return;
    e.stopPropagation();
    const h = st.hist, a = h[0], z = h[h.length - 1], dt = z[0] - a[0]; st = null;
    document.documentElement.classList.remove('panning');
    if (dt < 8 || performance.now() - z[0] > 50) return;
    let vx = -(z[1] - a[1]) / dt, vy = -(z[2] - a[2]) / dt; // pixels per millisecond
    if (Math.hypot(vx, vy) < .3 || !B.motion()) return;
    let last = performance.now();
    const step = now => {
      const ms = Math.min(40, now - last); last = now;
      by(vx * ms, vy * ms); B.touchNav();
      const f = Math.pow(.9955, ms); vx *= f; vy *= f;
      glide = Math.hypot(vx, vy) > .03 ? requestAnimationFrame(step) : 0;
    };
    glide = requestAnimationFrame(step);
  };
  el.addEventListener('pointerup', up, true);
  el.addEventListener('pointercancel', up, true);
  el.addEventListener('wheel', stop, {passive:true});
  return {stop};
};

// while dragging near an edge of the visible area, scroll that way and repeat the last move so the dragged thing follows
B.edgeScroll = (rect, by, move) => {
  let ev = null, raf = 0, last = 0;
  const M = 38;
  const speed = d => d >= M ? 0 : d >= 0 ? Math.pow((M - d) / M, 2) * .9 : .9 + Math.min(1.8, -d * .025); // px per ms; faster past the edge
  // one loop at a time: raf stays set while a frame is pending or running, so move() calling update() can't start a second loop
  const tick = now => {
    if (!ev) { raf = 0; return; }
    const ms = B.clamp(now - last, 0, 40); last = now;
    const R = rect(), x = ev.clientX, y = ev.clientY;
    const vx = speed(R.right - x) - speed(x - R.left), vy = speed(R.bottom - y) - speed(y - R.top);
    if (!vx && !vy) { raf = 0; return; }
    if (ms && by(vx * ms, vy * ms)) move(ev);
    raf = ev ? requestAnimationFrame(tick) : 0;
  };
  return {
    update(e) { ev = e; if (!raf) { last = performance.now(); raf = requestAnimationFrame(tick); } },
    stop() { ev = null; cancelAnimationFrame(raf); raf = 0; }
  };
};

// a slim vertical scrollbar for the views that draw themselves; m gives {total, view, scrollTo}
B.vbar = (el, m) => {
  const th = el.querySelector('i');
  let drag = null;
  const draw = () => {
    const T = m.total(), V = m.view(), H = el.clientHeight;
    const show = H > 30 && V.h < T.h - .01; el.classList.toggle('on', show); if (!show) return;
    const h = Math.max(26, H * V.h / T.h), y = (H - h) * B.clamp(V.y / Math.max(1e-6, T.h - V.h), 0, 1);
    th.style.height = h + 'px'; th.style.transform = `translateY(${y}px)`;
  };
  el.addEventListener('pointerdown', e => {
    if (e.button != 0) return;
    e.preventDefault(); e.stopPropagation();
    const T = m.total(), V = m.view(), r = el.getBoundingClientRect(), tr = th.getBoundingClientRect();
    if (e.target != th) { m.scrollTo(null, V.y + (e.clientY < tr.top ? -1 : 1) * V.h * .9, true); return; } // click the track: a page up or down
    el.setPointerCapture(e.pointerId); el.classList.add('drag');
    drag = {y:e.clientY, v0:V.y, k:(T.h - V.h) / Math.max(1, r.height - tr.height)};
  });
  el.addEventListener('pointermove', e => { if (drag) m.scrollTo(null, drag.v0 + (e.clientY - drag.y) * drag.k); });
  const up = () => { drag = null; el.classList.remove('drag'); };
  el.addEventListener('pointerup', up); el.addEventListener('pointercancel', up);
  el.addEventListener('wheel', e => e.stopPropagation(), {passive:true});
  return {draw};
};

/* the overview strip: the whole song or pattern in miniature, with a box for what's on screen.
   Drag the box to move around, drag its sides to zoom, click anywhere to jump there, scroll on it to zoom, double-click to see everything.
   m works in content units (steps across, rows down): total(), view(), paint(g, kx, ky, W, H), scrollTo(x, y), zoomRange(x0, x1), zoomAt(f, x), fit() */
B.navStrip = (cv, m) => {
  let drag = null, hover = '';
  const geo = () => {
    const W = cv.clientWidth, H = cv.clientHeight, T = m.total(), V = m.view();
    const kx = W / Math.max(1e-6, T.w), ky = H / Math.max(1e-6, T.h);
    let bx = V.x * kx, bw = V.w * kx, by = V.y * ky, bh = V.h * ky;
    if (bw < 10) { bx -= (10 - bw) / 2; bw = 10; }
    return {W, H, T, V, kx, ky, bx, bw, by:Math.max(0, by), bh:Math.min(H, by + bh) - Math.max(0, by)};
  };
  function draw() {
    if (!cv.offsetParent) return;
    const q = geo(); if (!q.W || !q.H) return;
    // size only the pixel buffer: the strip's on-screen size comes from CSS (setting it here would feed back into the next measure)
    const d = dpr(); if (cv.width != Math.round(q.W * d) || cv.height != Math.round(q.H * d)) { cv.width = Math.round(q.W * d); cv.height = Math.round(q.H * d); }
    const g = cv.getContext('2d'); g.setTransform(d, 0, 0, d, 0, 0);
    g.fillStyle = '#16191f'; g.fillRect(0, 0, q.W, q.H);
    m.paint(g, q.kx, q.ky, q.W, q.H);
    // shade what's off screen, outline what's on it
    const {bx, bw, by, bh} = q;
    g.fillStyle = 'rgba(8,10,14,.5)';
    g.fillRect(0, 0, Math.max(0, bx), q.H); g.fillRect(bx + bw, 0, Math.max(0, q.W - bx - bw), q.H);
    g.fillRect(bx, 0, bw, by); g.fillRect(bx, by + bh, bw, Math.max(0, q.H - by - bh));
    g.strokeStyle = hover || drag ? B.ac() : B.ac(.82); g.lineWidth = 1.5;
    g.strokeRect(bx + .75, by + .75, Math.max(1, bw - 1.5), Math.max(1, bh - 1.5));
    g.fillStyle = B.ac();
    const gh = Math.max(6, Math.min(14, bh * .6)), gy = by + (bh - gh) / 2;
    g.fillRect(bx, gy, 3, gh); g.fillRect(bx + bw - 3, gy, 3, gh);
  }
  const at = (e, q) => {
    const r = cv.getBoundingClientRect(), x = e.clientX - r.left, y = e.clientY - r.top;
    const part = Math.abs(x - q.bx) < 7 ? 'L' : Math.abs(x - q.bx - q.bw) < 7 ? 'R' : x > q.bx && x < q.bx + q.bw && y >= q.by - 2 && y <= q.by + q.bh + 2 ? 'box' : 'out';
    return {x, y, part};
  };
  cv.addEventListener('pointerdown', e => {
    if (e.button != 0) return;
    e.preventDefault();
    const q = geo(), p = at(e, q);
    cv.setPointerCapture(e.pointerId); B.touchNav();
    if (p.part == 'L' || p.part == 'R') { drag = {part:p.part, s0:q.V.x, s1:q.V.x + q.V.w, kx:q.kx}; draw(); return; }
    if (p.part == 'out') { m.scrollTo(p.x / q.kx - q.V.w / 2, p.y / q.ky - q.V.h / 2); } // jump there, then keep dragging
    const q2 = geo();
    drag = {part:'box', ox:p.x - q2.bx, oy:p.y - q2.by, kx:q2.kx, ky:q2.ky, wide:q2.bw - q2.V.w * q2.kx};
    cv.style.cursor = 'grabbing'; draw();
  });
  cv.addEventListener('pointermove', e => {
    const q = geo(), p = at(e, q);
    if (!drag) { const h = p.part; cv.style.cursor = h == 'L' || h == 'R' ? 'ew-resize' : h == 'box' ? 'grab' : 'pointer'; if ((h != 'out') != !!hover) { hover = h != 'out' ? h : ''; draw(); } return; }
    B.touchNav();
    if (drag.part == 'box') { m.scrollTo((p.x - drag.ox + drag.wide / 2) / q.kx, (p.y - drag.oy) / q.ky); return; }
    const s = p.x / drag.kx, min = .5;
    if (drag.part == 'L') m.zoomRange(Math.min(s, drag.s1 - min), drag.s1);
    else m.zoomRange(drag.s0, Math.max(s, drag.s0 + min));
  });
  const up = () => { if (!drag) return; drag = null; cv.style.cursor = ''; draw(); };
  cv.addEventListener('pointerup', up); cv.addEventListener('pointercancel', up);
  cv.addEventListener('pointerleave', () => { if (hover && !drag) { hover = ''; draw(); } });
  cv.addEventListener('wheel', e => {
    e.preventDefault(); e.stopPropagation(); B.touchNav();
    const q = geo(), r = cv.getBoundingClientRect();
    m.zoomAt(B.wheelZoom(e), (e.clientX - r.left) / q.kx);
  }, {passive:false});
  cv.addEventListener('dblclick', e => { e.preventDefault(); m.fit(); });
  return {draw};
};
})();
