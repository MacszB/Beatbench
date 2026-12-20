/* Beatbench vocals: vocal tracks and their takes (record, import, demo), the processing queue (noise clean-up, auto-tune and the
   offline half of the voice changer and harmonies), and the Vocal studio window. Audio stays in this browser (IndexedDB); the
   project only names the takes (and keeps their note edits). */
(() => {
const B = BB, $ = B.$, $$ = B.$$, V = B.VDSP;

/* ---------- audio storage ---------- */
const IDB = (() => {
  let dbp = null;
  const open = () => dbp = dbp || new Promise((res, rej) => {
    try { const r = indexedDB.open('beatbench-audio', 1); r.onupgradeneeded = () => r.result.createObjectStore('takes'); r.onsuccess = () => res(r.result); r.onerror = () => rej(r.error); }
    catch (e) { rej(e); }
  });
  const run = async (mode, fn) => { const db = await open(); return new Promise((res, rej) => { const t = db.transaction('takes', mode), q = fn(t.objectStore('takes')); t.oncomplete = () => res(q && q.result); t.onerror = () => rej(t.error); t.onabort = () => rej(t.error); }); };
  return {put:(id, v) => run('readwrite', st => st.put(v, id)), get:id => run('readonly', st => st.get(id)), del:id => run('readwrite', st => st.delete(id)), keys:() => run('readonly', st => st.getAllKeys())};
})();

/* ---------- takes in memory ---------- */
// id -> {raw, sr, pre (room sound from the count-in), clean:{key, data, info}, an, proc:{key, buf, curve}, rawBuf, peaks, noiseBuf}
const TK = new Map();
const mkBuf = (data, sr, data2) => { const b = new AudioBuffer({length:Math.max(1, data.length), sampleRate:sr, numberOfChannels:data2 ? 2 : 1}); b.copyToChannel(data, 0); if (data2) b.copyToChannel(data2, 1); return b; };
const vocals = () => B.S.channels.filter(c => c.type == 'vocal');
const takesOf = ch => (B.S.takes || []).filter(t => t.ch == ch.id);
// the notes auto-tune may land on: the track's own pick of notes, or a key and scale (the song's by default)
const maskOf = ch => {
  const t = ch.vox.tune;
  if (t.scale == 'custom' && typeof t.notes == 'string' && t.notes.length == 12) return [...t.notes].map(c => c == '1');
  const key = t.key == 'auto' ? B.S.key || 0 : +t.key, sc = t.scale == 'auto' ? B.S.scale : t.scale, iv = B.SCALES[sc];
  return Array.from({length:12}, (_, pc) => !iv || iv.includes(((pc - key) % 12 + 12) % 12));
};
const cleanKey = ch => { const c = ch.vox.clean; return c.on ? JSON.stringify([c.amt, c.sens, c.gate, c.low, c.hum]) : 'off'; };
const keyOf = take => {
  const ch = B.chan(take.ch); if (!ch) return '';
  const {tune, fx, harm, clean} = ch.vox, m = maskOf(ch).map(Number).join(''), hOn = harm.a != 'off' || harm.b != 'off';
  return JSON.stringify([cleanKey(ch), tune.on ? [tune.speed, tune.amt, tune.human, tune.flex, tune.natvib, m] : 0, fx.pitch, fx.formant, fx.robot, fx.whisper, fx.vocoder, fx.octave, fx.octup, fx.vib, fx.vibRate,
    hOn ? [harm.a, harm.b, harm.level, harm.width, harm.loose, m] : 0, clean.on ? clean.breath : 0, take.edits || 0]);
};
const settingsOf = ch => ({tune:ch.vox.tune, fx:ch.vox.fx, harm:ch.vox.harm, clean:ch.vox.clean});
// what plays: the processed take (or the previous version while a new one is being made), or the recording as it came in.
// While "Hold for original" is held, always the recording as it came in.
let bypass = false;
B.vocalBuffer = take => {
  const e = TK.get(take.id); if (!e || !e.raw) return null;
  if (!bypass && e.proc && e.proc.buf) return e.proc.buf;
  return e.rawBuf || (e.rawBuf = mkBuf(e.raw, e.sr));
};
B.takeReady = id => !!(TK.get(id) && TK.get(id).raw);
// a coarse waveform for drawing (max level per 1/200 s)
B.takePeaks = take => {
  const e = TK.get(take.id); if (!e || !e.raw) return null;
  const key = e.proc && e.proc.buf ? e.proc.key : 'raw';
  if (e.peaks && e.peaks.key == key) return e.peaks;
  const b = e.proc && e.proc.buf, ds = b ? Array.from({length:b.numberOfChannels}, (_, c) => b.getChannelData(c)) : [e.raw], d = ds[0];
  const per = Math.max(1, Math.round(e.sr / 200)), n = Math.ceil(d.length / per), out = new Float32Array(n);
  for (let i = 0; i < n; i++) { let m = 0; for (const z of ds) for (let j = i * per, k = Math.min(z.length, j + per); j < k; j++) { const v = z[j] < 0 ? -z[j] : z[j]; if (v > m) m = v; } out[i] = m; }
  return e.peaks = {key, data:out, rate:200};
};
// what noise clean-up takes out of a take (for "Hear what's removed")
function noiseBuf(take) {
  const e = TK.get(take.id); if (!e || !e.raw || !e.clean || e.clean.data === e.raw) return null;
  if (e.noiseBuf && e.noiseBuf.k === e.clean) return e.noiseBuf.b;
  const d = new Float32Array(e.raw.length); for (let i = 0; i < d.length; i++) d[i] = e.raw[i] - e.clean.data[i];
  return (e.noiseBuf = {k:e.clean, b:mkBuf(d, e.sr)}).b;
}

/* ---------- processing queue: clean-up, then finding the notes, then tuning and effects ---------- */
const queue = new Set(); let qBusy = false, status = null;
const setStatus = s => { status = s; const el = $('#vocBusy'); if (el) { el.hidden = !s; el.textContent = s ? s.text + (s.p != null ? ` ${Math.round(s.p * 100)}%` : '') : ''; } };
function want(take, first) { if (first) { const rest = [...queue]; queue.clear(); queue.add(take.id); rest.forEach(id => queue.add(id)); } else queue.add(take.id); pump(); }
async function pump() {
  if (qBusy) return; qBusy = true;
  try {
    while (queue.size) {
      const id = queue.values().next().value; queue.delete(id);
      const take = B.take(id), e = TK.get(id), ch = take && B.chan(take.ch); if (!take || !e || !e.raw || !ch) continue;
      const key = keyOf(take); if (e.proc && e.proc.key == key) continue;
      const say = label => p => setStatus({text:`${label} ${take.name}`, p});
      const ck = cleanKey(ch);
      if (!e.clean || e.clean.key != ck) {
        if (ch.vox.clean.on) { say('Cleaning up')(0); const r = await V.clean(e.raw, e.sr, e.pre, {...ch.vox.clean}, say('Cleaning up')); e.clean = {key:ck, data:r.y, info:r.info}; }
        else e.clean = {key:ck, data:e.raw, info:null};
        e.an = null;
      }
      if (!e.an) { say('Finding the notes in')(0); e.an = await V.analyze(e.clean.data, e.sr, say('Finding the notes in')); }
      const s = settingsOf(ch), mask = maskOf(ch);
      if (V.neutral(s, take.edits)) e.proc = {key, buf:ch.vox.clean.on ? mkBuf(e.clean.data, e.sr) : null, curve:V.shiftCurve(e.an, {on:false}, mask, {})};
      else {
        say('Tuning')(null);
        const r = await V.process(e.clean.data, e.sr, e.an, s, mask, (label, p) => setStatus({text:`${label} ${take.name}`, p}), take.edits);
        e.proc = {key, buf:mkBuf(r.y, e.sr, r.y2), curve:{shift:r.shift, target:r.target, note:r.note}};
      }
      e.peaks = null;
      if (B.S.clips.some(k => k.a == id)) B.audio.refreshClips();
      // a preview of this take that is playing carries on with the new version, from where it was
      if (pv && pv.take.id == id) replay();
      if (B.win.isOpen('voc')) { drawGraph(); const ci = $('#vocCleanInfo'), c = curTrack(); if (ci && c) ci.textContent = cleanMsg(c, B.take(B.L.vocTake)); }
      B.dirty('list');
    }
  } catch (err) { console.error(err); B.toast('Processing the vocal failed: ' + (err && err.message || err)); }
  finally { qBusy = false; setStatus(null); }
}
let rt = 0;
// after a change to a track's settings: redo its takes (the one on screen first)
function reprocess(ch) { clearTimeout(rt); rt = setTimeout(() => { const sel = B.take(B.L.vocTake); if (sel && sel.ch == ch.id) want(sel, true); takesOf(ch).forEach(t => want(t)); }, 150); }
B.reprocessVocals = () => vocals().forEach(reprocess);

/* ---------- loading takes saved in this browser ---------- */
async function loadTakes() {
  for (const t of B.S.takes || []) {
    if (TK.has(t.id)) { want(t); continue; }
    try { const rec = await IDB.get(t.id); if (rec && rec.raw) { TK.set(t.id, {raw:rec.raw, sr:rec.sr, pre:rec.pre || null}); want(t); } else TK.set(t.id, {missing:true}); }
    catch (e) { TK.set(t.id, {missing:true}); }
  }
  B.dirty('list', 'voc', 'rack');
}
B.takeMissing = id => !!(TK.get(id) && TK.get(id).missing);
B.on('reload', () => setTimeout(loadTakes, 0));
B.on('boot', () => setTimeout(loadTakes, 0));

/* ---------- making takes ---------- */
function newTrack(name) {
  B.commit(); const c = B.mkVocal(name || (vocals().length ? 'Vocals ' + (vocals().length + 1) : 'Vocals'));
  B.S.channels.push(c); B.L.vocCh = c.id; B.S.sel = c.id; B.audio.ensure(); B.audio.sync();
  B.dirty('rack', 'mix', 'voc', 'roll'); B.save(); B.saveL();
  return c;
}
B.addVocalTrack = name => { const c = newTrack(name); B.win.open('voc'); B.toast(c.name + ' added · record or import a vocal'); return c; };
const curTrack = () => { const c = B.chan(B.L.vocCh); return c && c.type == 'vocal' ? c : vocals()[0] || null; };
// a playlist track for a vocal track: one it already uses, one named after it, or the first empty one
function laneFor(ch) {
  const T = B.S.tracks;
  if (ch.vox.track != null && T[ch.vox.track]) return ch.vox.track;
  let i = T.findIndex(t => B.norm(t.name) == B.norm(ch.name));
  if (i < 0) i = T.findIndex((t, j) => !B.S.clips.some(k => k.t == j));
  if (i < 0) { T.push({name:ch.name, mute:false}); i = T.length - 1; }
  if (/^Track \d+$/.test(T[i].name)) T[i].name = ch.name;
  ch.vox.track = i; return i;
}
async function addTake(raw, sr, {ch, name, at, pre} = {}) {
  B.commit();
  B.S.takes = B.S.takes || [];
  ch = ch && B.chan(ch.id) ? ch : curTrack() || (() => { const c = B.mkVocal(); B.S.channels.push(c); return c; })();
  const id = B.nid(), take = {id, ch:ch.id, name:name || `Take ${takesOf(ch).length + 1}`, dur:raw.length / sr, sr};
  B.S.takes.push(take); TK.set(id, {raw, sr, pre:pre || null});
  B.L.vocCh = ch.id; B.L.vocTake = id;
  const s = at ? at.s : B.S.start * 16, t = at && at.t != null ? at.t : laneFor(ch), k = {a:id, t, s};
  B.S.clips.push(k);
  const end = Math.ceil((s + B.clipLen(k)) / 16) + 2; if (end > B.S.bars) B.S.bars = end;
  B.audio.ensure(); B.audio.sync(); B.dirty('list', 'rack', 'mix', 'voc'); B.save(); B.saveL();
  try { await IDB.put(id, {raw, sr, pre:pre || null}); } catch (e) { B.toast('This browser could not store the recording, so it will be gone after a reload. Save it as an MP3 to keep it.'); }
  want(take, true);
  return take;
}
B.importAudio = async (file, at) => {
  try {
    const ac = B.audio.ensure(), buf = await ac.decodeAudioData(await file.arrayBuffer());
    if (buf.duration > 600) { B.toast('That file is over 10 minutes. Trim it and try again.'); return null; }
    const raw = new Float32Array(buf.length);
    for (let c = 0; c < buf.numberOfChannels; c++) { const d = buf.getChannelData(c); for (let i = 0; i < d.length; i++) raw[i] += d[i] / buf.numberOfChannels; }
    const take = await addTake(raw, buf.sampleRate, {name:file.name.replace(/\.[^.]+$/, '').slice(0, 40), at});
    B.win.open('voc'); B.toast(`${take.name} imported · ${take.dur.toFixed(1)} s`);
    return take;
  } catch (e) { B.toast("That file couldn't be read as audio. Try a WAV, MP3, M4A or OGG file."); return null; }
};

/* ---------- a synthesized demo vocal: a slightly out-of-tune 'aah-ooh' line to try the tools on ---------- */
B.demoVocal = async () => {
  const sr = 44100, beat = 60 / B.S.bpm, key = B.S.scale && B.S.scale != 'off' ? B.S.key : 9, iv = B.SCALES[B.S.scale] || B.SCALES.minor;
  const root = 48 + ((key - 48) % 12 + 12) % 12 + (key < 5 ? 12 : 0), deg = [4, 3, 2, 0, 2, 3, 4, 7, 4, 2], len = deg.length * beat + .5;
  const oc = new OfflineAudioContext(1, Math.ceil(len * sr), sr), osc = oc.createOscillator(), src = oc.createGain(), out = oc.createGain();
  osc.type = 'sawtooth';
  const VOW = {a:[730, 1090, 2440, 3400], o:[570, 840, 2410, 3300], e:[530, 1840, 2480, 3500], i:[300, 2200, 2950, 3600], u:[320, 870, 2240, 3300]}, seq = 'aoeaiuoaea';
  const fb = [0, 1, 2, 3].map(j => { const f = oc.createBiquadFilter(); f.type = 'bandpass'; f.Q.value = [6, 9, 12, 12][j]; const g = oc.createGain(); g.gain.value = [1, .55, .3, .15][j]; src.connect(f); f.connect(g); g.connect(out); return f; });
  osc.connect(src); out.connect(oc.destination);
  const noise = oc.createBufferSource(), nb = oc.createBuffer(1, sr, sr), nd = nb.getChannelData(0); for (let i = 0; i < nd.length; i++) nd[i] = Math.random() * 2 - 1;
  noise.buffer = nb; noise.loop = true; const nh = oc.createBiquadFilter(); nh.type = 'highpass'; nh.frequency.value = 2500; const ng = oc.createGain(); ng.gain.value = 0; noise.connect(nh); nh.connect(ng); ng.connect(oc.destination);
  out.gain.value = 0;
  deg.forEach((d, i) => {
    const t = .2 + i * beat, oct = Math.floor(d / iv.length), note = root + iv[((d % iv.length) + iv.length) % iv.length] + 12 * oct;
    const off = (Math.sin(i * 2.7) * 32 + 12) / 100, f = 440 * Math.pow(2, (note - 69 + off) / 12), flat = f * Math.pow(2, -.9 / 12);
    osc.frequency.setValueAtTime(flat, t); osc.frequency.linearRampToValueAtTime(f, t + .09);
    for (let k = 0; k < 8; k++) osc.frequency.linearRampToValueAtTime(f * Math.pow(2, (k % 2 ? .3 : -.3) * Math.min(1, k / 3) / 12), t + .18 + k * .045);
    const vw = VOW[seq[i]]; fb.forEach((F, j) => F.frequency.setTargetAtTime(vw[j], t, .03));
    out.gain.setTargetAtTime(.9, t, .02); out.gain.setTargetAtTime(0, t + beat * .82, .04);
    ng.gain.setTargetAtTime(.08, t - .03, .01); ng.gain.setTargetAtTime(0, t + .02, .015);
  });
  osc.start(0); noise.start(0);
  const ren = await oc.startRendering(), d = ren.getChannelData(0); let m = 0; for (const v of d) m = Math.max(m, Math.abs(v));
  const raw = new Float32Array(d.length); for (let i = 0; i < d.length; i++) raw[i] = d[i] * (.7 / (m || 1));
  const take = await addTake(raw, sr, {name:'Demo vocal (synth)'});
  B.win.open('voc'); B.toast('Demo vocal added · try the presets on it');
  return take;
};

/* ---------- recording ---------- */
let rec = null;
// inside Claude the frame may not use the microphone at all (Chromium says so up front)
const micBlocked = () => { try { const fp = document.permissionsPolicy || document.featurePolicy; return !!(fp && fp.allowsFeature && !fp.allowsFeature('microphone')); } catch (e) { return false; } };
async function openMic() {
  // the browser's own noise filter is optional (it can't be undone); Beatbench's clean-up works on the take afterwards
  const base = {echoCancellation:false, noiseSuppression:!!B.L.vocLiveNS, autoGainControl:false, channelCount:1};
  if (B.L.vocMic) { try { return await navigator.mediaDevices.getUserMedia({audio:{...base, deviceId:{exact:B.L.vocMic}}}); } catch (e) { if (e.name != 'OverconstrainedError' && e.name != 'NotFoundError') throw e; B.L.vocMic = ''; B.saveL(); } }
  return navigator.mediaDevices.getUserMedia({audio:base});
}
async function record() {
  if (rec) { stopRecording(); return; }
  // inside Claude (or any page that embeds Beatbench without the microphone) Record explains how to record for real
  const framed = B.hosted() || micBlocked() || (() => { try { return window.self !== window.top; } catch (e) { return true; } })();
  if (!navigator.mediaDevices || !navigator.mediaDevices.getUserMedia || micBlocked()) { framed ? recHelp() : noMic(); return; }
  const ac = B.audio.ensure();
  let stream;
  try { stream = await openMic(); }
  catch (e) { if (framed && (e.name == 'NotAllowedError' || e.name == 'SecurityError')) recHelp(); else noMic(e); return; }
  listMics();
  const ch = curTrack() || newTrack();
  if (B.audio.isPlaying()) B.audio.stop();
  if (B.S.mode != 'song') B.setMode('song');
  const srcN = ac.createMediaStreamSource(stream), proc = ac.createScriptProcessor(4096, 1, 1), sink = ac.createGain(), mon = ac.createGain();
  sink.gain.value = 0; mon.gain.value = B.L.vocMon ? 1 : 0;
  // monitoring goes through the track's live effects (compressor, de-esser, tone, reverb...)
  srcN.connect(proc); proc.connect(sink); sink.connect(ac.destination); srcN.connect(mon); mon.connect(B.cfg('monitorFx') ? B.audio.vocalIn(ch) : B.audio.ctx().destination);
  // with noise cancel on and no count-in, a short pause first lets Beatbench hear the room on its own
  const beat = 60 / B.S.bpm, count = B.L.vocCount !== false ? 4 * (+B.cfg('countIn') || 1) : 0, t0 = ac.currentTime + (count || !ch.vox.clean.on ? .15 : .7), songT0 = t0 + count * beat;
  rec = {stream, srcN, proc, sink, mon, chunks:[], first:null, songT0, step:B.S.start * 16, ch, level:0, t0:performance.now() + (songT0 - ac.currentTime) * 1000};
  proc.onaudioprocess = ev => {
    const d = ev.inputBuffer.getChannelData(0); if (!rec) return;
    if (rec.first == null) rec.first = ev.playbackTime - ev.inputBuffer.duration;
    rec.chunks.push(new Float32Array(d)); let m = 0; for (let i = 0; i < d.length; i += 4) m = Math.max(m, Math.abs(d[i])); rec.level = Math.max(m, rec.level * .8);
  };
  for (let i = 0; i < count; i++) B.audio.clickAt(t0 + i * beat, i % 4 == 0 && B.cfg('metroAccent'));
  B.audio.start({at:songT0});
  render(); B.toast((count ? `Count-in… sing after the ${count} clicks` : 'Recording') + ' · press Stop when done · headphones keep the beat out of your take');
}
function noMic(e) {
  const n = e && e.name;
  B.toast(n == 'NotAllowedError' || n == 'SecurityError' ? "The browser refused the microphone. Allow it (the mic icon by the address bar, or the site settings), then press Record again."
    : n == 'NotReadableError' ? 'The microphone is busy or switched off. Close other apps using it, then press Record again.'
    : "No microphone was found. Plug one in, or record with any voice recorder and choose Import audio.");
}
// the microphones on this computer, for the picker next to Record (names show once the browser has allowed one)
async function listMics() {
  const sel = $('#vocMic'); if (!sel || B.hosted() || !navigator.mediaDevices || !navigator.mediaDevices.enumerateDevices) return;
  let ins = []; try { ins = (await navigator.mediaDevices.enumerateDevices()).filter(d => d.kind == 'audioinput' && d.deviceId); } catch (e) {}
  const uniq = ins.filter((d, i) => d.deviceId != 'default' && d.deviceId != 'communications' && ins.findIndex(x => x.deviceId == d.deviceId) == i);
  sel.hidden = uniq.length < 2;
  if (sel.hidden) return;
  sel.innerHTML = '<option value="">Default microphone</option>' + uniq.map((d, i) => `<option value="${B.esc(d.deviceId)}"${d.deviceId == B.L.vocMic ? ' selected' : ''}>${B.esc(d.label || 'Microphone ' + (i + 1))}</option>`).join('');
}
B.on('boot', () => { setTimeout(listMics, 0); try { navigator.mediaDevices && navigator.mediaDevices.addEventListener('devicechange', listMics); } catch (e) {} });
function stopRecording() {
  const r = rec; if (!r) return; rec = null;
  B.audio.stop();
  try { r.proc.disconnect(); r.srcN.disconnect(); r.mon.disconnect(); r.sink.disconnect(); } catch (e) {}
  r.stream.getTracks().forEach(t => t.stop());
  const ac = B.audio.ctx(), sr = ac.sampleRate, n = r.chunks.reduce((a, c) => a + c.length, 0), all = new Float32Array(n);
  let o = 0; for (const c of r.chunks) { all.set(c, o); o += c.length; }
  // line the take up with the beat: skip what came in before the song started, allowing for the time sound takes to go out and come back in
  const lat = (ac.outputLatency || 0) + (ac.baseLatency || 0) + .012 + (+B.cfg('recOffset') || 0) / 1000, skip = Math.max(0, Math.round(((r.songT0 - (r.first ?? r.songT0)) + lat) * sr)), raw = all.slice(skip);
  // what came in before that is the room on its own (count-in clicks and all): noise cancel learns the noise from it
  const p0 = Math.max(Math.round(sr * .1), skip - sr * 4), p1 = skip - Math.round(sr * .05), pre = p1 - p0 > sr * .25 ? all.slice(p0, p1) : null;
  render();
  if (raw.length < sr * .4) { B.toast('That was too short to keep. Press Record and sing for a bit longer.'); return; }
  let peak = 0, clip = 0; for (let i = 0; i < raw.length; i++) { const v = raw[i] < 0 ? -raw[i] : raw[i]; if (v > peak) peak = v; if (v > .985) clip++; }
  const warn = clip > raw.length * 2e-4 ? ' · it clipped: move back from the mic or turn its level down' : peak < .05 ? ' · it came in very quiet: move closer or turn the mic up' : '';
  addTake(raw, sr, {ch:r.ch, at:{s:r.step}, pre}).then(t => B.toast(`${t.name} recorded · ${t.dur.toFixed(1)} s${warn}`));
}
B.recording = () => !!rec;
// stopping the song (Space, the stop button) also ends the recording
B.on('transport', () => { if (rec && !B.audio.isPlaying()) stopRecording(); });

/* ---------- moving a project and its vocal audio between copies of Beatbench (here and Beatbench.html on a computer) ---------- */
const b64 = f => {
  const n = f.length, i16 = new Int16Array(n); for (let i = 0; i < n; i++) { const v = f[i] < -1 ? -1 : f[i] > 1 ? 1 : f[i]; i16[i] = v < 0 ? v * 32768 : v * 32767; }
  const u8 = new Uint8Array(i16.buffer); let s = ''; for (let i = 0; i < u8.length; i += 0x8000) s += String.fromCharCode.apply(null, u8.subarray(i, i + 0x8000));
  return btoa(s);
};
const unb64 = s => { const bin = atob(s), u8 = new Uint8Array(bin.length); for (let i = 0; i < bin.length; i++) u8[i] = bin.charCodeAt(i); const i16 = new Int16Array(u8.buffer, 0, u8.length >> 1), f = new Float32Array(i16.length); for (let i = 0; i < f.length; i++) f[i] = i16[i] / 32768; return f; };
// the project, your presets and (if asked) every take's audio as 16-bit sound
// and the samples its sampler channels play (always: the song needs them), and My sounds when asked (o.lib)
B.vocBundle = async (withTakes = true, o = {}) => {
  const takes = [];
  if (withTakes) for (const t of B.S.takes || []) { const e = TK.get(t.id); if (e && e.raw) takes.push({id:t.id, sr:e.sr, raw:b64(e.raw), pre:e.pre ? b64(e.pre) : null}); }
  const d = {beatbench:2, id:Date.now().toString(36) + Math.random().toString(36).slice(2, 8), made:new Date().toISOString(), project:JSON.parse(B.snap()), takes, presets:{voc:mine(), asc:B.L.ascPresets || []}};
  d.samples = B.smpPack ? await B.smpPack(B.projectSids()) : [];
  if (o.lib && B.libBundle && B.lib.data().items.length) { const lb = await B.libBundle(), have = new Set(d.samples.map(x => x.id)); d.samples.push(...lb.samples.filter(x => !have.has(x.id))); delete lb.samples; d.lib = lb; }
  return d;
};
// roughly how much the takes add to a file
B.takesBytes = () => (B.S.takes || []).reduce((a, t) => { const e = TK.get(t.id); return a + (e && e.raw ? (e.raw.length + (e.pre ? e.pre.length : 0)) * 2.67 : 0); }, 0);
B.loadBundle = async d => {
  const m = d && d.project && B.migrate(d.project); if (!m) return false;
  if (Array.isArray(d.samples) && B.smpUnpack) await B.smpUnpack(d.samples);
  if (d.lib && B.libMerge) await B.libMerge({...d.lib, samples:[]});
  for (const t of Array.isArray(d.takes) ? d.takes : []) {
    try { const raw = unb64(t.raw), pre = t.pre ? unb64(t.pre) : null, sr = +t.sr || 44100; TK.set(t.id, {raw, sr, pre}); await IDB.put(t.id, {raw, sr, pre}); } catch (e) {}
  }
  const merge = (a, b) => [...(a || []).filter(p => !(b || []).some(q => q.name == p.name)), ...(b || [])];
  if (d.presets) { B.L.vocPresets = merge(B.L.vocPresets, d.presets.voc); B.L.ascPresets = merge(B.L.ascPresets, d.presets.asc); B.saveL(); }
  B.commit(); B.audio.stop(); B.S = m; B.reload(); B.save();
  return true;
};
B.saveProjectFile = async () => B.saveFile('Beatbench project.json', new Blob([JSON.stringify(await B.vocBundle(true))], {type:'application/json'}));
// Beatbench.html: the whole app in one file, carrying this project, for a computer where the browser lets it use the microphone
B.offlineCopy = async (withTakes, withLib) => {
  const r = await fetch('beatbench-offline.html', {cache:'no-cache'}); if (!r.ok) throw new Error('the offline copy could not be read (' + r.status + ')');
  const html = await r.text(), mark = '<script type="application/json" id="bbCarry">null</script>', i = html.indexOf(mark);
  if (i < 0) throw new Error('the offline copy is damaged');
  const json = JSON.stringify(await B.vocBundle(withTakes, {lib:withLib})).replace(/</g, '\\u003c');
  return new Blob([html.slice(0, i), '<script type="application/json" id="bbCarry">', json, '</script>', html.slice(i + mark.length)], {type:'text/html'});
};
// opening Beatbench.html for the first time: the song it carries comes in (once; after that your work in this copy stays)
B.on('boot', () => setTimeout(async () => {
  if (B.hosted()) return;
  const el = document.getElementById('bbCarry'); let d = null;
  try { d = el && JSON.parse(el.textContent); } catch (e) {}
  if (!d || !d.project || !d.id) return;
  let seen = null; try { seen = localStorage.getItem('beatbench.carried'); } catch (e) {}
  if (seen == d.id) return;
  let had = false; try { had = !!localStorage.getItem('beatbench.carried'); } catch (e) {}
  try { B.backup(true); } catch (e) {}
  if (!(await B.loadBundle(d))) return;
  try { localStorage.setItem('beatbench.carried', d.id); localStorage.setItem('beatbench.seen2', '1'); } catch (e) {}
  $('#helpOv') && $('#helpOv').classList.remove('on');
  const n = (d.takes || []).length, ns = d.lib && Array.isArray(d.lib.items) ? d.lib.items.length : 0;
  B.toast(`Your song from Claude is here${n ? ` with ${n} vocal take${n > 1 ? 's' : ''}` : ''}${ns ? ` and ${ns} sound${ns > 1 ? 's' : ''} in My sounds` : ''} · Record works in this copy${had ? ' · the song you had open here is in Project, Backups' : ''}`);
}, 30));
// what to do when Claude keeps the microphone from the page
function recHelp() {
  const ov = $('#recOv'); if (!ov) { noMic({name:'NotAllowedError'}); return; }
  const mb = B.takesBytes();
  $('#recMsg').textContent = '';
  $('#recTakesRow').hidden = !(B.S.takes || []).length;
  const ns = B.lib ? B.lib.data().items.length : 0; $('#recLibRow').hidden = !ns; $('#recLibN').textContent = ns ? `(${ns} sound${ns == 1 ? '' : 's'})` : '';
  $('#recSize').textContent = mb > 2e5 ? `(about ${Math.max(1, Math.round(mb / 1e6))} MB)` : '';
  $('#recPhone').hidden = !matchMedia('(pointer: coarse)').matches;
  $('#recGet').disabled = false;
  ov.classList.add('on');
}
B.recHelp = recHelp;
$('#recGet').onclick = async () => {
  const b = $('#recGet'), msg = $('#recMsg'); b.disabled = true; msg.textContent = 'Packing Beatbench…';
  try {
    const blob = await B.offlineCopy($('#recTakes').checked, !$('#recLibRow').hidden && $('#recLib').checked), r = await B.saveFile('Beatbench.html', blob);
    msg.textContent = r.ok ? `Saved Beatbench.html (${(blob.size / 1e6).toFixed(1)} MB). Open it in Chrome or Edge, allow the microphone, and press Record.` : r.msg;
  } catch (e) { msg.textContent = 'Packing Beatbench failed: ' + (e && e.message || e); }
  b.disabled = false;
};
$('#recPhone').onclick = () => $('#recFile').click();
$('#recImport').onclick = () => { $('#recOv').classList.remove('on'); $('#vocFile').click(); };
$('#recFile').onchange = e => { const f = e.target.files[0]; e.target.value = ''; if (f) { $('#recOv').classList.remove('on'); B.importAudio(f); } };

/* ---------- a take as an MP3, with its effects ---------- */
async function saveTake(take) {
  B.toast(`Preparing ${take.name}…`);
  try {
    const buf = await B.audio.renderTake(take); if (!buf) { B.toast("That take's audio isn't in this browser."); return; }
    const blob = await B.mp3(buf, 192), name = ((take.name || 'vocal').replace(/[^\p{L}\p{N} ._-]+/gu, ' ').replace(/\s+/g, ' ').trim() || 'vocal') + '.mp3';
    const r = await B.saveFile(name, blob);
    B.toast(r.ok ? `Saved ${name}` : r.msg);
  } catch (e) { B.toast('Saving the take failed: ' + (e && e.message || e)); }
}

/* ---------- presets ---------- */
const PRESETS = [
  {cat:'Tuning', name:'Natural', tune:{on:true, speed:.12, amt:.6, human:.6, flex:.35, natvib:1}, fx:{}},
  {cat:'Tuning', name:'Soft tune', tune:{on:true, speed:.045, amt:1, human:.3, natvib:.6}, fx:{}},
  {cat:'Tuning', name:'Flex tune', tune:{on:true, speed:.015, amt:1, human:.2, flex:.7, natvib:1}, fx:{}},
  {cat:'Tuning', name:'Hard tune', tune:{on:true, speed:0, amt:1, human:0, natvib:0}, fx:{comp:.6}},
  {cat:'Tuning', name:'Pop polish', tune:{on:true, speed:.03, amt:1, human:.25, natvib:.85}, fx:{comp:.65, deess:.55, air:.5, tone:.1}},
  {cat:'Tuning', name:'Clean (no effects)', tune:{on:false}, fx:{comp:0, deess:0, air:0}},
  {cat:'Character', name:'Hyperpop', tune:{on:true, speed:0, amt:1, human:0, natvib:0}, fx:{pitch:3, formant:3, octup:.3, double:.55, comp:.7, tone:.35, air:.45, crush:.1}},
  {cat:'Character', name:'Chipmunk', tune:{on:false}, fx:{pitch:7, formant:7, tone:.2}},
  {cat:'Character', name:'Kid', tune:{on:true, speed:.05, amt:.8, human:.3}, fx:{pitch:4, formant:5}},
  {cat:'Character', name:'Deep voice', tune:{on:false}, fx:{pitch:-5, formant:-3, tone:-.2, air:0}},
  {cat:'Character', name:'Giant', tune:{on:false}, fx:{pitch:-10, formant:-6, octave:.25, tone:-.3, air:0}},
  {cat:'Character', name:'Demon', tune:{on:false}, fx:{pitch:-7, formant:-5, growl:.55, octave:.5, tone:-.25, comp:.7, air:0}},
  {cat:'Character', name:'Robot', tune:{on:true, speed:0, amt:1, human:0, natvib:0}, fx:{robot:1, alien:.35, radio:.15, comp:.6}},
  {cat:'Character', name:'Vocoder', tune:{on:true, speed:0, amt:1, human:0, natvib:0}, fx:{vocoder:1, comp:.6, double:.3, air:.3}},
  {cat:'Character', name:'Alien', tune:{on:false}, fx:{pitch:2, formant:5, alien:.75, vib:.4, vibRate:7.5}},
  {cat:'Character', name:'Ghost', tune:{on:true, speed:.08, amt:.8, human:.4}, fx:{whisper:.65, octup:.35, formant:1.5, vib:.25, tone:.25, double:.4}},
  {cat:'Effects', name:'Radio', tune:{on:true, speed:.06, amt:.8, human:.4}, fx:{radio:.9, growl:.2, comp:.7}},
  {cat:'Effects', name:'Telephone', tune:{on:false}, fx:{radio:1, growl:.35, comp:.8, tone:.3}},
  {cat:'Effects', name:'Megaphone', tune:{on:false}, fx:{radio:.8, growl:.6, crush:.15, comp:.85, tone:.4}},
  {cat:'Effects', name:'Whisper', tune:{on:false}, fx:{whisper:1, comp:.5, tone:.3}},
  {cat:'Effects', name:'Lo-fi', tune:{on:true, speed:.08, amt:.7, human:.5}, fx:{radio:.5, growl:.25, crush:.3, tone:-.35, air:0}},
  {cat:'Effects', name:'Bitcrushed', tune:{on:true, speed:.02, amt:1, human:.2}, fx:{crush:.75, comp:.6, tone:.1}},
  {cat:'Harmony', name:'Third above', tune:{on:true, speed:.04, amt:1, human:.3}, fx:{}, harm:{a:'+3', level:.55, width:.6, loose:.35}},
  {cat:'Harmony', name:'Third below', tune:{on:true, speed:.04, amt:1, human:.3}, fx:{}, harm:{a:'-3', level:.5, width:.5, loose:.35}},
  {cat:'Harmony', name:'Harmony stack', tune:{on:true, speed:.04, amt:1, human:.3}, fx:{double:.3}, harm:{a:'+3', b:'+5', level:.5, width:.8, loose:.4}},
  {cat:'Harmony', name:'Octave stack', tune:{on:true, speed:.03, amt:1, human:.25}, fx:{}, harm:{a:'+8', b:'-8', level:.45, width:.7, loose:.25}},
  {cat:'Harmony', name:'Choir', tune:{on:true, speed:.08, amt:.9, human:.4}, fx:{double:.6, vib:.25}, harm:{a:'+3', b:'-4', level:.6, width:1, loose:.65}}
];
const mine = () => B.L.vocPresets || [];
const allPresets = () => [...PRESETS, ...mine()];
B.VOCAL_PRESETS = PRESETS;
const mkVocal0 = B.mkVocal;
B.mkVocal = (...a) => {
  const c = mkVocal0(...a), p = allPresets().find(x => x.name == B.cfg('newVocPreset'));
  if (p && p.name != c.vox.preset) B.vocalPresetInto(c, p);
  c.vox.clean.on = !!B.cfg('newVocClean');
  return c;
};
// a preset sets the voice (tuning style, voice changer, harmonies); the key, the notes and noise clean-up stay as they are
const fxBase = () => ({...Object.fromEntries(Object.keys(B.VOX0.fx).map(k => [k, 0])), comp:B.VOX0.fx.comp, deess:B.VOX0.fx.deess, air:B.VOX0.fx.air, vibRate:B.VOX0.fx.vibRate});
B.vocalPresetInto = (ch, p) => {
  const t = ch.vox.tune, keep = {key:t.key, scale:t.scale, notes:t.notes};
  ch.vox.tune = {...B.VOX0.tune, on:false, ...p.tune, ...keep};
  ch.vox.fx = {...fxBase(), ...p.fx};
  ch.vox.harm = {...B.VOX0.harm, ...p.harm};
  ch.vox.preset = p.name;
};
function applyPreset(ch, name) {
  const p = allPresets().find(x => x.name == name); if (!p) return false;
  B.commit(); B.vocalPresetInto(ch, p);
  afterChange(ch, true); B.save();
  return true;
}
B.applyVocalPreset = applyPreset;
function stepPreset(ch, d) {
  const list = allPresets(), i = list.findIndex(x => x.name == ch.vox.preset), p = list[((i < 0 ? (d > 0 ? -1 : 0) : i) + d + list.length) % list.length];
  if (applyPreset(ch, p.name)) B.toast(`${ch.name}: ${p.name}`);
}

/* ---------- settings ---------- */
const pct = v => Math.round(v * 100) + '%', st = v => (v > 0 ? '+' : '') + (+v).toFixed(Number.isInteger(+v) ? 0 : 1) + ' st', off = f => v => v < .01 ? 'Off' : f(v);
const TUNE = [
  ['tune.speed', 'Retune speed', 0, .2, .005, v => v < .003 ? 'Instant' : Math.round(v * 1000) + ' ms', 'How fast notes snap to the scale. Instant gives the hard, robotic auto-tune sound; 50 to 120 ms keeps it natural.'],
  ['tune.amt', 'Amount', 0, 1, .01, pct, 'How much of the correction is used'],
  ['tune.human', 'Humanize', 0, 1, .01, pct, 'Long notes are tuned more gently, so they keep their natural drift'],
  ['tune.flex', 'Flex-tune', 0, 1, .01, off(pct), 'Leaves a note alone when you sing it far from the scale note on purpose (slides, blue notes); notes sung close to it still snap'],
  ['tune.natvib', 'Natural vibrato', 0, 2, .01, v => v < .02 ? 'Removed' : Math.abs(v - 1) < .02 ? 'Kept' : pct(v), 'Your own vibrato: 0% irons it flat (the classic hard-tune sound), 100% keeps it, 200% makes it twice as wide']
];
const FXS = [
  ['Character', [
    ['fx.pitch', 'Pitch', -12, 12, 1, st, 'Moves the voice up or down in semitones while keeping its character'],
    ['fx.formant', 'Formant', -12, 12, .5, st, 'Changes the size of the voice: up sounds smaller and younger, down bigger and deeper'],
    ['fx.octave', 'Octave down', 0, 1, .01, pct, 'Adds a copy an octave lower'],
    ['fx.octup', 'Octave up', 0, 1, .01, pct, 'Adds a copy an octave higher, for a bright hyperpop shine']]],
  ['Style', [
    ['fx.robot', 'Robot', 0, 1, .01, pct, 'Flattens the melody onto one note'],
    ['fx.vocoder', 'Vocoder', 0, 1, .01, pct, 'Your voice played by a synth that follows the tuned melody'],
    ['fx.whisper', 'Whisper', 0, 1, .01, pct, 'Turns singing into breath'],
    ['fx.growl', 'Growl', 0, 1, .01, pct, 'Distortion and grit'],
    ['fx.crush', 'Bitcrush', 0, 1, .01, pct, 'Digital grit: the sound is rounded to fewer bits'],
    ['fx.radio', 'Radio', 0, 1, .01, pct, 'Thin, band-limited sound like a phone or radio'],
    ['fx.alien', 'Alien', 0, 1, .01, pct, 'Metallic ring modulation']]],
  ['Movement', [
    ['fx.vib', 'Vibrato', 0, 1, .01, pct, 'Adds vibrato to long notes'],
    ['fx.vibRate', 'Vibrato speed', 3, 9, .1, v => (+v).toFixed(1) + ' Hz', 'How fast the added vibrato wobbles'],
    ['fx.double', 'Doubler', 0, 1, .01, pct, 'Two slowly wandering copies, one left and one right: thicker and wider']]],
  ['Polish', [
    ['fx.comp', 'Compress', 0, 1, .01, pct, 'Evens out loud and quiet parts so the vocal sits on top'],
    ['fx.deess', 'De-esser', 0, 1, .01, off(pct), 'Tames sharp s, t and sh sounds'],
    ['fx.air', 'Air', 0, 1, .01, off(pct), 'A lift on the very top for a breathy, expensive sheen'],
    ['fx.tone', 'Tone', -1, 1, .01, v => Math.abs(v) < .02 ? 'Neutral' : v < 0 ? 'Darker ' + pct(-v) : 'Brighter ' + pct(v), 'Darker or brighter']]]
];
const FX = FXS.flatMap(s => s[1]);
const HARM = [
  ['harm.level', 'Level', 0, 1, .01, pct, 'How loud the harmony voices are next to the lead'],
  ['harm.width', 'Width', 0, 1, .01, pct, 'How far left and right the harmony voices spread'],
  ['harm.loose', 'Loose', 0, 1, .01, pct, 'Makes them sound like other singers: a little early or late, a touch off pitch, a slightly different voice']
];
const HOPT = [['off', 'Off'], ['+3', '3rd above'], ['+4', '4th above'], ['+5', '5th above'], ['+6', '6th above'], ['+8', 'Octave above'], ['-3', '3rd below'], ['-4', '4th below'], ['-5', '5th below'], ['-6', '6th below'], ['-8', 'Octave below']];
const HQUICK = [['Off', 'off', 'off'], ['3rd above', '+3', 'off'], ['3rd + 5th', '+3', '+5'], ['3rd below', '-3', 'off'], ['Octaves', '+8', '-8'], ['Triad', '+3', '-4']];
const CLEAN = [
  ['clean.amt', 'Reduction', 0, 1, .01, off(v => '−' + Math.round(v * 30) + ' dB'), 'How far background noise (fans, hiss, traffic, the room) is turned down'],
  ['clean.sens', 'Sensitivity', 0, 1, .01, pct, 'How much counts as noise. Higher catches more, but can thin out very quiet singing'],
  ['clean.gate', 'Gate', 0, 1, .01, off(v => '−' + Math.round(v * 40) + ' dB'), 'Turns the gaps between phrases down further'],
  ['clean.breath', 'Breaths', 0, 1, .01, off(v => '−' + Math.round(-20 * Math.log10(1 - v * .92)) + ' dB'), 'Turns breaths down; consonants next to the singing are left alone'],
  ['clean.low', 'Low cut', 0, 200, 5, v => v < 1 ? 'Off' : Math.round(v) + ' Hz', 'Removes rumble, handling noise and mic thumps below this']
];
const ALL = [...TUNE, ...FX, ...HARM, ...CLEAN];
// realtime: compressor, de-esser, radio, growl, crush, alien, doubler, tone, air. Everything else is worked out on the take.
const LIVE_FX = new Set(['fx.comp', 'fx.deess', 'fx.radio', 'fx.growl', 'fx.crush', 'fx.alien', 'fx.double', 'fx.tone', 'fx.air']);
const getK = (ch, k) => { const [a, b] = k.split('.'); return ch.vox[a][b]; };
const setK = (ch, k, v) => { const [a, b] = k.split('.'); ch.vox[a][b] = v; };
// the preset name turns to Custom when a sound setting changes; noise clean-up, key and notes aren't part of a preset
const custom = (ch, k) => { if (!/^(clean|tune\.(key|scale|notes))/.test(k)) ch.vox.preset = 'Custom'; };
function afterChange(ch, offline) {
  B.audio.ensure(); B.audio.sync();
  if (offline) reprocess(ch);
  if (B.win.isOpen('voc')) render();
}
B.vocalChanged = ch => afterChange(ch, true);

/* ---------- key detection ---------- */
B.vocDetectKey = ch => {
  const ans = takesOf(ch).map(t => TK.get(t.id)).filter(e => e && e.an).map(e => e.an);
  if (!ans.length) return null;
  return V.detectKey(ans, B.S.scale && B.S.scale != 'off' && B.SCALES[B.S.scale] ? {key:B.S.key || 0, scale:B.S.scale} : null);
};
function detectKey(ch) {
  if (!takesOf(ch).length) { B.toast('Record or import a take first, then Detect finds its key.'); return; }
  const r = B.vocDetectKey(ch);
  if (!r) { B.toast(status ? 'Still listening to the take. Try Detect again in a moment.' : 'Not enough sung notes to tell the key yet.'); return; }
  B.commit(); ch.vox.tune.key = r.key; ch.vox.tune.scale = r.scale; afterChange(ch, true); B.save();
  const song = B.S.scale && B.S.scale != 'off' ? `${B.NN[B.S.key || 0]} ${B.S.scale}` : '', same = song == `${B.NN[r.key]} ${r.scale}`;
  B.toast(`Sounds like ${B.NN[r.key]} ${r.scale}${song && !same ? ` (the song is set to ${song})` : ''} · auto-tune uses it now`);
}

/* ---------- the window ---------- */
const slider = (ch, [k, label, mn, mx, step, f, help]) => { const v = getK(ch, k); return `<label class="vsl" data-h="${B.esc(help)}"><span>${label}</span><input type="range" data-vk="${k}" min="${mn}" max="${mx}" step="${step}" value="${v}" aria-label="${label}"><b data-vv="${k}">${f(v)}</b></label>`; };
const seg = (attr, on, a = 'Off', b = 'On') => `<span class="seg sm"><button data-${attr}="0" class="${on ? '' : 'on'}">${a}</button><button data-${attr}="1" class="${on ? 'on' : ''}">${b}</button></span>`;
const TABS = [['tune', 'Auto-tune', 'voc-tune'], ['voice', 'Voice', 'voc-fx'], ['harm', 'Harmony', 'voc-harm'], ['clean', 'Noise cancel', 'voc-clean']];
const SRC = {'count-in':'learned from the count-in', pauses:'learned from the pauses', estimate:'estimated, because there are no pauses to learn from (so it holds back)'};
const VOICE_FX = ['pitch', 'formant', 'octave', 'octup', 'robot', 'vocoder', 'whisper', 'growl', 'crush', 'radio', 'alien', 'vib', 'double'];
const tabOn = (ch, t) => t == 'tune' ? ch.vox.tune.on : t == 'harm' ? ch.vox.harm.a != 'off' || ch.vox.harm.b != 'off' : t == 'clean' ? ch.vox.clean.on : VOICE_FX.some(k => ch.vox.fx[k]);
// what noise cancel found in a take
function cleanMsg(ch, take) {
  const c = ch.vox.clean, e = take && take.ch == ch.id ? TK.get(take.id) : null, info = e && e.clean && e.clean.info;
  return !c.on ? 'Off: takes play the way they were recorded.' : !take ? 'Record a take: it is cleaned as soon as you stop.' : !info ? 'Listening…' :
    info.db < -90 ? `${take.name}: no background noise to speak of.` : `${take.name}: background noise at ${info.db} dB, ${SRC[info.src] || 'learned'}${info.hum ? ` · ${info.hum} Hz hum removed` : ''}.`;
}
function render() {
  const w = $('#w-voc'); if (!w) return;
  const ch = curTrack(), list = vocals();
  if (ch) B.L.vocCh = ch.id;
  $('#vocCh').innerHTML = list.length ? list.map(c => `<option value="${c.id}"${ch && c.id == ch.id ? ' selected' : ''}>${B.esc(c.name)}</option>`).join('') : '<option value="">No vocal track yet</option>';
  $('#vocCh').disabled = !list.length;
  const takes = ch ? takesOf(ch) : [];
  if (!takes.find(t => t.id == B.L.vocTake)) B.L.vocTake = takes.length ? takes[takes.length - 1].id : null;
  $('#vocSub').textContent = ch ? `${ch.name} · ${takes.length} take${takes.length == 1 ? '' : 's'} · ${ch.vox.preset}` : 'record or import a vocal to start';
  const r = $('#vocRec'); r.classList.toggle('on', !!rec); r.innerHTML = rec ? '<i></i>Stop' : '<i></i>Record';
  $('#vocCount').classList.toggle('act', B.L.vocCount !== false); $('#vocMon').classList.toggle('act', !!B.L.vocMon);
  $('#vocNoise').classList.toggle('act', !!(ch && ch.vox.clean.on)); $('#vocNoise').disabled = !ch;
  $('#vocMeter').hidden = !rec;
  $('#vocTakes').innerHTML = takes.length ? takes.map(t => {
    const miss = B.takeMissing(t.id), on = t.id == B.L.vocTake, used = B.S.clips.filter(k => k.a == t.id).length, ed = t.edits && t.edits.length;
    return `<div class="tk${on ? ' on' : ''}${miss ? ' miss' : ''}" data-take="${t.id}"><button class="tkp" data-tk="play" aria-label="Play ${B.esc(t.name)}" data-h="Hear this take with the current settings">${pv && pv.take.id == t.id ? '■' : '▶'}</button>
      <div class="tki"><span class="tkn" data-h="Double-click to rename">${B.esc(t.name)}</span><div class="tkr"><small>${miss ? 'audio not in this browser' : t.dur.toFixed(1) + ' s' + (used ? ` · in the song${used > 1 ? ' ' + used + '×' : ''}` : ' · not in the song') + (ed ? ` · ${ed} note edit${ed > 1 ? 's' : ''}` : '')}</small><button class="tkb" data-tk="place" aria-label="Add to the playlist" data-h="Place this take in the playlist at the start marker">+</button><button class="tkb" data-tk="save" aria-label="Save as MP3" data-h="Save this take as an MP3 file, with its effects">⤓</button><button class="tkb" data-tk="del" aria-label="Delete take" data-h="Delete this take (Ctrl+Z brings it back)">✕</button></div></div></div>`;
  }).join('') : `<div class="tkempty">${ch ? 'No takes yet. Press Record, import a file, or try the demo vocal.' : 'Press Record or Import audio to make a vocal track. The demo vocal gives you something to try the effects on.'}</div>`;
  const take = B.take(B.L.vocTake), rb = $('#vocResetN'); rb.hidden = !(take && take.edits && take.edits.length);
  const p = $('#vocPanels');
  if (!ch) { p.innerHTML = ''; drawGraph(); return; }
  const tab = TABS.some(t => t[0] == B.L.vocTab) ? B.L.vocTab : 'tune';
  const preOpts = ['Tuning', 'Character', 'Effects', 'Harmony'].map(c => `<optgroup label="${c}">${PRESETS.filter(x => x.cat == c).map(x => `<option${ch.vox.preset == x.name ? ' selected' : ''}>${B.esc(x.name)}</option>`).join('')}</optgroup>`).join('') +
    (mine().length ? `<optgroup label="Your presets">${mine().map(x => `<option${ch.vox.preset == x.name ? ' selected' : ''}>${B.esc(x.name)}</option>`).join('')}</optgroup>` : '') + (ch.vox.preset == 'Custom' ? '<option selected>Custom</option>' : '');
  let body = '';
  if (tab == 'tune') {
    const t = ch.vox.tune, mask = maskOf(ch);
    const keyOpts = `<option value="auto"${t.key == 'auto' ? ' selected' : ''}>Song key (${B.NN[B.S.key || 0]})</option>` + B.NN.map((n, i) => `<option value="${i}"${t.key !== 'auto' && +t.key == i ? ' selected' : ''}>${n}</option>`).join('');
    const sc = B.S.scale && B.S.scale != 'off' ? B.S.scale : 'chromatic', scOpts = `<option value="auto"${t.scale == 'auto' ? ' selected' : ''}>Song scale (${sc})</option><option value="off"${t.scale == 'off' ? ' selected' : ''}>Chromatic (every note)</option>` + Object.keys(B.SCALES).map(s => `<option value="${s}"${t.scale == s ? ' selected' : ''}>${s[0].toUpperCase() + s.slice(1)}</option>`).join('') + (t.scale == 'custom' ? '<option value="custom" selected>My notes</option>' : '');
    body = `<div class="vpanel vtune${t.on ? ' live' : ''}" data-g="voc-tune"><div class="vcol"><h4>Auto-tune ${seg('vt', t.on)}</h4>
        <div class="vrow"><label>Key <select data-vsel="tune.key">${keyOpts}</select></label><button class="tb xs" id="vocDetect" data-g="voc-detect" data-h="Listens to this track's takes and sets the key and scale they're sung in">Detect</button></div>
        <div class="vrow"><label>Scale <select data-vsel="tune.scale">${scOpts}</select></label></div>
        <div class="vnotes" data-g="voc-notes" data-h="The notes auto-tune can land on. Click a note to take it out or put it back.">${B.NN.map((n, i) => `<button data-vnote="${i}" class="${mask[i] ? 'on' : ''}${n.includes('#') ? ' bk' : ''}" aria-pressed="${mask[i]}" aria-label="${n}">${n}</button>`).join('')}</div></div>
      <div class="vgrid">${TUNE.map(d => slider(ch, d)).join('')}</div></div>`;
  } else if (tab == 'voice') {
    const f = ch.vox.fx;
    body = `<div class="vpanel vvoice" data-g="voc-fx"><div class="vpadw" data-g="voc-pad" data-h="Drag to design the voice: left and right move the pitch, up and down the size (formant). Double-click for the original voice.">
        <div class="vpad" id="vocPad"><span class="vx l">Lower</span><span class="vx r">Higher</span><span class="vx t">Smaller</span><span class="vx b">Bigger</span><i style="left:${(f.pitch + 12) / 24 * 100}%;top:${(12 - f.formant) / 24 * 100}%"></i></div>
        <small id="vocPadV">Pitch ${st(f.pitch)} · Size ${st(f.formant)}</small></div>
      <div class="vsecs">${FXS.map(([name, list]) => `<div class="vsec"><h5>${name}</h5><div class="vgrid">${list.map(d => slider(ch, d)).join('')}</div></div>`).join('')}</div></div>`;
  } else if (tab == 'harm') {
    const h = ch.vox.harm, sel = k => `<select data-vsel="harm.${k}" aria-label="Voice ${k == 'a' ? 1 : 2}">${HOPT.map(([v, l]) => `<option value="${v}"${h[k] == v ? ' selected' : ''}>${l}</option>`).join('')}</select>`;
    body = `<div class="vpanel vharm${tabOn(ch, 'harm') ? ' live' : ''}" data-g="voc-harm"><div class="vcol"><h4>Harmony</h4>
        <div class="vrow"><label>Voice 1 ${sel('a')}</label><label>Voice 2 ${sel('b')}</label></div>
        <div class="vquick">${HQUICK.map(([l, a, b]) => `<button class="tb xs${h.a == a && h.b == b ? ' act' : ''}" data-vharm="${a},${b}">${l}</button>`).join('')}</div></div>
      <div class="vgrid">${HARM.map(d => slider(ch, d)).join('')}</div>
      <p class="vnote">The voices follow the scale, so a third stays in key, and they sing whatever you sing. Each one is sung twice, left and right.</p></div>`;
  } else {
    const c = ch.vox.clean;
    const humOpts = [['auto', 'Find it'], ['off', 'Off'], ['50', '50 Hz (Europe)'], ['60', '60 Hz (Americas)']].map(([v, l]) => `<option value="${v}"${String(c.hum) == v ? ' selected' : ''}>${l}</option>`).join('');
    body = `<div class="vpanel vclean${c.on ? ' live' : ''}" data-g="voc-clean"><div class="vcol"><h4>Noise cancel ${seg('vn', c.on)}</h4>
        <p class="vinfo" id="vocCleanInfo">${B.esc(cleanMsg(ch, take))}</p>
        <div class="vrow"><label>Hum <select data-vsel="clean.hum">${humOpts}</select></label></div>
        <div class="vrow"><button class="tb xs tog${B.L.vocHearN ? ' act' : ''}" id="vocHearN" data-h="Previews play only what noise cancel takes out, so you can check it isn't eating the voice">Hear what's removed</button></div>
        <label class="vck" data-h="Your browser filters the microphone too, while you record, so you hear it cleaned while monitoring. It can't be undone and can smear long notes."><input type="checkbox" id="vocLiveNS"${B.L.vocLiveNS ? ' checked' : ''}> Browser noise filter while recording</label></div>
      <div class="vgrid">${CLEAN.map(d => slider(ch, d)).join('')}</div>
      <p class="vnote">Leave the count-in on: Beatbench listens to the room during the clicks and learns exactly what to remove. Your recording is kept, so you can change this any time.</p></div>`;
  }
  p.innerHTML = `<div class="vpre" data-g="voc-preset"><span class="vlab">Preset</span><button class="tb sm ic" data-vpstep="-1" aria-label="Previous preset">‹</button><select id="vocPreset" aria-label="Preset">${preOpts}</select><button class="tb sm ic" data-vpstep="1" aria-label="Next preset">›</button>
      <button class="tb xs" id="vocSaveP" data-h="Save the voice (tuning style, voice changer and harmonies) as your own preset">Save preset</button>${mine().some(x => x.name == ch.vox.preset) ? '<button class="tb xs" id="vocDelP">Delete preset</button>' : ''}
      <span class="sp"></span><button class="tb sm${bypass ? ' on' : ''}" id="vocAB" data-g="voc-ab" data-h="Hold to hear the take as it was recorded, without noise cancel, tuning or effects; let go to hear it processed again">Hold for original</button></div>
    <div class="vtabs" role="tablist">${TABS.map(([k, l, g]) => `<button role="tab" aria-selected="${k == tab}" class="${k == tab ? 'on' : ''}" data-vtab="${k}" data-g="${g}-tab"><i class="${tabOn(ch, k) ? 'lit' : ''}"></i>${l}</button>`).join('')}</div>
    ${body}`;
  drawGraph();
}

/* ---------- the pitch graph: the notes you sang (grey), where auto-tune puts them (mint), the notes (draggable), the waveform ---------- */
const G = {segs:[], segFor:null, hover:null, drag:null, mx:-1, my:-1, geo:null, raf:0};
const editAt = (take, s) => { const mid = (s.a + s.b) >> 1, e = (take.edits || []).find(e => e.a <= mid && e.b >= mid); return e ? e.d : 0; };
const nn = m => B.noteName(Math.round(m));
function segsOf(e) { if (!e || !e.proc || !e.proc.curve || !e.proc.curve.note) return []; if (G.segFor !== e.proc) { G.segs = V.segments(e.proc.curve); G.segFor = e.proc; G.hover = null; } return G.segs; }
const redraw = () => { if (!G.raf) G.raf = requestAnimationFrame(() => { G.raf = 0; drawGraph(); }); };
function drawGraph() {
  const cv = $('#vocGraph'); if (!cv || !cv.clientWidth) return;
  const d = devicePixelRatio || 1, W = cv.clientWidth, H = cv.clientHeight;
  if (cv.width != Math.round(W * d) || cv.height != Math.round(H * d)) { cv.width = Math.round(W * d); cv.height = Math.round(H * d); }
  const g = cv.getContext('2d'); g.setTransform(d, 0, 0, d, 0, 0); g.clearRect(0, 0, W, H);
  g.fillStyle = '#171a20'; g.fillRect(0, 0, W, H);
  G.geo = null;
  const take = B.take(B.L.vocTake), e = take && TK.get(take.id), ch = take && B.chan(take.ch);
  g.font = '500 12px Inter,sans-serif'; g.fillStyle = '#8b93a3';
  if (!take) { g.fillText('Your vocal shows up here: the notes you sang, and where auto-tune moves them.', 16, H / 2); return; }
  if (!e || !e.raw) { g.fillText(e && e.missing ? "This take's audio isn't stored in this browser." : 'Loading…', 16, H / 2); return; }
  const KW = 44, gw = W - KW, an = e.an, dur = take.dur, xOf = s => KW + s / dur * gw;
  // waveform along the bottom
  const pk = B.takePeaks(take);
  if (pk) { g.fillStyle = 'rgba(255,143,200,.16)'; const base = H - 4, hh = H * .22; for (let x = 0; x < gw; x++) { const i = Math.floor(x / gw * pk.data.length), v = pk.data[i] || 0; g.fillRect(KW + x, base - v * hh, 1, v * hh * 2 > 1 ? v * hh : 1); } }
  if (!an) { g.fillStyle = '#8b93a3'; g.fillText(status ? status.text + '…' : 'Finding the notes…', KW + 12, 24); return; }
  const ms = []; for (let i = 0; i < an.f0.length; i++) if (an.f0[i]) ms.push(V.midi(an.f0[i]));
  if (!ms.length) { g.fillStyle = '#8b93a3'; g.fillText('No sung notes found in this take.', KW + 12, 24); return; }
  ms.sort((a, b) => a - b);
  let lo = Math.floor(ms[Math.floor(ms.length * .03)]) - 3, hi = Math.ceil(ms[Math.floor(ms.length * .97)]) + 3;
  if (hi - lo < 14) { const c = (hi + lo) / 2; lo = Math.floor(c - 7); hi = lo + 14; }
  const rh = (H - 8) / (hi - lo + 1), yOf = m => (hi - m + .5) * rh + 4, mask = ch ? maskOf(ch) : Array(12).fill(true), tuneOn = ch && ch.vox.tune.on, hop = an.hop;
  G.geo = {KW, gw, dur, hop, rh, yOf, xOf, lo, hi, take};
  for (let m = hi; m >= lo; m--) {
    const y = (hi - m) * rh + 4, pc = ((m % 12) + 12) % 12, black = [1, 3, 6, 8, 10].includes(pc);
    g.fillStyle = tuneOn && !mask[pc] ? '#15181d' : black ? '#1c2027' : '#20242c'; g.fillRect(KW, y, gw, rh);
    g.fillStyle = '#272c35'; g.fillRect(KW, y + rh - 1, gw, 1);
    g.fillStyle = tuneOn && !mask[pc] ? '#4a5160' : '#9aa2b1'; if (rh >= 13 || (rh >= 8 && (pc == 0 || pc == 4 || pc == 7)) || pc == 0) g.fillText(B.noteName(m), 6, y + rh / 2 + 4);
  }
  const cur = e.proc && e.proc.curve;
  // the notes: what auto-tune aims for (or, with it off, the nearest note), each one draggable
  const segs = segsOf(e), dr = G.drag && G.drag.take.id == take.id ? G.drag : null;
  for (const s of segs) {
    if (!(s.n >= lo - 1 && s.n <= hi + 1)) continue;
    const x0 = xOf(s.a * hop), x1 = xOf((s.b + 1) * hop), edited = editAt(take, s), hov = G.hover === s || (dr && dr.seg === s);
    g.fillStyle = tuneOn ? (hov ? B.ac(.34) : B.ac(.15)) : (hov ? 'rgba(255,143,200,.28)' : 'rgba(255,255,255,.06)');
    g.beginPath(); g.roundRect(x0, yOf(s.n) - rh / 2 + 1, Math.max(2, x1 - x0), rh - 2, Math.min(4, rh / 3)); g.fill();
    if (edited) { g.strokeStyle = tuneOn ? B.ac() : '#ff8fc8'; g.lineWidth = 1; g.setLineDash([3, 2]); g.stroke(); g.setLineDash([]); }
  }
  // harmony voices: thin outlines where each one sings
  const hv = ch ? [ch.vox.harm.a, ch.vox.harm.b].filter(c => c && c != 'off') : [];
  if (hv.length) {
    g.strokeStyle = 'rgba(255,143,200,.55)'; g.lineWidth = 1; g.setLineDash([4, 3]);
    for (const s of segs) for (const code of hv) {
      const hn = s.n + V.harmInterval(s.n, code, mask); if (s.b - s.a < 8 || !(hn >= lo && hn <= hi)) continue;
      const x0 = xOf(s.a * hop), x1 = xOf((s.b + 1) * hop); g.beginPath(); g.roundRect(x0 + .5, yOf(hn) - rh / 2 + 1.5, Math.max(2, x1 - x0 - 1), rh - 3, Math.min(4, rh / 3)); g.stroke();
    }
    g.setLineDash([]);
  }
  // a jump of more than 4 semitones between frames starts a new stroke instead of drawing a vertical line
  const line = (fn, color, w) => { g.strokeStyle = color; g.lineWidth = w; g.lineJoin = 'round'; g.beginPath(); let last = null; for (let i = 0; i < an.f0.length; i++) { const m = fn(i); if (m == null || !isFinite(m)) { last = null; continue; } const x = xOf(i * hop), y = yOf(m); last != null && Math.abs(m - last) < 4 ? g.lineTo(x, y) : g.moveTo(x, y); last = m; } g.stroke(); };
  line(i => an.f0[i] ? V.midi(an.f0[i]) : null, '#7d8596', 1.5);
  if (cur) line(i => an.f0[i] ? V.midi(an.f0[i]) + cur.shift[i] : null, B.ac(), 2.2);
  // a note being dragged: where it will go
  if (dr && dr.dy) {
    const s = dr.seg, x0 = xOf(s.a * hop), x1 = xOf((s.b + 1) * hop), y = yOf(s.n + dr.dy);
    g.fillStyle = 'rgba(255,255,255,.22)'; g.strokeStyle = '#fff'; g.lineWidth = 1.5; g.beginPath(); g.roundRect(x0, y - rh / 2 + 1, Math.max(2, x1 - x0), rh - 2, 4); g.fill(); g.stroke();
    tag(g, `${nn(s.n)} → ${nn(s.n + dr.dy)}`, Math.min(W - 90, x1 + 6), y + 4);
  }
  // playhead while previewing
  const pp = B.audio.takePos && B.audio.takePos();
  if (pp && pp.take.id == take.id) { g.fillStyle = '#fff'; g.fillRect(xOf(pp.sec), 0, 1.5, H); }
  // what's under the pointer: time, the sung note and how far off it is, and where it's tuned to
  if (!dr && G.mx >= KW && G.mx < W) {
    const i = Math.min(an.f0.length - 1, Math.max(0, Math.floor((G.mx - KW) / gw * dur / hop))), t = i * hop;
    g.fillStyle = 'rgba(255,255,255,.18)'; g.fillRect(G.mx, 0, 1, H);
    let s = `${Math.floor(t / 60)}:${(t % 60).toFixed(1).padStart(4, '0')}`;
    if (an.f0[i]) { const m = V.midi(an.f0[i]), c = Math.round((m - Math.round(m)) * 100); s += ` · sung ${nn(m)} ${c >= 0 ? '+' : '−'}${Math.abs(c)}¢`; if (cur && tuneOn && cur.target[i] === cur.target[i]) s += ` → ${nn(cur.target[i])}`; }
    tag(g, s, Math.min(W - g.measureText(s).width - 22, G.mx + 8), 18);
  }
  g.font = '500 13px Inter,sans-serif';
  g.fillStyle = '#8b93a3'; g.fillText('Sung', W - 120, 16); g.fillStyle = '#7d8596'; g.fillRect(W - 140, 11, 14, 2);
  if (cur) { g.fillStyle = '#8b93a3'; g.fillText('Tuned', W - 64, 16); g.fillStyle = B.ac(); g.fillRect(W - 84, 11, 14, 2); }
  if (hv.length) { g.fillStyle = '#8b93a3'; g.fillText('Harmony', W - 214, 16); g.strokeStyle = 'rgba(255,143,200,.8)'; g.setLineDash([4, 3]); g.beginPath(); g.moveTo(W - 234, 12); g.lineTo(W - 220, 12); g.stroke(); g.setLineDash([]); }
}
function tag(g, s, x, y) { g.font = '500 12px Inter,sans-serif'; const w = g.measureText(s).width + 12; g.fillStyle = 'rgba(20,23,28,.88)'; g.beginPath(); g.roundRect(x, y - 13, w, 19, 6); g.fill(); g.fillStyle = '#e6e9ef'; g.fillText(s, x + 6, y + 1); }
function hitSeg(x, y) {
  const q = G.geo; if (!q) return null;
  const e = TK.get(q.take.id);
  for (const s of segsOf(e)) { const x0 = q.xOf(s.a * q.hop), x1 = q.xOf((s.b + 1) * q.hop), yc = q.yOf(s.n); if (x >= x0 - 2 && x <= x1 + 2 && Math.abs(y - yc) <= Math.max(5, q.rh / 2 + 1)) return s; }
  return null;
}
// a note dragged d semitones (or put back with d = 0)
function moveNote(take, s, D) {
  B.commit();
  take.edits = (take.edits || []).filter(e => e.b < s.a || e.a > s.b);
  if (D) take.edits.push({a:s.a, b:s.b, d:D});
  if (!take.edits.length) delete take.edits;
  B.save(); want(take, true); render();
}
let pv = null;
function previewOpts(take) { const ch = B.chan(take.ch), nb = B.L.vocHearN && ch && ch.vox.clean.on && !bypass ? noiseBuf(take) : null; return nb ? {buf:nb, dry:true} : {}; }
function preview(take, from = 0) {
  if (pv && pv.take.id == take.id && !from) { B.audio.stopTake(); pv = null; render(); return; }
  if (!B.vocalBuffer(take)) { B.toast("That take's audio isn't in this browser."); return; }
  if (B.audio.isPlaying()) B.audio.stop();
  pv = B.audio.playTake(take, from, previewOpts(take)); render();
}
// carry on playing the preview from where it is, with the take's newest sound
function replay() { const p = B.audio.takePos && B.audio.takePos(); if (!p || !pv) return; pv = B.audio.playTake(pv.take, p.sec, previewOpts(pv.take)); }
B.on('takeEnded', () => { pv = null; if (B.win.isOpen('voc')) render(); });
B.on('frame', () => {
  if (!B.win.isOpen('voc')) return;
  if (pv) drawGraph();
  if (rec) { const m = $('#vocMeter i'); if (m) m.style.transform = `scaleX(${Math.min(1, rec.level * 1.3)})`; const el = $('#vocRec'), s = (performance.now() - rec.t0) / 1000; el.innerHTML = `<i></i>Stop · ${s < 0 ? (B.L.vocCount !== false ? 'count-in ' + Math.ceil(-s / (60 / B.S.bpm)) : 'listening') : Math.floor(s / 60) + ':' + String(Math.floor(s % 60)).padStart(2, '0')}`; }
});
// Hold for original: the take as it was recorded, in the preview and in the song
function setBypass(on) {
  if (bypass == on) return;
  bypass = B.vocBypass = on;
  $('#vocAB') && $('#vocAB').classList.toggle('on', on);
  B.audio.sync(); B.audio.refreshClips();
  if (pv) replay();
}

/* ---------- window events ---------- */
const w = $('#w-voc');
w.addEventListener('click', e => {
  const ch = curTrack();
  if (e.target.closest('#vocRec')) { record(); return; }
  if (e.target.closest('#vocNew')) { B.addVocalTrack(); render(); return; }
  if (e.target.closest('#vocImport')) { $('#vocFile').click(); return; }
  if (e.target.closest('#vocDemo')) { B.demoVocal(); return; }
  if (e.target.closest('#vocCount')) { B.L.vocCount = B.L.vocCount === false; B.saveL(); render(); return; }
  if (e.target.closest('#vocMon')) { B.L.vocMon = !B.L.vocMon; B.saveL(); if (rec) rec.mon.gain.value = B.L.vocMon ? 1 : 0; render(); B.toast(B.L.vocMon ? 'Monitoring on, through the track’s live effects: use headphones so the speakers don’t feed back' : 'Monitoring off'); return; }
  if (e.target.closest('#vocNoise') && ch) { B.commit(); ch.vox.clean.on = !ch.vox.clean.on; afterChange(ch, true); B.save(); B.toast(ch.vox.clean.on ? `Noise cancel on: background noise and hum are cleaned out of ${ch.name}'s takes` : 'Noise cancel off: takes play as recorded'); return; }
  if (e.target.closest('#vocResetN')) { const t = B.take(B.L.vocTake); if (t && t.edits) { B.commit(); delete t.edits; B.save(); want(t, true); render(); B.toast('Note edits reset'); } return; }
  const tb = e.target.closest('[data-vtab]'); if (tb) { B.L.vocTab = tb.dataset.vtab; B.saveL(); render(); return; }
  const ps = e.target.closest('[data-vpstep]'); if (ps && ch) { stepPreset(ch, +ps.dataset.vpstep); return; }
  const vt = e.target.closest('[data-vt]');
  if (vt && ch) { B.commit(); ch.vox.tune.on = vt.dataset.vt == '1'; ch.vox.preset = 'Custom'; afterChange(ch, true); B.save(); return; }
  const vn = e.target.closest('[data-vn]');
  if (vn && ch) { B.commit(); ch.vox.clean.on = vn.dataset.vn == '1'; afterChange(ch, true); B.save(); return; }
  const nt = e.target.closest('[data-vnote]');
  if (nt && ch) {
    const m = maskOf(ch), i = +nt.dataset.vnote; m[i] = !m[i];
    if (!m.some(Boolean)) { B.toast('Keep at least one note.'); return; }
    B.commit(); ch.vox.tune.scale = 'custom'; ch.vox.tune.notes = m.map(Number).join(''); afterChange(ch, true); B.save(); return;
  }
  const hq = e.target.closest('[data-vharm]');
  if (hq && ch) { const [a, b] = hq.dataset.vharm.split(','); B.commit(); ch.vox.harm.a = a; ch.vox.harm.b = b; ch.vox.preset = 'Custom'; afterChange(ch, true); B.save(); return; }
  if (e.target.closest('#vocDetect') && ch) { detectKey(ch); return; }
  if (e.target.closest('#vocHearN')) { B.L.vocHearN = !B.L.vocHearN; B.saveL(); render(); if (pv) replay(); B.toast(B.L.vocHearN ? 'Previews now play only the noise being taken out' : 'Previews play the cleaned take again'); return; }
  if (e.target.closest('#vocSaveP') && ch) { savePreset(ch); return; }
  if (e.target.closest('#vocDelP') && ch) { B.L.vocPresets = mine().filter(x => x.name != ch.vox.preset); ch.vox.preset = 'Custom'; B.saveL(); render(); B.toast('Preset deleted'); return; }
  const tk = e.target.closest('[data-take]');
  if (tk) {
    const take = B.take(tk.dataset.take); if (!take) return;
    const a = e.target.closest('[data-tk]')?.dataset.tk;
    if (a == 'play') { B.L.vocTake = take.id; preview(take); return; }
    if (a == 'place') { B.commit(); const c = B.chan(take.ch), k = {a:take.id, t:laneFor(c), s:B.S.start * 16}; B.S.clips.push(k); B.dirty('list'); B.save(); render(); B.toast(`${take.name} placed at bar ${B.S.start + 1}`); return; }
    if (a == 'save') { saveTake(take); return; }
    if (a == 'del') { B.commit(); B.S.takes = B.S.takes.filter(t => t.id != take.id); B.S.clips = B.S.clips.filter(k => k.a != take.id); B.audio.stopTake(); pv = null; B.dirty('list', 'rack'); B.save(); render(); B.audio.refreshClips(); B.toast(`${take.name} deleted · Ctrl+Z brings it back`); return; }
    B.L.vocTake = take.id; B.saveL(); render();
  }
});
w.addEventListener('dblclick', e => {
  if (e.target.closest('#vocPad')) { const ch = curTrack(); if (ch) { B.commit(); ch.vox.fx.pitch = 0; ch.vox.fx.formant = 0; ch.vox.preset = 'Custom'; afterChange(ch, true); B.save(); } return; }
  const n = e.target.closest('.tkn'); if (!n) return;
  const take = B.take(n.closest('[data-take]').dataset.take); if (!take) return;
  n.innerHTML = `<input value="${B.esc(take.name)}" maxlength="40" aria-label="Take name">`;
  const i = n.firstChild; i.focus(); i.select();
  const done = ok => { if (ok && i.value.trim() && i.value.trim() != take.name) { B.commit(); take.name = i.value.trim(); B.dirty('list'); B.save(); } render(); };
  i.onkeydown = ev => { ev.stopPropagation(); if (ev.key == 'Enter') done(true); if (ev.key == 'Escape') done(false); };
  i.onblur = () => done(true);
});
w.addEventListener('input', e => {
  const k = e.target.dataset.vk, ch = curTrack(); if (!k || !ch) return;
  B.c1(); const v = +e.target.value; setK(ch, k, v); custom(ch, k);
  const d = ALL.find(x => x[0] == k), lab = w.querySelector(`[data-vv="${k}"]`); if (lab && d) lab.textContent = d[5](v);
  $('#vocSub').textContent = `${ch.name} · ${takesOf(ch).length} take${takesOf(ch).length == 1 ? '' : 's'} · ${ch.vox.preset}`;
  const sel = $('#vocPreset'); if (sel && ch.vox.preset == 'Custom' && sel.value != 'Custom') { if (![...sel.options].some(o => o.text == 'Custom')) sel.add(new Option('Custom', 'Custom', true, true)); sel.value = 'Custom'; }
  if (k == 'fx.pitch' || k == 'fx.formant') padShow(ch);
  B.audio.ensure(); B.audio.sync();
  if (!LIVE_FX.has(k)) reprocess(ch);
});
w.addEventListener('change', e => {
  const ch = curTrack();
  if (e.target.dataset.vk) { B.endGesture(); return; }
  if (e.target.id == 'vocCh') { B.L.vocCh = e.target.value; B.L.vocTake = null; B.saveL(); render(); return; }
  if (e.target.id == 'vocFile') { const f = e.target.files[0]; e.target.value = ''; if (f) B.importAudio(f); return; }
  if (e.target.id == 'vocPreset' && ch) { if (applyPreset(ch, e.target.value)) B.toast(`${ch.name}: ${e.target.value}`); return; }
  if (e.target.id == 'vocMic') { B.L.vocMic = e.target.value; B.saveL(); B.toast(e.target.value ? `Recording from ${e.target.selectedOptions[0].text}` : 'Recording from the default microphone'); return; }
  if (e.target.id == 'vocLiveNS') { B.L.vocLiveNS = e.target.checked; B.saveL(); B.toast(B.L.vocLiveNS ? 'The browser will also filter the microphone on your next recording' : 'The microphone is recorded as it is; noise cancel cleans the take afterwards'); return; }
  const vs = e.target.dataset.vsel;
  if (vs && ch) {
    B.commit(); const v = e.target.value;
    setK(ch, vs, vs == 'tune.key' && v != 'auto' ? +v : v);
    if (vs == 'tune.scale' && v != 'custom') ch.vox.tune.notes = null;
    custom(ch, vs); afterChange(ch, true); B.save();
  }
});
// the graph: hover shows what's under the pointer, drag a note to move it, double-click puts it back, a click plays from there
const cv = $('#vocGraph'), local = e => { const r = cv.getBoundingClientRect(); return {x:e.clientX - r.left, y:e.clientY - r.top}; };
const secAt = x => { const q = G.geo, take = B.take(B.L.vocTake); return q ? Math.max(0, (x - q.KW) / q.gw * q.dur) : take ? Math.max(0, (x - 44) / (cv.clientWidth - 44) * take.dur) : 0; };
cv.addEventListener('pointermove', e => {
  const p = local(e); G.mx = p.x; G.my = p.y;
  if (G.drag) { const dy = Math.round((G.drag.y0 - p.y) / (G.geo ? G.geo.rh : 10)); G.drag.moved = G.drag.moved || Math.abs(p.y - G.drag.y0) > 3; G.drag.dy = G.drag.moved ? dy : 0; redraw(); return; }
  const s = hitSeg(p.x, p.y); G.hover = s; cv.style.cursor = s ? 'ns-resize' : 'pointer'; redraw();
});
cv.addEventListener('pointerleave', () => { if (G.drag) return; G.mx = -1; G.hover = null; redraw(); });
cv.addEventListener('pointerdown', e => {
  if (e.button) return;
  const take = B.take(B.L.vocTake); if (!take) return;
  const p = local(e), s = hitSeg(p.x, p.y);
  if (s) { G.drag = {seg:s, take, y0:p.y, x0:p.x, dy:0, moved:false}; cv.setPointerCapture(e.pointerId); return; }
  if (p.x >= 44) preview(take, secAt(p.x));
});
const endDrag = ok => {
  const d = G.drag; if (!d) return; G.drag = null;
  if (ok && d.moved && d.dy) { const D = editAt(d.take, d.seg) + d.dy; moveNote(d.take, d.seg, D); B.toast(`${nn(d.seg.n)} → ${nn(d.seg.n + d.dy)}${D ? '' : ' (back where it was)'} · double-click a note to put it back`); }
  else if (ok && !d.moved) preview(d.take, secAt(d.x0));
  redraw();
};
cv.addEventListener('pointerup', () => endDrag(true));
cv.addEventListener('pointercancel', () => endDrag(false));
cv.addEventListener('dblclick', e => { const take = B.take(B.L.vocTake), p = local(e), s = take && hitSeg(p.x, p.y); if (s && editAt(take, s)) { moveNote(take, s, 0); B.toast('Note put back'); } });
cv.addEventListener('keydown', e => { if (e.key == 'Escape' && G.drag) { G.drag = null; redraw(); } });
// the voice pad: pitch across, size (formant) up and down
function padShow(ch) {
  const f = ch.vox.fx, dot = $('#vocPad i'), v = $('#vocPadV');
  if (dot) { dot.style.left = (f.pitch + 12) / 24 * 100 + '%'; dot.style.top = (12 - f.formant) / 24 * 100 + '%'; }
  if (v) v.textContent = `Pitch ${st(f.pitch)} · Size ${st(f.formant)}`;
  for (const k of ['fx.pitch', 'fx.formant']) { const i = w.querySelector(`[data-vk="${k}"]`), b = w.querySelector(`[data-vv="${k}"]`); if (i) i.value = getK(ch, k); if (b) b.textContent = st(getK(ch, k)); }
}
let padOn = false;
const padSet = e => {
  const ch = curTrack(), pad = $('#vocPad'); if (!ch || !pad) return;
  const r = pad.getBoundingClientRect(), x = B.clamp((e.clientX - r.left) / r.width, 0, 1), y = B.clamp((e.clientY - r.top) / r.height, 0, 1);
  const pitch = Math.round((x * 2 - 1) * 12), formant = Math.round((1 - y * 2) * 24) / 2;
  if (pitch == ch.vox.fx.pitch && formant == ch.vox.fx.formant) return;
  B.c1(); ch.vox.fx.pitch = pitch; ch.vox.fx.formant = formant; ch.vox.preset = 'Custom';
  $('#vocSub').textContent = `${ch.name} · ${takesOf(ch).length} take${takesOf(ch).length == 1 ? '' : 's'} · Custom`;
  padShow(ch); reprocess(ch);
};
w.addEventListener('pointerdown', e => {
  if (e.target.closest('#vocPad') && !e.button) { padOn = true; e.target.closest('#vocPad').setPointerCapture(e.pointerId); padSet(e); return; }
  if (e.target.closest('#vocAB') && !e.button) { e.preventDefault(); setBypass(true); }
});
w.addEventListener('pointermove', e => { if (padOn) padSet(e); });
const padUp = () => { if (padOn) { padOn = false; B.endGesture(); render(); } };
w.addEventListener('pointerup', padUp); w.addEventListener('pointercancel', padUp);
window.addEventListener('pointerup', () => setBypass(false)); window.addEventListener('blur', () => setBypass(false));
w.addEventListener('keydown', e => { if ((e.key == ' ' || e.key == 'Enter') && e.target.id == 'vocAB' && !e.repeat) { e.preventDefault(); e.stopPropagation(); setBypass(true); } });
w.addEventListener('keyup', e => { if ((e.key == ' ' || e.key == 'Enter') && e.target.id == 'vocAB') setBypass(false); });
function savePreset(ch) {
  const h = $('#vocSaveP'); if (!h) return;
  const box = document.createElement('span'); box.className = 'vsave';
  box.innerHTML = `<input maxlength="30" placeholder="Preset name" aria-label="Preset name"><button class="tb xs pri">Save</button>`;
  h.replaceWith(box); const i = box.querySelector('input'); i.focus();
  const done = ok => {
    const name = i.value.trim();
    if (ok && name) {
      if (PRESETS.some(p => p.name.toLowerCase() == name.toLowerCase())) { B.toast('A built-in preset has that name. Pick another.'); i.focus(); return; }
      const {key, scale, notes, ...tune} = ch.vox.tune;
      B.L.vocPresets = [...mine().filter(p => p.name != name), {name, tune, fx:{...ch.vox.fx}, harm:{...ch.vox.harm}}]; B.commit(); ch.vox.preset = name; B.saveL(); B.save(); B.toast(`Saved preset ${name}`);
    }
    render();
  };
  i.onkeydown = ev => { ev.stopPropagation(); if (ev.key == 'Enter') done(true); if (ev.key == 'Escape') done(false); };
  box.querySelector('button').onclick = () => done(true);
}
// drop audio files on the studio or the playlist to import them
for (const el of [w, $('#w-list')]) {
  el.addEventListener('dragover', e => { if ([...e.dataTransfer.items].some(i => i.kind == 'file')) e.preventDefault(); });
  el.addEventListener('drop', e => {
    const f = [...e.dataTransfer.files].find(f => B.isAudioFile ? B.isAudioFile(f) : /^audio\//.test(f.type) || /\.(wav|mp3|m4a|ogg|flac|aac|webm)$/i.test(f.name)); if (!f) return;
    e.preventDefault(); e.stopPropagation();
    let at = null;
    if (el.id == 'w-list' && B.listPos) at = B.listPos(e);
    B.importAudio(f, at);
  }, true);
}
B.openVocal = (chId, takeId, tab) => { if (chId) B.L.vocCh = chId; if (takeId) B.L.vocTake = takeId; if (tab) B.L.vocTab = tab; B.win.open('voc'); render(); };
// the guided tour points at things inside the tabs: show the right tab first
B.vocTabFor = target => {
  const t = /^voc-(tune|detect|notes)/.test(target) ? 'tune' : /^voc-(fx|pad)/.test(target) ? 'voice' : /^voc-harm/.test(target) ? 'harm' : /^voc-clean/.test(target) ? 'clean' : null;
  if (t && B.L.vocTab != t) { B.L.vocTab = t; render(); }
};
// Settings, Free up space: remove stored recordings that no project, backup or undo step uses
B.cleanAudio = async () => {
  const used = B.undoTakeIds(), re = /"id":"([^"]+)","ch":"/g;
  (B.S.takes || []).forEach(t => used.add(t.id));
  for (const b of B.backups()) { let m; re.lastIndex = 0; while ((m = re.exec(b.data))) used.add(m[1]); }
  let removed = 0, bytes = 0;
  for (const id of await IDB.keys()) {
    if (used.has(id)) continue;
    try { const r = await IDB.get(id); bytes += ((r && r.raw ? r.raw.length : 0) + (r && r.pre ? r.pre.length : 0)) * 4; await IDB.del(id); TK.delete(id); removed++; } catch (e) {}
  }
  return {removed, bytes};
};
// what the studio knows about a take (the room sound it kept, what noise cancel found, whether it plays in stereo)
B.takeInfo = id => { const e = TK.get(id); return e && e.raw ? {pre:e.pre ? +(e.pre.length / e.sr).toFixed(2) : 0, clean:e.clean && e.clean.info, stereo:!!(e.proc && e.proc.buf && e.proc.buf.numberOfChannels == 2), ready:!!(e.proc && e.proc.key == keyOf(B.take(id)))} : null; };
// the note blocks on the pitch graph, in page coordinates (for tests and the guided tour)
B.vocNoteBoxes = () => { const q = G.geo; if (!q) return []; const r = cv.getBoundingClientRect(); return segsOf(TK.get(q.take.id)).map(s => ({a:s.a, b:s.b, note:s.n, name:nn(s.n), x:r.left + (q.xOf(s.a * q.hop) + q.xOf((s.b + 1) * q.hop)) / 2, y:r.top + q.yOf(s.n), w:q.xOf((s.b + 1) * q.hop) - q.xOf(s.a * q.hop), rh:q.rh})); };
B.views.voc = {render, ph:() => {}};
B.on('reload', () => { if (B.win.isOpen('voc')) render(); B.audio.refreshClips(); });
window.addEventListener('resize', () => { if (B.win.isOpen('voc')) drawGraph(); });
new ResizeObserver(() => { if (B.win.isOpen('voc')) drawGraph(); }).observe($('#vocGraph'));
})();
