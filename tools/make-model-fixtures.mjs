// make-model-fixtures.mjs - golden fixtures for the C++ project model, produced by the
// web app's own code (core.js + sounds.js) running in a Node vm sandbox.
//
// Writes tests/fixtures/model/:
//   demo.json            B.demo() - the demo song, as the web app builds it
//   migrate-cases.json   [{name, input, expected}] - B.migrate() on hand-made old projects
//   sound-ids.json       every sound id (B.SOUNDS keys), for migrate's unknown-type rule
//
// Math.random is seeded so ids are repeatable. Usage: node tools/make-model-fixtures.mjs

import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const web = path.join(repo, 'reference', 'beatbench-web');
const out = path.join(repo, 'tests', 'fixtures', 'model');

let seed = 12345;
const rng = () => { seed = (seed * 1103515245 + 12345) % 2147483648; return seed / 2147483648; };
const SeededMath = Object.create(Math); SeededMath.random = rng;

const noop = () => {};
const sandbox = { console, Math: SeededMath, JSON, Date, setTimeout: () => 0, clearTimeout: noop,
  addEventListener: noop, removeEventListener: noop, localStorage: { getItem: () => null, setItem: noop, removeItem: noop } };
sandbox.window = sandbox; sandbox.globalThis = sandbox;
const ctx = vm.createContext(sandbox);
for (const f of ['core.js', 'sounds.js']) vm.runInContext(fs.readFileSync(path.join(web, f), 'utf8'), ctx, { filename: f });
const B = sandbox.BB;
const clone = x => JSON.parse(JSON.stringify(x));

fs.mkdirSync(out, { recursive: true });
const demo = B.demo();
fs.writeFileSync(path.join(out, 'demo.json'), JSON.stringify(demo, null, 1) + '\n');
fs.writeFileSync(path.join(out, 'sound-ids.json'), JSON.stringify(Object.keys(B.SOUNDS)) + '\n');
// JSON.stringify's exact output, for the C++ JSON writer: the demo song compact, and awkward values
fs.writeFileSync(path.join(out, 'demo.min.json'), JSON.stringify(demo));
const awkward = { numbers: [0, -0, 1, -1.5, 0.1, 1 / 3, 2 / 3, 0.8, 1 / 3 * 3, 1e21, 1e20, 123456789012345680000, 1e-6, 1e-7, 1.5e-7,
    5e-324, 1.7976931348623157e308, 2 ** 53 + 2, 0.000001234, 100, 1e6, 12.5e-3, NaN, Infinity],
  strings: ['plain', 'quote " backslash \\ slash /', 'tab\tnew\nline\rcr\bbs\fff', '\u0001\u001f\u007f', 'ünïcødé ♯♭ 🎵', ''],
  '10': 'ten', '2': 'two', b: 1, a: 2, '01': 'not an index', '': 'empty key', nested: { arr: [null, true, false, [], {}] } };
fs.writeFileSync(path.join(out, 'awkward.json'), JSON.stringify(awkward, null, 1) + '\n');
fs.writeFileSync(path.join(out, 'awkward.min.json'), JSON.stringify(awkward));

const pat = (id, extra = {}) => ({ id, name: 'P ' + id, len: 16, data: {}, ...extra });
const cases = [
  { name: 'minimal old project gets every default',
    input: { bpm: 0, channels: [{ id: 'c1', type: 'kick', name: 'Kick' }], patterns: [pat('p1')], clips: [] } },
  { name: 'bpm is clamped and parsed from text',
    input: { bpm: '400', swing: .2, channels: [], patterns: [pat('p1')], clips: [], cur: 'nope' } },
  { name: 'tracks as a number and clips with bars',
    input: { bpm: 90, tracks: 3, channels: [], patterns: [pat('p1'), pat('p2')], cur: 'p2',
      clips: [{ t: 0, b: 2, p: 'p1' }, { t: 1, s: 8, p: 'p2' }, { t: 0, b: 1 }, { t: 2, s: 0, a: 'tk1', off: .5 }] } },
  { name: 'unknown sound type becomes lead; known ids kept',
    input: { channels: [{ id: 'a', type: 'nosuchsound' }, { id: 'b', type: 'classic-808' }, { id: 'c', type: 'pad', eq: [1, 2, 3], vol: 0 }],
      patterns: [pat('p1')], clips: [] } },
  { name: 'old vocal settings keep their sound; new ones get defaults',
    input: { channels: [{ id: 'v1', type: 'vocal', vox: { tune: { speed: .001, amt: .5 }, fx: { pitch: 2 } } },
                        { id: 'v2', type: 'vocal', vox: { tune: { speed: .02 }, clean: { amt: .9 }, track: 3 } },
                        { id: 'v3', type: 'vocal' }],
      patterns: [pat('p1')], clips: [] } },
  { name: 'sampler values are clamped and slice points filtered',
    input: { channels: [{ id: 's1', type: 'sampler', smp: { sid: 'abc', s: .5, e: .2, la: 0, lb: 2, root: 130.6, fine: -300, gain: '12', fi: -1, fo: 40, xf: 'x',
                          env: { a: .1 }, flt: { type: 'lp' }, sl: { on: true, pts: [.1, .9, '.6', .55, 'bad'] } } },
                        { id: 's2', type: 'sampler', smp: null }],
      patterns: [pat('p1')], clips: [] } },
  { name: 'takes, autos, notes, loop and view',
    input: { channels: [{ id: 'c1', type: 'lead' }],
      patterns: [pat('p1', { data: { c1: { notes: [{ p: 60, s: 0, l: 2 }, { p: 62, s: 4, l: 1, v: .3 }] }, c2: { steps: [1, 0, 1] } }, groove: { type: 'shuffle', amt: .7 } })],
      clips: [], takes: [{ id: 't1', dur: 2 }, { id: 't2', dur: 0 }, { dur: 3 }, null],
      autos: [{ id: 'au1', ch: 'c1', k: 'vol', pts: [{ s: 8, v: .2 }, { s: 0, v: 1 }, { s: 4, v: .5 }] }, { ch: 'c1', pts: [] }, { id: 'au3', k: 'pan', pts: 'x' }],
      loop: { a: 4, b: 2 }, view: { zoom: 3 }, key: 0, scale: 'major', clip: { mode: 'soft', drive: .5 } } },
  { name: 'valid loop kept',
    input: { channels: [], patterns: [pat('p1')], clips: [], loop: { a: 0, b: 16 }, mwid: 1.5, master: 0 } },
];
for (const c of cases) c.expected = B.migrate(clone(c.input));
fs.writeFileSync(path.join(out, 'migrate-cases.json'), JSON.stringify(cases, null, 1) + '\n');
console.log(`wrote demo.json, sound-ids.json (${Object.keys(B.SOUNDS).length}), migrate-cases.json (${cases.length} cases)`);
