// Usage guard for the accounts API: hard budgets so it can never run up D1 or
// email charges (docs/BACKEND.md, "Costs": an outage beats an excess charge).
// Workers requests and CPU are capped by Cloudflare Spend Management.
//
// Every 10 minutes the scheduled handler asks the GraphQL Analytics API for
// the account's D1 usage over the last 31 days (every database: the included
// amounts are account-wide) and stores a verdict in guard_state. Requests
// check it first; no fresh verdict (two hours) closes everything. Emails are
// counted in email_log and stop at their own budget.

// Hard budgets, 80% of what Workers Paid includes each month.
export const BUDGETS = {
  d1_rows_read: 20e9,      // of 25 billion
  d1_rows_written: 40e6,   // of 50 million
  d1_storage_bytes: 4e9,   // of 5 GB
  emails: 2400,            // of 3,000 (Email Sending)
};
const STALE_MS = 2 * 3600 * 1000;
const WINDOW_MS = 31 * 24 * 3600 * 1000;
const MEMO_MS = 5 * 60 * 1000;

const QUERY = `query ($account: string!, $start: Date!, $end: Date!) {
  viewer { accounts(filter: { accountTag: $account }) {
    d1: d1AnalyticsAdaptiveGroups(limit: 10000, filter: { date_geq: $start, date_leq: $end }) {
      sum { rowsRead rowsWritten }
    }
    storage: d1StorageAdaptiveGroups(limit: 10000, filter: { date_geq: $start, date_leq: $end }, orderBy: [date_DESC]) {
      max { databaseSizeBytes }
      dimensions { databaseId date }
    }
  } }
}`;

export async function measure(env, now = Date.now()) {
  const day = (ms) => new Date(ms).toISOString().slice(0, 10);
  const response = await fetch("https://api.cloudflare.com/client/v4/graphql", {
    method: "POST",
    headers: { Authorization: `Bearer ${env.CF_ANALYTICS_TOKEN}`, "Content-Type": "application/json" },
    body: JSON.stringify({ query: QUERY, variables: { account: env.CF_ACCOUNT_ID, start: day(now - WINDOW_MS), end: day(now) } }),
  });
  const body = await response.json();
  if (!response.ok || body.errors?.length) {
    throw new Error(`analytics: HTTP ${response.status} ${JSON.stringify(body.errors || body).slice(0, 300)}`);
  }
  const account = body.data?.viewer?.accounts?.[0];
  if (!account) throw new Error("analytics: no such account");
  let rows_read = 0, rows_written = 0;
  for (const g of account.d1) {
    rows_read += g.sum.rowsRead;
    rows_written += g.sum.rowsWritten;
  }
  const latest = new Map();
  for (const g of account.storage) {
    if (!latest.has(g.dimensions.databaseId)) latest.set(g.dimensions.databaseId, g.max.databaseSizeBytes);
  }
  let storage_bytes = 0;
  for (const b of latest.values()) storage_bytes += b;
  return { rows_read, rows_written, storage_bytes };
}

export function verdict(usage, emails, checked) {
  return {
    checked,
    usage: { ...usage, emails },
    budgets: BUDGETS,
    open: usage.rows_read < BUDGETS.d1_rows_read && usage.rows_written < BUDGETS.d1_rows_written &&
      usage.storage_bytes < BUDGETS.d1_storage_bytes,
    email_open: emails < BUDGETS.emails,
  };
}

export async function emailsSent(db, now = Date.now()) {
  const row = await db.prepare("SELECT COUNT(*) AS n FROM email_log WHERE sent_at >= ?").bind(Math.floor((now - WINDOW_MS) / 1000)).first();
  return row.n;
}

// The cron: measure, store the verdict. A failure stores nothing, so the
// verdict goes stale and the API closes.
export async function check(env) {
  const usage = await measure(env);
  const state = verdict(usage, await emailsSent(env.DB), Date.now());
  await env.DB.prepare("INSERT INTO guard_state (id, checked, verdict) VALUES (1, ?, ?) " +
    "ON CONFLICT (id) DO UPDATE SET checked = excluded.checked, verdict = excluded.verdict")
    .bind(state.checked, JSON.stringify(state)).run();
  return state;
}

let memo = null;

export async function current(env, now = Date.now()) {
  if (!memo || now - memo.at > MEMO_MS) {
    const row = await env.DB.prepare("SELECT verdict FROM guard_state WHERE id = 1").first();
    memo = { at: now, state: row ? JSON.parse(row.verdict) : null };
  }
  const state = memo.state;
  if (!state || now - state.checked > STALE_MS) {
    return { open: false, email_open: false, reason: state ? "usage guard data is stale" : "usage guard has no data" };
  }
  return { ...state, reason: state.open ? "" : "a usage budget is spent until the next billing month" };
}

// For tests: forget the memoized verdict.
export function resetMemo() {
  memo = null;
}
