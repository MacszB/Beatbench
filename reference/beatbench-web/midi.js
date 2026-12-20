/* Beatbench MIDI import: Standard MIDI Files (format 0, 1 and 2, and RIFF RMID) decoded into channels, notes and patterns.
   The reader keeps musical time (ticks), so notes land on Beatbench's grid whatever the file's tempo. Ideas from Frostwave's
   decoder: the RIFF wrapper, running status, damaged tracks kept, sustain pedal holding notes, the pitch-bend range (RPN 0). */
(() => {
const B = BB, $ = B.$, $$ = B.$$;

/* ---------- reading the file ---------- */
const GM = ['Acoustic Grand Piano', 'Bright Acoustic Piano', 'Electric Grand Piano', 'Honky-tonk Piano', 'Electric Piano 1', 'Electric Piano 2', 'Harpsichord', 'Clavinet',
  'Celesta', 'Glockenspiel', 'Music Box', 'Vibraphone', 'Marimba', 'Xylophone', 'Tubular Bells', 'Dulcimer',
  'Drawbar Organ', 'Percussive Organ', 'Rock Organ', 'Church Organ', 'Reed Organ', 'Accordion', 'Harmonica', 'Tango Accordion',
  'Nylon Guitar', 'Steel Guitar', 'Jazz Guitar', 'Clean Electric Guitar', 'Muted Guitar', 'Overdriven Guitar', 'Distortion Guitar', 'Guitar Harmonics',
  'Acoustic Bass', 'Finger Bass', 'Pick Bass', 'Fretless Bass', 'Slap Bass 1', 'Slap Bass 2', 'Synth Bass 1', 'Synth Bass 2',
  'Violin', 'Viola', 'Cello', 'Contrabass', 'Tremolo Strings', 'Pizzicato Strings', 'Orchestral Harp', 'Timpani',
  'String Ensemble 1', 'String Ensemble 2', 'Synth Strings 1', 'Synth Strings 2', 'Choir Aahs', 'Voice Oohs', 'Synth Voice', 'Orchestra Hit',
  'Trumpet', 'Trombone', 'Tuba', 'Muted Trumpet', 'French Horn', 'Brass Section', 'Synth Brass 1', 'Synth Brass 2',
  'Soprano Sax', 'Alto Sax', 'Tenor Sax', 'Baritone Sax', 'Oboe', 'English Horn', 'Bassoon', 'Clarinet',
  'Piccolo', 'Flute', 'Recorder', 'Pan Flute', 'Blown Bottle', 'Shakuhachi', 'Whistle', 'Ocarina',
  'Square Lead', 'Sawtooth Lead', 'Calliope Lead', 'Chiff Lead', 'Charang Lead', 'Voice Lead', 'Fifths Lead', 'Bass + Lead',
  'New Age Pad', 'Warm Pad', 'Polysynth Pad', 'Choir Pad', 'Bowed Pad', 'Metallic Pad', 'Halo Pad', 'Sweep Pad',
  'Rain FX', 'Soundtrack FX', 'Crystal FX', 'Atmosphere FX', 'Brightness FX', 'Goblins FX', 'Echoes FX', 'Sci-fi FX',
  'Sitar', 'Banjo', 'Shamisen', 'Koto', 'Kalimba', 'Bagpipe', 'Fiddle', 'Shanai',
  'Tinkle Bell', 'Agogo', 'Steel Drums', 'Woodblock', 'Taiko Drum', 'Melodic Tom', 'Synth Drum', 'Reverse Cymbal',
  'Guitar Fret Noise', 'Breath Noise', 'Seashore', 'Bird Tweet', 'Telephone Ring', 'Helicopter', 'Applause', 'Gunshot'];
B.GM = GM;
const text = d => {
  let s; try { s = new TextDecoder('utf-8', {fatal:true}).decode(d); } catch (e) { s = ''; for (let i = 0; i < d.length; i++) s += String.fromCharCode(d[i]); }
  return s.replace(/[\x00-\x1f]/g, ' ').replace(/\s+/g, ' ').trim();
};
B.isMidiFile = f => !!f && (/\.(mid|midi|kar|rmi|smf)$/i.test(f.name || '') || /^audio\/(x-)?mid(i)?$/i.test(f.type || ''));
B.midiFiles = list => [...(list || [])].filter(B.isMidiFile);

B.midiParse = ab => {
  const u = new Uint8Array(ab); let p = 0;
  const need = n => { if (p + n > u.length) throw new Error('the file ends too early'); };
  const str = n => { need(n); let s = ''; for (let i = 0; i < n; i++) s += String.fromCharCode(u[p + i]); p += n; return s; };
  const u32 = () => { need(4); const v = ((u[p] << 24) | (u[p + 1] << 16) | (u[p + 2] << 8) | u[p + 3]) >>> 0; p += 4; return v; };
  const u16 = () => { need(2); const v = (u[p] << 8) | u[p + 1]; p += 2; return v; };
  const vlq = () => { let v = 0, b, k = 0; do { need(1); b = u[p++]; v = v * 128 + (b & 127); } while ((b & 128) && ++k < 4); return v; };
  // the header: at the start, inside a RIFF RMID wrapper, or after a little junk (some files carry a MacBinary header)
  let at = -1;
  for (let i = 0; i + 4 <= Math.min(u.length, 1028); i++) if (u[i] == 0x4d && u[i + 1] == 0x54 && u[i + 2] == 0x68 && u[i + 3] == 0x64) { at = i; break; }
  if (at < 0) throw new Error("it isn't a Standard MIDI File (the MThd header is missing)");
  p = at + 4;
  const hl = u32(), format = u16(); u16(); const div = u16(); p += Math.max(0, hl - 6);
  let ppq = 0, tps = 0;
  if (div & 0x8000) { let fps = 256 - (div >> 8); if (fps == 29) fps = 29.97; tps = fps * (div & 255) || 1000; } else ppq = div || 96;
  const tracks = [];
  while (p + 8 <= u.length && tracks.length < 1024) {
    const id = str(4), len = u32(), end = Math.min(u.length, p + len);
    if (id != 'MTrk') { p = end; continue; }
    const ev = []; let tick = 0, rs = 0;
    try {
      while (p < end) {
        tick += vlq(); need(1);
        let st = u[p];
        if (st & 0x80) p++; else if (rs) st = rs; else throw 0;
        if (st == 0xFF) { need(1); const type = u[p++], l = vlq(); need(l); ev.push({tick, meta:type, data:u.subarray(p, p + l)}); p += l; if (type == 0x2F) break; }
        else if (st == 0xF0 || st == 0xF7) { const l = vlq(); need(l); p += l; rs = 0; }
        else if (st >= 0xF1) { p += st == 0xF2 ? 2 : st == 0xF1 || st == 0xF3 ? 1 : 0; }
        else { rs = st; const ty = st >> 4; need(1); const a = u[p++] & 127; let b = 0; if (ty != 0xC && ty != 0xD) { need(1); b = u[p++] & 127; } ev.push({tick, ty, ch:st & 15, a, b}); }
      }
    } catch (e) { /* a damaged track keeps what was read */ }
    p = end; tracks.push(ev);
  }
  if (!tracks.length) throw new Error('the file has no tracks');
  // format 2 holds independent sequences: they play one after another
  if (format == 2) { let off = 0; for (const ev of tracks) { let mx = 0; for (const e of ev) { e.tick += off; mx = Math.max(mx, e.tick); } off = mx; } }
  const all = [];
  tracks.forEach((ev, tr) => ev.forEach((e, o) => { e.tr = tr; e.o = o; all.push(e); }));
  all.sort((x, y) => x.tick - y.tick || x.tr - y.tr || x.o - y.o);

  // play the events through: programs, the sustain pedal and pitch bend per channel; note-ons paired with their note-offs
  const chs = Array.from({length:16}, () => ({prog:0, set:false, bend:0, range:2, rpnM:127, rpnL:127}));
  const open = new Map(), pedal = new Map(), bends = Array.from({length:16}, () => []), notes = [];
  let tempo = null, tempoN = 0, lastUs = 0, sig = null, key = null, last = 0;
  const names = {}, insts = {}, progs = {};
  const finish = (n, tick) => { n.t1 = Math.max(tick, n.t0 + 1); notes.push(n); };
  for (const e of all) {
    last = Math.max(last, e.tick);
    if (e.meta != null) {
      if (e.meta == 0x51 && e.data.length >= 3) { const us = (e.data[0] << 16) | (e.data[1] << 8) | e.data[2]; if (us && us != lastUs) { if (!tempo) tempo = us; tempoN++; lastUs = us; } }
      else if (e.meta == 0x58 && e.data.length >= 2 && !sig) sig = {n:e.data[0] || 4, d:Math.pow(2, Math.min(6, e.data[1]))};
      else if (e.meta == 0x59 && e.data.length >= 2 && !key) key = {sf:(e.data[0] << 24) >> 24, mi:e.data[1] ? 1 : 0};
      else if (e.meta == 3 && names[e.tr] == null) names[e.tr] = text(e.data);
      else if (e.meta == 4 && insts[e.tr] == null) insts[e.tr] = text(e.data);
      continue;
    }
    const c = chs[e.ch], pk = e.tr * 16 + e.ch;
    if (e.ty == 9 && e.b > 0) {
      const k = pk * 128 + e.a; let l = open.get(k); if (!l) open.set(k, l = []);
      l.push({t0:e.tick, key:e.a, vel:e.b, ch:e.ch, tr:e.tr, prog:c.prog, set:c.set});
    } else if (e.ty == 8 || e.ty == 9) {
      const l = open.get(pk * 128 + e.a);
      if (l && l.length) { const n = l.shift(), s = pedal.get(pk); if (s && s.on) s.held.push(n); else finish(n, e.tick); }
    } else if (e.ty == 0xB) {
      if (e.a == 64) { let s = pedal.get(pk); if (!s) pedal.set(pk, s = {on:false, held:[]}); const on = e.b >= 64; if (s.on && !on) { s.held.forEach(n => finish(n, e.tick)); s.held = []; } s.on = on; }
      else if (e.a == 101) c.rpnM = e.b; else if (e.a == 100) c.rpnL = e.b;
      else if (e.a == 6 && c.rpnM == 0 && c.rpnL == 0) c.range = e.b || 2;
      else if (e.a == 121) { c.bend = 0; bends[e.ch].push([e.tick, 0]); }
      else if (e.a == 120 || e.a == 123) {
        for (const [k, l] of open) if (Math.floor(k / 128) == pk) { l.forEach(n => finish(n, e.tick)); open.delete(k); }
        const s = pedal.get(pk); if (s) { s.held.forEach(n => finish(n, e.tick)); s.held = []; }
      }
    } else if (e.ty == 0xC) { c.prog = e.a; c.set = true; progs[pk] = true; }
    else if (e.ty == 0xE) { c.bend = (((e.b << 7) | e.a) - 8192) / 8192 * c.range; bends[e.ch].push([e.tick, c.bend]); }
  }
  for (const l of open.values()) l.forEach(n => finish(n, last));
  for (const s of pedal.values()) s.held.forEach(n => finish(n, last));
  notes.sort((x, y) => x.t0 - y.t0 || x.key - y.key);
  // pitch bend: the bend a note starts on, and how far it has moved by its end (a slide)
  const bendAt = (ch, t) => { const b = bends[ch]; let lo = 0, hi = b.length - 1, v = 0; while (lo <= hi) { const m = (lo + hi) >> 1; if (b[m][0] <= t) { v = b[m][1]; lo = m + 1; } else hi = m - 1; } return v; };
  for (const n of notes) { n.b0 = bendAt(n.ch, n.t0); n.b1 = bendAt(n.ch, n.t1 - 1); }
  const lenT = notes.reduce((m, n) => Math.max(m, n.t1), 0) || last;
  return {format, ppq, tps, tracks:tracks.length, names, insts, notes, tempo:tempo ? 60e6 / tempo : null, tempoN, sig, key, lenT};
};

/* ---------- what each part becomes ---------- */
// drum kit pieces (General MIDI channel 10): a channel each, with the sound to use; pitched pieces keep their notes
const PIECES = {
  kick:{label:'Kick', snd:'Punchy Kick', cat:'Kicks'}, snare:{label:'Snare', snd:'Snare', cat:'Snares'}, clap:{label:'Clap', snd:'Clap', cat:'Claps'},
  rim:{label:'Rim', snd:'Side Stick', cat:'Rims & Snaps'}, hat:{label:'Hi-hat', snd:'Closed hat', cat:'Hats'}, openhat:{label:'Open hat', snd:'Open hat', cat:'Open Hats'},
  crash:{label:'Crash', snd:'Crash', cat:'Cymbals'}, ride:{label:'Ride', snd:'Ride', cat:'Cymbals'}, bell:{label:'Ride bell', snd:'Ride Bell', cat:'Cymbals'},
  tom:{label:'Toms', snd:'Tom', cat:'Toms', pitched:true}, tamb:{label:'Tambourine', snd:'Tambourine', cat:'Percussion'}, cowbell:{label:'Cowbell', snd:'Cowbell', cat:'Percussion'},
  bongo:{label:'Bongos', snd:'Bongo High', cat:'Percussion', pitched:true}, conga:{label:'Congas', snd:'Conga High', cat:'Percussion', pitched:true},
  timbale:{label:'Timbales', snd:'Timbale', cat:'Percussion', pitched:true}, agogo:{label:'Agogo', snd:'Agogo High', cat:'Percussion', pitched:true},
  shaker:{label:'Shaker', snd:'Shaker', cat:'Percussion'}, wood:{label:'Woodblock', snd:'Woodblock', cat:'Percussion', pitched:true}, clave:{label:'Clave', snd:'Clave', cat:'Percussion'},
  triangle:{label:'Triangle', snd:'Triangle', cat:'Percussion'}, guiro:{label:'Guiro', snd:'Guiro', cat:'Percussion'}, whistle:{label:'Whistle', snd:'Whistle', cat:'Percussion'},
  perc:{label:'Percussion', snd:'Hand Drum', cat:'Percussion', pitched:true}
};
// GM drum notes: [piece, semitones from the piece's own pitch]
const GMDRUM = {35:['kick'], 36:['kick'], 37:['rim'], 38:['snare'], 40:['snare'], 39:['clap'], 42:['hat'], 44:['hat'], 46:['openhat'],
  41:['tom', -7], 43:['tom', -5], 45:['tom', -3], 47:['tom', 0], 48:['tom', 2], 50:['tom', 5], 49:['crash'], 52:['crash'], 55:['crash'], 57:['crash'], 51:['ride'], 59:['ride'], 53:['bell'],
  54:['tamb'], 56:['cowbell'], 58:['perc', 4], 60:['bongo', 0], 61:['bongo', -5], 62:['conga', 2], 63:['conga', 0], 64:['conga', -5], 65:['timbale', 0], 66:['timbale', -5],
  67:['agogo', 0], 68:['agogo', -5], 69:['shaker'], 70:['shaker'], 82:['shaker'], 71:['whistle'], 72:['whistle'], 73:['guiro'], 74:['guiro'], 75:['clave'], 76:['wood', 0], 77:['wood', -5],
  78:['perc', 7], 79:['perc', 3], 80:['triangle'], 81:['triangle']};
const pieceOf = key => GMDRUM[key] || ['perc', B.clamp(key - 60, -12, 12)];
// names that say what a part is (checked in this order)
const HINTS = [[/\b808s?\b/i, '808s'], [/kick|\bbd\b|bass ?drum/i, 'p:kick'], [/snare|\bsnr\b|\bsd\b/i, 'p:snare'], [/clap/i, 'p:clap'], [/\brim|snap|side ?stick/i, 'p:rim'],
  [/open ?h(i|at)|\boh\b/i, 'p:openhat'], [/h(i|igh)[ -]?hats?|\bhh\b|\bhats?\b/i, 'p:hat'], [/crash|cymbal/i, 'p:crash'], [/\bride\b/i, 'p:ride'], [/\btoms?\b/i, 'p:tom'],
  [/shaker|maraca/i, 'p:shaker'], [/tamb/i, 'p:tamb'], [/cowbell/i, 'p:cowbell'], [/conga/i, 'p:conga'], [/bongo/i, 'p:bongo'], [/\bperc/i, 'p:perc'], [/drum|\bkit\b|\bdrums?\b|\bbeat\b/i, 'drums'],
  [/\bsub\b|bass/i, 'Bass'], [/\bpad|atmos|ambien|drone|texture/i, 'Pads'], [/choir|\bvox\b|vocal|voice/i, 'Vox'],
  [/piano|\bkeys?\b|rhodes|\bep\b|organ|wurli|clav/i, 'Keys'], [/pluck|guitar|harp|kalimba|koto|sitar|banjo/i, 'Plucks'],
  [/bell|mallet|marimba|vibe|glock|xylo|celest|music ?box/i, 'Mallets & Bells'],
  [/string|violin|viola|cello|orch|brass|horn|trumpet|trombone|tuba|flute|\bsax|clarinet|oboe/i, 'Strings & Brass'],
  [/chord|stab/i, 'Keys'], [/lead|synth|hook|\barp|melod/i, 'Leads'], [/\bfx\b|riser|sweep|impact|noise/i, 'FX']];
// General MIDI instruments: [first program, last, category, words for the closest sound]
const GMMAP = [[0, 1, 'Keys', 'bright piano'], [2, 2, 'Keys', 'electric grand'], [3, 3, 'Keys', 'bright piano'], [4, 4, 'Keys', 'tine piano'], [5, 5, 'Keys', 'digital piano'], [6, 6, 'Keys', 'harpsi'], [7, 7, 'Keys', 'clav'], [8, 8, 'Mallets & Bells', 'celesta'], [9, 9, 'Mallets & Bells', 'glockenspiel'],
  [10, 10, 'Mallets & Bells', 'music box'], [11, 11, 'Mallets & Bells', 'vibraphone'], [12, 12, 'Mallets & Bells', 'marimba'], [13, 13, 'Mallets & Bells', 'xylophone'], [14, 14, 'Mallets & Bells', 'tubular bell'],
  [15, 15, 'Plucks', 'koto'], [16, 16, 'Keys', 'drawbar organ'], [17, 17, 'Keys', 'jazz organ'], [18, 18, 'Keys', 'rock organ'], [19, 19, 'Keys', 'church organ'], [20, 20, 'Keys', 'harmonium'], [21, 23, 'Keys', 'accordion'], [24, 24, 'Plucks', 'nylon guitar'], [25, 25, 'Plucks', 'steel guitar'],
  [26, 27, 'Plucks', 'clean guitar'], [28, 28, 'Plucks', 'muted guitar'], [29, 31, 'Plucks', 'crunch guitar'], [32, 32, 'Bass', 'upright'], [33, 33, 'Bass', 'finger'], [34, 34, 'Bass', 'muted pick'],
  [35, 35, 'Bass', 'mellow'], [36, 37, 'Bass', 'slap'], [38, 39, 'Bass', 'synth saw'], [40, 41, 'Strings & Brass', 'solo string'], [42, 43, 'Strings & Brass', 'low solo string'], [44, 44, 'Strings & Brass', 'tremolo'],
  [45, 45, 'Strings & Brass', 'pizzicato'], [46, 46, 'Plucks', 'harp'], [47, 47, 'Toms', 'timpani'], [48, 49, 'Strings & Brass', 'strings ensemble'], [50, 51, 'Pads', 'string pad'], [52, 53, 'Vox', 'vox ah'],
  [54, 54, 'Vox', 'synth choir'], [55, 55, 'Strings & Brass', 'orchestra hit'], [56, 59, 'Strings & Brass', 'bright horn'], [60, 60, 'Strings & Brass', 'soft horn'], [61, 63, 'Strings & Brass', 'brass section'],
  [64, 71, 'Strings & Brass', 'reed wind'], [72, 74, 'Strings & Brass', 'flute'], [75, 75, 'Strings & Brass', 'pan flute'], [76, 78, 'Strings & Brass', 'flute'], [79, 79, 'Strings & Brass', 'ocarina'],
  [80, 80, 'Leads', 'square'], [81, 81, 'Leads', 'saw'], [82, 82, 'Leads', 'flute'], [83, 83, 'Leads', 'soft sine'], [84, 84, 'Leads', 'screamer'], [85, 85, 'Leads', 'talk'], [86, 86, 'Leads', 'supersaw'], [87, 87, 'Leads', 'fat'],
  [88, 88, 'Pads', 'dream'], [89, 89, 'Pads', 'warm'], [90, 90, 'Pads', 'supersaw'], [91, 91, 'Pads', 'choir'], [92, 92, 'Pads', 'string'], [93, 93, 'Pads', 'glass'], [94, 94, 'Pads', 'airy'], [95, 95, 'Pads', 'sweep'],
  [96, 103, 'Pads', 'ambient'], [104, 107, 'Plucks', 'koto'], [108, 108, 'Mallets & Bells', 'kalimba'], [109, 109, 'Strings & Brass', 'reed wind'], [110, 110, 'Strings & Brass', 'solo string'], [111, 111, 'Strings & Brass', 'reed wind'], [112, 112, 'Mallets & Bells', 'tiny bell'], [113, 113, 'Percussion', 'agogo'],
  [114, 114, 'Mallets & Bells', 'steel pan'], [115, 115, 'Percussion', 'woodblock'], [116, 116, 'Toms', 'taiko'], [117, 117, 'Toms', 'mid'], [118, 118, 'Toms', 'synth'], [119, 119, 'FX', 'reverse crash'], [120, 127, 'FX', 'fx']];
const DRUMCATS = new Set(['Kicks', 'Snares', 'Claps', 'Rims & Snaps', 'Hats', 'Open Hats', 'Cymbals', 'Toms', 'Percussion']);
// the closest built-in sound in a category to some words
function soundIn(cat, words) {
  const exact = B.catIds(cat).find(id => B.norm(B.SOUNDS[id].name) == B.norm(words)); if (exact) return exact;
  return B.searchSounds(`${cat}: ${words}`, 30).find(id => B.SOUNDS[id].cat == cat) || B.catIds(cat)[0];
}
const pieceSound = pc => { const P = PIECES[pc]; return soundIn(P.cat, P.snd); };
const median = a => { const s = [...a].sort((x, y) => x - y); return s.length ? s[s.length >> 1] : 60; };
// the parts of a file: each track and channel with notes, with a guess at what it is
function partsOf(m) {
  const by = new Map();
  for (const n of m.notes) { const k = n.tr * 16 + n.ch; if (!by.has(k)) by.set(k, []); by.get(k).push(n); }
  const multi = {}; for (const k of by.keys()) { const tr = Math.floor(k / 16); multi[tr] = (multi[tr] || 0) + 1; }
  const stepT = stepTOf(m);
  return [...by.entries()].sort((a, b) => a[0] - b[0]).map(([k, ns], i) => {
    const tr = Math.floor(k / 16), ch = k % 16, drum = ch == 9, set = ns.some(n => n.set), prog = median(ns.map(n => n.prog));
    const nm = (m.names[tr] || '').trim(), inst = (m.insts[tr] || '').trim(), keys = ns.map(n => n.key);
    let label = nm && !/^(track|untitled|midi|seq)\s*\d*$/i.test(nm) ? nm : inst || (drum ? 'Drums' : set ? GM[prog] : 'Track ' + (tr + 1));
    if (multi[tr] > 1 && nm) label = drum ? 'Drums' : set ? GM[prog] : `${nm} (ch ${ch + 1})`;
    // how many notes sound at once, on average (chords or a single line)
    let poly = 0; const on = ns.map(n => [n.t0, n.t1]), K = Math.min(on.length, 400);
    for (let i = 0; i < K; i++) { const a = on[Math.floor(i * on.length / K)][0]; let c = 0; for (const [x, y] of on) if (x <= a && y > a) c++; poly += c; }
    poly /= K || 1;
    const avgLen = ns.reduce((s, n) => s + (n.t1 - n.t0), 0) / ns.length / stepT;
    return {i, tr, ch, notes:ns, drum, set, prog, label:label.slice(0, 40), inst:drum ? 'Drum kit' : set ? GM[prog] : 'No instrument set', lo:keys.reduce((a, k) => Math.min(a, k), 127), hi:keys.reduce((a, k) => Math.max(a, k), 0), poly, avgLen, med:median(keys)};
  });
}
// a first choice for each part: a drum kit to split, one drum sound, or a category (and the sound in it)
function guess(pt) {
  const words = `${pt.label} ${pt.drum ? '' : pt.inst}`;
  if (pt.drum) { const h = HINTS.find(([re]) => re.test(pt.label)); return h && h[1].startsWith('p:') && new Set(pt.notes.map(n => pieceOf(n.key)[0])).size == 1 ? h[1] : 'kit'; }
  const h = HINTS.find(([re]) => re.test(pt.label)) || (pt.set ? null : HINTS.find(([re]) => re.test(words)));
  if (h) { if (h[1] == 'drums') return pt.notes.every(n => GMDRUM[n.key]) ? 'kit' : 'p:perc'; return h[1].startsWith('p:') ? h[1] : 'c:' + h[1]; }
  if (pt.set) { const g = GMMAP.find(([a, b]) => pt.prog >= a && pt.prog <= b); if (g) return 'c:' + g[2]; }
  if (pt.med < 48 && pt.poly < 1.3) return 'c:Bass';
  if (pt.poly >= 1.6) return 'c:Keys';
  return pt.avgLen < 1.5 ? 'c:Plucks' : 'c:Leads';
}
// the sound a category choice turns into for a part
function soundFor(pt, cat) {
  if (pt.set) { const g = GMMAP.find(([a, b, c]) => pt.prog >= a && pt.prog <= b && c == cat); if (g) return soundIn(cat, g[3]); }
  const W = {Keys:pt.poly >= 1.6 ? 'tine piano' : 'bright piano', Bass:pt.avgLen >= 3 ? 'finger' : 'pluck bass', '808s':'classic 808', Leads:'saw lead', Plucks:'synth pluck', Pads:'warm pad', 'Strings & Brass':'strings ensemble', Vox:'vox ah', 'Mallets & Bells':'marimba', FX:'impact'};
  return soundIn(cat, W[cat] || '');
}
const destLabel = (pt, d) => {
  if (d == 'kit') { const ps = [...new Set(pt.notes.map(n => pieceOf(n.key)[0]))]; return `${ps.length} drum channel${ps.length == 1 ? '' : 's'}: ${ps.slice(0, 5).map(p => PIECES[p].label).join(', ')}${ps.length > 5 ? '…' : ''}`; }
  if (d == 'kitmine') return 'your drum channels where they match, new ones for the rest';
  if (d.startsWith('p:')) return B.SOUNDS[pieceSound(d.slice(2))]?.name || '';
  if (d.startsWith('c:')) return B.SOUNDS[soundFor(pt, d.slice(2))]?.name || '';
  if (d.startsWith('ch:')) return 'its notes go onto this channel';
  return '';
};

/* ---------- turning the file into channels, notes and patterns ---------- */
const LENS = [16, 32, 64, 128, 256];
const fit = p => { while (p < 24) p += 12; while (p > 96) p -= 12; return p; };
const bendOf = n => Math.abs(n.b1 - n.b0) >= .5 ? Math.round((n.b1 - n.b0) * 2) / 2 : 0;
// a channel of the project playing a sound of this category (for "onto my drum channels")
const mineCh = (cat, not = []) => B.S.channels.find(c => !not.includes(c) && c.type != 'vocal' && c.type != 'sampler' && B.SOUNDS[c.type] && B.SOUNDS[c.type].cat == cat);
// ticks in a 16th: from the file's resolution, or for SMPTE time from its tempo (or the song's)
const stepTOf = m => m.ppq ? m.ppq / 4 : m.tps / ((m.tempo || B.S.bpm || 120) / 60 * 4);
const barsOf = m => Math.max(1, Math.ceil(m.lenT / stepTOf(m) / 16 - 1e-6));
const q8 = x => Math.round(x * 8) / 8;
// o: {mode:'project'|'channel', parts:[{use, dest}], tempo, key, quant (steps, 0 = off), group:'together'|'parts', len (0 = auto), place, trim, at:{s, t}, ch, replace}
B.midiImport = (m, parts, o = {}) => {
  const use = parts.filter(pt => pt.use); if (!use.length) return {err:'Pick at least one part to import'};
  const S = B.S, stepT = stepTOf(m);
  // positions in steps (16ths), shifted past empty bars at the start, rounded to the grid or to an eighth of a step
  let first = Infinity; for (const pt of use) for (const n of pt.notes) first = Math.min(first, n.t0 / stepT);
  const shift = o.trim && Number.isFinite(first) ? Math.floor(first / 16 + 1e-6) * 16 : 0, q = +o.quant || 0;
  const pos = n => {
    let s = n.t0 / stepT - shift, e = n.t1 / stepT - shift;
    if (q) { s = Math.round(s / q) * q; e = Math.max(s + q, Math.round(e / q) * q); } else { s = q8(s); e = Math.max(s + .125, q8(e)); }
    return [Math.max(0, s), e - Math.max(0, s)];
  };
  const vel = n => Math.max(.05, Math.round(n.vel / 127 * 100) / 100);
  const target = o.mode == 'channel' ? B.chan(o.ch) : null;
  if (o.mode == 'channel' && (!target || target.type == 'vocal')) return {err:'Pick an instrument channel in the piano roll first'};
  B.commit();
  // channels: new ones, or ones already in the project; each collects hits (drums) or notes (everything else)
  const made = [], chans = new Map(); // key -> {ch, hits:[{s, l, v, p}], drum, group, label}
  const chanFor = (key, mk, group, drum) => { let c = chans.get(key); if (!c) { const ch = mk(); chans.set(key, c = {ch, hits:[], drum, group}); } return c; };
  const newCh = (type, name) => { const c = B.mkCh(type); if (name) c.name = String(name).slice(0, 32); S.channels.push(c); made.push(c); return c; };
  const tDrum = target && B.isDrum(target), tCat = tDrum && B.SOUNDS[target.type] ? B.SOUNDS[target.type].cat : null;
  // drums onto one drum channel: just the drum that matches it (the kicks onto a kick), unless none does
  const tMatch = n => PIECES[pieceOf(n.key)[0]].cat == tCat, tPick = tDrum && use.some(pt => pt.drum && pt.notes.some(tMatch));
  for (const pt of use) {
    const d = pt.dest, gname = pt.label;
    for (const n of pt.notes) {
      const [s, l] = pos(n);
      if (target) {
        const c = chanFor('t', () => target, 'x', false);
        if (!tDrum) c.hits.push({s, l, v:vel(n), p:fit(n.key + Math.round(n.b0)), b:bendOf(n)});
        else if (pt.drum) { if (tPick && !tMatch(n)) continue; const [pc, off = 0] = pieceOf(n.key); c.hits.push({s, l:Math.min(l, 2), v:vel(n), p:B.rootOf(target) + (PIECES[pc].pitched && tPick ? off : 0)}); }
        else c.hits.push({s, l:Math.min(l, 2), v:vel(n), p:B.rootOf(target) + (pt.lo != pt.hi ? B.clamp(n.key - pt.med, -12, 12) : 0)});
        continue;
      }
      if (d == 'kit' || d == 'kitmine') {
        const [pc, off = 0] = pieceOf(n.key), P = PIECES[pc];
        const c = chanFor('k:' + pc, () => (d == 'kitmine' && mineCh(P.cat, made)) || newCh(pieceSound(pc), P.label), 'Drums', true);
        c.pitched = c.pitched || P.pitched; c.hits.push({s, l:Math.min(l, 2), v:vel(n), p:B.rootOf(c.ch) + (P.pitched ? off : 0)});
      } else if (d.startsWith('p:')) {
        // one drum sound for the whole part; pitched drums (toms, congas…) keep the part's melody around their own pitch
        const pc = d.slice(2), P = PIECES[pc], c = chanFor('p:' + pt.i, () => newCh(pieceSound(pc), pt.label || P.label), gname, true);
        if (c.mid == null) { c.mid = pt.med; c.pitched = !!P.pitched && pt.lo != pt.hi; }
        c.hits.push({s, l:Math.min(l, 2), v:vel(n), p:B.rootOf(c.ch) + (c.pitched ? B.clamp(n.key - c.mid, -12, 12) : 0)});
      } else if (d.startsWith('ch:')) {
        const ex = B.chan(d.slice(3)); if (!ex) continue;
        const dr = B.isDrum(ex), c = chanFor('x:' + ex.id, () => ex, gname, dr);
        c.hits.push(dr ? {s, l:Math.min(l, 2), v:vel(n), p:B.rootOf(ex)} : {s, l, v:vel(n), p:fit(n.key + Math.round(n.b0)), b:bendOf(n)});
      } else {
        const cat = d.slice(2), dr = DRUMCATS.has(cat), c = chanFor('c:' + pt.i, () => newCh(soundFor(pt, cat), pt.label), gname, dr);
        // a drum sound plays the part around its own pitch (a melody on congas); anything else plays the notes as written
        if (dr) { if (c.mid == null) { c.mid = pt.med; c.pitched = pt.lo != pt.hi; } c.hits.push({s, l:Math.min(l, 2), v:vel(n), p:B.rootOf(c.ch) + (c.pitched ? B.clamp(n.key - c.mid, -12, 12) : 0)}); }
        else c.hits.push({s, l, v:vel(n), p:fit(n.key + Math.round(n.b0)), b:bendOf(n)});
      }
    }
  }
  // drum channels whose hits all sit on the 16th grid become steps in the channel rack; the rest stay notes (rolls, flams, swing)
  for (const c of chans.values()) {
    c.steps = c.drum && !c.pitched && c.hits.every(h => Math.abs(h.s - Math.round(h.s)) < .13) && new Set(c.hits.map(h => Math.round(h.s))).size == c.hits.length;
    if (c.steps) c.hits.forEach(h => { h.s = Math.round(h.s); });
    c.hits.sort((a, b) => a.s - b.s || a.p - b.p);
  }
  // how long it is: notes that ring on up to a beat past a bar line don't make the pattern a bar longer
  let total = 1; for (const c of chans.values()) for (const h of c.hits) total = Math.max(total, c.steps ? h.s + 1 : Math.max(h.s + .125, h.s + h.l - 4));
  const fill = (p, c, hits) => {
    const cell = B.cell(p, c.ch.id);
    for (const h of hits) {
      if (c.steps) { if (h.s < p.len) cell.steps[h.s] = Math.max(+cell.steps[h.s] || 0, h.v >= .97 ? 1 : h.v); }
      else { const n = {p:h.p, s:h.s, l:Math.max(.125, Math.min(h.l, p.len - h.s)), v:h.v}; if (h.b) n.b = B.clamp(h.b, -12, 12); if (h.s < p.len) cell.notes.push(n); }
    }
  };
  const out = {channels:made.length, notes:[...chans.values()].reduce((a, c) => a + c.hits.length, 0), patterns:0, placed:false};
  // into the piano roll's channel: the current pattern, made long enough (up to 16 bars)
  if (target) {
    const p = B.curPat(), c = chans.get('t'), need = LENS.find(L => L >= total) || 256;
    if (p.len < need) { p.len = need; Object.keys(p.data).forEach(id => B.cell(p, id)); out.grew = need; }
    const cell = B.cell(p, target.id);
    if (o.replace) { cell.notes = []; cell.steps = cell.steps.map(() => 0); }
    if (c) { c.steps = false; fill(p, c, c.hits); }
    out.cut = total > p.len; out.pattern = p.name; out.patterns = 0;
    finishUp(m, o, out); return out;
  }
  // patterns: the whole file in one, or in sections of the same length (repeats share one pattern), per part or all together
  const L = +o.len || (total <= 256 ? LENS.find(x => x >= total) : 64), nSec = Math.ceil(total / L);
  const groups = o.group == 'parts' ? [...new Set([...chans.values()].map(c => c.group))].map(g => [g, [...chans.values()].filter(c => c.group == g)]) : [[null, [...chans.values()]]];
  const base = (o.name || 'MIDI').replace(/\.[^.]+$/, '').replace(/[_]+/g, ' ').trim().slice(0, 30) || 'MIDI';
  const arr = []; // [group index, section, pattern]
  groups.forEach(([g, cs], gi) => {
    const seen = new Map(); let letter = 0;
    for (let j = 0; j < nSec; j++) {
      const a = j * L, b = a + L, part = cs.map(c => {
        // a note that reaches past the section's end carries on at the start of the next one
        const hs = [];
        for (const h of c.hits) {
          if (h.s >= a && h.s < b) hs.push({...h, s:h.s - a, l:Math.min(h.l, b - h.s)});
          else if (!c.drum && h.s < a && h.s + h.l > a + .25) hs.push({...h, s:0, l:Math.min(h.s + h.l, b) - a, b:0});
        }
        return [c, hs];
      }).filter(([, hs]) => hs.length);
      if (!part.length) continue;
      const sig = JSON.stringify(part.map(([c, hs]) => [c.ch.id, hs.map(h => [h.s, h.l, h.p, h.v, h.b || 0])]));
      let p = seen.get(sig);
      if (!p) {
        const nm = g ? `${base} · ${g}` : base, many = nSec > 1;
        p = B.mkPat((many ? `${nm} ${String.fromCharCode(65 + (letter++ % 26))}${letter > 26 ? Math.ceil(letter / 26) : ''}` : nm).slice(0, 40), L);
        if (g && part[0]) p.color = part[0][0].ch.color;
        part.forEach(([c, hs]) => fill(p, c, hs));
        S.patterns.push(p); seen.set(sig, p); out.patterns++;
      }
      arr.push([gi, j, p]);
    }
  });
  if (!arr.length) { S.channels = S.channels.filter(c => !made.includes(c)); return {err:'Nothing in those parts to import'}; }
  S.cur = arr[0][2].id;
  // the playlist: one row per group, after the song (or where the file was dropped); a row named for the part if one is free, else an empty row, else a new one
  if (o.place && arr.length) {
    const ok = S.clips.filter(k => B.clipOk(k)), end = ok.reduce((e, k) => Math.max(e, k.s + B.clipLen(k)), 0);
    const start = o.at ? o.at.s : Math.ceil(end / 16) * 16, used = t => ok.some(k => k.t == t), plain = t => /^Track \d+$/.test(S.tracks[t].name);
    const freeFrom = t => ok.every(k => k.t != t || k.s + B.clipLen(k) <= start), rows = [];
    groups.forEach(([g], gi) => {
      const nm = (g || base).slice(0, 24);
      let t = o.at ? o.at.t + gi : S.tracks.findIndex((tk, i) => !rows.includes(i) && B.norm(tk.name) == B.norm(nm) && freeFrom(i));
      if (t < 0) t = S.tracks.findIndex((tk, i) => !rows.includes(i) && !used(i) && plain(i));
      if (t < 0) t = S.tracks.length;
      while (t >= S.tracks.length) S.tracks.push({name:'Track ' + (S.tracks.length + 1), mute:false});
      if (plain(t) && !used(t)) S.tracks[t].name = nm;
      rows.push(t);
    });
    for (const [gi, j, p] of arr) S.clips.push({t:rows[gi], s:start + j * L, p:p.id});
    const last = start + nSec * L; if (Math.ceil(last / 16) + 2 > S.bars) S.bars = Math.ceil(last / 16) + 2;
    S.mode = 'song'; S.start = Math.floor(start / 16); out.placed = true; out.at = start / 16 + 1;
  }
  out.len = L; out.sections = nSec; out.bars = Math.ceil(total / 16);
  if (made.length) S.sel = made[0].id;
  finishUp(m, o, out);
  return out;
};
function finishUp(m, o, out) {
  const S = B.S;
  if (o.tempo && m.tempo) { S.bpm = B.clamp(Math.round(m.tempo * 10) / 10, 40, 240); out.bpm = S.bpm; }
  if (o.key && m.key) { const k = keyOf(m.key); S.key = k.pc; S.scale = k.minor ? 'minor' : 'major'; out.key = k.name; }
  B.audio.stop(); B.reload(); B.save();
  B.audio.ensure(); B.audio.sync();
}
// a key signature as a pitch class (C = 0) and a name
function keyOf(k) {
  const maj = ((k.sf * 7) % 12 + 12) % 12, pc = k.mi ? (maj + 9) % 12 : maj;
  return {pc, minor:!!k.mi, name:`${B.NN[pc]} ${k.mi ? 'minor' : 'major'}`};
}

B._midi = {GMMAP, PIECES, soundIn, partsOf, guess};

// what a part sounds like with what it would become: its first four bars, as [{type, notes:[{t, p, d, v, b}]}] for B.audio.previewPart
function voicesOf(pt, m) {
  const stepT = stepTOf(m), sec = 60 / (m.tempo || B.S.bpm || 120) / 4, d = pt.dest;
  const first = Math.floor(pt.notes.reduce((a, n) => Math.min(a, n.t0), Infinity) / stepT / 16) * 16, until = first + 64, V = new Map();
  const rootT = type => B.SOUNDS[type] ? B.SOUNDS[type].root ?? 60 : 60, rel = n => pt.lo != pt.hi ? B.clamp(n.key - pt.med, -12, 12) : 0;
  const add = (type, n, p, b = 0) => {
    if (!type || !B.SOUNDS[type]) return; const s0 = n.t0 / stepT; if (s0 >= until) return;
    let v = V.get(type); if (!v) V.set(type, v = {type, notes:[]}); if (v.notes.length > 400) return;
    v.notes.push({t:(s0 - first) * sec, p, d:B.clamp((n.t1 - n.t0) / stepT * sec, .05, 4), v:Math.max(.05, n.vel / 127), b});
  };
  for (const n of pt.notes) {
    if (d == 'kit' || d == 'kitmine') { const [pc, off = 0] = pieceOf(n.key), P = PIECES[pc], ex = d == 'kitmine' && mineCh(P.cat), type = ex ? ex.type : pieceSound(pc); add(type, n, rootT(type) + (P.pitched ? off : 0)); }
    else if (d.startsWith('p:')) { const P = PIECES[d.slice(2)], type = pieceSound(d.slice(2)); add(type, n, rootT(type) + (P.pitched ? rel(n) : 0)); }
    else if (d.startsWith('c:')) { const cat = d.slice(2), type = soundFor(pt, cat); add(type, n, DRUMCATS.has(cat) ? rootT(type) + rel(n) : fit(n.key + Math.round(n.b0)), DRUMCATS.has(cat) ? 0 : bendOf(n)); }
    else if (d.startsWith('ch:')) { const ex = B.chan(d.slice(3)); if (ex && B.SOUNDS[ex.type]) add(ex.type, n, B.isDrum(ex) ? B.rootOf(ex) : fit(n.key + Math.round(n.b0)), B.isDrum(ex) ? 0 : bendOf(n)); }
    else if (d == 'roll') { const ex = B.chan(st.ch); if (ex && B.SOUNDS[ex.type]) add(ex.type, n, B.isDrum(ex) ? B.rootOf(ex) : fit(n.key + Math.round(n.b0)), B.isDrum(ex) ? 0 : bendOf(n)); }
  }
  return {voices:[...V.values()], first, secs:64 * sec, sec};
}

/* ---------- the import window ---------- */
const ov = $('#midiOv'), st = {m:null, parts:[], mode:'project', file:'', at:null, ch:null};
const TCOL = ['#7fd8ff', '#ffb547', '#b79bff', '#5fe3a1', '#ff8f7e', '#eadf6a', '#6fa4ff', '#ff86cf'];
const nn = k => B.noteName(k);
B.openMidi = async (file, opt = {}) => {
  let m;
  try { m = B.midiParse(await file.arrayBuffer()); }
  catch (e) { B.toast(`${file.name} couldn't be read as MIDI: ${e && e.message || e}`); return; }
  if (!m.notes.length) { B.toast(`${file.name} has no notes in it`); return; }
  st.m = m; st.file = file.name; st.at = opt.at || null; st.mode = opt.mode == 'channel' ? 'channel' : 'project';
  st.ch = st.mode == 'channel' ? (opt.ch || B.selCh()?.id) : null;
  if (st.mode == 'channel' && (!B.chan(st.ch) || B.chan(st.ch).type == 'vocal')) st.mode = 'project';
  st.parts = partsOf(m).map(pt => ({...pt, use:true, dest:guess(pt)}));
  // into one channel: the drum parts for a drum channel, the rest for anything else (when the file has both)
  if (st.mode == 'channel') { const dr = B.isDrum(B.chan(st.ch)), want = st.parts.filter(pt => pt.drum == dr); if (want.length && want.length < st.parts.length) st.parts.forEach(pt => { pt.use = pt.drum == dr; }); }
  stopPlay(); render(); ov.classList.add('on'); requestAnimationFrame(lanes);
  setTimeout(() => $('#midiGo').focus({preventScroll:true}), 30);
};
function optsHTML() {
  const m = st.m, long = barsOf(m) > 16;
  const sel = (id, opts, v) => `<select id="${id}">${opts.map(([x, l]) => `<option value="${x}"${String(x) == String(v) ? ' selected' : ''}>${l}</option>`).join('')}</select>`;
  const Q = [[0, 'Off: keep the feel'], [.5, '1/32 notes'], [1, '1/16 notes'], [2, '1/8 notes'], [4, '1/4 notes']];
  if (st.mode == 'channel') {
    const ch = B.chan(st.ch);
    return `<label data-h="Snap the notes to the grid, or keep them exactly where the file has them">Quantize ${sel('mdQ', Q, 0)}</label>
      <label class="vck"><input type="checkbox" id="mdRep" checked> Replace ${B.esc(ch ? ch.name : 'the channel')}'s notes in ${B.esc(B.curPat().name)}</label>
      <label class="vck"><input type="checkbox" id="mdTrim" checked> Skip empty bars at the start</label>
      ${m.tempo ? `<label class="vck"><input type="checkbox" id="mdTempo"> Use its tempo (${+m.tempo.toFixed(1)} BPM)</label>` : ''}`;
  }
  return `${m.tempo ? `<label class="vck" data-h="Set the song's tempo to the file's${m.tempoN > 1 ? ' (the file changes tempo; Beatbench uses the first one)' : ''}"><input type="checkbox" id="mdTempo" checked> Use its tempo (${+m.tempo.toFixed(1)} BPM${m.tempoN > 1 ? ', the first of ' + m.tempoN : ''})</label>` : ''}
    ${m.key ? `<label class="vck" data-h="Highlight the file's key in the piano roll, and tune vocals to it"><input type="checkbox" id="mdKey" checked> Use its key (${keyOf(m.key).name})</label>` : ''}
    <label data-h="Snap the notes to the grid, or keep them exactly where the file has them">Quantize ${sel('mdQ', Q, 0)}</label>
    <label data-h="All the parts in the same pattern (like one loop), or a pattern for each part, to arrange them on their own rows">Patterns ${sel('mdGroup', [['together', 'Every part in one'], ['parts', 'One for each part']], long ? 'parts' : 'together')}</label>
    <label data-h="How long each pattern is. Longer files are cut into sections of this length, and sections that repeat share one pattern.">Length ${sel('mdLen', [[0, 'Auto'], [16, '1 bar'], [32, '2 bars'], [64, '4 bars'], [128, '8 bars'], [256, '16 bars']], 0)}</label>
    <label class="vck" data-h="Place the patterns in the playlist${st.at ? ' where you dropped the file' : ', after the song'}, in order, so the file plays back as it was"><input type="checkbox" id="mdPlace"${long || st.at ? ' checked' : ''}> Arrange it in the playlist${st.at ? ` at bar ${Math.floor(st.at.s / 16) + 1}` : ''}</label>
    <label class="vck" data-h="Files often start with an empty bar or two. Skipping them starts the pattern on the first note's bar."><input type="checkbox" id="mdTrim" checked> Skip empty bars at the start</label>`;
}
function destOpts(pt) {
  const cats = B.CATS.map(c => c.name), mineCh = B.S.channels.filter(c => c.type != 'vocal');
  const o = [];
  if (pt.drum || pt.notes.every(n => GMDRUM[n.key])) o.push(['kit', 'Drum kit, split into kick, snare, hats…'], ['kitmine', 'Drum kit, onto my drum channels']);
  if (pt.drum) o.push(...Object.entries(PIECES).map(([k, P]) => ['p:' + k, 'One drum: ' + P.label]));
  o.push(...cats.map(c => ['c:' + c, (DRUMCATS.has(c) ? 'Sound: ' : 'Instrument: ') + c]));
  if (mineCh.length) o.push(...mineCh.map(c => ['ch:' + c.id, 'Into my channel: ' + c.name]));
  if (pt.dest && !o.some(x => x[0] == pt.dest)) o.unshift([pt.dest, pt.dest.startsWith('p:') ? 'One drum: ' + PIECES[pt.dest.slice(2)].label : pt.dest]);
  return o.map(([v, l]) => `<option value="${B.esc(v)}"${v == pt.dest ? ' selected' : ''}>${B.esc(l)}</option>`).join('');
}
function render() {
  const m = st.m, ch = B.chan(st.ch), bars = barsOf(m);
  $('#midiT').textContent = st.mode == 'channel' ? `Import MIDI notes into ${ch ? ch.name : 'this channel'}` : 'Import MIDI';
  $('#midiFileN').textContent = st.file;
  const facts = [`${st.parts.length} part${st.parts.length == 1 ? '' : 's'}`, `${bars} bar${bars == 1 ? '' : 's'}`, m.tempo ? `${+m.tempo.toFixed(1)} BPM` : null,
    m.sig ? `${m.sig.n}/${m.sig.d}` : null, m.key ? keyOf(m.key).name : null, `${m.notes.length.toLocaleString('en-US')} notes`].filter(Boolean);
  $('#midiSum').textContent = facts.join(' · ') + (m.sig && (m.sig.n != 4 || m.sig.d != 4) ? ` · bars here are 4/4, so the patterns count 16 steps a bar` : '');
  $('#midiParts').classList.toggle('ch', st.mode == 'channel');
  $('#midiParts').innerHTML = st.parts.map((pt, i) => `<div class="mdp${pt.use ? '' : ' off'}" data-pi="${i}" style="--c:${TCOL[i % TCOL.length]}">
    <input type="checkbox" class="mdon" ${pt.use ? 'checked' : ''} aria-label="Import ${B.esc(pt.label)}">
    <button class="tb mdplay" data-play aria-label="Listen to ${B.esc(pt.label)}" data-h="Hear the first four bars of this part with the sound it would get"><svg viewBox="0 0 16 16" aria-hidden="true"><path class="pl" d="M5 3.5v9l7.5-4.5z"/><path class="sq" d="M4.5 4h7v8h-7z"/></svg></button>
    <div class="mdn"><b>${B.esc(pt.label)}</b><small>${B.esc(pt.inst)} · ch ${pt.ch + 1} · ${pt.notes.length} note${pt.notes.length == 1 ? '' : 's'}${pt.drum ? '' : ` · ${nn(pt.lo)}–${nn(pt.hi)}`}</small></div>
    <canvas class="mdl" aria-label="The notes of ${B.esc(pt.label)}"></canvas>
    ${st.mode == 'channel' ? '' : `<div class="mdd"><select data-pd aria-label="What ${B.esc(pt.label)} becomes">${destOpts(pt)}</select><small class="mds">${B.esc(destLabel(pt, pt.dest))}</small></div>`}
  </div>`).join('');
  $('#midiOpts').innerHTML = optsHTML();
  lanes(); what();
}
// a small picture of each part's notes over the whole file (after Frostwave's track lanes), with the preview's playhead
function lanes() { $$('#midiParts .mdp').forEach(row => drawLane(row)); }
function drawLane(row, head = null) {
  const m = st.m, D = Math.max(1, m.lenT), dpr = window.devicePixelRatio || 1;
  {
    const pt = st.parts[+row.dataset.pi], cv = row.querySelector('.mdl'), r = cv.getBoundingClientRect(); if (!r.width) return;
    if (cv.width != Math.round(r.width * dpr) || cv.height != Math.round(r.height * dpr)) { cv.width = Math.round(r.width * dpr); cv.height = Math.round(r.height * dpr); }
    const g = cv.getContext('2d'); g.setTransform(dpr, 0, 0, dpr, 0, 0);
    const W = r.width, H = r.height, col = getComputedStyle(row).getPropertyValue('--c').trim() || '#7fd8ff';
    g.fillStyle = '#14171c'; g.fillRect(0, 0, W, H);
    { g.fillStyle = '#20252e'; const bar = stepTOf(m) * 16, step = Math.max(1, Math.ceil(D / bar / 32)); for (let t = 0; t < D; t += bar * step) g.fillRect(Math.round(t / D * W), 0, 1, H); }
    g.fillStyle = col;
    const span = Math.max(1, pt.hi - pt.lo), nh = pt.drum ? 2 : B.clamp((H - 4) / (span + 1), 1.5, 4);
    for (const n of pt.notes) { const x = n.t0 / D * W, w = pt.drum ? 1.5 : Math.max(1.5, (n.t1 - n.t0) / D * W), y = 2 + (1 - (n.key - pt.lo) / span) * (H - 4 - nh); g.fillRect(x, y, w, nh); }
    if (head != null) { g.fillStyle = '#fff'; g.fillRect(Math.round(head / D * W), 0, 1.5, H); }
  }
}
// listening to a part: one at a time; the button shows it, and the lane shows where it is
let play = null;
function stopPlay() { if (!play) return; cancelAnimationFrame(play.raf); B.audio.stopPart(); const row = $(`#midiParts [data-pi="${play.i}"]`); if (row) { row.querySelector('[data-play]').classList.remove('on'); drawLane(row); } play = null; }
function startPlay(i) {
  const was = play && play.i; stopPlay(); if (was === i) return;
  const pt = st.parts[i], v = voicesOf(st.mode == 'channel' ? {...pt, dest:'roll'} : pt, st.m);
  if (!v.voices.length) { B.toast(st.mode == 'channel' || pt.dest.startsWith('ch:') ? "That channel plays a sample, which can't be heard here: import it and play the pattern" : 'Nothing to hear in this part'); return; }
  B.audio.previewPart(v.voices); const row = $(`#midiParts [data-pi="${i}"]`), stepT = stepTOf(st.m);
  row.querySelector('[data-play]').classList.add('on');
  const start = performance.now() + 60;
  play = {i, raf:0};
  const tick = () => {
    const el = (performance.now() - start) / 1000; if (!play || play.i !== i) return;
    if (el > v.secs + .3) { stopPlay(); return; }
    drawLane(row, Math.max(0, el / v.sec + v.first) * stepT); play.raf = requestAnimationFrame(tick);
  };
  play.raf = requestAnimationFrame(tick);
}
// what pressing Import will do, said plainly
function what() {
  const use = st.parts.filter(p => p.use), el = $('#midiWhat');
  $('#midiGo').disabled = !use.length;
  if (!use.length) { el.textContent = 'Pick at least one part'; return; }
  if (st.mode == 'channel') {
    const ch = B.chan(st.ch), cat = ch && B.isDrum(ch) && B.SOUNDS[ch.type] ? B.SOUNDS[ch.type].cat : null;
    const match = n => PIECES[pieceOf(n.key)[0]].cat == cat, pick = !!cat && use.some(p => p.drum && p.notes.some(match));
    const k = use.reduce((a, p) => a + (pick && p.drum ? p.notes.filter(match).length : p.notes.length), 0);
    el.textContent = `${k} note${k == 1 ? '' : 's'} into ${ch ? ch.name : 'the channel'} in ${B.curPat().name}${pick ? ` (only the ${cat.toLowerCase()} from the drums)` : ''} · Ctrl+Z takes it back`; return;
  }
  // new channels: a part each, or a drum each for a split kit (none for drums that go onto your own channels, or parts onto your channels)
  const pcs = new Set(); let extra = 0;
  for (const p of use) {
    if (p.dest == 'kit' || p.dest == 'kitmine') p.notes.forEach(n => { const pc = pieceOf(n.key)[0]; if (p.dest == 'kit' || !mineCh(PIECES[pc].cat)) pcs.add(pc); });
    else if (!p.dest.startsWith('ch:')) extra++;
  }
  // patterns: the length the import will use, and how many sections that makes
  const stepT = stepTOf(st.m), trim = $('#mdTrim') && $('#mdTrim').checked; let first = Infinity, last = 1;
  for (const p of use) for (const n of p.notes) { const a = n.t0 / stepT, b = n.t1 / stepT; first = Math.min(first, a); last = Math.max(last, p.drum ? a + 1 : Math.max(a + .125, b - 4)); }
  const total = Math.max(1, last - (trim ? Math.floor(first / 16 + 1e-6) * 16 : 0)), L = +($('#mdLen') && $('#mdLen').value) || (total <= 256 ? LENS.find(x => x >= total) : 64);
  const nSec = Math.ceil(total / L - 1e-6), per = $('#mdGroup') && $('#mdGroup').value == 'parts', bars = `${L / 16} bar${L == 16 ? '' : 's'}`;
  const pats = nSec > 1 ? `${per ? 'patterns for each part' : 'patterns'} in ${nSec} sections of ${bars} (repeats share one)` : `${per ? 'a pattern for each part' : 'a pattern'} ${L / 16} bar${L == 16 ? '' : 's'} long`;
  const n = extra + pcs.size, place = $('#mdPlace') && $('#mdPlace').checked;
  el.textContent = `Adds ${n ? `${n} channel${n == 1 ? '' : 's'} and ` : ''}${pats}${place ? ', arranged in the playlist' : ''} · Ctrl+Z takes it back`;
}
ov.addEventListener('click', e => { const b = e.target.closest('[data-play]'); if (b) startPlay(+b.closest('[data-pi]').dataset.pi); });
new MutationObserver(() => { if (!ov.classList.contains('on')) stopPlay(); }).observe(ov, {attributes:true, attributeFilter:['class']});
ov.addEventListener('change', e => {
  const row = e.target.closest('[data-pi]'), pt = row && st.parts[+row.dataset.pi];
  if (e.target.classList.contains('mdon') && pt) { pt.use = e.target.checked; row.classList.toggle('off', !pt.use); }
  if (e.target.matches('[data-pd]') && pt) { pt.dest = e.target.value; row.querySelector('.mds').textContent = destLabel(pt, pt.dest); if (play && play.i == pt.i) { stopPlay(); startPlay(pt.i); } }
  what();
});
$('#midiGo').onclick = () => {
  const v = id => $(id) && $(id).value, c = id => !!($(id) && $(id).checked);
  const o = {mode:st.mode, ch:st.ch, name:st.file, at:st.at, tempo:c('#mdTempo'), key:c('#mdKey'), quant:+v('#mdQ') || 0, group:v('#mdGroup') || 'together', len:+v('#mdLen') || 0, place:c('#mdPlace'), trim:c('#mdTrim'), replace:c('#mdRep')};
  const r = B.midiImport(st.m, st.parts, o);
  if (r.err) { B.toast(r.err); return; }
  ov.classList.remove('on');
  if (st.mode == 'channel') {
    B.win.open('roll'); B.dirty('roll', 'rack', 'list');
    B.toast(`${r.notes} note${r.notes == 1 ? '' : 's'} into ${B.selCh()?.name || 'the channel'}${r.grew ? ` · ${r.pattern} is now ${r.grew / 16} bars long` : ''}${r.cut ? ' · the file is longer than 16 bars, so the rest was left out' : ''}${r.bpm ? ` · ${r.bpm} BPM` : ''}`);
    return;
  }
  if (r.placed) B.win.open('list'); else B.win.open('rack');
  B.dirtyAll();
  B.toast(`${st.file.replace(/\.[^.]+$/, '')}: ${r.patterns} pattern${r.patterns == 1 ? '' : 's'}${r.sections > 1 ? ` (${r.sections} sections of ${r.len / 16} bar${r.len == 16 ? '' : 's'})` : ''}, ${r.channels} new channel${r.channels == 1 ? '' : 's'}${r.placed ? `, arranged from bar ${r.at}` : ''}${r.bpm ? ` · ${r.bpm} BPM` : ''}${r.key ? ` · ${r.key}` : ''}`);
};
new ResizeObserver(() => { if (ov.classList.contains('on')) lanes(); }).observe($('#midiParts'));

/* ---------- ways in: the Project window, the channel rack, the piano roll, and files dropped anywhere ---------- */
const input = $('#midiFile'); let pend = {};
B.pickMidi = (opt = {}) => { pend = opt; input.click(); };
input.onchange = e => { const f = e.target.files[0]; e.target.value = ''; if (f) B.openMidi(f, pend); pend = {}; };
$('#pjMidi').onclick = () => { $('#projOv').classList.remove('on'); B.pickMidi(); };
$('#rackMidi').onclick = () => B.pickMidi();
for (const [el, opt] of [[$('#w-rack'), () => ({})], [$('#w-roll'), () => ({mode:'channel'})], [$('#w-list'), e => ({at:B.listPos ? B.listPos(e) : null})], [$('#browser'), () => ({})], [$('#w-smp'), () => ({mode:'channel', ch:B.smpCh && B.smpCh()?.id})]]) {
  el.addEventListener('dragover', e => { if (e.dataTransfer.types.includes('Files')) e.preventDefault(); }, true);
  el.addEventListener('drop', e => {
    const f = B.midiFiles(e.dataTransfer.files)[0]; if (!f) return;
    // audio dropped along with it still goes where audio goes
    if (!(B.audioFiles && B.audioFiles(e.dataTransfer.files).length)) { e.preventDefault(); e.stopPropagation(); }
    e.bbMidi = true; B.openMidi(f, opt(e));
  }, true);
}
// elsewhere on the page a drag is let through when it says it carries MIDI (most systems tell the type while dragging)
document.addEventListener('dragover', e => { const it = e.dataTransfer && [...e.dataTransfer.items]; if (it && it.some(i => i.kind == 'file' && /^audio\/(x-)?mid(i)?$/i.test(i.type))) { e.preventDefault(); e.dataTransfer.dropEffect = 'copy'; } }, true);
// anywhere else (the import window too: a new file takes the place of the one in it)
document.addEventListener('drop', e => { const f = e.dataTransfer && B.midiFiles(e.dataTransfer.files)[0]; if (!f) return; e.preventDefault(); if (!e.bbMidi) B.openMidi(f, ov.classList.contains('on') && st.mode == 'channel' ? {mode:'channel', ch:st.ch} : {}); });
})();
