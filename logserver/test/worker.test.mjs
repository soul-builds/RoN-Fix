// node --test logserver/test
import test from 'node:test';
import assert from 'node:assert/strict';
import worker, { parseUpload, parseReport, scrub, noPlaces, unpack, MAX_BODY, BYTES_ALL_DAY, MAX_REPORT, REPORTS_PER_DAY, REPORTS_ALL_DAY } from '../src/index.js';
import { fakeD1 } from './fake-d1.mjs';

const enc = (s) => new TextEncoder().encode(s);
const INSTALL = '0123456789abcdef0123456789abcdef';
function body(files, ids = [], install = INSTALL) {
  let s = `ronfix-upload 1\ninstall ${install}\nrelease 7\n` + ids.map((i) => `id ${i}\n`).join('');
  for (const [name, text] of files) s += `file ${name} 0 ${enc(text).length}\n${text}\n`;
  return s;
}
const env = () => ({ DB: fakeD1(), ID_KEY: 'test-key', READ_TOKEN: 'test-token' });
const post = (e, b) => worker.fetch(new Request('https://x/v1/upload', { method: 'POST', body: b }), e);

test('parse: header, ids, file sections with exact byte lengths (UTF-8 too)', () => {
  const up = parseUpload(enc(body([['ronfix-net.log', 'héllo\nline 2\n'], ['ronfix-update.log', 'u']], ['Soul'])));
  assert.equal(up.install, INSTALL);
  assert.equal(up.release, 7);
  assert.deepEqual(up.ids, ['Soul']);
  assert.equal(up.files.length, 2);
  assert.equal(up.files[0].text, 'héllo\nline 2\n');
  assert.equal(up.files[1].name, 'ronfix-update.log');
});

test('parse: refuses other formats, bad install codes, other file names, lengths past the end', () => {
  assert.throws(() => parseUpload(enc('hello\n')));
  assert.throws(() => parseUpload(enc(body([['ronfix-net.log', 'x']], [], 'nothex'))));
  assert.throws(() => parseUpload(enc(body([['..\\boot.ini', 'x']]))));
  assert.throws(() => parseUpload(enc(`ronfix-upload 1\ninstall ${INSTALL}\nfile ronfix-net.log 0 999\nshort\n`)));
});

test('scrub: listed names, Steam IDs, PlayFab ids and name= values become stable codes', async () => {
  const t = 'NET + player joined: Soul | id 1A2B3C4D5E6F7081 | Steam | 76561198000000042\n' +
    'PF post: member {name=Soul,platformId=76561198000000042,versionId=2.0}\nLOBBY slot 1: Annabel\nAnnual Soulful';
  const out = await scrub(t, ['Soul', 'Annabel'], 'k');
  assert.ok(!out.includes('76561198000000042') && !out.includes('1A2B3C4D5E6F7081') && !/\bSoul\b/.test(out) && !out.includes('Annabel'));
  assert.ok(out.includes('versionId=2.0'), 'other values stay readable');
  assert.ok(out.includes('Annual Soulful'), 'whole words only');
  const codes = out.match(/P-[0-9a-f]{10}/g);
  assert.ok(codes.length >= 5);
  const again = await scrub('Soul', ['Soul'], 'k');
  assert.ok(out.includes(again), 'the same player gets the same code');
  assert.notEqual(await scrub('Soul', ['Soul'], 'other key'), again, 'codes depend on the secret');
});

test('scrub: PlayFab ids without leading zeros (12 to 15 digits) too; pointers, statuses and codes stay', async () => {
  const t = 'PF lobby #4: member added F00DFACE1234567 (title_player_account)\n' +
    'PF lobby #1: member added BADC0DE1234567 (title_player_account)\n' +
    'PF lobby #2 updated: | member 1A2B3C4D5E6F: name,platform\n' +
    'netsys object 09223774 hooked; status 0x00000000; pulse 1234567890 ms ago; crash at 0x00700D68\n' +
    'NET + player joined: P-aaaaaaaaaa | id P-bbbbbbbbbb | Steam\n' +
    'PF post to lobby #2: lobby {} member {name=P-aaaaaaaaaa,versionId=2,platform=Steam}\n';
  const out = await scrub(t, [], 'k');
  assert.ok(!out.includes('F00DFACE1234567') && !out.includes('BADC0DE1234567') && !out.includes('1A2B3C4D5E6F'));
  assert.equal((out.match(/member added P-[0-9a-f]{10} \(title_player_account\)/g) || []).length, 2);
  assert.ok(out.includes('netsys object 09223774 hooked; status 0x00000000; pulse 1234567890 ms ago; crash at 0x00700D68'));
  assert.ok(out.includes('P-aaaaaaaaaa | id P-bbbbbbbbbb'), 'codes already there are not coded again');
  assert.ok(out.includes('member {name=P-aaaaaaaaaa,versionId=2'), 'also not as a name= value');
  assert.equal(await scrub(out, [], 'k'), out, 'a second pass changes nothing');
});

test('scrub: names in the lines of a core that lists none ("player 3 (name)")', async () => {
  const t = 'LOAD sync point 2: player 3 (Some One) arrived 41 ms after this PC\r\n' +
    'LOAD sync point 2: player 0 (Me (x)) = this PC, own packet back 0 ms after this PC\r\nLOAD sync point 3: player 4 (Third) arrived before this PC\r\n' +
    'WAIT START player=5 waited=900 ms: player 5 (Fifth); Steam link not running yet\r\nWAIT player 2 (15 s)\r\nlater: Some One and Someone\r\n' +
    'MSG player 1 (local=1 peer=00000000 callback=00000000)\r\nWAIT START player=7 waited=9 ms: player 7 (P-aaaaaaaaaa); x\r\n' +
    'LOAD sync point 3: player 6 (A) arrived before this PC\r\nWAIT END player=2 waited=9 ms: player 2 (P-bbbbbbbbbb) was (1234 ms)';
  const out = await scrub(t, [], 'k');
  assert.ok(!/Some One|Me \(x|Third|Fifth/.test(out));
  assert.ok(out.includes('and Someone'), 'whole words only');
  for (const s of ['(15 s)', '(local=1 peer=00000000 callback=00000000)', '(P-aaaaaaaaaa); x', '(A)', '(P-bbbbbbbbbb) was (1234 ms)', 'Steam link not running yet']) assert.ok(out.includes(s), s);
  assert.equal(await scrub(out, [], 'k'), out);
});

test('upload: stored scrubbed, readable with the token only', async () => {
  const e = env();
  const r = await post(e, body([['ronfix-net.log', 'joined: Soul 76561198000000042\n']], ['Soul']));
  assert.equal(r.status, 200);
  assert.equal(e.DB.rows.length, 1);
  assert.ok(!e.DB.rows[0].body.includes('Soul') && !e.DB.rows[0].body.includes('7656119'));
  const no = await worker.fetch(new Request('https://x/v1/logs'), e);
  assert.equal(no.status, 401);
  const yes = await worker.fetch(new Request('https://x/v1/logs?after=0', { headers: { authorization: 'Bearer test-token' } }), e);
  const rows = await yes.json();
  assert.equal(rows.length, 1);
  assert.equal(rows[0].file, 'ronfix-net.log');
});

test('upload: limits (size, uploads per day), nothing stored when refused', async () => {
  const e = env();
  const big = new Uint8Array(MAX_BODY + 10);
  assert.equal((await post(e, big)).status, 413);
  for (let i = 0; i < 60; i++) assert.equal((await post(e, body([['ronfix-net.log', 'x' + i]]))).status, 200);
  assert.equal((await post(e, body([['ronfix-net.log', 'one too many']]))).status, 429);
  assert.equal(e.DB.rows.length, 60);
  assert.equal((await post(e, 'garbage\n')).status, 400);
});

test('upload: a limit for everybody together, whatever install codes are sent; what is older than a day does not count', async () => {
  const e = env();
  const put = (bytes, hours) => e.DB.rows.push({ id: 1000 + e.DB.rows.length, received: new Date(Date.now() - hours * 3600000).toISOString().replace('T', ' ').slice(0, 19),
    install: String(hours).padStart(32, '0'), release: 43, file: 'ronfix-net.log', offset: 0, bytes, body: '' });
  put(BYTES_ALL_DAY, 30);
  put(BYTES_ALL_DAY - 1, 1);
  assert.equal((await post(e, body([['ronfix-net.log', 'fits']]))).status, 200);
  assert.equal((await post(e, body([['ronfix-net.log', 'one too many']], [], 'a'.repeat(32)))).status, 429);
  assert.equal(e.DB.rows.length, 3);
});

test('logs: never more than 20 rows in one answer, whatever is asked for', async () => {
  const e = env();
  for (let i = 0; i < 25; i++) assert.equal((await post(e, body([['ronfix-net.log', 'x' + i]]))).status, 200);
  const get = async (q) => (await worker.fetch(new Request('https://x/v1/logs' + q, { headers: { authorization: 'Bearer test-token' } }), e)).json();
  const first = await get('?after=0&limit=200');
  assert.equal(first.length, 20);
  assert.equal((await get('?after=' + first[19].id)).length, 5);
});

test('rescrub: rows stored under an older rule get today\'s codes, page by page, with the token only', async () => {
  const e = env();
  const raw = 'PF lobby #4: member added F00DFACE1234567 (title_player_account)\n';
  await post(e, body([['ronfix-net.log', 'clean line\n']]));
  e.DB.rows.push({ id: 2, received: e.DB.rows[0].received, install: INSTALL, release: 7, file: 'ronfix-net.log', offset: 0, bytes: raw.length, body: raw });
  e.DB.rows.push({ id: 3, received: e.DB.rows[0].received, install: INSTALL, release: 7, file: 'ronfix-net.log', offset: 0, bytes: raw.length, body: raw });
  const call = (q, auth = 'Bearer test-token') =>
    worker.fetch(new Request('https://x/v1/rescrub' + q, { method: 'POST', headers: { authorization: auth } }), e);
  assert.equal((await call('?after=0', 'Bearer wrong')).status, 401);
  assert.equal(e.DB.rows[1].body, raw, 'nothing changed without the token');
  const first = await (await call('?after=0&limit=2')).json();
  assert.deepEqual(first, { seen: 2, changed: 1, last: 2 });
  const second = await (await call('?after=2&limit=2')).json();
  assert.deepEqual(second, { seen: 1, changed: 1, last: 3 });
  assert.deepEqual(await (await call('?after=3')).json(), { seen: 0, changed: 0, last: 3 });
  const today = await scrub(raw, [], 'test-key');
  assert.ok(!e.DB.rows[1].body.includes('F00DFACE1234567'));
  assert.equal(e.DB.rows[1].body, today, 'the same code a new upload would get');
  assert.equal(e.DB.rows[1].bytes, today.length);
  assert.equal(e.DB.rows[0].body, 'clean line\n');
  assert.deepEqual(await (await call('?after=0&limit=20')).json(), { seen: 3, changed: 0, last: 3 }, 'a second run changes nothing');
});

test('upload: every listed name is replaced, however long the list is; one that is too long is refused, not cut', async () => {
  const names = Array.from({ length: 12000 }, (_, i) => `Player${i}x`);
  const e = env();
  const log = 'joined: Player0x\njoined: Player2000x\njoined: Player11999x\n';
  assert.equal((await post(e, body([['ronfix-net.log', log]], [...names, ...names]))).status, 200);
  assert.ok(!/Player\d+x/.test(e.DB.rows[0].body), 'first, 2,001st and last name');
  assert.equal((e.DB.rows[0].body.match(/joined: P-[0-9a-f]{10}/g) || []).length, 3);
  const more = Array.from({ length: 20001 }, (_, i) => `Player${i}x`);
  assert.equal((await post(e, body([['ronfix-net.log', log]], more))).status, 413);
  assert.equal(e.DB.rows.length, 1, 'nothing of it stored');
});

test('rescrub with a list of names: they are replaced in the rows asked for, everything else stays', async () => {
  const e = env();
  const raw = 'NET + player joined: New Name | Steam\nLOBBY slot 2: New Name\nNew Names stays\n';
  for (const id of [1, 2]) e.DB.rows.push({ id, received: '2026-12-24 00:00:00', install: INSTALL, release: 7, file: 'ronfix-net.log', offset: 0, bytes: raw.length, body: raw });
  const call = (q, list, auth = 'Bearer test-token') =>
    worker.fetch(new Request('https://x/v1/rescrub' + q, { method: 'POST', body: list, headers: { authorization: auth } }), e);
  assert.equal((await call('?after=1&limit=1', 'id New Name\n', 'Bearer wrong')).status, 401);
  assert.deepEqual(await (await call('?after=1&limit=1', 'id New Name\r\nid x\nother line\n')).json(), { seen: 1, changed: 1, last: 2 });
  assert.equal(e.DB.rows[0].body, raw, 'a row that was not asked for');
  const code = await scrub('New Name', ['New Name'], 'test-key');
  assert.equal(e.DB.rows[1].body, `NET + player joined: ${code} | Steam\nLOBBY slot 2: ${code}\nNew Names stays\n`);
  assert.equal(e.DB.rows[1].bytes, e.DB.rows[1].body.length);
});

test('scheduled: rows older than KEEP_DAYS are deleted', async () => {
  const e = env();
  await post(e, body([['ronfix-net.log', 'old']]));
  await post(e, body([['ronfix-net.log', 'new']]));
  e.DB.rows[0].received = '2000-01-01 00:00:00';
  await worker.scheduled({}, { ...e, KEEP_DAYS: '180' });
  assert.deepEqual(e.DB.rows.map((r) => r.body), ['new']);
});

// ---------------------------------------------------------------- problem reports
const KEY = (n) => n.toString(16).padStart(32, '0');
function rep(files, { ids = [], install = INSTALL, key = KEY(1), kind = 'lag', from = 'menu', when = '2026-12-25 20:34:10 online' } = {}) {
  let s = `ronfix-report 1\ninstall ${install}\nrelease 30\nkey ${key}\nkind ${kind}\nfrom ${from}\nwhen ${when}\n` + ids.map((i) => `id ${i}\n`).join('');
  for (const [name, t] of files) s += `file ${name} 0 ${enc(t).length}\n${t}\n`;
  return s;
}
const send = (e, b) => worker.fetch(new Request('https://x/v1/report', { method: 'POST', body: b }), e);
const stored = (e) => Promise.all(e.DB.parts.map((p) => unpack(p.packed))); // the texts as they were before they were packed
const get = (e, path, token = 'test-token') => worker.fetch(new Request('https://x' + path, { headers: { authorization: 'Bearer ' + token } }), e);

test('report: stored with a number, every name a code, readable with the token only; the uploads stay untouched', async () => {
  const e = env();
  const log = '20:34:10.000 [1] NET + player joined: Söul | id 1A2B3C4D5E6F7081 | 76561198000000042\n';
  const r = await send(e, rep([['said.txt', 'söul lagged, SÖUL and Ann too. Ünann stays'], ['ronfix-net.log', log]], { ids: ['Söul', 'Ann'] }));
  assert.equal(r.status, 200);
  assert.equal(await r.text(), 'ok 1\n');
  assert.equal(e.DB.rows.length, 0);
  assert.equal((await get(e, '/v1/report?id=1', 'wrong')).status, 401);
  assert.equal((await get(e, '/v1/reports', 'wrong')).status, 401);
  assert.equal((await get(e, '/v1/report?id=2')).status, 404);
  const got = await (await get(e, '/v1/report?id=1')).json();
  assert.equal(got.kind, 'lag');
  assert.equal(got.happened, '2026-12-25 20:34:10 online');
  assert.equal(got.release, 30);
  const [said, net] = got.parts.map((p) => p.body);
  assert.ok(!/s.ul|\bAnn\b/i.test(said), said);
  assert.ok(said.endsWith('Ünann stays'));
  const codes = said.match(/P-[0-9a-f]{10}/g);
  assert.equal(codes.length, 3);
  assert.equal(codes[0], codes[1], 'whatever the capitals');
  assert.ok(net.includes(codes[0]), 'and the same code as in the log');
  assert.ok(!/1A2B3C|7656119/.test(net));
  assert.deepEqual((await (await get(e, '/v1/reports?after=0')).json()).map((x) => [x.id, x.kind, x.key]), [[1, 'lag', undefined]]);
});

test('report: nothing in it leads to the same player\'s uploaded logs, nor to his other reports\' names', async () => {
  const e = env();
  const log = '20:34:10.000 [1] NET + player joined: Soul | id 1A2B3C4D5E6F7081\n';
  await post(e, body([['ronfix-net.log', log]], ['Soul']));
  await send(e, rep([['ronfix-net.log', log]], { ids: ['Soul'] }));
  await send(e, rep([['ronfix-net.log', log]], { ids: ['Soul'], key: KEY(2) }));
  const all = [e.DB.rows[0].body, ...(await stored(e))].map((t) => t.match(/P-[0-9a-f]{10}/g));
  assert.deepEqual(all.map((c) => c.length), [2, 2, 2]);
  assert.equal(new Set(all.flat()).size, 6);
  assert.ok(!JSON.stringify([e.DB.reports, e.DB.parts, await stored(e)]).includes(INSTALL));
  assert.equal(e.DB.reports[0].install, e.DB.reports[1].install, 'but that two reports come from the same PC can be seen');
});

test('report: the same one sent twice is stored once and keeps its number, also when both come at the same time', async () => {
  const e = env();
  for (let i = 0; i < 3; i++) assert.equal(await (await send(e, rep([['said.txt', 'x']]))).text(), 'ok 1\n');
  assert.equal(await (await send(e, rep([['said.txt', 'y']], { key: KEY(2) }))).text(), 'ok 2\n');
  assert.deepEqual([e.DB.reports.length, e.DB.parts.length], [2, 2]);
  const both = await Promise.all([send(e, rep([['said.txt', 'z']], { key: KEY(3) })), send(e, rep([['said.txt', 'z']], { key: KEY(3) }))]);
  assert.deepEqual(await Promise.all(both.map((r) => r.text())), ['ok 3\n', 'ok 3\n']);
  assert.deepEqual([e.DB.reports.length, e.DB.parts.length], [3, 3]);
});

test('report: anything that is not as agreed is refused, and nothing of it is stored', async () => {
  const good = rep([['said.txt', 'hello'], ['pc.txt', 'Windows 11']], { ids: ['Soul'] });
  assert.equal(parseReport(enc(good)).files.length, 2);
  const e = env();
  const bad = {
    empty: '', other: 'hello', upload: body([['ronfix-net.log', 'x']]), 'no files': rep([]),
    'install code': rep([['said.txt', 'x']], { install: 'nothex' }), key: rep([['said.txt', 'x']], { key: KEY(1).toUpperCase() + 'A' }),
    kind: rep([['said.txt', 'x']], { kind: 'love' }), origin: rep([['said.txt', 'x']], { from: 'mars' }), when: rep([['said.txt', 'x']], { when: 'yesterday' }),
    'file name': rep([['..\\boot.ini', 'x']]), 'other log': rep([['ronfix-ids.txt', 'x']]), 'twice the same file': rep([['pc.txt', 'x'], ['pc.txt', 'x']]),
    'unknown line': good.replace('kind lag', 'kind lag\ncolour red'), 'line without a value': good.replace('kind lag', 'kind lag\nhello'),
    'twice the same line': good.replace('kind lag', 'kind lag\nkind lag'), 'no key': good.replace(/key .*\n/, ''), 'no kind': good.replace(/kind .*\n/, ''),
    'negative length': good.replace('file said.txt 0 5', 'file said.txt 0 -5'), 'too long': good.replace('file pc.txt 0 10', 'file pc.txt 0 9999'),
    'too short': good.replace('file said.txt 0 5', 'file said.txt 0 4'), 'cut off': good.slice(0, -4), 'cut off at the end': good.slice(0, -1), 'more behind it': good + 'x',
    'a name behind the files': good + 'id Late\n',
  };
  for (const [what, b] of Object.entries(bad)) assert.equal((await send(e, b)).status, 400, what);
  assert.equal((await send(e, good.replace('ronfix-report 1', 'ronfix-report 2'))).status, 501, 'a newer kind: the PC keeps it');
  assert.equal((await send(e, 'x'.repeat(MAX_REPORT + 1))).status, 413);
  assert.deepEqual([e.DB.reports.length, e.DB.parts.length], [0, 0]);
  assert.equal((await send(e, good)).status, 200);
});

test('report: limits per install and for all together; one that is there already keeps its number', async () => {
  const e = env();
  for (let i = 0; i < REPORTS_PER_DAY; i++) assert.equal((await send(e, rep([['said.txt', 'x']], { key: KEY(i + 1) }))).status, 200);
  assert.equal((await send(e, rep([['said.txt', 'x']], { key: KEY(500) }))).status, 429);
  assert.equal(await (await send(e, rep([['said.txt', 'x']], { key: KEY(3) }))).text(), 'ok 3\n');
  for (let i = REPORTS_PER_DAY; i < REPORTS_ALL_DAY; i++) assert.equal((await send(e, rep([['said.txt', 'x']], { key: KEY(i + 1), install: KEY(1000 + i) }))).status, 200);
  assert.equal((await send(e, rep([['said.txt', 'x']], { key: KEY(501), install: KEY(5) }))).status, 429);
  for (const r of e.DB.reports) r.received = '2026-01-01 00:00:00';
  assert.equal((await send(e, rep([['said.txt', 'x']], { key: KEY(502) }))).status, 200, 'a day later');
});

test('report: one is deleted by its number, with everything in it; no other, not without the token, and its number does not come back', async () => {
  const e = env();
  for (const n of [1, 2, 3]) await send(e, rep([['said.txt', 'text ' + n], ['pc.txt', 'pc ' + n]], { key: KEY(n) }));
  const del = (id, token) => worker.fetch(new Request('https://x/v1/report/delete?id=' + id, { method: 'POST', headers: { authorization: 'Bearer ' + (token ?? e.READ_TOKEN) } }), e);
  assert.equal((await del(2, 'wrong')).status, 401);
  assert.equal((await get(e, '/v1/report/delete?id=2')).status, 404, 'looking at an address deletes nothing');
  for (const bad of ['', '0', '4', '-2', '2x', '2.5', '2%20or%201', '1e0']) assert.equal((await del(bad)).status, 404, bad);
  assert.deepEqual([e.DB.reports.length, e.DB.parts.length], [3, 6]);
  const r = await del(2);
  assert.deepEqual([r.status, await r.text()], [200, 'deleted 2\n']);
  assert.deepEqual(e.DB.reports.map((x) => x.id), [1, 3]);
  assert.deepEqual(await stored(e), ['text 1', 'pc 1', 'text 3', 'pc 3']);
  assert.equal((await get(e, '/v1/report?id=2')).status, 404);
  assert.equal((await del(2)).status, 404);
  assert.equal(await (await send(e, rep([['said.txt', 'later']], { key: KEY(4) }))).text(), 'ok 4\n');
});

test('report: without its tables (deployed before the database was made ready) it fails alone, and uploads go on', async () => {
  const e = env();
  const prepare = e.DB.prepare;
  e.DB.prepare = (sql) => { if (/report/.test(sql)) throw new Error('no such table: reports'); return prepare(sql); };
  assert.equal((await send(e, rep([['said.txt', 'x']]))).status, 500);
  assert.equal((await post(e, body([['ronfix-net.log', 'x']]))).status, 200);
  e.DB.rows[0].received = '2020-01-01 00:00:00';
  await assert.rejects(worker.scheduled({}, e));
  assert.equal(e.DB.rows.length, 0, 'the old rows still go');
});

test('scheduled: old reports go with their parts, new ones stay', async () => {
  const e = env();
  await send(e, rep([['said.txt', 'old'], ['pc.txt', 'old']]));
  await send(e, rep([['said.txt', 'new']], { key: KEY(2) }));
  e.DB.reports[0].received = '2020-01-01 00:00:00';
  await worker.scheduled({}, e);
  assert.deepEqual(e.DB.reports.map((r) => r.id), [2]);
  assert.deepEqual(await stored(e), ['new']);
});

test('report: the parts of later versions are taken too, cleaned like the others; a part nobody planned is not', async () => {
  const e = env();
  const more = ['files.txt', 'game.txt', 'before.log', 'match.txt', 'look.txt', 'extra.txt'];
  const t = 'Soul and 76561198000000042 and 1A2B3C4D5E6F7081 and name=Zed';
  const r = await send(e, rep([['said.txt', 'x'], ...more.map((n) => [n, t])], { ids: ['Soul'], kind: 'look', from: 'match' }));
  assert.equal(await r.text(), 'ok 1\n');
  const got = await (await get(e, '/v1/report?id=1')).json();
  assert.deepEqual([got.kind, got.origin, got.parts.length], ['look', 'match', 7]);
  assert.deepEqual(got.parts.slice(1).map((p) => p.file), more);
  for (const p of got.parts.slice(1)) assert.match(p.body, /^P-[0-9a-f]{10} and P-[0-9a-f]{10} and P-[0-9a-f]{10} and name=P-[0-9a-f]{10}$/, p.file);
  for (const n of ['ronfix-sound.log', 'recording.rcx', 'more.txt', 'constructor', '__proto__']) assert.equal((await send(e, rep([[n, 'x']], { key: KEY(9) }))).status, 400, n);
});

test('no place and no IP address is stored, in uploads and reports; versions stay', async () => {
  const log = '20:34:10.000 [1] PROBE ping location ready (age 3 s): abc=12+3,def=40+4/39+5\r\n20:34:11.000 [1] to 203.0.113.77:3074, 10.0.0.1. Core 32.0.101.8331, 1.2.3.4.5, at 1.234\r\n';
  const clean = noPlaces(log);
  assert.equal(clean, '20:34:10.000 [1] PROBE ping location ready (age 3 s): (left out)\r\n20:34:11.000 [1] to (IP left out):3074, (IP left out). Core 32.0.101.8331, 1.2.3.4.5, at 1.234\r\n');
  const e = env();
  await post(e, body([['ronfix-net.log', log]]));
  assert.equal(e.DB.rows[0].body, clean);
  await send(e, rep([['ronfix-net.log', log], ['before.log', log], ['said.txt', 'my IP is 203.0.113.77'], ['pc.txt', 'driver 9.18.13.25']]));
  assert.deepEqual(await stored(e), [clean, clean, 'my IP is (IP left out)', 'driver 9.18.13.25']);
});

test('report: stored packed, so that a long log takes little room, and read back to the last letter', async () => {
  const e = env();
  let log = '';
  for (let i = 0; log.length < 1000000; i++) log += `20:34:${String(i % 60).padStart(2, '0')}.${i % 1000} [1] NET frames ${i * 150}-${i * 150 + 149} (18 turns): delay ${500 + (i * 7919) % 97} ms, Söul ✓\r\n`;
  assert.equal((await send(e, rep([['ronfix-net.log', log]]))).status, 200);
  assert.ok(e.DB.parts[0].packed.length < log.length / 4, String(e.DB.parts[0].packed.length));
  assert.equal(e.DB.parts[0].bytes, log.length);
  assert.ok(!/NET frames/.test(e.DB.parts[0].packed));
  assert.equal((await (await get(e, '/v1/report?id=1')).json()).parts[0].body, log);
});
