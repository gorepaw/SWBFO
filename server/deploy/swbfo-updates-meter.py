#!/usr/bin/env python3
"""The portable update channel's monthly byte budget (docs/DISTRIBUTION.md, "The portable channel").

Contabo bills no traffic (the VPS plan's traffic is unlimited under fair use),
so serving can't cost anything; this is the project's hard cap anyway (an
outage beats any excess, or a fair-use throttle that would lag the game).
Every 5 minutes (swbfo-updates-meter.timer, as root) it adds up the bytes
nginx sent this calendar month (UTC) from the channel's access log
(log_format swbfo_bytes: "$msec $bytes_sent $status") and, at BUDGET_BYTES,
creates <root>/CLOSED: nginx then answers 503 until the month turns, when the
file is removed. nginx's own limits (limit_rate, limit_conn) bound what can go
out between two runs: 24 connections x 2 MB/s x 300 s is under 15 GB.

The log is rotated here, not by logrotate: past 64 MB it's renamed, nginx
reopens its logs, and the rest of the old file is counted before it's deleted.
"""
import json
import os
import subprocess
import time

BUDGET_BYTES = 1_000_000_000_000  # 1 TB a month: ~150 full portable downloads
LOG = "/var/log/swbfo-updates/access.log"
STATE = "/var/lib/swbfo-updates/meter.json"
CLOSED = "/srv/swbfo-updates/CLOSED"
ROTATE_AT = 64 << 20


def count(path, offset, month):
    """Bytes sent in `month` in complete lines of path from offset; returns (bytes, new offset)."""
    total = 0
    try:
        with open(path, "rb") as f:
            f.seek(offset)
            data = f.read()
    except FileNotFoundError:
        return 0, 0
    end = data.rfind(b"\n") + 1
    for line in data[:end].splitlines():
        parts = line.split()
        try:
            at, sent = float(parts[0]), int(parts[1])
        except (IndexError, ValueError):
            continue
        if time.strftime("%Y-%m", time.gmtime(at)) == month:
            total += sent
    return total, offset + end


def main():
    month = time.strftime("%Y-%m", time.gmtime())
    try:
        with open(STATE, encoding="utf-8") as f:
            state = json.load(f)
    except (FileNotFoundError, ValueError):
        state = {}
    if state.get("month") != month:
        state = {"month": month, "bytes": 0, "offset": state.get("offset", 0), "inode": state.get("inode")}
    try:
        st = os.stat(LOG)
        if st.st_ino != state.get("inode") or st.st_size < state.get("offset", 0):
            state["inode"], state["offset"] = st.st_ino, 0
    except FileNotFoundError:
        state["inode"], state["offset"] = None, 0
    sent, state["offset"] = count(LOG, state["offset"], month)
    state["bytes"] += sent
    if state["offset"] > ROTATE_AT:
        old = LOG + ".1"
        os.replace(LOG, old)
        subprocess.run(["nginx", "-s", "reopen"], check=False)
        time.sleep(2)
        sent, _ = count(old, state["offset"], month)
        state["bytes"] += sent
        os.remove(old)
        state["inode"], state["offset"] = None, 0
    state["budget"] = BUDGET_BYTES
    state["closed"] = state["bytes"] >= BUDGET_BYTES
    if state["closed"] and not os.path.exists(CLOSED):
        with open(CLOSED, "w", encoding="utf-8") as f:
            f.write("the portable channel's %d-byte budget for %s is spent\n" % (BUDGET_BYTES, month))
    elif not state["closed"] and os.path.exists(CLOSED):
        os.remove(CLOSED)
    os.makedirs(os.path.dirname(STATE), exist_ok=True)
    with open(STATE + ".tmp", "w", encoding="utf-8") as f:
        json.dump(state, f)
    os.chmod(STATE + ".tmp", 0o644)
    os.replace(STATE + ".tmp", STATE)


if __name__ == "__main__":
    main()
