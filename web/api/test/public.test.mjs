// npm test (from web/api): the public galaxy data routes against a real SQLite (node:sqlite) behind a
// minimal D1 stand-in, with the migrations applied and a fake edge cache. Nothing here touches Cloudflare.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { DatabaseSync } from "node:sqlite";
import { beforeEach, test } from "node:test";

import { resetMemo, verdict } from "../src/guard.js";
import worker from "../src/index.js";

const TOKEN = "server-token-for-tests";

class Statement {
  constructor(db, sql, args = [], log) {
    Object.assign(this, { db, sql, args, log });
  }
  bind(...args) {
    return new Statement(this.db, this.sql, args, this.log);
  }
  async first() {
    this.log.push(this.sql);
    return this.db.prepare(this.sql).get(...this.args) ?? null;
  }
  async all() {
    this.log.push(this.sql);
    return { results: this.db.prepare(this.sql).all(...this.args) };
  }
  async run() {
    this.log.push(this.sql);
    const r = this.db.prepare(this.sql).run(...this.args);
    return { meta: { last_row_id: Number(r.lastInsertRowid), changes: Number(r.changes) } };
  }
}

class FakeD1 {
  constructor() {
    this.db = new DatabaseSync(":memory:");
    this.log = [];
    for (const file of ["0001_accounts.sql", "0002_public.sql"]) {
      this.db.exec(readFileSync(new URL(`../migrations/${file}`, import.meta.url), "utf8"));
    }
  }
  prepare(sql) {
    return new Statement(this.db, sql, [], this.log);
  }
  async batch(statements) {
    this.db.exec("BEGIN");
    try {
      const out = [];
      for (const s of statements) out.push(await s.run());
      this.db.exec("COMMIT");
      return out;
    } catch (e) {
      this.db.exec("ROLLBACK");
      throw e;
    }
  }
}

let env, clock, edge;

function openGuard(open = true, checked = clock) {
  const state = verdict({ rows_read: open ? 0 : 1e12, rows_written: 0, storage_bytes: 0 }, 0, checked);
  env.DB.db.prepare("INSERT OR REPLACE INTO guard_state (id, checked, verdict) VALUES (1, ?, ?)").run(checked, JSON.stringify(state));
  resetMemo();
}

beforeEach(() => {
  clock = 1_800_000_000_000;
  Date.now = () => clock;
  env = { DB: new FakeD1(), SERVER_TOKEN: TOKEN, SITE_URL: "https://swbfo.com" };
  edge = new Map();
  globalThis.caches = {
    default: {
      match: async (req) => edge.get(req.url)?.clone(),
      put: async (req, res) => void edge.set(req.url, res),
    },
  };
  openGuard();
});

const ctx = { waitUntil: () => {} };
const get = (path) => worker.fetch(new Request(`https://swbfo.com${path}`), env, ctx);
const push = (doc, token = TOKEN, raw) => worker.fetch(new Request("https://swbfo.com/api/public", {
  method: "POST",
  headers: token ? { Authorization: `Bearer ${token}` } : {},
  body: raw ?? JSON.stringify(doc),
}), env, ctx);

const profile = (name, extra = {}) => ({ name, species: "human", faction: "empire", level: 12, professions: [], ...extra });
const doc = (characters = [profile("Han_Solo"), profile("han_other"), profile("Leia")]) => ({
  generated: 1,
  status: { online: true, time: 1_800_000_000, players: 3, planets: [{ name: "Tatooine", players: 3 }] },
  factions: { characters: { empire: 3 }, active_7d: { empire: 2 } },
  leaderboards: [{ id: "level", title: "Highest profession level", unit: "level",
    entries: [{ name: "Han_Solo", faction: "empire", value: 12 }] }],
  characters,
});
const advance = (seconds) => { clock += seconds * 1000; };
const rows = (sql, ...args) => env.DB.db.prepare(sql).all(...args);

test("a push needs the server token", async () => {
  assert.equal((await push(doc(), null)).status, 401);
  assert.equal((await push(doc(), "wrong")).status, 401);
  assert.equal(rows("SELECT * FROM public_docs").length, 0);
});

test("a push is stored and served: status, leaderboards, a character in any case, a search", async () => {
  const res = await push(doc());
  assert.equal(res.status, 200);
  assert.deepEqual(await res.json(), { ok: true, profiles: 3, removed: 0 });

  const status = await (await get("/api/public/status")).json();
  assert.equal(status.online, true);
  assert.equal(status.status.players, 3);
  assert.deepEqual(status.factions.active_7d, { empire: 2 });

  const boards = await (await get("/api/public/leaderboards")).json();
  assert.equal(boards.boards[0].entries[0].name, "Han_Solo");

  const han = await get("/api/public/character?name=HAN_solo");
  assert.equal(han.status, 200);
  assert.equal((await han.json()).character.name, "Han_Solo");
  assert.equal((await get("/api/public/character?name=nobody")).status, 404);
  assert.equal((await get("/api/public/character")).status, 400);

  const found = await (await get("/api/public/characters?prefix=HAN")).json();
  assert.deepEqual(found.characters.map((c) => c.name), ["han_other", "Han_Solo"]);
  assert.equal(found.characters[0].level, 12);
  assert.deepEqual((await (await get("/api/public/characters?prefix=zz")).json()).characters, []);
});

test("search is capped at 20 and takes only a prefix, never a pattern", async () => {
  const many = Array.from({ length: 30 }, (_, i) => profile(`Pilot_${String(i).padStart(2, "0")}`));
  await push(doc([...many, profile("Zed")]));
  assert.equal((await (await get("/api/public/characters?prefix=pilot")).json()).characters.length, 20);
  assert.equal((await (await get("/api/public/characters?prefix=%25")).json()).characters.length, 0);
  assert.equal((await (await get("/api/public/characters?prefix=_")).json()).characters.length, 0);
});

test("a second push writes only the profiles that changed, and deletes the ones that went", async () => {
  await push(doc());
  const first = Object.fromEntries(rows("SELECT lname, updated_at FROM public_characters").map((r) => [r.lname, r.updated_at]));
  advance(120);
  const res = await push(doc([profile("Han_Solo", { level: 13 }), profile("han_other")]));  // Leia left
  assert.deepEqual(await res.json(), { ok: true, profiles: 2, removed: 1 });
  const after = Object.fromEntries(rows("SELECT lname, updated_at FROM public_characters").map((r) => [r.lname, r.updated_at]));
  assert.deepEqual(Object.keys(after).sort(), ["han_other", "han_solo"]);
  assert.equal(after.han_other, first.han_other);       // unchanged: not rewritten
  assert.equal(after.han_solo, first.han_solo + 120);   // changed: rewritten
  assert.equal(rows("SELECT body FROM public_characters WHERE lname = 'han_solo'")[0].body.includes('"level":13'), true);
  // The unchanged documents kept their time too, the heartbeat moved.
  const docs = Object.fromEntries(rows("SELECT key, updated_at FROM public_docs").map((r) => [r.key, r.updated_at]));
  assert.equal(docs.leaderboards, first.han_other);
  assert.equal(docs.heartbeat, first.han_other + 120);
});

test("pushes are limited: size, profile count, rate", async () => {
  assert.equal((await push(null, TOKEN, "x".repeat(1024 * 1024 + 1))).status, 413);
  assert.equal((await push(null, TOKEN, "not json")).status, 400);
  assert.equal((await push({ status: {} })).status, 400);
  const tooMany = Array.from({ length: 20001 }, (_, i) => ({ name: `c${i}` }));
  assert.equal((await push(doc(tooMany))).status, 413);
  assert.equal(rows("SELECT * FROM public_characters").length, 0);

  assert.equal((await push(doc())).status, 200);
  assert.equal((await push(doc())).status, 429);  // a second push at once
  advance(30);
  assert.equal((await push(doc())).status, 200);

  // The most allowed, 20,000 profiles, if they fit in a megabyte.
  advance(30);
  const most = Array.from({ length: 20000 }, (_, i) => ({ name: `c${i}`, level: 1 }));
  const res = await push(doc(most));
  assert.equal(res.status, 200);
  assert.equal(rows("SELECT COUNT(*) AS n FROM public_characters")[0].n, 20000);
});

test("bad profiles are skipped, and a duplicate name keeps the first", async () => {
  const res = await push(doc([profile("Ok_Name"), profile("ok_name", { level: 99 }), { name: "" }, { name: "x".repeat(41) },
    { name: "bad\nname" }, "nope", profile("big", { pad: "x".repeat(5000) })]));
  assert.deepEqual(await res.json(), { ok: true, profiles: 1, removed: 0 });
  assert.equal(JSON.parse(rows("SELECT body FROM public_characters")[0].body).level, 12);
});

test("offline when the newest push is old, or the server says it is down", async () => {
  await push(doc());
  assert.equal((await (await get("/api/public/status")).json()).online, true);
  edge.clear();
  advance(601);
  const old = await (await get("/api/public/status")).json();
  assert.equal(old.online, false);
  assert.equal(old.status, null);
  assert.ok(old.age >= 601);

  advance(30);
  await push({ ...doc(), status: { online: false } });
  edge.clear();
  const down = await (await get("/api/public/status")).json();
  assert.equal(down.online, false);
  assert.equal(down.status, null);
  assert.deepEqual(down.factions.active_7d, { empire: 2 });  // the balance still shows
});

test("no data yet answers empty, not an error", async () => {
  const status = await (await get("/api/public/status")).json();
  assert.deepEqual(status, { online: false, updated: null, age: null, status: null, factions: null });
  assert.deepEqual(await (await get("/api/public/leaderboards")).json(), { updated: null, boards: [] });
});

test("reads are cached for a minute: the second one doesn't touch D1", async () => {
  await push(doc());
  env.DB.log.length = 0;
  const a = await get("/api/public/status");
  const reads = env.DB.log.length;
  assert.equal(reads, 1);
  assert.equal(a.headers.get("Cache-Control"), "public, max-age=60");
  for (let i = 0; i < 5; i++) await get("/api/public/status");
  assert.equal(env.DB.log.length, reads);
  // A name is cached under its lowercase form, found or not.
  await get("/api/public/character?name=Leia");
  const afterFirst = env.DB.log.length;
  await get("/api/public/character?name=LEIA");
  await get("/api/public/character?name=ghost");
  const afterGhost = env.DB.log.length;
  await get("/api/public/character?name=Ghost");
  assert.equal(afterFirst, afterGhost - 1);
  assert.equal(env.DB.log.length, afterGhost);
});

test("the usage guard closes every public path, push included", async () => {
  await push(doc());
  openGuard(false);
  for (const path of ["/api/public/status", "/api/public/leaderboards", "/api/public/character?name=leia", "/api/public/characters?prefix=l"]) {
    assert.equal((await get(path)).status, 503, path);
  }
  const before = rows("SELECT COUNT(*) AS n FROM public_docs")[0].n;
  advance(60);
  assert.equal((await push(doc([profile("Leia", { level: 50 })]))).status, 503);
  assert.equal(rows("SELECT body FROM public_characters WHERE lname = 'leia'")[0].body.includes('"level":50'), false);
  assert.equal(rows("SELECT COUNT(*) AS n FROM public_docs")[0].n, before);

  // And with no fresh verdict at all (the cron's measurement failed for two hours).
  openGuard(true, clock - 3 * 3600 * 1000);
  assert.equal((await get("/api/public/status")).status, 503);
  assert.equal((await push(doc())).status, 503);
});

test("a D1 failure is a plain 500", async () => {
  await push(doc());
  advance(60);
  env.DB.batch = async () => { throw new Error("D1 went away"); };
  assert.equal((await push(doc([profile("Leia", { level: 77 })]))).status, 500);
});
