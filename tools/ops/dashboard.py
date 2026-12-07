"""Ops dashboard: players, logins and the game server, live in a local page.

  python -I tools/ops/dashboard.py [--host <address>] [--port 8642] [--no-open]
  python -I tools/ops/dashboard.py --snapshot <file>     one self-contained HTML file

Serves http://127.0.0.1:<port>/ (this machine only: the page holds player emails
and IPs) and keeps it current while it runs:
  - the game server streams over one SSH session (dashboard_remote.py stream):
    a pulse (CPU, memory, network, galaxy unit, latest tick) every --pulse seconds
    and a full read-only scan (characters, sessions, battles, journal, jobs)
    every --full seconds; the session reconnects by itself if it drops;
  - swbfo.com and its API are checked every --web seconds;
  - accounts, sign-ins, emails and the usage guard come from D1 (wrangler, from
    web/api) every --d1 seconds (120 or more: each read counts against D1 rows).
The open page long-polls /data.json and redraws in place; "Scan now" asks every
source for a fresh read. Started a second time, it opens the running one.

The host comes from --host, SWBFO_SERVER_HOST, or play.swbfo.com; SSH uses
--key (default ~/.ssh/swbfo_vps_ed25519) as --user (default ops), connecting to
the name's IP address (known_hosts records the server by address).
"""
import argparse
import atexit
import concurrent.futures
import copy
import http.server
import json
import os
import queue
import shutil
import socket
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
import webbrowser

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
SITE = "https://swbfo.com"
TELEMETRY_KEEP = 3600  # seconds of pulses kept for the live charts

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
        return {"ok": True, "data": fn(*args), "seconds": time.time() - t, "at": time.time()}
    except Exception as e:  # each part fails on its own; the page says which
        return {"ok": False, "error": "%s: %s" % (type(e).__name__, e), "seconds": time.time() - t, "at": time.time()}


# ---------------------------------------------------------------- sources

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


def ssh_command(args, *remote_args):
    address = socket.gethostbyname(args.host)
    return address, ["ssh", "-i", args.key, "-o", "BatchMode=yes", "-o", "ConnectTimeout=20",
                     "-o", "ServerAliveInterval=15", "-o", "ServerAliveCountMax=3",
                     "%s@%s" % (args.user, address), " ".join(["sudo python3 -I -", *remote_args])]


def remote_script():
    with open(os.path.join(HERE, "dashboard_remote.py"), "rb") as f:
        return f.read()


def server_once(args):
    address, cmd = ssh_command(args)
    run = subprocess.run(cmd, input=remote_script(), capture_output=True, timeout=240)
    if run.returncode != 0:
        raise RuntimeError(run.stderr.decode(errors="replace").strip()[-400:] or "ssh exit %d" % run.returncode)
    data = json.loads(run.stdout)
    data["address"] = address
    data["host"] = args.host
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


def release_commits(server_part):
    return [r["commit"] for r in server_part["data"]["releases"]["recent"]] if server_part.get("ok") else []


# ---------------------------------------------------------------- live hub

PENDING = {"ok": False, "pending": True, "error": "awaiting first scan"}


class Hub:
    """The latest result of every source, a version that bumps on each change, and the pulse history."""

    def __init__(self, args):
        self.args = args
        self.cond = threading.Condition()
        self.version = 0
        self.parts = {"server": dict(PENDING), "accounts": dict(PENDING), "web": dict(PENDING), "git": dict(PENDING)}
        self.feeds = {
            "server": {"state": "connecting", "last": None, "error": "", "pulse_every": args.pulse,
                       "full_every": args.full, "last_full": None, "connected_at": None},
            "accounts": {"state": "waiting", "last": None, "every": args.d1},
            "web": {"state": "waiting", "last": None, "every": args.web},
        }
        self.telemetry = []
        self.wake = {k: threading.Event() for k in ("server", "accounts", "web")}
        self.proc = None
        self.cache = None

    def changed(self):  # call with self.cond held
        self.version += 1
        self.cache = None
        self.cond.notify_all()

    def snapshot_json(self):
        with self.cond:
            if self.cache is None:
                self.cache = json.dumps({"generated": time.time(), "live": True, "version": self.version,
                                         "feeds": self.feeds, "telemetry": self.telemetry, **self.parts}).encode()
            return self.version, self.cache

    def wait_newer(self, version, timeout):
        with self.cond:
            self.cond.wait_for(lambda: self.version > version, timeout=timeout)

    # --- game server stream
    def run_server(self):
        backoff = 5
        while True:
            self.feeds["server"]["state"] = "connecting"
            started = time.time()
            try:
                self.stream_once()
                err = "the stream ended"
            except Exception as e:
                err = "%s: %s" % (type(e).__name__, e)
            with self.cond:
                f = self.feeds["server"]
                f["state"], f["error"] = "down", err
                self.changed()
            if time.time() - started > 120:
                backoff = 5
            self.wake["server"].wait(backoff)
            self.wake["server"].clear()
            backoff = min(60, backoff * 2)

    def stream_once(self):
        a = self.args
        address, cmd = ssh_command(a, "stream", str(a.pulse), str(a.full))
        flags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
        proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                creationflags=flags)
        self.proc = proc
        self.feeds["server"]["connected_at"] = time.time()
        stderr_tail = []
        lines = queue.Queue()

        def pump_out():
            for line in proc.stdout:
                lines.put(line)
            lines.put(None)

        def pump_err():
            for line in proc.stderr:
                stderr_tail.append(line.decode(errors="replace").rstrip())
                del stderr_tail[:-6]

        threading.Thread(target=pump_out, daemon=True).start()
        threading.Thread(target=pump_err, daemon=True).start()
        try:
            proc.stdin.write(remote_script())
            proc.stdin.close()
            first = True
            while True:
                if self.wake["server"].is_set():  # "scan now": reconnect, which starts with a full scan
                    self.wake["server"].clear()
                    raise RuntimeError("restarted for a fresh scan")
                try:
                    line = lines.get(timeout=max(90, a.full * 2) if first else max(30, a.pulse * 6))
                except queue.Empty:
                    raise RuntimeError("no word from the server for a while")
                if line is None:
                    raise RuntimeError("\n".join(stderr_tail) or "ssh exited %s" % proc.poll())
                msg = json.loads(line)
                self.take(msg["kind"], msg["data"], address)
                first = False
        finally:
            if proc.poll() is None:
                proc.kill()
            self.proc = None

    def take(self, kind, data, address):
        now = time.time()
        git = None
        if kind == "full":
            data["address"], data["host"] = address, self.args.host
            part = {"ok": True, "data": data, "seconds": None, "at": now}
            git = timed(git_info, release_commits(part))
        with self.cond:
            f = self.feeds["server"]
            f["state"], f["last"], f["error"] = "streaming", now, ""
            if kind == "full":
                self.parts["server"] = part
                self.parts["git"] = git
                f["last_full"] = now
            elif self.parts["server"].get("ok"):
                srv = copy.copy(self.parts["server"]["data"])
                srv["now"] = data["now"]
                srv["system"] = dict(srv["system"], cpu_pct=data["cpu_pct"], load=data["load"],
                                     mem_total=data["mem_total"], mem_avail=data["mem_avail"])
                srv["services"] = dict(srv["services"], galaxy=data["galaxy"])
                if data["latest"]:
                    srv["perf"] = dict(srv["perf"], latest=dict(srv["perf"]["latest"], **data["latest"]))
                self.parts["server"] = dict(self.parts["server"], data=srv)
            if kind == "pulse":
                lat = data["latest"] or {}
                self.telemetry.append({"t": data["now"], "cpu": data["cpu_pct"],
                                       "mem": 1 - data["mem_avail"] / max(1, data["mem_total"]),
                                       "rx": data["rx_bps"], "tx": data["tx_bps"],
                                       "avg": lat.get("avg"), "worst": lat.get("worst"),
                                       "clients": lat.get("clients"), "kbs": lat.get("kbs"),
                                       "up": data["galaxy"].get("ActiveState") == "active"})
                cut = data["now"] - TELEMETRY_KEEP
                while self.telemetry and self.telemetry[0]["t"] < cut:
                    self.telemetry.pop(0)
            self.changed()

    # --- polled sources
    def run_polled(self, name, fn, every, min_gap):
        last = 0.0
        while True:
            with self.cond:
                self.feeds[name]["state"] = "reading"
                self.changed()
            result = timed(fn)
            last = time.time()
            with self.cond:
                self.parts[name] = result
                f = self.feeds[name]
                f["state"], f["last"] = ("ok" if result["ok"] else "failed"), last
                self.changed()
            while True:
                woke = self.wake[name].wait(every - (time.time() - last))
                self.wake[name].clear()
                if not woke or time.time() - last >= min_gap:
                    break

    def scan_now(self):
        for e in self.wake.values():
            e.set()

    def start(self):
        threading.Thread(target=self.run_server, daemon=True).start()
        threading.Thread(target=self.run_polled, args=("accounts", d1, self.args.d1, 60), daemon=True).start()
        threading.Thread(target=self.run_polled, args=("web", website, self.args.web, 10), daemon=True).start()
        atexit.register(lambda: self.proc and self.proc.poll() is None and self.proc.kill())


# ---------------------------------------------------------------- local web server

def make_handler(hub, port):
    allowed = {"127.0.0.1:%d" % port, "localhost:%d" % port}
    with open(os.path.join(HERE, "dashboard.html"), encoding="utf-8") as f:
        page = f.read().encode()

    class Handler(http.server.BaseHTTPRequestHandler):
        server_version = "swbfo-dashboard"

        def log_message(self, *a):
            pass

        def guard(self):
            # Only this machine's browser, by its own name (blocks DNS-rebinding pages reading player data).
            if self.headers.get("Host") not in allowed:
                self.send_error(403)
                return False
            origin = self.headers.get("Origin")
            if origin and urllib.parse.urlsplit(origin).netloc not in allowed:
                self.send_error(403)
                return False
            return True

        def reply(self, body, ctype, code=200):
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Referrer-Policy", "no-referrer")
            self.send_header("Content-Security-Policy", "default-src 'none'; script-src 'unsafe-inline'; "
                             "style-src 'unsafe-inline'; connect-src 'self'; img-src data:; frame-ancestors 'none'")
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            if not self.guard():
                return
            url = urllib.parse.urlsplit(self.path)
            if url.path == "/":
                self.reply(page, "text/html; charset=utf-8")
            elif url.path == "/data.json":
                q = urllib.parse.parse_qs(url.query)
                try:
                    after = int(q.get("after", ["-1"])[0])
                except ValueError:
                    after = -1
                hub.wait_newer(after, 25)
                _, body = hub.snapshot_json()
                self.reply(body, "application/json")
            elif url.path == "/health":
                self.reply(b"swbfo-dashboard", "text/plain")
            else:
                self.send_error(404)

        def do_POST(self):
            if not self.guard():
                return
            if self.path == "/scan":
                hub.scan_now()
                self.reply(b"{}", "application/json")
            else:
                self.send_error(404)

    return Handler


def already_running(port):
    try:
        with urllib.request.urlopen("http://127.0.0.1:%d/health" % port, timeout=3) as r:
            return r.read() == b"swbfo-dashboard"
    except Exception:
        return False


def serve(args):
    url = "http://127.0.0.1:%d/" % args.port
    try:
        httpd = http.server.ThreadingHTTPServer(("127.0.0.1", args.port), None)
    except OSError:
        if already_running(args.port):
            print("The dashboard is already running: opening %s" % url)
            if not args.no_open:
                webbrowser.open(url)
            return
        raise
    httpd.daemon_threads = True
    hub = Hub(args)
    httpd.RequestHandlerClass = make_handler(hub, args.port)
    hub.start()
    print("SWBFO ops dashboard live at %s  (Ctrl+C or close this window to stop)" % url, flush=True)
    print("  game server %s: pulse every %ds, full scan every %ds; website every %ds; D1 every %ds"
          % (args.host, args.pulse, args.full, args.web, args.d1), flush=True)
    if not args.no_open:
        webbrowser.open(url)
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        pass


# ---------------------------------------------------------------- one-off file

def snapshot(args):
    with concurrent.futures.ThreadPoolExecutor() as pool:
        f_srv = pool.submit(timed, server_once, args)
        f_d1 = pool.submit(timed, d1)
        f_web = pool.submit(timed, website)
        srv, accounts, web = f_srv.result(), f_d1.result(), f_web.result()
    data = {"generated": time.time(), "live": False, "server": srv, "accounts": accounts, "web": web,
            "git": timed(git_info, release_commits(srv)), "telemetry": []}
    with open(os.path.join(HERE, "dashboard.html"), encoding="utf-8") as f:
        page = f.read()
    page = page.replace("/*__DATA__*/null", json.dumps(data).replace("</", "<\\/"), 1)
    out = os.path.abspath(args.snapshot)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out + ".tmp", "w", encoding="utf-8") as f:
        f.write(page)
    os.replace(out + ".tmp", out)
    print("wrote %s (server %s, accounts %s). It holds player emails and IPs: keep it local."
          % (out, "ok" if srv["ok"] else srv["error"], "ok" if accounts["ok"] else accounts["error"]))
    if not args.no_open:
        webbrowser.open("file:///" + out.replace("\\", "/"))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--host", default=os.environ.get("SWBFO_SERVER_HOST") or "play.swbfo.com")
    ap.add_argument("--user", default="ops")
    ap.add_argument("--key", default=os.path.join(os.path.expanduser("~"), ".ssh", "swbfo_vps_ed25519"))
    ap.add_argument("--port", type=int, default=8642)
    ap.add_argument("--pulse", type=int, default=5, help="seconds between game-server pulses (2 or more)")
    ap.add_argument("--full", type=int, default=60, help="seconds between full game-server scans (30 or more)")
    ap.add_argument("--web", type=int, default=60, help="seconds between website checks (15 or more)")
    ap.add_argument("--d1", type=int, default=300, help="seconds between D1 reads (120 or more)")
    ap.add_argument("--no-open", action="store_true", help="do not open the browser")
    ap.add_argument("--snapshot", metavar="FILE", help="write one self-contained page and exit")
    args = ap.parse_args()
    args.pulse, args.full = max(2, args.pulse), max(30, args.full)
    args.web, args.d1 = max(15, args.web), max(120, args.d1)
    if args.snapshot:
        snapshot(args)
    else:
        serve(args)


if __name__ == "__main__":
    sys.exit(main())
