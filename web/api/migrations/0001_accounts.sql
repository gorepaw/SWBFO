-- Accounts (docs/BACKEND.md). Applied with: npx wrangler d1 migrations apply swbfo-accounts --remote

CREATE TABLE accounts (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  email TEXT NOT NULL UNIQUE COLLATE NOCASE,
  display_name TEXT NOT NULL UNIQUE COLLATE NOCASE,
  password_hash TEXT NOT NULL,          -- pbkdf2-sha256$<iterations>$<salt b64url>$<hash b64url>, of HMAC(pepper, password)
  created INTEGER NOT NULL,             -- unix seconds
  email_verified INTEGER NOT NULL DEFAULT 0,
  banned_until INTEGER NOT NULL DEFAULT 0,
  role TEXT NOT NULL DEFAULT 'player'   -- 'player' or 'admin' (set by hand)
);

-- Sign-ins: refresh tokens (stored as SHA-256), 30 days, rotated on use.
CREATE TABLE sessions (
  token_hash TEXT PRIMARY KEY,
  account_id INTEGER NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
  created INTEGER NOT NULL,
  expires INTEGER NOT NULL,
  label TEXT NOT NULL DEFAULT ''        -- 'launcher' or 'website'
);
CREATE INDEX sessions_account ON sessions(account_id);

-- Links sent by email (verify, reset), stored as SHA-256, single use, 1 hour.
CREATE TABLE email_tokens (
  token_hash TEXT PRIMARY KEY,
  account_id INTEGER NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
  kind TEXT NOT NULL,                   -- 'verify' or 'reset'
  expires INTEGER NOT NULL
);

-- Every email sent, for the monthly email budget (the usage guard).
CREATE TABLE email_log (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  sent_at INTEGER NOT NULL,
  kind TEXT NOT NULL
);
CREATE INDEX email_log_time ON email_log(sent_at);

-- Deleted accounts, for the game server to remove their characters.
CREATE TABLE deleted_accounts (
  account_id INTEGER PRIMARY KEY,
  deleted_at INTEGER NOT NULL
);

-- The usage guard's verdict (one row).
CREATE TABLE guard_state (
  id INTEGER PRIMARY KEY CHECK (id = 1),
  checked INTEGER NOT NULL,             -- unix ms
  verdict TEXT NOT NULL                 -- JSON
);
