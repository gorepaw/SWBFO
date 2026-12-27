"""Runs ON the game server (sent over SSH by dashboard.py, as root via sudo).

Read-only: opens the database with mode=ro, reads journald, systemd and /proc.

  python3 -I -                     one full scan, printed as one JSON document
  python3 -I - stream P F [LIFE]   one JSON line every P seconds: a full scan every F
                                   seconds and a light "pulse" (CPU, memory, network,
                                   the galaxy unit, the latest tick) in between; exits
                                   after LIFE seconds (default 6 h) or when the reader
                                   goes away
"""
import calendar
import json
import os
import re
import shutil
import sqlite3
import subprocess
import sys
import time

DB = "/var/lib/swbfo/swbfo.sqlite"
UNIT = "swbfo-galaxy.service"
EVENT_DAYS = 30
NOW = time.time()


def sh(*args):
    try:
        return subprocess.run(args, capture_output=True, text=True, timeout=120).stdout
    except Exception:
        return ""


def read(path, default=""):
    try:
        with open(path) as f:
            return f.read()
    except OSError:
        return default


# ---------------------------------------------------------------- system

def cpu_percent():
    def sample():
        parts = [int(x) for x in read("/proc/stat").split("\n")[0].split()[1:]]
        idle = parts[3] + parts[4]
        return idle, sum(parts)
    i1, t1 = sample()
    time.sleep(0.5)
    i2, t2 = sample()
    return 100.0 * (1 - (i2 - i1) / max(1, t2 - t1))


def system():
    mem = {}
    for line in read("/proc/meminfo").splitlines():
        k, v = line.split(":", 1)
        mem[k] = int(v.split()[0]) * 1024
    disk = shutil.disk_usage("/")
    osr = dict(re.findall(r'^(\w+)="?([^"\n]*)"?$', read("/etc/os-release"), re.M))
    dev = re.search(r"\bdev (\S+)", sh("ip", "route", "show", "default"))
    net = {}
    if dev:
        for line in read("/proc/net/dev").splitlines():
            if line.strip().startswith(dev.group(1) + ":"):
                f = line.split(":", 1)[1].split()
                net = {"iface": dev.group(1), "rx": int(f[0]), "tx": int(f[8])}
    ssh_fail = sum(1 for line in sh("journalctl", "-u", "ssh", "--since", "-24h", "--no-pager", "-o", "cat").splitlines()
                   if "Invalid user" in line or "authenticating user" in line)
    return {
        "hostname": os.uname().nodename,
        "os": osr.get("PRETTY_NAME", ""),
        "kernel": os.uname().release,
        "uptime": float(read("/proc/uptime", "0 0").split()[0]),
        "load": [float(x) for x in read("/proc/loadavg").split()[:3]],
        "cpus": os.cpu_count(),
        "cpu_pct": cpu_percent(),
        "mem_total": mem.get("MemTotal", 0),
        "mem_avail": mem.get("MemAvailable", 0),
        "disk_total": disk.total,
        "disk_used": disk.used,
        "net": net,
        "reboot_required": os.path.exists("/var/run/reboot-required"),
        "ssh_rejected_24h": ssh_fail,
    }


def releases():
    base = "/opt/swbfo/releases"
    try:
        current = os.path.basename(os.readlink("/opt/swbfo/current"))
    except OSError:
        current = ""
    items = []
    try:
        for name in os.listdir(base):
            items.append({"commit": name, "time": os.path.getmtime(os.path.join(base, name))})
    except OSError:
        pass
    items.sort(key=lambda r: r["time"], reverse=True)
    return {"current": current, "recent": items[:8], "count": len(items)}


def unit_props(unit, props):
    out = {}
    for line in sh("systemctl", "show", unit, "--timestamp=unix", "-p", ",".join(props)).splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            if v.startswith("@"):
                v = float(v[1:])
            elif re.match(r"^\w{3} \d{4}-\d\d-\d\d \d\d:\d\d:\d\d UTC$", v):  # timers ignore --timestamp
                v = float(calendar.timegm(time.strptime(v[4:], "%Y-%m-%d %H:%M:%S UTC")))
            elif v.isdigit():
                v = int(v)
            elif v == "[not set]":
                v = None
            out[k] = v
    return out


def galaxy_unit():
    galaxy = unit_props(UNIT, ["ActiveState", "SubState", "ActiveEnterTimestamp", "NRestarts", "MemoryCurrent",
                               "MemoryPeak", "CPUUsageNSec", "MainPID", "TasksCurrent"])
    pid = galaxy.get("MainPID") or 0
    udp = 0
    if pid:
        udp = sum(1 for line in sh("ss", "-ulpn").splitlines() if "pid=%d," % pid in line)
    galaxy["udp_ports"] = udp
    return galaxy


def services():
    galaxy = galaxy_unit()
    jobs = []
    for name, desc in (("swbfo-backup", "Nightly database backup to R2"),
                       ("swbfo-account-cleanup", "Remove deleted accounts' characters")):
        svc = unit_props(name + ".service", ["Result", "ExecMainStatus", "ExecMainExitTimestamp", "ActiveState"])
        tmr = unit_props(name + ".timer", ["LastTriggerUSec", "NextElapseUSecRealtime", "ActiveState"])
        tail = sh("journalctl", "-u", name + ".service", "--since", "-3d", "--no-pager", "-o", "cat", "-n", "4").strip()
        jobs.append({"name": name, "desc": desc, "result": svc.get("Result"), "status": svc.get("ExecMainStatus"),
                     "last_exit": svc.get("ExecMainExitTimestamp"), "last_run": tmr.get("LastTriggerUSec"),
                     "next_run": tmr.get("NextElapseUSecRealtime"), "timer": tmr.get("ActiveState"),
                     "log": tail.splitlines()[-4:]})
    return {"galaxy": galaxy, "jobs": jobs}


# ---------------------------------------------------------------- journal

LINE = re.compile(r"^(\d+\.\d+) \S+ ([^\[:]+)(?:\[(\d+)\])?: (.*)$")
STAMP = re.compile(r"^\[\s*[\d.]+\]\s*")
JOIN = re.compile(r"^(.+?) joined from ([\d.:a-fA-F\[\]]+):(\d+) as entity (\d+) \((new|returning) character (\d+)\)")
# Every way the server logs a client going (core/src/server.cpp): a goodbye,
# silence past client_timeout (closed or killed without one), or a transfer
# to another server that never said goodbye. Missing one left a session
# "online" until the next restart.
LEFT = re.compile(r"^(.+?) \(entity (\d+)\) (?:left|timed out|transferred)$")
SLOW = re.compile(r"^slow pass: (\d+) ms")
TICK = re.compile(r"^tick (\d+), (\d+) client\(s\)")
PERF = re.compile(r"^perf: tick ([\d.]+) ms avg, ([\d.]+) ms worst \((\d+)% of budget\), npcs (\d+) simulated / (\d+) frozen"
                  r".*?snapshots ([\d.]+) KB/s out")


def journal(since, grep):
    args = ["journalctl", "-u", UNIT, "--since", since, "--no-pager", "-o", "short-unix"]
    out = sh(*args, "-g", grep)
    if not out.strip():  # journalctl without pcre2: filter here instead
        rx = re.compile(grep)
        out = "\n".join(line for line in sh(*args).splitlines() if rx.search(line))
    for line in out.splitlines():
        m = LINE.match(line)
        if m:
            yield float(m.group(1)), m.group(2), int(m.group(3) or 0), STAMP.sub("", m.group(4))


def events(current_pid):
    sessions, open_by, restarts, slow = [], {}, [], {}
    pattern = r"(joined from|\) left|\) timed out|\) transferred|^Started |^Stopping |stopped; saved|slow pass:)"
    for t, prog, pid, msg in journal("-%dd" % EVENT_DAYS, pattern):
        if msg.startswith("battle "):
            continue
        if prog == "systemd":
            if msg.startswith("Started "):
                restarts.append(t)
            elif msg.startswith("Stopping "):
                for s in open_by.values():
                    s["end"] = t
                open_by.clear()
            continue
        m = JOIN.match(msg)
        if m:
            s = {"name": m.group(1), "ip": m.group(2), "entity": int(m.group(4)), "new": m.group(5) == "new",
                 "char": int(m.group(6)), "start": t, "end": None, "pid": pid}
            sessions.append(s)
            open_by[(pid, s["entity"])] = s
            continue
        m = LEFT.match(msg)
        if m:
            s = open_by.pop((pid, int(m.group(2))), None)
            if s:
                s["end"] = t
            continue
        m = SLOW.match(msg)
        if m:
            day = time.strftime("%Y-%m-%d", time.gmtime(t))
            d = slow.setdefault(day, {"count": 0, "worst": 0})
            d["count"] += 1
            d["worst"] = max(d["worst"], int(m.group(1)))
    for s in sessions:
        s["online"] = s["end"] is None and s["pid"] == current_pid
        if s["end"] is None and not s["online"]:
            s["end"] = s["start"]  # lost its leave line: count no time
        del s["pid"]
    return sessions, restarts, slow


def perf(since="-24h"):
    buckets = {}
    last_tick = None
    latest = {}
    for t, prog, pid, msg in journal(since,r"\] (tick [0-9]+, |perf: tick )"):
        b = buckets.setdefault(int(t // 300) * 300, {"avg": [], "worst": 0, "clients": 0, "kbs": [], "tps": [], "npcs": 0})
        m = TICK.match(msg)
        if m:
            tick, clients = int(m.group(1)), int(m.group(2))
            b["clients"] = max(b["clients"], clients)
            if last_tick and last_tick[2] == pid and 0 < t - last_tick[0] < 30 and tick > last_tick[1]:
                b["tps"].append((tick - last_tick[1]) / (t - last_tick[0]))
            last_tick = (t, tick, pid)
            latest["clients"], latest["tick_time"] = clients, t
            continue
        m = PERF.match(msg)
        if m:
            b["avg"].append(float(m.group(1)))
            b["worst"] = max(b["worst"], float(m.group(2)))
            b["kbs"].append(float(m.group(6)))
            b["npcs"] = max(b["npcs"], int(m.group(4)))
            latest.update(avg=float(m.group(1)), worst=float(m.group(2)), budget=int(m.group(3)),
                          npcs_sim=int(m.group(4)), npcs_frozen=int(m.group(5)), kbs=float(m.group(6)))
    series = []
    for k in sorted(buckets):
        b = buckets[k]
        series.append({"t": k, "avg": sum(b["avg"]) / len(b["avg"]) if b["avg"] else None, "worst": b["worst"],
                       "clients": b["clients"], "kbs": sum(b["kbs"]) / len(b["kbs"]) if b["kbs"] else None,
                       "tps": min(b["tps"]) if b["tps"] else None, "npcs": b["npcs"]})
    return {"series": series, "latest": latest}


# ---------------------------------------------------------------- database

def database():
    con = sqlite3.connect("file:%s?mode=ro" % DB, uri=True)
    con.row_factory = sqlite3.Row
    q = lambda sql, *a: [dict(r) for r in con.execute(sql, a)]
    chars = q("""
      SELECT c.id, c.name, c.species, c.gender, c.location, c.credits, c.experience, c.faction_points,
        (SELECT value FROM character_extras e WHERE e.owner_id = c.id AND e.key = 'account') AS account,
        (SELECT value FROM character_extras e WHERE e.owner_id = c.id AND e.key = 'bank_credits') AS bank_credits,
        (SELECT COUNT(*) FROM items i WHERE i.owner_id = c.id) AS items,
        (SELECT COUNT(*) FROM quests x WHERE x.owner_id = c.id AND x.done) AS quests_done,
        (SELECT COUNT(*) FROM quests x WHERE x.owner_id = c.id AND NOT x.done) AS quests_open,
        (SELECT COUNT(*) FROM professions p WHERE p.owner_id = c.id) AS professions,
        (SELECT COALESCE(SUM(xp), 0) FROM professions p WHERE p.owner_id = c.id) AS profession_xp,
        (SELECT group_concat(substr(key, 9), ', ') FROM character_extras e
           WHERE e.owner_id = c.id AND e.key LIKE 'trained:%') AS trained
      FROM characters c ORDER BY c.id""")
    for c in chars:
        try:
            c["bank_credits"] = int(c["bank_credits"] or 0)
        except ValueError:
            c["bank_credits"] = 0
    matches = q("SELECT * FROM match_telemetry ORDER BY id DESC LIMIT 25")
    players = q("""
      SELECT p.name, COUNT(*) AS matches, SUM(p.kills) AS kills, SUM(p.deaths) AS deaths, SUM(p.captures) AS captures,
        SUM(CASE WHEN m.winner = p.team THEN 1 ELSE 0 END) AS wins
      FROM match_participants p JOIN match_telemetry m ON m.id = p.match_id
      WHERE p.bot = 0 GROUP BY p.name ORDER BY matches DESC""")
    professions = q("""SELECT profession_id AS id, COUNT(*) AS chars, SUM(xp) AS xp FROM professions
                       GROUP BY profession_id ORDER BY chars DESC, xp DESC""")
    quests = q("""SELECT quest_id AS id, SUM(done) AS done, SUM(NOT done) AS open FROM quests
                  GROUP BY quest_id ORDER BY done DESC, open DESC LIMIT 15""")
    counts = {t: con.execute("SELECT COUNT(*) FROM %s" % t).fetchone()[0]
              for t in ("characters", "items", "quests", "professions", "match_telemetry", "match_participants",
                        "loadouts", "material_vault", "faction_reputation")}
    size = sum(os.path.getsize(DB + s) for s in ("", "-wal") if os.path.exists(DB + s))
    return {"characters": chars, "matches": matches, "match_players": players, "professions": professions,
            "quests": quests, "counts": counts, "size": size}


def full():
    global NOW
    NOW = time.time()
    svc = services()
    sessions, restarts, slow = events(svc["galaxy"].get("MainPID") or 0)
    return {"now": NOW, "system": system(), "releases": releases(), "services": svc,
            "sessions": sessions, "restarts": restarts, "slow": slow, "perf": perf(),
            "db": database(), "event_days": EVENT_DAYS}


# ---------------------------------------------------------------- stream

def counters():
    cpu = [int(x) for x in read("/proc/stat").split("\n")[0].split()[1:]]
    mem = {}
    for line in read("/proc/meminfo").splitlines():
        k, v = line.split(":", 1)
        mem[k] = int(v.split()[0]) * 1024
    rx = tx = 0
    dev = re.search(r"\bdev (\S+)", sh("ip", "route", "show", "default"))
    if dev:
        for line in read("/proc/net/dev").splitlines():
            if line.strip().startswith(dev.group(1) + ":"):
                f = line.split(":", 1)[1].split()
                rx, tx = int(f[0]), int(f[8])
    return {"t": time.time(), "idle": cpu[3] + cpu[4], "total": sum(cpu), "rx": rx, "tx": tx,
            "mem_total": mem.get("MemTotal", 0), "mem_avail": mem.get("MemAvailable", 0)}


def pulse(prev):
    c = counters()
    dt = max(0.001, c["t"] - prev["t"])
    return c, {"now": c["t"], "galaxy": galaxy_unit(), "latest": perf("-40s")["latest"],
               "cpu_pct": 100.0 * (1 - (c["idle"] - prev["idle"]) / max(1, c["total"] - prev["total"])),
               "load": [float(x) for x in read("/proc/loadavg").split()[:3]],
               "mem_total": c["mem_total"], "mem_avail": c["mem_avail"],
               "rx_bps": max(0, c["rx"] - prev["rx"]) / dt, "tx_bps": max(0, c["tx"] - prev["tx"]) / dt}


def emit(kind, data):
    try:
        sys.stdout.write(json.dumps({"kind": kind, "data": data}) + "\n")
        sys.stdout.flush()
    except (BrokenPipeError, OSError):
        sys.exit(0)  # the dashboard went away


def stream(pulse_every, full_every, life):
    start = time.time()
    last_full = 0.0
    prev = counters()
    time.sleep(0.5)
    while time.time() - start < life:
        t = time.time()
        if t - last_full >= full_every:
            emit("full", full())
            last_full = time.time()
        else:
            prev, p = pulse(prev)
            emit("pulse", p)
        time.sleep(max(0.5, pulse_every - (time.time() - t)))


if len(sys.argv) > 1 and sys.argv[1] == "stream":
    stream(max(2.0, float(sys.argv[2])), max(30.0, float(sys.argv[3])),
           float(sys.argv[4]) if len(sys.argv) > 4 else 6 * 3600)
else:
    print(json.dumps(full()))
