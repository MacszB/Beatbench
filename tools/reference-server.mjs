// reference-server.mjs - serves the repository on http://localhost:8765 so the browser can
// run tools/render-reference.html against the web app's own code, and saves what it renders.
//
//   GET  /<path>                  a file of the repository (read only)
//   POST /save?set=<set>&name=<id>&rate=<hz>[&ext=json]   raw float32 samples (or JSON)
//                                -> reference/renders/<set>-<hz>/<id>.f32 (.json)
//
// Usage: node tools/reference-server.mjs   (stop with Ctrl+C)

import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const port = +(process.env.PORT || 8765);
const types = { '.html': 'text/html', '.js': 'text/javascript', '.json': 'application/json', '.css': 'text/css' };
const safe = s => /^[A-Za-z0-9_.-]+$/.test(s);

http.createServer((req, res) => {
  const url = new URL(req.url, `http://localhost:${port}`);
  if (req.method == 'POST' && url.pathname == '/save') {
    const set = url.searchParams.get('set') || 'legacy', name = url.searchParams.get('name') || '', rate = url.searchParams.get('rate') || '44100';
    const ext = url.searchParams.get('ext') == 'json' ? 'json' : 'f32';
    if (!safe(set) || !safe(name) || !/^\d+$/.test(rate)) { res.writeHead(400); res.end('bad name'); return; }
    const dir = path.join(repo, 'reference', 'renders', `${set}-${rate}`);
    fs.mkdirSync(dir, { recursive: true });
    const chunks = [];
    req.on('data', c => chunks.push(c));
    req.on('end', () => { fs.writeFileSync(path.join(dir, `${name}.${ext}`), Buffer.concat(chunks)); res.writeHead(200); res.end('ok'); });
    return;
  }
  const file = path.normalize(path.join(repo, decodeURIComponent(url.pathname)));
  if (!file.startsWith(repo) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) { res.writeHead(404); res.end('not found'); return; }
  res.writeHead(200, { 'Content-Type': types[path.extname(file)] || 'application/octet-stream', 'Cache-Control': 'no-store' });
  fs.createReadStream(file).pipe(res);
}).listen(port, '127.0.0.1', () => console.log(`reference server on http://localhost:${port}`));
