// Passwords, tokens and join tokens for the accounts API (docs/BACKEND.md).
// WebCrypto only, so it runs the same in Workers and in Node's tests.

const enc = new TextEncoder();

export function b64url(bytes) {
  let s = "";
  for (const b of new Uint8Array(bytes)) s += String.fromCharCode(b);
  return btoa(s).replaceAll("+", "-").replaceAll("/", "_").replace(/=+$/, "");
}

export function unb64url(text) {
  const s = atob(text.replaceAll("-", "+").replaceAll("_", "/") + "===".slice((text.length + 3) % 4));
  return Uint8Array.from(s, (c) => c.charCodeAt(0));
}

export function randomToken(bytes = 32) {
  return b64url(crypto.getRandomValues(new Uint8Array(bytes)));
}

export async function sha256(text) {
  return b64url(await crypto.subtle.digest("SHA-256", enc.encode(text)));
}

export function constantTimeEqual(a, b) {
  const x = enc.encode(a);
  const y = enc.encode(b);
  if (x.length !== y.length) return false;
  let diff = 0;
  for (let i = 0; i < x.length; ++i) diff |= x[i] ^ y[i];
  return diff === 0;
}

// Passwords: PBKDF2-SHA256 at Workers' highest iteration count, over
// HMAC-SHA256(pepper, password). The pepper is a Worker secret, never in the
// database, so a copied database alone can't be brute-forced.
export const PBKDF2_ITERATIONS = 100_000;

async function peppered(password, pepper) {
  const key = await crypto.subtle.importKey("raw", enc.encode(pepper), { name: "HMAC", hash: "SHA-256" }, false, ["sign"]);
  return new Uint8Array(await crypto.subtle.sign("HMAC", key, enc.encode(password)));
}

async function pbkdf2(input, salt, iterations) {
  const key = await crypto.subtle.importKey("raw", input, "PBKDF2", false, ["deriveBits"]);
  return new Uint8Array(await crypto.subtle.deriveBits({ name: "PBKDF2", hash: "SHA-256", salt, iterations }, key, 256));
}

export async function hashPassword(password, pepper) {
  const salt = crypto.getRandomValues(new Uint8Array(16));
  const hash = await pbkdf2(await peppered(password, pepper), salt, PBKDF2_ITERATIONS);
  return `pbkdf2-sha256$${PBKDF2_ITERATIONS}$${b64url(salt)}$${b64url(hash)}`;
}

export async function verifyPassword(password, stored, pepper) {
  const [scheme, iterations, salt, hash] = stored.split("$");
  if (scheme !== "pbkdf2-sha256") return false;
  const got = await pbkdf2(await peppered(password, pepper), unb64url(salt), Number(iterations));
  return constantTimeEqual(b64url(got), hash);
}

// Join tokens: what the launcher hands the game, and the game the server, to
// prove who's joining (core/auth.h reads them). Little-endian, signed with
// Ed25519:
//
//   u8 version (1), u64 account, u64 expires (unix s), 16 B nonce, u8 role
//   (0 player, 1 admin), u8 + name, u8 + server id, 64 B signature over the rest
export const JOIN_TOKEN_SECONDS = 600;

function utf8Field(text) {
  const bytes = enc.encode(text);
  if (bytes.length > 255) throw new Error("field too long");
  return [bytes.length, ...bytes];
}

export async function signJoinToken({ account, name, role, server, expires }, signingKey) {
  const body = new Uint8Array([
    1,
    ...u64(account),
    ...u64(expires),
    ...crypto.getRandomValues(new Uint8Array(16)),
    role === "admin" ? 1 : 0,
    ...utf8Field(name),
    ...utf8Field(server),
  ]);
  const signature = new Uint8Array(await crypto.subtle.sign("Ed25519", signingKey, body));
  const token = new Uint8Array(body.length + signature.length);
  token.set(body);
  token.set(signature, body.length);
  return b64url(token);
}

function u64(value) {
  const out = new Uint8Array(8);
  let v = BigInt(value);
  for (let i = 0; i < 8; ++i) {
    out[i] = Number(v & 0xffn);
    v >>= 8n;
  }
  return out;
}

// The Worker's signing key, from its secret (PKCS#8, base64url).
export async function importSigningKey(pkcs8) {
  return crypto.subtle.importKey("pkcs8", unb64url(pkcs8), { name: "Ed25519" }, false, ["sign"]);
}
