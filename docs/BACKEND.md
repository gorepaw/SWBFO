# Backend

**Status: sketch (2026-11-28). Nothing here is built yet.** This plans the first hosted version of the game: player accounts, a website, and game servers on a paid VPS. It follows [Distribution](DISTRIBUTION.md), which ships the client and its updates, and [Architecture](ARCHITECTURE.md#networking), which describes the target topology (world servers, instance servers, a backend owning all durable state).

## Where things stand

- **Identity is a typed name.** `Hello { name, ticket, team }` picks a saved character by name; there are no accounts or passwords. A hub's battle servers already admit only holders of a `ticket` the hub issued (`GameServer::admit`).
- **One process runs the galaxy.** `swbfo_server --galaxy` runs every planet as a `GameServer` in one process, sharing one `CharacterStore`; battles run in the same process.
- **State is SQLite** behind `core::CharacterStore` (`persistence.h`: characters, items, loadouts, quests, professions, materials, presets, reputation, telemetry). WAL mode, characters saved in batches every 10 s, economy changes written immediately from about 11 call sites on the tick thread.
- **Costs are measured** ([Server audit](SERVER_AUDIT.md)): an idle planet costs 0.6% of a core; 16 players in Mos Eisley cost 1.3 ms of a 33 ms tick; Tatooine with seven towns is about 217 MB; snapshots are **about 220 KB/s per client** in a crowd, because they're still full states.
- **The client doesn't learn why it can't connect** on a version mismatch: packets with another `protocol_version` are dropped.
- **The server has never been built on Linux.** `core/net/udp.cpp` has a POSIX branch; `server/main.cpp` has Windows-only bits.
- **Release infrastructure exists**: one Cloudflare Worker, R2 buckets, Ed25519-signed manifests, a launcher that updates itself and the game.

## Goal of the first hosted version

An **open alpha**: anyone can make an account and play on one server, one galaxy, with characters that persist and can't be duplicated or lost, a website to sign in and download, and an operator (the developer) who can deploy, back up, restore and ban without logging into a database by hand. Because sign-up is open, the server has a player cap with a login queue, and the alpha label stays until persistence and moderation have held up under strangers.

Out of scope for now: multiple shards, zone handoff between processes, paid anything (the project is non-commercial: no paid access, no donations tied to access, hosting paid by the developer).

## Shape

```
  Player's PC                         Cloudflare (free plan)                   VPS (paid)
  ───────────                         ──────────────────────                   ──────────
  launcher ── sign in, server list ──▶ Worker  /api/*  ──── D1 (accounts)
     │                                  │      /public, /private (updates; exists)
     │                                  └──── Pages (website)   Turnstile, Email
     │  join token (signed, 10 min)
     ▼
  game ──────────── UDP 7777 ─────────────────────────────────────────▶ swbfo_server --galaxy
                                                                          battle servers
                                                                          Postgres (characters)
                                                                          backups ──▶ R2 swbfo-backups
```

The split is deliberate: **everything about accounts lives on Cloudflare; everything about characters lives on the VPS**, and they're joined by a signed token, not a network call. The website and sign-in stay up when the game server is down or being redeployed, and the game server never needs to reach the account database while a player joins.

## Accounts and sign-in

- **Accounts live in D1**, served by the existing Worker under `/api/` (the update routes stay as they are). Tables `accounts(id, email, password_hash, display_name, created, email_verified, banned_until, role)`, `sessions` (refresh tokens, hashed), `email_tokens` (verification and reset links, hashed, single use, 1 hour).
- **Sign-up on the website**: email, display name (unique, filtered), password. A [Turnstile](https://developers.cloudflare.com/turnstile/) check, then a verification email (Cloudflare Email Service, sending from the project's domain). An account can't join a server until its email is verified.
- **Passwords** are hashed with PBKDF2-SHA256 at 100,000 iterations (the most Workers' WebCrypto allows) over HMAC-SHA256(pepper, password), with a per-account salt. The pepper is a Worker secret, never in the database, so a copied database alone can't be brute-forced. (Argon2id was the plan, but Workers can't compile WebAssembly from bundled bytes.) Minimum length 10, checked against a list of common passwords; no other composition rules.
- **Password reset** by emailed link; it revokes every session. Changing the email address confirms with both the old and the new address.
- **Abuse limits for open sign-up**: Turnstile on sign-up, sign-in and reset; per-address and per-account rate limits on sign-in (lockout grows after failures); one account per verified email; a blocklist of disposable email domains; a server player cap with a login queue. A ban is on the account; repeat offenders get their email domain or address range reviewed by hand.
- **The launcher signs in** with email and password over HTTPS (`POST /api/auth/login`) and keeps a **refresh token** (random, stored hashed in D1, revocable, 30 days, rotated on use) in `state/`, encrypted with Windows DPAPI. "Sign out everywhere" on the website revokes them all.
- **Two-factor (TOTP)**: required for admin accounts from the start; optional for players later.
- **Joining a server**: the launcher trades the refresh token for a **join token**: `{account_id, display_name, role, server_id, expires (10 min), nonce}`, signed with Ed25519 by the Worker. It passes it to the game on the command line (or a one-shot file), and the game sends it in `Hello`.
- **The game server verifies the token offline** with the Worker's public key (the same Monocypher code the launcher uses), checks `server_id` and expiry, and remembers nonces until expiry so a token can't be replayed. No call to Cloudflare on join.
- **Bans** take effect within a token's lifetime: the server pulls `/api/bans` every minute (signed list) and kicks anyone on it; the Worker refuses new join tokens at once.
- **Account deletion** (GDPR-style, and simply decent): the website deletes the account in D1 and queues its id; the VPS pulls `/api/deleted` and removes that account's characters.
- **Admin role**: `role = admin` in the token unlocks server-side operator commands (kick, ban, teleport, give), so moderation happens in game, not in SQL.

Protocol change: `Hello` gains `join_token` and `character_id` (a character chosen from the account's list, which the server sends after verifying), and `name` stops being identity. Local and LAN play keep working without tokens: a server started without `--auth <public key>` accepts names as today.

## Characters and durable state (Postgres)

- **`PostgresCharacterStore`** implements `core::CharacterStore` (as `SqliteCharacterStore` does), via libpq. Gameplay code doesn't change. Characters gain an `account_id`; names become unique per galaxy, not identity.
- **Write-behind queue first** (the [audit](SERVER_AUDIT.md#persistence)'s recommendation): the ~11 immediate economy writes go into a queue flushed on a worker thread in batches, in order, every 250 ms or so. With Postgres a round trip per credit change on the tick thread would stall ticks. Build and test it against SQLite before Postgres.
- **No duplication, no loss**:
  - Economy changes that move value between characters (trades, bazaar, bank, bounties) are **one transaction** each, not two independent writes.
  - A character is **leased** to one server process at a time (`characters.owner_server`, `lease_expires`, renewed every save). A second server refuses to load it while the lease is live. This matters once battles or planets run in separate processes.
  - On shutdown, every character saves and its lease is released; on crash, leases expire in 60 s.
- **Telemetry** (match records) moves to Postgres as well, in its own schema.
- **Migrations**: numbered SQL files in `server/migrations/`, applied at server start inside a transaction, recorded in `schema_version`.
- **Why Postgres and not SQLite on the VPS**: SQLite would do for one process. Postgres is for several processes sharing state (battle servers out of process, planets split later), point-in-time recovery, and inspecting a live database safely. If the alpha stays one process, SQLite + the write-behind queue + nightly backups is an acceptable first step; the interface makes the switch later a swap, not a rewrite.

## Game servers on the VPS

- **Linux.** The server, core and tools build with GCC 15 (Ubuntu 26.04) and GCC 14 (Ubuntu 24.04) and pass all 39 tests (2026-11-28). The [server audit](SERVER_AUDIT.md)'s load test (Tatooine hub, 16 bots) runs at 1.1 ms a tick, 14% of a core including the bots, and 254 MB; the whole galaxy (10 planets) idles at 0.2 ms a tick in 1.5 GB. `.github/workflows/linux.yml` builds and tests every push (GCC 14 on GitHub's Ubuntu 24.04 runner). The game server handles SIGTERM by warning everyone in global chat ("Server restarting in 10 seconds", then 5, then "now"; `--shutdown-warning <s>`, at once when no one is online or on a second signal), then saving everyone, so `systemctl stop` and a deploy's restart are safe.
- **Running now (2026-11-28)**: a Contabo VPS (US East; 8 vCPU, 24 GB, 600 Mbit/s, unlimited traffic; Ubuntu 24.04), set up as follows. The server is built on the VPS from a `git archive` of the repo with GCC 14 (a binary built on a newer Ubuntu needs a newer C library).
  - Logins: SSH keys only, as `ops` (sudo); root and passwords refused. Firewall: SSH from anywhere, game UDP 7777-7899 from anywhere (accounts and join tokens gate entry), plus all UDP from the developer's address for test ports. Unattended security updates.
  - `/opt/swbfo/bin/swbfo_server`, `/opt/swbfo/game` (the repo's `game/` without tests, plus the 920 MB of `imported_assets` the server reads: heightfields, collision, water, terrain holes, town data, battlefields, items; checked with `strace` that it opens nothing else), the database in `/var/lib/swbfo`. Everything there is owned by root except the database: the server runs as the no-login `swbfo` user, sandboxed by systemd.
  - Units in [`server/deploy/`](../server/deploy): `swbfo-galaxy.service` (the whole galaxy on UDP 7777), `swbfo-backup.service` + `.timer` (below).
  - `swbfo_probe <address:port> --bake <prefix>` joins as a player and reports what it saw. From the developer's connection: joined in 80 ms, 77 ms round trip, 344 snapshots in 12 s, no corrections.
- **Server data**: the server needs terrain bakes, collision, hub and battlefield data, and item exports, all derived from Battlefront II and Galaxies files. It's the developer's own extraction on the developer's own server, never served to players. It goes up through a third update channel, **`server`** (private bucket, its own token), with the same manifests and blobs, applied by a small headless `swbfo_update` command (the launcher's update code without the UI). The server channel holds only what the server reads (no textures, meshes or audio: a fraction of the 5 GB).
- **Processes**: `systemd` runs `swbfo-galaxy.service` (restart on failure, `LimitNOFILE`, its own user). Battle servers move out of the hub's process ([audit](SERVER_AUDIT.md#whats-left-recommended-next-steps), step 5): the hub launches `swbfo_server --battlefield ... --ticket-key ...` children on a port range and reaps them.
- **One loop, bots aside** (done, 2026-11-28): every planet, hub and battle server ticks in the one loop of `swbfo_server --galaxy`, which catches up at most 0.25 s, so any slow pass pulls every player back. Battles' bots planned their routes in it: passes of 100-500 ms all match long and 3.7 s at a battle's start (the first player online felt it in a warmup). Each battle's bots now run on their own thread at 120 updates a second (`HubNetwork::independent_links`; they talk to their server over UDP like players), and a battlefield's setup and world load in the background. A battle's bots take 0.5-0.7 of a core: on the 8-core VPS that bounds concurrent battles before anything else does. The log says `slow pass: ... ms (...)` with what took it, and `battle N perf:` every 10 s; `swbfo_probe --queue 0 --battlefields battlefields` plays a battle and counts corrections.
- **Packed snapshots** (done, 2026-11-28): each snapshot is encoded as before, then deflated (zlib, level 1) with the newest snapshot the client holds (`InputBatch::snapshot_ack`) as the preset dictionary (`PackedSnapshot`, `core/net/pack.h`). The audit's load test (Tatooine hub, 16 bots): 4,360 KB/s out became 270-300 KB/s, about 18 KB/s per player; the largest snapshot 12.1 KB became 1.1-2.4 KB (one or two frames); a tick 1.6 ms became 2.3 ms (about 0.05 ms per player per tick). 200 players at once would be about 28 Mbit/s. Past about 200, pack on worker threads.
- **Datagrams under the path MTU** (done, 2026-11-28). Snapshots (about 8 KB) and the `Welcome` (31 KB) used to go out as single UDP datagrams that IP split into 1,500-byte fragments, which some routers, NATs and mobile networks drop (WSL 2's NAT drops them all; it couldn't join at all). `UdpLink` now sends every message as frames of at most 1,200 bytes, numbered parts of larger ones reassembled on arrival (`core/net/udp.h`). From WSL the hosted server is now joined in 0.3 s.
- **A fixed port range** (done): `swbfo_server --ports 7778-7899`; the first planet stays on 7777. The firewall opens 7777-7899 when the game is public.
- **Version gate**: client and server share `protocol_version`. Add a version-neutral first exchange (a fixed-layout `Hello` header the server always parses) so an outdated client is told "update your game" instead of timing out. Releases publish the `server` channel and restart the server first, then publish `stable`; the launcher's update runs before play, so players are rarely behind.

## Joining a server

- **Server list**: each server posts a heartbeat to `/api/servers/heartbeat` every 30 s (name, address, players, version, uptime; signed with a per-server secret). The launcher shows the list; one server during the alpha, so it can simply be "Play".
- **Connect**: the launcher gets a join token for that server and starts `SWBFO.exe --connect <address> --token-file <file>`. The game's main menu keeps local play and direct connect (for LAN and testing).

## Website

- **Cloudflare Pages**, a static site built from `web/` in the repo (plain HTML/CSS or a small static generator; no framework needed). Pages: home (what it is, the legal notes: unofficial, non-commercial, bring your own games), download (the `stable` bootstrap zip from the public bucket), patch notes (generated from release manifests plus a short changelog per version), server status (from the heartbeats), and account pages: sign up, sign in, verify email, reset password, your characters, sign out everywhere, delete account.
- **Account pages** use a session cookie set by the Worker (HttpOnly, Secure, SameSite=Lax), which is why the site and the API should share a domain.

## Operations

- **Backups** (running): nightly at 09:30 UTC, [`swbfo-backup.sh`](../server/deploy/swbfo-backup.sh) takes SQLite's online backup, checks its integrity, compresses it and uploads it through the update Worker's `/backups` route to the `swbfo-backups` bucket: `daily/` kept 30 days, Sundays also `weekly/` kept 180 (bucket lifecycle rules). The server's token can only add backups, never read, replace or delete them; listing and downloading take the publish token. A first drill: downloaded through the Worker, decompressed, integrity `ok`, every table and character there. With Postgres the script switches to `pg_dump`. **Before the alpha, a full drill**: start a server on a restored backup.
- **Deploys**: `tools/release/deploy_server.sh`: publish the `server` channel, announce a restart in game (a server message, 5 minutes), save everyone, stop, `swbfo_update`, start, check the heartbeat. Rolling back is republishing the previous version.
- **Monitoring**: the server's perf line goes to the systemd journal; the heartbeat carries tick time and player count; a Worker cron alerts (an email to the operator) when a heartbeat is 2 minutes late or tick time passes 50% of budget.
- **Email in**: Cloudflare Email Routing on swbfo.com (enabled 2026-12-17), a catch-all forwarding every address (support@, security@, press@...) to the owner's one inbox. Set with `wrangler email routing` (wrangler's OAuth has email_routing:write). The owner may move swbfo.com to Purelymail like their other domains; then routing is disabled and the root MX/SPF/DKIM become Purelymail's, keeping the `cf-bounce` records that sending uses.
- **Logs and privacy**: keep IP addresses only in short-lived logs (7 days) for abuse handling; keep no more personal data than an email address and display name. A short privacy page on the website says what's kept and how to delete it.
- **Access**: SSH keys only, no passwords; a firewall allowing SSH (from the developer) and the game's UDP ports; Postgres listens only on localhost.

## Security notes

- **The server already owns all game state**, which closes most cheating: clients send inputs, never results.
- **UDP amplification** (done): server sockets answer a frame without its address's cookie (SipHash of the address under a random per-socket key) only with a 16-byte challenge, never larger than what came in; clients send the cookie back on everything after. A spoofed address gets nothing big. Rate limits per address are still to add.
- **Session hijacking**: packets aren't authenticated after the handshake, so someone on the path could inject inputs. Later: a session key from the handshake and a short MAC on every packet. Acceptable for a closed alpha.
- **DDoS**: Cloudflare can't sit in front of game UDP on the free plan, so choose a VPS host with network-level DDoS filtering for UDP.
- **Secrets**: the Worker's signing key for join tokens is a Worker secret; its public key is in the server's config. Separate from the release signing key, which stays offline.

## Costs (approximate; check current prices when ordering)

**Rule: an outage beats an excess charge.** Every metered service has a hardcoded budget below what the plan includes, enforced on our side, failing closed:

- **Workers requests and CPU**: Cloudflare Spend Management, a $0.01 overage limit with *Block usage* on (Workers and Durable Objects). Over it, every Worker on the account is refused (error 1103) until the next billing period. The limit is account-wide, so the account's other projects count too.
- **R2** (not covered by Spend Management): the update Worker's usage guard (`tools/release/worker/src/guard.js`). Every 10 minutes it asks the GraphQL Analytics API for the account's R2 usage over the last 31 days, every bucket included; uploads and backups stop at 8 GB stored or 800,000 Class A operations, downloads at 8,000,000 Class B (80% of the free allowance); no fresh verdict (two hours) closes everything. `publish.py` checks `/guard` and refuses an upload that would cross a budget. Its own reads and writes are a few thousand a month.
- **Workers Logs**: 1% sampling, far below the included events even at the request cap.
- **D1, email** (with accounts): budgets in the same change that adds them.
- **The VPS** is a fixed price with unlimited traffic.

| Item | Cost |
|---|---|
| Domain | about $10–15 a year |
| Cloudflare (Workers, D1, Pages, R2, Email, Turnstile) | Workers Paid, $5 a month (needed for password hashing; also lifts the request budget); the rest within free tiers |
| VPS: Contabo, 8 vCPU, 24 GB, unlimited traffic | about $22 a month |
| Code signing for the launcher (optional) | about $10 a month |

## Milestones

1. **Server on Linux.** Done: builds and passes the tests on Linux; CI job. Still to do: headless `swbfo_update`; `server` channel.
2. **Write-behind persistence.** The queue in front of `CharacterStore`, on SQLite; trades as single transactions; tests that kill the server mid-trade and check nothing is lost or duplicated.
3. **Packed snapshots.** Done: about 18 KB/s per player instead of 270.
4. **Accounts.** Done (2026-11-28): `web/api` on swbfo.com/api (D1 `swbfo-accounts`, email from noreply@swbfo.com, Turnstile, rate limits, the usage guard); join tokens (`core/auth.h`, protocol 65); the hosted server runs with `--auth`; the launcher signs in and plays online; deleted accounts' characters are removed nightly (`swbfo-account-cleanup`). Checked end to end against the live services: a token from the API joins the VPS, none or a reused one is refused, and a deleted account's character goes. Still to do: admin TOTP, bans pushed to the server, a character picker by account.
5. **Postgres.** `PostgresCharacterStore`, migrations, leases; the same persistence tests against both stores.
6. **Website.** Done: `web/site`, served by the API Worker as static assets on swbfo.com: home, download (`SWBFO-Setup.exe`, copied in at release), account pages, reset, privacy. Still to do: patch notes, server status.
7. **VPS.** Done: ordered, hardened, systemd units, backups and a first restore drill, the deploy script, the UDP handshake challenge. Still to do: monitoring (heartbeats, alerts), battle servers in their own processes (their bots already have threads of their own), a full restore drill.
8. **Open alpha.** Open sign-in with a low player cap; watch the perf line, bandwidth and the database; fix; raise the cap.

Milestones 1–3 need no accounts, domain or money and are useful on their own (Linux CI, safer saves, a cheaper server), so they can start any time.

## Decisions

Made (2026-11-28):

- **Accounts: the project's own**, email and password, with email verification. No third-party sign-in.
- **Sign-up: open**, with a player cap, a login queue and the abuse limits above.
- **Domain: swbfo.com.** The website and account pages should say plainly that it's an unofficial, non-commercial fan project.
- **VPS: Contabo, US East** (8 vCPU, 24 GB, 600 Mbit/s, unlimited traffic). OVHcloud's US VPSes were out of stock; Hetzner's US prices nearly tripled in 2026, and pay-per-gigabyte hosts (Vultr, DigitalOcean, Linode) cost the most as players grow. Contabo shares CPUs more and its DDoS filtering is basic; the galaxy uses a sliver of one core, and the server is one binary, its data and a database, so moving hosts is easy.

Open:

- **SQLite or Postgres for the alpha** (Postgres recommended if battles move out of process for the alpha; SQLite acceptable if not).
