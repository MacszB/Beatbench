// make-scheduler-fixtures.mjs - golden fixtures for the C++ scheduler.
//
// Lifts the web app's own scheduler functions out of audio.js (grooveAt, fire, stepSong,
// stepPattern, applyAuto, duckMap, hash, audible) and runs them in a Node vm sandbox with
// core.js + sounds.js, replacing the Web Audio parts with recorders. Each scenario runs the
// step loop of A.render (offline export) and records every note trigger, parameter call,
// duck and audio clip, in order.
//
// Writes tests/fixtures/scheduler/scenarios.json. Usage: node tools/make-scheduler-fixtures.mjs

import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const web = path.join(repo, 'reference', 'beatbench-web');
const out = path.join(repo, 'tests', 'fixtures', 'scheduler');
const audioJs = fs.readFileSync(path.join(web, 'audio.js'), 'utf8');

// The source of `function name(...) {...}` (brace matched) or a one-line `const name = ...;`.
function lift(name) {
  let i = audioJs.indexOf(`function ${name}(`);
  if (i < 0) {
    const m = audioJs.match(new RegExp(`^const ${name} = .*$`, 'm'));
    if (!m) throw new Error(`no ${name} in audio.js`);
    return m[0];
  }
  let depth = 0, j = audioJs.indexOf('{', i);
  for (; j < audioJs.length; j++) {
    if (audioJs[j] == '{') depth++;
    else if (audioJs[j] == '}' && --depth == 0) break;
  }
  return audioJs.slice(i, j + 1);
}

let seed = 12345;
const rng = () => { seed = (seed * 1103515245 + 12345) % 2147483648; return seed / 2147483648; };
const SeededMath = Object.create(Math); SeededMath.random = rng;
const noop = () => {};
const sandbox = { console, Math: SeededMath, JSON, Date, setTimeout: () => 0, clearTimeout: noop,
  addEventListener: noop, removeEventListener: noop, localStorage: { getItem: () => null, setItem: noop, removeItem: noop } };
sandbox.window = sandbox; sandbox.globalThis = sandbox;
const ctx = vm.createContext(sandbox);
for (const f of ['core.js', 'sounds.js']) vm.runInContext(fs.readFileSync(path.join(web, f), 'utf8'), ctx, { filename: f });

// Recorders standing in for the Web Audio graph.
const harness = `
var LOG = [];
const B = BB;
const rec = (id, name) => ({ setTargetAtTime: (v, t, tc) => LOG.push(['param', id, name, v, t, tc]) });
var E = { strips: {}, RT: {}, live: false, master: { gain: rec('g', 'master') }, asc: null };
const strip = ch => E.strips[ch.id] || (E.strips[ch.id] = { id: ch.id, base: 1,
  out: { gain: rec(ch.id, 'out') }, pan: { pan: rec(ch.id, 'pan') }, rs: { gain: rec(ch.id, 'rs') }, ds: { gain: rec(ch.id, 'ds') },
  lo: { gain: rec(ch.id, 'lo') }, mid: { gain: rec(ch.id, 'mid') }, hi: { gain: rec(ch.id, 'hi') }, hz: { delayTime: rec(ch.id, 'hz') } });
const setDrive = (s, d) => LOG.push(['drive', s.id, d]);
const trig = (ch, t, p = null, dur = .2, vel = .85, bend = 0, step = false) => { LOG.push(['trig', ch.id, t, p, dur, vel, bend, step, E.RT[ch.id] && E.RT[ch.id].tone != null ? E.RT[ch.id].tone : null]); return t; };
const duck = (list, t) => { for (const d of list) LOG.push(['duck', d.c.id, t, d.amt, d.rel]); };
const ascHit = (t, v = 1, fixed = false) => LOG.push(['ascHit', t, v, fixed]);
const audioClip = (k, pos, nextT, sd) => LOG.push(['audioClip', k.a, pos, nextT, sd]);
const ascBy = false;
${['hash', 'audible', 'grooveAt', 'applyAuto', 'duckMap', 'fire', 'stepSong', 'stepPattern'].map(lift).join('\n')}
// A.render's step loop, without the audio
BB.__render = (what, repeats) => {
  LOG = [];
  const S = B.S, sd = 60 / S.bpm / 4;
  const range = what == 'pattern' ? { a: 0, b: B.curPat().len * repeats } : what == 'loop' && S.loop ? { a: S.loop.a, b: S.loop.b } : { a: 0, b: B.songLen() };
  E.RT = {};
  const lead = .02, solo = S.channels.some(c => c.solo), duckers = duckMap(solo), p = B.curPat();
  for (let i = range.a; i < range.b; i++) {
    const t = lead + (i - range.a) * sd;
    if (what == 'pattern') stepPattern(p, i % p.len, t, sd, solo, duckers);
    else stepSong(i, t, sd, solo, duckers);
  }
  return { range, log: LOG };
};
`;
vm.runInContext(harness, ctx, { filename: 'scheduler-harness.js' });
const B = sandbox.BB;
const clone = x => JSON.parse(JSON.stringify(x));

const scenarios = [];
function scenario(name, project, what = 'song', repeats = 1) {
  B.S = B.migrate(clone(project));
  B.L = { cfg: {} };
  const r = B.__render(what, repeats);
  scenarios.push({ name, what, repeats, project: B.S, range: r.range, log: r.log });
}

const demo = B.demo();
scenario('demo song', demo);

{ // every groove, swing, notes with bends
  const d = clone(demo);
  d.swing = .2;
  ['shuffle', 'triplet', 'laid', 'drunk'].forEach((type, i) => { d.patterns[i].groove = { type, amt: .7 }; });
  d.patterns[1].data[d.channels[4].id].notes[0].b = 2;
  scenario('grooves and swing', d);
}

{ // pattern mode with push groove, two repeats
  const d = clone(demo);
  d.mode = 'pattern'; d.cur = d.patterns[3].id; d.patterns[3].groove = { type: 'push', amt: .5 };
  d.swing = .3;
  scenario('pattern mode, push groove', d, 'pattern', 2);
}

{ // automation, mute, solo, track mute, clip offset, manual duck, loop range
  const d = clone(demo);
  const [k, c, h, o, b, pd, l] = d.channels;
  d.autos = [
    { id: 'a1', ch: b.id, k: 'vol', pts: [{ s: 0, v: .2 }, { s: 64, v: 1 }] },
    { id: 'a2', ch: l.id, k: 'pan', pts: [{ s: 16, v: 0 }, { s: 48, v: 1 }] },
    { id: 'a3', ch: pd.id, k: 'eq0', pts: [{ s: 0, v: .5 }, { s: 100, v: .9 }] },
    { id: 'a4', ch: b.id, k: 'drv', pts: [{ s: 8, v: 0 }, { s: 40, v: .8 }] },
    { id: 'a5', ch: pd.id, k: 'tone', pts: [{ s: 0, v: .3 }, { s: 90, v: .8 }] },
    { id: 'a6', ch: 'g', k: 'master', pts: [{ s: 0, v: .5 }, { s: 120, v: .7 }] },
    { id: 'a7', ch: pd.id, k: 'rev', pts: [{ s: 32, v: .1 }, { s: 33, v: .6 }] },
    { id: 'a8', ch: l.id, k: 'wid', pts: [{ s: 0, v: 1 }] },
  ];
  o.mute = true;
  d.tracks[3].mute = true;
  d.clips.push({ t: 4, s: 40, p: d.patterns[1].id, off: 3, len: 10 });
  pd.duck = { src: k.id, amt: .5, rel: .3 };
  b.duck = { src: k.id };
  d.loop = { a: 16, b: 80 };
  scenario('automation, mutes, duck', d, 'song');
  scenario('loop range', d, 'loop');
  h.solo = true; b.solo = true;
  scenario('solo', d, 'song');
}

fs.mkdirSync(out, { recursive: true });
fs.writeFileSync(path.join(out, 'scenarios.json'), JSON.stringify(scenarios) + '\n');
console.log(scenarios.map(s => `${s.name}: ${s.log.length} events`).join('\n'));
