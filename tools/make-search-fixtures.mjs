// make-search-fixtures.mjs - writes tests/fixtures/search.json: for a list of queries, the sound ids
// the web app's B.searchSounds returns (core.js and sounds.js run unchanged in a Node vm, as
// extract-sounds.mjs does). The C++ SoundCatalog::search must return the same ids in the same order.
//
// Usage: node tools/make-search-fixtures.mjs

import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const web = path.join(repo, 'reference', 'beatbench-web');
const noop = () => {};
const sandbox = { console, Math, JSON, Date, setTimeout: () => 0, clearTimeout: noop, setInterval: () => 0, clearInterval: noop,
  addEventListener: noop, removeEventListener: noop, localStorage: { getItem: () => null, setItem: noop, removeItem: noop } };
sandbox.window = sandbox;
sandbox.globalThis = sandbox;
const context = vm.createContext(sandbox);
for (const file of ['core.js', 'sounds.js'])
  vm.runInContext(fs.readFileSync(path.join(web, file), 'utf8'), context, { filename: file });
const B = sandbox.BB;

const queries = ['kick', '808', 'hi-hat', 'open hat', 'lofi keys', 'snare', 'clap', 'warm pad', 'saw lead', 'vox ah', 'strings ensemble', 'bell',
  'Kicks: Punchy Kick', 'Snares: Snare', 'Claps: Clap', 'Rims & Snaps: Side Stick', 'Hats: Closed hat', 'Open Hats: Open hat', 'Cymbals: Crash', 'Cymbals: Ride',
  'Cymbals: Ride Bell', 'Toms: Tom', 'Percussion: Tambourine', 'Percussion: Cowbell', 'Percussion: Bongo High', 'Percussion: Conga High', 'Percussion: Shaker',
  'Percussion: Hand Drum', 'Keys: bright piano', 'Keys: tine piano', 'Keys: drawbar organ', 'Bass: finger', 'Bass: pluck bass', 'Bass: synth saw',
  'Leads: saw lead', 'Leads: square', 'Plucks: synth pluck', 'Plucks: nylon guitar', 'Pads: warm pad', 'Pads: dream', 'Strings & Brass: strings ensemble',
  'Strings & Brass: brass section', 'Vox: vox ah', 'Mallets & Bells: marimba', 'Mallets & Bells: celesta', 'FX: impact', '808s: classic 808', 'Toms: timpani',
  'bass: ', 'Keys:', 'piano chords', 'sub bass', 'trap hat roll', 'zzzz'];
const out = queries.map(q => ({ q, ids: B.searchSounds(q, 12) }));
fs.writeFileSync(path.join(repo, 'tests', 'fixtures', 'search.json'), JSON.stringify({ made: 'tools/make-search-fixtures.mjs', queries: out }, null, 1) + '\n');
console.log(`${out.length} queries written`);
