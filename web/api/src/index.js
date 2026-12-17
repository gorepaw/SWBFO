// The accounts API (docs/BACKEND.md), at swbfo.com/api/*. Accounts live in D1;
// the game server never calls here: it checks join tokens signed by this
// Worker against its public key.
//
//   POST /api/signup         {email, password, display_name, turnstile}       -> 201
//   GET  /api/verify?token=  the emailed link                                 -> redirect to the site
//   POST /api/login          {email, password, client, turnstile?}            -> {refresh_token} or a cookie
//   POST /api/refresh        {refresh_token}                                  -> {refresh_token} (rotated)
//   POST /api/join           {refresh_token, server}                          -> {join_token, address}
//   POST /api/reset/request  {email, turnstile}                               -> 200 (always)
//   POST /api/reset          {token, password}                                -> 200; every session ends
//   GET  /api/me             (cookie or bearer)                               -> {display_name, email}
//   POST /api/logout_all     (cookie or bearer)                               -> 200
//   POST /api/delete         {password} (cookie or bearer)                    -> 200
//   GET  /api/servers                                                         -> [{id, name, address}]
//   GET  /api/deleted?since=  (SERVER_TOKEN)                                   -> [{account_id, deleted_at}]
//   POST /api/public          (SERVER_TOKEN) the game's public data export        -> 200   (src/public.js)
//   GET  /api/public/status, /leaderboards, /character?name=, /characters?prefix=  (public, cached 60 s)
//
// Secrets: PASSWORD_PEPPER, JOIN_SIGNING_KEY (Ed25519 PKCS#8, base64url),
// TURNSTILE_SECRET, SERVER_TOKEN, CF_ACCOUNT_ID, CF_ANALYTICS_TOKEN. Vars: SITE_URL, SERVERS.

import { constantTimeEqual, hashPassword, importSigningKey, JOIN_TOKEN_SECONDS, randomToken, sha256,
  signJoinToken, verifyPassword } from "./crypto.js";
import { check, current, emailsSent, BUDGETS } from "./guard.js";
import { publicRoutes } from "./public.js";

const SESSION_SECONDS = 30 * 24 * 3600;
const EMAIL_TOKEN_SECONDS = 3600;
const COOKIE = "swbfo_session";
const FROM = { email: "noreply@swbfo.com", name: "SWBFO" };

// Throwaway-address services (a short list; the rate limits do the rest).
const DISPOSABLE = new Set(["mailinator.com", "guerrillamail.com", "guerrillamail.net", "sharklasers.com", "10minutemail.com",
  "temp-mail.org", "tempmail.com", "yopmail.com", "trashmail.com", "getnada.com", "dispostable.com", "maildrop.cc",
  "throwawaymail.com", "fakeinbox.com", "mintemail.com", "emailondeck.com", "mohmal.com", "tempmailo.com", "moakt.com"]);
const COMMON_PASSWORDS = new Set(["password123", "password1234", "1234567890", "qwertyuiop", "123456789a", "iloveyou12",
  "starwars12", "starwars123", "letmein123", "football12", "baseball12", "welcome123", "abc1234567", "qwerty1234",
  "1q2w3e4r5t", "password12", "trustno1234", "monkey1234", "dragon1234", "sunshine12"]);
const RESERVED_NAMES = /^(admin|administrator|mod|moderator|gm|staff|support|system|server|swbfo|official)$/i;

class Refusal extends Error {
  constructor(status, message) {
    super(message);
    this.status = status;
  }
}

function json(status, body, headers = {}) {
  return new Response(JSON.stringify(body), { status, headers: { "Content-Type": "application/json", ...headers } });
}

async function body(request) {
  const text = await request.text();
  if (text.length > 8192) throw new Refusal(413, "too large");
  try {
    return JSON.parse(text);
  } catch {
    throw new Refusal(400, "not JSON");
  }
}

const now = () => Math.floor(Date.now() / 1000);
const ip = (request) => request.headers.get("CF-Connecting-IP") || "unknown";

async function limited(limiter, key) {
  if (!limiter) return;
  const { success } = await limiter.limit({ key });
  if (!success) throw new Refusal(429, "too many attempts: wait a minute");
}

async function turnstile(env, token, request) {
  if (!token) throw new Refusal(400, "missing the bot check");
  const form = new FormData();
  form.append("secret", env.TURNSTILE_SECRET);
  form.append("response", token);
  form.append("remoteip", ip(request));
  const result = await (await fetch("https://challenges.cloudflare.com/turnstile/v0/siteverify", { method: "POST", body: form })).json();
  if (!result.success) throw new Refusal(400, "the bot check failed: try again");
}

export function validEmail(email) {
  if (typeof email !== "string" || email.length > 254) return null;
  const e = email.trim().toLowerCase();
  if (!/^[^\s@]+@[^\s@]+\.[^\s@]{2,}$/.test(e)) return null;
  if (DISPOSABLE.has(e.split("@")[1])) return null;
  return e;
}

export function passwordProblem(password) {
  if (typeof password !== "string" || password.length < 10) return "at least 10 characters";
  if (password.length > 200) return "at most 200 characters";
  if (COMMON_PASSWORDS.has(password.toLowerCase())) return "too common";
  return null;
}

export function validName(name) {
  if (typeof name !== "string") return null;
  const n = name.trim();
  if (!/^[A-Za-z][A-Za-z0-9_-]{2,19}$/.test(n) || RESERVED_NAMES.test(n)) return null;
  return n;
}

// Sends an email if the monthly budget allows; false if it doesn't.
async function sendEmail(env, to, subject, text, kind) {
  if ((await emailsSent(env.DB)) >= BUDGETS.emails) return false;
  await env.DB.prepare("INSERT INTO email_log (sent_at, kind) VALUES (?, ?)").bind(now(), kind).run();
  await env.EMAIL.send({ to, from: FROM, subject, text, html: `<p>${text.replaceAll("\n", "<br>")}</p>` });
  return true;
}

async function emailToken(env, account, kind) {
  const token = randomToken();
  await env.DB.prepare("INSERT INTO email_tokens (token_hash, account_id, kind, expires) VALUES (?, ?, ?, ?)")
    .bind(await sha256(token), account, kind, now() + EMAIL_TOKEN_SECONDS).run();
  return token;
}

async function newSession(env, account, label) {
  const token = randomToken();
  await env.DB.prepare("INSERT INTO sessions (token_hash, account_id, created, expires, label) VALUES (?, ?, ?, ?, ?)")
    .bind(await sha256(token), account, now(), now() + SESSION_SECONDS, label).run();
  return token;
}

// The account behind a session token (refresh token or cookie), or a refusal.
async function sessionAccount(env, token) {
  if (typeof token !== "string" || !token) throw new Refusal(401, "not signed in");
  const row = await env.DB.prepare(
    "SELECT a.* FROM sessions s JOIN accounts a ON a.id = s.account_id WHERE s.token_hash = ? AND s.expires > ?")
    .bind(await sha256(token), now()).first();
  if (!row) throw new Refusal(401, "signed out: sign in again");
  if (row.banned_until > now()) throw new Refusal(403, "this account is banned");
  return row;
}

function cookieToken(request) {
  const cookie = request.headers.get("Cookie") || "";
  const m = cookie.match(new RegExp(`(?:^|;\\s*)${COOKIE}=([^;]+)`));
  return m ? m[1] : "";
}

function bearerOrCookie(request) {
  const h = request.headers.get("Authorization") || "";
  return h.startsWith("Bearer ") ? h.slice(7) : cookieToken(request);
}

function servers(env) {
  try {
    return JSON.parse(env.SERVERS || "[]");
  } catch {
    return [];
  }
}

const routes = {
  async "POST /api/signup"(request, env, guard) {
    await limited(env.SIGNUP_LIMIT, ip(request));
    if (!guard.email_open) throw new Refusal(503, "sign-ups are paused for now: try again next month");
    const b = await body(request);
    await turnstile(env, b.turnstile, request);
    const email = validEmail(b.email);
    if (!email) throw new Refusal(400, "that email address can't be used");
    const name = validName(b.display_name);
    if (!name) throw new Refusal(400, "names are 3-20 letters, digits, - or _, starting with a letter");
    const problem = passwordProblem(b.password);
    if (problem) throw new Refusal(400, `password: ${problem}`);
    // An unconfirmed account with this email is taken over by signing up again
    // (a new link, the new name and password): its link may have expired.
    const { results: clashes } = await env.DB.prepare(
      "SELECT id, email = ? COLLATE NOCASE AS same_email, email_verified FROM accounts WHERE email = ? OR display_name = ?")
      .bind(email, email, name).all();
    const unconfirmed = clashes.find((c) => c.same_email && !c.email_verified);
    for (const c of clashes) {
      if (c === unconfirmed) continue;
      throw new Refusal(409, c.same_email ? "that email already has an account: sign in, or reset the password"
        : "that name is taken");
    }
    const hash = await hashPassword(b.password, env.PASSWORD_PEPPER);
    let account;
    if (unconfirmed) {
      account = unconfirmed.id;
      await env.DB.batch([
        env.DB.prepare("UPDATE accounts SET display_name = ?, password_hash = ? WHERE id = ?").bind(name, hash, account),
        env.DB.prepare("DELETE FROM email_tokens WHERE account_id = ? AND kind = 'verify'").bind(account),
      ]);
    } else {
      const result = await env.DB.prepare("INSERT INTO accounts (email, display_name, password_hash, created) VALUES (?, ?, ?, ?)")
        .bind(email, name, hash, now()).run();
      account = result.meta.last_row_id;
    }
    const token = await emailToken(env, account, "verify");
    await sendEmail(env, email, "Confirm your SWBFO account",
      `Welcome to SWBFO, ${name}.\n\nConfirm your email to finish making your account:\n${env.SITE_URL}/api/verify?token=${token}\n\n` +
      "The link works for an hour. If you didn't sign up, ignore this email.", "verify");
    return json(201, { ok: true, message: "Check your email to confirm your account." });
  },

  async "GET /api/verify"(request, env) {
    const token = new URL(request.url).searchParams.get("token") || "";
    const row = await env.DB.prepare("SELECT account_id FROM email_tokens WHERE token_hash = ? AND kind = 'verify' AND expires > ?")
      .bind(await sha256(token), now()).first();
    if (!row) return Response.redirect(`${env.SITE_URL}/verified.html?expired=1`, 302);
    await env.DB.batch([
      env.DB.prepare("UPDATE accounts SET email_verified = 1 WHERE id = ?").bind(row.account_id),
      env.DB.prepare("DELETE FROM email_tokens WHERE account_id = ? AND kind = 'verify'").bind(row.account_id),
    ]);
    return Response.redirect(`${env.SITE_URL}/verified.html`, 302);
  },

  async "POST /api/login"(request, env) {
    await limited(env.LOGIN_LIMIT, ip(request));
    const b = await body(request);
    const email = typeof b.email === "string" ? b.email.trim().toLowerCase() : "";
    await limited(env.LOGIN_LIMIT, `email:${email}`);
    const website = b.client !== "launcher";
    if (website) await turnstile(env, b.turnstile, request);
    const account = await env.DB.prepare("SELECT * FROM accounts WHERE email = ?").bind(email).first();
    // The same answer, and about the same time, whether or not the email exists.
    const ok = account ? await verifyPassword(String(b.password || ""), account.password_hash, env.PASSWORD_PEPPER)
      : (await hashPassword("x".repeat(10), env.PASSWORD_PEPPER), false);
    if (!ok) throw new Refusal(401, "wrong email or password");
    if (!account.email_verified) throw new Refusal(403, "confirm your email first: check your inbox");
    if (account.banned_until > now()) throw new Refusal(403, "this account is banned");
    const token = await newSession(env, account.id, website ? "website" : "launcher");
    if (!website) return json(200, { refresh_token: token, display_name: account.display_name });
    return json(200, { display_name: account.display_name }, {
      "Set-Cookie": `${COOKIE}=${token}; Path=/api; HttpOnly; Secure; SameSite=Lax; Max-Age=${SESSION_SECONDS}`,
    });
  },

  async "POST /api/refresh"(request, env) {
    const b = await body(request);
    const account = await sessionAccount(env, b.refresh_token);
    await env.DB.prepare("DELETE FROM sessions WHERE token_hash = ?").bind(await sha256(b.refresh_token)).run();
    return json(200, { refresh_token: await newSession(env, account.id, "launcher"), display_name: account.display_name });
  },

  async "POST /api/join"(request, env) {
    const b = await body(request);
    const account = await sessionAccount(env, b.refresh_token || bearerOrCookie(request));
    const server = servers(env).find((s) => s.id === b.server);
    if (!server) throw new Refusal(404, "no such server");
    const key = await importSigningKey(env.JOIN_SIGNING_KEY);
    const join_token = await signJoinToken({ account: account.id, name: account.display_name, role: account.role,
      server: server.id, expires: now() + JOIN_TOKEN_SECONDS }, key);
    return json(200, { join_token, address: server.address });
  },

  async "POST /api/reset/request"(request, env, guard) {
    await limited(env.RESET_LIMIT, ip(request));
    const b = await body(request);
    await turnstile(env, b.turnstile, request);
    const email = typeof b.email === "string" ? b.email.trim().toLowerCase() : "";
    await limited(env.RESET_LIMIT, `email:${email}`);
    const account = await env.DB.prepare("SELECT id FROM accounts WHERE email = ?").bind(email).first();
    if (account && guard.email_open) {
      const token = await emailToken(env, account.id, "reset");
      await sendEmail(env, email, "Reset your SWBFO password",
        `Someone (hopefully you) asked to reset your SWBFO password:\n${env.SITE_URL}/reset.html#token=${token}\n\n` +
        "The link works for an hour. If it wasn't you, ignore this email: your password hasn't changed.", "reset");
    }
    return json(200, { ok: true, message: "If that address has an account, a reset link is on its way." });
  },

  async "POST /api/reset"(request, env) {
    const b = await body(request);
    const problem = passwordProblem(b.password);
    if (problem) throw new Refusal(400, `password: ${problem}`);
    const row = await env.DB.prepare("SELECT account_id FROM email_tokens WHERE token_hash = ? AND kind = 'reset' AND expires > ?")
      .bind(await sha256(String(b.token || "")), now()).first();
    if (!row) throw new Refusal(400, "that link has expired: ask for a new one");
    await env.DB.batch([
      env.DB.prepare("UPDATE accounts SET password_hash = ?, email_verified = 1 WHERE id = ?")
        .bind(await hashPassword(b.password, env.PASSWORD_PEPPER), row.account_id),
      env.DB.prepare("DELETE FROM email_tokens WHERE account_id = ?").bind(row.account_id),
      env.DB.prepare("DELETE FROM sessions WHERE account_id = ?").bind(row.account_id),
    ]);
    return json(200, { ok: true, message: "Password changed. Sign in again everywhere." });
  },

  async "GET /api/me"(request, env) {
    const a = await sessionAccount(env, bearerOrCookie(request));
    return json(200, { display_name: a.display_name, email: a.email, role: a.role });
  },

  async "POST /api/logout_all"(request, env) {
    const a = await sessionAccount(env, bearerOrCookie(request));
    await env.DB.prepare("DELETE FROM sessions WHERE account_id = ?").bind(a.id).run();
    return json(200, { ok: true }, { "Set-Cookie": `${COOKIE}=; Path=/api; HttpOnly; Secure; SameSite=Lax; Max-Age=0` });
  },

  async "POST /api/delete"(request, env) {
    const a = await sessionAccount(env, bearerOrCookie(request));
    const b = await body(request);
    if (!(await verifyPassword(String(b.password || ""), a.password_hash, env.PASSWORD_PEPPER))) {
      throw new Refusal(401, "wrong password");
    }
    await env.DB.batch([
      env.DB.prepare("INSERT OR REPLACE INTO deleted_accounts (account_id, deleted_at) VALUES (?, ?)").bind(a.id, now()),
      env.DB.prepare("DELETE FROM sessions WHERE account_id = ?").bind(a.id),
      env.DB.prepare("DELETE FROM email_tokens WHERE account_id = ?").bind(a.id),
      env.DB.prepare("DELETE FROM accounts WHERE id = ?").bind(a.id),
    ]);
    return json(200, { ok: true }, { "Set-Cookie": `${COOKIE}=; Path=/api; HttpOnly; Secure; SameSite=Lax; Max-Age=0` });
  },

  // For the game server (SERVER_TOKEN): accounts deleted since `since` (unix
  // seconds), whose characters it removes.
  async "GET /api/deleted"(request, env) {
    const h = request.headers.get("Authorization") || "";
    if (!env.SERVER_TOKEN || !constantTimeEqual(h.startsWith("Bearer ") ? h.slice(7) : "", env.SERVER_TOKEN)) {
      throw new Refusal(401, "unauthorized");
    }
    const since = Number(new URL(request.url).searchParams.get("since") || 0);
    const { results } = await env.DB.prepare(
      "SELECT account_id, deleted_at FROM deleted_accounts WHERE deleted_at >= ? ORDER BY deleted_at LIMIT 1000")
      .bind(Number.isFinite(since) ? since : 0).all();
    return json(200, results);
  },

  async "GET /api/servers"(request, env) {
    return json(200, servers(env).map(({ id, name, address }) => ({ id, name, address })));
  },
};

Object.assign(routes, publicRoutes({ Refusal, json, constantTimeEqual, limited }));

export default {
  async scheduled(_event, env, ctx) {
    ctx.waitUntil(check(env));
  },

  async fetch(request, env, ctx) {
    const url = new URL(request.url);
    const route = routes[`${request.method} ${url.pathname.replace(/\/+$/, "")}`];
    if (!route) return json(404, { error: "not found" });
    try {
      const guard = await current(env);
      if (!guard.open) return json(503, { error: `the service is closed for now (${guard.reason})` });
      return await route(request, env, guard, ctx);
    } catch (e) {
      if (e instanceof Refusal) return json(e.status, { error: e.message });
      console.error(e);
      return json(500, { error: "something went wrong" });
    }
  },
};

export { constantTimeEqual };
