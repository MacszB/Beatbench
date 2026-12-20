/* Beatbench vocal DSP: noise clean-up (spectral noise reduction with a learned noise print, mains hum, rumble, gate, breaths),
   pitch tracking (YIN), auto-tune curves (retune speed, flex-tune, natural vibrato, note edits), key detection,
   pitch and formant shifting (TD-PSOLA), harmony voices, octave layers, vocoder and whisper.
   Pure functions on Float32Arrays, written for this app. */
(() => {
const B = window.BB;
const V = B.VDSP = {};
const yieldUI = () => new Promise(r => setTimeout(r, 0));
// a small seeded random source, so the same settings always give exactly the same result
const rng = seed => () => { seed = (seed * 1664525 + 1013904223) >>> 0; return seed / 4294967296; };
V.rng = rng;

/* ---------- FFT (radix 2, in place) ---------- */
const TW = {};
function twiddles(n) {
  if (TW[n]) return TW[n];
  const c = new Float64Array(n / 2), s = new Float64Array(n / 2);
  for (let i = 0; i < n / 2; i++) { c[i] = Math.cos(2 * Math.PI * i / n); s[i] = Math.sin(2 * Math.PI * i / n); }
  return TW[n] = {c, s};
}
function fft(re, im, inv) {
  const n = re.length, {c, s} = twiddles(n);
  for (let i = 1, j = 0; i < n; i++) {
    let bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit;
    if (i < j) { let t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
  }
  for (let len = 2; len <= n; len <<= 1) {
    const half = len >> 1, step = n / len;
    for (let i = 0; i < n; i += len) for (let j = 0; j < half; j++) {
      const wr = c[j * step], wi = inv ? s[j * step] : -s[j * step], a = i + j, b = a + half;
      const xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
      re[b] = re[a] - xr; im[b] = im[a] - xi; re[a] += xr; im[a] += xi;
    }
  }
  if (inv) for (let i = 0; i < n; i++) { re[i] /= n; im[i] /= n; }
}
V.fft = fft;
const sineWin = n => { const w = new Float64Array(n); for (let i = 0; i < n; i++) w[i] = Math.sin(Math.PI * (i + .5) / n); return w; };

/* short-time Fourier processing: fn(re, im, re2, im2) edits each frame's spectrum (bins 0..n/2; the mirror half is filled in).
   With a second signal x2, its spectrum comes along in re2/im2 (the vocoder uses that). Sine windows in and out, overlap-added. */
async function stft(x, n, hop, fn, onProgress, x2) {
  const N = x.length, w = sineWin(n), H = n >> 1;
  const y = new Float32Array(N), ws = new Float32Array(N), re = new Float64Array(n), im = new Float64Array(n);
  const re2 = x2 ? new Float64Array(n) : null, im2 = x2 ? new Float64Array(n) : null;
  let t0 = performance.now(), f = 0;
  for (let s = -n + hop; s < N; s += hop, f++) {
    for (let i = 0; i < n; i++) { const j = s + i, ok = j >= 0 && j < N; re[i] = ok ? x[j] * w[i] : 0; im[i] = 0; if (x2) { re2[i] = ok ? x2[j] * w[i] : 0; im2[i] = 0; } }
    fft(re, im, false); if (x2) fft(re2, im2, false);
    fn(re, im, re2, im2, f);
    im[0] = 0; im[H] = 0;
    for (let k = 1; k < H; k++) { re[n - k] = re[k]; im[n - k] = -im[k]; }
    fft(re, im, true);
    for (let i = 0; i < n; i++) { const j = s + i; if (j >= 0 && j < N) { y[j] += re[i] * w[i]; ws[j] += w[i] * w[i]; } }
    if ((f & 31) == 31 && performance.now() - t0 > 25) { onProgress && onProgress(Math.max(0, s / N)); await yieldUI(); t0 = performance.now(); }
  }
  for (let i = 0; i < N; i++) y[i] = ws[i] > 1e-3 ? y[i] / ws[i] : 0;
  return y;
}

/* ---------- simple filters (RBJ biquads), run forward and backward so nothing moves in time ---------- */
function biq(type, f, Q, sr) {
  const w = 2 * Math.PI * Math.min(f, sr * .45) / sr, cw = Math.cos(w), a = Math.sin(w) / (2 * Q);
  let b0, b1, b2; const a0 = 1 + a, a1 = -2 * cw, a2 = 1 - a;
  if (type == 'hp') { b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = b0; }
  else if (type == 'notch') { b0 = 1; b1 = -2 * cw; b2 = 1; }
  else { b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = b0; }
  return [b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0];
}
function runBiq(x, c) { const [b0, b1, b2, a1, a2] = c; let z1 = 0, z2 = 0; for (let i = 0; i < x.length; i++) { const v = x[i], y = b0 * v + z1; z1 = b1 * v - a1 * y + z2; z2 = b2 * v - a2 * y; x[i] = y; } }
function filtfilt(x, cs) { for (const c of cs) runBiq(x, c); x.reverse(); for (const c of cs) runBiq(x, c); x.reverse(); }
V.filtfilt = filtfilt; V.biq = biq;

/* ---------- noise clean-up ---------- */
// power at one frequency over x[a .. a+n) (Goertzel), with a window
function goertzel(x, a, n, f, sr, w) { const k = 2 * Math.cos(2 * Math.PI * f / sr); let s1 = 0, s2 = 0; for (let i = 0; i < n; i++) { const s = x[a + i] * w[i] + k * s1 - s2; s2 = s1; s1 = s; } return s1 * s1 + s2 * s2 - k * s1 * s2; }
// mains hum: sharp lines at 50 Hz (Europe) or 60 Hz (the Americas) and their multiples. Looked for only where nobody sings
// (the count-in, or pauses at least 20 dB under the singing), and it has to show at two or more multiples in most of them,
// so a note held on 100 or 150 Hz is never taken for hum.
V.findHum = (x, sr, pre) => {
  const n = Math.round(sr * .3), w = new Float64Array(n); for (let i = 0; i < n; i++) w[i] = .5 - .5 * Math.cos(2 * Math.PI * i / n);
  const blocks = [], en = (s, a) => { let e = 0; for (let i = a; i < a + n; i += 4) e += s[i] * s[i]; return e; };
  if (pre && pre.length >= n) for (let a = 0; a + n <= pre.length && blocks.length < 5; a += n) blocks.push([pre, a]);
  if (blocks.length < 2 && x.length >= n * 2) {
    const cand = []; for (let a = 0; a + n <= x.length; a += Math.round(n / 3)) cand.push([en(x, a), a]);
    const loud = [...cand].sort((p, q) => p[0] - q[0])[Math.floor(cand.length * .8)][0];
    cand.sort((p, q) => p[0] - q[0]);
    for (const [e, a] of cand) { if (blocks.length >= 5 || e > loud * .01) break; if (blocks.every(([s, b]) => s != x || Math.abs(b - a) >= n)) blocks.push([x, a]); }
  }
  if (!blocks.length) return 0;
  // per multiple: how far the line stands above its neighbours, as the median over the quiet blocks
  const score = base => {
    const med = [];
    for (let h = 1; h <= 8 && base * h < sr / 2 - 50; h++) {
      const f = base * h, r = blocks.map(([s, a]) => { let nb = 0; for (const d of [-15, -11, 11, 15]) nb += goertzel(s, a, n, f + d, sr, w) / 4; return 10 * Math.log10((goertzel(s, a, n, f, sr, w) + 1e-20) / (nb + 1e-20)); });
      r.sort((p, q) => p - q); med.push({h, v:r[r.length >> 1]});
    }
    const hs = med.filter(m => m.v > 6).map(m => m.h), top = med.map(m => m.v).sort((p, q) => q - p);
    return {base, hs, v:hs.length >= 2 ? (top[0] + top[1] + top[2]) / 3 : 0};
  };
  const a = score(50), b = score(60), best = a.v > b.v ? a : b, other = a.v > b.v ? b : a;
  return best.v > 8 && best.v > other.v + 3 ? {base:best.base, hs:best.hs} : null;
};
// the noise print: what the room sounds like with nobody singing. Taken from the count-in if there was one, else from the
// pauses in the take, else estimated from the quietest moments of every frequency band.
V.noiseProfile = (x, sr, pre) => {
  const n = sr > 32000 ? 2048 : 1024, hop = n >> 1, H = n >> 1, w = sineWin(n); let W2 = 0; for (const v of w) W2 += v * v;
  const frames = s => { const out = []; if (!s) return out; for (let a = 0; a + n <= s.length; a += hop) { let e = 0; for (let i = 0; i < n; i++) { const v = s[a + i] * w[i]; e += v * v; } out.push({s, a, e}); } return out; };
  const fx = frames(x); if (fx.length < 2) return null;
  const fp = pre && pre.length >= n * 2 ? frames(pre) : [];
  const mean = a => a.reduce((s, f) => s + f.e, 0) / Math.max(1, a.length);
  const byE = [...fx].sort((p, q) => p.e - q.e), loud = byE[Math.floor(byE.length * .85)].e || 1e-20;
  const quiet = byE.slice(0, Math.max(3, Math.floor(byE.length * .1))), qE = mean(quiet);
  const pq = [...fp].sort((p, q) => p.e - q.e).slice(0, Math.max(2, fp.length >> 1)), pE = mean(pq);
  const spec = (f, out) => { const re = new Float64Array(n), im = new Float64Array(n); for (let i = 0; i < n; i++) re[i] = f.s[f.a + i] * w[i]; fft(re, im, false); for (let k = 0; k <= H; k++) out[k] = re[k] * re[k] + im[k] * im[k]; return out; };
  let pick, src, conf = 1;
  if (pq.length >= 2 && pE <= Math.max(qE * 4, loud * 1e-4)) { pick = pq; src = 'count-in'; }
  else if (qE < loud * .03) { pick = quiet; src = 'pauses'; }
  const psd = new Float64Array(H + 1), tmp = new Float64Array(H + 1);
  if (pick) { for (const f of pick) { spec(f, tmp); for (let k = 0; k <= H; k++) psd[k] += tmp[k] / pick.length; } }
  else {
    // no pauses: the 20th percentile of each band over the take (scaled up, since noise is spread around its average), then a
    // running median across bands, which drops the voice's harmonics and keeps the smooth noise floor under them
    src = 'estimate'; conf = .5;
    const step = Math.max(1, Math.floor(fx.length / 240)), cols = [];
    for (let i = 0; i < fx.length; i += step) cols.push(spec(fx[i], new Float64Array(H + 1)));
    const col = new Float64Array(cols.length), p20 = new Float64Array(H + 1), win = [];
    for (let k = 0; k <= H; k++) { for (let j = 0; j < cols.length; j++) col[j] = cols[j][k]; col.sort(); p20[k] = col[Math.floor(cols.length * .2)] * 4.5; }
    for (let k = 0; k <= H; k++) { win.length = 0; for (let j = Math.max(0, k - 8); j <= Math.min(H, k + 8); j++) win.push(p20[j]); win.sort((a, b) => a - b); psd[k] = win[win.length >> 1]; }
  }
  // smooth across neighbouring bands so a few frames give a steady print
  const sm = Float64Array.from(psd); for (let k = 1; k < H; k++) sm[k] = (psd[k - 1] + 2 * psd[k] + psd[k + 1]) / 4;
  const e = pick ? mean(pick) : sm.reduce((a, v) => a + v, 0) / n;
  return {n, psd:sm, conf, src, db:Math.max(-120, 10 * Math.log10(e / W2 + 1e-14))};
};
// spectral noise reduction: a Wiener gain per band with a decision-directed estimate (smooth, few "musical" artefacts),
// a floor so it never pumps to silence, and an optional gate that turns down the gaps between phrases
V.denoise = (x, sr, prof, o, onProgress) => {
  const n = prof.n, hop = n >> 2, H = n >> 1, amt = o.amt ?? .6, gate = o.gate || 0;
  const floor = Math.pow(10, -amt * 30 * prof.conf / 20), mul = Math.pow(10, (-3 + 12 * (o.sens ?? .5)) / 10);
  const Nk = new Float64Array(H + 1); let NT = 0; for (let k = 0; k <= H; k++) { Nk[k] = Math.max(prof.psd[k] * mul, 1e-14); if (k >= 2) NT += Nk[k]; }
  const G = new Float64Array(H + 1).fill(1), gam = new Float64Array(H + 1).fill(1), Gs = new Float64Array(H + 1).fill(1), g1 = new Float64Array(H + 1);
  const gthr = Math.pow(10, (4 + 8 * gate) / 10), gdepth = Math.pow(10, -gate * 40 / 20), holdF = Math.ceil(.18 * sr / hop);
  let hold = 0, gg = 1;
  return stft(x, n, hop, (re, im) => {
    let PT = 0;
    for (let k = 0; k <= H; k++) {
      const P = re[k] * re[k] + im[k] * im[k], gm = P / Nk[k], xi = .96 * G[k] * G[k] * gam[k] + .04 * Math.max(gm - 1, 0);
      let g = xi / (1 + xi); if (g < floor) g = floor;
      G[k] = g; gam[k] = Math.min(gm, 1e6); if (k >= 2) PT += P;
    }
    for (let k = 0; k <= H; k++) g1[k] = .25 * G[Math.max(0, k - 1)] + .5 * G[k] + .25 * G[Math.min(H, k + 1)];
    for (let k = 0; k <= H; k++) Gs[k] = g1[k] > Gs[k] ? g1[k] : Gs[k] + (g1[k] - Gs[k]) * .55;
    if (gate > 0) { if (PT > NT * gthr) hold = holdF; else if (hold > 0) hold--; const tg = hold > 0 ? 1 : gdepth; gg += (tg - gg) * (tg > gg ? .85 : .3); }
    for (let k = 0; k <= H; k++) { const g = Gs[k] * gg; re[k] *= g; im[k] *= g; }
  }, onProgress);
};
// the whole clean-up: DC, low cut (rumble, handling noise), hum notches, then noise reduction with the take's own noise print
// o: {amt, sens, gate, low (Hz, 0 = off), hum ('auto' | 'off' | 50 | 60)}; pre: room sound recorded during the count-in
V.clean = async (x, sr, pre, o, onProgress) => {
  const y = Float32Array.from(x), p = pre && pre.length > sr * .1 ? Float32Array.from(pre) : null;
  for (const s of [y, p]) { if (!s) continue; let m = 0; for (let i = 0; i < s.length; i++) m += s[i]; m /= s.length; if (Math.abs(m) > 1e-6) for (let i = 0; i < s.length; i++) s[i] -= m; }
  // hum: the multiples that were found (auto), or all of them up to 8x when the user picks 50 or 60 Hz
  const found = o.hum == 'auto' ? V.findHum(y, sr, p) : +o.hum ? {base:+o.hum, hs:[1, 2, 3, 4, 5, 6, 7, 8]} : null, hum = found ? found.base : 0, cs = [];
  if (o.low > 0) cs.push(biq('hp', o.low, Math.SQRT1_2, sr));
  if (found) for (const h of found.hs) if (h * hum < sr / 2 - 100) cs.push(biq('notch', h * hum, h * hum / 4, sr));
  if (cs.length) { filtfilt(y, cs); if (p) filtfilt(p, cs); }
  const prof = V.noiseProfile(y, sr, p), info = {db:prof ? Math.round(prof.db) : -120, src:prof ? prof.src : 'none', hum};
  if (!prof || !((o.amt ?? .6) > 0 || o.gate > 0) || prof.db < -96) return {y, info};
  const z = await V.denoise(y, sr, prof, o, onProgress);
  return {y:z, info};
};

/* ---------- pitch tracking ---------- */
// resample to 16 kHz for analysis (a short box filter first keeps the highs from folding back)
function to16k(x, sr) {
  const R = 16000, step = sr / R, n = Math.floor(x.length / step), y = new Float32Array(n), w = Math.max(1, Math.round(step));
  for (let i = 0; i < n; i++) {
    const p = i * step, a = Math.floor(p); let s = 0, k = 0;
    for (let j = a - (w >> 1); j <= a + (w >> 1); j++) if (j >= 0 && j < x.length) { s += x[j]; k++; }
    y[i] = k ? s / k : 0;
  }
  return y;
}
// YIN: f0 (Hz, 0 = unvoiced), confidence and loudness every 10 ms
V.analyze = async (x, sr, onProgress) => {
  const R = 16000, y = to16k(x, sr), hop = 160, W = 320, minLag = Math.floor(R / 1050), maxLag = Math.floor(R / 62);
  const nF = Math.max(1, Math.floor(y.length / hop)), f0 = new Float32Array(nF), conf = new Float32Array(nF), rms = new Float32Array(nF);
  const d = new Float64Array(maxLag + 2);
  let t0 = performance.now();
  for (let f = 0; f < nF; f++) {
    const s0 = f * hop - (W >> 1);
    let e = 0; for (let j = 0; j < W; j++) { const v = y[s0 + j] || 0; e += v * v; }
    rms[f] = Math.sqrt(e / W);
    if (s0 < 0 || s0 + W + maxLag >= y.length || rms[f] < 1e-4) { f0[f] = 0; continue; }
    d[0] = 0;
    let run = 0, best = -1;
    for (let tau = 1; tau <= maxLag; tau++) {
      let acc = 0;
      for (let j = 0; j < W; j++) { const q = y[s0 + j] - y[s0 + j + tau]; acc += q * q; }
      run += acc; d[tau] = run > 0 ? acc * tau / run : 1; // cumulative mean normalised difference
    }
    for (let tau = minLag; tau < maxLag; tau++) if (d[tau] < .15 && d[tau] <= d[tau + 1]) { best = tau; break; }
    if (best < 0) { let m = 1e9; for (let tau = minLag; tau < maxLag; tau++) if (d[tau] < m) { m = d[tau]; best = tau; } if (m > .35) best = -1; }
    if (best > 0) {
      const a = d[best - 1], b = d[best], c = d[best + 1], den = a - 2 * b + c, sh = den ? .5 * (a - c) / den : 0;
      f0[f] = R / (best + B.clamp(sh, -.5, .5)); conf[f] = 1 - b;
    }
    if (f % 200 == 199 && performance.now() - t0 > 25) { onProgress && onProgress(f / nF); await yieldUI(); t0 = performance.now(); }
  }
  // quiet frames are unvoiced; then a median clean-up removes single-frame octave slips
  let mx = 0; for (let i = 0; i < nF; i++) mx = Math.max(mx, rms[i]);
  for (let i = 0; i < nF; i++) if (rms[i] < mx * .02 || conf[i] < .55) f0[i] = 0;
  const out = f0.slice();
  for (let i = 0; i < nF; i++) {
    if (!f0[i]) continue;
    const nb = []; let close = 0;
    for (let j = i - 3; j <= i + 3; j++) if (f0[j]) { nb.push(f0[j]); if (j != i && Math.abs(Math.log2(f0[j] / f0[i])) < .25) close++; }
    nb.sort((p, q) => p - q); const med = nb[nb.length >> 1], r = f0[i] / med;
    if (r > 1.8 && r < 2.2) out[i] = f0[i] / 2; else if (r > .45 && r < .56) out[i] = f0[i] * 2;
    // isolated blips, and one- or two-frame jumps that no neighbour agrees with (a real leap has its own note's frames beside it)
    else if (nb.length < 3 || (close < 2 && Math.abs(Math.log2(r)) > .3)) out[i] = 0;
  }
  // bridge tiny unvoiced gaps inside a held note
  for (let i = 1; i < nF - 2; i++) if (!out[i] && out[i - 1]) { let j = i; while (j < nF && !out[j] && j - i < 3) j++; if (j < nF && out[j] && j - i < 3 && Math.abs(Math.log2(out[j] / out[i - 1])) < .1) for (let k = i; k < j; k++) out[k] = out[i - 1]; }
  onProgress && onProgress(1);
  return {hop:.01, f0:out, conf, rms};
};
V.midi = f => 69 + 12 * Math.log2(f / 440);
V.hz = m => 440 * Math.pow(2, (m - 69) / 12);

/* ---------- the key of a vocal: which notes it spends its time on, matched against major and minor key profiles ---------- */
const KK = {major:[6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88], minor:[6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17]};
V.detectKey = (ans, prefer) => {
  const h = new Float64Array(12); let n = 0;
  for (const an of ans) for (let i = 0; i < an.f0.length; i++) if (an.f0[i]) { const m = V.midi(an.f0[i]), r = Math.round(m); h[((r % 12) + 12) % 12] += (an.conf[i] || .8) * Math.max(0, 1 - Math.abs(m - r) * 1.6); n++; }
  if (n < 30) return null;
  const corr = (a, b) => { const ma = a.reduce((s, v) => s + v, 0) / 12, mb = b.reduce((s, v) => s + v, 0) / 12; let num = 0, da = 0, db = 0; for (let i = 0; i < 12; i++) { num += (a[i] - ma) * (b[i] - mb); da += (a[i] - ma) ** 2; db += (b[i] - mb) ** 2; } return da && db ? num / Math.sqrt(da * db) : 0; };
  const res = [];
  for (const scale of ['major', 'minor']) for (let key = 0; key < 12; key++) res.push({key, scale, r:corr(h, Array.from({length:12}, (_, pc) => KK[scale][((pc - key) % 12 + 12) % 12]))});
  res.sort((a, b) => b.r - a.r);
  // a melody often fits two keys with the same notes: if the song's key is a close second, go with the song
  if (prefer) { const i = res.findIndex(x => x.key == prefer.key && x.scale == prefer.scale); if (i > 0 && res[0].r - res[i].r < .08) res.unshift(res.splice(i, 1)[0]); }
  return {key:res[0].key, scale:res[0].scale, r:+res[0].r.toFixed(3), alt:res[1]};
};

/* ---------- the pitch-shift curve: auto-tune, note edits, robot, vibrato and the global pitch, in semitones per 10 ms frame ---------- */
// tune: {on, speed (s), amt, human, flex, natvib}; mask: 12 booleans (allowed pitch classes); fx: {pitch, robot, vib, vibRate};
// edits: [{a, b, d}] moves frames a..b by d semitones (notes dragged in the pitch graph)
V.shiftCurve = (an, tune, mask, fx = {}, edits) => {
  const n = an.f0.length, hop = an.hop, out = new Float32Array(n), target = new Float32Array(n), note = new Float32Array(n);
  const ok = m => mask[((Math.round(m) % 12) + 12) % 12];
  const near = x => { const r = Math.round(x); for (let k = 0; k <= 6; k++) { if (ok(r + k) && ok(r - k)) return Math.abs(r + k - x) < Math.abs(r - k - x) ? r + k : r - k; if (ok(r + k)) return r + k; if (ok(r - k)) return r - k; } return r; };
  const tOn = !!(tune && tune.on), amt = tOn ? tune.amt ?? 1 : 0, nv = tOn ? tune.natvib ?? 1 : 1, flex = tOn ? tune.flex || 0 : 0, z = .55 - .45 * flex;
  // the sung pitch, and its centre: the note without its vibrato and wobble (a ±90 ms average over the same note's frames)
  const m = new Float32Array(n).fill(NaN), c = new Float32Array(n).fill(NaN);
  for (let i = 0; i < n; i++) if (an.f0[i]) m[i] = V.midi(an.f0[i]);
  for (let i = 0; i < n; i++) { if (m[i] !== m[i]) continue; let s = 0, k = 0; for (let j = Math.max(0, i - 9); j <= Math.min(n - 1, i + 9); j++) { const v = m[j]; if (v === v && Math.abs(v - m[i]) < 1.5) { s += v; k++; } } c[i] = s / k; }
  const ed = new Float32Array(n);
  if (edits) for (const e of edits) for (let i = Math.max(0, e.a); i <= Math.min(n - 1, e.b); i++) ed[i] += e.d;
  // the robot sings one note: the allowed note nearest the middle of the take
  const cs0 = []; for (let i = 0; i < n; i++) if (c[i] === c[i]) cs0.push(c[i]);
  cs0.sort((a, b) => a - b);
  const robotNote = cs0.length ? near(cs0[cs0.length >> 1]) : 60;
  let prev = null, stable = 0, cs = 0, wasVoiced = false, vibT = 0, edS = 0;
  const robot = fx.robot || 0, vib = fx.vib || 0, vr = fx.vibRate || 5.5, gp = fx.pitch || 0;
  for (let i = 0; i < n; i++) {
    if (m[i] !== m[i]) { cs *= .7; prev = null; stable = 0; wasVoiced = false; vibT = 0; target[i] = NaN; note[i] = NaN; out[i] = gp + ed[i]; continue; }
    const mi = m[i], ci = c[i], d = mi - ci;
    let sh = 0, tg;
    if (tOn) {
      tg = near(ci);
      if (prev != null && ok(prev) && Math.abs(ci - prev) < .72) tg = prev; // a little stickiness so wobbles don't flip notes
      stable = tg === prev ? stable + hop : 0; prev = tg;
      // flex-tune: notes sung far from the scale note on purpose (slides, blue notes) are left alone
      const w = flex ? B.clamp(1 - (Math.abs(tg - ci) - z) / .15, 0, 1) : 1;
      const tau = Math.max(0, tune.speed) + (tune.human || 0) * .3 * Math.min(1, stable / .25);
      const corr = (tg - ci) * w, k = tau <= .001 ? 1 : 1 - Math.exp(-hop / tau);
      cs = wasVoiced ? cs + (corr - cs) * k : (tau <= .001 ? corr : corr * .35);
      // natural vibrato: 0 flattens the singer's own vibrato, 1 keeps it, 2 doubles it
      sh = (cs + (nv - 1) * d) * amt;
      target[i] = tg + ed[i];
    } else { tg = Math.round(ci); stable = prev != null && Math.abs(ci - prev) < .5 ? stable + hop : 0; prev = tg; target[i] = NaN; }
    edS = wasVoiced ? edS + (ed[i] - edS) * .6 : ed[i];
    sh += edS;
    note[i] = (robot > .5 ? robotNote : tg) + ed[i];
    if (robot) sh = sh * (1 - robot) + (robotNote + ed[i] - mi) * robot;
    if (vib) { vibT += hop; const ramp = B.clamp((stable - .12) / .2, 0, 1); sh += Math.sin(2 * Math.PI * vr * vibT) * .55 * vib * ramp; }
    out[i] = sh + gp; wasVoiced = true;
  }
  return {shift:out, target, note, center:c};
};
// the notes of a curve, for the pitch graph's note editing: runs of frames on one note, at least 50 ms long
V.segments = curve => {
  const segs = [], N = curve.note, n = N.length; let i = 0;
  while (i < n) { const v = N[i]; if (v !== v) { i++; continue; } let j = i; while (j + 1 < n && N[j + 1] === v) j++; if (j - i >= 4) segs.push({a:i, b:j, n:v}); i = j + 1; }
  return segs;
};

/* ---------- TD-PSOLA: change pitch (shift curve, semitones) and formants (constant ratio) ---------- */
V.psola = (x, sr, an, shift, formant = 1) => {
  const N = x.length, hopS = an.hop * sr, nF = an.f0.length, uvP = Math.round(sr * .005);
  const f0At = i => { const f = Math.min(nF - 1, Math.max(0, Math.floor(i / hopS))); return an.f0[f]; };
  const shAt = i => { const p = i / hopS, f = Math.min(nF - 1, Math.max(0, Math.floor(p))), g = Math.min(nF - 1, f + 1), u = p - f; return shift[f] * (1 - u) + shift[g] * u; };
  // analysis marks: one per pitch period in voiced parts (nudged onto waveform peaks), every 5 ms elsewhere
  const marks = [], per = [], voi = [];
  let t = 0, lastV = -1e9;
  while (t < N) {
    const f = f0At(t);
    if (f > 0) {
      const P = sr / f;
      let m = Math.round(t);
      if (t - lastV > P * 1.5) { // first period of a voiced stretch: find the strongest peak
        let best = m, bv = -1; for (let j = m; j < Math.min(N, m + P); j++) { const v = Math.abs(x[j]); if (v > bv) { bv = v; best = j; } } m = best;
      } else { // later periods: stay close to one period after the last mark
        let best = m, bv = -1, r = Math.round(P * .2); for (let j = Math.max(0, m - r); j <= Math.min(N - 1, m + r); j++) { const v = Math.abs(x[j]); if (v > bv) { bv = v; best = j; } } m = best;
      }
      marks.push(m); per.push(P); voi.push(1); lastV = m; t = m + P;
    } else { marks.push(Math.round(t)); per.push(uvP); voi.push(0); t += uvP; }
  }
  const y = new Float32Array(N), ws = new Float32Array(N);
  if (!marks.length) return x.slice();
  let to = marks[0], k = 0;
  while (to < N) {
    while (k + 1 < marks.length && Math.abs(marks[k + 1] - to) <= Math.abs(marks[k] - to)) k++;
    const m = marks[k], P = per[k], v = voi[k];
    const ratio = v ? Math.pow(2, shAt(to) / 12) : 1, Pout = P / ratio;
    // a grain of two periods around the mark, read faster or slower to move the formants
    const H = Math.max(P, Pout) / formant, h = Math.max(2, Math.round(H));
    for (let j = -h; j <= h; j++) {
      const o = Math.round(to) + j; if (o < 0 || o >= N) continue;
      const src = m + j * formant, a = Math.floor(src); if (a < 0 || a + 1 >= N) continue;
      const w = .5 + .5 * Math.cos(Math.PI * j / (h + 1)), s = x[a] + (x[a + 1] - x[a]) * (src - a);
      y[o] += s * w; ws[o] += w;
    }
    to += Math.max(1, Pout);
  }
  for (let i = 0; i < N; i++) y[i] = ws[i] > .05 ? y[i] / Math.max(ws[i], .55) : 0;
  return y;
};

/* ---------- breaths: stretches with no pitch that are clearly above the silence but well below the singing, turned down.
   Anything within 60 ms of a sung note is left alone, so consonants (s, t, f) stay. ---------- */
V.breaths = (x, sr, an, amt) => {
  const nF = an.f0.length, hopS = an.hop * sr, vr = []; let mx = 0;
  for (let i = 0; i < nF; i++) { if (an.f0[i]) vr.push(an.rms[i]); mx = Math.max(mx, an.rms[i]); }
  if (vr.length < 10 || !(amt > 0)) return x;
  vr.sort((a, b) => a - b); const med = vr[vr.length >> 1], guard = 6;
  const dist = new Int32Array(nF); let last = -1e6;
  for (let i = 0; i < nF; i++) { if (an.f0[i]) last = i; dist[i] = i - last; }
  last = 1e6; for (let i = nF - 1; i >= 0; i--) { if (an.f0[i]) last = i; dist[i] = Math.min(dist[i], last - i); }
  const isB = new Uint8Array(nF); for (let i = 0; i < nF; i++) isB[i] = !an.f0[i] && dist[i] > guard && an.rms[i] > mx * .004 && an.rms[i] < med * .5 ? 1 : 0;
  const gf = new Float32Array(nF).fill(1), low = 1 - amt * .92;
  for (let i = 0; i < nF;) { if (!isB[i]) { i++; continue; } let j = i; while (j + 1 < nF && isB[j + 1]) j++; if (j - i >= 11) for (let k = i; k <= j; k++) gf[k] = low; i = j + 1; }
  const g2 = gf.slice(); for (let i = 1; i < nF - 1; i++) g2[i] = (gf[i - 1] + gf[i] + gf[i + 1]) / 3;
  const y = new Float32Array(x.length);
  for (let i = 0; i < x.length; i++) { const p = i / hopS, f = Math.min(nF - 1, Math.floor(p)), g = Math.min(nF - 1, f + 1), u = p - f; y[i] = x[i] * (g2[f] * (1 - u) + g2[g] * u); }
  return y;
};

/* ---------- whisper: keep the voice's tone but throw away its pitch (random phases) ---------- */
V.whisper = (x, onProgress) => {
  const n = 1024, H = n >> 1, cum = new Float64Array(H + 2), mag = new Float64Array(H + 1), SM = 5, r = rng(11);
  return stft(x, n, 256, (re, im) => {
    // smooth the spectrum across ~400 Hz so the voice's harmonics (its pitch) melt into its tone colour
    for (let i = 0; i <= H; i++) mag[i] = Math.hypot(re[i], im[i]);
    cum[0] = 0; for (let i = 0; i <= H; i++) cum[i + 1] = cum[i] + mag[i];
    for (let i = 0; i <= H; i++) { const a = Math.max(0, i - SM), z = Math.min(H, i + SM), m = (cum[z + 1] - cum[a]) / (z - a + 1), ph = r() * 2 * Math.PI; re[i] = m * Math.cos(ph); im[i] = m * Math.sin(ph); }
  }, onProgress);
};

/* ---------- vocoder: the voice's tone colour played by a synth that follows the tuned melody (a saw, with a softer one an octave down);
   where nothing is sung the synth turns to hiss, so consonants come through ---------- */
const blep = (t, dt) => { if (t < dt) { t /= dt; return t + t - t * t - 1; } if (t > 1 - dt) { t = (t - 1) / dt; return t * t + t + t + 1; } return 0; };
V.vocoder = (y, sr, an, shift, onProgress) => {
  const N = y.length, hopS = an.hop * sr, nF = an.f0.length, car = new Float32Array(N), r = rng(7);
  const ft = new Float32Array(nF); for (let f = 0; f < nF; f++) ft[f] = an.f0[f] ? an.f0[f] * Math.pow(2, shift[f] / 12) : 0;
  let p1 = 0, p2 = 0, vs = 0, fr = 220;
  for (let i = 0; i < N; i++) {
    const f = Math.min(nF - 1, Math.floor(i / hopS)), f0 = ft[f];
    if (f0) fr += (f0 - fr) * .02;
    vs += ((f0 ? 1 : 0) - vs) * .004;
    const d1 = Math.min(.45, fr / sr), d2 = d1 / 2;
    p1 += d1; if (p1 >= 1) p1 -= 1; p2 += d2; if (p2 >= 1) p2 -= 1;
    car[i] = ((2 * p1 - 1 - blep(p1, d1)) + .3 * (2 * p2 - 1 - blep(p2, d2))) * vs + (r() * 2 - 1) * (1 - vs) * .7;
  }
  const n = sr > 32000 ? 1024 : 512, H = n >> 1, SM = Math.max(2, Math.round(260 / (sr / n))), cv = new Float64Array(H + 2), cc = new Float64Array(H + 2);
  return stft(car, n, n >> 2, (re, im, re2, im2) => {
    cv[0] = 0; cc[0] = 0;
    for (let i = 0; i <= H; i++) { cv[i + 1] = cv[i] + Math.hypot(re2[i], im2[i]); cc[i + 1] = cc[i] + Math.hypot(re[i], im[i]); }
    for (let i = 0; i <= H; i++) { const a = Math.max(0, i - SM), z = Math.min(H, i + SM), g = (cv[z + 1] - cv[a]) / ((cc[z + 1] - cc[a]) + 1e-9); re[i] *= g; im[i] *= g; }
  }, onProgress, y);
};

/* ---------- harmony: a voice a scale step (or a fixed interval) away from the note being sung ---------- */
const H_STEPS = {'+3':2, '+4':3, '+5':4, '+6':5, '-3':-2, '-4':-3, '-5':-4, '-6':-5}, H_SEMI = {'+3':4, '+4':5, '+5':7, '+6':9, '+8':12, '-3':-3, '-4':-5, '-5':-7, '-6':-8, '-8':-12};
V.HARM = Object.keys(H_SEMI);
V.harmInterval = (note, code, mask) => {
  if (H_SEMI[code] == null) return 0;
  const all = mask.every(Boolean), ok = m => mask[((m % 12) + 12) % 12];
  if (code[1] == '8' || all) return H_SEMI[code];
  let base = Math.round(note); for (let k = 0; k <= 6; k++) { if (ok(base + k)) { base += k; break; } if (ok(base - k)) { base -= k; break; } }
  let x = base; const steps = H_STEPS[code], d = Math.sign(steps);
  for (let c = 0; c < Math.abs(steps);) { x += d; if (ok(x)) c++; }
  return x - base;
};

/* ---------- the whole offline part of a vocal ---------- */
// s: {tune, fx, harm, clean}; returns mono y, or y (left) and y2 (right) when harmony voices are on
V.process = async (x, sr, an, s, mask, onProgress, edits) => {
  const fx = s.fx || {}, h = s.harm || {}, cl = s.clean || {}, say = (label, p) => onProgress && onProgress(label, p);
  if (cl.on && cl.breath > 0) x = V.breaths(x, sr, an, cl.breath);
  const curve = V.shiftCurve(an, s.tune, mask, fx, edits), {shift} = curve, formant = Math.pow(2, (fx.formant || 0) / 12);
  say('Tuning', null);
  let y = V.psola(x, sr, an, shift, formant);
  const layer = (dv, g) => { const v = V.psola(x, sr, an, shift.map(q => q + dv), formant); for (let i = 0; i < y.length; i++) y[i] += v[i] * g; };
  if (fx.octave > 0) layer(-12, fx.octave * .75);
  if (fx.octup > 0) layer(12, fx.octup * .6);
  // vocoder and whisper replace part of the voice, at the same loudness
  const blend = async (w, a) => { let e1 = 0, e2 = 0; for (let i = 0; i < y.length; i += 4) { e1 += y[i] * y[i]; e2 += w[i] * w[i]; } const g = e2 > 0 ? Math.sqrt(e1 / e2) * .9 : 1; for (let i = 0; i < y.length; i++) y[i] = y[i] * (1 - a) + w[i] * g * a; };
  if (fx.vocoder > 0) { await yieldUI(); await blend(await V.vocoder(y, sr, an, shift, p => say('Vocoding', p)), fx.vocoder); }
  if (fx.whisper > 0) { await yieldUI(); await blend(await V.whisper(y, p => say('Whispering', p)), fx.whisper); }
  let y2 = null;
  const voices = [h.a, h.b].filter(c => c && H_SEMI[c] != null);
  if (voices.length) {
    // each voice is sung twice (a little early or late, slightly off pitch, a touch different in size), one copy left, one right
    say('Singing harmonies', null);
    const L = Float32Array.from(y), R = Float32Array.from(y), lvl = h.level ?? .55, wd = h.width ?? .7, loose = h.loose ?? .35, n = shift.length;
    const pan = p => [Math.cos((p + 1) * Math.PI / 4), Math.sin((p + 1) * Math.PI / 4)];
    let vi = 0;
    for (const code of voices) {
      const iv = new Float32Array(n); let cur = 0, have = false;
      for (let i = 0; i < n; i++) { const nt = curve.note[i]; if (nt === nt) { const t = V.harmInterval(nt, code, mask); cur = have ? cur + (t - cur) * .6 : t; have = true; } iv[i] = cur; }
      for (let cp = 0; cp < 2; cp++) {
        await yieldUI();
        const r = rng(101 + vi * 17 + cp * 5), hv = new Float32Array(n); let dv = 0, goal = 0;
        for (let i = 0; i < n; i++) { if (i % 25 == 0) goal = (r() * 2 - 1) * loose * .2; dv += (goal - dv) * .08; hv[i] = shift[i] + iv[i] + dv; }
        const v = V.psola(x, sr, an, hv, formant * Math.pow(2, (r() - .5) * loose * .9 / 12));
        const delay = Math.round(sr * (.006 + loose * (.012 + r() * .02))), side = (cp ? 1 : -1) * (vi ? -1 : 1) * (cp ? .6 + .4 * (voices.length == 1) : 1);
        const [gl, gr] = pan(B.clamp(side * wd, -1, 1)), g = lvl * .6 / Math.sqrt(voices.length);
        for (let i = delay; i < y.length; i++) { const s = v[i - delay] * g; L[i] += s * gl; R[i] += s * gr; }
      }
      vi++;
    }
    y = L; y2 = R;
  }
  // overlapping grains and layers can peak high: round off anything above 0.8 so it never clips
  for (const z of [y, y2]) if (z) for (let i = 0; i < z.length; i++) { const v = z[i], m = v < 0 ? -v : v; if (m > .8) z[i] = (v < 0 ? -1 : 1) * (.8 + .19 * Math.tanh((m - .8) / .19)); }
  return {y, y2, shift, target:curve.target, note:curve.note};
};
// is there any offline work to do, or can the (cleaned) take play as it is?
V.neutral = (s, edits) => {
  const fx = s.fx || {}, h = s.harm || {}, cl = s.clean || {};
  return !(s.tune && s.tune.on) && !fx.pitch && !fx.formant && !fx.robot && !fx.whisper && !fx.vocoder && !fx.octave && !fx.octup && !fx.vib &&
    H_SEMI[h.a] == null && H_SEMI[h.b] == null && !(cl.on && cl.breath > 0) && !(edits && edits.length);
};
})();
