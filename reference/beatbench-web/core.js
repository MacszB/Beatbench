/* Beatbench core: data model, music helpers, state, undo and saving */
window.BB = {};
(() => {
const B = BB;
B.$ = s => document.querySelector(s);
B.$$ = s => [...document.querySelectorAll(s)];
B.esc = s => String(s ?? '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
B.clamp = (v, a, b) => Math.max(a, Math.min(b, v));
B.nid = () => Math.random().toString(36).slice(2, 10);
B.CB = {}; // in-app clipboard: notes, clips and channel steps
// how far Ctrl+B and repeated pastes jump: the selection's length rounded up to the next beat, half bar or whole bar, so copies stay in time
B.musSpan = (span, unit = 1) => {
  if (!(span > 0)) return unit;
  if (!Number.isInteger(Math.log2(16 / unit))) return Math.ceil(span / unit - 1e-6) * unit; // triplet grids keep their own spacing
  if (span > 16) return Math.ceil(span / 16 - 1e-6) * 16;
  let u = 16; while (u / 2 >= span - 1e-6 && u / 2 >= unit - 1e-6) u /= 2;
  return u;
};

/* events */
const L = {};
B.on = (e, f) => (L[e] = L[e] || []).push(f);
B.emit = (e, ...a) => (L[e] || []).forEach(f => f(...a));

/* sounds */
B.SOUNDS = {
  kick:   {name:'Kick',       color:'#f0717d', kind:'drum',  cat:'Drums',  desc:'Deep, punchy kick'},
  snare:  {name:'Snare',      color:'#f3a65f', kind:'drum',  cat:'Drums',  desc:'Crisp snare'},
  clap:   {name:'Clap',       color:'#e9cf6a', kind:'drum',  cat:'Drums',  desc:'Layered hand clap'},
  rim:    {name:'Rim',        color:'#d9b8f2', kind:'drum',  cat:'Drums',  desc:'Dry rimshot click'},
  hat:    {name:'Closed hat', color:'#93d89a', kind:'drum',  cat:'Drums',  desc:'Tight hi-hat'},
  openhat:{name:'Open hat',   color:'#5ccfb2', kind:'drum',  cat:'Drums',  desc:'Longer, airy hat'},
  shaker: {name:'Shaker',     color:'#b7d76f', kind:'drum',  cat:'Drums',  desc:'Soft shaker'},
  tom:    {name:'Tom',        color:'#6fb6f0', kind:'drum',  cat:'Drums',  desc:'Tunable tom'},
  bass:   {name:'Bass',       color:'#8193f5', kind:'synth', cat:'Synths', desc:'Saw bass with sub'},
  sub:    {name:'Sub bass',   color:'#7482e6', kind:'synth', cat:'Synths', desc:'Round sine sub'},
  lead:   {name:'Lead',       color:'#cf86ec', kind:'synth', cat:'Synths', desc:'Detuned saw lead'},
  pluck:  {name:'Pluck',      color:'#f08fb5', kind:'synth', cat:'Synths', desc:'Short, bright pluck'},
  keys:   {name:'Keys',       color:'#f2b38a', kind:'synth', cat:'Synths', desc:'Soft electric piano'},
  pad:    {name:'Pad',        color:'#6fd3e2', kind:'synth', cat:'Synths', desc:'Slow, warm chords'}
};
B.PR = {vol:[0, 1], pan:[-1, 1], tone:[0, 1], rev:[0, 1], dly:[0, 1], drv:[0, 1], wid:[0, 1], eq0:[-12, 12], eq1:[-12, 12], eq2:[-12, 12], tune:[-24, 24], att:[0, 1], rel:[0, 1], master:[0, 1.2], mwid:[0, 2], ascamt:[0, 1]};
B.PNAME = {vol:'Volume', pan:'Pan', tone:'Tone', rev:'Reverb send', dly:'Delay send', drv:'Drive', wid:'Width', eq0:'Low EQ', eq1:'Mid EQ', eq2:'High EQ', tune:'Tune', att:'Attack', rel:'Release', master:'Master volume', mwid:'Master width', ascamt:'Sidechain depth'};
B.AUTOK = ['vol', 'pan', 'tone', 'rev', 'dly', 'drv', 'wid', 'eq0', 'eq1', 'eq2'];
B.autoAt = (a, pos) => {
  const p = a.pts; if (!p || !p.length) return null;
  if (pos <= p[0].s) return p[0].v;
  for (let i = 1; i < p.length; i++) if (pos <= p[i].s) { const a0 = p[i - 1], a1 = p[i], f = (pos - a0.s) / Math.max(1e-6, a1.s - a0.s); return a0.v + (a1.v - a0.v) * f; }
  return p[p.length - 1].v;
};
B.autoName = a => a.ch == 'g' ? (a.k == 'master' ? 'Master · Volume' : B.PNAME[a.k] || a.k) : (B.chan(a.ch)?.name || '?') + ' · ' + (B.PNAME[a.k] || a.k);
B.GROOVES_T = {none:'No groove', shuffle:'Shuffle (MPC)', triplet:'Triplet swing', laid:'Laid back', push:'Push (rushed)', drunk:'Drunk (loose, human)'};
B.PCOL = ['#f0717d','#5fd6bd','#8193f5','#f3a65f','#cf86ec','#e9cf6a','#6fd3e2','#f08fb5'];
B.mkCh = (type, o = {}) => {
  const s = B.SOUNDS[type] || B.SOUNDS.lead;
  return {id:B.nid(), type, name:s.name, color:s.color, vol:.8, pan:0, rev:s.kind == 'synth' ? .2 : .05, dly:0, tone:.6, drv:0, wid:0, tune:0, att:0, rel:1 / 3, duck:null, mute:false, solo:false, eq:[0,0,0], ...(s.def || {}), ...o};
};
B.mkPat = (name, len = 16) => ({id:B.nid(), name, len, data:{}, groove:{type:'none', amt:.5}});
B.cell = (p, id) => {
  let c = p.data[id];
  if (!c) c = p.data[id] = {steps:[], notes:[]};
  while (c.steps.length < p.len) c.steps.push(0);
  if (c.steps.length > p.len) c.steps.length = p.len;
  return c;
};

/* music theory */
B.NN = ['C','C#','D','D#','E','F','F#','G','G#','A','A#','B'];
const SHARPS = [...B.NN], FLATS = ['C','Db','D','Eb','E','F','Gb','G','Ab','A','Bb','B'];
// shown note names follow the settings (sharps or flats, and the octave number middle C gets); the assistant always uses C4 for middle C
B.applyNames = () => { B.NN.splice(0, 12, ...(B.cfg('flats') ? FLATS : SHARPS)); };
B.octOf = m => Math.floor(m / 12) - 1 + ({c3:-1, c5:1}[B.cfg('octave')] || 0);
B.noteName = m => B.NN[((m % 12) + 12) % 12] + B.octOf(m);
B.sciName = m => SHARPS[((m % 12) + 12) % 12] + (Math.floor(m / 12) - 1);
B.parseNote = x => {
  if (typeof x == 'number') return Math.round(x);
  const s = String(x).trim();
  if (/^-?\d+$/.test(s)) return +s;
  const m = s.match(/^([A-Ga-g])([#b♯♭]?)(-?\d)$/);
  if (!m) return NaN;
  let n = B.NN.indexOf(m[1].toUpperCase());
  if (m[2] == '#' || m[2] == '♯') n++;
  if (m[2] == 'b' || m[2] == '♭') n--;
  return n + (+m[3] + 1) * 12;
};
B.SCALES = {
  'major':[0,2,4,5,7,9,11], 'minor':[0,2,3,5,7,8,10], 'dorian':[0,2,3,5,7,9,10], 'phrygian':[0,1,3,5,7,8,10],
  'mixolydian':[0,2,4,5,7,9,10], 'harmonic minor':[0,2,3,5,7,8,11], 'major pentatonic':[0,2,4,7,9], 'minor pentatonic':[0,3,5,7,10]
};
B.inScale = m => {
  const S = B.S;
  if (!S.scale || S.scale == 'off' || !B.SCALES[S.scale]) return true;
  return B.SCALES[S.scale].includes((((m - S.key) % 12) + 12) % 12);
};
// triad on scale degree d (0-based) of a 7-note scale, as semitones above the key root
B.triad = (scale, d) => {
  const sc = B.SCALES[scale] && B.SCALES[scale].length == 7 ? B.SCALES[scale] : B.SCALES.minor;
  return [0, 2, 4].map(o => sc[(d + o) % 7] + (d + o >= 7 ? 12 : 0) + (d >= 7 ? 12 : 0));
};

/* grooves: one-click drum patterns */
B.GROOVES = [
  {name:'Four on the floor', tag:'house', bpm:124, swing:.06, parts:{kick:'x---x---x---x---', clap:'----x-------x---', openhat:'--x---x---x---x-', hat:'x-x-x-x-x-x-x-x-'}},
  {name:'Trap bounce', tag:'trap', bpm:140, swing:0, parts:{kick:'x------x-x------', clap:'--------x-------', hat:'x-x-x-x-x-xxx-x-', openhat:'-------------x--'}},
  {name:'Boom bap', tag:'hip hop', bpm:90, swing:.28, parts:{kick:'x-------x-x-----', snare:'----x-------x---', hat:'x-x-x-x-x-x-x-x-'}},
  {name:'Dembow', tag:'reggaeton', bpm:96, swing:0, parts:{kick:'x---x---x---x---', snare:'---x--x----x--x-', hat:'x-x-x-x-x-x-x-x-'}},
  {name:'Two-step breaks', tag:'drum and bass', bpm:172, swing:0, parts:{kick:'x---------x-----', snare:'----x-------x---', hat:'x-x-x-x-x-x-x-x-', shaker:'-x-x-x-x-x-x-x-x'}},
  {name:'Warehouse techno', tag:'techno', bpm:130, swing:0, parts:{kick:'x---x---x---x---', openhat:'--x---x---x---x-', rim:'---x---x---x--x-'}},
  {name:'Lo-fi nod', tag:'lofi chill', bpm:82, swing:.32, parts:{kick:'x------x--x-----', snare:'----x-------x---', hat:'x-x-x-x-x-x-x-xx', shaker:'--x---x---x---x-'}},
  {name:'Afro swing', tag:'afrobeats', bpm:104, swing:.12, parts:{kick:'x--x---x--x-----', rim:'---x--x----x--x-', shaker:'x-xxx-xxx-xxx-xx', clap:'----x-------x---'}}
];

/* state */
B.valid = d => !!(d && Array.isArray(d.channels) && Array.isArray(d.patterns) && d.patterns.length && Array.isArray(d.clips));
B.migrate = d => {
  if (!B.valid(d)) return null;
  d.v = 2; d.bpm = B.clamp(+d.bpm || 120, 40, 240); d.swing ??= 0; d.master ??= .85; d.mode ??= 'pattern'; d.bars ??= 32; d.start ??= 0;
  if (!Array.isArray(d.tracks)) d.tracks = Array.from({length: typeof d.tracks == 'number' ? d.tracks : 8}, (_, i) => ({name:'Track ' + (i + 1), mute:false}));
  d.clips.forEach(k => { if (k.s == null) { k.s = (k.b || 0) * 16; delete k.b; } });
  d.channels.forEach(c => { c.dly ??= 0; c.eq ??= [0,0,0]; c.tone ??= .6; c.rev ??= .1; c.pan ??= 0; c.vol ??= .8; c.drv ??= 0; c.wid ??= 0; c.tune ??= 0; c.att ??= 0; c.rel ??= 1 / 3; c.duck ??= null; if (c.type == 'vocal') c.vox = B.voxFill(c.vox); else if (c.type == 'sampler') c.smp = B.smpFill(c.smp); else if (!B.SOUNDS[c.type]) c.type = 'lead'; });
  d.takes = Array.isArray(d.takes) ? d.takes.filter(t => t && t.id && t.dur > 0) : [];
  d.clips = d.clips.filter(k => k && (k.p || k.a));
  d.patterns.forEach(p => { p.groove ??= {type:'none', amt:.5}; });
  if (!Array.isArray(d.autos)) d.autos = [];
  d.autos = d.autos.filter(a => a && a.k && Array.isArray(a.pts)); d.autos.forEach(a => { a.id ??= B.nid(); a.pts.sort((x, y) => x.s - y.s); });
  d.clip ??= {mode:'off', drive:.3}; d.mwid ??= 1;
  d.patterns.forEach(p => Object.values(p.data).forEach(c => { c.steps ??= []; c.notes ??= []; c.notes.forEach(n => { n.v ??= .8; }); }));
  d.key ??= 9; d.scale ??= 'off';
  if (!(d.loop && d.loop.b > d.loop.a && d.loop.a >= 0)) d.loop = null;
  if (!d.patterns.find(p => p.id == d.cur)) d.cur = d.patterns[0].id;
  delete d.view;
  return d;
};
const N = a => a.map(([p, s, l, v = .8]) => ({p, s, l, v}));
B.demo = () => {
  const k = B.mkCh('kick'), c = B.mkCh('clap', {vol:.7}), h = B.mkCh('hat', {vol:.55, pan:.2}), o = B.mkCh('openhat', {vol:.45, pan:-.2});
  const b = B.mkCh('bass', {vol:.75, tone:.45}), pd = B.mkCh('pad', {vol:.6, rev:.4}), l = B.mkCh('lead', {vol:.55, rev:.3, dly:.25});
  const p1 = B.mkPat('Beat'), p2 = B.mkPat('Bass line'), p3 = B.mkPat('Chords', 32), p4 = B.mkPat('Melody');
  const st = (p, ch, a) => { const x = B.cell(p, ch.id); a.forEach(i => x.steps[i] = 1); };
  st(p1, k, [0,4,8,12]); st(p1, c, [4,12]); st(p1, h, [2,6,10,13]); st(p1, o, [14]);
  B.cell(p2, b.id).notes = N([[45,0,2,.9],[45,3,1,.6],[48,6,2,.8],[45,8,2,.9],[43,11,1,.6],[40,12,2,.85],[43,14,2,.7]]);
  B.cell(p3, pd.id).notes = N([[57,0,8],[60,0,8],[64,0,8],[53,8,8],[57,8,8],[60,8,8],[55,16,8],[60,16,8],[64,16,8],[55,24,8],[59,24,8],[62,24,8]]);
  B.cell(p4, l.id).notes = N([[76,0,2,.9],[74,2,1,.7],[72,3,3,.8],[69,6,2,.75],[72,8,2,.8],[74,10,2,.85],[76,12,4,.9]]);
  const clips = [];
  for (let i = 0; i < 8; i++) clips.push({t:0, s:i * 16, p:p1.id});
  for (let i = 2; i < 8; i++) clips.push({t:1, s:i * 16, p:p2.id});
  [4,6].forEach(i => clips.push({t:2, s:i * 16, p:p3.id}));
  [6,7].forEach(i => clips.push({t:3, s:i * 16, p:p4.id}));
  return B.migrate({bpm:122, swing:.1, master:.85, channels:[k,c,h,o,b,pd,l], patterns:[p1,p2,p3,p4], clips, cur:p1.id, sel:k.id, mode:'song', tracks:['Drums','Bass','Chords','Melody','Track 5','Track 6','Track 7','Track 8'].map(name => ({name, mute:false})), bars:32, start:0, key:9, scale:'minor'});
};
B.blank = () => {
  const k = B.mkCh('kick'), c = B.mkCh('clap', {vol:.7}), h = B.mkCh('hat', {vol:.55}), b = B.mkCh('bass', {vol:.75});
  const p = B.mkPat('Pattern 1', +B.cfg('patLen') || 16);
  return B.migrate({bpm:B.clamp(+B.cfg('newBpm') || 120, 40, 240), swing:0, master:.85, channels:[k,c,h,b], patterns:[p], clips:[], cur:p.id, sel:k.id, mode:'pattern', tracks:8, bars:32, start:0, key:0, scale:'off'});
};

B.pat = id => B.S.patterns.find(p => p.id == id);
B.curPat = () => B.pat(B.S.cur) || B.S.patterns[0];
B.chan = id => B.S.channels.find(c => c.id == id);
B.selCh = () => B.chan(B.S.sel) || B.S.channels[0];
B.pcol = p => p.color || B.PCOL[Math.max(0, B.S.patterns.indexOf(p)) % B.PCOL.length];
B.PCOLS = [...B.PCOL, '#9adf6e', '#e48a5a', '#7fa7f0', '#c9b08a', '#b7bfcc', '#56b37f']; // choices when you color a pattern yourself
B.norm = s => String(s ?? '').toLowerCase().replace(/[^a-z0-9]/g, '');
B.findCh = x => { const n = B.norm(x); return B.S.channels.find(c => c.id == x) || B.S.channels.find(c => B.norm(c.name) == n) || B.S.channels.find(c => B.norm(c.type) == n) || B.S.channels.find(c => n && B.norm(c.name).includes(n)); };
B.findPat = x => { const n = B.norm(x); return B.S.patterns.find(p => p.id == x) || B.S.patterns.find(p => B.norm(p.name) == n) || B.S.patterns.find(p => n && B.norm(p.name).includes(n)); };
/* vocal tracks: takes (audio kept in this browser) placed in the playlist as audio clips {a: take id, t, s, off, len} (off and len in seconds) */
B.VOX0 = {tune:{on:true, key:'auto', scale:'auto', notes:null, speed:.045, amt:1, human:.3, flex:0, natvib:.6},
  fx:{pitch:0, formant:0, octave:0, octup:0, robot:0, vocoder:0, whisper:0, growl:0, crush:0, radio:0, alien:0, vib:0, vibRate:5.5, double:0, comp:.45, deess:.3, air:.2, tone:0},
  harm:{a:'off', b:'off', level:.55, width:.7, loose:.35},
  clean:{on:true, amt:.6, sens:.5, gate:.2, breath:0, low:75, hum:'auto'},
  preset:'Soft tune'};
// vocal settings from older projects keep sounding the same: the newer polish starts at zero and noise clean-up starts off
B.voxFill = v => {
  const O = B.VOX0, old = v && !v.clean, L = old ? {tune:{flex:0, natvib:v.tune && v.tune.speed < .003 ? 0 : .6}, fx:{deess:0, air:0}, clean:{on:false}} : {};
  return {tune:{...O.tune, ...L.tune, ...(v && v.tune)}, fx:{...O.fx, ...L.fx, ...(v && v.fx)}, harm:{...O.harm, ...(v && v.harm)}, clean:{...O.clean, ...L.clean, ...(v && v.clean)}, preset:(v && v.preset) || O.preset, track:v ? v.track : undefined};
};
B.mkVocal = (name = 'Vocals') => ({id:B.nid(), type:'vocal', name, color:'#ff8fc8', vol:.85, pan:0, rev:.16, dly:.05, tone:.6, drv:0, wid:0, tune:0, att:0, rel:1 / 3, duck:null, mute:false, solo:false, eq:[0,0,0], vox:B.voxFill()});
/* sampler channels play a sample of your own (samples.js keeps the audio, sampler.js is its window). Positions are fractions of the
   sample as it plays (reversed if Reverse is on), fades are in seconds of the sample, the envelope in seconds */
B.SMP0 = {sid:null, name:'', s:0, e:1, fi:0, fo:0, root:60, fine:0, gain:0, rev:false, norm:false, cut:false,
  loop:false, la:0, lb:1, xf:0, env:{on:false, a:0, d:.3, s:1, r:.15}, flt:{type:'off', cut:1, res:.15},
  fit:{beats:0, mode:'stretch'}, sl:{on:false, by:'equal', n:8, div:4, sens:.5, pts:[]}};
B.smpFill = v => {
  const O = B.SMP0, x = v && typeof v == 'object' ? v : {}, f = (a, lo, hi, d) => Number.isFinite(+a) ? B.clamp(+a, lo, hi) : d;
  const o = {...O, ...x, env:{...O.env, ...x.env}, flt:{...O.flt, ...x.flt}, fit:{...O.fit, ...x.fit}, sl:{...O.sl, ...x.sl}};
  o.s = f(o.s, 0, .999, 0); o.e = f(o.e, o.s + .001, 1, 1); o.la = f(o.la, o.s, o.e, o.s); o.lb = f(o.lb, o.la, o.e, o.e);
  o.root = Math.round(f(o.root, 0, 127, 60)); o.fine = f(o.fine, -100, 100, 0); o.gain = f(o.gain, -36, 24, 0); o.fi = f(o.fi, 0, 30, 0); o.fo = f(o.fo, 0, 30, 0); o.xf = f(o.xf, 0, 2, 0);
  o.sl.pts = (Array.isArray(o.sl.pts) ? o.sl.pts : []).map(Number).filter(t => t > o.s && t < o.e).sort((a, b) => a - b);
  return o;
};
B.mkSampler = (sid = null, name = 'Sampler', o = {}) => ({id:B.nid(), type:'sampler', name:String(name).slice(0, 40) || 'Sampler', color:'#f2b84b', vol:.8, pan:0, rev:.06, dly:0, tone:.6, drv:0, wid:0, tune:0, att:0, rel:1 / 3, duck:null, mute:false, solo:false, eq:[0,0,0], smp:B.smpFill({sid, name:sid ? name : ''}), ...o});
// the note a channel plays at its own pitch (a step in the channel rack plays this note)
B.rootOf = ch => !ch ? 60 : ch.type == 'sampler' ? (ch.smp ? ch.smp.root : 60) : B.SOUNDS[ch.type] ? B.SOUNDS[ch.type].root ?? 60 : 60;
B.take = id => (B.S.takes || []).find(t => t.id == id);
B.stepSec = () => 60 / B.S.bpm / 4;
B.clipOk = k => k.a ? !!B.take(k.a) : !!B.pat(k.p);
B.clipSec = k => { const t = B.take(k.a); return Math.max(.02, k.len ?? ((t ? t.dur : 1) - (k.off || 0))); };
B.clipLen = k => k.a ? B.clipSec(k) / B.stepSec() : k.len ?? (B.pat(k.p)?.len || 16);
// a song position in steps as bar:beat:step
B.posText = st => { st = Math.max(0, Math.floor(st)); return `${(st >> 4) + 1}:${((st >> 2) & 3) + 1}:${(st & 3) + 1}`; };
B.songLen = () => { let e = 64; B.S.clips.forEach(k => { if (B.clipOk(k)) e = Math.max(e, k.s + B.clipLen(k)); }); return Math.ceil(e / 16) * 16; };
B.chFor = type => B.S.channels.find(c => c.type == type) || (() => { const c = B.mkCh(type); B.S.channels.push(c); return c; })();

/* apply a groove into a new pattern; returns the pattern */
B.applyGroove = (g, setTempo = true) => {
  const p = B.mkPat(g.name);
  B.S.patterns.push(p);
  Object.entries(g.parts).forEach(([type, str]) => {
    const ch = B.chFor(type), c = B.cell(p, ch.id);
    [...str].forEach((x, i) => { if (i < p.len) c.steps[i] = x == 'x' ? 1 : 0; });
  });
  B.S.cur = p.id;
  if (setTempo) { B.S.bpm = g.bpm; B.S.swing = g.swing; }
  return p;
};

/* undo, redo, saving */
const U = [], R = [];
B.snap = () => JSON.stringify(B.S);
// recordings an undo step could bring back (take ids in the undo and redo history), so tidying up never removes them
B.undoTakeIds = () => { const ids = new Set(), re = /"id":"([^"]+)","ch":"/g; for (const j of [...U, ...R]) { let m; re.lastIndex = 0; while ((m = re.exec(j))) ids.add(m[1]); } return ids; };
// the undo and redo history as saved text (so tidying up storage never removes audio an undo step could bring back)
B.histText = () => [...U, ...R];
B.commit = () => { U.push(B.snap()); while (U.length > (+B.cfg('undo') || 200)) U.shift(); R.length = 0; };
let pend = false;
B.c1 = () => { if (!pend) { B.commit(); pend = true; } };
B.endGesture = () => { if (pend) { pend = false; B.save(); } };
// steps that changed nothing (a click that only selected something) are skipped, so Ctrl+Z always undoes a real change
B.undo = () => { const cur = B.snap(); while (U.length && U[U.length - 1] === cur) U.pop(); if (!U.length) return B.toast('Nothing to undo'); R.push(cur); B.S = JSON.parse(U.pop()); B.reload(); B.toast('Undone'); };
B.redo = () => { const cur = B.snap(); while (R.length && R[R.length - 1] === cur) R.pop(); if (!R.length) return B.toast('Nothing to redo'); U.push(cur); B.S = JSON.parse(R.pop()); B.reload(); B.toast('Redone'); };
B.restore = snapStr => { B.commit(); B.S = JSON.parse(snapStr); B.reload(); };
let st = 0, stL = 0;
/* settings (the Settings window): kept per browser, with the window layout */
B.CFG0 = {accent:'mint', tips:'bar', motion:'auto', time:'bars', flats:false, octave:'c4', meters:'smooth',
  engine:'normal', out:'', metroVol:.7, metroSound:'click', metroAccent:true, audition:true, bgPause:false,
  countIn:1, recOffset:0, monitorFx:true, newVocClean:true, newVocPreset:'Soft tune',
  knob:'normal', wheelKnobs:true, patLen:16, newBpm:120, undo:200,
  replyLen:'normal', chips:true, expKbps:192, expRate:44100, expTail:true, bkEvery:3, bkKeep:10,
  smpPreview:true, smpRoot:false, smpMax:300};
B.cfg = k => { const c = B.L && B.L.cfg; return c && c[k] !== undefined ? c[k] : B.CFG0[k]; };
B.setCfg = (k, v) => { B.L.cfg = B.L.cfg || {}; B.L.cfg[k] = v; B.saveL(); B.emit('cfg', k, v); };
B.VERSION = '2026.12.20';
// animations and gliding: the Animations setting, or the system's reduce-motion choice
B.motion = () => { const m = B.cfg('motion'); return m == 'full' || (m != 'reduce' && !(window.matchMedia && matchMedia('(prefers-reduced-motion: reduce)').matches)); };
// inside Claude (an artifact) the page gets Claude's runtime; the offline copy (Beatbench.html on someone's computer) does not
B.hosted = () => !!(window.claude && window.claude.use);
B.save = () => { clearTimeout(st); st = setTimeout(() => { st = 0; try { localStorage.setItem('beatbench.v1', B.snap()); } catch (e) {} }, 400); };
// a save still waiting when the page closes or reloads is written at once
addEventListener('pagehide', () => { if (st && B.S && !B.erasing) { clearTimeout(st); st = 0; try { localStorage.setItem('beatbench.v1', B.snap()); } catch (e) {} } });
B.saveL = () => { clearTimeout(stL); stL = setTimeout(() => { try { localStorage.setItem('beatbench.layout', JSON.stringify(B.L)); } catch (e) {} }, 400); };
B.reload = () => { B.S = B.migrate(B.S) || B.S; if (!B.pat(B.S.cur)) B.S.cur = B.S.patterns[0].id; B.emit('reload'); B.save(); };
let tt = 0;
B.toast = t => { const el = B.$('#toast'); el.textContent = t; el.classList.remove('act'); el.classList.add('on'); clearTimeout(tt); tt = setTimeout(() => el.classList.remove('on'), 1800); };
// a message with a button (Undo), up a little longer
B.toastAct = (t, label, fn, ms = 6000) => {
  const el = B.$('#toast'); el.textContent = t;
  const b = document.createElement('button'); b.className = 'tb xs'; b.textContent = label; el.append(' ', b);
  b.onclick = () => { el.classList.remove('on', 'act'); clearTimeout(tt); fn(); };
  el.classList.add('on', 'act'); clearTimeout(tt); tt = setTimeout(() => el.classList.remove('on', 'act'), ms);
};
})();
