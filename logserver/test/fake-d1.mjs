// In-memory stand-in for the few D1 statements the log service uses (tests only).
export function fakeD1() {
  const rows = [], reports = [], parts = [];
  let next = 1, nextReport = 1, nextPart = 1;
  const now = () => new Date().toISOString().replace('T', ' ').slice(0, 19);
  const ago = (iso) => (Date.now() - Date.parse(iso.replace(' ', 'T') + 'Z')) / 86400000;
  function exec(sql, a) {
    if (sql.startsWith('SELECT SUM(install = ?) AS own, SUM(bytes)')) {
      const day = rows.filter((r) => ago(r.received) < 1);
      return { first: { own: day.length ? day.filter((r) => r.install === a[0]).length : null, bytes: day.length ? day.reduce((n, r) => n + r.bytes, 0) : null } };
    }
    if (sql.startsWith('INSERT INTO uploads')) {
      const [install, release, file, offset, bytes, body] = a;
      rows.push({ id: next++, received: now(), install, release, file, offset, bytes, body });
      return {};
    }
    if (sql.startsWith('SELECT id, received, install, release, file')) return { all: rows.filter((r) => r.id > a[0]).slice(0, a[1]) };
    if (sql.startsWith('SELECT id, body')) return { all: rows.filter((r) => r.id > a[0]).slice(0, a[1]).map(({ id, body }) => ({ id, body })) };
    if (sql.startsWith('UPDATE uploads SET body')) {
      const r = rows.find((x) => x.id === a[2]);
      if (r) (r.body = a[0]), (r.bytes = a[1]);
      return {};
    }
    if (sql.startsWith('DELETE FROM uploads')) {
      const days = -parseInt(a[0], 10);
      for (let i = rows.length - 1; i >= 0; i--) if (ago(rows[i].received) > days) rows.splice(i, 1);
      return {};
    }
    if (sql.startsWith('SELECT id FROM reports WHERE key')) return { first: reports.filter((r) => r.key === a[0]).map(({ id }) => ({ id }))[0] };
    if (sql.startsWith('SELECT COUNT(*) AS everybody')) {
      const day = reports.filter((r) => ago(r.received) < 1);
      return { first: { everybody: day.length, own: day.length ? day.filter((r) => r.install === a[0]).length : null } };
    }
    if (sql.startsWith('INSERT INTO reports')) {
      const [install, release, key, kind, origin, happened] = a;
      if (reports.some((r) => r.key === key)) throw new Error('UNIQUE constraint failed: reports.key');
      reports.push({ id: nextReport++, received: now(), install, release, key, kind, origin, happened });
      return {};
    }
    if (sql.startsWith('INSERT INTO report_parts')) {
      const [file, offset, bytes, packed, key] = a;
      for (const r of reports) if (r.key === key) parts.push({ id: nextPart++, report: r.id, file, offset, bytes, packed });
      return {};
    }
    const head = ({ id, received, install, release, kind, origin, happened }) => ({ id, received, install, release, kind, origin, happened });
    if (sql.startsWith('SELECT id, received, install, release, kind') && sql.includes('WHERE id = ?')) return { first: reports.filter((r) => r.id === a[0]).map(head)[0] };
    if (sql.startsWith('SELECT id, received, install, release, kind')) return { all: reports.filter((r) => r.id > a[0]).slice(0, 200).map(head) };
    if (sql.startsWith('SELECT file, offset')) return { all: parts.filter((p) => p.report === a[0]).map(({ file, offset, bytes, packed }) => ({ file, offset, bytes, packed })) };
    if (sql === 'SELECT id FROM reports WHERE id = ?') return { first: reports.filter((r) => r.id === a[0]).map(({ id }) => ({ id }))[0] };
    if (sql === 'DELETE FROM report_parts WHERE report = ?') {
      for (let i = parts.length - 1; i >= 0; i--) if (parts[i].report === a[0]) parts.splice(i, 1);
      return {};
    }
    if (sql === 'DELETE FROM reports WHERE id = ?') {
      for (let i = reports.length - 1; i >= 0; i--) if (reports[i].id === a[0]) reports.splice(i, 1);
      return {};
    }
    if (sql.startsWith('DELETE FROM report_parts')) {
      const old = new Set(reports.filter((r) => ago(r.received) > -parseInt(a[0], 10)).map((r) => r.id));
      for (let i = parts.length - 1; i >= 0; i--) if (old.has(parts[i].report)) parts.splice(i, 1);
      return {};
    }
    if (sql.startsWith('DELETE FROM reports')) {
      for (let i = reports.length - 1; i >= 0; i--) if (ago(reports[i].received) > -parseInt(a[0], 10)) reports.splice(i, 1);
      return {};
    }
    throw new Error('fake D1 does not know: ' + sql);
  }
  const stmt = (sql, a = []) => ({
    bind: (...b) => stmt(sql, b),
    first: async () => exec(sql, a).first ?? null,
    all: async () => ({ results: exec(sql, a).all ?? [] }),
    run: async () => (exec(sql, a), { success: true }),
    _run: () => exec(sql, a),
  });
  return {
    rows,
    reports,
    parts,
    prepare: (sql) => stmt(sql),
    batch: async (list) => list.map((s) => (s._run(), { success: true })),
  };
}
