// The update server (docs/DISTRIBUTION.md): serves the stable channel's
// release manifests and content-addressed blobs from R2, and takes uploads
// from tools/release/publish.py.
//
//   GET|HEAD /public/<key>     the player build's channel: anyone
//   GET|HEAD /private/<key>    the portable build's (it holds game assets): PORTABLE_TOKEN. It lives on
//                              the game server's VPS since 2027-01-01 (R2's free 10 GB is the whole
//                              account's): a 302 to PORTABLE_URL/<key>, where nginx checks the same
//                              token (WinHTTP, the launcher's, resends it on redirects). So a portable
//                              install whose launcher.cfg still names this Worker keeps updating.
//   PUT      /public/<key>     upload: PUBLISH_TOKEN. Not /private: publish.py uploads it to the VPS
//   GET      /<area>/list?cursor=...&prefix=blobs/|channels/
//                              keys and sizes, 1000 at a time: PUBLISH_TOKEN
//   POST     /<area>/prune     {"keys": [...]}, up to 1000 blobs or old releases' manifests
//                              (channels/<channel>/<version>.json[.sig]): deletes them: PUBLISH_TOKEN
//   POST     /private/retire   {"channel": "<channel>"}: deletes the channel's channels/<channel>/latest.json
//                              and .sig, taking its live release down: PUBLISH_TOKEN. Private bucket only
//
// <key> is channels/<channel>/<file> or blobs/<2 hex>/<64 hex>; nothing else.
//
// Prune is how a publish drops the blobs no release uses any more (old
// releases', and their manifests: the launcher only reads latest.json), so
// the buckets stay within the storage budget. It refuses the whole request if
// any of its blobs is in a channel's live manifest (channels/*/latest.json in
// that bucket), or names a latest.json or the live release's own versioned
// copy: whatever the publisher sends, a live release keeps every file.
//
// Retire took a private channel's live release down so /prune could empty it:
// how the portable build once fitted, and how its R2 copy was removed when it
// moved to the VPS. Only in the private bucket: stable keeps the overlap, so
// players always have a working release, even partway through a publish.
//
// The game server's database backups (docs/BACKEND.md), in their own bucket:
//
//   PUT      /backups/<daily|weekly>/<file>    BACKUP_TOKEN (the server's); never overwrites
//   GET      /backups/<daily|weekly>/<file>    PUBLISH_TOKEN (the developer's)
//   GET      /backups/list?prefix=daily/       PUBLISH_TOKEN
//
// The server can add backups but can't read, replace or delete them, so a
// compromised server can't destroy its own history. The bucket's lifecycle
// rules expire them (daily/ after 30 days, weekly/ after 180).
//
// Usage guard (src/guard.js): every route that touches R2 first checks the
// guard's verdict; spent budgets, or no fresh verdict, mean 503.
//
//   GET      /guard                          the verdict and usage: PUBLISH_TOKEN

import { check, current } from "./guard.js";

const KEY = /^(channels\/[a-z0-9_-]{1,32}\/[A-Za-z0-9._-]{1,64}|blobs\/[0-9a-f]{2}\/[0-9a-f]{64})$/;
const BLOB_KEY = /^blobs\/([0-9a-f]{2})\/(\1[0-9a-f]{62})$/;
const OLD_MANIFEST_KEY = /^channels\/([a-z0-9_-]{1,32})\/(?!latest\.)([A-Za-z0-9._-]{1,59})\.json(\.sig)?$/;
const PRUNE_MOST = 1000;
const CHANNEL = /^[a-z0-9_-]{1,32}$/;
const BACKUP_KEY = /^(daily|weekly)\/[A-Za-z0-9._-]{1,96}$/;

async function backups(request, env, url, key) {
  const token = bearer(request);
  if (request.method === "PUT") {
    if (!tokenIs(token, env.BACKUP_TOKEN)) return text(401, "unauthorized");
    if (!BACKUP_KEY.test(key)) return text(404, "not found");
    const guard = await current(env);
    if (!guard.writes_open) return text(503, guard.reason);
    if (await env.BACKUPS.head(key)) return text(409, "exists");
    await env.BACKUPS.put(key, request.body, { httpMetadata: { contentType: "application/octet-stream" } });
    return text(201, "stored");
  }
  if (request.method !== "GET") return text(405, "method not allowed");
  if (!tokenIs(token, env.PUBLISH_TOKEN)) return text(401, "unauthorized");
  const guard = await current(env);
  if (!(key === "list" ? guard.writes_open : guard.reads_open)) return text(503, guard.reason);
  if (key === "list") {
    const prefix = url.searchParams.get("prefix") || "";
    const listed = await env.BACKUPS.list({ prefix, cursor: url.searchParams.get("cursor") || undefined, limit: 1000 });
    return Response.json({
      objects: listed.objects.map((o) => ({ key: o.key, size: o.size, uploaded: o.uploaded })),
      cursor: listed.truncated ? listed.cursor : null,
    });
  }
  if (!BACKUP_KEY.test(key)) return text(404, "not found");
  const object = await env.BACKUPS.get(key);
  if (!object) return text(404, "not found");
  return new Response(object.body, {
    headers: { "Content-Type": "application/octet-stream", "Content-Length": String(object.size), "Cache-Control": "private, no-store" },
  });
}

function bearer(request) {
  const h = request.headers.get("Authorization") || "";
  return h.startsWith("Bearer ") ? h.slice(7) : "";
}

// Constant-time comparison of a presented token with a secret.
function tokenIs(presented, secret) {
  if (!secret || !presented) return false;
  const enc = new TextEncoder();
  const a = enc.encode(presented);
  const b = enc.encode(secret);
  if (a.byteLength !== b.byteLength) {
    crypto.subtle.timingSafeEqual(b, b); // same work either way
    return false;
  }
  return crypto.subtle.timingSafeEqual(a, b);
}

// What the channels' live manifests in this bucket hold: every blob hash
// they name, and their own versioned copies' keys.
async function liveFiles(bucket) {
  const hashes = new Set();
  const manifests = new Set();
  let cursor;
  do {
    const listed = await bucket.list({ prefix: "channels/", cursor, limit: 1000 });
    for (const o of listed.objects) {
      if (!o.key.endsWith("/latest.json")) continue;
      const object = await bucket.get(o.key);
      if (!object) continue;
      const manifest = await object.json();
      for (const f of manifest.files || []) hashes.add(f.sha256);
      const dir = o.key.slice(0, -"latest.json".length);
      manifests.add(`${dir}${manifest.version}.json`).add(`${dir}${manifest.version}.json.sig`);
    }
    cursor = listed.truncated ? listed.cursor : undefined;
  } while (cursor);
  return { hashes, manifests };
}

async function prune(request, env, bucket) {
  // Deleting is free (guard.js's FREE), and frees storage: allowed with the
  // storage budget spent. Reading the live manifests isn't: those budgets,
  // and a fresh verdict, are needed.
  const guard = await current(env);
  if (!guard.checked || !guard.reads_open || guard.usage.class_a >= guard.budgets.class_a) {
    return text(503, guard.reason || "a usage budget is spent until the next billing month");
  }
  let keys;
  try {
    keys = (await request.json()).keys;
  } catch {
    return text(400, "bad request");
  }
  const prunable = (k) => typeof k === "string" && (BLOB_KEY.test(k) || OLD_MANIFEST_KEY.test(k));
  if (!Array.isArray(keys) || keys.length > PRUNE_MOST || !keys.every(prunable)) {
    return text(400, `bad request: up to ${PRUNE_MOST} blob or old manifest keys`);
  }
  const live = await liveFiles(bucket);
  const used = keys.filter((k) => (BLOB_KEY.test(k) ? live.hashes.has(k.slice(-64)) : live.manifests.has(k)));
  if (used.length) return text(409, `refused: ${used.length} of them are live (${used[0]})`);
  if (keys.length) await bucket.delete(keys);
  return Response.json({ deleted: keys.length });
}

// Takes a private channel's live release down (its latest.json and signature)
// so that /prune may then drop its files.
async function retire(request, env, bucket) {
  // Deleting is free; as with /prune, a fresh verdict with operations left is needed.
  const guard = await current(env);
  if (!guard.checked || !guard.reads_open || guard.usage.class_a >= guard.budgets.class_a) {
    return text(503, guard.reason || "a usage budget is spent until the next billing month");
  }
  let channel;
  try {
    channel = (await request.json()).channel;
  } catch {
    return text(400, "bad request");
  }
  if (typeof channel !== "string" || !CHANNEL.test(channel)) return text(400, "bad request: a channel name");
  await bucket.delete([`channels/${channel}/latest.json`, `channels/${channel}/latest.json.sig`]);
  return Response.json({ retired: channel });
}

function text(status, body) {
  return new Response(body + "\n", { status, headers: { "Content-Type": "text/plain" } });
}

export default {
  async scheduled(_event, env, ctx) {
    ctx.waitUntil(check(env));
  },

  async fetch(request, env) {
    const url = new URL(request.url);
    const parts = url.pathname.split("/").filter(Boolean);
    const area = parts.shift();
    const key = parts.join("/");
    if (area === "backups") return backups(request, env, url, key);
    if (area === "guard" && key === "" && request.method === "GET") {
      if (!tokenIs(bearer(request), env.PUBLISH_TOKEN)) return text(401, "unauthorized");
      return Response.json(await current(env));
    }
    const bucket = area === "public" ? env.PUBLIC : area === "private" ? env.PRIVATE : null;
    if (!bucket) return text(404, "not found");
    const token = bearer(request);
    const publisher = tokenIs(token, env.PUBLISH_TOKEN);

    if (request.method === "GET" && key === "list") {
      if (!publisher) return text(401, "unauthorized");
      const guard = await current(env);
      if (!guard.writes_open) return text(503, guard.reason); // listing is a Class A operation
      const prefix = url.searchParams.get("prefix") || "blobs/";
      if (prefix !== "blobs/" && prefix !== "channels/") return text(400, "bad request");
      const listed = await bucket.list({ prefix, cursor: url.searchParams.get("cursor") || undefined, limit: 1000 });
      return Response.json({
        keys: listed.objects.map((o) => o.key),
        sizes: listed.objects.map((o) => o.size),
        cursor: listed.truncated ? listed.cursor : null,
      });
    }
    if (request.method === "POST" && key === "prune") {
      if (!publisher) return text(401, "unauthorized");
      return prune(request, env, bucket);
    }
    if (request.method === "POST" && key === "retire") {
      if (!publisher) return text(401, "unauthorized");
      // Players must never be left without a working release: stable is never retired.
      if (bucket !== env.PRIVATE) return text(403, "refused: only a private channel's release is retired");
      return retire(request, env, bucket);
    }
    if (!KEY.test(key)) return text(404, "not found");

    if (area === "private" && env.PORTABLE_URL) {
      if (request.method === "PUT") return text(410, "gone: the portable channel is uploaded to the VPS (publish.py)");
      if (request.method !== "GET" && request.method !== "HEAD") return text(405, "method not allowed");
      if (!publisher && !tokenIs(token, env.PORTABLE_TOKEN)) return text(401, "unauthorized");
      return new Response(null, {
        status: 302,
        headers: { Location: `${env.PORTABLE_URL}/${key}`, "Cache-Control": "private, no-store" },
      });
    }

    if (request.method === "PUT") {
      if (!publisher) return text(401, "unauthorized");
      const guard = await current(env);
      if (!guard.writes_open) return text(503, guard.reason);
      await bucket.put(key, request.body, {
        httpMetadata: { contentType: key.endsWith(".json") ? "application/json" : "application/octet-stream" },
      });
      return text(201, "stored");
    }

    if (request.method !== "GET" && request.method !== "HEAD") {
      return text(405, "method not allowed");
    }
    if (area === "private" && !publisher && !tokenIs(token, env.PORTABLE_TOKEN)) {
      return text(401, "unauthorized");
    }
    const guard = await current(env);
    if (!guard.reads_open) return text(503, guard.reason);
    const object = request.method === "HEAD" ? await bucket.head(key) : await bucket.get(key);
    if (!object) return text(404, "not found");
    const headers = new Headers();
    object.writeHttpMetadata(headers);
    headers.set("ETag", object.httpEtag);
    headers.set("Content-Length", String(object.size));
    // Blobs never change; manifests do.
    headers.set("Cache-Control", key.startsWith("blobs/") ? "public, max-age=31536000, immutable" : "no-cache");
    if (area === "private") headers.set("Cache-Control", "private, no-store");
    return new Response(request.method === "HEAD" ? null : object.body, { headers });
  },
};
