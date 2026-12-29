-- The database of the comments (Cloudflare D1). Apply: npx wrangler d1 execute iron-comments --remote --file=schema.sql
CREATE TABLE IF NOT EXISTS comments (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  ts INTEGER NOT NULL,                 -- seconds
  name TEXT NOT NULL DEFAULT '',
  body TEXT NOT NULL,
  status TEXT NOT NULL,                -- shown, held, hidden, approved (approved: reports no longer hide it)
  reason TEXT,                         -- why it is held
  owner INTEGER NOT NULL DEFAULT 0,    -- 1 = written with admin.py by whoever makes IRoN
  parent INTEGER,                      -- the comment it answers
  norm TEXT NOT NULL DEFAULT ''        -- letters and digits only, to catch repeats
);
CREATE INDEX IF NOT EXISTS comments_shown ON comments (parent, status, id);
CREATE INDEX IF NOT EXISTS comments_norm ON comments (norm, ts);
CREATE TABLE IF NOT EXISTS rate (who TEXT NOT NULL, ts INTEGER NOT NULL, kind TEXT NOT NULL);   -- who: an address scrambled for one day
CREATE INDEX IF NOT EXISTS rate_who ON rate (who, kind, ts);
CREATE INDEX IF NOT EXISTS rate_kind ON rate (kind, ts);
CREATE TABLE IF NOT EXISTS reports (comment INTEGER NOT NULL, who TEXT NOT NULL, ts INTEGER NOT NULL, PRIMARY KEY (comment, who));
CREATE TABLE IF NOT EXISTS used (c TEXT PRIMARY KEY, ts INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS meta (k TEXT PRIMARY KEY, v TEXT NOT NULL);
