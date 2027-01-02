-- RoN-Fix log service: one row per uploaded log piece, names and ids already replaced with codes.
CREATE TABLE IF NOT EXISTS uploads (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  received TEXT NOT NULL DEFAULT (datetime('now')),
  install TEXT NOT NULL,      -- random code of one RoN-Fix install (ronfix\install-id.txt)
  release INTEGER NOT NULL,   -- RoN-Fix release number
  file TEXT NOT NULL,         -- ronfix-net.log / ronfix-update.log / ronfix-sound.log
  offset INTEGER NOT NULL,    -- where in that file this piece starts
  bytes INTEGER NOT NULL,
  body TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS uploads_install_received ON uploads (install, received);
CREATE INDEX IF NOT EXISTS uploads_received ON uploads (received);

-- A player's problem report (IRoN 2.5.5 on), sent by one click: its number is what the player gets to see. Names and ids are codes here too.
CREATE TABLE IF NOT EXISTS reports (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  received TEXT NOT NULL DEFAULT (datetime('now')),
  install TEXT NOT NULL,      -- a code made from the install code, not the one in uploads: the two cannot be put together
  release INTEGER NOT NULL,
  key TEXT NOT NULL UNIQUE,   -- the report's own random code: sent twice, it is stored once
  kind TEXT NOT NULL,         -- lag / crash / freeze / sync / look / other
  origin TEXT NOT NULL,       -- menu / app / crash (asked after one) / restore (IRoN was taken out)
  happened TEXT NOT NULL      -- the player's clock and what it was, or unknown
);
CREATE INDEX IF NOT EXISTS reports_received ON reports (received);
CREATE TABLE IF NOT EXISTS report_parts (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  report INTEGER NOT NULL,
  file TEXT NOT NULL,         -- said.txt (the player's words) / pc.txt / crash.txt / settings.txt / ronfix-net.log ...: REPORT_FILES in src/index.js
  offset INTEGER NOT NULL,
  bytes INTEGER NOT NULL,     -- as text, before it was packed
  packed TEXT NOT NULL        -- gzip, then base64
);
CREATE INDEX IF NOT EXISTS report_parts_report ON report_parts (report);
