-- The public galaxy data (docs/BACKEND.md, Public galaxy data): what the VPS's swbfo-public timer pushes
-- to POST /api/public. Applied with: npx wrangler d1 migrations apply swbfo-accounts --remote

-- The documents: 'status' (who's online, by planet and side), 'factions' (the balance), 'leaderboards',
-- 'roster' (every profile's lowercase name, to find the ones that went away) and 'heartbeat' (the time
-- of the newest push, written every push; the others only when their body changed).
CREATE TABLE public_docs (
  key TEXT PRIMARY KEY,
  body TEXT NOT NULL,
  updated_at INTEGER NOT NULL           -- unix seconds
);

-- One public profile per character. lname is the lowercase name: lookups are case-insensitive, and
-- the primary key's index answers prefix searches.
CREATE TABLE public_characters (
  lname TEXT PRIMARY KEY,
  name TEXT NOT NULL,
  body TEXT NOT NULL,                   -- JSON
  updated_at INTEGER NOT NULL
);
