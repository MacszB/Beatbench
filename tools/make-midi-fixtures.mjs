// make-midi-fixtures.mjs - MIDI files and what the web app makes of them.
// Writes tests/fixtures/midi/*.mid (built here, byte by byte) and midi-imports.json: each file imported
// by the web app's own midi.js (core.js, sounds.js and midi.js run unchanged in a Node vm, the DOM
// stubbed), with the import dialog's default choices, into a blank project. The project is written
// with its ids replaced by positions, so the C++ import can be compared with it.
//
// Usage: node tools/make-midi-fixtures.mjs

import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const web = path.join(repo, 'reference', 'beatbench-web');
const outDir = path.join(repo, 'tests', 'fixtures', 'midi');

// ---------- writing MIDI files ----------
const vlq = n => { const b = [n & 127]; while ((n >>= 7) > 0) b.unshift((n & 127) | 128); return b; };
const u32 = n => [(n >>> 24) & 255, (n >>> 16) & 255, (n >>> 8) & 255, n & 255];
const u16 = n => [(n >>> 8) & 255, n & 255];
const track = events => { // events: [tick, bytes] in any order
  const ev = [...events].sort((a, b) => a[0] - b[0]); const out = []; let t = 0;
  for (const [tick, bytes] of ev) { out.push(...vlq(tick - t), ...bytes); t = tick; }
  out.push(...vlq(0), 0xff, 0x2f, 0);
  return [...[0x4d, 0x54, 0x72, 0x6b], ...u32(out.length), ...out];
};
const smf = (format, ppq, tracks) => Buffer.from([0x4d, 0x54, 0x68, 0x64, ...u32(6), ...u16(format), ...u16(tracks.length), ...u16(ppq), ...tracks.flat()]);
const name = s => [0xff, 3, s.length, ...Buffer.from(s)];
const note = (ch, t, len, key, vel) => [[t, [0x90 | ch, key, vel]], [t + len, [0x80 | ch, key, 0]]];

const files = {};
{
  // song.mid: format 1, 480 ppq, 100 BPM, 4/4, D minor; bass, drums, a pad held by the pedal, a lead with a bend
  const P = 480, bar = P * 4;
  const meta = track([[0, [0xff, 0x51, 3, 0x09, 0x27, 0xc0]], [0, [0xff, 0x58, 4, 4, 2, 24, 8]], [0, [0xff, 0x59, 2, 0xff, 1]], [0, name('song')]]);
  const bass = [[0, name('Bass')], [0, [0xc0, 33]]];
  [38, 38, 41, 43, 38, 45, 43, 41].forEach((k, i) => bass.push(...note(0, i * P, P - 40, k, 100 - (i % 2) * 20)));
  const drums = [[0, name('Drums')]];
  for (let b = 0; b < 2; b++) {
    for (const beat of [0, 2]) drums.push(...note(9, b * bar + beat * P, 60, 36, 120));
    for (const beat of [1, 3]) drums.push(...note(9, b * bar + beat * P, 60, 38, 110));
    for (let e = 0; e < 8; e++) drums.push(...note(9, b * bar + e * P / 2, 30, 42, e % 2 ? 70 : 95));
  }
  const pad = [[0, name('Warm Pad')], [0, [0xc1, 89]], [0, [0xb1, 64, 127]]];
  for (const k of [62, 65, 69]) pad.push(...note(1, 0, P, k, 80)); // let go after a beat, held by the pedal to bar 2
  pad.push([bar, [0xb1, 64, 0]]);
  for (const k of [60, 64, 67]) pad.push(...note(1, bar, bar, k, 76));
  const lead = [[0, [0xc2, 81]]];
  lead.push(...note(2, 0, P / 2, 74, 90), ...note(2, P, P / 2, 77, 90), ...note(2, 2 * P, P, 76, 100));
  lead.push([2 * P, [0xe2, 0, 0x40]], [2 * P + P / 2, [0xe2, 0, 0x7f]], [3 * P, [0xe2, 0, 0x40]]); // a slide up at the end of the third note
  lead.push(...note(2, bar + P, P / 4, 81, 64), ...note(2, bar + P + P / 8, P / 4, 79, 64)); // off the grid
  files['song.mid'] = smf(1, P, [meta, track(bass), track(drums), track(pad), track(lead)]);
}
{
  // long.mid: format 0, 96 ppq, no tempo or program: a 2-bar piano phrase played 10 times (20 bars)
  const P = 96, ev = [];
  for (let r = 0; r < 10; r++) [[0, 60], [1, 64], [2, 67], [3, 72], [5, 71], [6, 67], [7, 64]].forEach(([beat, k]) => ev.push(...note(0, r * 8 * P + beat * P, P, k, 90)));
  for (let r = 0; r < 10; r++) ev.push(...note(0, r * 8 * P, 4 * P, 48, 70), ...note(0, r * 8 * P + 4 * P, 4 * P, 43, 70));
  files['long.mid'] = smf(0, P, [track(ev)]);
}
for (const [f, b] of Object.entries(files)) fs.writeFileSync(path.join(outDir, f), b);

// ---------- the web app ----------
const noop = () => {};
const el = new Proxy(function () {}, { get: (t, k) => k === Symbol.toPrimitive ? () => '' : k === 'classList' ? { add: noop, remove: noop, toggle: noop, contains: () => false } : el, set: () => true, apply: () => el });
const sandbox = { console, Math, JSON, Date, setTimeout: () => 0, clearTimeout: noop, setInterval: () => 0, clearInterval: noop, requestAnimationFrame: () => 0,
  addEventListener: noop, removeEventListener: noop, localStorage: { getItem: () => null, setItem: noop, removeItem: noop },
  document: { querySelector: () => el, querySelectorAll: () => [], addEventListener: noop, createElement: () => el },
  MutationObserver: class { observe() {} }, ResizeObserver: class { observe() {} }, TextDecoder };
sandbox.window = sandbox;
sandbox.globalThis = sandbox;
const context = vm.createContext(sandbox);
for (const file of ['core.js', 'sounds.js'])
  vm.runInContext(fs.readFileSync(path.join(web, file), 'utf8'), context, { filename: file });
const B = sandbox.BB;
// what midi.js uses from audio.js and the shell
const DRUMS = new Set(['Kicks', 'Snares', 'Claps', 'Rims & Snaps', 'Hats', 'Open Hats', 'Cymbals', 'Toms', 'Percussion']);
B.isDrum = c => c.type != 'vocal' && DRUMS.has(B.sndCat(c.type));
B.audio = { stop: noop, ensure: noop, sync: noop, stopPart: noop };
B.reload = noop; B.save = noop; B.toast = noop; B.dirty = noop; B.dirtyAll = noop;
vm.runInContext(fs.readFileSync(path.join(web, 'midi.js'), 'utf8'), context, { filename: 'midi.js' });
const M = B._midi;

// the project with ids as positions: c0.. for channels, p0.. for patterns
function normal(S) {
  const ci = Object.fromEntries(S.channels.map((c, i) => [c.id, 'c' + i])), pi = Object.fromEntries(S.patterns.map((p, i) => [p.id, 'p' + i]));
  return {
    bpm: S.bpm, swing: S.swing, key: S.key, scale: S.scale, mode: S.mode, start: S.start, bars: S.bars, cur: pi[S.cur], sel: ci[S.sel],
    channels: S.channels.map(c => ({ type: c.type, name: c.name, color: c.color })),
    patterns: S.patterns.map(p => ({ name: p.name, len: p.len, color: p.color ?? null,
      data: Object.fromEntries(Object.entries(p.data).filter(([, d]) => d.steps.some(Boolean) || (d.notes && d.notes.length))
        .map(([id, d]) => [ci[id], { steps: d.steps, notes: (d.notes || []).map(n => ({ p: n.p, s: n.s, l: n.l, v: n.v, b: n.b ?? 0 })) }])) })),
    clips: S.clips.map(k => ({ t: k.t, s: k.s, p: pi[k.p] ?? null, a: k.a ? 'take' : null })),
    tracks: S.tracks.map(t => t.name)
  };
}
const results = [];
for (const [f, b] of Object.entries(files)) {
  const m = B.midiParse(b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength));
  // the dialog's defaults (midi.js openMidi and optsHTML)
  B.S = B.blank(); B.U = []; B.R = [];
  const long = Math.max(1, Math.ceil(m.lenT / (m.ppq ? m.ppq / 4 : 1) / 16 - 1e-6)) > 16;
  const parts = M.partsOf(m).map(pt => ({ ...pt, use: true, dest: M.guess(pt) }));
  const o = { mode: 'project', name: f, tempo: !!m.tempo, key: !!m.key, quant: 0, group: long ? 'parts' : 'together', len: 0, place: long, trim: true };
  const r = B.midiImport(m, parts, o);
  results.push({ file: f, parts: parts.map(p => ({ label: p.label, dest: p.dest, notes: p.notes.length, drum: p.drum })), result: { ...r }, project: normal(B.S) });
}
fs.writeFileSync(path.join(outDir, 'midi-imports.json'), JSON.stringify({ made: 'tools/make-midi-fixtures.mjs', imports: results }, null, 1) + '\n');
console.log(results.map(r => `${r.file}: ${r.parts.map(p => p.label + '=' + p.dest).join(', ')} -> ${r.result.patterns} patterns, ${r.result.channels} channels`).join('\n'));
