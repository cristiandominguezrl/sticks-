-- The Sticks! fleet database (Cloudflare D1). One row per stick, keyed by its chip id, which never
-- changes and is the same id the stick's own app shows.
--
-- A stick's row holds two kinds of thing:
--   what the stick says about itself in its check-ins (firmware/src/fleet.h), and
--   what only its builder knows: its number, where it lives, who has it (the inventory).
-- Apply with: wrangler d1 execute sticks-fleet --remote --file=schema.sql   (safe to run again)

CREATE TABLE IF NOT EXISTS sticks (
  id TEXT PRIMARY KEY,
  -- the key this stick signs with, as first seen; a check-in signed with another key is refused
  pubkey TEXT,
  confirmed INTEGER NOT NULL DEFAULT 0,      -- 1 once its owner has said this stick and key are right
  conflict_key TEXT,                         -- another key that claimed to be this stick, and when
  conflict_at INTEGER,
  first_seen INTEGER,                        -- times are seconds since 1970, UTC
  last_seen INTEGER,
  checkins INTEGER NOT NULL DEFAULT 0,
  seq INTEGER NOT NULL DEFAULT 0,            -- the number of its latest check-in; an older one is refused

  -- from the latest check-in
  fw TEXT, channel TEXT, release INTEGER, rolled_back TEXT,
  slot INTEGER, grp TEXT, leds INTEGER,
  up INTEGER, rssi INTEGER, heap INTEGER, heap_min INTEGER,
  on_s INTEGER, lit_s INTEGER, fx_s INTEGER, song_s INTEGER, game_s INTEGER, desk_s INTEGER,
  starts_power INTEGER, starts_restart INTEGER, starts_crash INTEGER, starts_brownout INTEGER, starts_other INTEGER,
  last_start TEXT,
  -- where its internet connection comes out, to the nearest town (never an address)
  city TEXT, region TEXT, country TEXT, tz TEXT, lat REAL, lon REAL,

  -- the inventory
  number TEXT, name TEXT, kind TEXT, length_m REAL, lit_m REAL,
  place TEXT, for_place TEXT, keeper TEXT, status TEXT, built TEXT, note TEXT,
  parts TEXT,                                -- JSON list
  history TEXT                               -- JSON list of dated lines
);

CREATE TABLE IF NOT EXISTS places (
  id TEXT PRIMARY KEY,
  name TEXT NOT NULL,
  note TEXT,
  keeper TEXT,
  wants INTEGER,
  sort INTEGER NOT NULL DEFAULT 0
);

-- Every check-in, so hours and health can be drawn over time.
CREATE TABLE IF NOT EXISTS checkins (
  stick TEXT NOT NULL,
  at INTEGER NOT NULL,
  seq INTEGER NOT NULL,
  fw TEXT, slot INTEGER, grp TEXT,
  up INTEGER, rssi INTEGER, heap INTEGER, heap_min INTEGER,
  on_s INTEGER, lit_s INTEGER, fx_s INTEGER, song_s INTEGER, game_s INTEGER, desk_s INTEGER,
  starts INTEGER, unplanned INTEGER,
  city TEXT, country TEXT,
  PRIMARY KEY (stick, at)
) WITHOUT ROWID;

-- Things worth a line in a stick's story: first seen, new firmware, a crash, a move.
CREATE TABLE IF NOT EXISTS events (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  stick TEXT NOT NULL,
  at INTEGER NOT NULL,
  kind TEXT NOT NULL,
  detail TEXT
);
CREATE INDEX IF NOT EXISTS events_stick ON events (stick, at);

-- The whole fleet hour by hour (hours of UTC): what the sticks' check-ins in that hour added. A
-- check-in tells of the time since the one before it, so an hour's totals trail the clock by up to
-- one check-in. Kept for ever: this is what months of history are drawn from, and it stays small
-- (one row an hour) however many sticks there are.
CREATE TABLE IF NOT EXISTS hours (
  at INTEGER PRIMARY KEY,                    -- the hour's first second
  checkins INTEGER NOT NULL DEFAULT 0,
  sticks INTEGER NOT NULL DEFAULT 0,         -- different sticks heard from in the hour
  fresh INTEGER NOT NULL DEFAULT 0,          -- of those, heard from for the first time ever
  on_s INTEGER NOT NULL DEFAULT 0, lit_s INTEGER NOT NULL DEFAULT 0,
  fx_s INTEGER NOT NULL DEFAULT 0, song_s INTEGER NOT NULL DEFAULT 0, game_s INTEGER NOT NULL DEFAULT 0, desk_s INTEGER NOT NULL DEFAULT 0,
  -- starts, by cause
  power INTEGER NOT NULL DEFAULT 0, restart INTEGER NOT NULL DEFAULT 0, crash INTEGER NOT NULL DEFAULT 0, brownout INTEGER NOT NULL DEFAULT 0, other INTEGER NOT NULL DEFAULT 0
);

-- Each firmware version day by day (days of UTC): what the check-ins of sticks on it added that
-- day. `steady_s` is the powered time that passed with no restart nobody asked for (a crash, or a
-- start with no known cause; a power dip is counted apart, it is the supply's doing). `went_back`:
-- sticks that tried this version and returned to the one before by themselves; they say so for it,
-- since a version that does not stay up never checks in. One row a version a day, for ever.
CREATE TABLE IF NOT EXISTS fwdays (
  fw TEXT NOT NULL,
  day INTEGER NOT NULL,                      -- the day's first second
  checkins INTEGER NOT NULL DEFAULT 0,
  on_s INTEGER NOT NULL DEFAULT 0, steady_s INTEGER NOT NULL DEFAULT 0,
  crash INTEGER NOT NULL DEFAULT 0, brownout INTEGER NOT NULL DEFAULT 0, other INTEGER NOT NULL DEFAULT 0,
  went_back INTEGER NOT NULL DEFAULT 0,
  heap_low INTEGER,                          -- the lowest free memory any stick on it reported that day
  PRIMARY KEY (fw, day)
) WITHOUT ROWID;

-- Notes sent to the owner's phone (ntfy), newest last. `stick` is empty for a note about no one
-- stick. `sent` is 0 while the phone service has not taken it. The text names a stick by its
-- number only.
CREATE TABLE IF NOT EXISTS alerts (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  stick TEXT NOT NULL,
  at INTEGER NOT NULL,
  kind TEXT NOT NULL,                        -- crash, brownout, wentBack, memory, conflict, newStick, test
  level TEXT NOT NULL,                       -- high, normal, low
  title TEXT NOT NULL,
  body TEXT NOT NULL,
  sent INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS alerts_stick ON alerts (stick, kind, at);
CREATE INDEX IF NOT EXISTS alerts_waiting ON alerts (sent, at);

-- People who linked a stick to their Sticks! account: a copy of what the dashboard shows of them,
-- brought up to date when they use their account. Gone with their last stick or their account.
CREATE TABLE IF NOT EXISTS people (
  id TEXT PRIMARY KEY,                       -- the account's id
  email TEXT, name TEXT,
  since INTEGER NOT NULL
);

-- Which stick is linked to whom. An unlinked stick keeps its line with no person: that is how it
-- hears that it must stop reporting, and how a ticket used once stays used.
CREATE TABLE IF NOT EXISTS links (
  stick TEXT PRIMARY KEY,
  person TEXT,
  at INTEGER NOT NULL,                       -- since when (linked, or unlinked)
  share INTEGER NOT NULL DEFAULT 0,          -- 1: its owner lets it report to the dashboard
  slot INTEGER,                              -- its number when it was linked
  key TEXT NOT NULL,                         -- the key its last ticket was signed with
  ticket INTEGER NOT NULL                    -- that ticket's number; the next must be higher
);
CREATE INDEX IF NOT EXISTS links_person ON links (person);

-- How hard each stick's LEDs have worked (firmware 0.9.52 and later say so): its counters as they
-- stood at its last check-in of each day (days of UTC), over its whole life. The newest row is where
-- it stands now, and the rows before it say how fast it gets there.
CREATE TABLE IF NOT EXISTS wear (
  stick TEXT NOT NULL,
  day INTEGER NOT NULL,                      -- the day's first second
  on_s INTEGER NOT NULL, lit_s INTEGER NOT NULL,
  red_s INTEGER NOT NULL, green_s INTEGER NOT NULL, blue_s INTEGER NOT NULL,   -- seconds at full brightness each colour's work comes to
  zones TEXT NOT NULL,                       -- the same for eight equal parts of the strip, bottom first: JSON list
  levels TEXT NOT NULL,                      -- seconds lit, by how hard: under 10, 25, 50, 75 percent of what the supply allows, and above: JSON list
  PRIMARY KEY (stick, day)
) WITHOUT ROWID;

-- The places Sticks! is shared in, each with its short link sticks.party/go/<place> (go.js).
CREATE TABLE IF NOT EXISTS go_places (
  place TEXT PRIMARY KEY,
  label TEXT NOT NULL,
  since INTEGER NOT NULL
);
INSERT OR IGNORE INTO go_places (place, label, since) VALUES
  ('threads', 'Threads', 0), ('instagram', 'Instagram', 0), ('facebook', 'Facebook', 0), ('github', 'GitHub', 0);

-- How often, by day (of Pacific time), place and kind: 'home' (the link to the site), 'store' (the
-- link to the App Store), 'tap' (the site's App Store button; place 'site' when no link led there).
CREATE TABLE IF NOT EXISTS go_days (
  day TEXT NOT NULL,                         -- 2026-12-31
  place TEXT NOT NULL,
  kind TEXT NOT NULL,
  n INTEGER NOT NULL,
  PRIMARY KEY (day, place, kind)
) WITHOUT ROWID;

-- First downloads of the app by day, as Apple's daily report has them (apple.js).
CREATE TABLE IF NOT EXISTS app_days (
  day TEXT PRIMARY KEY,                      -- 2026-12-31
  n INTEGER NOT NULL
) WITHOUT ROWID;
