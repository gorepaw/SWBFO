// npm test (from web/api)
import assert from "node:assert/strict";
import { test } from "node:test";

import { b64url, hashPassword, signJoinToken, unb64url, verifyPassword } from "../src/crypto.js";
import { BUDGETS, verdict } from "../src/guard.js";
import { passwordProblem, validEmail, validName } from "../src/index.js";

test("passwords verify only with the same password and pepper", async () => {
  const stored = await hashPassword("correct horse battery", "pepper-1");
  assert.match(stored, /^pbkdf2-sha256\$100000\$/);
  assert.equal(await verifyPassword("correct horse battery", stored, "pepper-1"), true);
  assert.equal(await verifyPassword("correct horse batterY", stored, "pepper-1"), false);
  assert.equal(await verifyPassword("correct horse battery", stored, "pepper-2"), false);
  // Salted: the same password hashes differently each time.
  assert.notEqual(stored, await hashPassword("correct horse battery", "pepper-1"));
});

test("join tokens have the documented layout and a valid Ed25519 signature", async () => {
  const keys = await crypto.subtle.generateKey({ name: "Ed25519" }, true, ["sign", "verify"]);
  const token = unb64url(await signJoinToken(
    { account: 4242, name: "Kyle", role: "admin", server: "galaxy-1", expires: 1800000000 }, keys.privateKey));
  const view = new DataView(token.buffer);
  assert.equal(token[0], 1);
  assert.equal(view.getBigUint64(1, true), 4242n);
  assert.equal(view.getBigUint64(9, true), 1800000000n);
  assert.equal(token[33], 1);  // admin
  assert.equal(token[34], 4);
  assert.equal(new TextDecoder().decode(token.slice(35, 39)), "Kyle");
  assert.equal(token[39], 8);
  assert.equal(new TextDecoder().decode(token.slice(40, 48)), "galaxy-1");
  assert.equal(token.length, 48 + 64);
  const body = token.slice(0, 48);
  const signature = token.slice(48);
  assert.equal(await crypto.subtle.verify("Ed25519", keys.publicKey, signature, body), true);
  body[1] ^= 1;  // another account
  assert.equal(await crypto.subtle.verify("Ed25519", keys.publicKey, signature, body), false);
});

test("base64url round trips", () => {
  const bytes = crypto.getRandomValues(new Uint8Array(77));
  assert.deepEqual(unb64url(b64url(bytes)), bytes);
});

test("validation", () => {
  assert.equal(validEmail(" Han@Example.COM "), "han@example.com");
  assert.equal(validEmail("nobody"), null);
  assert.equal(validEmail("x@mailinator.com"), null);
  assert.equal(validName("Kyle_Katarn"), "Kyle_Katarn");
  assert.equal(validName("ab"), null);
  assert.equal(validName("1abc"), null);
  assert.equal(validName("Admin"), null);
  assert.equal(passwordProblem("short"), "at least 10 characters");
  assert.equal(passwordProblem("starwars123"), "too common");
  assert.equal(passwordProblem("a perfectly fine passphrase"), null);
});

test("the guard closes at its budgets", () => {
  const under = { rows_read: 0, rows_written: 0, storage_bytes: 0 };
  assert.equal(verdict(under, 0, 0).open, true);
  assert.equal(verdict({ ...under, rows_written: BUDGETS.d1_rows_written }, 0, 0).open, false);
  assert.equal(verdict(under, BUDGETS.emails, 0).email_open, false);
  assert.equal(verdict(under, BUDGETS.emails - 1, 0).email_open, true);
});
