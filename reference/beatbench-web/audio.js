/* Beatbench audio: voices, mixer graph with drive/width/sidechain, master clipper and width, groove, automation,
   live transport, and offline rendering for export. One graph builder serves both the live and the offline context. */
(() => {
const B = BB, A = B.audio = {};
let E = null, LIVE = null, voices = 0;

/* ---------- graph ---------- */
function bq(type, f, q = .7) { const x = E.ac.createBiquadFilter(); x.type = type; x.frequency.value = Math.min(f, 18000); x.Q.value = q; return x; }
function meterTap(node, size = 512) {
  const sp = E.ac.createChannelSplitter(2);
  node.connect(sp);
  return [0, 1].map(i => { const an = E.ac.createAnalyser(); an.fftSize = size; an.smoothingTimeConstant = 0; sp.connect(an, i); return an; });
}
function impulse(ac, sec) {
  const n = ac.sampleRate * sec | 0, b = ac.createBuffer(2, n, ac.sampleRate), fade = ac.sampleRate * .012;
  for (let c = 0; c < 2; c++) { const d = b.getChannelData(c); for (let i = 0; i < n; i++) d[i] = (Math.random() * 2 - 1) * Math.pow(1 - i / n, 2.6) * Math.min(1, i / fade); }
  return b;
}
const curveCache = {};
function driveCurve(d) {
  const key = Math.round(d * 200);
  if (curveCache[key]) return curveCache[key];
  const k = 1 + d * 24, n = 2048, c = new Float32Array(n), tk = Math.tanh(k);
  for (let i = 0; i < n; i++) { const x = i / (n - 1) * 2 - 1; c[i] = Math.tanh(k * x) / tk; }
  return curveCache[key] = c;
}
function clipCurve(mode) {
  const n = 4096, c = new Float32Array(n), ceil = .97;
  for (let i = 0; i < n; i++) { const x = i / (n - 1) * 2 - 1; c[i] = mode == 'hard' ? Math.max(-ceil, Math.min(ceil, x)) : ceil * Math.tanh(1.6 * x) / Math.tanh(1.6); }
  return c;
}
function build(ac, live) {
  const prev = E;
  const e = E = {ac, live, strips:{}, RT:{}, clipMode:''};
  e.masterIn = ac.createGain();
  const sp = ac.createChannelSplitter(2), mg = ac.createChannelMerger(2);
  e.mw = {LL:ac.createGain(), RL:ac.createGain(), LR:ac.createGain(), RR:ac.createGain()};
  e.masterIn.connect(sp);
  sp.connect(e.mw.LL, 0); sp.connect(e.mw.LR, 0); sp.connect(e.mw.RL, 1); sp.connect(e.mw.RR, 1);
  e.mw.LL.connect(mg, 0, 0); e.mw.RL.connect(mg, 0, 0); e.mw.LR.connect(mg, 0, 1); e.mw.RR.connect(mg, 0, 1);
  const glue = ac.createDynamicsCompressor();
  glue.threshold.value = -16; glue.ratio.value = 2.5; glue.attack.value = .012; glue.release.value = .2; glue.knee.value = 8;
  e.cpre = ac.createGain(); e.clipper = ac.createWaveShaper(); e.clipper.oversample = '4x';
  const lim = ac.createDynamicsCompressor();
  lim.threshold.value = -1.5; lim.ratio.value = 20; lim.attack.value = .002; lim.release.value = .08; lim.knee.value = 0;
  e.master = ac.createGain();
  mg.connect(glue); glue.connect(e.cpre); e.cpre.connect(e.clipper); e.clipper.connect(lim); lim.connect(e.master); e.master.connect(ac.destination);
  if (live) {
    e.mAn = meterTap(e.master, 2048);
    e.mSa = ac.createAnalyser(); e.mSa.fftSize = 2048; e.mSa.smoothingTimeConstant = .75; e.master.connect(e.mSa);
  }
  e.revIn = ac.createGain();
  const hp = bq('highpass', 220), lp = bq('lowpass', 6500), conv = ac.createConvolver(), rg = ac.createGain();
  conv.buffer = impulse(ac, 2.6); rg.gain.value = .9;
  e.revIn.connect(hp); hp.connect(lp); lp.connect(conv); conv.connect(rg); rg.connect(e.masterIn);
  e.dlyIn = ac.createGain();
  e.dly = ac.createDelay(2);
  const fb = ac.createGain(), dlp = bq('lowpass', 3200), dout = ac.createGain();
  fb.gain.value = .38; dout.gain.value = .7;
  e.dlyIn.connect(e.dly); e.dly.connect(dlp); dlp.connect(fb); fb.connect(e.dly); dlp.connect(dout); dout.connect(e.masterIn);
  e.noiseBuf = ac.createBuffer(1, ac.sampleRate * 2, ac.sampleRate);
  const nd = e.noiseBuf.getChannelData(0);
  for (let i = 0; i < nd.length; i++) nd[i] = Math.random() * 2 - 1;
  E = prev || e;
  return e;
}
function setDrive(s, d) {
  if (Math.abs(d - s.drvV) < .004) return;
  s.drvV = d; s.drv.curve = d < .01 ? null : driveCurve(d); s.base = 1 / (1 + 1.1 * d);
}
function strip(ch) {
  let s = E.strips[ch.id];
  if (s) return s;
  const ac = E.ac;
  s = {in:ac.createGain(), lo:bq('lowshelf', 180), mid:bq('peaking', 1100, .8), hi:bq('highshelf', 5200), drv:ac.createWaveShaper(), dk:ac.createGain(),
       st:ac.createGain(), sp:ac.createChannelSplitter(2), mg:ac.createChannelMerger(2), hz:ac.createDelay(.05), pan:ac.createStereoPanner(), out:ac.createGain(), rs:ac.createGain(), ds:ac.createGain(), drvV:-1, base:1};
  s.drv.oversample = '2x';
  // st makes everything two channels (a mono sound is copied to both), so stereo vocals (harmonies, the doubler) stay stereo;
  // the right side can then be delayed a little for width
  s.st.channelCount = 2; s.st.channelCountMode = 'explicit'; s.st.channelInterpretation = 'speakers';
  s.in.connect(s.lo); s.lo.connect(s.mid); s.mid.connect(s.hi); s.hi.connect(s.drv); s.drv.connect(s.dk);
  s.dk.connect(s.st); s.st.connect(s.sp); s.sp.connect(s.mg, 0, 0); s.sp.connect(s.hz, 1); s.hz.connect(s.mg, 0, 1);
  s.mg.connect(s.pan); s.pan.connect(s.out); s.out.connect(E.masterIn);
  s.out.connect(s.rs); s.rs.connect(E.revIn); s.out.connect(s.ds); s.ds.connect(E.dlyIn);
  if (E.live) { s.an = meterTap(s.out); s.sa = ac.createAnalyser(); s.sa.fftSize = 2048; s.sa.smoothingTimeConstant = .75; s.out.connect(s.sa); }
  E.strips[ch.id] = s;
  return s;
}
const audible = (ch, solo) => !ch.mute && (!solo || ch.solo);
// the live half of a vocal track's voice changer: compressor, de-esser, radio, growl, crush, ring modulator, stereo doubler, tone and air
function vchain(ch) {
  const s = strip(ch); if (s.v) return s.v;
  const ac = E.ac, g = () => ac.createGain(), BW = -3.0103, v = {in:g(), comp:ac.createDynamicsCompressor(), mk:g(),
    dsL1:bq('lowpass', 6200, BW), dsL2:bq('lowpass', 6200, BW), dsH1:bq('highpass', 6200, BW), dsH2:bq('highpass', 6200, BW), dsG:g(), dsRect:ac.createWaveShaper(), dsEnv:bq('lowpass', 28, BW), dsAmp:g(), dsCurve:ac.createWaveShaper(), dsOut:g(),
    rDry:g(), rWet:g(), rHp:bq('highpass', 520, .8), rLp:bq('lowpass', 2900, .9), rOut:g(),
    gDry:g(), gWet:g(), gSh:ac.createWaveShaper(), gLp:bq('lowpass', 5200), gOut:g(), cDry:g(), cWet:g(), cSh:ac.createWaveShaper(), cLp:bq('lowpass', 9000), cOut:g(),
    aDry:g(), aWet:g(), rm:g(), osc:ac.createOscillator(), aOut:g(),
    d1:ac.createDelay(.06), d2:ac.createDelay(.06), dM:ac.createChannelMerger(2), dW:g(), l1:ac.createOscillator(), l2:ac.createOscillator(), l1g:g(), l2g:g(),
    tLo:bq('lowshelf', 350), tHi:bq('highshelf', 3200), air:bq('highshelf', 10000, .6), out:g(), key:'', ck:'', dk:''};
  v.comp.knee.value = 10; v.comp.attack.value = .004; v.comp.release.value = .14;
  v.gSh.oversample = '2x'; v.rm.gain.value = 0; v.osc.type = 'sine'; v.osc.connect(v.rm.gain); v.osc.start();
  v.l1.frequency.value = .63; v.l2.frequency.value = .81; v.l1g.gain.value = .0016; v.l2g.gain.value = .0019; v.d1.delayTime.value = .013; v.d2.delayTime.value = .021;
  v.l1.connect(v.l1g); v.l1g.connect(v.d1.delayTime); v.l2.connect(v.l2g); v.l2g.connect(v.d2.delayTime); v.l1.start(); v.l2.start();
  // de-esser: the band above ~6 kHz is split off and turned down by its own level (a rectifier and a slow filter follow it)
  const rect = new Float32Array(1025); for (let i = 0; i < 1025; i++) rect[i] = Math.abs(i / 512 - 1);
  v.dsRect.curve = rect; v.dsAmp.gain.value = 8; v.dsG.gain.value = 0;
  v.in.connect(v.comp); v.comp.connect(v.mk);
  v.mk.connect(v.dsL1); v.dsL1.connect(v.dsL2); v.dsL2.connect(v.dsOut);
  v.mk.connect(v.dsH1); v.dsH1.connect(v.dsH2); v.dsH2.connect(v.dsG); v.dsG.connect(v.dsOut);
  v.dsH2.connect(v.dsRect); v.dsRect.connect(v.dsEnv); v.dsEnv.connect(v.dsAmp); v.dsAmp.connect(v.dsCurve); v.dsCurve.connect(v.dsG.gain);
  v.dsOut.connect(v.rDry); v.dsOut.connect(v.rHp); v.rHp.connect(v.rLp); v.rLp.connect(v.rWet); v.rDry.connect(v.rOut); v.rWet.connect(v.rOut);
  v.rOut.connect(v.gDry); v.rOut.connect(v.gSh); v.gSh.connect(v.gLp); v.gLp.connect(v.gWet); v.gDry.connect(v.gOut); v.gWet.connect(v.gOut);
  v.gOut.connect(v.cDry); v.gOut.connect(v.cSh); v.cSh.connect(v.cLp); v.cLp.connect(v.cWet); v.cDry.connect(v.cOut); v.cWet.connect(v.cOut);
  v.cOut.connect(v.aDry); v.cOut.connect(v.rm); v.rm.connect(v.aWet); v.aDry.connect(v.aOut); v.aWet.connect(v.aOut);
  // the doubler: two slowly wandering copies, one on each side
  v.aOut.connect(v.tLo); v.aOut.connect(v.d1); v.aOut.connect(v.d2); v.d1.connect(v.dM, 0, 0); v.d2.connect(v.dM, 0, 1); v.dM.connect(v.dW); v.dW.connect(v.tLo);
  v.tLo.connect(v.tHi); v.tHi.connect(v.air); v.air.connect(v.out); v.out.connect(s.in);
  s.v = v; vset(ch, true); return v;
}
const growlCurve = k => { const n = 2048, c = new Float32Array(n), d = 1 + k * 30; for (let i = 0; i < n; i++) { const x = i / (n - 1) * 2 - 1; c[i] = Math.tanh(x * d) / Math.tanh(d); } return c; };
// bit crusher: the wave rounded to fewer levels (12 bits down to 4)
const vcrushCurve = k => { const n = 8192, c = new Float32Array(n), L = Math.pow(2, 11 - k * 8); for (let i = 0; i < n; i++) { const x = i / (n - 1) * 2 - 1; c[i] = Math.round(x * L) / L; } return c; };
// de-esser gain: 1 below the threshold, then a 4:1 reduction (at most -18 dB) of the sibilant band; the input is its level x8
const deessCurve = k => { const n = 1024, c = new Float32Array(n), T = .006 + (1 - k) * .05; for (let i = 0; i < n; i++) { const e = Math.max(0, i / (n - 1) * 2 - 1) / 8; c[i] = k <= 0 || e <= T ? 1 : Math.max(.125, Math.pow(T / e, .75)); } return c; };
B.vocBypass = false;
function vset(ch, now) {
  const v = strip(ch).v; if (!v) return;
  // Hold for original: the live effects go neutral too
  const f = B.vocBypass ? {comp:0} : (ch.vox && ch.vox.fx) || {}, t = E.ac.currentTime, set = (p, x) => now ? p.setValueAtTime(x, t) : p.setTargetAtTime(x, t, .02);
  const c = f.comp ?? .45;
  set(v.comp.threshold, -6 - c * 30); set(v.comp.ratio, 1 + c * 7); set(v.mk.gain, 1 + c * 1.1);
  const dk = Math.round((f.deess || 0) * 40); if (v.dk !== dk) { v.dk = dk; v.dsCurve.curve = deessCurve(dk / 40); }
  set(v.rDry.gain, 1 - (f.radio || 0)); set(v.rWet.gain, (f.radio || 0) * 2.2);
  const gk = Math.round((f.growl || 0) * 20); if (v.key !== gk) { v.key = gk; v.gSh.curve = growlCurve(f.growl || 0); }
  set(v.gDry.gain, 1 - (f.growl || 0) * .85); set(v.gWet.gain, (f.growl || 0) * .8);
  const ck = Math.round((f.crush || 0) * 18); if (v.ck !== ck) { v.ck = ck; v.cSh.curve = vcrushCurve(ck / 18); }
  set(v.cDry.gain, 1 - (f.crush || 0) * .9); set(v.cWet.gain, (f.crush || 0) * .95); set(v.cLp.frequency, 12000 - (f.crush || 0) * 7500);
  set(v.osc.frequency, 55 + (f.alien || 0) * 95); set(v.aDry.gain, 1 - (f.alien || 0) * .9); set(v.aWet.gain, (f.alien || 0) * 1.4);
  set(v.dW.gain, (f.double || 0) * .62);
  set(v.tLo.gain, -(f.tone || 0) * 7); set(v.tHi.gain, (f.tone || 0) * 8); set(v.air.gain, (f.air || 0) * 9);
}
function syncE(isPlaying) {
  const S = B.S, t = E.ac.currentTime, solo = S.channels.some(c => c.solo), ids = new Set(S.channels.map(c => c.id));
  for (const id in E.strips) if (!ids.has(id) && id[0] != '_') { E.strips[id].out.disconnect(); delete E.strips[id]; }
  S.channels.forEach(c => {
    const s = strip(c);
    s.out.gain.setTargetAtTime(audible(c, solo) ? c.vol * c.vol : 0, t, .015);
    s.pan.pan.setTargetAtTime(c.pan, t, .015);
    s.rs.gain.setTargetAtTime(c.rev, t, .015);
    s.ds.gain.setTargetAtTime(c.dly * .8, t, .015);
    s.lo.gain.setTargetAtTime(c.eq[0], t, .02); s.mid.gain.setTargetAtTime(c.eq[1], t, .02); s.hi.gain.setTargetAtTime(c.eq[2], t, .02);
    setDrive(s, c.drv || 0);
    s.hz.delayTime.setTargetAtTime((c.wid || 0) * .014, t, .02);
    if (!isPlaying) s.dk.gain.setTargetAtTime(s.base, t, .02);
    if (c.type == 'vocal') { vchain(c); vset(c); }
  });
  ascSync();
  E.master.gain.setTargetAtTime(S.master, t, .015);
  const w = S.mwid ?? 1, a = (1 + w) / 2, b = (1 - w) / 2;
  E.mw.LL.gain.setTargetAtTime(a, t, .02); E.mw.RR.gain.setTargetAtTime(a, t, .02); E.mw.LR.gain.setTargetAtTime(b, t, .02); E.mw.RL.gain.setTargetAtTime(b, t, .02);
  const cm = S.clip ? S.clip.mode : 'off';
  if (cm != E.clipMode) { E.clipMode = cm; E.clipper.curve = cm == 'off' ? null : clipCurve(cm); }
  E.cpre.gain.setTargetAtTime(cm == 'off' ? 1 : 1 + 3 * (S.clip.drive ?? .3), t, .02);
  E.dly.delayTime.setTargetAtTime(Math.min(1.9, 60 / S.bpm * .75), t, .05);
}
A.ctx = () => LIVE && LIVE.ac;
// the audio engine setting: how far ahead notes are scheduled, and what the browser is asked for (Responsive, Balanced, Stable)
const ENGINE = {fast:{hint:'interactive', ahead:.06}, normal:{hint:'interactive', ahead:.1}, stable:{hint:'playback', ahead:.25}};
const engine = () => ENGINE[B.cfg('engine')] || ENGINE.normal;
A.ensure = () => {
  if (LIVE) { if (LIVE.ac.state != 'running') LIVE.ac.resume(); return LIVE.ac; }
  const ac = new (window.AudioContext || window.webkitAudioContext)({latencyHint:engine().hint});
  LIVE = E = build(ac, true);
  LIVE.hint = engine().hint;
  A.sync();
  const out = B.cfg('out'); if (out && ac.setSinkId) ac.setSinkId(out).catch(() => {});
  return ac;
};
// a new engine setting rebuilds the live audio (stopping what plays); an output device is switched in place
A.restartEngine = () => {
  if (!LIVE || LIVE.hint == engine().hint) return false;
  if (scp) A.ascPreview(false);
  A.stop(); A.stopTake();
  const old = LIVE; LIVE = null; E = null;
  try { old.ac.close(); } catch (e) {}
  A.ensure(); B.emit('reload');
  return true;
};
A.canPickOutput = () => !!(window.AudioContext && AudioContext.prototype.setSinkId);
A.setOutput = async id => { const ac = A.ensure(); if (!ac.setSinkId) throw new Error('not supported'); await ac.setSinkId(id || ''); };
A.sync = () => { if (LIVE) syncE(playing); };

/* ---------- voices ---------- */
// the notes sounding (or about to) in the live mix, each through its own gain, so a jump of the playhead can silence them
let LVO = [];
function keepVoice(g, end) {
  if (!E.live) return;
  LVO.push({g, end});
  if (LVO.length > 400) { const now = E.ac.currentTime; LVO = LVO.filter(v => v.end > now); }
}
function cutVoices() {
  if (!LIVE) return;
  const now = LIVE.ac.currentTime;
  for (const v of LVO) if (v.end > now) { try { const a = v.g.gain; a.cancelScheduledValues(now); a.setValueAtTime(a.value, now); a.linearRampToValueAtTime(0, now + .015); } catch (e) {} }
  LVO = [];
}
const SYN = {
  bass: {w:['sawtooth','square'], det:[0,-1200], lv:[1,.7], a:.004, d:.15, s:.6, r:.08, cut:T => 150 + 2000 * T, env:2.5, q:5, lvl:.42},
  sub:  {w:['sine','triangle'], det:[0,0], lv:[1,.18], a:.006, d:.2, s:.9, r:.08, cut:T => 400 + 1600 * T, env:.3, q:.7, lvl:.55},
  lead: {w:['sawtooth','sawtooth'], det:[-9,9], lv:[1,1], a:.01, d:.25, s:.7, r:.15, cut:T => 700 + 5000 * T, env:1.4, q:2.5, lvl:.22},
  pluck:{w:['square','triangle'], det:[0,1200], lv:[1,.8], a:.002, d:.16, s:0, r:.12, cut:T => 500 + 5000 * T, env:4, q:3.5, lvl:.3},
  pad:  {w:['sawtooth','sawtooth','sawtooth'], det:[-12,0,12], lv:[1,1,1], a:.35, d:.5, s:.8, r:.8, cut:T => 400 + 3000 * T, env:.6, q:.8, lvl:.13}
};
function legacy(ch, t, p = 60, dur = .2, vel = .85, bend = 0) {
  const c = E.ac, out = c.createGain(), noiseBuf = E.noiseBuf;
  out.connect(strip(ch).in); keepVoice(out, t + dur + 3);
  p += ch.tune || 0;
  const r = Math.pow(2, (p - 60) / 12), T = E.RT[ch.id] && E.RT[ch.id].tone != null ? E.RT[ch.id].tone : (ch.tone ?? .6);
  const rm = .5 + 1.5 * (ch.rel ?? 1 / 3), att = (ch.att || 0) ** 2 * .8;
  const G = () => { const g = c.createGain(); g.gain.value = 0; g.connect(out); return g; };
  const osc = (type, f) => { const o = c.createOscillator(); o.type = type; o.frequency.value = f; return o; };
  const noise = () => { const n = c.createBufferSource(); n.buffer = noiseBuf; n.loop = true; return n; };
  const count = n => { if (!E.live) return; voices++; n.onended = () => { voices--; }; };
  const hit = (g, peak, decay) => { g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(peak, t + .0015); g.gain.exponentialRampToValueAtTime(.0008, t + decay); g.gain.setValueAtTime(0, t + decay + .005); };
  const bendTo = (o, base, end) => { o.detune.setValueAtTime(base, t); if (bend) o.detune.linearRampToValueAtTime(base + bend * 100, end); };
  switch (ch.type) {
    case 'kick': {
      const o = osc('sine', 160 * r), g = G(), d = (.22 + .4 * T) * rm;
      o.frequency.setValueAtTime(165 * r, t); o.frequency.exponentialRampToValueAtTime(42 * r, t + .12);
      hit(g, vel, d); o.connect(g); o.start(t); o.stop(t + d + .02); count(o);
      const k = osc('triangle', 1300), kg = G(); hit(kg, .18 * vel, .018); k.connect(kg); k.start(t); k.stop(t + .03);
      break;
    }
    case 'snare': {
      const n = noise(), f = bq('highpass', 900 + 1500 * T), g = G(), d = (.14 + .1 * T) * rm;
      hit(g, .55 * vel, d); n.connect(f); f.connect(g); n.start(t, Math.random()); n.stop(t + d + .02); count(n);
      const o = osc('triangle', 190 * r), g2 = G(); o.frequency.setValueAtTime(205 * r, t); o.frequency.exponentialRampToValueAtTime(160 * r, t + .08);
      hit(g2, .55 * vel, .11 * rm); o.connect(g2); o.start(t); o.stop(t + .11 * rm + .02);
      break;
    }
    case 'clap': {
      const n = noise(), f = bq('bandpass', (900 + 1000 * T) * r, 1.3), g = G(), tail = .26 * rm;
      n.connect(f); f.connect(g); g.gain.setValueAtTime(0, t);
      [0, .011, .022].forEach(o => { g.gain.linearRampToValueAtTime(vel, t + o + .001); g.gain.exponentialRampToValueAtTime(.12, t + o + .009); });
      g.gain.linearRampToValueAtTime(.8 * vel, t + .032); g.gain.exponentialRampToValueAtTime(.0008, t + tail); g.gain.setValueAtTime(0, t + tail + .01);
      n.start(t, Math.random()); n.stop(t + tail + .04); count(n);
      break;
    }
    case 'rim': {
      const n = noise(), f = bq('bandpass', 2400 * r, 4), g = G(); hit(g, .5 * vel, .035 * rm); n.connect(f); f.connect(g); n.start(t, Math.random()); n.stop(t + .05 * rm + .02); count(n);
      const o = osc('triangle', (1600 + 600 * T) * r), g2 = G(); hit(g2, .35 * vel, .025); o.connect(g2); o.start(t); o.stop(t + .04);
      const o2 = osc('sine', 420 * r), g3 = G(); hit(g3, .3 * vel, .05 * rm); o2.connect(g3); o2.start(t); o2.stop(t + .05 * rm + .02);
      break;
    }
    case 'hat': case 'openhat': {
      const n = noise(), f = bq('highpass', (6000 + 3000 * T) * Math.min(r, 1.6)), g = G(), d = (ch.type == 'hat' ? .045 + .03 * T : .25 + .2 * T) * rm;
      hit(g, .42 * vel, d); n.connect(f); f.connect(g); n.start(t, Math.random()); n.stop(t + d + .02); count(n);
      break;
    }
    case 'shaker': {
      const n = noise(), f = bq('bandpass', 6500 * Math.min(r, 1.6), .9), g = G(), d = (.07 + .1 * T) * rm;
      g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(.32 * vel, t + .012); g.gain.exponentialRampToValueAtTime(.0008, t + d); g.gain.setValueAtTime(0, t + d + .005);
      n.connect(f); f.connect(g); n.start(t, Math.random()); n.stop(t + d + .02); count(n);
      break;
    }
    case 'tom': {
      const o = osc('sine', 140 * r), g = G(), d = (.25 + .3 * T) * rm;
      o.frequency.setValueAtTime(150 * r, t); o.frequency.exponentialRampToValueAtTime(80 * r, t + .3);
      hit(g, .8 * vel, d); o.connect(g); o.start(t); o.stop(t + d + .02); count(o);
      break;
    }
    case 'keys': {
      const f0 = 440 * Math.pow(2, (p - 69) / 12), end = t + Math.max(dur, .05), rel = .12 * rm;
      const car = osc('sine', f0), mod = osc('sine', f0), mg = c.createGain(), g = G();
      mod.connect(mg); mg.connect(car.frequency);
      mg.gain.setValueAtTime(f0 * (1.2 + 2 * T) * vel, t); mg.gain.setTargetAtTime(f0 * .25, t, .25);
      g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(.3 * vel, t + .004 + att); g.gain.setTargetAtTime(.3 * vel * .35, t + .004 + att, .5); g.gain.setTargetAtTime(0, end, rel);
      car.connect(g);
      const tine = osc('sine', f0 * 4), tg = G(); tg.gain.setValueAtTime(0, t); tg.gain.linearRampToValueAtTime(.07 * vel * (.3 + T), t + .002); tg.gain.setTargetAtTime(0, t + .002, .06); tine.connect(tg);
      [car, mod, tine].forEach(o => { bendTo(o, 0, end); o.start(t); o.stop(end + rel * 8); }); count(car);
      break;
    }
    default: {
      const P = SYN[ch.type] || SYN.lead, f0 = 440 * Math.pow(2, (p - 69) / 12), cut = P.cut(T), a = P.a + att, end = t + Math.max(dur, a + .01), rel = P.r * rm;
      const f = bq('lowpass', cut, P.q), g = c.createGain();
      f.connect(g); g.connect(out);
      f.frequency.setValueAtTime(Math.min(cut * (1 + P.env), 18000), t); f.frequency.setTargetAtTime(cut, t, P.d / 2);
      g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(P.lvl * vel, t + a); g.gain.setTargetAtTime(P.lvl * vel * P.s, t + a, P.d / 3); g.gain.setTargetAtTime(0, end, rel / 3);
      P.w.forEach((w, i) => {
        const o = osc(w, f0);
        bendTo(o, P.det[i], end);
        let src = o;
        if (P.lv[i] != 1) { const lg = c.createGain(); lg.gain.value = P.lv[i]; o.connect(lg); src = lg; }
        src.connect(f); o.start(t); o.stop(end + rel * 2.5 + .05);
        if (!i) count(o);
      });
    }
  }
}

/* ---------- the sound library's engines (sounds.js picks one per sound and sets its parameters) ---------- */
const mtof = m => 440 * Math.pow(2, (m - 69) / 12);
const MSET = {'808':[205.3, 304.4, 369.6, 522.7, 540, 800], b:[245, 306, 368, 451, 527, 712], cym:[182, 271, 347, 433, 579, 716, 853], cow:[540, 800], jng:[1170, 2380, 3640, 4890, 6050]};
const crushCache = {};
function crushCurve(bits) {
  if (crushCache[bits]) return crushCache[bits];
  const n = 4096, L = Math.pow(2, bits - 1), c = new Float32Array(n);
  for (let i = 0; i < n; i++) { const x = i / (n - 1) * 2 - 1; c[i] = Math.round(x * L) / L; }
  return crushCache[bits] = c;
}
const pulse = d => () => { const n = 64, re = new Float32Array(n), im = new Float32Array(n); for (let k = 1; k < n; k++) re[k] = 2 / (k * Math.PI) * Math.sin(k * Math.PI * d); return [re, im]; };
const CW = {pulse25:pulse(.25), pulse12:pulse(.125)};
function pwave(key, make) { const m = E.pw || (E.pw = {}); if (!m[key]) { const [re, im] = make(); m[key] = E.ac.createPeriodicWave(re, im); } return m[key]; }
const ENG = {};
function trig(ch, t, p = null, dur = .2, vel = .85, bend = 0, step = false) {
  if (ch.type == 'vocal') return t;
  if (ch.type == 'sampler') return smpTrig(ch, t, p, dur, vel, bend);
  const S = B.SOUNDS[ch.type] || B.SOUNDS.lead;
  if (p == null) p = S.root ?? 60;
  if (!S.eng) return legacy(ch, t, p, dur, vel, bend);
  const X = vctx(ch, S, t, p + (ch.tune || 0), dur, vel, bend, step), end = ENG[S.eng] && ENG[S.eng](X, S.p || {});
  if (end > t + .03) { X.vo.gain.setValueAtTime(S.g ?? 1, end - .02); X.vo.gain.linearRampToValueAtTime(0, end - .002); }
}
// everything an engine needs for one note: timing, pitch, knobs, an output chain and small helpers
function vctx(ch, S, t, p, dur, vel, bend, step) {
  const c = E.ac, P = S.p || {}, T = E.RT[ch.id] && E.RT[ch.id].tone != null ? E.RT[ch.id].tone : (ch.tone ?? .6);
  const X = {c, t, p, P, S, step, bend, vel, T, tb:Math.pow(2, (T - .6) * 2), f0:mtof(p), r:Math.pow(2, (p - (S.root ?? 60)) / 12),
    rm:.5 + 1.5 * (ch.rel ?? 1 / 3), att:(ch.att || 0) ** 2 * .8, dur:Math.max(dur || 0, .02), bpm:(B.S && B.S.bpm) || 120};
  X.end = t + X.dur;
  const vo = X.vo = c.createGain(); vo.gain.setValueAtTime(S.g ?? 1, t); vo.connect(strip(ch).in); keepVoice(vo, X.end + 3);
  let head = vo;
  const ins = n => { n.connect(head); head = n; };
  if (P.vhp) ins(bq('highpass', P.vhp, .7));
  if (P.vlp) ins(bq('lowpass', P.vlp, .7));
  if (P.crush) { const w = c.createWaveShaper(); w.curve = crushCurve(P.crush); ins(w); }
  if (P.sat) { const w = c.createWaveShaper(); w.curve = driveCurve(Math.min(1, P.sat)); w.oversample = '2x'; ins(w); }
  X.out = head;
  X.osc = (type, f) => { const o = c.createOscillator(); if (CW[type]) o.setPeriodicWave(pwave(type, CW[type])); else o.type = type; o.frequency.value = Math.min(f, c.sampleRate / 2 - 100); return o; };
  X.noise = () => { const n = c.createBufferSource(); n.buffer = E.noiseBuf; n.loop = true; return n; };
  X.gain = (v = 0, to = X.out) => { const g = c.createGain(); g.gain.value = v; if (to) g.connect(to); return g; };
  // one-shot envelope: attack, optional hold, exponential decay to -60 dB
  X.hit = (g, peak, d, a = .0015, hold = 0, at = t) => {
    const pk = Math.max(peak, 1e-4), t1 = at + a, t2 = t1 + hold, t3 = t2 + Math.max(d, .004);
    g.gain.setValueAtTime(0, at); g.gain.linearRampToValueAtTime(pk, t1);
    if (hold) g.gain.setValueAtTime(pk, t2);
    g.gain.exponentialRampToValueAtTime(pk * .001, t3); g.gain.linearRampToValueAtTime(0, t3 + .006);
    return t3 + .007;
  };
  X.adsr = (g, peak, a, d, s, r, end) => {
    const pk = Math.max(peak, 1e-4);
    g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(pk, t + a);
    g.gain.setTargetAtTime(pk * s, t + a, Math.max(.002, d / 3));
    g.gain.setTargetAtTime(0, end, Math.max(.002, r / 3));
    return s ? end + Math.max(.02, r * 2) + .02 : Math.min(end + Math.max(.02, r * 2), t + a + d * 2.4) + .03;
  };
  X.bendTo = (prm, base = 0, dip = 0, dipT = .05) => {
    prm.setValueAtTime(base + (bend ? 0 : dip * 100), t);
    if (dip && !bend) prm.setTargetAtTime(base, t, Math.max(.003, dipT / 3));
    if (bend) prm.linearRampToValueAtTime(base + bend * 100, X.end);
  };
  X.count = n => { if (!E.live || !n) return; voices++; n.onended = () => { voices--; }; };
  X.ns = (n, stop) => { n.start(t, Math.random()); n.stop(stop); };
  X.lfo = (rate, depth, ...params) => { const o = X.osc('sine', rate), g = c.createGain(); g.gain.value = depth; o.connect(g); params.forEach(q => g.connect(q)); return o; };
  X.trem = (from, rate, depth) => { const tg = c.createGain(); tg.gain.value = 1 - depth / 2; from.connect(tg); return [tg, X.lfo(rate, depth / 2, tg.gain)]; };
  X.click = (lvl, ck, cf, cd) => {
    if (ck == 'noise') { const n = X.noise(), f = bq('bandpass', cf || 3000, .9), g = X.gain(); const e = X.hit(g, lvl * .7, cd || .015, .0005); n.connect(f); f.connect(g); X.ns(n, e + .01); }
    else { const k = X.osc('triangle', cf || 1400), g = X.gain(); const e = X.hit(g, lvl * .35, cd || .012, .0005); k.connect(g); k.start(t); k.stop(e + .01); }
  };
  return X;
}

ENG.kick = (X, P) => {
  const {t, r, vel} = X, d = (P.d ?? .45) * X.rm, f1 = (P.f1 ?? 170) * r, f2 = (P.f2 ?? 50) * r;
  const o = X.osc(P.wav || 'sine', f1), g = X.gain();
  o.frequency.setValueAtTime(f1, t); o.frequency.setTargetAtTime(f2, t + .001, P.pd ?? .035);
  X.bendTo(o.detune);
  const e = X.hit(g, vel, d, .002, P.hold || 0);
  o.connect(g); o.start(t); o.stop(e + .02); X.count(o);
  if (P.click) X.click(Math.min(2, P.click * X.tb) * vel, P.ck, P.cf, P.cd);
  if (P.nl) { const n = X.noise(), f = bq('lowpass', (P.nf || 5000) * X.tb, .7), ng = X.gain(); const ne = X.hit(ng, P.nl * vel, P.nd || .04, .001); n.connect(f); f.connect(ng); X.ns(n, ne + .01); }
  if (P.tail) { const o2 = X.osc('sine', f2), g2 = X.gain(); const te = X.hit(g2, P.tail * vel, d * 1.3, .02); X.bendTo(o2.detune); o2.connect(g2); o2.start(t); o2.stop(te + .01); return te + .01; }
  return e + .02;
};
ENG.e808 = (X, P) => {
  const {c, t, vel} = X, f = X.f0, d = (P.d ?? 1.4) * X.rm, pk = P.pk ?? 2, pd = P.pd ?? .04, g = X.gain();
  let stopT;
  if (X.step || P.os) stopT = X.hit(g, vel, d, .002);
  else {
    const rel = .04 + .05 * X.rm, end = Math.max(X.end, t + .03);
    g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(vel, t + .002);
    g.gain.setTargetAtTime(0, t + .002, d / 6.9); g.gain.setTargetAtTime(0, end, rel / 3);
    stopT = Math.min(t + d * 1.1, end + rel * 2) + .02;
  }
  const nodes = [], layer = (type, lvl, det, to) => {
    const o = X.osc(type, f * pk); o.frequency.setValueAtTime(f * pk, t); o.frequency.setTargetAtTime(f, t + .001, pd); X.bendTo(o.detune, det);
    const lg = c.createGain(); lg.gain.value = lvl; o.connect(lg); lg.connect(to); nodes.push(o);
  };
  layer(P.wav || 'sine', 1, 0, g);
  if (P.sub) layer('triangle', P.sub, 0, g);
  if (P.saw) { const lp = bq('lowpass', (P.sawf || 900) * X.tb, .8); lp.connect(g); layer('sawtooth', P.saw * .7, -(P.det || 10), lp); layer('sawtooth', P.saw * .7, P.det || 10, lp); }
  nodes.forEach(o => { o.start(t); o.stop(stopT); }); X.count(nodes[0]);
  if (P.click) X.click(P.click * X.tb * vel, P.ck, P.cf, P.cd);
  return stopT;
};
ENG.snare = (X, P) => {
  const {t, r, vel} = X, rm = X.rm, tl = (P.tl ?? .6) * vel;
  let last = t + .05;
  if (tl > .001) {
    const tf = (P.tf ?? 185) * r, o = X.osc(P.tw || 'triangle', tf * 1.1), g = X.gain(), td = (P.td ?? .11) * rm;
    o.frequency.setValueAtTime(tf * 1.1, t); o.frequency.setTargetAtTime(P.tf2 ? P.tf2 * r : tf * .85, t + .001, P.tpd ?? .04);
    const e = X.hit(g, tl, td, .001); o.connect(g); o.start(t); o.stop(e + .01); X.count(o); last = Math.max(last, e + .01);
    if (P.t2) { const o2 = X.osc('sine', tf * P.t2), g2 = X.gain(); const e2 = X.hit(g2, tl * (P.t2l ?? .45), td * .8, .001); o2.connect(g2); o2.start(t); o2.stop(e2 + .01); }
  }
  const nl = (P.nl ?? .7) * vel * (.7 + .5 * X.T);
  if (nl > .001) {
    const n = X.noise(), f = bq(P.nt || 'highpass', (P.nf ?? 1800) * Math.pow(2, (X.T - .6) * 1.5), P.nq ?? .7), g = X.gain(), nd = (P.nd ?? .18) * rm;
    let e;
    if (P.cl) {
      g.gain.setValueAtTime(0, t);
      for (let i = 0; i < P.cl; i++) { const ti = t + i * .01; g.gain.linearRampToValueAtTime(nl, ti + .001); g.gain.exponentialRampToValueAtTime(nl * .15, ti + .008); }
      const ts = t + P.cl * .01; g.gain.linearRampToValueAtTime(nl * .9, ts + .001); g.gain.exponentialRampToValueAtTime(nl * .001, ts + nd); g.gain.setValueAtTime(0, ts + nd + .003); e = ts + nd + .005;
    } else e = X.hit(g, nl, nd, P.na ?? .001, P.nh || 0);
    n.connect(f); f.connect(g); X.ns(n, e + .01); last = Math.max(last, e + .01);
  }
  if (P.snap) { const n = X.noise(), f = bq('highpass', 5000, .7), g = X.gain(); const e = X.hit(g, P.snap * vel, .008, .0005); n.connect(f); f.connect(g); X.ns(n, e + .01); }
  if (P.rl) { const n = X.noise(), f = bq('bandpass', P.rf || 4500, 1.5), g = X.gain(); const e = X.hit(g, P.rl * vel, (P.rd || .25) * rm, .002); n.connect(f); f.connect(g); X.ns(n, e + .01); last = Math.max(last, e + .01); }
  return last;
};
ENG.clap = (X, P) => {
  const {c, t, vel} = X, n = X.noise(), f = bq('bandpass', (P.bf ?? 1100) * Math.pow(2, (X.T - .6) * 1.2) * Math.min(X.r, 2), P.q ?? 1.4), g = X.gain();
  let src = f; if (P.hp) { const h = bq('highpass', P.hp, .7); f.connect(h); src = h; }
  n.connect(f); src.connect(g);
  const N = P.n ?? 3, sp = P.sp ?? .011, tail = (P.tail ?? .26) * X.rm;
  g.gain.setValueAtTime(0, t);
  let at = t;
  for (let i = 0; i < N; i++) { at = t + i * sp + (P.jit ? (hash(i + 3, 17) - .5) * P.jit : 0); at = Math.max(at, t + i * sp * .5); g.gain.linearRampToValueAtTime(vel, at + .001); g.gain.exponentialRampToValueAtTime(vel * .12, at + sp * .8); }
  const ts = at + sp; g.gain.linearRampToValueAtTime((P.tl ?? .8) * vel, ts + .001); g.gain.exponentialRampToValueAtTime(.0008, ts + tail); g.gain.setValueAtTime(0, ts + tail + .01);
  X.ns(n, ts + tail + .04); X.count(n);
  let last = ts + tail + .04;
  if (P.room) { const n2 = X.noise(), lp = bq('lowpass', 3000, .7), bp = bq('bandpass', 1200, .6), g2 = X.gain(); const e = X.hit(g2, P.room * vel * .5, (P.rd ?? .5) * X.rm, .012, 0, t + .008); n2.connect(bp); bp.connect(lp); lp.connect(g2); X.ns(n2, e + .01); last = Math.max(last, e + .01); }
  return last;
};
ENG.metal = (X, P) => {
  const {c, t, vel} = X, tb = Math.pow(2, (X.T - .6) * 1.2), d = (P.d ?? .05) * X.rm, a = P.a ?? .0008;
  const env = (g, pk, dd) => {
    if (!P.d1) return X.hit(g, pk, dd, a);
    const p0 = Math.max(pk, 1e-4), t1 = t + a, t2 = t1 + P.d1, t3 = t2 + dd;
    g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(p0, t1); g.gain.exponentialRampToValueAtTime(p0 * (P.l2 ?? .3), t2); g.gain.exponentialRampToValueAtTime(p0 * .001, t3); g.gain.linearRampToValueAtTime(0, t3 + .006);
    return t3 + .007;
  };
  const ml = P.ml ?? 1;
  let last = t + .02;
  if (ml > 0) {
    const set = Array.isArray(P.set) ? P.set : MSET[P.set || '808'], fs = (P.fs ?? 1) * Math.min(X.r, 2.5);
    const mix = c.createGain(); mix.gain.value = 1 / Math.sqrt(set.length);
    const oscs = set.map(fr => { const o = X.osc(P.w || 'square', fr * fs); o.connect(mix); return o; });
    const bp = bq('bandpass', (P.bp ?? 10000) * tb, P.bq ?? 1), hp = bq('highpass', (P.hp ?? 7000) * tb, .7), g = X.gain();
    mix.connect(bp); bp.connect(hp); hp.connect(g);
    const e = env(g, ml * vel, d);
    oscs.forEach(o => { o.start(t); o.stop(e + .01); }); X.count(oscs[0]); last = Math.max(last, e + .01);
  }
  if (P.nl) { const n = X.noise(), hp = bq('highpass', (P.nhp ?? 8000) * tb, .7), g = X.gain(); const e = env(g, P.nl * vel, (P.nd ?? P.d ?? .05) * X.rm); n.connect(hp); hp.connect(g); X.ns(n, e + .01); if (ml <= 0) X.count(n); last = Math.max(last, e + .01); }
  if (P.bell) { const [bf, bl, bd] = P.bell, o = X.osc('sine', bf * Math.min(X.r, 2.5)), g = X.gain(); const e = X.hit(g, bl * vel, bd * X.rm, .001); o.connect(g); o.start(t); o.stop(e + .01); last = Math.max(last, e + .01); }
  return last;
};
ENG.membrane = (X, P) => {
  const {t, r, vel} = X, d = (P.d ?? .4) * X.rm, f1 = (P.f1 ?? 180) * r, f2 = (P.f2 ?? 120) * r, pd = P.pd ?? .08;
  const o = X.osc(P.wav || 'sine', f1), g = X.gain();
  o.frequency.setValueAtTime(f1, t); o.frequency.setTargetAtTime(f2, t + .001, pd); X.bendTo(o.detune);
  const e = X.hit(g, vel, d, P.a ?? .001); o.connect(g); o.start(t); o.stop(e + .01); X.count(o);
  let last = e + .01;
  if (P.p2) { const o2 = X.osc('sine', f1 * P.p2), g2 = X.gain(); o2.frequency.setValueAtTime(f1 * P.p2, t); o2.frequency.setTargetAtTime(f2 * P.p2, t + .001, pd); X.bendTo(o2.detune); const e2 = X.hit(g2, (P.l2 ?? .3) * vel, (P.d2 ?? d * .5) * X.rm, .001); o2.connect(g2); o2.start(t); o2.stop(e2 + .01); last = Math.max(last, e2 + .01); }
  if (P.nl) { const n = X.noise(), f = bq(P.nt || 'bandpass', (P.nf || 2500) * Math.pow(2, (X.T - .6) * 1.2), P.nq ?? 1), g3 = X.gain(); const e3 = X.hit(g3, P.nl * vel * Math.min(1.6, X.tb), P.nd ?? .02, .0005); n.connect(f); f.connect(g3); X.ns(n, e3 + .01); last = Math.max(last, e3 + .01); }
  return last;
};
ENG.noisy = (X, P) => {
  const {c, t, vel} = X, tb = Math.pow(2, (X.T - .6) * 1.2), N = P.n ?? 1, sp = P.sp ?? .012, a = P.a ?? .005, d = (P.d ?? .08) * X.rm;
  const n = X.noise(), f = bq(P.ft || 'bandpass', (P.f ?? 6000) * tb * Math.min(X.r, 2), P.q ?? 1);
  n.connect(f);
  let last = t;
  for (let i = 0; i < N; i++) {
    const at = Math.max(t, t + i * sp + (P.jit ? (hash(i + 1, P.seed || 7) - .5) * P.jit : 0));
    const lv = vel * (P.ramp ? .3 + .7 * i / Math.max(1, N - 1) : N > 1 ? .7 + .3 * hash(i + 5, 11) : 1);
    const g = X.gain(); f.connect(g); last = Math.max(last, X.hit(g, lv, d, a, 0, at));
  }
  if (P.tail) { const g = X.gain(); f.connect(g); last = Math.max(last, X.hit(g, P.tail * vel, (P.td ?? .2) * X.rm, .004)); }
  if (P.jl) {
    const set = MSET.jng, mix = c.createGain(), hp = bq('highpass', P.jhp || 6000, .7), g = X.gain(); mix.gain.value = .45;
    const oscs = set.map(fr => { const o = X.osc('square', fr * Math.min(X.r, 2)); o.connect(mix); return o; });
    mix.connect(hp); hp.connect(g); const e = X.hit(g, P.jl * vel, (P.jd ?? .15) * X.rm, .001);
    oscs.forEach(o => { o.start(t); o.stop(e + .01); }); last = Math.max(last, e);
  }
  X.ns(n, last + .02); X.count(n);
  return last + .02;
};
ENG.va = (X, P) => {
  const {c, t, vel} = X, f0 = X.f0, chord = P.ch || [0];
  const a = (P.a ?? .005) + X.att, d = P.d ?? .3, s = P.s ?? .7, r = (P.r ?? .2) * X.rm, end = Math.max(X.end, t + a + .01);
  const cl = v => Math.min(18000, Math.max(30, v));
  const cut0 = (P.cut ?? 1200) * Math.pow(f0 / 261.63, P.kt ?? .5) * Math.pow(2, (X.T - .6) * 3);
  const fil = c.createBiquadFilter(); fil.type = P.ft || 'lowpass'; fil.Q.value = P.q ?? 1;
  const amp = c.createGain(), mods = [];
  fil.connect(amp);
  let tail = amp;
  if (P.trem) { const [tg, l] = X.trem(amp, P.trem[0], P.trem[1]); tail = tg; mods.push(l); }
  tail.connect(X.out);
  const stopT = X.adsr(amp, (P.lvl ?? .3) * vel / Math.sqrt(chord.length), a, d, s, r, end);
  if (P.wob) { const lo = cl(cut0), hi = cl(cut0 * Math.pow(2, P.wob[1])); fil.frequency.setValueAtTime((lo + hi) / 2, t); mods.push(X.lfo(X.bpm / 60 / P.wob[0], (hi - lo) / 2, fil.frequency)); }
  else if (P.fe) { const fa = P.fa ?? .003; fil.frequency.setValueAtTime(cl(cut0), t); fil.frequency.exponentialRampToValueAtTime(cl(cut0 * Math.pow(2, P.fe)), t + fa); fil.frequency.setTargetAtTime(cl(cut0 * Math.pow(2, P.fe * (P.fs ?? 0))), t + fa, Math.max(.003, (P.fd ?? .3) / 3)); }
  else fil.frequency.setValueAtTime(cl(cut0), t);
  const oscs = [], dip = P.pdip ? P.pdip[0] : 0, dipT = P.pdip ? P.pdip[1] : 0;
  chord.forEach(iv => {
    (P.o || []).forEach(([w, semi = 0, cents = 0, lv = 1]) => {
      const n = P.uni || 1, sp = P.us || 0, g = c.createGain(), fq = f0 * Math.pow(2, (iv + semi) / 12);
      g.gain.value = lv / Math.sqrt(n); g.connect(fil);
      for (let k = 0; k < n; k++) { const o = X.osc(w, fq); X.bendTo(o.detune, cents + (n > 1 ? (k / (n - 1) - .5) * 2 * sp : 0), dip, dipT); o.connect(g); o.ph = n > 1 ? (k * .618 % 1) / fq : 0; oscs.push(o); }
    });
    if (P.sub) { const o = X.osc('sine', f0 * Math.pow(2, iv / 12) / 2), g = c.createGain(); g.gain.value = P.sub; X.bendTo(o.detune, 0, dip, dipT); o.connect(g); g.connect(amp); oscs.push(o); }
  });
  if (P.nz) { const n = X.noise(), g = c.createGain(); g.gain.value = P.nz; let src = n; if (P.nzf) { const bf = bq('bandpass', P.nzf, .8); n.connect(bf); src = bf; } src.connect(g); g.connect(fil); X.ns(n, stopT); }
  if (P.vib) { const [vr, vd, vdel = 0] = P.vib, lg = c.createGain(), l = X.osc('sine', vr); lg.gain.setValueAtTime(0, t + vdel); lg.gain.linearRampToValueAtTime(vd, t + vdel + .25); l.connect(lg); oscs.forEach(o => lg.connect(o.detune)); mods.push(l); }
  oscs.forEach(o => { o.start(t + (o.ph || 0)); o.stop(stopT); });
  mods.forEach(o => { o.start(t); o.stop(stopT); });
  X.count(oscs[0] || mods[0]);
  return stopT;
};
ENG.fm = (X, P) => {
  const {c, t, vel} = X, chord = P.ch || [0], vs = P.vs ?? .4;
  const a = (P.a ?? .003) + X.att, d = P.d ?? .8, s = P.s ?? .3, r = (P.r ?? .25) * X.rm, end = Math.max(X.end, t + a + .01);
  const amp = c.createGain(), mods = [], oscs = [];
  let tail = amp;
  if (P.trem) { const [tg, l] = X.trem(amp, P.trem[0], P.trem[1]); tail = tg; mods.push(l); }
  tail.connect(X.out);
  const stopT = X.adsr(amp, (P.lvl ?? .3) * vel / Math.sqrt(chord.length), a, d, s, r, end);
  const voice = (f, det, lv) => {
    const ti = Math.pow(2, (X.T - .6) * 2) * (1 - vs + vs * vel * 1.15) * Math.min(1, Math.sqrt(2500 / f)), mr = P.mr ?? 1, fm = f * mr;
    const car = X.osc(P.wav || 'sine', f * (P.cr ?? 1)), mod = X.osc('sine', fm), mg = c.createGain();
    mg.gain.setValueAtTime(fm * (P.i0 ?? 3) * ti, t); mg.gain.setTargetAtTime(fm * (P.i1 ?? .5) * ti, t + .001, Math.max(.005, P.id ?? .3));
    mod.connect(mg); mg.connect(car.frequency); X.bendTo(car.detune, det); X.bendTo(mod.detune, det);
    const lg = c.createGain(); lg.gain.value = lv; car.connect(lg); lg.connect(amp); oscs.push(car, mod);
    if (P.m2 && f * P.m2[0] < 16000) {
      const [r2, a0, a1 = 0, dd = .05] = P.m2, k = Math.min(1, 4000 / (f * r2)), m2 = X.osc('sine', f * r2), g2 = c.createGain();
      g2.gain.setValueAtTime(f * r2 * a0 * ti * k, t); g2.gain.setTargetAtTime(f * r2 * a1 * ti * k, t + .001, Math.max(.003, dd));
      m2.connect(g2); g2.connect(car.frequency); X.bendTo(m2.detune, det); oscs.push(m2);
    }
  };
  chord.forEach(iv => { const f = X.f0 * Math.pow(2, iv / 12); voice(f, 0, 1); if (P.det) voice(f, P.det, .7); });
  if (P.vib) { const [vr, vd] = P.vib, l = X.osc('sine', vr), lg = c.createGain(); lg.gain.value = vd; l.connect(lg); oscs.forEach(o => lg.connect(o.detune)); mods.push(l); }
  [...oscs, ...mods].forEach(o => { o.start(t); o.stop(stopT); }); X.count(oscs[0]);
  return stopT;
};
const DBH = [1, 3, 2, 4, 6, 8, 10, 12, 16]; // drawbars 16' 5⅓' 8' 4' 2⅔' 2' 1⅗' 1⅓' 1' as harmonics of half the note
ENG.organ = (X, P) => {
  const {c, t, vel} = X, chord = P.ch || [0], db = P.db || [8, 8, 8, 0, 0, 0, 0, 0, 0];
  const wave = pwave('org:' + db.join(','), () => { const re = new Float32Array(17), im = new Float32Array(17); db.forEach((v, i) => { im[DBH[i]] += v / 8; }); return [re, im]; });
  const a = (P.a ?? .006) + X.att, r = (P.r ?? .06) * X.rm, end = Math.max(X.end, t + a + .01);
  const amp = c.createGain(), lp = bq('lowpass', Math.min(16000, (P.cut ?? 7000) * X.tb), .6), mods = [], oscs = [];
  amp.connect(lp);
  let tail = lp;
  if (P.trem) { const [tg, l] = X.trem(lp, P.trem[0], P.trem[1]); tail = tg; mods.push(l); }
  tail.connect(X.out);
  const lvl = (P.lvl ?? .3) * (.75 + .25 * vel) / Math.sqrt(chord.length);
  amp.gain.setValueAtTime(0, t); amp.gain.linearRampToValueAtTime(lvl, t + a); amp.gain.setTargetAtTime(0, end, Math.max(.002, r / 3));
  const stopT = end + Math.max(.02, r * 2) + .02;
  chord.forEach(iv => {
    const f = X.f0 * Math.pow(2, iv / 12), o = c.createOscillator(); o.setPeriodicWave(wave); o.frequency.value = f / 2; X.bendTo(o.detune); o.connect(amp); oscs.push(o);
    if (P.perc) { const [h, pl, pd] = P.perc, po = X.osc('sine', f * h), pg = X.gain(0, lp); const e = X.hit(pg, pl * lvl, pd * X.rm, .002); X.bendTo(po.detune); po.connect(pg); po.start(t); po.stop(Math.min(e, stopT) + .01); }
  });
  if (P.click) { const n = X.noise(), f = bq('bandpass', 2500, .7), g = X.gain(0, lp); const e = X.hit(g, P.click * lvl, .012, .0005); n.connect(f); f.connect(g); X.ns(n, e + .01); }
  if (P.vib) { const [vr, vd] = P.vib; mods.push(X.lfo(vr, vd, ...oscs.map(o => o.detune))); }
  [...oscs, ...mods].forEach(o => { o.start(t); o.stop(stopT); }); X.count(oscs[0]);
  return stopT;
};
// plucked strings: Karplus-Strong rendered into a buffer once per note and cached
const ksCache = new Map();
function ksRender(c, f, P, T) {
  const sr = c.sampleRate, dec = (P.dec ?? 2) * Math.pow(261.63 / f, .35), len = Math.min(P.max ?? 4, dec * 1.05 + .05), n = Math.max(256, Math.floor(len * sr));
  const buf = c.createBuffer(1, n, sr), y = buf.getChannelData(0), s = P.damp ?? .5;
  const D = Math.max(2, sr / f - s), N = Math.floor(D), fr = D - N;
  let seed = (Math.round(f * 100) * 2654435761) >>> 0;
  const rnd = () => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return seed / 4294967296 * 2 - 1; };
  const br = Math.max(.03, Math.min(1, (P.br ?? .5) + (T - .6) * .8)), ex = new Float32Array(N);
  let lp = 0, mean = 0;
  for (let i = 0; i < N; i++) { lp += br * (rnd() - lp); ex[i] = lp; mean += lp; }
  mean /= N;
  const pk = P.pk ? Math.max(1, Math.round(P.pk * N)) : 0;
  for (let i = N - 1; i >= 0; i--) ex[i] = ex[i] - mean - (pk && i >= pk ? ex[i - pk] - mean : 0) * .9;
  const rho = Math.pow(10, -3 / (dec * f));
  const at = i => i >= 0 ? y[i] : 0;
  for (let i = 0; i < n; i++) {
    const w = (1 - fr) * at(i - N) + fr * at(i - N - 1), w1 = (1 - fr) * at(i - N - 1) + fr * at(i - N - 2);
    y[i] = (i < N ? ex[i] : 0) + rho * ((1 - s) * w + s * w1);
  }
  let m = 0; for (let i = 0; i < n; i++) m = Math.max(m, Math.abs(y[i]));
  const k = m > 0 ? .9 / m : 1, fade = Math.min(n, Math.floor(sr * .02));
  for (let i = 0; i < n; i++) y[i] *= k * (i > n - fade ? (n - i) / fade : 1);
  return buf;
}
ENG.ks = (X, P) => {
  const {c, t, vel} = X, pr = Math.round(X.p * 4) / 4, Tq = Math.round(X.T * 20) / 20, key = X.S.name + '|' + pr + '|' + Tq + '|' + c.sampleRate;
  let buf = ksCache.get(key);
  if (!buf) { buf = ksRender(c, mtof(pr), P, Tq); ksCache.set(key, buf); if (ksCache.size > 400) ksCache.delete(ksCache.keys().next().value); }
  const src = c.createBufferSource(); src.buffer = buf; X.bendTo(src.detune, (X.p - pr) * 100);
  const g = X.gain(), lvl = (P.lvl ?? .5) * vel;
  g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(lvl, t + .001 + X.att);
  let stopT = t + buf.duration;
  if (P.gate && !X.step) { const e = Math.max(X.end, t + .02), rr = (P.r ?? .1) * X.rm; g.gain.setTargetAtTime(0, e, rr / 3); stopT = Math.min(stopT, e + rr * 2 + .02); }
  let into = g;
  if (P.bod) { const b = bq('lowpass', P.bod * X.tb, .9); b.connect(g); into = b; }
  src.connect(into); src.start(t); src.stop(stopT + .01); X.count(src);
  return stopT + .01;
};
ENG.modal = (X, P) => {
  const {c, t, vel} = X, f0 = X.f0, tbx = Math.pow(2, (X.T - .6) * 1.5), g = X.gain(1), oscs = [];
  let lfo = null;
  if (P.trem) { g.disconnect(); const [tg, l] = X.trem(g, P.trem[0], P.trem[1]); tg.connect(X.out); lfo = l; }
  let gateStop = Infinity, last = t + .03;
  if (P.gate && !X.step) { const e = Math.max(X.end, t + .03), rr = (P.r ?? .15) * X.rm; g.gain.setValueAtTime(1, t); g.gain.setTargetAtTime(0, e, rr / 3); gateStop = e + rr * 2 + .02; }
  const lvl = (P.lvl ?? .3) * vel, a = (P.a ?? .0015) + X.att, ny = Math.min(18000, c.sampleRate / 2 - 500);
  (P.m || [[1, 1, 1]]).forEach(([ratio, lv, dec], i) => {
    const f = f0 * ratio; if (f > ny) return;
    const dd = dec * X.rm, L = lvl * lv * (i ? Math.pow(tbx, Math.min(i, 3)) * (.55 + .6 * vel) : 1), twin = P.det && !i ? 2 : 1;
    for (let k = 0; k < twin; k++) {
      const o = X.osc('sine', f), pg = c.createGain(); X.bendTo(o.detune, k ? P.det : 0);
      pg.gain.setValueAtTime(0, t); pg.gain.linearRampToValueAtTime(L / twin, t + a); pg.gain.setTargetAtTime(0, t + a, Math.max(.003, dd / 6.9));
      const so = Math.min(t + a + dd * 1.05 + .02, gateStop); o.connect(pg); pg.connect(g); o.start(t); o.stop(so); oscs.push(o); last = Math.max(last, so);
    }
  });
  if (P.st) { const n = X.noise(), f = bq('bandpass', Math.min(16000, (P.sf ?? 3000) * tbx), 1), sg = X.gain(0, g); const e = X.hit(sg, P.st * lvl, P.sd ?? .012, .0005); n.connect(f); f.connect(sg); X.ns(n, e + .01); }
  if (lfo) { lfo.start(t); lfo.stop(last + .01); }
  X.count(oscs[0]);
  return last;
};
const VOW = {
  a:[[730, 1, 90], [1090, .5, 110], [2440, .22, 160]], e:[[530, 1, 80], [1840, .45, 110], [2480, .25, 160]],
  i:[[270, 1, 60], [2290, .5, 110], [3010, .35, 160]], o:[[570, 1, 80], [840, .55, 90], [2410, .12, 150]],
  u:[[300, 1, 60], [870, .3, 80], [2240, .08, 140]], m:[[250, 1, 70], [1000, .06, 120], [2500, .03, 180]]
};
ENG.vox = (X, P) => {
  const {c, t, vel} = X, chord = P.ch || [0], sh = (P.sh ?? 1) * Math.pow(2, (X.T - .6) * .3);
  const a = (P.a ?? .05) + X.att, d = P.d ?? .3, s = P.s ?? .85, r = (P.r ?? .25) * X.rm, end = Math.max(X.end, t + a + .01);
  const amp = c.createGain(), src = c.createGain(), oscs = [], mods = [];
  amp.connect(X.out);
  const stopT = X.adsr(amp, (P.lvl ?? .3) * vel / Math.sqrt(chord.length), a, d, s, r, end);
  (VOW[P.v] || VOW.a).forEach(([F, am, bw]) => { const fq = Math.min(F * sh, 16000), f = bq('bandpass', fq, fq / bw * (P.q ?? 1)), fg = c.createGain(); fg.gain.value = am * 4; src.connect(f); f.connect(fg); fg.connect(amp); });
  if (P.src != 'none') chord.forEach(iv => {
    const n = P.uni || 1, sp = P.us || 0, g = c.createGain(), fq = X.f0 * Math.pow(2, iv / 12); g.gain.value = 1 / Math.sqrt(n); g.connect(src);
    for (let k = 0; k < n; k++) { const o = X.osc(P.src || 'sawtooth', fq); X.bendTo(o.detune, n > 1 ? (k / (n - 1) - .5) * 2 * sp : 0); o.connect(g); o.ph = n > 1 ? (k * .618 % 1) / fq : 0; oscs.push(o); }
  });
  if (P.nz) { const n = X.noise(), g = c.createGain(); g.gain.value = P.nz; n.connect(g); g.connect(src); X.ns(n, stopT); }
  const vib = P.vib === undefined ? [5.5, 15, .2] : P.vib;
  if (vib && oscs.length) { const [vr, vd, vdel = 0] = vib, lg = c.createGain(), l = X.osc('sine', vr); lg.gain.setValueAtTime(0, t + vdel); lg.gain.linearRampToValueAtTime(vd, t + vdel + .25); l.connect(lg); oscs.forEach(o => lg.connect(o.detune)); mods.push(l); }
  oscs.forEach(o => { o.start(t + (o.ph || 0)); o.stop(stopT); }); mods.forEach(o => { o.start(t); o.stop(stopT); });
  X.count(oscs[0]);
  return stopT;
};
// textures and transitions; lengths in beats follow the tempo
const crackle = {};
function vinylBuf(c, sec) {
  const key = c.sampleRate + ':' + sec; if (crackle[key]) return crackle[key];
  const sr = c.sampleRate, n = Math.floor(sec * sr), b = c.createBuffer(1, n, sr), y = b.getChannelData(0);
  let seed = 99, lp = 0;
  const rnd = () => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return seed / 4294967296; };
  for (let i = 0; i < n; i++) { lp += .02 * ((rnd() * 2 - 1) - lp); y[i] = lp * .25; }
  const clicks = Math.floor(sec * 14);
  for (let k = 0; k < clicks; k++) { const at = Math.floor(rnd() * (n - 400)), amp = (rnd() < .1 ? .9 : .25) * (rnd() < .5 ? 1 : -1), dk = 20 + rnd() * 120; for (let j = 0; j < 400; j++) y[at + j] += amp * Math.exp(-j / dk) * (j % 2 ? -.6 : 1); }
  for (let i = 0; i < Math.min(n, sr * .05); i++) { y[i] *= i / (sr * .05); y[n - 1 - i] *= i / (sr * .05); }
  return crackle[key] = b;
}
ENG.fx = (X, P) => {
  const {c, t, vel, r} = X, beat = 60 / X.bpm, L = Math.max(.05, (P.len ?? 4) * beat), cl = v => Math.min(18000, Math.max(30, v));
  const swell = (g, up, len) => { if (up) { g.gain.setValueAtTime(.0001, t); g.gain.exponentialRampToValueAtTime(vel, t + len); g.gain.linearRampToValueAtTime(0, t + len + .03); } else { g.gain.setValueAtTime(vel, t); g.gain.exponentialRampToValueAtTime(.0001, t + len); g.gain.setValueAtTime(0, t + len + .01); } return t + len + .05; };
  const saws = (to, up, len) => { const out = []; [1, 1.006, .994, 2].forEach((m, i) => { const o = X.osc('sawtooth', 261.63 * r * m), g = c.createGain(); g.gain.value = (P.saw || .6) * (i == 3 ? .4 : .5); o.detune.setValueAtTime(0, t); o.detune.linearRampToValueAtTime((up || 0) * 100, t + len); o.connect(g); g.connect(to); out.push(o); }); return out; };
  let end = t + .5;
  switch (P.k) {
    case 'riser': case 'down': {
      const up = P.k == 'riser', g = X.gain(), f = bq(P.ft || 'bandpass', cl(P.f1 ?? 400), P.q ?? 1.2);
      f.frequency.setValueAtTime(cl(P.f1 ?? 400), t); f.frequency.exponentialRampToValueAtTime(cl(P.f2 ?? 9000), t + L); f.connect(g);
      const e = swell(g, up, L), nodes = [];
      if ((P.nl ?? 1) > 0) { const n = X.noise(), ng = c.createGain(); ng.gain.value = P.nl ?? 1; n.connect(ng); ng.connect(f); X.ns(n, e); X.count(n); }
      if (P.saw) { const lp = bq('lowpass', cl(up ? 600 : 6000), .8); lp.frequency.setValueAtTime(cl(up ? 600 : 6000), t); lp.frequency.exponentialRampToValueAtTime(cl(up ? 7000 : 400), t + L); lp.connect(g); nodes.push(...saws(lp, P.up, L)); }
      nodes.forEach(o => { o.start(t); o.stop(e); }); end = e; break;
    }
    case 'roll': {
      const n = X.noise(), f = bq('bandpass', 1900, .8), times = [], seg = L / 4;
      n.connect(f);
      [2, 4, 8, 16].forEach((rate, si) => { for (let x = 0; x < seg - 1e-4; x += beat / rate) times.push(si * seg + x); });
      times.forEach(at => { const g = X.gain(); f.connect(g); X.hit(g, vel * (.25 + .75 * at / L), .06, .001, 0, t + at); });
      X.ns(n, t + L + .1); X.count(n); end = t + L + .1; break;
    }
    case 'subdrop': {
      const o = X.osc('sine', (P.f1 ?? 120) * r), g = X.gain();
      o.frequency.setValueAtTime((P.f1 ?? 120) * r, t); o.frequency.exponentialRampToValueAtTime((P.f2 ?? 28) * r, t + L);
      g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(vel, t + .01); g.gain.setTargetAtTime(0, t + .01, L / 3);
      o.connect(g); o.start(t); o.stop(t + L * 1.2 + .05); X.count(o); end = t + L * 1.2 + .05; break;
    }
    case 'impact': case 'explode': {
      const d = (P.d ?? 2.5) * X.rm, boom = P.k == 'impact';
      const o = X.osc('sine', (P.f1 ?? 120) * r), g = X.gain();
      o.frequency.setValueAtTime((P.f1 ?? 120) * r, t); o.frequency.setTargetAtTime((P.f2 ?? 35) * r, t + .001, P.pd ?? .15);
      const e = X.hit(g, vel * (boom ? 1 : .6), boom ? d : d * .5, .003); o.connect(g); o.start(t); o.stop(e + .01); X.count(o); end = e + .01;
      const n = X.noise(), lp = bq('lowpass', boom ? 5000 : 7000, .7), ng = X.gain();
      lp.frequency.setValueAtTime(boom ? 5000 : 7000, t); lp.frequency.exponentialRampToValueAtTime(boom ? 200 : 150, t + d * (boom ? .5 : .9));
      const ne = X.hit(ng, (P.nl ?? (boom ? .7 : 1)) * vel, boom ? d * .6 : d, .005); n.connect(lp); lp.connect(ng); X.ns(n, ne + .01); end = Math.max(end, ne + .01);
      if (P.ml) { const set = MSET.cym, mix = c.createGain(), hp = bq('highpass', 2500, .7), mg = X.gain(); mix.gain.value = .4; const os = set.map(fr => { const x = X.osc('square', fr * 1.3); x.connect(mix); return x; }); mix.connect(hp); hp.connect(mg); const me = X.hit(mg, P.ml * vel, d * .7, .002); os.forEach(x => { x.start(t); x.stop(me + .01); }); end = Math.max(end, me + .01); }
      if (P.sub) { const s2 = X.osc('sine', 60 * r), sg = X.gain(); s2.frequency.setValueAtTime(60 * r, t); s2.frequency.exponentialRampToValueAtTime(25 * r, t + d); const se = X.hit(sg, P.sub * vel * .7, d, .01); s2.connect(sg); s2.start(t); s2.stop(se + .01); end = Math.max(end, se + .01); }
      break;
    }
    case 'whoosh': case 'sweep': {
      const n = X.noise(), f = bq('bandpass', cl(P.f1 ?? 500), P.q ?? 1.5), g = X.gain(), pk = t + L * .6, lo = cl(P.f1 ?? 500), hi = cl(P.f2 ?? 6000);
      f.frequency.setValueAtTime(lo, t); f.frequency.exponentialRampToValueAtTime(hi, pk); f.frequency.exponentialRampToValueAtTime(lo, t + L);
      g.gain.setValueAtTime(.0001, t); g.gain.exponentialRampToValueAtTime(vel, pk); g.gain.exponentialRampToValueAtTime(.0001, t + L); g.gain.setValueAtTime(0, t + L + .01);
      n.connect(f); f.connect(g); X.ns(n, t + L + .05); X.count(n); end = t + L + .05; break;
    }
    case 'zap': {
      const d = (P.d ?? .15) * X.rm, o = X.osc(P.w || 'square', (P.f1 ?? 3000) * r), g = X.gain();
      o.frequency.setValueAtTime((P.f1 ?? 3000) * r, t); o.frequency.exponentialRampToValueAtTime(Math.max(20, (P.f2 ?? 80) * r), t + d);
      const e = X.hit(g, vel, d, .001); o.connect(g); o.start(t); o.stop(e + .01); X.count(o); end = e + .01; break;
    }
    case 'revcym': {
      const g = X.gain(), hp = bq('highpass', 4000, .7); hp.connect(g);
      g.gain.setValueAtTime(.0001, t); g.gain.exponentialRampToValueAtTime(vel, t + L); g.gain.setTargetAtTime(0, t + L, .01);
      const stop = t + L + .1, n = X.noise(), ng = c.createGain(); ng.gain.value = P.ml === 0 ? 1 : .5; n.connect(ng); ng.connect(hp); X.ns(n, stop); X.count(n);
      if (P.ml !== 0) { const mix = c.createGain(), bp = bq('bandpass', 7000, .7); mix.gain.value = .4; MSET.cym.forEach(fr => { const o = X.osc('square', fr * Math.min(r, 2)); o.connect(mix); o.start(t); o.stop(stop); }); mix.connect(bp); bp.connect(hp); }
      end = stop; break;
    }
    case 'vinyl': case 'hiss': {
      const g = X.gain(), fade = Math.min(.4, L / 4);
      g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(vel, t + fade); g.gain.setValueAtTime(vel, t + L - fade); g.gain.linearRampToValueAtTime(0, t + L);
      if (P.k == 'vinyl') { const s = c.createBufferSource(); s.buffer = vinylBuf(c, Math.min(16, Math.ceil(L))); s.loop = true; s.connect(g); s.start(t); s.stop(t + L + .02); X.count(s); }
      else { const n = X.noise(), lp = bq('lowpass', 6000, .7), hp = bq('highpass', 400, .7), ng = c.createGain(); ng.gain.value = .3; n.connect(lp); lp.connect(hp); hp.connect(ng); ng.connect(g); X.ns(n, t + L + .02); X.count(n); }
      end = t + L + .02; break;
    }
    case 'glitch': {
      const sl = beat / 4, cnt = Math.max(1, Math.round(L / sl));
      for (let i = 0; i < cnt; i++) {
        const h = hash(i + 1, P.seed || 3), at = t + i * sl, kind = Math.floor(h * 3);
        if (kind == 2) continue;
        const g = X.gain(), len = sl * (hash(i + 9, 5) < .5 ? .5 : .9);
        g.gain.setValueAtTime(0, at); g.gain.linearRampToValueAtTime(vel * .8, at + .002); g.gain.setValueAtTime(vel * .8, at + len - .004); g.gain.linearRampToValueAtTime(0, at + len);
        if (kind == 0) { const o = X.osc('square', (200 + 1800 * hash(i + 4, 2)) * r); o.connect(g); o.start(at); o.stop(at + len + .01); }
        else { const n = X.noise(), f = bq('bandpass', 800 + 6000 * hash(i + 2, 8), 2); n.connect(f); f.connect(g); n.start(at, Math.random()); n.stop(at + len + .01); }
      }
      end = t + L + .02; break;
    }
    case 'siren': case 'horn': case 'spin': {
      const horn = P.k == 'horn', spin = P.k == 'spin', g = X.gain(), lp = bq(spin ? 'bandpass' : 'lowpass', spin ? 600 : horn ? 2200 : 4000, spin ? 3 : .8), oscs = [];
      lp.connect(g);
      const e = X.hit(g, vel, horn ? .12 : .1, .01, L);
      if (horn) { [1, 1.5, 2].forEach((m, i) => [-7, 7].forEach(dc => { const o = X.osc('sawtooth', 466 * r * m); o.detune.setValueAtTime(dc - 200, t); o.detune.setTargetAtTime(dc, t, .02); const og = c.createGain(); og.gain.value = i ? .3 : .5; o.connect(og); og.connect(lp); oscs.push(o); })); }
      else if (spin) {
        const o = X.osc('sawtooth', 220 * r), n = X.noise(), ng = c.createGain(); ng.gain.value = .5; n.connect(ng); ng.connect(lp); X.ns(n, e + .02);
        o.frequency.setValueAtTime(220 * r, t); o.frequency.exponentialRampToValueAtTime(900 * r, t + L); o.connect(lp); oscs.push(o);
        const l = X.osc('sine', 3), lg = c.createGain(); lg.gain.value = 500; l.frequency.setValueAtTime(3, t); l.frequency.exponentialRampToValueAtTime(28, t + L); l.connect(lg); lg.connect(lp.frequency); lp.frequency.setValueAtTime(900, t); oscs.push(l);
      } else {
        const lo = (P.f1 ?? 600) * r, hi = (P.f2 ?? 1300) * r, o = X.osc(P.w || 'sawtooth', (lo + hi) / 2), l = X.osc('sine', P.rate ?? 2.5), lg = c.createGain();
        lg.gain.value = (hi - lo) / 2; l.connect(lg); lg.connect(o.frequency); o.connect(lp); oscs.push(o, l);
      }
      oscs.forEach(o => { o.start(t); o.stop(e + .01); }); X.count(oscs[0]); end = e + .01; break;
    }
    case 'coin': case 'power': {
      const seq = P.k == 'coin' ? [[988, 0], [1319, .08]] : [523, 659, 784, 1047, 1319, 1568, 2093].map((f, i) => [f, i * .05]);
      const o = X.osc('square', seq[0][0] * r), g = X.gain(), endT = t + seq[seq.length - 1][1] + (P.k == 'coin' ? .35 : .12);
      seq.forEach(([f, at]) => o.frequency.setValueAtTime(f * r, t + at));
      g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(vel * .6, t + .002); g.gain.setValueAtTime(vel * .6, t + seq[seq.length - 1][1]); g.gain.exponentialRampToValueAtTime(.001, endT); g.gain.setValueAtTime(0, endT + .003);
      o.connect(g); o.start(t); o.stop(endT + .01); X.count(o); end = endT + .01; break;
    }
  }
  return end;
};

let prevS = null, pn = 0;
const pruneStrip = s => { if (!s || !LIVE) return; s.out.gain.setTargetAtTime(0, LIVE.ac.currentTime, .025); setTimeout(() => { try { s.out.disconnect(); } catch (e) {} delete LIVE.strips[s.id]; }, 600); };
A.audition = (ch, p = null) => {
  if (!ch) return; A.ensure();
  // a sampler is heard for a few seconds at most, and each click cuts the last one
  if (ch.type == 'sampler') { const keep = E; E = LIVE; try { smpTrig(ch, LIVE.ac.currentTime + .005, p, .3, .85, 0, {max:3, solo:true}); } finally { E = keep; } return; }
  trig(ch, LIVE.ac.currentTime + .005, p, .3, .85, 0, p == null);
};
// browsing sounds: each preview cuts the previous one so arrow-key browsing stays clean
A.preview = (type, p = null) => {
  A.ensure();
  const S = B.SOUNDS[type]; if (!S) return;
  pruneStrip(prevS);
  const ch = {id:'_prev' + (++pn), type, tone:.6}, s = strip(ch);
  s.id = ch.id; s.out.gain.value = .64; s.rs.gain.value = .08; s.ds.gain.value = 0; prevS = s;
  const P = S.p || {}, dur = S.kind == 'synth' ? Math.min(2.5, Math.max(.6, (P.a || 0) + .6)) : .35;
  trig(ch, LIVE.ac.currentTime + .005, p, dur, .85, 0, S.kind != 'synth');
};
A.stopPreview = () => { pruneStrip(prevS); prevS = null; prevInfo = null; };
// a part of a MIDI file, heard before it's imported: [{type, notes:[{t (seconds from now), p, d, v, b}]}]; each call cuts the last one
let partS = [];
A.previewPart = voices => {
  A.stopPart(); A.ensure();
  const t0 = LIVE.ac.currentTime + .06;
  for (const vo of voices || []) {
    const S = B.SOUNDS[vo.type]; if (!S) continue;
    const ch = {id:'_part' + (++pn), type:vo.type, tone:.6}, s = strip(ch);
    s.id = ch.id; s.out.gain.value = .55; s.rs.gain.value = .08; s.ds.gain.value = 0; partS.push(s);
    for (const n of vo.notes) trig(ch, t0 + n.t, n.p, n.d, n.v, n.b || 0, false);
  }
  return t0;
};
A.stopPart = () => { partS.forEach(pruneStrip); partS = []; };

/* ---------- sampler channels: one note is the sample (or one slice of it) at a speed for the note, through fades, an envelope,
   a filter and the channel's tone, into the channel's mixer strip. See samples.js for B.smpPlay, which hands over the settings. ---------- */
const SV = new Set(); // live sampler voices, so Stop can silence long samples
let prevInfo = null;
const velGain = v => (.3 + .7 * B.clamp(v, 0, 1.2)) / .93;
function smpTrig(ch, t, p, dur, vel, bend, o = {}) {
  const P = B.smpPlay && B.smpPlay(ch); if (!P) return t;
  const c = E.ac;
  let a = P.a, b = P.b, semis;
  const note = p == null ? P.root : p;
  if (P.slices) { const sl = P.slices[Math.round(note - P.root)]; if (!sl) return t; [a, b] = sl; semis = 0; } else semis = note - P.root;
  if (o.from != null) a = B.clamp(o.from * P.buf.duration, a, b - .002); // o.from: a position in the sample (0..1)
  const rate = B.clamp(Math.pow(2, (semis + (ch.tune || 0) + P.fine / 100) / 12) * P.rate0, 1 / 64, 64);
  const loop = P.loop && P.lb > a + .001, env = P.env, gate = env.on || loop || !!o.hold, span = (b - a) / rate;
  const rel = env.on ? Math.max(.004, env.r) : .012, tr = t + Math.max(.005, dur);
  let end = gate ? tr + rel : t + span;
  if (!loop) end = Math.min(end, t + span);
  if (o.max) end = Math.min(end, t + o.max);
  const src = c.createBufferSource(); src.buffer = P.buf; src.playbackRate.value = rate;
  if (loop) { src.loop = true; src.loopStart = P.la; src.loopEnd = P.lb; }
  if (bend && src.detune) { src.detune.setValueAtTime(0, t); src.detune.linearRampToValueAtTime(bend * 100, tr); }
  const fg = c.createGain(), eg = c.createGain(), ck = c.createGain();
  src.connect(fg); fg.connect(eg); eg.connect(ck);
  // fades over the sample itself: in at its start; out at the end of the part that plays (one-shots)
  const fi = Math.max(.0015, P.fi / rate), fo = Math.max(.003, P.fo / rate);
  fg.gain.setValueAtTime(0, t); fg.gain.linearRampToValueAtTime(1, t + Math.min(fi, span * .9));
  if (!loop) { const fe = t + span, fs = Math.max(t + Math.min(fi, span * .9) + .0005, fe - fo); fg.gain.setValueAtTime(1, fs); fg.gain.linearRampToValueAtTime(0, fe); }
  // the envelope: attack, decay to the sustain level while the note is held, then release
  const amp = P.amp * velGain(vel);
  if (env.on) {
    const A0 = Math.max(.001, env.a), tau = Math.max(.001, env.d) / 3, S = B.clamp(env.s, 0, 1);
    eg.gain.setValueAtTime(0, t);
    if (tr <= t + A0) eg.gain.linearRampToValueAtTime(amp * (tr - t) / A0, tr);
    else { eg.gain.linearRampToValueAtTime(amp, t + A0); eg.gain.setTargetAtTime(amp * S, t + A0, tau); eg.gain.setValueAtTime(amp * S + amp * (1 - S) * Math.exp(-(tr - t - A0) / tau), tr); }
    eg.gain.linearRampToValueAtTime(0, tr + rel);
  } else if (gate) { eg.gain.setValueAtTime(amp, t); eg.gain.setValueAtTime(amp, tr); eg.gain.linearRampToValueAtTime(0, tr + rel); }
  else eg.gain.setValueAtTime(amp, t);
  ck.gain.setValueAtTime(1, t);
  if (o.max && end < (gate ? tr + rel : t + span) - .001) { ck.gain.setValueAtTime(1, Math.max(t, end - .05)); ck.gain.linearRampToValueAtTime(0, end); }
  let head = ck;
  const ins = n => { head.connect(n); head = n; };
  if (P.flt) { const f = c.createBiquadFilter(); f.type = P.flt.type; f.frequency.value = Math.min(P.flt.f, c.sampleRate / 2 - 200); f.Q.value = P.flt.q; ins(f); }
  const T = E.RT[ch.id] && E.RT[ch.id].tone != null ? E.RT[ch.id].tone : ch.tone ?? .6;
  if (T < .57) ins(bq('lowpass', 250 * Math.pow(2, T / .57 * 6.3), .6));
  else if (T > .63) { const f = bq('highshelf', 4500); f.gain.value = (T - .6) / .4 * 10; ins(f); }
  head.connect(o.out || strip(ch).in);
  src.start(t, a); src.stop(end + .02);
  // "cut itself": a new note silences the one before it (an auditioned note always does)
  const sv = E.sv || (E.sv = {}), list = sv[ch.id] = (sv[ch.id] || []).filter(v => v.end > t - .05);
  if (P.cut || o.solo) for (const v of list) if (v.t < t - 1e-4 && v.end > t) { try { v.ck.gain.setValueAtTime(1, t); v.ck.gain.linearRampToValueAtTime(0, t + .008); v.src.stop(t + .01); } catch (e) {} v.end = t + .01; }
  const info = {ch:ch.id, src, ck, g:ck, t, rate, a, b, la:P.la, lb:P.lb, loop, end, D:P.buf.duration, hold:!!o.hold, rel, eg, amp};
  list.push(info);
  if (E.live) { SV.add(info); voices++; src.onended = () => { SV.delete(info); voices--; try { ck.disconnect(); } catch (e) {} }; }
  return info;
}
// one note of a sampler channel rendered on its own, before the mixer (tone and filter included): for saving edits as new sounds
A.smpRender = async (ch, p = null) => {
  const P = B.smpPlay && B.smpPlay(ch); if (!P) return null;
  const sr = P.buf.sampleRate, note = p == null ? P.root : p, sl = P.slices && P.slices[Math.round(note - P.root)];
  const a = sl ? sl[0] : P.a, b = sl ? sl[1] : P.b, rate = Math.pow(2, ((sl ? 0 : note - P.root) + (ch.tune || 0) + P.fine / 100) / 12) * P.rate0;
  const span = (b - a) / rate, rel = P.env.on ? Math.max(.004, P.env.r) : .012, len = Math.ceil((span + (P.env.on || P.loop ? rel : 0) + .01) * sr);
  const OAC = window.OfflineAudioContext || window.webkitOfflineAudioContext, oc = new OAC(P.buf.numberOfChannels, Math.max(32, len), sr), keep = E;
  try {
    E = {ac:oc, live:false, strips:{}, RT:{}, noiseBuf:keep ? keep.noiseBuf : null};
    smpTrig(ch, 0, p, span, .9, 0, {out:oc.destination});
  } finally { E = keep; }
  const out = await oc.startRendering(), chs = [];
  for (let c = 0; c < out.numberOfChannels; c++) chs.push(out.getChannelData(c).slice());
  return {chs, sr};
};
function stopSmp() { const now = LIVE ? LIVE.ac.currentTime : 0; for (const o of SV) { fadeOut(o, now); o.end = now; } SV.clear(); }
A.stopSamplers = stopSmp;
// the sampler window: play a channel now (from a point, or held from a key), stop it, and where its notes are (for the playheads)
A.smpNote = (ch, o = {}) => {
  A.ensure(); const keep = E; E = LIVE;
  try { syncE(playing); return smpTrig(ch, LIVE.ac.currentTime + .01, o.p ?? null, o.dur ?? .3, o.vel ?? .85, 0, {from:o.from, hold:o.hold, solo:o.solo ?? true, max:o.max}); }
  finally { E = keep; }
};
// let go of a held note: its release starts now
A.smpRelease = v => {
  if (!v || !LIVE || v.end <= LIVE.ac.currentTime) return;
  const now = LIVE.ac.currentTime, g = v.eg.gain;
  try { g.cancelScheduledValues(now); g.setValueAtTime(g.value, now); g.linearRampToValueAtTime(0, now + v.rel); v.src.stop(now + v.rel + .02); v.end = now + v.rel; } catch (e) {}
};
A.smpStop = chId => { const now = LIVE ? LIVE.ac.currentTime : 0; for (const o of SV) if (!chId || o.ch == chId) { fadeOut(o, now); o.end = now; SV.delete(o); } };
// where each sounding note of a channel is in its sample right now (seconds into the buffer)
A.smpPos = chId => {
  if (!LIVE) return [];
  const now = LIVE.ac.currentTime, out = [];
  for (const v of SV) {
    if (v.ch != chId || now < v.t || now > v.end) continue;
    let x = v.a + (now - v.t) * v.rate;
    if (v.loop && x > v.lb) x = v.la + (x - v.la) % Math.max(1e-3, v.lb - v.la);
    if (x <= v.b) out.push(x / v.D);
  }
  return out;
};
// My sounds: hear a sample as it is (each preview cuts the last one)
A.previewSample = sid => {
  A.ensure();
  const e = B.smpEntry(sid); if (!e) { B.smpLoad(sid).then(x => { if (x) A.previewSample(sid); }); return null; }
  pruneStrip(prevS);
  const ch = {id:'_prev' + (++pn)}, s = strip(ch);
  s.id = ch.id; s.out.gain.value = .8; s.rs.gain.value = 0; s.ds.gain.value = 0; prevS = s;
  const buf = e.buf;
  const ac = LIVE.ac, t = ac.currentTime + .01, src = ac.createBufferSource(), g = ac.createGain(), len = Math.min(buf.duration, 30);
  src.buffer = buf; src.connect(g); g.connect(s.in);
  g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(1, t + .003);
  if (len < buf.duration) { g.gain.setValueAtTime(1, t + len - .3); g.gain.linearRampToValueAtTime(0, t + len); }
  src.start(t); src.stop(t + len + .02);
  return prevInfo = {sid, t, len, D:buf.duration, s};
};
// where the preview is (0..1 of the sample), or null when nothing is previewing
A.previewPos = sid => { if (!prevInfo || !LIVE || prevInfo.s != prevS || (sid && prevInfo.sid != sid)) return null; const x = LIVE.ac.currentTime - prevInfo.t; return x >= 0 && x <= prevInfo.len ? x / prevInfo.D : null; };
// one sound rendered on its own, without the mixer, for level checks and tests
A.renderOne = async (type, {p = null, dur = .6, sec = 3, sr = 44100, vel = .85, step = true, tone = .6} = {}) => {
  const OAC = window.OfflineAudioContext || window.webkitOfflineAudioContext, oc = new OAC(1, Math.ceil(sec * sr), sr), keep = E;
  try {
    E = {ac:oc, live:false, strips:{}, RT:{}, noiseBuf:keep ? keep.noiseBuf : null, revIn:oc.createGain(), dlyIn:oc.createGain(), masterIn:oc.destination};
    if (!E.noiseBuf) { E.noiseBuf = oc.createBuffer(1, oc.sampleRate * 2, oc.sampleRate); const d = E.noiseBuf.getChannelData(0); for (let i = 0; i < d.length; i++) d[i] = Math.random() * 2 - 1; }
    E.strips._r = {in:oc.destination};
    trig({id:'_r', type, tone, rel:1 / 3, att:0, tune:0}, .01, p, dur, vel, 0, step);
  } finally { E = keep; }
  return (await oc.startRendering()).getChannelData(0);
};

/* ---------- groove, sidechain, automation ---------- */
const hash = (a, b) => { let h = (a * 374761393 + b * 668265263) | 0; h = Math.imul(h ^ (h >>> 13), 1274126177); h ^= h >>> 16; return ((h >>> 0) % 1000) / 1000; };
function grooveAt(p, l, ch, ci) {
  const g = p.groove; if (!g || !g.type || g.type == 'none') return [0, 1];
  const a = g.amt ?? .5, q = l % 4;
  switch (g.type) {
    case 'shuffle': return [l % 2 ? a * .33 : 0, l % 2 ? 1 - .15 * a : 1];
    case 'triplet': return [q == 2 ? a * .667 : q % 2 ? a * .333 : 0, q == 0 ? 1 : 1 - .1 * a];
    case 'laid': return [(l % 8 == 4 ? .14 : l % 2 ? .08 : .02) * a, q == 0 ? 1 : 1 - .12 * a];
    case 'push': return [q ? -.08 * a : 0, q ? 1 - .08 * a : 1];
    case 'drunk': { const r1 = hash(ci + 1, l + 1), r2 = hash(l + 7, ci + 3), cat = B.sndCat(ch.type), bias = cat == 'Kicks' ? -.04 : /Snares|Claps|Rims/.test(cat) ? .1 : 0; return [((r1 - .5) * .36 + bias) * a, 1 - .22 * a * r2]; }
  }
  return [0, 1];
}
/* sidechain: a channel's own setting (c.duck) and the automatic one (B.S.asc) */
const DRUMS = new Set(['Kicks', 'Snares', 'Claps', 'Rims & Snaps', 'Hats', 'Open Hats', 'Cymbals', 'Toms', 'Percussion']);
B.isDrum = c => c.type != 'vocal' && DRUMS.has(B.sndCat(c.type));
B.isKick = c => c.type != 'vocal' && (B.sndCat(c.type) == 'Kicks' || /\b(kick|kik|bd|bass ?drum)\b/i.test(c.name || ''));
// the automatic sidechain's dip is a curve: points [x 0..1 across its length, y = volume 0..1, tension of the segment that starts there]
B.ASC_SHAPES = {
  pump:[[0, 1, 0], [.012, 0, 0], [.06, 0, -.45], [1, 1, 0]],
  smooth:[[0, 1, 0], [.03, .08, -.25], [.85, 1, 0], [1, 1, 0]],
  hard:[[0, 1, 0], [.006, 0, 0], [.45, 0, 0], [.5, 1, 0], [1, 1, 0]],
  gentle:[[0, 1, 0], [.1, .3, -.5], [1, 1, 0]],
  bounce:[[0, 1, 0], [.01, 0, 0], [.28, 1, -.3], [.4, .35, .3], [.68, 1, -.3], [1, 1, 0]],
  swell:[[0, 0, .55], [1, 1, 0]],
  gate:[[0, 1, 0], [.5, 1, 0], [.52, 0, 0], [.97, 0, 0], [1, 1, 0]],
  ramp:[[0, 1, 0], [.01, 0, 0], [1, 1, 0]]
};
// tension bends a segment: above 0 it starts slow and ends fast, below 0 the other way round
const bend = (u, t) => !t ? u : t > 0 ? Math.pow(u, 1 + 3 * t) : 1 - Math.pow(1 - u, 1 - 3 * t);
B.ascBend = bend;
B.ascCurve = (pts, x) => {
  if (!pts || !pts.length) return 1;
  if (x <= pts[0][0]) return pts[0][1];
  for (let i = 0; i < pts.length - 1; i++) {
    const [x0, y0, t] = pts[i], [x1, y1] = pts[i + 1];
    if (x <= x1) return x1 - x0 < 1e-9 ? y1 : y0 + (y1 - y0) * bend((x - x0) / (x1 - x0), t || 0);
  }
  return pts[pts.length - 1][1];
};
// what triggers it: every kick, chosen channels, or a rhythm of its own (with no kick to follow it pumps on the beat)
const BEAT = [1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0];
B.ascSources = () => {
  const a = B.asc();
  if (a.src == 'rhythm') return [];
  if (a.src == 'chans') return (a.trig || []).map(id => B.chan(id)).filter(Boolean);
  return B.S.channels.filter(B.isKick);
};
B.ascRhythm = () => { const a = B.asc(); return a.src == 'rhythm' ? a.steps : a.src == 'auto' && !B.ascSources().length ? BEAT : null; };
// who ducks: every channel but the triggers; melodic ones and vocals are in unless left out, drums are out unless added
B.ascCandidates = () => { const src = new Set(B.ascSources().map(c => c.id)); return B.S.channels.filter(c => !src.has(c.id)); };
B.ascIn = c => { const o = (B.asc().chans || {})[c.id]; return o && o.on != null ? !!o.on : !B.isDrum(c); };
B.ascDepth = c => { const o = (B.asc().chans || {})[c.id]; return o && o.depth != null ? o.depth : 1; };
B.ascTargets = () => B.ascCandidates().filter(c => B.ascIn(c) && !(c.duck && c.duck.src));
const SHAPES = {manual:{att:.009, hold:.025, k:3}};
function env(s, t, amt, rel, shape) {
  const sh = SHAPES[shape] || SHAPES.manual, g = s.dk.gain;
  g.setTargetAtTime(s.base * (1 - amt), t, sh.att / 3 + .0004);
  g.setTargetAtTime(s.base, t + sh.att + sh.hold, Math.max(.005, rel / sh.k));
}
/* the automatic sidechain's engine: each trigger plays the curve as a control signal into a bus; every target takes it
   through its own depth into its volume (or into the low or high band only). A new trigger crossfades from the last one. */
const ascLen = a => (a.len || 2) * stepDur();
function ascBuf(a) {
  const S = E.asc, L = ascLen(a), key = JSON.stringify(a.curve) + '|' + L.toFixed(5);
  if (S.bufKey == key) return S.buf;
  const sr = 8000, n = Math.max(2, Math.ceil(L * sr)), tail = Math.ceil(.012 * sr), b = E.ac.createBuffer(1, n + tail, sr), d = b.getChannelData(0);
  for (let i = 0; i < n; i++) d[i] = B.ascCurve(a.curve, i / (n - 1)) - 1;
  const last = d[n - 1]; for (let i = 0; i < tail; i++) d[n + i] = last * (1 - (i + 1) / tail); // a curve that ends low glides back up
  S.buf = b; S.bufKey = key; return b;
}
// a dip starts: fixed = the level comes from the rhythm grid (soft steps), otherwise from the hit's velocity when following it
function ascHit(t, v = 1, fixed = false) {
  const S = E.asc; if (!S || !S.live) return;
  const a = B.S.asc, ac = E.ac, lvl = fixed ? Math.max(0, Math.min(1, v)) : a.vel ? Math.pow(Math.max(0, Math.min(1, v)), .7) : 1;
  t = Math.max(t + (a.off || 0), E.live ? ac.currentTime + .002 : 0);
  const src = ac.createBufferSource(), g = ac.createGain();
  src.buffer = ascBuf(a); src.connect(g); g.connect(S.bus);
  g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(lvl, t + .003);
  const prev = S.cur;
  if (prev) {
    try {
      if (prev.t < t) { prev.g.gain.setValueAtTime(prev.lvl, t); prev.g.gain.linearRampToValueAtTime(0, t + .003); prev.src.stop(t + .004); }
      else prev.src.stop(t); // two triggers at once (or one scheduled early): the newest one wins
    } catch (e) {}
  }
  src.start(t); src.onended = () => { try { g.disconnect(); } catch (e) {} };
  S.cur = {src, g, lvl, t};
  if (E.live) { A.ascLog.push({t, len:ascLen(a), lvl}); if (A.ascLog.length > 24) A.ascLog.shift(); }
}
A.ascLog = [];
let ascBy = false; // held bypass: hear the mix without the sidechain while the button is down
A.ascBypass = on => {
  ascBy = !!on; if (!LIVE) return;
  const t = LIVE.ac.currentTime, a = B.S.asc, g = !ascBy && a && a.on ? (a.amt ?? .6) : 0;
  if (LIVE.asc) LIVE.asc.bus.gain.setTargetAtTime(g, t, .008);
  if (scp) scp.bus.gain.setTargetAtTime(ascBy ? 0 : (a ? a.amt ?? .6 : .6), t, .008);
};
A.ascBypassed = () => ascBy;
/* the preview: a kick on every beat and a held chord, ducked by the current settings, without touching the song */
let scp = null;
function scpKick(t) {
  const ac = LIVE.ac, o = ac.createOscillator(), g = ac.createGain();
  o.frequency.setValueAtTime(150, t); o.frequency.exponentialRampToValueAtTime(48, t + .11);
  g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(.55, t + .003); g.gain.exponentialRampToValueAtTime(.001, t + .32);
  o.connect(g); g.connect(scp.out); o.start(t); o.stop(t + .34);
}
function scpHit(t, lvl) {
  const ac = LIVE.ac, a = B.asc(), keep = E; E = LIVE;
  try {
    t = Math.max(t + (a.off || 0), ac.currentTime + .002);
    const src = ac.createBufferSource(), g = ac.createGain(); src.buffer = ascBuf(a); src.connect(g); g.connect(scp.bus);
    g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(lvl, t + .003);
    const prev = scp.cur; if (prev && prev.t < t) { try { prev.g.gain.setValueAtTime(prev.lvl, t); prev.g.gain.linearRampToValueAtTime(0, t + .003); prev.src.stop(t + .004); } catch (e) {} }
    src.start(t); src.onended = () => { try { g.disconnect(); } catch (e) {} };
    scp.cur = {src, g, lvl, t};
    A.ascLog.push({t, len:ascLen(a), lvl}); if (A.ascLog.length > 24) A.ascLog.shift();
  } finally { E = keep; }
}
function scpTick() {
  const ac = LIVE.ac, a = B.asc(), sd = stepDur(), t0 = ac.currentTime;
  // follow the settings as they change: depth, band and split
  const mode = a.band == 'low' || a.band == 'high' ? a.band : 'full', f = Math.max(30, Math.min(8000, a.xover || 180));
  scp.bus.gain.setTargetAtTime(ascBy ? 0 : a.amt ?? .6, t0, .02);
  scp.toF.gain.setTargetAtTime(mode == 'full' ? 1 : 0, t0, .01); scp.toL.gain.setTargetAtTime(mode == 'low' ? 1 : 0, t0, .01); scp.toH.gain.setTargetAtTime(mode == 'high' ? 1 : 0, t0, .01);
  scp.bf.forEach(b => b.frequency.setTargetAtTime(f, t0, .03));
  const rh = a.src == 'rhythm' ? a.steps : null;
  while (scp.nt < t0 + .12) {
    const i = scp.i, t = scp.nt;
    if (i % 4 == 0) scpKick(t);
    const v = rh ? +rh[i % 16] : i % 4 == 0 ? 1 : 0;
    if (v) scpHit(t, rh ? v : 1);
    scp.hist.push({i, t, sd}); if (scp.hist.length > 32) scp.hist.shift();
    scp.nt += sd; scp.i++;
  }
}
A.ascPreview = on => {
  if (!on) {
    if (!scp) return;
    const s = scp; scp = null; clearInterval(s.timer);
    const t = LIVE.ac.currentTime; s.out.gain.cancelScheduledValues(t); s.out.gain.setTargetAtTime(0, t, .03);
    setTimeout(() => { s.osc.forEach(o => { try { o.stop(); } catch (e) {} }); try { s.out.disconnect(); } catch (e) {} }, 400);
    B.emit('ascPreview', false); return;
  }
  if (scp) return;
  A.ensure(); if (playing) A.stop();
  const ac = LIVE.ac, keep = E; E = LIVE;
  try {
    const g = () => ac.createGain(), out = g(), pad = g(), lp = bq('lowpass', 2600, 1), BW = -3.0103;
    out.gain.value = 0; out.connect(E.masterIn); out.gain.setTargetAtTime(.9, ac.currentTime, .03);
    pad.gain.value = .055;
    const osc = [];
    [48, 55, 60, 64, 67].forEach((m, k) => [-6, 6].forEach(dt => { const o = ac.createOscillator(); o.type = 'sawtooth'; o.frequency.value = 440 * Math.pow(2, (m - 69) / 12); o.detune.value = dt + k; o.connect(pad); o.start(); osc.push(o); }));
    // full / lows-only / highs-only, like the real thing: a 4th-order split with a ducking gain on each side and one on the whole
    const bf = [bq('lowpass', 180, BW), bq('lowpass', 180, BW), bq('highpass', 180, BW), bq('highpass', 180, BW)], gL = g(), gH = g(), sum = g(), gF = g(), bus = g(), toF = g(), toL = g(), toH = g();
    pad.connect(lp); lp.connect(bf[0]); bf[0].connect(bf[1]); bf[1].connect(gL); gL.connect(sum); lp.connect(bf[2]); bf[2].connect(bf[3]); bf[3].connect(gH); gH.connect(sum);
    sum.connect(gF); gF.connect(out);
    bus.connect(toF); toF.connect(gF.gain); bus.connect(toL); toL.connect(gL.gain); bus.connect(toH); toH.connect(gH.gain);
    if (!E.asc) ascSync();
    scp = {out, bus, toF, toL, toH, bf, osc, cur:null, i:0, nt:ac.currentTime + .06, hist:[]};
    scpTick(); scp.timer = setInterval(scpTick, 25);
  } finally { E = keep; }
  B.emit('ascPreview', true);
};
A.ascPreviewing = () => !!scp;
// the 16th step the sidechain is on right now (song, pattern or preview), for the rhythm grid's playhead
A.ascStep = () => {
  if (scp && LIVE) { const now = LIVE.ac.currentTime; for (let i = scp.hist.length - 1; i >= 0; i--) if (scp.hist[i].t <= now) return scp.hist[i].i % 16; return -1; }
  const p = A.posNow(); return p < 0 ? -1 : Math.floor(p) % 16;
};
// where the curve is right now, for the editor's playhead and meters
A.ascNow = () => {
  if ((!playing && !scp) || !LIVE) return null;
  const now = LIVE.ac.currentTime;
  for (let i = A.ascLog.length - 1; i >= 0; i--) { const h = A.ascLog[i]; if (h.t <= now) { const ph = (now - h.t) / h.len; return ph < 1 ? {phase:ph, lvl:h.lvl} : null; } }
  return null;
};
// a 4th-order crossover in a strip, so only its lows (or highs) duck
function band(s) {
  if (s.bx) return s;
  const ac = E.ac;
  s.bx = ac.createGain(); s.bL = ac.createGain(); s.bH = ac.createGain();
  // Web Audio takes the Q of low- and highpass filters in dB: -3.01 dB is a Butterworth, and two of them make a flat-summing Linkwitz-Riley pair
  const BW = -3.0103;
  s.bf = [bq('lowpass', 200, BW), bq('lowpass', 200, BW), bq('highpass', 200, BW), bq('highpass', 200, BW)];
  s.dk.disconnect();
  s.dk.connect(s.bf[0]); s.bf[0].connect(s.bf[1]); s.bf[1].connect(s.bL); s.bL.connect(s.bx);
  s.dk.connect(s.bf[2]); s.bf[2].connect(s.bf[3]); s.bf[3].connect(s.bH); s.bH.connect(s.bx);
  s.bx.connect(s.st);
  return s;
}
function ascSync() {
  const a = B.asc(), ac = E.ac, t = ac.currentTime;
  if (!E.asc) E.asc = {bus:ac.createGain(), tg:{}, cur:null};
  const S = E.asc, on = !!a.on, mode = a.band == 'low' || a.band == 'high' ? a.band : 'full', f = Math.max(30, Math.min(8000, a.xover || 180));
  S.bus.gain.setTargetAtTime(on && !(E.live && ascBy) ? (a.amt ?? .6) : 0, t, .02);
  const want = new Map(); if (on) B.ascTargets().forEach(c => want.set(c.id, c));
  for (const id in S.tg) if (!want.has(id) || !E.strips[id] || S.tg[id].mode != mode) { const T = S.tg[id]; try { S.bus.disconnect(T.g); } catch (e) {} try { T.g.disconnect(); } catch (e) {} delete S.tg[id]; }
  want.forEach((c, id) => {
    const s = strip(c);
    if (mode != 'full') { band(s); s.bf.forEach((b, i) => b.frequency.setTargetAtTime(f, t, .03)); }
    let T = S.tg[id];
    if (!T) { T = S.tg[id] = {g:ac.createGain(), mode}; T.g.gain.value = 0; S.bus.connect(T.g); T.g.connect(mode == 'full' ? s.dk.gain : mode == 'low' ? s.bL.gain : s.bH.gain); }
    T.g.gain.setTargetAtTime(B.ascDepth(c) * (mode == 'full' ? s.base : 1), t, .02);
  });
  S.live = on && want.size > 0;
}
function duck(list, t) { for (const d of list) env(strip(d.c), t, d.amt, d.rel, d.shape); }
function applyAuto(a, v, t, solo) {
  const [lo, hi] = B.PR[a.k] || [0, 1], val = lo + v * (hi - lo);
  if (a.ch == 'g') { if (a.k == 'master') E.master.gain.setTargetAtTime(val, t, .02); else if (a.k == 'ascamt' && E.asc && B.S.asc && B.S.asc.on && !(E.live && ascBy)) E.asc.bus.gain.setTargetAtTime(val, t, .02); return; }
  const ch = B.chan(a.ch); if (!ch) return;
  const s = strip(ch);
  switch (a.k) {
    case 'vol': s.out.gain.setTargetAtTime(audible(ch, solo) ? val * val : 0, t, .02); break;
    case 'pan': s.pan.pan.setTargetAtTime(val, t, .02); break;
    case 'rev': s.rs.gain.setTargetAtTime(val, t, .02); break;
    case 'dly': s.ds.gain.setTargetAtTime(val * .8, t, .02); break;
    case 'eq0': s.lo.gain.setTargetAtTime(val, t, .02); break;
    case 'eq1': s.mid.gain.setTargetAtTime(val, t, .02); break;
    case 'eq2': s.hi.gain.setTargetAtTime(val, t, .02); break;
    case 'wid': s.hz.delayTime.setTargetAtTime(val * .014, t, .02); break;
    case 'drv': setDrive(s, val); break;
    case 'tone': (E.RT[ch.id] = E.RT[ch.id] || {}).tone = val; break;
  }
}
A.autoValue = (a, pos) => { const v = B.autoAt(a, pos); if (v == null) return null; const [lo, hi] = B.PR[a.k] || [0, 1]; return lo + v * (hi - lo); };
function duckMap(solo) {
  const m = {}, push = (id, d) => (m[id] = m[id] || []).push(d);
  B.S.channels.forEach(c => { if (c.duck && c.duck.src && c.duck.src != c.id && audible(c, solo)) push(c.duck.src, {c, amt:c.duck.amt ?? .7, rel:c.duck.rel ?? .22, shape:'manual'}); });
  const a = B.S.asc;
  if (a && a.on && E.asc && E.asc.live) { const r = B.ascRhythm(); if (r) m._rh = r; else m._asc = new Set(B.ascSources().map(c => c.id)); }
  return m;
}
function fire(p, l, t, sd, solo, duckers) {
  B.S.channels.forEach((ch, ci) => {
    const c = p.data[ch.id];
    if (!c || ch.type == 'vocal' || !audible(ch, solo)) return;
    const [go, gv] = grooveAt(p, l, ch, ci), tt = t + go * sd;
    let hit = false, hv = 0, ht = Infinity;
    const v = +c.steps[l];
    if (v) { trig(ch, tt, null, sd * .9, Math.min(1, v) * .95 * gv, 0, true); hit = true; hv = Math.min(1, v) * gv; ht = tt; }
    for (const n of c.notes) if (n.s >= l && n.s < l + 1) { const nt = tt + (n.s - l) * sd; trig(ch, nt, n.p, n.l * sd * .98, (n.v ?? .8) * gv, n.b || 0); hit = true; hv = Math.max(hv, (n.v ?? .8) * gv); ht = Math.min(ht, nt); }
    if (hit && duckers[ch.id]) duck(duckers[ch.id], tt);
    if (hit && duckers._asc && duckers._asc.has(ch.id)) ascHit(ht, hv);
  });
}
// everything that sounds at song step `pos`, scheduled at `nextT`
function stepSong(pos, nextT, sd, solo, duckers) {
  const S = B.S, t = nextT + (pos % 2 ? S.swing * sd * .5 : 0);
  if (duckers._rh && +duckers._rh[pos % 16]) ascHit(t, +duckers._rh[pos % 16], true);
  for (const a of S.autos) { const v = B.autoAt(a, pos); if (v != null) applyAuto(a, v, nextT, solo); }
  S.clips.forEach(k => {
    if (S.tracks[k.t] && S.tracks[k.t].mute) return;
    if (k.a) { audioClip(k, pos, nextT, sd); return; }
    const p = B.pat(k.p); if (!p) return;
    const l = pos - k.s; if (l >= 0 && l < B.clipLen(k)) fire(p, ((k.off || 0) + l) % p.len, t, sd, solo, duckers);
  });
}
let fresh = true; // the first step after starting, looping or seeking: clips already under way start partway in
const srcs = new Set();
function audioClip(k, pos, nextT, sd) {
  const L = B.clipLen(k); if (pos + 1 <= k.s || pos >= k.s + L) return;
  const starts = k.s >= pos && k.s < pos + 1; if (!starts && !fresh) return;
  const take = B.take(k.a), ch = take && B.chan(take.ch), buf = take && B.vocalBuffer && B.vocalBuffer(take); if (!buf || !ch) return;
  const off0 = k.off || 0, off = off0 + (starts ? 0 : (pos - k.s) * sd), dur = B.clipSec(k) - (off - off0); if (dur <= .01 || off >= buf.duration) return;
  clipSrc(ch, buf, Math.max(starts ? nextT + (k.s - pos) * sd : nextT, E.live ? E.ac.currentTime : 0), off, dur);
}
// one stretch of a take, with 4 ms fades at both ends so cuts never click
function clipSrc(ch, buf, when, off, dur) {
  dur = Math.min(dur, buf.duration - off); if (dur <= .005) return;
  const src = E.ac.createBufferSource(), g = E.ac.createGain(), f = Math.min(.004, dur / 3);
  src.buffer = buf; src.connect(g); g.connect(vchain(ch).in);
  g.gain.setValueAtTime(0, when); g.gain.linearRampToValueAtTime(1, when + f);
  g.gain.setValueAtTime(1, when + dur - f); g.gain.linearRampToValueAtTime(0, when + dur);
  src.start(when, off, dur);
  if (E.live) { const o = {src, g}; srcs.add(o); src.onended = () => { srcs.delete(o); try { g.disconnect(); } catch (e) {} }; }
}
function fadeOut(o, at, stopAt) {
  try { const g = o.g.gain; g.cancelScheduledValues(at); g.setValueAtTime(g.value, at); g.setTargetAtTime(0, at, .004); o.src.stop(stopAt ?? at + .03); } catch (e) {}
}
function stopClips() { const now = LIVE ? LIVE.ac.currentTime : 0; for (const o of srcs) fadeOut(o, now); srcs.clear(); fresh = true; stopSmp(); }
A.stopClips = stopClips;
// after an edit while the song plays (a clip moved, cut or deleted, a track muted, a take re-tuned): what you hear follows at once
A.refreshClips = () => {
  if (!playing || B.S.mode != 'song' || !LIVE) return;
  const keep = E; E = LIVE;
  try {
    const now = LIVE.ac.currentTime, t0 = now + .015;
    for (const o of srcs) fadeOut(o, now);
    srcs.clear();
    // the steps already scheduled, split where a loop jumps back
    const i0 = hist.findIndex(h => h.t + h.sd > t0); if (i0 < 0) return;
    const runs = [];
    for (let i = i0; i < hist.length; i++) { const h = hist[i], r = runs[runs.length - 1]; if (r && h.pos == r.at[r.at.length - 1].pos + 1) r.at.push(h); else runs.push({at:[h]}); }
    runs.forEach((r, j) => {
      const h0 = r.at[0], last = r.at[r.at.length - 1], end = j + 1 < runs.length ? runs[j + 1].at[0].t : Infinity;
      const T = j ? h0.t : Math.max(t0, h0.t), P = h0.pos + (T - h0.t) / h0.sd;
      B.S.clips.forEach(k => {
        if (!k.a || (B.S.tracks[k.t] && B.S.tracks[k.t].mute)) return;
        const L = B.clipLen(k); if (k.s + L <= P || k.s >= last.pos + 1) return;
        const take = B.take(k.a), ch = take && B.chan(take.ch), buf = take && B.vocalBuffer && B.vocalBuffer(take); if (!buf || !ch) return;
        let when, off = k.off || 0, dur = B.clipSec(k);
        if (k.s <= P) { const into = (P - k.s) * h0.sd; when = T; off += into; dur -= into; }
        else { const h = r.at.find(h => k.s >= h.pos && k.s < h.pos + 1); if (!h) return; when = h.t + (k.s - h.pos) * h.sd; }
        dur = Math.min(dur, end - when);
        if (dur > .01 && off < buf.duration) clipSrc(ch, buf, when, off, dur);
      });
    });
  } finally { E = keep; }
};
function stepPattern(p, l, nextT, sd, solo, duckers) {
  if (duckers._rh && +duckers._rh[l % 16]) ascHit(nextT + (l % 2 ? B.S.swing * sd * .5 : 0), +duckers._rh[l % 16], true);
  fire(p, l, nextT + (l % 2 ? B.S.swing * sd * .5 : 0), sd, solo, duckers);
}

/* ---------- live transport ---------- */
let playing = false, timer = 0, nextT = 0, pos = 0, hist = [];
const stepDur = () => 60 / B.S.bpm / 4;
A.loopLen = () => B.S.mode == 'song' ? B.songLen() : B.curPat().len;
A.isPlaying = () => playing;
A.start = (o = {}) => {
  if (scp) A.ascPreview(false);
  A.ensure();
  if (playing) return;
  playing = true; stopClips();
  pos = B.S.mode == 'song' ? Math.min(B.S.start * 16, A.loopLen() - 1) : 0;
  const lp = B.S.mode == 'song' && B.S.loop;
  if (lp && (pos < lp.a || pos >= lp.b)) pos = lp.a;
  nextT = Math.max(LIVE.ac.currentTime + .05, o.at || 0); hist = []; A.t0 = nextT; A.pos0 = pos;
  tick(); timer = setInterval(tick, 20);
  B.emit('transport');
};
function reset() {
  if (!LIVE) return;
  LIVE.RT = {};
  const t = LIVE.ac.currentTime;
  for (const id in LIVE.strips) { const s = LIVE.strips[id]; s.dk.gain.cancelScheduledValues(t); s.dk.gain.setTargetAtTime(s.base, t, .02); }
  A.sync();
}
A.pause = () => { playing = false; held = null; clearInterval(timer); hist = []; stopClips(); reset(); B.emit('transport'); };
// dragging the playhead while playing: hold() keeps playback waiting at a spot (silent), seek() plays on from a spot.
// A spot is a song step in Song mode, a step of the pattern in Pattern mode; fractions start the next step on time.
let held = null;
A.held = () => held != null;
A.hold = s => {
  if (!playing) return;
  if (held == null) { clearInterval(timer); timer = 0; hist = []; cutVoices(); stopClips(); }
  held = B.clamp(s, 0, Math.max(0, A.loopLen() - .001));
};
A.seek = s => {
  if (!playing) return;
  clearInterval(timer); cutVoices(); stopClips();
  const sd = stepDur(), L = A.loopLen(); s = B.clamp(s, 0, Math.max(0, L - .001)); held = null;
  const k = Math.ceil(s - 1e-6);
  pos = k; nextT = LIVE.ac.currentTime + .03 + (k - s) * sd;
  // the step just before, never played: it keeps the playhead on screen until the first step starts
  hist = [{pos:k - 1, t:nextT - sd, sd}];
  tick(); timer = setInterval(tick, 20);
  B.emit('seek', s);
};
A.stop = () => { A.pause(); B.emit('stopped'); };
A.modeChanged = () => { stopClips(); if (playing) { pos = B.S.mode == 'song' ? (B.S.loop ? B.S.loop.a : B.S.start * 16) : 0; } if (B.S.mode != 'song') reset(); };
A.clickAt = (t, accent) => { const keep = E; E = LIVE; try { click(t, accent); } finally { E = keep; } };
// the metronome and count-in: a click, a woodblock or a beep, at the volume set in Settings
function click(t, accent) {
  const ac = E.ac, g = ac.createGain(), vol = (+B.cfg('metroVol') || 0) / .7, kind = B.cfg('metroSound'), peak = (accent ? .3 : .18) * vol;
  if (peak <= 0) return;
  let src;
  if (kind == 'wood') {
    src = ac.createBufferSource(); src.buffer = E.noiseBuf; const bp = ac.createBiquadFilter(); bp.type = 'bandpass'; bp.frequency.value = accent ? 2100 : 1500; bp.Q.value = 9;
    src.connect(bp); bp.connect(g); g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(peak * 3.2, t + .001); g.gain.exponentialRampToValueAtTime(.0008, t + .035);
  } else {
    src = ac.createOscillator(); src.type = kind == 'beep' ? 'square' : 'sine'; src.frequency.value = kind == 'beep' ? (accent ? 1000 : 800) : accent ? 1760 : 1320;
    src.connect(g); g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(kind == 'beep' ? peak * .45 : peak, t + .001);
    if (kind == 'beep') { g.gain.setValueAtTime(peak * .45, t + .045); g.gain.linearRampToValueAtTime(0, t + .06); } else g.gain.exponentialRampToValueAtTime(.0008, t + .05);
  }
  g.connect(E.master); src.start(t); src.stop(t + .07);
}
function tick() {
  E = LIVE;
  const S = B.S, sd = stepDur(), solo = S.channels.some(c => c.solo), duckers = duckMap(solo);
  while (nextT < LIVE.ac.currentTime + engine().ahead) {
    const lp = S.mode == 'song' && S.loop;
    if (lp ? pos >= lp.b : pos >= A.loopLen()) { pos = lp ? lp.a : 0; if (S.mode == 'song') { for (const o of srcs) fadeOut(o, Math.max(LIVE.ac.currentTime, nextT - .012), nextT + .006); srcs.clear(); fresh = true; } }
    if (B.L.metro && pos % 4 == 0) click(nextT, pos % 16 == 0 && B.cfg('metroAccent'));
    if (S.mode == 'song') { stepSong(pos, nextT, sd, solo, duckers); fresh = false; }
    else stepPattern(B.curPat(), pos, nextT, sd, solo, duckers);
    hist.push({pos, t:nextT, sd}); if (hist.length > 64) hist.shift();
    nextT += sd; pos++;
  }
}

/* ---------- offline render for export ---------- */
// what: 'song' | 'loop' | 'pattern'; render() resolves {buffer, seconds}
A.renderRange = (what, repeats = 1) => {
  const S = B.S;
  if (what == 'pattern') return {a:0, b:B.curPat().len * repeats};
  if (what == 'loop' && S.loop) return {a:S.loop.a, b:S.loop.b};
  return {a:0, b:B.songLen()};
};
A.render = async ({what = 'song', repeats = 1, tail = true, sampleRate = 44100, onProgress} = {}) => {
  if (B.smpWait) await B.smpWait();
  const S = B.S, sd = stepDur(), {a, b} = A.renderRange(what, repeats);
  const lead = .02, seconds = lead + (b - a) * sd + (tail ? 3 : .4);
  const OAC = window.OfflineAudioContext || window.webkitOfflineAudioContext;
  const oc = new OAC(2, Math.ceil(seconds * sampleRate), sampleRate);
  const keep = E;
  try {
    E = build(oc, false);
    syncE(true);
    for (const id in E.strips) E.strips[id].dk.gain.value = E.strips[id].base;
    const solo = S.channels.some(c => c.solo), duckers = duckMap(solo), p = B.curPat(), wasFresh = fresh;
    fresh = true;
    for (let i = a; i < b; i++) {
      const t = lead + (i - a) * sd;
      if (what == 'pattern') stepPattern(p, i % p.len, t, sd, solo, duckers);
      else { stepSong(i, t, sd, solo, duckers); fresh = false; }
    }
    fresh = wasFresh;
  } finally { E = keep; }
  if (onProgress && oc.suspend) {
    const n = 24, q = 128 / sampleRate;
    for (let k = 1; k < n; k++) {
      const at = Math.floor(seconds * k / n / q) * q;
      try { oc.suspend(at).then(() => { onProgress(k / n); oc.resume(); }); } catch (e) { break; }
    }
  }
  const buffer = await oc.startRendering();
  onProgress && onProgress(1);
  return {buffer, seconds};
};

/* ---------- one take on its own: preview in the vocal studio, and its own WAV ---------- */
let pv = null;
// opt.buf plays another buffer of the take (the noise being removed), opt.dry skips the track's effects.
// Starting and stopping fade over a few milliseconds, so a preview can be swapped for a re-tuned one mid-play without a click.
A.playTake = (take, from = 0, opt = {}) => {
  A.stopTake(); A.ensure();
  const ch = B.chan(take.ch), buf = opt.buf || (B.vocalBuffer && B.vocalBuffer(take)); if (!ch || !buf) return null;
  const keep = E; E = LIVE;
  try {
    syncE(playing);
    const ac = LIVE.ac, src = ac.createBufferSource(), g = ac.createGain(), t = ac.currentTime + .02;
    src.buffer = buf; src.connect(g); g.connect(opt.dry ? LIVE.master : vchain(ch).in);
    g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(1, t + .008);
    src.start(t, Math.max(0, Math.min(from, buf.duration - .01)));
    pv = {src, g, t, from, take}; src.onended = () => { if (pv && pv.src == src) { pv = null; B.emit('takeEnded'); } };
  } finally { E = keep; }
  return pv;
};
// where a live microphone goes to be heard through a vocal track's effects (monitoring while recording)
A.vocalIn = ch => { A.ensure(); const keep = E; E = LIVE; try { syncE(playing); return vchain(ch).in; } finally { E = keep; } };
A.stopTake = () => { if (pv) { const o = pv; pv = null; try { const t = LIVE.ac.currentTime; o.g.gain.cancelScheduledValues(t); o.g.gain.setValueAtTime(o.g.gain.value, t); o.g.gain.linearRampToValueAtTime(0, t + .01); o.src.stop(t + .015); } catch (e) {} } };
A.takePos = () => pv && LIVE ? {take:pv.take, sec:pv.from + Math.max(0, LIVE.ac.currentTime - pv.t)} : null;
A.renderTake = async (take, sampleRate = 44100) => {
  const ch = B.chan(take.ch), buf = B.vocalBuffer && B.vocalBuffer(take); if (!ch || !buf) return null;
  const OAC = window.OfflineAudioContext || window.webkitOfflineAudioContext, oc = new OAC(2, Math.ceil((buf.duration + 1.5) * sampleRate), sampleRate), keep = E;
  try {
    E = build(oc, false); syncE(false);
    for (const id in E.strips) E.strips[id].dk.gain.value = E.strips[id].base;
    const s = strip(ch); s.out.gain.value = ch.vol * ch.vol;
    const src = oc.createBufferSource(); src.buffer = buf; src.connect(vchain(ch).in); src.start(.01);
  } finally { E = keep; }
  return oc.startRendering();
};

/* the sidechain autopilot listens to channels on their own and dry: one hit of the kick, or the part a channel plays */
A.renderPart = async (ch, o = {}) => {
  const sr = o.sr || 22050, sd = stepDur(), OAC = window.OfflineAudioContext || window.webkitOfflineAudioContext;
  const has = d => d && ((d.steps || []).some(v => +v) || (d.notes || []).length);
  let d = null, plen = 16;
  if (!o.hit) { const cur = B.curPat(); if (has(cur.data[ch.id])) { d = cur.data[ch.id]; plen = cur.len; } else { const p = B.S.patterns.find(q => has(q.data[ch.id])); if (p) { d = p.data[ch.id]; plen = p.len; } } if (!d) return null; }
  const steps = o.hit ? 0 : Math.min(64, plen), dur = o.hit ? .9 : steps * sd + .5;
  const oc = new OAC(1, Math.ceil(dur * sr), sr), keep = E;
  try {
    E = build(oc, false); syncE(false);
    for (const id in E.strips) E.strips[id].out.gain.value = 0;
    const s = strip(ch); s.out.gain.value = Math.max(1e-4, ch.vol * ch.vol); s.rs.gain.value = 0; s.ds.gain.value = 0;
    const t0 = .01;
    if (o.hit) trig(ch, t0, null, .5, .95, 0, true);
    else for (let l = 0; l < steps; l++) { const tt = t0 + l * sd, v = +d.steps[l]; if (v) trig(ch, tt, null, sd * .9, Math.min(1, v) * .95, 0, true); for (const n of d.notes) if (n.s >= l && n.s < l + 1) trig(ch, tt + (n.s - l) * sd, n.p, n.l * sd * .98, n.v ?? .8, n.b || 0); }
  } finally { E = keep; }
  return oc.startRendering();
};

/* ---------- meters ---------- */
A.posNow = () => {
  if (!playing || !LIVE) return -1;
  if (held != null) return held;
  const now = LIVE.ac.currentTime;
  for (let i = hist.length - 1; i >= 0; i--) { const e = hist[i]; if (e.t <= now) return e.pos + Math.min(.999, (now - e.t) / e.sd); }
  return -1;
};
const buf = new Float32Array(2048);
function pk(an) { an.getFloatTimeDomainData(buf); let m = 0; for (let i = 0; i < an.fftSize; i++) { const v = buf[i] < 0 ? -buf[i] : buf[i]; if (v > m) m = v; } return m; }
A.peaks = id => { if (!LIVE) return null; const a = id == 'master' ? LIVE.mAn : LIVE.strips[id] && LIVE.strips[id].an; return a ? [pk(a[0]), pk(a[1])] : null; };
const spec = new Float32Array(1024);
A.spectrum = id => { if (!LIVE) return null; const an = id == 'master' ? LIVE.mSa : LIVE.strips[id] && LIVE.strips[id].sa; if (!an) return null; an.getFloatFrequencyData(spec); return spec; };
const wave = new Float32Array(2048);
A.wave = () => { if (!LIVE) return null; LIVE.mAn[0].getFloatTimeDomainData(wave); return wave; };
A.rate = () => LIVE ? LIVE.ac.sampleRate : 48000;
A.voices = () => voices;
})();
