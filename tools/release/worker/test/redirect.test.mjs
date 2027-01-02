// node --test test/   (from tools/release/worker)
import assert from "node:assert/strict";
import { test } from "node:test";

import worker from "../src/index.js";

if (!crypto.subtle.timingSafeEqual) {
  crypto.subtle.timingSafeEqual = (a, b) => a.byteLength === b.byteLength && a.every((x, i) => x === b[i]);
}

const BLOB = `blobs/ab/ab${"0".repeat(62)}`;
const untouchable = () => ({
  get: () => assert.fail("R2 read"), head: () => assert.fail("R2 read"), put: () => assert.fail("R2 write"),
  list: () => assert.fail("R2 list"), delete: () => assert.fail("R2 delete"),
});
const env = () => ({
  PRIVATE: untouchable(), PUBLIC: untouchable(), PUBLISH_TOKEN: "publish-secret", PORTABLE_TOKEN: "p",
  PORTABLE_URL: "https://vps.example/private",
});

function call(e, method, path, token) {
  const headers = token === undefined ? {} : { Authorization: `Bearer ${token}` };
  return worker.fetch(new Request("https://u.example" + path, { method, headers, body: method === "PUT" ? "x" : undefined }), e);
}

test("the portable channel redirects to the VPS, for the portable token, without touching R2", async () => {
  for (const key of ["channels/portable/latest.json", "channels/portable/latest.json.sig", BLOB]) {
    for (const method of ["GET", "HEAD"]) {
      const r = await call(env(), method, `/private/${key}`, "p");
      assert.equal(r.status, 302, key);
      assert.equal(r.headers.get("Location"), `https://vps.example/private/${key}`);
    }
  }
  assert.equal((await call(env(), "GET", `/private/${BLOB}`, "publish-secret")).status, 302);
});

test("the redirect is the token holder's only", async () => {
  for (const token of [undefined, "", "wrong", "P"]) {
    const r = await call(env(), "GET", "/private/channels/portable/latest.json", token);
    assert.equal(r.status, 401, String(token));
    assert.equal(r.headers.get("Location"), null);
  }
});

test("nothing uploads to R2's portable channel any more, and keys stay the Worker's", async () => {
  assert.equal((await call(env(), "PUT", `/private/${BLOB}`, "publish-secret")).status, 410);
  assert.equal((await call(env(), "DELETE", `/private/${BLOB}`, "publish-secret")).status, 405);
  assert.equal((await call(env(), "GET", "/private/guard/state.json", "p")).status, 404);
  assert.equal((await call(env(), "GET", "/private/channels/../x", "p")).status, 404);
});
