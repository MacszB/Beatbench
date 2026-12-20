// extract-sounds.mjs - builds data/sounds.json (and data/grooves.json) from the web app.
//
// Runs reference/beatbench-web/core.js and sounds.js unchanged inside a Node vm
// sandbox (a bare `window` with no DOM), so ids, colours, variants and per-sound
// gains come out exactly as the web app builds them.
//
// Usage: node tools/extract-sounds.mjs [repoRoot]

import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import crypto from 'node:crypto';
import { fileURLToPath } from 'node:url';

const repo = path.resolve(process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), '..'));
const web = path.join(repo, 'reference', 'beatbench-web');
const outDir = path.join(repo, 'data');

// A minimal browser-like global: core.js and sounds.js only define data and
// functions at load time; anything that touches the DOM throws, so we'd know.
// Load-time hooks (event listeners, storage) are no-ops: no event ever fires.
const noop = () => {};
const sandbox = {
  console, Math, JSON, Date,
  setTimeout: () => 0, clearTimeout: noop, setInterval: () => 0, clearInterval: noop,
  addEventListener: noop, removeEventListener: noop,
  localStorage: { getItem: () => null, setItem: noop, removeItem: noop },
};
sandbox.window = sandbox;
sandbox.globalThis = sandbox;
const context = vm.createContext(sandbox);

const sources = {};
for (const file of ['core.js', 'sounds.js']) {
  const code = fs.readFileSync(path.join(web, file), 'utf8');
  sources[file] = crypto.createHash('sha256').update(code).digest('hex');
  vm.runInContext(code, context, { filename: file });
}

const B = sandbox.BB;
if (!B || !B.SOUNDS || !B.CATS) throw new Error('BB.SOUNDS or BB.CATS missing after running core.js and sounds.js');

const count = B.soundCount();
const keys = ['name', 'cat', 'kind', 'color', 'desc', 'tags', 'eng', 'p', 'root', 'def', 'ord', 'g'];
const sounds = Object.entries(B.SOUNDS).map(([id, s]) => {
  const out = { id };
  for (const k of keys) if (s[k] !== undefined) out[k] = s[k];
  // the 14 legacy sounds have no `eng`: they use audio.js legacy(), keyed by id
  if (out.eng === undefined) out.legacy = true;
  // keep any other field the web app sets, so nothing is lost silently
  for (const k of Object.keys(s)) if (!keys.includes(k) && out[k] === undefined) out[k] = s[k];
  return out;
}).sort((a, b) => (a.ord ?? 0) - (b.ord ?? 0));

if (sounds.length !== count) throw new Error(`exported ${sounds.length} sounds but B.soundCount() is ${count}`);

const categories = B.CATS.map(c => ({ ...c }));
const engines = {};
for (const s of sounds) {
  const e = s.legacy ? `legacy:${s.id}` : s.eng;
  engines[e] = (engines[e] ?? 0) + 1;
}

fs.mkdirSync(outDir, { recursive: true });
const meta = { generatedBy: 'tools/extract-sounds.mjs', sources };
fs.writeFileSync(path.join(outDir, 'sounds.json'),
  JSON.stringify({ ...meta, count, categories, sounds }, null, 1) + '\n');

const grooves = { ...meta, names: B.GROOVES_T ?? null, grooves: B.GROOVES ?? null };
fs.writeFileSync(path.join(outDir, 'grooves.json'), JSON.stringify(grooves, null, 1) + '\n');

console.log(`sounds.json: ${count} sounds (B.soundCount() = ${count}), ${categories.length} categories`);
console.log(`engines (${Object.keys(engines).length}):`);
for (const [e, n] of Object.entries(engines).sort((a, b) => b[1] - a[1])) console.log(`  ${e.padEnd(18)} ${n}`);
console.log(`grooves.json: ${Array.isArray(B.GROOVES) ? B.GROOVES.length : 0} grooves`);
