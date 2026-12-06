-- Schema for the optional accounts module (PostgreSQL 13+). Not used by the in-memory adapters.
-- Apply with: psql "$DATABASE_URL" -v ON_ERROR_STOP=1 -f server/migrations/001_player_accounts.sql
BEGIN;

CREATE TABLE IF NOT EXISTS players (
  id            uuid PRIMARY KEY DEFAULT gen_random_uuid(),
  username      text NOT NULL CHECK (char_length(username) BETWEEN 3 AND 24),
  email         text NOT NULL CHECK (char_length(email) <= 254),
  password_hash text NOT NULL,
  created_at    timestamptz NOT NULL DEFAULT now()
);
CREATE UNIQUE INDEX IF NOT EXISTS players_username_lower_key ON players (lower(username));
CREATE UNIQUE INDEX IF NOT EXISTS players_email_lower_key    ON players (lower(email));

-- Only a hash of the session token is stored; the CSRF token is bound to the session (SEC-05, SEC-06).
CREATE TABLE IF NOT EXISTS sessions (
  token_hash text PRIMARY KEY,
  csrf_token text NOT NULL,
  player_id  uuid NOT NULL REFERENCES players (id) ON DELETE CASCADE,
  created_at timestamptz NOT NULL DEFAULT now(),
  expires_at timestamptz NOT NULL
);
CREATE INDEX IF NOT EXISTS sessions_expires_at_idx ON sessions (expires_at);
CREATE INDEX IF NOT EXISTS sessions_player_id_idx  ON sessions (player_id);

COMMIT;
