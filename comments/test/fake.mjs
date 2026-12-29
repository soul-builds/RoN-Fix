// Stand-ins for the Cloudflare parts, for the tests and the local page: D1 on Node's own SQLite, and an AI that goes by marker words.
import { DatabaseSync } from 'node:sqlite';
import { readFileSync } from 'node:fs';

export function d1() {
  const db = new DatabaseSync(':memory:');
  db.exec(readFileSync(new URL('../schema.sql', import.meta.url), 'utf8'));
  return {
    raw: db,
    prepare(sql) {
      const statement = db.prepare(sql);
      let args = [];
      const own = {
        bind(...a) { args = a; return own; },
        async first() { return statement.get(...args) ?? null; },
        async all() { return { results: statement.all(...args) }; },
        async run() { const r = statement.run(...args); return { meta: { changes: Number(r.changes), last_row_id: Number(r.lastInsertRowid) } }; },
      };
      return own;
    },
  };
}

// "guardme" is unsafe for the first model, "spamme" is held by the second, "talkwar" is flagged with a category that is let through,
// "aidown" makes the call fail.
export function ai(log = []) {
  return {
    async run(model, input) {
      log.push({ model, input });
      const said = input.messages.at(-1).content;
      if (said.includes('aidown')) throw new Error('over the daily allowance');
      if (model.includes('guard')) return { response: said.includes('guardme') ? '\n\nunsafe\nS10' : said.includes('talkwar') ? 'unsafe\nS9' : 'safe' };
      return { response: said.includes('spamme') ? 'HOLD' : 'OK' };
    },
  };
}
