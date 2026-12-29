// node --test test/comments.test.mjs
import test from 'node:test';
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import worker, { clean, refusal, zeros, guardHolds, sweep, line } from '../src/index.js';
import { d1, ai } from './fake.mjs';

const PAGE = 'https://soul-builds.github.io';
const env = () => ({ DB: d1(), AI: ai() });

function solve(challenge, bits) {
  for (let n = 0; ; n++) {
    if (zeros(createHash('sha256').update(challenge + ':' + n).digest()) >= bits) return n;
  }
}

async function call(e, path, { body, origin = PAGE, ip = '1.1.1.1', method } = {}) {
  const headers = { 'CF-Connecting-IP': ip };
  if (origin) headers.Origin = origin;
  if (body !== undefined) headers['Content-Type'] = 'application/json';
  const r = await worker.fetch(new Request('https://x.test' + path, { method: method || (body !== undefined ? 'POST' : 'GET'), headers, body: typeof body === 'object' ? JSON.stringify(body) : body }), e);
  return { status: r.status, headers: r.headers, json: r.status === 204 ? null : await r.json().catch(() => null) };
}

async function post(e, text, more = {}, from = {}) {
  const c = (await call(e, '/v1/challenge', from)).json;
  return call(e, '/v1/comments', { ...from, body: { name: 'Kestrel', text, challenge: c.challenge, nonce: solve(c.challenge, c.bits), ...more } });
}

const later = (e) => e.DB.raw.exec('UPDATE rate SET ts = ts - 61');          // as if a minute had passed
const shown = async (e) => (await call(e, '/v1/comments')).json.comments;

test('a fine comment shows at once, with its name', async () => {
  const e = env();
  const r = await post(e, 'The new maps are great.');
  assert.equal(r.status, 200);
  assert.equal(r.json.comment.name, 'Kestrel');
  const list = await shown(e);
  assert.equal(list.length, 1);
  assert.equal(list[0].body, 'The new maps are great.');
});

test('what a model holds does not show', async () => {
  const e = env();
  for (const [i, text] of ['guardme please', 'spamme now', 'aidown today'].entries()) {
    const r = await post(e, text, {}, { ip: '2.0.0.' + i });
    assert.equal(r.status, 200, text);
    assert.equal(r.json.comment, undefined, text);
  }
  assert.equal((await shown(e)).length, 0);
  assert.equal(e.DB.raw.prepare("SELECT COUNT(*) AS n FROM comments WHERE status = 'held'").get().n, 3);
});

test('war talk about the game is let through', async () => {
  const e = env();
  assert.ok((await post(e, 'talkwar: I nuked their scholars')).json.comment);
});

test('links, addresses, numbers and taken names are refused before any model sees them', async () => {
  const log = [];
  const e = { DB: d1(), AI: ai(log) };
  for (const text of ['see http://x.y', 'go to example.com now', 'join discord.gg/abc', 'mail me at a@b.de', 'call +91 98765 43210', 'ring (555) 123-4567']) {
    assert.equal((await post(e, text)).status, 400, text);
  }
  for (const name of ['Soul', 's0ul', 'IRoN', 'Admin', 'Moderator', 'Soul, who makes IRoN']) assert.equal((await post(e, 'hello there', { name })).status, 400, name);
  assert.equal(log.length, 0);
  assert.equal(refusal('Soulmate', 'IRoN 2.5.3 at 1920x1080 on 2026-12-28, ronfix.ini and IRoN-Setup.exe, 400 ms'), null);
});

test('a missing space after a full stop is no link; addresses still are', () => {
  for (const text of ["It's fixed.In my game it works", 'Great patch.Me and my friend play daily', 'I like it.To be honest it is great', 'Nice.Online it works too', 'and/or, 2.5.4/2.5.5, 1.5/2']) assert.equal(refusal('Bob', text), null, text);
  for (const text of ['go to bit.ly/x', 'see t.me/abc', 'youtu.be/abc', 'www.x.in', 'https://x.top', 'Example.COM', 'shop at my-site.net']) assert.ok(refusal('Bob', text), text);
});

test('one IPv6 line is one person, two lines are two', async () => {
  assert.equal(line('2001:db8:1:2:3:4:5:6'), line('2001:0DB8:0001:0002::1'));
  assert.equal(line('2001:db8::1'), line('2001:db8:0:0:ffff::'));
  assert.notEqual(line('2001:db8:1:2::1'), line('2001:db8:1:3::1'));
  assert.equal(line('1.2.3.4'), '1.2.3.4');
  const e = env(), id = (await post(e, 'The new maps are great.')).json.comment.id;
  const say = (ip) => call(e, '/v1/report', { body: { id }, ip });
  assert.equal((await say('2001:db8:1:2::1')).status, 200);
  await say('2001:db8:1:2:9:9:9:9');
  assert.equal((await shown(e)).length, 1);
  await say('2001:db8:1:3::1');
  assert.equal((await shown(e)).length, 0);
});

test('hidden characters are taken out', () => {
  assert.equal(clean('a\u200Bb\u202Ec\u{E0041}d', true), 'abcd');
  assert.equal(clean('  one \r\n\r\n\r\n\r\n two  ', false), 'one\n\ntwo');
  assert.equal(clean('ｅxample．ｃom', true), 'example.com');
  assert.ok(clean('z' + '\u0301'.repeat(50), true).length <= 5);
});

test('the guard model: words and objects, and nonsense counts as no', () => {
  assert.equal(guardHolds('safe'), false);
  assert.equal(guardHolds('\n\nunsafe\nS10'), true);
  assert.equal(guardHolds('unsafe\nS9'), false);
  assert.equal(guardHolds({ safe: true }), false);
  assert.equal(guardHolds({ safe: false, categories: ['S12'] }), true);
  assert.equal(guardHolds('I cannot say'), true);
});

test('only the IRoN page may post', async () => {
  const e = env();
  assert.equal((await call(e, '/v1/comments', { body: { text: 'hi' }, origin: 'https://evil.example' })).status, 403);
  assert.equal((await call(e, '/v1/comments', { body: { text: 'hi' }, origin: '' })).status, 403);
  assert.equal((await call(e, '/v1/comments', { body: { text: 'hi' }, origin: 'http://127.0.0.1:8000' })).status, 403);
  assert.equal((await call(e, '/v1/comments', { method: 'OPTIONS', origin: PAGE })).headers.get('Access-Control-Allow-Origin'), PAGE);
  assert.equal((await call(e, '/v1/comments', { origin: 'https://evil.example' })).headers.get('Access-Control-Allow-Origin'), null);
});

test('the sum must be right, and each one counts once', async () => {
  const e = env();
  const c = (await call(e, '/v1/challenge')).json;
  const bad = await call(e, '/v1/comments', { body: { text: 'no sum done', challenge: c.challenge, nonce: -1 } });
  assert.equal(bad.status, 400);
  const nonce = solve(c.challenge, c.bits);
  assert.equal((await call(e, '/v1/comments', { body: { text: 'first', challenge: c.challenge, nonce } })).status, 200);
  later(e);
  assert.equal((await call(e, '/v1/comments', { body: { text: 'second', challenge: c.challenge, nonce } })).status, 400);
  const forged = '9999999999.00.' + 'a'.repeat(32);
  assert.equal((await call(e, '/v1/comments', { body: { text: 'forged', challenge: forged, nonce: solve(forged, c.bits) } })).status, 400);
});

test('one a minute, five an hour, and no repeats', async () => {
  const e = env();
  assert.equal((await post(e, 'one')).status, 200);
  assert.equal((await post(e, 'two')).status, 429);
  assert.equal((await post(e, 'ONE!', {}, { ip: '3.3.3.3' })).status, 400);
  for (const text of ['two', 'three', 'four', 'five']) { later(e); assert.equal((await post(e, text)).status, 200, text); }
  later(e);
  assert.equal((await post(e, 'six')).status, 429);
  assert.equal((await post(e, 'from somebody else', {}, { ip: '4.4.4.4' })).status, 200);
});

test('a robot that fills the hidden box is thanked and ignored', async () => {
  const e = env();
  const r = await post(e, 'buy things', { web: 'x' });
  assert.equal(r.status, 200);
  assert.equal(e.DB.raw.prepare('SELECT COUNT(*) AS n FROM comments').get().n, 0);
});

test('two different readers take a comment down; one reader twice does not', async () => {
  const e = env();
  const id = (await post(e, 'somebody will dislike this')).json.comment.id;
  await call(e, '/v1/report', { body: { id }, ip: '5.5.5.5' });
  await call(e, '/v1/report', { body: { id }, ip: '5.5.5.5' });
  assert.equal((await shown(e)).length, 1);
  await call(e, '/v1/report', { body: { id }, ip: '6.6.6.6' });
  assert.equal((await shown(e)).length, 0);
  e.DB.raw.exec("UPDATE comments SET status = 'approved'");
  await call(e, '/v1/report', { body: { id }, ip: '7.7.7.7' });
  assert.equal((await shown(e)).length, 1);
});

test('answers hang under their comment, and older pages follow', async () => {
  const e = env();
  const add = e.DB.raw.prepare('INSERT INTO comments (ts, name, body, status, owner, parent, norm) VALUES (?, ?, ?, ?, ?, ?, ?)');
  for (let i = 1; i <= 35; i++) add.run(1000 + i, 'p', 'comment ' + i, 'shown', 0, null, 'c' + i);
  add.run(2000, '', 'thank you', 'shown', 1, 35, 'r');
  const first = (await call(e, '/v1/comments')).json;
  assert.equal(first.comments.length, 30);
  assert.equal(first.more, true);
  assert.deepEqual(first.comments[0].replies.map((r) => [r.body, r.owner]), [['thank you', true]]);
  const rest = (await call(e, '/v1/comments?before=' + first.comments.at(-1).id)).json;
  assert.equal(rest.comments.length, 5);
  assert.equal(rest.more, false);
});

test('no address is kept, and the sweep forgets', async () => {
  const e = env();
  await post(e, 'where is my address', {}, { ip: '198.51.100.23' });
  const all = ['comments', 'rate', 'reports', 'used', 'meta'].map((t) => JSON.stringify(e.DB.raw.prepare('SELECT * FROM ' + t).all())).join('');
  assert.ok(!all.includes('198.51.100.23'));
  await post(e, 'spamme old', {}, { ip: '8.8.8.8' });
  e.DB.raw.exec("UPDATE rate SET ts = ts - 100000; UPDATE comments SET ts = ts - 3000000; UPDATE meta SET k = 'salt:2020-01-01' WHERE k LIKE 'salt:%'");
  await sweep(e);
  assert.equal(e.DB.raw.prepare('SELECT COUNT(*) AS n FROM rate').get().n, 0);
  assert.equal(e.DB.raw.prepare("SELECT COUNT(*) AS n FROM meta WHERE k LIKE 'salt:%'").get().n, 0);
  assert.equal(e.DB.raw.prepare('SELECT COUNT(*) AS n FROM comments').get().n, 1);     // the shown one stays, the held one went
});

test('big, broken and unknown requests', async () => {
  const e = env();
  assert.equal((await call(e, '/v1/comments', { body: '{', origin: PAGE })).status, 400);
  assert.equal((await call(e, '/v1/comments', { body: JSON.stringify({ text: 'x'.repeat(9000) }) })).status, 400);
  assert.equal((await call(e, '/v1/nothing')).status, 404);
  assert.equal((await post(e, 'x'.repeat(1001))).status, 400);
});
