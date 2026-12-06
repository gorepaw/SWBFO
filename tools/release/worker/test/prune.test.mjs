// node --test test/   (from tools/release/worker)
import assert from "node:assert/strict";
import { test } from "node:test";

import worker from "../src/index.js";
import { verdict } from "../src/guard.js";

// Workers' own comparison, which Node hasn't (not constant-time: a test).
if (!crypto.subtle.timingSafeEqual) {
  crypto.subtle.timingSafeEqual = (a, b) => a.byteLength === b.byteLength && a.every((x, i) => x === b[i]);
}

const TOKEN = "publish-secret";
const hash = (c) => c.repeat(64);
const blob = (c) => `blobs/${c}${c}/${hash(c)}`;

// An R2 bucket in memory: key -> contents (a string).
function memoryBucket(objects) {
  return {
    objects,
    async get(key) {
      const body = objects.get(key);
      return body === undefined ? null : { json: async () => JSON.parse(body), size: body.length };
    },
    async list({ prefix = "", limit = 1000 }) {
      const keys = [...objects.keys()].filter((k) => k.startsWith(prefix)).sort().slice(0, limit);
      return { objects: keys.map((key) => ({ key, size: objects.get(key).length })), truncated: false };
    },
    async delete(keys) {
      for (const k of [].concat(keys)) objects.delete(k);
    },
  };
}

// The portable bucket: a live manifest (release 1) naming blob a, an older
// release's manifest (0), and blobs a, b, c.
function setup(usage = { class_a: 0, class_b: 0, storage_bytes: 0 }) {
  const live = JSON.stringify({ version: "1", files: [{ path: "x", sha256: hash("a"), size: 3 }] });
  const priv = memoryBucket(new Map([
    ["guard/state.json", JSON.stringify(verdict(usage, Date.now()))],
    ["channels/portable/latest.json", live],
    ["channels/portable/1.json", live],
    ["channels/portable/0.json", live],
    ["channels/portable/0.json.sig", "sig"],
    [blob("a"), "aaa"],
    [blob("b"), "bbbb"],
    [blob("c"), "cc"],
  ]));
  return { PRIVATE: priv, PUBLIC: memoryBucket(new Map()), PUBLISH_TOKEN: TOKEN, PORTABLE_TOKEN: "p" };
}

function call(env, method, path, body, token = TOKEN) {
  const init = { method, headers: { Authorization: `Bearer ${token}` } };
  if (body !== undefined) init.body = JSON.stringify(body);
  return worker.fetch(new Request("https://u.example" + path, init), env);
}

test("prune deletes blobs no live manifest names", async () => {
  const env = setup();
  const r = await call(env, "POST", "/private/prune", { keys: [blob("b"), blob("c")] });
  assert.equal(r.status, 200);
  assert.deepEqual(await r.json(), { deleted: 2 });
  assert.deepEqual([...env.PRIVATE.objects.keys()].filter((k) => k.startsWith("blobs/")), [blob("a")]);
});

test("prune refuses the whole request if any blob is live", async () => {
  const env = setup();
  const r = await call(env, "POST", "/private/prune", { keys: [blob("b"), blob("a")] });
  assert.equal(r.status, 409);
  assert.ok(env.PRIVATE.objects.has(blob("a")) && env.PRIVATE.objects.has(blob("b")));
});

test("prune deletes older releases' manifests, never the live one's", async () => {
  const env = setup();
  let r = await call(env, "POST", "/private/prune", { keys: ["channels/portable/0.json", "channels/portable/0.json.sig"] });
  assert.equal(r.status, 200);
  assert.ok(!env.PRIVATE.objects.has("channels/portable/0.json") && !env.PRIVATE.objects.has("channels/portable/0.json.sig"));
  r = await call(env, "POST", "/private/prune", { keys: ["channels/portable/1.json"] });
  assert.equal(r.status, 409);
  assert.ok(env.PRIVATE.objects.has("channels/portable/1.json"));
});

test("prune takes blobs and old manifests only, and only from the publisher", async () => {
  const env = setup();
  for (const keys of [["channels/portable/latest.json"], ["channels/portable/latest.json.sig"], ["guard/state.json"],
                      [`blobs/aa/${hash("b")}`], ["channels/portable/../x.json"],
                      Array.from({ length: 1001 }, () => blob("b"))]) {
    assert.equal((await call(env, "POST", "/private/prune", { keys })).status, 400, JSON.stringify(keys[0]));
  }
  assert.equal((await call(env, "POST", "/private/prune", { keys: [blob("b")] }, "p")).status, 401);
  assert.equal(env.PRIVATE.objects.size, 8);
});

test("prune works with the storage budget spent, not with operations spent", async () => {
  const env = setup({ class_a: 0, class_b: 0, storage_bytes: 9e9 });
  assert.equal((await call(env, "POST", "/private/prune", { keys: [blob("b")] })).status, 200);
});

test("list gives sizes, of blobs or of channel files", async () => {
  const env = setup();
  let r = await (await call(env, "GET", "/private/list")).json();
  assert.deepEqual(r.keys, [blob("a"), blob("b"), blob("c")]);
  assert.deepEqual(r.sizes, [3, 4, 2]);
  r = await (await call(env, "GET", "/private/list?prefix=channels/")).json();
  assert.equal(r.keys.length, 4);
  assert.equal((await call(env, "GET", "/private/list?prefix=guard/")).status, 400);
});

// Last: it leaves a spent verdict memoized.
test("prune is refused with the operation budget spent", async () => {
  // Later than guard.js's memo of the verdict (5 minutes), so it's re-read.
  const real = Date.now;
  Date.now = () => real() + 10 * 60 * 1000;
  try {
    const env = setup({ class_a: 9e9, class_b: 0, storage_bytes: 0 });
    assert.equal((await call(env, "POST", "/private/prune", { keys: [blob("b")] })).status, 503);
    assert.ok(env.PRIVATE.objects.has(blob("b")));
  } finally {
    Date.now = real;
  }
});
