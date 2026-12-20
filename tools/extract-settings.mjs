// extract-settings.mjs - writes data/settings.json from the web app: the settings and their
// defaults (core.js B.CFG0), the Settings window's sections, items and options (settings.js SECS,
// ITEMS), the accent colours (ACCENTS) and the keyboard shortcut list (KEYS).
// Usage: node tools/extract-settings.mjs
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import { fileURLToPath } from 'node:url';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const web = path.join(repo, 'reference/beatbench-web');
const settingsJs = fs.readFileSync(path.join(web, 'settings.js'), 'utf8');
const coreJs = fs.readFileSync(path.join(web, 'core.js'), 'utf8');

// the source text of `const NAME = ...;` up to the matching close of its first bracket
function lift(src, decl) {
  const i = src.indexOf(decl);
  if (i < 0) throw new Error(`no ${decl}`);
  const open = src.indexOf(decl.endsWith('{') ? '{' : '[', i + decl.length - 1);
  let depth = 0, j = open, str = null;
  for (; j < src.length; j++) {
    const ch = src[j];
    if (str) { if (ch == '\\') j++; else if (ch == str) str = null; continue; }
    if (ch == "'" || ch == '"' || ch == '`') { str = ch; continue; }
    if (ch == '[' || ch == '{') depth++;
    else if ((ch == ']' || ch == '}') && --depth == 0) break;
  }
  return src.slice(open, j + 1);
}
const pct = v => Math.round(v * 100) + '%';
const evalIn = text => new Function('pct', 'B', `return (${text});`)(pct, { hosted: () => false });

const cfg0 = evalIn(lift(coreJs, 'B.CFG0 = {'));
const secs = evalIn(lift(settingsJs, 'const SECS = ['));
const accents = evalIn(lift(settingsJs, 'const ACCENTS = {'));
const items = evalIn(lift(settingsJs, 'const ITEMS = ['));
const keys = evalIn(lift(settingsJs, 'const KEYS = ['));

const out = {
  generatedBy: 'tools/extract-settings.mjs',
  sources: Object.fromEntries(['core.js', 'settings.js'].map(f => [f, crypto.createHash('sha256').update(fs.readFileSync(path.join(web, f))).digest('hex')])),
  defaults: cfg0,
  sections: secs.map(([id, name]) => ({ id, name })),
  accents: Object.entries(accents).map(([id, [name, color]]) => ({ id, name, color })),
  // fmt (a function) is dropped: the C++ formats ranges by key
  items: items.map(({ fmt, ...it }) => it),
  shortcuts: keys.map(([group, list]) => ({ group, keys: list.map(([k, d]) => ({ keys: k, what: d })) })),
};
fs.writeFileSync(path.join(repo, 'data/settings.json'), JSON.stringify(out, null, 1) + '\n');
console.log(`data/settings.json: ${Object.keys(cfg0).length} defaults, ${secs.length} sections, ${items.length} items, ${keys.length} shortcut groups`);
