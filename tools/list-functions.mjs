// list-functions.mjs - (re)generates the function table in docs/PORTING_LOG.md.
//
// Finds every named function in reference/beatbench-web/*.js:
//   function name(...)            B.name = (...) => / function     X.name = ...
//   const|let name = (...) => / function / async (...) =>
//   name(...) { ... } methods inside object literals are not listed (too noisy).
// Rows already in the table keep their C++ location, status and notes, so the
// table can be regenerated any time. Rows whose function disappeared are kept
// and marked "gone from JS".
//
// Usage: node tools/list-functions.mjs
//        node tools/list-functions.mjs --mark <file> <cpp> <status> <notes> <fn> [fn...]
//          sets the C++ location, status and notes of the named functions

import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const markArgs = process.argv[2] == '--mark' ? process.argv.slice(3) : null;
if (markArgs && markArgs.length < 5) throw new Error('--mark <file> <cpp> <status> <notes> <fn> [fn...]');
const web = path.join(repo, 'reference', 'beatbench-web');
const logPath = path.join(repo, 'docs', 'PORTING_LOG.md');
const BEGIN = '<!-- functions:begin -->';
const END = '<!-- functions:end -->';

const patterns = [
  /^\s*(?:async\s+)?function\s*\*?\s*([A-Za-z_$][\w$]*)\s*\(/,
  /^\s*(?:[A-Za-z_$][\w$]*\.)+([A-Za-z_$][\w$]*)\s*=\s*(?:async\s+)?(?:function\b|\([^)]*\)\s*=>|[A-Za-z_$][\w$]*\s*=>)/,
  /^\s*(?:const|let|var)\s+([A-Za-z_$][\w$]*)\s*=\s*(?:async\s+)?(?:function\b|\([^)]*\)\s*=>|[A-Za-z_$][\w$]*\s*=>)/,
];

const found = [];
for (const file of fs.readdirSync(web).filter(f => f.endsWith('.js')).sort()) {
  const lines = fs.readFileSync(path.join(web, file), 'utf8').split(/\r?\n/);
  const seen = new Set();
  lines.forEach((line, i) => {
    for (const re of patterns) {
      const m = line.match(re);
      if (m) {
        const qualified = line.trim().match(/^((?:[A-Za-z_$][\w$]*\.)+[A-Za-z_$][\w$]*)\s*=/)?.[1] ?? m[1];
        const key = `${file}|${qualified}`;
        if (!seen.has(key)) { seen.add(key); found.push({ file, fn: qualified, line: i + 1 }); }
        break;
      }
    }
  });
}

const log = fs.readFileSync(logPath, 'utf8');
const existing = new Map();
const start = log.indexOf(BEGIN), end = log.indexOf(END);
if (start >= 0 && end > start) {
  for (const row of log.slice(start, end).split('\n')) {
    const cells = row.split('|').map(c => c.trim());
    if (cells.length >= 7 && cells[1] && cells[1] !== 'File' && !cells[1].startsWith('---')) {
      existing.set(`${cells[1]}|${cells[2].replace(/`/g, '')}`, { cpp: cells[4], status: cells[5], notes: cells[6] });
    }
  }
}

const rows = found.map(f => {
  const old = existing.get(`${f.file}|${f.fn}`);
  existing.delete(`${f.file}|${f.fn}`);
  return { ...f, cpp: old?.cpp ?? '', status: old?.status || 'todo', notes: old?.notes ?? '' };
});
if (markArgs) {
  const [file, cpp, status, notes, ...fns] = markArgs;
  for (const fn of fns) {
    const row = rows.find(r => r.file == file && r.fn == fn);
    if (!row) throw new Error(`no function ${fn} in ${file}`);
    Object.assign(row, { cpp, status, notes });
  }
}
for (const [key, old] of existing) {
  const [file, fn] = key.split('|');
  rows.push({ file, fn, line: '', cpp: old.cpp, status: old.status, notes: (old.notes ? old.notes + '; ' : '') + 'gone from JS' });
}

const counts = {};
for (const r of rows) counts[r.status] = (counts[r.status] ?? 0) + 1;
const summary = Object.entries(counts).map(([s, n]) => `${s} ${n}`).join(', ');

const table = [
  BEGIN,
  `${rows.length} functions (${summary}). Regenerate with \`node tools/list-functions.mjs\`.`,
  '',
  '| File | Function | Line | C++ | Status | Notes |',
  '| --- | --- | --- | --- | --- | --- |',
  ...rows.map(r => `| ${r.file} | \`${r.fn}\` | ${r.line} | ${r.cpp} | ${r.status} | ${r.notes} |`),
  END,
].join('\n');

let out;
// (a replacer function, so `$` in function names such as B.$ is not a replacement pattern)
if (start >= 0 && end > start) out = log.slice(0, start) + table + log.slice(end + END.length);
else if (log.includes('_Generated in Phase 1._')) out = log.replace('_Generated in Phase 1._', () => table);
else throw new Error('docs/PORTING_LOG.md has neither the table markers nor the placeholder');
fs.writeFileSync(logPath, out);
console.log(`${rows.length} functions written (${summary})`);
