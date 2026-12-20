/* Beatbench samples: sounds you bring in yourself, and what a sampler channel plays.
   The audio stays in this browser (IndexedDB 'beatbench-samples', as 16-bit sound); a project only names the samples its sampler
   channels use (by an id made from the sound itself, so the same file imported twice is stored once).
   My sounds (B.lib) is your own library of them, in folders, kept per browser next to the settings. */
(() => {
const B = BB;

/* ---------- storage ---------- */
const DB = (() => {
  let dbp = null;
  const open = () => dbp = dbp || new Promise((res, rej) => {
    try {
      const r = indexedDB.open('beatbench-samples', 1);
      r.onupgradeneeded = () => r.result.createObjectStore('samples');
      r.onsuccess = () => { const db = r.result; db.onversionchange = () => { try { db.close(); } catch (e) {} dbp = null; }; res(db); };
      r.onerror = () => { dbp = null; rej(r.error); };
    } catch (e) { dbp = null; rej(e); }
  });
  const run = async (mode, fn) => {
    const db = await open();
    return new Promise((res, rej) => { const t = db.transaction('samples', mode), q = fn(t.objectStore('samples')); t.oncomplete = () => res(q && q.result); t.onerror = () => rej(t.error); t.onabort = () => rej(t.error); });
  };
  return {put:(id, v) => run('readwrite', s => s.put(v, id)), get:id => run('readonly', s => s.get(id)), del:id => run('readwrite', s => s.delete(id)),
    keys:() => run('readonly', s => s.getAllKeys()), has:id => run('readonly', s => s.count(id)), close:async () => { const p = dbp; dbp = null; if (p) try { (await p).close(); } catch (e) {} }};
})();
// Settings, Erase everything: this database goes too
B.eraseSamples = () => new Promise(res => {
  DB.close().then(() => {
    try { const r = indexedDB.deleteDatabase('beatbench-samples'); r.onsuccess = r.onerror = r.onblocked = () => res(); } catch (e) { res(); }
    setTimeout(res, 1500);
  });
});

/* ---------- samples in memory ---------- */
// sid -> {name, sr, n, d:[Float32Array per channel], peak, view:{fwd, rev}} or {missing:true}
const SM = new Map(), LOADING = new Map();
const toF = i16 => { const f = new Float32Array(i16.length); for (let i = 0; i < f.length; i++) f[i] = i16[i] / 32768; return f; };
const toI = f => { const a = new Int16Array(f.length); for (let i = 0; i < f.length; i++) { const v = f[i] < -1 ? -1 : f[i] > 1 ? 1 : f[i]; a[i] = v < 0 ? Math.round(v * 32768) : Math.round(v * 32767); } return a; };
// the sample lives in an AudioBuffer, and its channels are read straight from it (one copy in memory, not two)
function entryOf(rec) {
  const n = Math.max(1, rec.ch[0].length), buf = new AudioBuffer({length:n, numberOfChannels:rec.ch.length, sampleRate:rec.sr}), d = [];
  let peak = 0;
  rec.ch.forEach((c, k) => {
    const out = buf.getChannelData(k), f = c instanceof Float32Array;
    for (let i = 0; i < c.length; i++) { const v = f ? c[i] : c[i] / 32768; out[i] = v; const a = v < 0 ? -v : v; if (a > peak) peak = a; }
    d.push(out);
  });
  return {name:rec.name || 'Sample', sr:rec.sr, n, d, peak, buf};
}
B.smpLoad = sid => {
  if (!sid) return Promise.resolve(null);
  const e = SM.get(sid); if (e) return Promise.resolve(e.missing ? null : e);
  if (LOADING.has(sid)) return LOADING.get(sid);
  const p = DB.get(sid).then(rec => {
    LOADING.delete(sid);
    if (!rec || !rec.ch) { SM.set(sid, {missing:true}); B.emit('smpReady', sid); return null; }
    const en = entryOf(rec); SM.set(sid, en); B.emit('smpReady', sid); return en;
  }).catch(() => { LOADING.delete(sid); SM.set(sid, {missing:true}); B.emit('smpReady', sid); return null; });
  LOADING.set(sid, p); return p;
};
// what is in memory now (starting to load it if it isn't)
const entry = sid => { const e = SM.get(sid); if (e) return e.missing ? null : e; if (sid) B.smpLoad(sid); return null; };
B.smpEntry = entry;
B.smpMissing = sid => !!(sid && SM.get(sid) && SM.get(sid).missing);
B.smpInfo = sid => { const e = entry(sid); return e ? {name:e.name, sr:e.sr, dur:e.n / e.sr, chs:e.d.length, n:e.n, peak:e.peak} : null; };
// an id from the sound itself: the same audio always gets the same id
function hashPCM(chs, sr) {
  let h1 = (2166136261 ^ sr) >>> 0, h2 = (0x9e3779b9 ^ chs[0].length) >>> 0;
  for (const c of chs) for (let i = 0; i < c.length; i++) { const v = c[i]; h1 = Math.imul(h1 ^ v, 16777619); h2 = Math.imul(h2 ^ (v + i), 2246822519); h2 = (h2 << 13) | (h2 >>> 19); }
  return 'sm' + (h1 >>> 0).toString(36) + (h2 >>> 0).toString(36);
}
// keep a sound: up to two channels (two that are the same are kept as one), as 16-bit sound; resolves to its id
B.smpStore = async (chs, sr, name) => {
  chs = chs.slice(0, 2);
  if (chs.length == 2) { const [l, r] = chs; let same = true; for (let i = 0; i < l.length; i += 3) if (Math.abs(l[i] - r[i]) > 2e-4) { same = false; break; } if (same) chs = [l]; }
  const ints = chs.map(toI), sid = hashPCM(ints, sr), nm = String(name || 'Sample').slice(0, 60);
  if (!SM.has(sid) || SM.get(sid).missing) SM.set(sid, entryOf({name:nm, sr, ch:ints}));
  let had = 0; try { had = await DB.has(sid); } catch (e) {}
  if (!had) { try { await DB.put(sid, {name:nm, sr, ch:ints}); } catch (e) { B.toast('This browser could not store the sound, so it will be gone after a reload.'); } }
  B.emit('smpReady', sid);
  return sid;
};

/* ---------- reading audio files ---------- */
const AUDIO_RE = /\.(wav|wave|mp3|m4a|mp4|aac|ogg|oga|opus|flac|webm|aif|aiff|caf)$/i;
B.isAudioFile = f => !!f && !/\.(mid|midi|kar|rmi|smf)$/i.test(f.name || '') && !/^audio\/(x-)?mid(i)?$/i.test(f.type || '') && (/^audio\//.test(f.type || '') || AUDIO_RE.test(f.name || ''));
B.audioFiles = list => [...(list || [])].filter(B.isAudioFile);
async function decode(file) {
  const sr = B.audio.rate ? B.audio.rate() : 48000, OAC = window.OfflineAudioContext || window.webkitOfflineAudioContext;
  const ac = new OAC(1, 1, sr), buf = await ac.decodeAudioData(await file.arrayBuffer());
  const chs = []; for (let c = 0; c < Math.min(2, buf.numberOfChannels); c++) chs.push(buf.getChannelData(c).slice());
  return {chs, sr:buf.sampleRate, dur:buf.duration};
}
const fileName = f => String(f.name || 'Sample').replace(/\.[^.]+$/, '').replace(/[_]+/g, ' ').replace(/\s+/g, ' ').trim().slice(0, 60) || 'Sample';
// files into My sounds (folder: a folder id, or null for the top). Returns [{sid, name, item, dur}]
B.importSamples = async (files, folder = null, o = {}) => {
  const list = B.audioFiles(files), out = [], bad = [], long = [];
  if (!list.length) { B.toast("Those aren't audio files. Try WAV, MP3, OGG, FLAC or M4A."); return out; }
  if (folder && !lib.folder(folder)) folder = null;
  const max = (+B.cfg('smpMax') || 600);
  if (list.length > 1) B.toast(`Importing ${list.length} sounds…`);
  for (const f of list) {
    try {
      const d = await decode(f);
      if (d.dur > max) { long.push(f.name); continue; }
      const name = fileName(f), sid = await B.smpStore(d.chs, d.sr, name);
      const item = o.lib === false ? null : lib.addItem(sid, name, folder, {dur:d.dur, chs:d.chs.length, quiet:true});
      out.push({sid, name, item, dur:d.dur});
    } catch (e) { bad.push(f.name); }
  }
  if (out.length && o.lib !== false) lib.changed();
  if (!o.quiet) {
    const where = folder ? lib.path(folder) : 'My sounds';
    const msg = out.length ? `${out.length == 1 ? out[0].name : out.length + ' sounds'} added to ${where}` : 'Nothing imported';
    B.toast(msg + (bad.length ? ` · couldn't read ${bad.length == 1 ? bad[0] : bad.length + ' files'}` : '') + (long.length ? ` · ${long.length == 1 ? long[0] : long.length + ' files'} longer than ${Math.round(max / 60)} min (see Settings, Samples)` : ''));
  }
  return out;
};

/* ---------- My sounds: your library, in folders ---------- */
const LK = 'beatbench.lib';
let L = {folders:[], items:[]}, saveT = 0, undoSnap = null;
const nat = new Intl.Collator(undefined, {numeric:true, sensitivity:'base'});
const lib = B.lib = {
  load() { try { const d = JSON.parse(localStorage.getItem(LK)); if (d && Array.isArray(d.folders) && Array.isArray(d.items)) L = d; } catch (e) {} lib.repair(); },
  repair() {
    const fids = new Set(L.folders.map(f => f.id));
    L.folders.forEach(f => { if (f.parent && !fids.has(f.parent)) f.parent = null; });
    // a folder inside itself (from a bad edit) comes back to the top
    L.folders.forEach(f => { const seen = new Set([f.id]); let p = f.parent; while (p) { if (seen.has(p)) { f.parent = null; break; } seen.add(p); p = lib.folder(p)?.parent; } });
    L.items = L.items.filter(i => i && i.id && i.sid); L.items.forEach(i => { if (i.folder && !fids.has(i.folder)) i.folder = null; });
  },
  save() { clearTimeout(saveT); saveT = setTimeout(() => { if (B.erasing) return; try { localStorage.setItem(LK, JSON.stringify(L)); } catch (e) { B.toast('My sounds could not be saved in this browser'); } }, 250); },
  changed() { lib.save(); B.emit('lib'); },
  data: () => L,
  folder: id => L.folders.find(f => f.id == id) || null,
  item: id => L.items.find(i => i.id == id) || null,
  bySid: sid => L.items.find(i => i.sid == sid) || null,
  folders: parent => L.folders.filter(f => (f.parent || null) == (parent || null)).sort((a, b) => nat.compare(a.name, b.name)),
  items: folder => L.items.filter(i => (i.folder || null) == (folder || null)).sort((a, b) => nat.compare(a.name, b.name)),
  // every sound in a folder and the folders inside it (null: the whole library), folders first, in order
  deep: folder => [...lib.items(folder), ...lib.folders(folder).flatMap(f => lib.deep(f.id))],
  count: folder => folder ? lib.deep(folder).length : L.items.length,
  depth(id) { let d = 0, f = lib.folder(id); while (f && f.parent) { d++; f = lib.folder(f.parent); } return d; },
  path(id) { const n = []; let f = lib.folder(id); while (f) { n.unshift(f.name); f = lib.folder(f.parent); } return n.join(' / ') || 'My sounds'; },
  // the folder tree in display order, each with its depth
  tree(parent = null, d = 0, out = []) { for (const f of lib.folders(parent)) { out.push({f, d}); lib.tree(f.id, d + 1, out); } return out; },
  within: (id, anc) => { let f = lib.folder(id); while (f) { if (f.id == anc) return true; f = lib.folder(f.parent); } return false; },
  uniq(name, parent, skip) { const base = String(name || 'New folder').trim().slice(0, 40) || 'New folder', has = n => L.folders.some(f => f.id != skip && (f.parent || null) == (parent || null) && f.name.toLowerCase() == n.toLowerCase()); let n = base, k = 2; while (has(n)) n = `${base} ${k++}`; return n; },
  snapshot() { undoSnap = JSON.stringify(L); },
  undo() { if (!undoSnap) return false; L = JSON.parse(undoSnap); undoSnap = null; lib.repair(); lib.changed(); return true; },
  newFolder(parent = null, name = 'New folder') { const f = {id:'f' + B.nid(), name:lib.uniq(name, parent), parent:parent || null}; L.folders.push(f); lib.open(parent, true); lib.changed(); return f; },
  renameFolder(id, name) { const f = lib.folder(id), n = String(name || '').trim().slice(0, 40); if (!f || !n || n == f.name) return false; f.name = lib.uniq(n, f.parent, f.id); lib.changed(); return true; },
  moveFolder(id, parent) {
    const f = lib.folder(id); parent = parent || null; if (!f || f.id == parent || (parent && lib.within(parent, id)) || (f.parent || null) == parent) return false;
    f.parent = parent; f.name = lib.uniq(f.name, parent, f.id); lib.open(parent, true); lib.changed(); return true;
  },
  deleteFolder(id) {
    const f = lib.folder(id); if (!f) return 0;
    lib.snapshot();
    const gone = new Set([id, ...L.folders.filter(x => lib.within(x.id, id)).map(x => x.id)]), items = L.items.filter(i => gone.has(i.folder));
    L.folders = L.folders.filter(x => !gone.has(x.id)); L.items = L.items.filter(i => !gone.has(i.folder));
    lib.changed(); tidyLater(items.map(i => i.sid)); return items.length;
  },
  addItem(sid, name, folder = null, o = {}) {
    let it = L.items.find(i => i.sid == sid && (i.folder || null) == (folder || null));
    if (!it) { it = {id:'i' + B.nid(), sid, name:String(name || 'Sample').slice(0, 60), folder:folder || null, dur:o.dur || 0, chs:o.chs || 1, at:Date.now()}; L.items.push(it); }
    lib.open(folder, true);
    if (!o.quiet) lib.changed();
    return it;
  },
  renameItem(id, name) { const it = lib.item(id), n = String(name || '').trim().slice(0, 60); if (!it || !n || n == it.name) return false; it.name = n; lib.changed(); return true; },
  moveItems(ids, folder) { folder = folder || null; let n = 0; for (const id of ids) { const it = lib.item(id); if (it && (it.folder || null) != folder) { it.folder = folder; n++; } } if (n) { lib.open(folder, true); lib.changed(); } return n; },
  copyItem(id, folder) { const it = lib.item(id); if (!it) return null; const c = {...it, id:'i' + B.nid(), folder:folder === undefined ? it.folder : folder, at:Date.now()}; if (c.folder == it.folder) c.name = it.name + ' copy'; L.items.push(c); lib.changed(); return c; },
  deleteItems(ids) { const set = new Set(ids), gone = L.items.filter(i => set.has(i.id)); if (!gone.length) return 0; lib.snapshot(); L.items = L.items.filter(i => !set.has(i.id)); lib.changed(); tidyLater(gone.map(i => i.sid)); return gone.length; },
  // which folders are open in the browser (the top is '', closed until you open it)
  isOpen: id => !!(B.L && B.L.lopen && B.L.lopen[id || '']),
  open(id, on) { if (!B.L) return; const o = B.L.lopen = B.L.lopen || {}; const k = id || ''; const v = on ?? !o[k]; if (v) o[k] = 1; else delete o[k]; if (v && id) { let f = lib.folder(id); while (f) { o[f.parent || ''] = 1; f = lib.folder(f.parent); } } B.saveL(); },
  search(q, limit = 100) {
    const words = String(q || '').toLowerCase().split(/[^a-z0-9]+/).filter(Boolean); if (!words.length) return [];
    const out = [];
    for (const it of L.items) {
      const name = it.name.toLowerCase(), path = it.folder ? lib.path(it.folder).toLowerCase() : '';
      let sc = 0; for (const w of words) { if (name.split(/[^a-z0-9]+/).some(t => t.startsWith(w))) sc += 3; else if (name.includes(w)) sc += 2; else if (path.includes(w)) sc += 1; else { sc = 0; break; } }
      if (sc) out.push([sc, it]);
    }
    return out.sort((a, b) => b[0] - a[0] || nat.compare(a[1].name, b[1].name)).slice(0, limit).map(r => r[1]);
  },
  // name, folder path or id of a sound in the library (for the assistant)
  find(q) { if (!q) return null; const s = String(q).trim(); return lib.item(s) || L.items.find(i => i.name.toLowerCase() == s.toLowerCase()) || lib.search(s, 1)[0] || null; }
};
// after a delete: once undo has had its chance, audio nothing uses any more is removed from storage
let tidyT = 0, tidyIds = new Set();
function tidyLater(sids) { sids.forEach(s => tidyIds.add(s)); clearTimeout(tidyT); tidyT = setTimeout(() => { const ids = [...tidyIds]; tidyIds.clear(); B.cleanSamples(ids).catch(() => {}); }, 12000); }

/* ---------- audio nothing uses ---------- */
const SID_RE = /"sid":"(sm[a-z0-9]+)"/g;
B.smpUsed = () => {
  const used = new Set(L.items.map(i => i.sid)), scan = s => { if (!s) return; let m; SID_RE.lastIndex = 0; while ((m = SID_RE.exec(s))) used.add(m[1]); };
  if (B.S) scan(B.snap());
  B.histText().forEach(scan);
  try { B.backups().forEach(b => scan(b.data)); } catch (e) {}
  return used;
};
B.cleanSamples = async only => {
  const used = B.smpUsed(); let removed = 0, bytes = 0;
  const keys = only ? only : await DB.keys();
  for (const id of keys) {
    if (used.has(id)) continue;
    try { const r = await DB.get(id); if (!r) continue; bytes += (r.ch || []).reduce((a, c) => a + c.length * 2, 0); await DB.del(id); SM.delete(id); dropPrep(id); removed++; } catch (e) {}
  }
  return {removed, bytes};
};
// how much My sounds keeps (for Settings, Storage)
B.libStats = () => ({items:L.items.length, folders:L.folders.length, bytes:L.items.reduce((a, i) => a + (i.dur || 0) * (i.chs || 1) * 2 * 48000, 0)});

/* ---------- moving samples between copies of Beatbench: project files, the offline copy, a backup of My sounds ---------- */
const b64 = i16 => { const u8 = new Uint8Array(i16.buffer, i16.byteOffset, i16.byteLength); let s = ''; for (let i = 0; i < u8.length; i += 0x8000) s += String.fromCharCode.apply(null, u8.subarray(i, i + 0x8000)); return btoa(s); };
const unb64 = s => { const bin = atob(s), u8 = new Uint8Array(bin.length); for (let i = 0; i < bin.length; i++) u8[i] = bin.charCodeAt(i); return new Int16Array(u8.buffer, 0, u8.length >> 1); };
B.smpPack = async sids => {
  const out = [];
  for (const id of new Set(sids)) {
    let rec = null; try { rec = await DB.get(id); } catch (e) {}
    if (!rec) { const e = SM.get(id); if (e && e.d) rec = {name:e.name, sr:e.sr, ch:e.d.map(toI)}; }
    if (rec) out.push({id, name:rec.name, sr:rec.sr, ch:rec.ch.map(c => b64(c instanceof Int16Array ? c : toI(c)))});
  }
  return out;
};
B.smpUnpack = async list => {
  let n = 0;
  for (const s of Array.isArray(list) ? list : []) {
    try {
      if (!s || !s.id || !Array.isArray(s.ch) || !s.ch.length) continue;
      const ch = s.ch.slice(0, 2).map(unb64), rec = {name:String(s.name || 'Sample').slice(0, 60), sr:+s.sr || 44100, ch};
      await DB.put(s.id, rec); SM.set(s.id, entryOf(rec)); dropPrep(s.id); n++; B.emit('smpReady', s.id);
    } catch (e) {}
  }
  return n;
};
// the samples this project's sampler channels play
B.projectSids = (S = B.S) => [...new Set((S.channels || []).filter(c => c.type == 'sampler' && c.smp && c.smp.sid).map(c => c.smp.sid))];
B.libBundle = async () => ({beatbenchSounds:1, made:new Date().toISOString(), folders:L.folders, items:L.items, samples:await B.smpPack(L.items.map(i => i.sid))});
// a backup of My sounds (or the library carried by the offline copy) joins what is here: folders by name, sounds not already in them
B.libMerge = async d => {
  if (!d || !Array.isArray(d.items)) return 0;
  await B.smpUnpack(d.samples);
  const fmap = {}, src = Array.isArray(d.folders) ? d.folders : [], byId = Object.fromEntries(src.map(f => [f.id, f]));
  const map = id => {
    if (!id || !byId[id]) return null; if (fmap[id] !== undefined) return fmap[id];
    const f = byId[id], parent = map(f.parent);
    const ex = L.folders.find(x => (x.parent || null) == parent && x.name.toLowerCase() == String(f.name).toLowerCase());
    const nf = ex || (() => { const x = {id:'f' + B.nid(), name:String(f.name || 'Folder').slice(0, 40), parent}; L.folders.push(x); return x; })();
    return fmap[id] = nf.id;
  };
  let n = 0;
  for (const it of d.items) {
    if (!it || !it.sid || !SM.has(it.sid) && !(await B.smpLoad(it.sid))) continue;
    const folder = map(it.folder);
    if (L.items.some(i => i.sid == it.sid && (i.folder || null) == folder)) continue;
    L.items.push({id:'i' + B.nid(), sid:it.sid, name:String(it.name || 'Sample').slice(0, 60), folder, dur:+it.dur || 0, chs:+it.chs || 1, at:+it.at || Date.now()}); n++;
  }
  lib.repair(); lib.changed();
  return n;
};
B.saveLibFile = async () => {
  if (!L.items.length) { B.toast('My sounds is empty: nothing to back up yet'); return; }
  B.toast('Packing My sounds…');
  try { const blob = new Blob([JSON.stringify(await B.libBundle())], {type:'application/json'}), r = await B.saveFile('Beatbench My sounds.json', blob); B.toast(r.ok ? `Saved Beatbench My sounds.json (${(blob.size / 1e6).toFixed(1)} MB)` : r.msg); }
  catch (e) { B.toast('Backing up My sounds failed: ' + (e && e.message || e)); }
};
B.loadLibFile = async file => {
  try { const d = JSON.parse(await file.text()); if (!d || !d.beatbenchSounds) { B.toast("That file isn't a backup of My sounds"); return; } const n = await B.libMerge(d); B.toast(n ? `${n} sound${n == 1 ? '' : 's'} added to My sounds` : 'Everything in that backup is already in My sounds'); }
  catch (e) { B.toast("That file couldn't be read as a backup of My sounds"); }
};

/* ---------- what a sampler channel plays ---------- */
// the sample as shown and played: forwards, or reversed (made once, kept)
function view(e, rev) {
  const k = rev ? 'vr' : 'vf'; if (e[k]) return e[k];
  let d = e.d, buf = e.buf;
  if (rev) { buf = new AudioBuffer({length:e.n, numberOfChannels:e.d.length, sampleRate:e.sr}); d = e.d.map((c, i) => { const o = buf.getChannelData(i); for (let j = 0, n = c.length; j < n; j++) o[j] = c[n - 1 - j]; return o; }); }
  const n = e.n, BL = 256, nb = Math.ceil(n / BL);
  const blk = d.map(c => { const mn = new Float32Array(nb), mx = new Float32Array(nb); for (let b = 0; b < nb; b++) { let lo = 1, hi = -1; for (let i = b * BL, j = Math.min(n, i + BL); i < j; i++) { const v = c[i]; if (v < lo) lo = v; if (v > hi) hi = v; } mn[b] = lo; mx[b] = hi; } return {mn, mx}; });
  return e[k] = {d, n, sr:e.sr, BL, blk, peak:e.peak, buf};
}
B.smpView = (sid, rev) => { const e = entry(sid); return e ? view(e, rev) : null; };
// the loudest point between two positions (fractions)
function peakIn(v, a, b) {
  const i0 = Math.max(0, Math.floor(a * v.n)), i1 = Math.min(v.n, Math.ceil(b * v.n)); let m = 0;
  for (let c = 0; c < v.d.length; c++) {
    const x = v.d[c], {mn, mx} = v.blk[c], BL = v.BL;
    let i = i0;
    while (i < i1) { if (i % BL == 0 && i + BL <= i1) { const bi = i / BL, q = Math.max(-mn[bi], mx[bi]); if (q > m) m = q; i += BL; } else { const q = x[i] < 0 ? -x[i] : x[i]; if (q > m) m = q; i++; } }
  }
  return m;
}
const PK = new Map();
B.smpPeak = (m, a = m.s, b = m.e) => {
  const k = `${m.sid}|${m.rev ? 1 : 0}|${a}|${b}`; if (PK.has(k)) return PK.get(k);
  const v = B.smpView(m.sid, m.rev); if (!v) return 0;
  const pk = peakIn(v, a, b); if (PK.size > 200) PK.clear(); PK.set(k, pk); return pk;
};
// how many beats a sample's part is fitted to at the song's tempo (0: not fitted). Auto picks the nearest 1, 2, 4, 8… beats
B.smpFitBeats = (m, regSec) => {
  const b = m.fit && +m.fit.beats; if (!b) return 0;
  if (b > 0) return b;
  const beats = regSec / (60 / (B.S.bpm || 120)); if (!(beats > 0)) return 0;
  return B.clamp(Math.pow(2, Math.round(Math.log2(beats))), .25, 64);
};

// prepared buffers: reversed, stretched to the tempo and with a smoothed loop, made when needed and kept for a while
const PREP = new Map(); // key -> {buf, at}
const STR = new Map();  // sid|rev|k -> stretched channels
const jobs = {busy:false, want:new Map()};
function dropPrep(sid) { for (const k of [...PREP.keys()]) if (k.startsWith(sid + '|')) PREP.delete(k); for (const k of [...STR.keys()]) if (k.startsWith(sid + '|')) STR.delete(k); }
function trimCache() { if (PREP.size > 24) { const old = [...PREP.entries()].sort((a, b) => a[1].at - b[1].at).slice(0, PREP.size - 24); old.forEach(([k]) => PREP.delete(k)); } if (STR.size > 8) [...STR.keys()].slice(0, STR.size - 8).forEach(k => STR.delete(k)); }
const kKey = k => k.toFixed(4);
function mkBuf(chs, sr) { const b = new AudioBuffer({length:Math.max(1, chs[0].length), numberOfChannels:chs.length, sampleRate:sr}); chs.forEach((c, i) => b.copyToChannel(c, i)); return b; }
// a smooth loop: the end of the loop fades into what comes just before its start, so jumping back joins up without a click
function xfade(chs, la, lb, xs) {
  const n = Math.min(xs, la, lb - la); if (n < 8) return chs;
  return chs.map(c => { const o = c.slice(); for (let i = 0; i < n; i++) { const w = (i + 1) / (n + 1), j = lb - n + i; o[j] = c[j] * Math.cos(w * Math.PI / 2) + c[la - n + i] * Math.sin(w * Math.PI / 2); } return o; });
}
// the buffer to play: null while a stretch is still being made (then fall back to what is ready)
function bufFor(m, e, k) {
  const sk = `${m.sid}|${m.rev ? 1 : 0}|${kKey(k)}`;
  let chs; const plain = Math.abs(k - 1) < 1e-4;
  if (plain) chs = view(e, m.rev).d;
  else { chs = STR.get(sk); if (!chs) { want(m.sid, m.rev, k); return null; } }
  const n = chs[0].length, lp = m.loop && m.xf > 0 && !(m.sl && m.sl.on), key = sk + (lp ? `|${m.la.toFixed(5)}|${m.lb.toFixed(5)}|${m.xf.toFixed(3)}` : '');
  if (plain && !lp) return view(e, m.rev).buf; // the sample itself, as it is
  const hit = PREP.get(key); if (hit) { hit.at = performance.now(); return hit.buf; }
  const out = lp ? xfade(chs, Math.round(m.la * n), Math.round(m.lb * n), Math.round(m.xf * k * e.sr)) : chs;
  const buf = mkBuf(out, e.sr); PREP.set(key, {buf, at:performance.now()}); trimCache();
  return buf;
}
function want(sid, rev, k) {
  jobs.want.set(`${sid}|${rev ? 1 : 0}`, k);
  if (!jobs.busy) runJobs();
}
B.smpBusy = sid => jobs.busy && jobs.cur && jobs.cur.startsWith(sid + '|') || [...jobs.want.keys()].some(k => k.startsWith(sid + '|'));
async function runJobs() {
  jobs.busy = true;
  try {
    while (jobs.want.size) {
      const [key, k] = jobs.want.entries().next().value; jobs.want.delete(key);
      const [sid, rv] = key.split('|'), e = entry(sid); if (!e) continue;
      const sk = `${key}|${kKey(k)}`; if (STR.has(sk)) continue;
      jobs.cur = sk; B.emit('smpBusy', sid);
      const chs = await B.wsola(view(e, rv == '1').d, k, e.sr);
      STR.set(sk, chs); trimCache();
      B.emit('smpReady', sid);
    }
  } catch (err) { console.warn('stretch failed', err); }
  jobs.busy = false; jobs.cur = null;
}
// time-stretch that keeps the pitch (WSOLA): overlapping slices of the sound are laid down at a new spacing, each one nudged to
// where it lines up best with the last, so the waveform stays continuous. k: new length / old length
B.wsola = async (chs, k, sr) => {
  const N = 1 << Math.round(Math.log2(sr * .046)), Hs = N >> 1, Ha = Hs / k, tol = N >> 2, n = chs[0].length, outN = Math.max(1, Math.round(n * k));
  const win = new Float32Array(N); for (let i = 0; i < N; i++) win[i] = .5 - .5 * Math.cos(2 * Math.PI * i / N);
  const mono = chs.length == 1 ? chs[0] : (() => { const m = new Float32Array(n); for (let i = 0; i < n; i++) m[i] = (chs[0][i] + chs[1][i]) * .5; return m; })();
  const out = chs.map(() => new Float32Array(outN + N)), norm = new Float32Array(outN + N);
  const at = (x, i) => i >= 0 && i < n ? x[i] : 0;
  // frame f covers output from (f - 1)·Hs; the first one starts half a slice early, so the very start (a kick on the one) is kept whole
  let prev = -Hs, t0 = performance.now();
  for (let f = 0; (f - 1) * Hs < outN; f++) {
    const nominal = Math.round(f * Ha) - Hs;
    let best = nominal;
    if (f > 0) {
      const tgt = prev + Hs; // where the last slice would naturally carry on
      let bs = -Infinity;
      for (let d = -tol; d <= tol; d += 2) { const p = nominal + d; let s = 0; for (let j = 0; j < N; j += 4) s += at(mono, tgt + j) * at(mono, p + j); if (s > bs) { bs = s; best = p; } }
      const c0 = best; bs = -Infinity;
      for (let d = -2; d <= 2; d++) { const p = c0 + d; let s = 0; for (let j = 0; j < N; j += 2) s += at(mono, tgt + j) * at(mono, p + j); if (s > bs) { bs = s; best = p; } }
    }
    const o0 = (f - 1) * Hs;
    for (let c = 0; c < chs.length; c++) { const x = chs[c], y = out[c]; for (let j = 0; j < N; j++) { const q = o0 + j; if (q >= 0 && q < y.length) y[q] += win[j] * at(x, best + j); } }
    for (let j = 0; j < N; j++) { const q = o0 + j; if (q >= 0 && q < norm.length) norm[q] += win[j]; }
    prev = best;
    if (performance.now() - t0 > 30) { await new Promise(r => setTimeout(r, 0)); t0 = performance.now(); }
  }
  // even out the overlapping windows
  return out.map(y => { const r = new Float32Array(outN); for (let i = 0; i < outN; i++) r[i] = y[i] / Math.max(.5, norm[i]); return r; });
};

const dbLin = d => Math.pow(10, d / 20);
const FLT = {lp:'lowpass', hp:'highpass', bp:'bandpass'};
// everything the audio engine needs to play one note of a sampler channel (null: no sample, or not loaded yet)
B.smpPlay = ch => {
  const m = ch.smp; if (!m || !m.sid) return null;
  const e = entry(m.sid); if (!e) return null;
  const dur0 = e.n / e.sr, reg0 = Math.max(1e-3, (m.e - m.s) * dur0), beats = B.smpFitBeats(m, reg0);
  let k = 1, rate0 = 1;
  // fitted by stretching: tune and fine tune change the pitch but not the length (the stretch makes up for the speed)
  if (beats) { const want = beats * 60 / (B.S.bpm || 120); if (m.fit.mode == 'resample') rate0 = reg0 / want; else k = B.clamp(want / reg0 * Math.pow(2, ((ch.tune || 0) + m.fine / 100) / 12), .25, 4); }
  let buf = bufFor(m, e, k);
  if (!buf) {
    // still stretching: a stretch made for another tempo, sped up or slowed down a little, or the sample itself resampled to fit
    const pre = `${m.sid}|${m.rev ? 1 : 0}|`, near = [...STR.keys()].filter(x => x.startsWith(pre)).map(x => +x.slice(pre.length)).sort((a, b) => Math.abs(a - k) - Math.abs(b - k))[0];
    if (near) { buf = bufFor(m, e, near); rate0 = near / k; k = near; }
    else { buf = bufFor(m, e, 1); rate0 = 1 / k; k = 1; }
    if (!buf) return null;
  }
  const D = buf.duration, sl = m.sl && m.sl.on ? [m.s, ...m.sl.pts, m.e] : null;
  let amp = dbLin(m.gain);
  if (m.norm) { const pk = B.smpPeak(m); if (pk > 1e-4) amp *= Math.min(30, .95 / pk); }
  return {buf, a:m.s * D, b:m.e * D, la:m.la * D, lb:m.lb * D, loop:!!m.loop && m.lb - m.la > .0005 && !sl, fi:m.fi * k, fo:m.fo * k, amp, root:m.root, fine:m.fine,
    env:m.env, cut:!!m.cut, rate0, k, flt:m.flt && FLT[m.flt.type] ? {type:FLT[m.flt.type], f:20 * Math.pow(1000, B.clamp(m.flt.cut, 0, 1)), q:m.flt.type == 'bp' ? .5 + m.flt.res * 14 : m.flt.res * 22} : null,
    slices:sl ? sl.slice(0, -1).map((x, i) => [x * D, sl[i + 1] * D]) : null};
};

/* ---------- tools for the sampler window ---------- */
// the nearest zero crossing to a position (within a few milliseconds), so cuts don't click
B.smpZero = (m, frac, ms = 3) => {
  const v = B.smpView(m.sid, m.rev); if (!v) return frac;
  const x = v.d[0], i0 = Math.round(frac * v.n), w = Math.round(v.sr * ms / 1000); if (i0 <= 0 || i0 >= v.n) return frac;
  for (let d = 0; d <= w; d++) for (const i of [i0 - d, i0 + d]) if (i > 0 && i < v.n && (x[i - 1] <= 0) != (x[i] <= 0)) return i / v.n;
  return frac;
};
// where the sound starts and stops (ignoring silence before and after)
B.smpBounds = (m, db = -50) => {
  const v = B.smpView(m.sid, m.rev); if (!v || !v.peak) return null;
  const th = v.peak * dbLin(db); let a = 0, b = v.n - 1;
  const loud = i => v.d.some(c => Math.abs(c[i]) > th);
  while (a < v.n && !loud(a)) a++;
  while (b > a && !loud(b)) b--;
  if (a >= b) return null;
  return {s:Math.max(0, (a - v.sr * .002) / v.n), e:Math.min(1, (b + v.sr * .015) / v.n)};
};
// the sample's note: the pitch it holds longest (YIN, as for vocals), to the nearest note and the cents it is off by
B.smpDetectRoot = async m => {
  const v = B.smpView(m.sid, m.rev); if (!v || !B.VDSP) return null;
  const i0 = Math.floor(m.s * v.n), i1 = Math.min(Math.ceil(m.e * v.n), i0 + Math.round(v.sr * 6)), x = new Float32Array(Math.max(0, i1 - i0));
  for (let c = 0; c < v.d.length; c++) for (let i = 0; i < x.length; i++) x[i] += v.d[c][i0 + i] / v.d.length;
  if (x.length < v.sr * .05) return null;
  const an = await B.VDSP.analyze(x, v.sr), pts = [];
  for (let f = 0; f < an.f0.length; f++) if (an.f0[f] > 0) pts.push([B.VDSP.midi(an.f0[f]), an.rms[f]]);
  if (pts.length < 4) return null;
  // the loudest-weighted median, so a pitch the sound settles on wins over a quick slide into it
  pts.sort((a, b) => a[0] - b[0]); const tot = pts.reduce((a, p) => a + p[1], 0); let acc = 0, med = pts[0][0];
  for (const p of pts) { acc += p[1]; if (acc >= tot / 2) { med = p[0]; break; } }
  const near = pts.filter(p => Math.abs(p[0] - med) < .5).reduce((a, p) => [a[0] + p[0] * p[1], a[1] + p[1]], [0, 0]), mid = near[1] ? near[0] / near[1] : med;
  const root = Math.round(mid);
  return {root, fine:Math.round((root - mid) * 100), conf:Math.min(1, pts.length / (an.f0.length || 1) * 1.5)};
};
// onsets: where a new hit starts (a jump in loudness in the upper half of the sound), for chopping loops
B.smpOnsets = (m, sens = .5) => {
  const v = B.smpView(m.sid, m.rev); if (!v) return [];
  const i0 = Math.floor(m.s * v.n), i1 = Math.ceil(m.e * v.n), hop = Math.max(32, Math.round(v.sr * .005)), nF = Math.floor((i1 - i0) / hop);
  if (nF < 8) return [];
  const en = new Float32Array(nF);
  for (let f = 0; f < nF; f++) { let s = 0; for (let c = 0; c < v.d.length; c++) { const x = v.d[c]; for (let i = i0 + f * hop, j = i + hop; i < j; i++) { const h = x[i] - (i > 0 ? x[i - 1] : 0); s += h * h + x[i] * x[i] * .15; } } en[f] = Math.sqrt(s / hop); }
  let mx = 0; for (const q of en) if (q > mx) mx = q; if (!mx) return [];
  const floor = mx * dbLin(-38 + sens * 10), ratio = 1.35 + (1 - sens) * 3.2, gap = Math.round(.06 * v.sr / hop), out = [];
  let last = -gap;
  for (let f = 3; f < nF - 1; f++) {
    const before = Math.max(en[f - 1], en[f - 2], en[f - 3], 1e-6), rise = Math.max(en[f], en[f + 1]) / before;
    if (en[f] > floor && rise > ratio && f - last >= gap) {
      // back up to where the hit begins: the quietest point just before it
      let b = f, lo = en[f]; for (let g = f - 1; g >= Math.max(0, f - 3); g--) if (en[g] < lo) { lo = en[g]; b = g; }
      const pos = (i0 + b * hop) / v.n; if (pos > m.s + .002 && pos < m.e - .002) out.push(B.smpZero(m, pos, 2));
      last = f;
    }
  }
  return out;
};
// cut points for the chop settings: equal parts, every beat (or part of one) at the song's tempo, or at each hit
B.smpAutoSlice = m => {
  const sl = m.sl, e = entry(m.sid); if (!e) return [];
  const dur0 = e.n / e.sr, reg0 = (m.e - m.s) * dur0; let pts = [];
  if (sl.by == 'trans') pts = B.smpOnsets(m, sl.sens);
  else if (sl.by == 'beats') {
    const beats = B.smpFitBeats(m, reg0), beat = 60 / (B.S.bpm || 120), per = beats ? reg0 / beats : beat, step = per / (sl.div || 4) / dur0;
    for (let x = m.s + step; x < m.e - step * .25 && pts.length < 127; x += step) pts.push(x);
  } else { const n = B.clamp(Math.round(sl.n) || 8, 2, 64); for (let i = 1; i < n; i++) pts.push(m.s + (m.e - m.s) * i / n); }
  return sl.pts = pts.slice(0, 127).map(x => +x.toFixed(6));
};
// a pattern that plays the slices back in their original order (each slice on its own note, from the root up)
B.smpSlicePattern = ch => {
  const m = ch.smp, e = entry(m.sid); if (!e || !m.sl.on) return 0;
  const dur0 = e.n / e.sr, reg0 = (m.e - m.s) * dur0, beats = B.smpFitBeats(m, reg0), sd = B.stepSec();
  const scale = beats ? beats * 60 / (B.S.bpm || 120) / reg0 : 1; // output seconds per second of the original
  const cuts = [m.s, ...m.sl.pts, m.e], notes = [];
  for (let i = 0; i < cuts.length - 1; i++) {
    const s = (cuts[i] - m.s) * dur0 * scale / sd, l = (cuts[i + 1] - cuts[i]) * dur0 * scale / sd;
    if (s >= 64) break;
    notes.push({p:m.root + i, s:Math.round(s * 100) / 100, l:Math.max(.25, Math.round(l * 100) / 100), v:.8});
  }
  if (!notes.length) return 0;
  const p = B.curPat(), end = notes[notes.length - 1].s + 1, len = end <= 16 ? 16 : end <= 32 ? 32 : 64;
  if (p.len < len) { p.len = len; Object.keys(p.data).forEach(id => B.cell(p, id)); }
  const c = B.cell(p, ch.id); c.steps = c.steps.map(() => 0); c.notes = notes;
  return notes.length;
};

/* ---------- channels ---------- */
const COLORS = ['#f2b84b', '#f08a5d', '#e7cf73', '#9fd36b', '#6fc7d9', '#8fa2ff', '#c58df0', '#f28fb7'];
const colorOf = name => { let h = 0; for (const ch of String(name)) h = (h * 31 + ch.charCodeAt(0)) >>> 0; return COLORS[h % COLORS.length]; };
B.smpColor = colorOf;
// put a sample on a sampler channel (a fresh start: trim, loop, chop and pitch settings go back to how they begin)
B.setSample = (ch, sid, name, o = {}) => {
  const keep = o.keep && ch.smp ? ch.smp : null;
  const old = ch.smp && ch.smp.name, auto = !ch.name || ch.name == old || ch.name == 'Sampler' || /^Sampler \d+$/.test(ch.name);
  ch.type = 'sampler';
  ch.smp = B.smpFill(keep ? {...keep, sid, name, s:0, e:1, la:0, lb:1, fi:0, fo:0, sl:{...keep.sl, pts:[], man:false}, ...(o.root != null ? {root:o.root, fine:0} : {})} : {sid, name, root:o.root ?? 60, cut:!!o.cut});
  if (keep && keep.sl && keep.sl.on) B.smpLoad(sid).then(() => { if (ch.smp.sid == sid && ch.smp.sl.on && !ch.smp.sl.pts.length) { B.smpAutoSlice(ch.smp); B.dirty('smp', 'roll'); } });
  if (auto || o.rename) ch.name = String(name || 'Sampler').slice(0, 40);
  if (o.color !== false) ch.color = colorOf(name);
  return ch;
};
// Settings, Samples: listen for the note of a sound when it goes on a sampler channel
async function autoRoot(ch) {
  if (!B.cfg('smpRoot') || !ch.smp.sid) return;
  await B.smpLoad(ch.smp.sid);
  const sid = ch.smp.sid, r = await B.smpDetectRoot(ch.smp);
  if (r && r.conf > .3 && B.chan(ch.id) === ch && ch.smp.sid == sid) { ch.smp.root = r.root; ch.smp.fine = r.fine; B.dirty('smp', 'roll', 'rack'); B.save(); }
}
B.addSampler = (sid = null, name = 'Sampler', o = {}) => {
  B.commit();
  const n = B.S.channels.filter(c => c.type == 'sampler').length, c = B.mkSampler(sid, sid ? name : (n ? `Sampler ${n + 1}` : 'Sampler'));
  if (sid) c.color = colorOf(name);
  if (o.root != null) c.smp.root = o.root;
  B.S.channels.push(c); B.S.sel = c.id; B.L.smpCh = c.id;
  B.audio.ensure(); B.audio.sync();
  B.dirty('rack', 'mix', 'roll', 'smp'); B.save(); B.saveL();
  if (!B.win.isOpen('rack')) B.win.open('rack');
  if (sid) B.smpLoad(sid).then(async () => { if (o.root == null) await autoRoot(c); if (c.id == B.S.sel && !B.audio.isPlaying() && B.cfg('audition')) B.audio.audition(c); });
  if (!o.quiet) B.toast(sid ? `${c.name} added as a sampler channel` : `${c.name} added · drop a sound on it, or pick one in the sampler`);
  return c;
};
// a library sound onto a channel: a sampler gets the new sample; any other channel becomes a sampler and keeps its notes and mix
B.useLibItem = (it, ch) => {
  if (!it) return null;
  if (!ch) return B.addSampler(it.sid, it.name);
  if (ch.type == 'vocal') { B.toast('Vocal tracks play takes. Drop the sound on the channel rack instead.'); return null; }
  B.commit();
  const was = ch.type, before = ch.name;
  B.setSample(ch, it.sid, it.name, {keep:was == 'sampler'});
  B.smpLoad(it.sid).then(async () => { await autoRoot(ch); if (!B.audio.isPlaying() && B.cfg('audition')) B.audio.audition(ch); });
  B.audio.ensure(); B.audio.sync(); B.dirty('rack', 'mix', 'roll', 'list', 'smp'); B.save();
  B.toast(was == 'sampler' ? (before == ch.name && before != it.name ? `${ch.name} now plays ${it.name}` : `${it.name} loaded`) : `${ch.name} is now a sampler playing ${it.name} · its notes and mix stay`);
  return ch;
};
// one of Beatbench's own sounds, rendered into a sample (so you can reverse it, chop it, stretch it…)
B.bounceSound = async (type, o = {}) => {
  const S = B.SOUNDS[type]; if (!S) return null;
  const synth = S.kind == 'synth', P = S.p || {}, root = S.root ?? 60, sr = 44100;
  const hold = synth ? Math.min(2.4, Math.max(.9, (P.a || 0) + .8)) : .5, sec = synth ? hold + 2.6 : 2.5;
  const y = await B.audio.renderOne(type, {p:root, dur:hold, sec, sr, step:!synth, tone:o.tone ?? .6});
  // trim the silence at the end and fade the last few milliseconds
  let pk = 0; for (const v of y) pk = Math.max(pk, Math.abs(v));
  let end = y.length - 1; const th = pk * dbLin(-60); while (end > sr * .05 && Math.abs(y[end]) < th) end--;
  end = Math.min(y.length, end + Math.round(sr * .01));
  const d = y.slice(0, end), f = Math.min(d.length, Math.round(sr * .006)); for (let i = 0; i < f; i++) d[d.length - 1 - i] *= i / f;
  const name = o.name || S.name, sid = await B.smpStore([d], sr, name);
  return {sid, name, root, dur:d.length / sr};
};
// right-click a channel, "Sample this sound": the channel becomes a sampler playing its own sound, notes and mix kept
B.sampleChannel = async ch => {
  if (!ch || ch.type == 'vocal' || ch.type == 'sampler') return;
  B.toast(`Sampling ${ch.name}…`);
  const r = await B.bounceSound(ch.type, {tone:ch.tone, name:B.SOUNDS[ch.type].name + ' (sampled)'}); if (!r) return;
  let f = lib.data().folders.find(x => !x.parent && x.name == 'Sampled from Beatbench'); if (!f) f = lib.newFolder(null, 'Sampled from Beatbench');
  lib.addItem(r.sid, r.name, f.id, {dur:r.dur, chs:1});
  B.commit();
  const tune = ch.tune, nm = ch.name; B.setSample(ch, r.sid, r.name, {root:r.root, color:false}); ch.name = nm; ch.tune = tune; ch.tone = .6;
  B.audio.sync(); B.dirty('rack', 'mix', 'roll', 'smp'); B.save();
  B.toast(`${ch.name} is a sampler now · its sound is in My sounds, Sampled from Beatbench`);
};

/* ---------- keeping an edit: the part that plays (or each slice), as it sounds on the sampler, saved as new sounds ---------- */
B.smpBake = async (ch, {slices = false} = {}) => {
  await B.smpWait(); const m = ch.smp, it = B.lib.bySid(m.sid), base = (it ? it.name : m.name || ch.name).replace(/ \(edit\)$/, '');
  const n = slices && m.sl.on ? m.sl.pts.length + 1 : 1, made = [];
  let folder = it ? it.folder : null;
  if (slices) folder = B.lib.newFolder(it ? it.folder : null, base + ' slices').id;
  for (let i = 0; i < n; i++) {
    const r = await B.audio.smpRender(ch, slices ? m.root + i : null); if (!r) continue;
    const name = slices ? `${base} ${String(i + 1).padStart(2, '0')}` : base + ' (edit)', sid = await B.smpStore(r.chs, r.sr, name);
    made.push(lib.addItem(sid, name, folder, {dur:r.chs[0].length / r.sr, chs:r.chs.length, quiet:true}));
  }
  lib.changed();
  return {made, folder};
};

/* ---------- getting ready: stretches made before they are needed ---------- */
B.smpPrepare = ch => { try { if (ch && ch.type == 'sampler') B.smpPlay(ch); } catch (e) {} };
const prepAll = () => B.S && B.S.channels.forEach(B.smpPrepare);
let tempoT = 0; B.on('tempo', () => { clearTimeout(tempoT); tempoT = setTimeout(prepAll, 150); });
B.on('param', (scope, k) => { if (k == 'tune') { clearTimeout(tempoT); tempoT = setTimeout(prepAll, 250); } });
// before an export: every sample loaded and every stretch made (so the file never gets the stand-in)
B.smpWait = async (ms = 30000) => {
  const t0 = performance.now();
  await Promise.all(B.projectSids().map(B.smpLoad));
  prepAll();
  while ((jobs.busy || jobs.want.size) && performance.now() - t0 < ms) await new Promise(r => setTimeout(r, 40));
};

/* ---------- loading what the project needs ---------- */
function loadProject() { Promise.all(B.projectSids().map(B.smpLoad)).then(prepAll); }
lib.load();
B.on('boot', () => { setTimeout(loadProject, 0); B.emit('lib'); });
B.on('reload', () => setTimeout(loadProject, 0));
B.on('smpReady', () => { B.dirty('rack', 'smp'); });
})();
