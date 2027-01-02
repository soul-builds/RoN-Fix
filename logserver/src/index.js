// RoN-Fix log service (Cloudflare Worker + D1).
//
// Receives RoN-Fix's own log files from players who said yes in the setup (proxy/update.c, upload_logs; what is
// sent: PRIVACY.md). Before ANYTHING is stored, every player name and id is replaced with a code:
//   - the names/ids the client listed ("id ..." lines, from the core's ronfix-ids.txt),
//   - anything shaped like a Steam ID64 (7656119 + 10 digits) or a PlayFab entity id (12 to 16 upper-case hex
//     digits: PlayFab writes them without leading zeros, and most in real logs have 14 or 15),
//   - values of name=... properties,
//   - the names in the lines "LOAD sync point" and "WAIT START": a core that does not know the game's build lists no names (one PC, 2026-12-05).
// And two things that no player should have in a log at all are left out: where a PC is (the line of a test switch, [probe] SteamNet) and IP addresses.
// A code is "P-" + 10 hex digits of HMAC-SHA256(ID_KEY, value): the same player gets the same code in every
// upload, so problems can be followed per player, but the value cannot be recovered without ID_KEY, a secret
// that exists only in this Worker. The uploader's IP address is not stored. Rows older than KEEP_DAYS go.
//
//   POST /v1/upload   body: see update.c ("ronfix-upload 1" format), at most MAX_BODY bytes
//   GET  /v1/logs?after=<row id>&limit=<n>   Authorization: Bearer <READ_TOKEN>   -> JSON rows
//   POST /v1/rescrub?after=<row id>&limit=<n>   same token: applies today's replacement to rows already stored
//        (after a rule was widened) -> {"seen", "changed", "last"}; call again with after=last until seen is 0.
//        It can only replace more, never bring anything back, so the read token is enough for it.
//        A body of "id <name>" lines (as in an upload) replaces those names too; the list itself is not stored.
//   POST /v1/report   a player's problem report, sent by one click (IRoN 2.5.5 on; format: proxy/report.h), at most MAX_REPORT bytes
//        -> "ok <number>". The names in it are replaced in the same way before it is stored, but by codes of this one report's own, and the
//        install code by one that only reports have: a player who names his number to us must not show us with it which uploaded logs are his.
//   GET  /v1/report?id=<number>      same token -> the report and its parts as JSON
//   GET  /v1/reports?after=<number>  same token -> what there is, without the parts
//   POST /v1/report/delete?id=<number>   same token -> the report is gone, with everything in it: a player gave us its number and asked for it.
//        Numbers are never used again.
//
// Secrets (wrangler secret put): ID_KEY, READ_TOKEN.  Bindings: DB (D1).  Vars: KEEP_DAYS (default 180).

export const MAX_BODY = 4 * 1024 * 1024;
const MAX_ROW = 1900 * 1024; // D1 rows hold up to 2 MB
const PER_DAY = 60; // uploads per install code per day
export const BYTES_ALL_DAY = 60 * 1024 * 1024; // everybody's logs of a day together: the install code is only what the sender says, and reports share the database
// Different names and ids in one upload. A list that is longer is refused, never cut: a name left out would be stored readable
// (until 2026-12-25 everything after the 2,000th line was left out). The updater sends some 14,000 at most.
const MAX_IDS = 20000;
const LOG_NAME = /^ronfix-[a-z]+\.log$/;

export const MAX_REPORT = 2 * 1024 * 1024;
export const REPORTS_PER_DAY = 10; // per install code
export const REPORTS_ALL_DAY = 100; // of everybody together: a report is 1.3 MB at most, and the install code is only what the sender says

export default {
  async fetch(req, env) {
    const url = new URL(req.url);
    try {
      if (req.method === 'POST' && url.pathname === '/v1/upload') return await upload(req, env);
      if (req.method === 'GET' && url.pathname === '/v1/logs') return await list(req, env, url);
      if (req.method === 'POST' && url.pathname === '/v1/rescrub') return await rescrub(req, env, url);
      if (req.method === 'POST' && url.pathname === '/v1/report') return await report(req, env);
      if (req.method === 'GET' && url.pathname === '/v1/report') return await readReport(req, env, url);
      if (req.method === 'GET' && url.pathname === '/v1/reports') return await listReports(req, env, url);
      if (req.method === 'POST' && url.pathname === '/v1/report/delete') return await deleteReport(req, env, url);
    } catch (e) {
      return text(e instanceof Refused ? e.status : 500, e instanceof Refused ? e.message : 'server error');
    }
    return text(404, 'RoN-Fix log service');
  },
  async scheduled(_event, env) {
    const days = parseInt(env.KEEP_DAYS || '180', 10);
    await env.DB.prepare("DELETE FROM uploads WHERE received < datetime('now', ?)").bind(`-${days} days`).run();
    // the parts first: were it to stop in between, the next day's run still finds the report
    await env.DB.prepare("DELETE FROM report_parts WHERE report IN (SELECT id FROM reports WHERE received < datetime('now', ?))").bind(`-${days} days`).run();
    await env.DB.prepare("DELETE FROM reports WHERE received < datetime('now', ?)").bind(`-${days} days`).run();
  },
};

class Refused extends Error {
  constructor(status, message) {
    super(message);
    this.status = status;
  }
}

function text(status, body) {
  return new Response(body + '\n', { status, headers: { 'content-type': 'text/plain; charset=utf-8' } });
}

// ---------------------------------------------------------------- parsing
function addId(ids, value) {
  if (value.length < 3 || value.length > 80) return;
  ids.add(value);
  if (ids.size > MAX_IDS) throw new Refused(413, 'too many names');
}

export function parseUpload(bytes) {
  const dec = new TextDecoder('utf-8');
  let pos = 0;
  const line = () => {
    const i = bytes.indexOf(10, pos);
    if (i < 0) return null;
    const s = dec.decode(bytes.subarray(pos, i)).replace(/\r$/, '');
    pos = i + 1;
    return s;
  };
  if (line() !== 'ronfix-upload 1') throw new Refused(400, 'not a RoN-Fix upload');
  const up = { install: '', release: 0, ids: [], files: [] };
  const ids = new Set(); // the core's list holds many repeats
  for (let l = line(); l !== null; l = line()) {
    if (l === '') continue;
    const sp = l.indexOf(' ');
    const key = sp < 0 ? l : l.slice(0, sp);
    const rest = sp < 0 ? '' : l.slice(sp + 1);
    if (key === 'install') up.install = rest;
    else if (key === 'release') up.release = parseInt(rest, 10) || 0;
    else if (key === 'id') addId(ids, rest);
    else if (key === 'file') {
      const [name, off, len] = rest.split(' ');
      const n = parseInt(len, 10);
      if (!LOG_NAME.test(name || '') || !(n >= 0) || pos + n > bytes.length) throw new Refused(400, 'bad file section');
      up.files.push({ name, offset: parseInt(off, 10) || 0, text: dec.decode(bytes.subarray(pos, pos + n)) });
      pos += n;
    }
  }
  if (!/^[0-9a-f]{32}$/.test(up.install)) throw new Refused(400, 'bad install code');
  up.ids = [...ids];
  return up;
}

// ---------------------------------------------------------------- the replacement of names and ids
const STEAM_ID = /7656119\d{10}/g;
const PLAYFAB_ID = /\b[0-9A-F]{12,16}\b/g;
const NAME_VALUE = /\bname=([^,}\s|]+)/gi;
// only these two lines, and from 3 characters on, like the list: a shorter one would be replaced all over the text
const PLAYER_NAMES = [
  /\bLOAD sync point \d+: player \d+ \(([^\r\n]{3,80}?)\)(?= arrived | = this PC)/g,
  /\bWAIT START player=[^\r\n]{1,40}?: player \d+ \(([^\r\n]{3,80}?)\)(?=;|\r|\n|$)/g,
];
const CODE = /^P-[0-9a-f]{10}$/;
const escape = (s) => s.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');

async function codeMaker(secret) {
  const key = await crypto.subtle.importKey('raw', new TextEncoder().encode(secret), { name: 'HMAC', hash: 'SHA-256' }, false, ['sign']);
  const cache = new Map();
  return async (value) => {
    if (!cache.has(value)) {
      const mac = new Uint8Array(await crypto.subtle.sign('HMAC', key, new TextEncoder().encode(value)));
      cache.set(value, 'P-' + [...mac.slice(0, 5)].map((b) => b.toString(16).padStart(2, '0')).join(''));
    }
    return cache.get(value);
  };
}

export async function scrub(textIn, ids, secret) {
  const found = new Set(ids);
  for (const m of textIn.matchAll(STEAM_ID)) found.add(m[0]);
  for (const m of textIn.matchAll(PLAYFAB_ID)) found.add(m[0]);
  for (const m of textIn.matchAll(NAME_VALUE)) if (m[1].length >= 1) found.add(m[1]);
  for (const re of PLAYER_NAMES) for (const m of textIn.matchAll(re)) found.add(m[1]);
  // a value that is already a code stays (rows cleaned again by /v1/rescrub keep their codes)
  const values = [...found].filter((v) => v.length >= 1 && v.length <= 80 && !CODE.test(v)).sort((a, b) => b.length - a.length);
  if (!values.length) return textIn;
  const code = await codeMaker(secret);
  const codes = new Map();
  for (const v of values) codes.set(v, await code(v));
  // whole words only: a player called "Ann" does not turn "Annual" into a code
  const re = new RegExp('(?<![A-Za-z0-9_])(?:' + values.map(escape).join('|') + ')(?![A-Za-z0-9_])', 'g');
  return textIn.replace(re, (m) => codes.get(m) ?? m);
}

// Where a PC is, and IP addresses. IRoN writes neither in a normal log: the first only with a test switch, the second nowhere (2026-12-29: none in 21 MB).
// Not for pc.txt and files.txt, where four numbers with dots are a driver's or a file's version.
const PLACE = /\b(PROBE ping location ready[^:\r\n]*:)[^\r\n]*/g;
const IPV4 = /(?<![\w.])(?:(?:25[0-5]|2[0-4]\d|1?\d?\d)\.){3}(?:25[0-5]|2[0-4]\d|1?\d?\d)(?![\w.]*\d)/g;
export const noPlaces = (t) => t.replace(PLACE, '$1 (left out)').replace(IPV4, '(IP left out)');

// ---------------------------------------------------------------- endpoints
async function upload(req, env) {
  const len = parseInt(req.headers.get('content-length') || '0', 10);
  if (len > MAX_BODY) throw new Refused(413, 'too large');
  const bytes = new Uint8Array(await req.arrayBuffer());
  if (bytes.length > MAX_BODY) throw new Refused(413, 'too large');
  const up = parseUpload(bytes);
  const recent = await env.DB.prepare("SELECT SUM(install = ?) AS own, SUM(bytes) AS bytes FROM uploads WHERE received > datetime('now', '-1 day')")
    .bind(up.install).first();
  if (recent && (recent.own >= PER_DAY || recent.bytes >= BYTES_ALL_DAY)) throw new Refused(429, 'too many uploads today');
  const rows = [];
  for (const f of up.files) {
    const clean = noPlaces(await scrub(f.text, up.ids, env.ID_KEY));
    for (let i = 0; i < clean.length; i += MAX_ROW) {
      const part = clean.slice(i, i + MAX_ROW);
      rows.push(env.DB.prepare('INSERT INTO uploads (install, release, file, offset, bytes, body) VALUES (?, ?, ?, ?, ?, ?)')
        .bind(up.install, up.release, f.name, f.offset, part.length, part));
    }
  }
  if (rows.length) await env.DB.batch(rows);
  return text(200, `ok ${rows.length}`);
}

function authorize(req, env) {
  const auth = req.headers.get('authorization') || '';
  if (!env.READ_TOKEN || auth !== `Bearer ${env.READ_TOKEN}`) throw new Refused(401, 'no');
}

async function rescrub(req, env, url) {
  authorize(req, env);
  const after = parseInt(url.searchParams.get('after') || '0', 10) || 0;
  const limit = Math.min(Math.max(parseInt(url.searchParams.get('limit') || '5', 10) || 5, 1), 20);
  const r = await env.DB.prepare('SELECT id, body FROM uploads WHERE id > ? ORDER BY id LIMIT ?').bind(after, limit).all();
  const ids = new Set();
  for (const l of (await req.text()).split(/\r?\n/)) if (l.startsWith('id ')) addId(ids, l.slice(3));
  const updates = [];
  let last = after;
  for (const row of r.results) {
    const clean = noPlaces(await scrub(row.body, ids, env.ID_KEY));
    if (clean !== row.body) updates.push(env.DB.prepare('UPDATE uploads SET body = ?, bytes = ? WHERE id = ?').bind(clean, clean.length, row.id));
    last = row.id;
  }
  if (updates.length) await env.DB.batch(updates);
  return new Response(JSON.stringify({ seen: r.results.length, changed: updates.length, last }), { headers: { 'content-type': 'application/json' } });
}

async function list(req, env, url) {
  authorize(req, env);
  const after = parseInt(url.searchParams.get('after') || '0', 10) || 0;
  const limit = Math.min(Math.max(parseInt(url.searchParams.get('limit') || '20', 10) || 20, 1), 20);
  const r = await env.DB.prepare('SELECT id, received, install, release, file, offset, bytes, body FROM uploads WHERE id > ? ORDER BY id LIMIT ?')
    .bind(after, limit).all();
  return new Response(JSON.stringify(r.results), { headers: { 'content-type': 'application/json' } });
}

// ---------------------------------------------------------------- problem reports (proxy/report.h)
const REPORT_HEAD = {
  install: /^[0-9a-f]{32}$/,
  release: /^\d{1,6}$/,
  key: /^[0-9a-f]{32}$/,
  kind: /^(?:lag|crash|freeze|sync|look|other)$/, // look: something is drawn wrong; no window offers it yet
  from: /^(?:menu|app|crash|restore|match|update)$/, // the last two: not used yet
  when: /^(?:unknown|(?:\d{4}-\d{2}-\d{2} )?\d{2}:\d{2}:\d{2} (?:menu|online|solo|playback|mark|crash))$/,
};
const REPORT_FILES = new Set([
  'said.txt', 'pc.txt', 'crash.txt', 'settings.txt', 'ronfix-net.log', 'ronfix-update.log', // 2.5.5 as first built
  'files.txt', 'game.txt', 'before.log', // IRoN's and the game's program files, the game's own options, the start before when that one crashed
  'match.txt', 'look.txt', 'extra.txt', // spare, so that a later IRoN can add a part without a new server: any text, cleaned like the others
]);
const VERSIONS_IN = new Set(['pc.txt', 'files.txt']);

// Unlike an upload's, everything in a report must be as agreed, or it is refused: a player sends it by hand, so nobody would send it again.
export function parseReport(bytes) {
  const bad = (what) => new Refused(400, 'bad report: ' + what);
  const dec = new TextDecoder('utf-8');
  let pos = 0;
  const line = () => {
    const i = bytes.indexOf(10, pos);
    if (i < 0) throw bad('it stops in the middle');
    const s = dec.decode(bytes.subarray(pos, i));
    pos = i + 1;
    return s;
  };
  const first = bytes.length < 16 ? '' : line();
  if (!/^ronfix-report \d{1,4}$/.test(first)) throw bad('not a problem report');
  if (first !== 'ronfix-report 1') throw new Refused(501, 'this server does not know this kind of report yet'); // the player's PC keeps it
  const r = { ids: [], files: [] };
  const ids = new Set();
  while (pos < bytes.length) {
    const l = line();
    const sp = l.indexOf(' ');
    const key = l.slice(0, Math.max(sp, 0));
    const rest = l.slice(sp + 1);
    if (Object.hasOwn(REPORT_HEAD, key)) {
      if (Object.hasOwn(r, key) || !REPORT_HEAD[key].test(rest)) throw bad(key);
      r[key] = rest;
    } else if (key === 'id') {
      if (r.files.length) throw bad('a name behind the files');
      addId(ids, rest);
    } else if (key === 'file') {
      const m = /^([a-z.-]{1,24}) (\d{1,10}) (\d{1,8})$/.exec(rest);
      if (!m || !REPORT_FILES.has(m[1]) || r.files.some((f) => f.name === m[1])) throw bad('file');
      const n = parseInt(m[3], 10);
      if (bytes[pos + n] !== 10) throw bad('length of ' + m[1]);
      r.files.push({ name: m[1], offset: parseInt(m[2], 10), text: dec.decode(bytes.subarray(pos, pos + n)) });
      pos += n + 1;
    } else throw bad('line');
  }
  for (const key of Object.keys(REPORT_HEAD)) if (!Object.hasOwn(r, key)) throw bad('no ' + key);
  if (!r.files.length) throw bad('empty');
  r.ids = [...ids];
  r.release = parseInt(r.release, 10);
  return r;
}

// The player's own words, a second time: a name typed by hand has other capitals than in the log. Only from 4 characters on, not to turn words into codes.
export async function scrubSaid(textIn, ids, secret) {
  const out = await scrub(textIn, ids, secret);
  const names = new Map(ids.filter((v) => v.length >= 4 && !CODE.test(v)).map((v) => [v.toLowerCase(), v]));
  if (!names.size) return out;
  const code = await codeMaker(secret);
  const re = new RegExp('(?<![\\p{L}\\p{N}_])(?:' + [...names.keys()].sort((a, b) => b.length - a.length).map(escape).join('|') + ')(?![\\p{L}\\p{N}_])', 'giu');
  const codes = new Map();
  for (const m of out.matchAll(re)) codes.set(m[0], await code(names.get(m[0].toLowerCase()) ?? m[0]));
  return out.replace(re, (m) => codes.get(m));
}

// Stored packed (gzip, then base64 so that it is text): a log of 1 MB takes 100 to 150 KB, and the database can hold only so much
async function pack(t) {
  const z = new Uint8Array(await new Response(new Blob([t]).stream().pipeThrough(new CompressionStream('gzip'))).arrayBuffer());
  let b = '';
  for (let i = 0; i < z.length; i += 8192) b += String.fromCharCode(...z.subarray(i, i + 8192));
  return btoa(b);
}
export async function unpack(t) {
  const b = atob(t), z = new Uint8Array(b.length);
  for (let i = 0; i < b.length; i++) z[i] = b.charCodeAt(i);
  return new Response(new Blob([z]).stream().pipeThrough(new DecompressionStream('gzip'))).text();
}

async function report(req, env) {
  if (parseInt(req.headers.get('content-length') || '0', 10) > MAX_REPORT) throw new Refused(413, 'too large');
  const bytes = new Uint8Array(await req.arrayBuffer());
  if (bytes.length > MAX_REPORT) throw new Refused(413, 'too large');
  const r = parseReport(bytes);
  const known = async () => (await env.DB.prepare('SELECT id FROM reports WHERE key = ?').bind(r.key).first())?.id;
  let id = await known(); // sent before, and the answer got lost on the way: the same number again
  if (id) return text(200, `ok ${id}`);
  const install = await (await codeMaker(env.ID_KEY + '|reports'))(r.install); // not the uploads' code (see the top)
  const secret = env.ID_KEY + '|report|' + r.key;
  const n = await env.DB.prepare("SELECT COUNT(*) AS everybody, SUM(install = ?) AS own FROM reports WHERE received > datetime('now', '-1 day')")
    .bind(install).first();
  if (n && (n.own >= REPORTS_PER_DAY || n.everybody >= REPORTS_ALL_DAY)) throw new Refused(429, 'too many reports today');
  const rows = [env.DB.prepare('INSERT INTO reports (install, release, key, kind, origin, happened) VALUES (?, ?, ?, ?, ?, ?)')
    .bind(install, r.release, r.key, r.kind, r.from, r.when)];
  for (const f of r.files) {
    let clean = await (f.name === 'said.txt' ? scrubSaid : scrub)(f.text, r.ids, secret);
    if (!VERSIONS_IN.has(f.name)) clean = noPlaces(clean);
    const packed = await pack(clean);
    if (packed.length > MAX_ROW) throw new Refused(413, 'too large'); // cannot be: 2 MB at most came in, and text gets smaller
    rows.push(env.DB.prepare('INSERT INTO report_parts (report, file, offset, bytes, packed) SELECT id, ?, ?, ?, ? FROM reports WHERE key = ?')
      .bind(f.name, f.offset, clean.length, packed, r.key));
  }
  try {
    await env.DB.batch(rows); // all of it or nothing
  } catch (e) {
    if (!(id = await known())) throw e; // else: the same report came twice at once, and the other one was first
  }
  id ||= await known();
  if (!id) throw new Error('not stored');
  return text(200, `ok ${id}`);
}

const json = (v) => new Response(JSON.stringify(v), { headers: { 'content-type': 'application/json' } });

async function readReport(req, env, url) {
  authorize(req, env);
  const id = parseInt(url.searchParams.get('id') || '0', 10) || 0;
  const head = await env.DB.prepare('SELECT id, received, install, release, kind, origin, happened FROM reports WHERE id = ?').bind(id).first();
  if (!head) throw new Refused(404, 'no such report');
  const parts = await env.DB.prepare('SELECT file, offset, bytes, packed FROM report_parts WHERE report = ? ORDER BY id').bind(id).all();
  return json({ ...head, parts: await Promise.all(parts.results.map(async ({ packed, ...p }) => ({ ...p, body: await unpack(packed) }))) });
}

async function deleteReport(req, env, url) {
  authorize(req, env);
  const id = /^[1-9]\d{0,8}$/.test(url.searchParams.get('id') || '') ? parseInt(url.searchParams.get('id'), 10) : 0; // the whole number or none: never another report
  if (!id || !(await env.DB.prepare('SELECT id FROM reports WHERE id = ?').bind(id).first())) throw new Refused(404, 'no such report');
  await env.DB.batch([ // both or nothing
    env.DB.prepare('DELETE FROM report_parts WHERE report = ?').bind(id),
    env.DB.prepare('DELETE FROM reports WHERE id = ?').bind(id),
  ]);
  return text(200, `deleted ${id}`);
}

async function listReports(req, env, url) {
  authorize(req, env);
  const after = parseInt(url.searchParams.get('after') || '0', 10) || 0;
  const r = await env.DB.prepare('SELECT id, received, install, release, kind, origin, happened FROM reports WHERE id > ? ORDER BY id LIMIT 200').bind(after).all();
  return json(r.results);
}
