"""Ops dashboard: players, logins and the game server, as one local HTML page.

  python -I tools/ops/dashboard.py [--host <address>] [--out <file>] [--no-open] [--every <seconds>]

Gathers, read-only:
  - accounts, sign-ins, emails and the usage guard from D1 (wrangler, from web/api);
  - characters, play sessions, battles, performance, services and the machine
    from the game server (dashboard_remote.py over SSH; the database opened mode=ro);
  - whether swbfo.com and its API answer.
Writes a self-contained page (no network loads) and opens it. The page holds
player emails and IPs: it is written outside the repository, by default
%LOCALAPPDATA%/swbfo/dashboard.html. --every N rewrites it every N seconds
and the open page reloads itself.

The host comes from --host, SWBFO_SERVER_HOST, or play.swbfo.com; SSH uses
--key (default ~/.ssh/swbfo_vps_ed25519) as --user (default ops), connecting to
the name's IP address (known_hosts records the server by address).
"""
import argparse
import concurrent.futures
import json
import os
import shutil
import socket
import subprocess
import sys
import time
import urllib.request
import webbrowser

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
SITE = "https://swbfo.com"

D1_QUERIES = [
    ("accounts", "SELECT id, display_name, email, created, email_verified, banned_until, role FROM accounts ORDER BY id"),
    ("sessions", "SELECT account_id, COUNT(*) AS active, MAX(created) AS last_activity, "
                 "group_concat(DISTINCT label) AS clients FROM sessions WHERE expires > unixepoch() GROUP BY account_id"),
    ("deleted", "SELECT account_id, deleted_at FROM deleted_accounts ORDER BY deleted_at"),
    ("emails", "SELECT date(sent_at, 'unixepoch') AS day, kind, COUNT(*) AS n FROM email_log "
               "WHERE sent_at > unixepoch() - 31 * 86400 GROUP BY day, kind ORDER BY day"),
    ("email_tokens", "SELECT kind, COUNT(*) AS n FROM email_tokens WHERE expires > unixepoch() GROUP BY kind"),
    ("guard", "SELECT checked, verdict FROM guard_state WHERE id = 1"),
    ("max_id", "SELECT seq FROM sqlite_sequence WHERE name = 'accounts'"),
]


def timed(fn, *args):
    t = time.time()
    try:
        return {"ok": True, "data": fn(*args), "seconds": time.time() - t}
    except Exception as e:  # each part fails on its own; the page says which
        return {"ok": False, "error": "%s: %s" % (type(e).__name__, e), "seconds": time.time() - t}


def d1():
    npx = shutil.which("npx") or shutil.which("npx.cmd")
    if not npx:
        raise RuntimeError("npx not found (Node.js)")
    sql = "; ".join(q for _, q in D1_QUERIES)
    run = subprocess.run([npx, "wrangler", "d1", "execute", "swbfo-accounts", "--remote", "--json", "--command", sql],
                         cwd=os.path.join(ROOT, "web", "api"), capture_output=True, text=True, encoding="utf-8",
                         timeout=120)
    try:
        results = json.loads(run.stdout)
    except ValueError:
        raise RuntimeError((run.stderr or run.stdout).strip()[-400:] or "wrangler printed nothing")
    if isinstance(results, dict) and results.get("error"):
        raise RuntimeError(json.dumps(results["error"])[:400])
    out = {name: r.get("results", []) for (name, _), r in zip(D1_QUERIES, results)}
    if out["guard"]:
        out["guard"] = json.loads(out["guard"][0]["verdict"])
    else:
        out["guard"] = None
    out["max_id"] = out["max_id"][0]["seq"] if out["max_id"] else 0
    return out


def server(host, user, key):
    address = socket.gethostbyname(host)
    with open(os.path.join(HERE, "dashboard_remote.py"), "rb") as f:
        script = f.read()
    run = subprocess.run(["ssh", "-i", key, "-o", "BatchMode=yes", "-o", "ConnectTimeout=20",
                          "%s@%s" % (user, address), "sudo python3 -I -"],
                         input=script, capture_output=True, timeout=240)
    if run.returncode != 0:
        raise RuntimeError(run.stderr.decode(errors="replace").strip()[-400:] or "ssh exit %d" % run.returncode)
    data = json.loads(run.stdout)
    data["address"] = address
    data["host"] = host
    return data


def website():
    checks = []
    for name, url in (("Front page", SITE + "/"), ("API: server list", SITE + "/api/servers"),
                      ("Download", SITE + "/download/SWBFO-stable.zip")):
        t = time.time()
        try:
            req = urllib.request.Request(url, method="HEAD" if name == "Download" else "GET",
                                         headers={"User-Agent": "swbfo-dashboard"})
            with urllib.request.urlopen(req, timeout=15) as r:
                body = r.read(200000) if name != "Download" else b""
                checks.append({"name": name, "url": url, "status": r.status, "ms": (time.time() - t) * 1000,
                               "bytes": int(r.headers.get("Content-Length") or len(body)),
                               "detail": body.decode(errors="replace")[:300] if name.startswith("API") else ""})
        except urllib.error.HTTPError as e:
            checks.append({"name": name, "url": url, "status": e.code, "ms": (time.time() - t) * 1000, "detail": ""})
        except Exception as e:
            checks.append({"name": name, "url": url, "status": 0, "ms": (time.time() - t) * 1000, "detail": str(e)})
    return checks


def git_info(commits):
    def git(*a):
        r = subprocess.run(["git", *a], cwd=ROOT, capture_output=True, text=True, encoding="utf-8")
        return r.stdout.strip() if r.returncode == 0 else ""
    info = {"head": git("rev-parse", "--short=12", "HEAD"), "subjects": {}, "behind": None}
    for c in commits:
        info["subjects"][c] = git("log", "-1", "--format=%s", c)
    if commits:
        n = git("rev-list", "--count", "%s..origin/main" % commits[0])
        info["behind"] = int(n) if n.isdigit() else None
    return info


def gather(args):
    with concurrent.futures.ThreadPoolExecutor() as pool:
        f_srv = pool.submit(timed, server, args.host, args.user, args.key)
        f_d1 = pool.submit(timed, d1)
        f_web = pool.submit(timed, website)
        srv, accounts, web = f_srv.result(), f_d1.result(), f_web.result()
    commits = []
    if srv["ok"]:
        commits = [r["commit"] for r in srv["data"]["releases"]["recent"]]
    return {"generated": time.time(), "every": args.every, "server": srv, "accounts": accounts, "web": web,
            "git": timed(git_info, commits)}


def write(data, out):
    with open(os.path.join(HERE, "dashboard.html"), encoding="utf-8") as f:
        page = f.read()
    blob = json.dumps(data).replace("</", "<\\/")
    page = page.replace("/*__DATA__*/null", blob, 1)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    tmp = out + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write(page)
    os.replace(tmp, out)


def main():
    default_out = os.path.join(os.environ.get("LOCALAPPDATA") or os.path.expanduser("~"), "swbfo", "dashboard.html")
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--host", default=os.environ.get("SWBFO_SERVER_HOST") or "play.swbfo.com")
    ap.add_argument("--user", default="ops")
    ap.add_argument("--key", default=os.path.join(os.path.expanduser("~"), ".ssh", "swbfo_vps_ed25519"))
    ap.add_argument("--out", default=default_out)
    ap.add_argument("--no-open", action="store_true", help="write the page without opening it")
    ap.add_argument("--every", type=int, default=0, help="rewrite the page every N seconds (60 or more)")
    args = ap.parse_args()
    if args.every:
        args.every = max(60, args.every)

    opened = args.no_open
    while True:
        data = gather(args)
        write(data, args.out)
        parts = ", ".join("%s %s" % (k, "ok" if data[k]["ok"] else "FAILED: " + data[k]["error"])
                          for k in ("server", "accounts"))
        print("%s  wrote %s  (%s)" % (time.strftime("%H:%M:%S"), args.out, parts), flush=True)
        if not opened:
            webbrowser.open("file:///" + args.out.replace("\\", "/"))
            opened = True
        if not args.every:
            break
        time.sleep(args.every)


if __name__ == "__main__":
    main()
