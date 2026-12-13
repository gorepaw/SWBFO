"""Sum up a one-battlefield balance campaign (swbfo_balance run --detail).

  python -I tools/balance/detail_report.py <balance.sqlite> [--run <id>]... [--json <out.json>] [--cell <m>]

Reads the balance_* and balance_detail_* tables (never a game server's
database) and prints how the battles tend to go: who wins and how surely,
where the tickets go (deaths against bleed), which posts change hands and
when, what kills whom and where, spawns by post, vehicles' and turrets'
worth, objectives, and how early the winner shows. --json writes the same
figures (with death-map grids, --cell metres a square) for a findings page.
Teams are the battlefield's: 0 and 1 its two sides, 2 its natives.
Standard library only.
"""
import argparse
import collections
import json
import math
import sqlite3
import statistics
import sys


def wilson(k, n, z=1.959964):
    if n == 0:
        return (0.0, 1.0)
    p = k / n
    d = 1 + z * z / n
    c = (p + z * z / (2 * n)) / d
    h = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / d
    return (max(0.0, c - h), min(1.0, c + h))


def pct(x):
    return f"{100 * x:5.1f}%"


def med(xs):
    return statistics.median(xs) if xs else float("nan")


def weapon_kind(weapon, victim_vehicle=""):
    if not weapon:
        return "no one (fall, sea, bounds)"
    if weapon.startswith("vehicle:tur_"):
        return "turret"
    if weapon.startswith("vehicle:"):
        return "vehicle"
    return "infantry"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("db")
    ap.add_argument("--run", type=int, action="append", default=[])
    ap.add_argument("--json")
    ap.add_argument("--cell", type=float, default=20.0)
    a = ap.parse_args()

    db = sqlite3.connect(f"file:{a.db}?mode=ro", uri=True)
    db.row_factory = sqlite3.Row
    if db.execute("SELECT 1 FROM sqlite_master WHERE name = 'match_telemetry'").fetchone():
        sys.exit("that's a game server's database; balance data lives in its own file")
    runs = a.run or [r[0] for r in db.execute("SELECT id FROM balance_runs")]
    qs = ",".join("?" * len(runs))
    matches = [dict(r) for r in db.execute(
        f"SELECT * FROM balance_matches WHERE run_id IN ({qs}) ORDER BY id", runs)]
    if not matches:
        sys.exit("no battles in those runs")
    ids = [m["id"] for m in matches]
    mq = ",".join("?" * len(ids))
    by_id = {m["id"]: m for m in matches}
    team_names = [matches[0]["team1"], matches[0]["team2"], "natives"]
    out = {"runs": runs, "teams": team_names, "battlefield": matches[0]["battlefield"]}
    P = print

    def rows(sql, *extra):
        return [dict(r) for r in db.execute(sql.replace("{ids}", mq), ids + list(extra))]

    # --- Outcomes ---------------------------------------------------------
    fin = [m for m in matches if m["outcome"] == "finished"]
    wins = collections.Counter(m["winner"] for m in fin)
    decisive = wins[0] + wins[1]
    lo, hi = wilson(wins[0], decisive)
    P(f"== {matches[0]['map']} ({matches[0]['era']} {matches[0]['mode']}), runs {runs}: {len(matches)} battles, "
      f"{len(fin)} finished, {len(matches) - len(fin)} timed out / slow / error")
    P(f"   {team_names[0]} won {wins[0]}, {team_names[1]} won {wins[1]}, draws {wins[-1]}: "
      f"{team_names[0]} {pct(wins[0] / max(decisive, 1))} [{pct(lo)} - {pct(hi)}]")
    durs = [m["duration"] for m in fin]
    P(f"   length: median {med(durs) / 60:.1f} min (min {min(durs, default=0) / 60:.1f}, max {max(durs, default=0) / 60:.1f})")
    margins = [m["tickets1"] - m["tickets2"] for m in fin]
    P(f"   final tickets {team_names[0]} - {team_names[1]}: median {med(margins):+.0f}; "
      f"winner kept median {med([max(m['tickets1'], m['tickets2']) for m in fin]):.0f}")
    out["outcomes"] = {"battles": len(matches), "finished": len(fin), "wins": [wins[0], wins[1]], "draws": wins[-1],
                       "ci": [lo, hi], "median_minutes": med(durs) / 60 if durs else None,
                       "margins": margins, "durations": durs}

    # --- Tickets: deaths against bleed ----------------------------------
    deaths = collections.Counter()
    for r in rows("SELECT match_id, victim_team, COUNT(*) n FROM balance_detail_kills WHERE match_id IN ({ids}) "
                  "GROUP BY 1, 2"):
        deaths[(r["match_id"], r["victim_team"])] = r["n"]
    start = rows("SELECT match_id, tickets1, tickets2 FROM balance_detail_timeline WHERE match_id IN ({ids}) "
                 "AND t = (SELECT MIN(t) FROM balance_detail_timeline t2 WHERE t2.match_id = balance_detail_timeline.match_id)")
    start_t = {r["match_id"]: (r["tickets1"], r["tickets2"]) for r in start}
    P("\n== Where the tickets went (finished battles, per battle)")
    tick = {}
    for team in (0, 1):
        d = [deaths[(m["id"], team)] for m in fin]
        # Starting tickets: the largest first timeline sample (taken at 10 s live).
        first = max((s[team] for s in start_t.values()), default=0)
        bleed = [max(0.0, first - m[f"tickets{team + 1}"] - deaths[(m["id"], team)]) for m in fin]
        P(f"   {team_names[team]:12} deaths {statistics.mean(d) if d else 0:6.1f}   bleed {statistics.mean(bleed) if bleed else 0:6.1f}"
          f"   (start {first:.0f})")
        tick[team] = {"deaths": statistics.mean(d) if d else 0, "bleed": statistics.mean(bleed) if bleed else 0,
                      "start": first}
    nd = [deaths[(m["id"], 2)] for m in fin]
    P(f"   natives      deaths {statistics.mean(nd) if nd else 0:6.1f}   (cost no one tickets)")
    out["tickets"] = tick

    # --- Posts ------------------------------------------------------------
    P("\n== Command posts")
    changes = rows("SELECT * FROM balance_detail_posts WHERE match_id IN ({ids}) ORDER BY match_id, t")
    per_match = collections.Counter(c["match_id"] for c in changes)
    caps = [per_match[m["id"]] for m in matches]
    P(f"   changes of hands a battle (incl. going neutral): median {med(caps)}, "
      f"none in {sum(1 for c in caps if c == 0)} of {len(caps)} battles")
    tl = rows("SELECT match_id, t, owners, contested, alive1, alive2, alive3, driving1, driving2 FROM "
              "balance_detail_timeline WHERE match_id IN ({ids}) ORDER BY match_id, t")
    post_names = []
    for c in changes:
        if c["post"] not in post_names:
            post_names.append(c["post"])
    nposts = len(tl[0]["owners"]) if tl else 0
    held = [[0, 0, 0] for _ in range(nposts)]
    contested = [0] * nposts
    for r in tl:
        for i, ch in enumerate(r["owners"]):
            held[i][0 if ch == "1" else 1 if ch == "2" else 2] += 1
            contested[i] += r["contested"][i] == "1"
    first_owner = tl[0]["owners"] if tl else ""
    posts_out = []
    by_post = collections.defaultdict(list)
    for c in changes:
        by_post[c["post"]].append(c)
    # (The timeline's characters follow the battlefield's post order.)
    for i in range(nposts):
        n = sum(held[i]) or 1
        P(f"   post {i + 1}: started {first_owner[i] if first_owner else '?'}; held {team_names[0]} {pct(held[i][0] / n)}, "
          f"{team_names[1]} {pct(held[i][1] / n)}, neutral {pct(held[i][2] / n)}; contested {pct(contested[i] / n)}")
        posts_out.append({"held": [h / n for h in held[i]], "contested": contested[i] / n,
                          "start": first_owner[i] if first_owner else "?"})
    for name, cs in by_post.items():
        fallen = {c["match_id"] for c in cs}
        firsts = [min(c["t"] for c in cs if c["match_id"] == mid) for mid in fallen]
        to = collections.Counter(c["to_team"] for c in cs)
        P(f"   {name}: changed in {len(fallen)} of {len(matches)} battles, first at median {med(firsts) / 60:.1f} min; "
          f"to {team_names[0]} {to[0]}, to {team_names[1]} {to[1]}, neutralized {to[-1]}")
    out["posts"] = posts_out
    out["post_changes"] = {name: {"battles": len({c['match_id'] for c in cs}),
                                  "to": collections.Counter(c['to_team'] for c in cs)} for name, cs in by_post.items()}

    # --- Kills ------------------------------------------------------------
    kills = rows("SELECT * FROM balance_detail_kills WHERE match_id IN ({ids})")
    P(f"\n== Kills ({len(kills)}; {len(kills) / len(matches):.0f} a battle)")
    kind = collections.Counter()
    for k in kills:
        kind[(k["attacker_team"], k["victim_team"], weapon_kind(k["weapon"]) if not k["self"] else "own blast")] += 1
    for at in (0, 1, 2, -1):
        row = {key[1:]: n for key, n in kind.items() if key[0] == at}
        if not row:
            continue
        tot = sum(row.values())
        P(f"   by {team_names[at] if at >= 0 else 'no one'} ({tot / len(matches):.1f} a battle):")
        for (vt, wk), n in sorted(row.items(), key=lambda x: -x[1]):
            P(f"      {wk:28} on {team_names[vt]:12} {n / len(matches):6.1f}  ({pct(n / tot)})")
    for team in (0, 1):
        spent = sum(1 for k in kills if k["attacker_team"] == team and k["victim_team"] == 2)
        allk = sum(1 for k in kills if k["attacker_team"] == team and k["victim_team"] not in (team,))
        if allk:
            P(f"   {team_names[team]} spent {pct(spent / allk)} of its kills on natives")
    P("   top killers by weapon (kills a battle, side):")
    wk = collections.Counter((k["weapon"] or "-", k["attacker_team"]) for k in kills if not k["self"])
    for (w, t), n in wk.most_common(25):
        P(f"      {w:40} {team_names[t] if t >= 0 else 'no one':12} {n / len(matches):6.1f}")
    out["weapons"] = [{"weapon": w, "team": t, "per_battle": n / len(matches)} for (w, t), n in wk.most_common(40)]
    out["kill_kinds"] = [{"attacker": k[0], "victim": k[1], "kind": k[2], "per_battle": n / len(matches)}
                         for k, n in kind.items()]
    dist = collections.defaultdict(list)
    for k in kills:
        if k["attacker_team"] in (0, 1) and not k["self"]:
            dist[(k["attacker_team"], weapon_kind(k["weapon"]))].append(math.hypot(k["vx"] - k["ax"], k["vz"] - k["az"]))
    P("   kill range (median m):  " + "  ".join(f"{team_names[t]} {w} {med(v):.0f}" for (t, w), v in sorted(dist.items())))

    # --- Where people die --------------------------------------------------
    cell = a.cell
    grids = {}
    for team in (0, 1, 2):
        g = collections.Counter()
        for k in kills:
            if k["victim_team"] == team:
                g[(math.floor(k["vx"] / cell), math.floor(k["vz"] / cell))] += 1
        grids[team] = g
        top = g.most_common(6)
        P(f"   {team_names[team]} die most at (x z, {cell:.0f} m squares): " +
          ", ".join(f"{(x + .5) * cell:.0f} {(z + .5) * cell:.0f}: {n / len(matches):.1f}" for (x, z), n in top))
    out["death_grid"] = {"cell": cell, "teams": {str(t): [[x, z, n] for (x, z), n in g.items()] for t, g in grids.items()}}
    out["kill_points"] = [[k["victim_team"], k["attacker_team"], round(k["vx"], 1), round(k["vz"], 1),
                           round(k["ax"], 1), round(k["az"], 1), weapon_kind(k["weapon"])] for k in kills[:20000]]

    # --- Spawns -----------------------------------------------------------
    P("\n== Spawns by post (a battle)")
    sp = rows("SELECT team, post, COUNT(*) n FROM balance_detail_spawns WHERE match_id IN ({ids}) GROUP BY 1, 2")
    out["spawns"] = []
    for r in sorted(sp, key=lambda r: (r["team"], -r["n"])):
        P(f"   {team_names[r['team']]:12} {r['post']:34} {r['n'] / len(matches):6.1f}")
        out["spawns"].append({"team": r["team"], "post": r["post"], "per_battle": r["n"] / len(matches)})

    # --- Vehicles and turrets ----------------------------------------------
    P("\n== Vehicles and turrets (a battle: seconds manned, spawned, destroyed, kills)")
    veh = rows("SELECT team, class, SUM(seconds) s, SUM(spawned) sp, SUM(destroyed) d FROM balance_detail_vehicles "
               "WHERE match_id IN ({ids}) GROUP BY 1, 2")
    vk = collections.Counter((k["weapon"][8:], k["attacker_team"]) for k in kills if k["weapon"].startswith("vehicle:"))
    out["vehicles"] = []
    for r in sorted(veh, key=lambda r: (r["team"], r["class"])):
        if r["team"] not in (0, 1, 2):
            continue
        n = len(matches)
        kpm = vk[(r["class"], r["team"])] / n
        P(f"   {team_names[r['team']]:12} {r['class']:28} {r['s'] / n:7.0f} s  {r['sp'] / n:5.1f}  {r['d'] / n:5.1f}  "
          f"{kpm:5.1f} kills")
        out["vehicles"].append({"team": r["team"], "class": r["class"], "seconds": r["s"] / n, "spawned": r["sp"] / n,
                                "destroyed": r["d"] / n, "kills": kpm})

    # --- Objectives -------------------------------------------------------
    P("\n== Objectives")
    ob = rows("SELECT match_id, name, MIN(t) t FROM balance_detail_objectives WHERE match_id IN ({ids}) AND destroyed = 1 "
              "GROUP BY 1, 2")
    byname = collections.defaultdict(list)
    for r in ob:
        byname[r["name"]].append(r["t"])
    out["objectives"] = {}
    for name, ts in sorted(byname.items()):
        P(f"   {name}: destroyed in {len(ts)} of {len(matches)} battles, first at median {med(ts) / 60:.1f} min")
        out["objectives"][name] = {"battles": len(ts), "median_minutes": med(ts) / 60}

    # --- Momentum ---------------------------------------------------------
    P("\n== How early the winner shows (ticket lead at a time -> the leader won)")
    series = collections.defaultdict(list)
    for r in rows("SELECT match_id, t, tickets1, tickets2 FROM balance_detail_timeline WHERE match_id IN ({ids})"):
        series[r["match_id"]].append((r["t"], r["tickets1"] - r["tickets2"]))
    out["momentum"] = []
    for minute in (1, 2, 3, 5, 8):
        right = total = 0
        for m in fin:
            if m["winner"] < 0:
                continue
            pts = [d for t, d in series.get(m["id"], []) if t <= minute * 60 + 15]
            if not pts or pts[-1] == 0:
                continue
            total += 1
            right += (pts[-1] > 0) == (m["winner"] == 0)
        if total:
            P(f"   at {minute} min: leader won {right} of {total} ({pct(right / total)})")
            out["momentum"].append({"minute": minute, "right": right, "total": total})
    # Average ticket curve (finished battles), by 30 s.
    curve = collections.defaultdict(lambda: [[], []])
    for r in rows("SELECT match_id, t, tickets1, tickets2 FROM balance_detail_timeline WHERE match_id IN ({ids})"):
        if by_id[r["match_id"]]["outcome"] != "finished":
            continue
        b = int(r["t"] // 30) * 30
        curve[b][0].append(r["tickets1"])
        curve[b][1].append(r["tickets2"])
    out["ticket_curve"] = [[b, statistics.mean(v[0]), statistics.mean(v[1]), len(v[0])] for b, v in sorted(curve.items())]
    alive = collections.defaultdict(lambda: [[], [], [], [], []])
    for r in tl:
        b = int(r["t"] // 30) * 30
        for i, key in enumerate(("alive1", "alive2", "alive3", "driving1", "driving2")):
            alive[b][i].append(r[key])
    out["alive_curve"] = [[b] + [statistics.mean(x) for x in v] for b, v in sorted(alive.items())]

    # --- Soldiers ---------------------------------------------------------
    P("\n== Kits (primary weapon): fielded a battle, K/D")
    kits = rows("SELECT team, primary_weapon w, COUNT(*) n, SUM(kills) k, SUM(deaths) d FROM balance_participants "
                "WHERE match_id IN ({ids}) GROUP BY 1, 2 ORDER BY 1, 3 DESC")
    out["kits"] = []
    for r in kits:
        P(f"   {team_names[r['team']] if 0 <= r['team'] <= 2 else r['team']:12} {r['w']:40} {r['n'] / len(fin or matches):5.1f}  "
          f"K/D {r['k'] / max(r['d'], 1):4.2f}")
        out["kits"].append({"team": r["team"], "weapon": r["w"], "per_battle": r["n"] / len(fin or matches),
                            "kd": r["k"] / max(r["d"], 1)})

    if a.json:
        with open(a.json, "w", encoding="utf-8") as f:
            json.dump(out, f)
        P(f"\nwrote {a.json}")


if __name__ == "__main__":
    main()
