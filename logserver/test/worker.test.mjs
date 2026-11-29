// node --test logserver/test
import test from 'node:test';
import assert from 'node:assert/strict';
import worker, { parseUpload, scrub, MAX_BODY } from '../src/index.js';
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

test('scheduled: rows older than KEEP_DAYS are deleted', async () => {
  const e = env();
  await post(e, body([['ronfix-net.log', 'old']]));
  await post(e, body([['ronfix-net.log', 'new']]));
  e.DB.rows[0].received = '2000-01-01 00:00:00';
  await worker.scheduled({}, { ...e, KEEP_DAYS: '180' });
  assert.deepEqual(e.DB.rows.map((r) => r.body), ['new']);
});
