// The whole page with working comments on this PC: node test/serve.mjs [port]  ->  http://127.0.0.1:8793/
// The database is in memory and the AI is the stand-in of fake.mjs: "guardme" and "spamme" make a comment wait.
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { extname, join, normalize, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import worker from '../src/index.js';
import { d1, ai } from './fake.mjs';

const docs = fileURLToPath(new URL('../../docs', import.meta.url));
const port = Number(process.argv[2] || 8793);
const env = { DB: d1(), AI: ai(), LOCAL: '1' };
const TYPES = { '.html': 'text/html; charset=utf-8', '.css': 'text/css', '.js': 'text/javascript', '.webp': 'image/webp', '.jpg': 'image/jpeg', '.png': 'image/png' };

createServer(async (req, res) => {
  try {
    const url = new URL(req.url, 'http://127.0.0.1:' + port);
    if (url.pathname.startsWith('/api/')) {
      const chunks = [];
      for await (const c of req) chunks.push(c);
      const headers = { ...req.headers, 'cf-connecting-ip': req.socket.remoteAddress };
      if (!headers.origin) headers.origin = 'http://127.0.0.1:' + port;
      const r = await worker.fetch(new Request('http://127.0.0.1' + url.pathname.slice(4) + url.search, { method: req.method, headers, body: chunks.length ? Buffer.concat(chunks) : undefined }), env);
      res.writeHead(r.status, Object.fromEntries(r.headers));
      res.end(Buffer.from(await r.arrayBuffer()));
      return;
    }
    const name = url.pathname.endsWith('/') ? url.pathname + 'index.html' : url.pathname;
    const file = normalize(join(docs, decodeURIComponent(name)));
    if (!file.startsWith(docs + sep)) throw new Error('outside');
    const data = await readFile(file);
    res.writeHead(200, { 'Content-Type': TYPES[extname(file)] || 'application/octet-stream', 'Cache-Control': 'no-store' });
    res.end(data);
  } catch {
    res.writeHead(404);
    res.end('not found');
  }
}).listen(port, '127.0.0.1', () => console.log('http://127.0.0.1:' + port + '/'));
