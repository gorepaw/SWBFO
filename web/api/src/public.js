// The public galaxy data (docs/BACKEND.md, "Public galaxy data"): the game server's export is pushed
// here every two minutes and read by the website's galaxy and character pages.
//
//   POST /api/public                        (SERVER_TOKEN)  the export: {status, factions, leaderboards, characters}
//   GET  /api/public/status                                 {online, updated, age, status, factions}
//   GET  /api/public/leaderboards                           {updated, boards}
//   GET  /api/public/character?name=                        {character}  (exact name, any case)
//   GET  /api/public/characters?prefix=                     {characters: [{name, faction, level}]}  (at most 20)
//
// Every route runs behind the usage guard (index.js: a closed guard answers 503 before any of this
// runs). Reads are cached at the edge for a minute, so D1 is read at most once a minute per distinct
// URL; a push writes only the rows whose body changed.

export const MAX_BODY_BYTES = 1024 * 1024;
export const MAX_PROFILES = 20000;
export const MIN_PUSH_GAP = 20;        // seconds between pushes: a runaway sender is refused
export const OFFLINE_AFTER = 600;      // seconds without a push: the galaxy is offline
export const CACHE_SECONDS = 60;
export const MAX_SEARCH = 20;
const MAX_PROFILE_BYTES = 4096;
const MAX_NAME = 40;
const CHUNK = 100;                     // profiles per statement (json_each: one bound parameter)

const encoder = new TextEncoder();
const bytes = (text) => encoder.encode(text).length;
const now = () => Math.floor(Date.now() / 1000);
const lower = (name) => name.toLowerCase();
const validName = (name) => typeof name === "string" && name.length >= 1 && name.length <= MAX_NAME && !/[\u0000-\u001f\u007f]/.test(name);

const UPSERT_DOC = "INSERT INTO public_docs (key, body, updated_at) VALUES (?, ?, ?) " +
  "ON CONFLICT (key) DO UPDATE SET body = excluded.body, updated_at = excluded.updated_at WHERE public_docs.body <> excluded.body";
const UPSERT_HEARTBEAT = "INSERT INTO public_docs (key, body, updated_at) VALUES ('heartbeat', '', ?) " +
  "ON CONFLICT (key) DO UPDATE SET updated_at = excluded.updated_at";
// (WHERE true: SQLite reads "SELECT ... ON CONFLICT" as a join clause without it.)
const UPSERT_PROFILES = "INSERT INTO public_characters (lname, name, body, updated_at) " +
  "SELECT json_extract(value, '$.l'), json_extract(value, '$.n'), json_extract(value, '$.b'), ?2 FROM json_each(?1) WHERE true " +
  "ON CONFLICT (lname) DO UPDATE SET name = excluded.name, body = excluded.body, updated_at = excluded.updated_at " +
  "WHERE public_characters.body <> excluded.body";
const DELETE_PROFILES = "DELETE FROM public_characters WHERE lname IN (SELECT value FROM json_each(?))";

function chunks(list, size) {
  const out = [];
  for (let i = 0; i < list.length; i += size) out.push(list.slice(i, i + size));
  return out;
}

export function publicRoutes({ Refusal, json, constantTimeEqual, limited }) {
  function serverAuth(request, env) {
    const h = request.headers.get("Authorization") || "";
    if (!env.SERVER_TOKEN || !constantTimeEqual(h.startsWith("Bearer ") ? h.slice(7) : "", env.SERVER_TOKEN)) {
      throw new Refusal(401, "unauthorized");
    }
  }

  // The checked, normalized push: the documents as text, and the profiles by lowercase name.
  function parsePush(text) {
    let doc;
    try {
      doc = JSON.parse(text);
    } catch {
      throw new Refusal(400, "not JSON");
    }
    const object = (v) => v !== null && typeof v === "object" && !Array.isArray(v);
    if (!object(doc) || !object(doc.status) || !object(doc.factions) || !Array.isArray(doc.leaderboards) ||
        !Array.isArray(doc.characters)) {
      throw new Refusal(400, "expected {status, factions, leaderboards, characters}");
    }
    if (doc.characters.length > MAX_PROFILES) throw new Refusal(413, `more than ${MAX_PROFILES} profiles`);
    if (doc.leaderboards.length > 30) throw new Refusal(400, "too many leaderboards");
    const docs = {
      status: JSON.stringify(doc.status),
      factions: JSON.stringify(doc.factions),
      leaderboards: JSON.stringify(doc.leaderboards),
    };
    if (bytes(docs.status) > 64 * 1024 || bytes(docs.factions) > 4096) throw new Refusal(400, "status or factions too large");
    const profiles = new Map();
    for (const profile of doc.characters) {
      if (!object(profile) || !validName(profile.name)) continue;
      const body = JSON.stringify(profile);
      if (bytes(body) > MAX_PROFILE_BYTES) continue;
      const lname = lower(profile.name);
      if (!profiles.has(lname)) profiles.set(lname, { l: lname, n: profile.name, b: body });
    }
    return { docs, profiles };
  }

  // The production path is one atomic D1 batch: the documents whose body changed, the profiles whose
  // body changed, and the profiles that went away (against the last push's roster).
  async function push(request, env) {
    serverAuth(request, env);
    const declared = Number(request.headers.get("Content-Length") || 0);
    if (declared > MAX_BODY_BYTES) throw new Refusal(413, "body over 1 MB");
    const buffer = await request.arrayBuffer();
    if (buffer.byteLength > MAX_BODY_BYTES) throw new Refusal(413, "body over 1 MB");
    const { docs, profiles } = parsePush(new TextDecoder().decode(buffer));

    const t = now();
    const { results: previous } = await env.DB.prepare(
      "SELECT key, body, updated_at FROM public_docs WHERE key IN ('roster', 'heartbeat')").all();
    const old = new Map(previous.map((r) => [r.key, r]));
    const beat = old.get("heartbeat");
    if (beat && t - beat.updated_at < MIN_PUSH_GAP) throw new Refusal(429, "pushed too soon: wait a moment");

    const roster = [...profiles.keys()].sort();
    let before = [];
    try {
      before = old.has("roster") ? JSON.parse(old.get("roster").body) : [];
    } catch {
      before = [];
    }
    const kept = new Set(roster);
    const gone = before.filter((l) => !kept.has(l));

    const statements = [];
    for (const [key, body] of Object.entries({ ...docs, roster: JSON.stringify(roster) })) {
      statements.push(env.DB.prepare(UPSERT_DOC).bind(key, body, t));
    }
    statements.push(env.DB.prepare(UPSERT_HEARTBEAT).bind(t));
    for (const group of chunks([...profiles.values()], CHUNK)) {
      statements.push(env.DB.prepare(UPSERT_PROFILES).bind(JSON.stringify(group), t));
    }
    for (const group of chunks(gone, CHUNK)) {
      statements.push(env.DB.prepare(DELETE_PROFILES).bind(JSON.stringify(group)));
    }
    await env.DB.batch(statements);
    return json(200, { ok: true, profiles: profiles.size, removed: gone.length });
  }

  // Serves a GET from the edge cache for CACHE_SECONDS; on a miss `produce` reads D1.
  async function cached(request, ctx, key, produce) {
    const cache = typeof caches !== "undefined" ? caches.default : null;
    const cacheKey = new Request(new URL(key, request.url).toString(), { method: "GET" });
    if (cache) {
      const hit = await cache.match(cacheKey);
      if (hit) return hit;
    }
    const response = await produce();
    if (cache && (response.status === 200 || response.status === 404)) {
      response.headers.set("Cache-Control", `public, max-age=${CACHE_SECONDS}`);
      const put = cache.put(cacheKey, response.clone());
      if (ctx?.waitUntil) ctx.waitUntil(put);
      else await put;
    }
    return response;
  }

  const ip = (request) => request.headers.get("CF-Connecting-IP") || "unknown";

  return {
    "POST /api/public": push,

    async "GET /api/public/status"(request, env, _guard, ctx) {
      return cached(request, ctx, "/api/public/status", async () => {
        const { results } = await env.DB.prepare(
          "SELECT key, body, updated_at FROM public_docs WHERE key IN ('status', 'factions', 'heartbeat')").all();
        const rows = new Map(results.map((r) => [r.key, r]));
        const beat = rows.get("heartbeat")?.updated_at ?? null;
        const age = beat === null ? null : now() - beat;
        const status = rows.has("status") ? JSON.parse(rows.get("status").body) : null;
        const online = age !== null && age <= OFFLINE_AFTER && status?.online === true;
        return json(200, {
          online,
          updated: beat,
          age,
          status: online ? status : null,
          factions: rows.has("factions") ? JSON.parse(rows.get("factions").body) : null,
        });
      });
    },

    async "GET /api/public/leaderboards"(request, env, _guard, ctx) {
      return cached(request, ctx, "/api/public/leaderboards", async () => {
        const row = await env.DB.prepare("SELECT body, updated_at FROM public_docs WHERE key = 'leaderboards'").first();
        return json(200, { updated: row?.updated_at ?? null, boards: row ? JSON.parse(row.body) : [] });
      });
    },

    async "GET /api/public/character"(request, env, _guard, ctx) {
      const name = new URL(request.url).searchParams.get("name") || "";
      if (!validName(name)) throw new Refusal(400, "give a character name");
      const lname = lower(name);
      return cached(request, ctx, `/api/public/character?name=${encodeURIComponent(lname)}`, async () => {
        await limited(env.PUBLIC_LIMIT, ip(request));
        const row = await env.DB.prepare("SELECT body, updated_at FROM public_characters WHERE lname = ?").bind(lname).first();
        if (!row) return json(404, { error: "no such character" });
        return json(200, { updated: row.updated_at, character: JSON.parse(row.body) });
      });
    },

    async "GET /api/public/characters"(request, env, _guard, ctx) {
      const prefix = lower(new URL(request.url).searchParams.get("prefix") || "");
      if (!validName(prefix)) throw new Refusal(400, "give the start of a name");
      return cached(request, ctx, `/api/public/characters?prefix=${encodeURIComponent(prefix)}`, async () => {
        await limited(env.PUBLIC_LIMIT, ip(request));
        // The primary key's index answers a range; ￿ sorts after any character of a name.
        const { results } = await env.DB.prepare(
          "SELECT name, json_extract(body, '$.faction') AS faction, json_extract(body, '$.level') AS level " +
          "FROM public_characters WHERE lname >= ? AND lname < ? ORDER BY lname LIMIT ?")
          .bind(prefix, prefix + "￿", MAX_SEARCH).all();
        return json(200, { characters: results });
      });
    },
  };
}
