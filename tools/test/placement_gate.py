#!/usr/bin/env python3
"""The placement gate: every placement audit on every planet, against the
known leftovers (tools/test/placement_baseline.txt). Fails on anything new.

Runs swbfo_hub_audit's placement modes on all 10 planets at once (galaxy.ini's
names: "Yavin 4"), from the repo root this script is in (a verify worktree's
own hub data, with its imported_assets junction):

  people         (no flag) everyone and every terminal a town places walked to
  --quests       quest objects, go-to spots, camps, lairs, races walked to and
                 stood on their floors (and --quest-floors' FLOATING, OFF ITS
                 HEIGHT, UNDER A FLOOR, and where the client draws them against
                 a wall: IN A WALL, IN A DOORWAY, ON THE GROUND OVER A ROOM)
  --kills        clearing a quest step's waypoint is enough
  --caves        caves, bunkers and cellars: ways in and out, rooms walked to,
                 terrain or water in rooms, roofs out of the ground, rock
  --indoor-camps camps and lairs on their floors
  --placements   people and terminals off their heights or in water, buildings
                 whose doors all float or are buried, ledge traps
  --clone-bays   no one cloned in a wall or shut in
  --shuttleports shuttles don't set players down shut in
  --objects      quest objects' looks the right size
  --terminals    Galaxies' terminals the hubs serve as what they are

and the instances' (galaxy.ini's [instance]s: the corvettes, the heroics)
--caves, --indoor-camps and --objects (not --caves for one on a planet's own
ground, the Tusken King's Mos Espa: its buildings are its planet's). The people audit runs a town at a time
(--town), the slow planets' --caves a share of their buildings at a time and
their --quests a share of their spots at a time (--part i/n, then one --merge
run that tries the spots the shares didn't walk to from every one they did).
Runs go at once as far as -j and the memory allow: each is costed by what it
holds at its biggest (MEM_GB: 2.3 GB for a share of Corellia's --quests) and started only
while the runs going fit in --mem (default: the memory free at the start less
0.5 GB), as a machine that pages slows every run to a crawl.

Each fault line is keyed by planet, mode, its kind (the audit's capitals: SHUT
IN, DOORS FLOATING...) and what it's about (its quest step, person, building),
never by line number or coordinates, and counted: a key seen more often than
the baseline has it is new. Each run's own problem total is kept too, so a
fault in a form the parser doesn't know still fails the gate.

  tools/test/placement_gate.py [-b BUILD_DIR] [-j N] [--mem GB] [--planet NAME]... [--mode quests]...
                               [--update] [--logs DIR [--resume]]

-b: the build whose Release/swbfo_hub_audit.exe runs (default build/msvc).
--update writes the baseline from this run (after fixing what's real: what's
left is accepted). Exit 0: nothing new; 1: something new (listed); 2: an
audit failed to run (crashed, printed no planet header, or timed out).
"""
import argparse
import collections
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PLANETS = ["Tatooine", "Naboo", "Corellia", "Talus", "Rori", "Dantooine", "Lok", "Yavin 4", "Endor", "Dathomir"]
MODES = ["people", "--quests", "--kills", "--caves", "--indoor-camps", "--placements", "--clone-bays", "--shuttleports",
         "--objects", "--terminals"]
INSTANCE_MODES = ["--caves", "--indoor-camps", "--objects"]
# --caves on the planets with the most buildings, split (--part i/n).
CAVE_PARTS = {"Tatooine": 8, "Yavin 4": 3, "Corellia": 3, "Naboo": 3}
# --quests split (--part i/n, every n-th spot), then what the parts didn't
# walk to tried again from what they did (--merge), as one run does.
QUEST_PARTS = {"Tatooine": 4, "Naboo": 6, "Corellia": 6, "Dathomir": 4, "Yavin 4": 3, "Endor": 3, "Talus": 3,
               "Lok": 3, "Rori": 3, "Dantooine": 3}
# The audit's kinds of fault (its capitals), longest first so "OFF ITS
# HEIGHT" isn't read as "OFF". Lines starting with any other run of capitals
# count too (a kind added later), under that run.
KINDS = sorted([
    "UNREACHABLE", "SHUT IN", "NO WAY IN", "NO GROUND", "WATER", "FLOATING", "OFF ITS HEIGHT", "UNDER A FLOOR",
    "SHORT", "NONE", "LOOT", "GUARDED", "HOSTILE", "ENTRANCE BLOCKED", "NO WAY OUT", "ROOM NOT WALKED TO",
    "SPOT NOT WALKED TO", "TERRAIN IN ROOM", "ROOF OUT OF THE GROUND", "WATER IN ROOM", "SHOT THROUGH ROCK",
    "IN ITS ROCK", "OFF ITS FLOOR", "IN WATER", "DOORS FLOATING", "DOORS BURIED", "DOORS SHUT", "LEDGE TRAP",
    "NOT WALKED TO", "NOT WALKABLE", "PAST THE AREA", "IN A WALL", "WEDGED", "TERMINAL UNREACHABLE", "DUPLICATE",
    "IN A DOORWAY", "ON THE GROUND OVER A ROOM",
], key=len, reverse=True)
# Capitals that are notes, not faults (--kills' fitting, --objects' sizes).
NOTES = {"BOSS", "GROWN", "BIG", "THIN", "GATED", "SHARED", "CHECK", "OK"}
NUMBER = re.compile(r"(?<![\w/.-])-?\d+(?:\.\d+)?(?![\w/])")


def subject_of(rest):
    """What a fault is about, from the text after its kind: up to its
    coordinates (" at <x>"), an example (", e.g.") or its measures (": "),
    with numbers as # (but a step's number)."""
    s = rest.strip()
    s = re.sub(r"^\([^)]*\)\s*", "", s)  # (a kind's own note: "(drawn 3.1 m under it)")
    s = s.lstrip(":").strip()
    for cut in (re.compile(r" at -?\d"), re.compile(r", e\.g\."), re.compile(r": ")):
        m = cut.search(s)
        if m:
            s = s[:m.start()]
    s = re.sub(r"\bstep (\d+)", r"step\1", s)
    s = NUMBER.sub("#", s)
    s = re.sub(r"\bstep(\d+)", r"step \1", s)
    return re.sub(r"\s+", " ", s).strip()


def kind_of(text):
    for k in KINDS:
        if text.startswith(k) and (len(text) == len(k) or not text[len(k)].isalnum()):
            return k, text[len(k):]
    m = re.match(r"([A-Z][A-Z' ]*[A-Z])(?![\w-])(.*)", text)
    if m and m.group(1).split()[0] not in NOTES:
        return m.group(1), m.group(2)
    return None, None


def parse(planet, mode, out):
    """(the run's problem total, [(key, example line)], whether it really ran)."""
    total = None
    found = []
    header = re.compile(r"^(?:Instance )?%s(?: \(|:)" % re.escape(planet))
    ran = False
    building = ""
    for line in out.splitlines():
        if header.match(line):
            ran = True
            continue
        m = re.match(r"^(\d+) (?:unreachable|to look at|quest objects to fix)$", line.strip())
        if m and not line.startswith(" "):
            total = int(m.group(1))
            continue
        if not line.startswith("  "):
            continue
        body = line.strip()
        if body.startswith("@"):  # (--quests --part's records for --merge)
            continue
        # --caves: a building's header ("shared_bunker_rebel_01 at 2722 1120
        # (18 rooms, 31 m deep):"), its faults under it.
        b = re.match(r"^([a-z0-9_]+) at -?\d+ -?\d+ \(\d+ rooms", body)
        if b:
            building = b.group(1)
            continue
        kind, rest = kind_of(body)
        if kind is None:
            # --clone-bays, --shuttleports: "<where> at <x z>, ...: KIND ...;
            # KIND ...;" (or ": ok").
            m = re.match(r"^(.*?) +at -?\d[^:]*: (.*)$", body)
            if not m or m.group(2).strip() == "ok":
                continue
            for part in m.group(2).split(";"):
                k, _ = kind_of(part.strip())
                if k:
                    found.append(("%s | %s | %s | %s" % (planet, mode, k, subject_of(m.group(1))), body))
            continue
        subject = subject_of(rest)
        if mode == "--caves" and line.startswith("    ") and building:
            subject = building + (" / " + subject if subject else "")
        found.append(("%s | %s | %s | %s" % (planet, mode, kind, subject), body))
    return total, found, ran


def ini_sections(path):
    """[(section, {key: [values]})] of an ini file (keys repeat: Town =)."""
    out = []
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    for raw in text.splitlines():
        line = raw.split(";", 1)[0].strip()
        if line.startswith("[") and line.endswith("]"):
            out.append((line[1:-1].strip().lower(), {}))
        elif "=" in line and out:
            k, _, v = line.partition("=")
            out[-1][1].setdefault(k.strip().lower(), []).append(v.strip())
    return out


def instances_of(galaxy):
    """galaxy.ini's [instance]s' ids."""
    return [k["id"][0] for s, k in ini_sections(os.path.join(ROOT, galaxy)) if s == "instance" and k.get("id")]


def instance_planets(galaxy):
    """The planet each [instance] on a planet's own ground stands on (its Bake
    a planet's: the Tusken King's Mos Espa is Tatooine's, buildings and all),
    by id."""
    by_slug = {name.lower().replace(" ", ""): name for name in PLANETS}
    out = {}
    for s, k in ini_sections(os.path.join(ROOT, galaxy)):
        if s == "instance" and k.get("id") and k.get("bake"):
            slug = k["bake"][0].replace("\\", "/").rstrip("/").rsplit("/", 1)[-1].lower()
            if slug in by_slug:
                out[k["id"][0]] = by_slug[slug]
    return out


def towns_of(galaxy, planet):
    """A planet's towns' names, as the audit's --town takes them: its hub's
    [hub] Name, then each Town = file's [town] Name."""
    galaxy = os.path.join(ROOT, galaxy)
    for section, keys in ini_sections(galaxy):
        if section == "planet" and keys.get("name", [""])[0].lower() == planet.lower():
            hub = os.path.join(os.path.dirname(galaxy), keys["hub"][0])
            break
    else:
        return []
    names = []
    for section, keys in ini_sections(hub):
        if section == "hub":
            names += keys.get("name", [])[:1]
            for town in keys.get("town", []):
                for s, k in ini_sections(os.path.join(os.path.dirname(hub), town)):
                    if s == "town":
                        names += k.get("name", [])[:1]
    return names


def run(exe, galaxy, planet, mode, share, timeout, merge=()):
    """One audit run; `share`: a town's name (the people audit), a part
    ("2/8": --caves, --quests) or "merge" (--quests: the parts' files,
    `merge`), else ""."""
    argv = [exe, "--galaxy", galaxy, "--planet", planet] + ([] if mode == "people" else [mode])
    if share == "merge":
        argv += ["--merge"] + list(merge)
    elif share:
        argv += ["--town", share] if mode == "people" else ["--part", share]
    started = time.time()
    p = subprocess.Popen(argv, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                         encoding="utf-8", errors="replace")
    peak = [0.0]
    watching = threading.Event()

    def watch():
        while not watching.wait(1.0):
            peak[0] = max(peak[0], peak_gb(p))
    watcher = threading.Thread(target=watch, daemon=True)
    watcher.start()
    try:
        out, _ = p.communicate(timeout=timeout)
        rc = p.returncode
    except subprocess.TimeoutExpired:
        p.kill()
        out, _ = p.communicate()
        out, rc = "TIMED OUT after %d s\n%s" % (timeout, out or ""), -1
    watching.set()
    watcher.join()
    return planet, mode, share, rc, out, time.time() - started, peak[0]


def peak_gb(proc):
    """The most memory a running audit has held so far, GB (0 if unknown)."""
    try:
        if sys.platform == "win32":
            import ctypes
            from ctypes import wintypes

            class Counters(ctypes.Structure):
                _fields_ = [("cb", wintypes.DWORD), ("PageFaultCount", wintypes.DWORD),
                            ("PeakWorkingSetSize", ctypes.c_size_t), ("WorkingSetSize", ctypes.c_size_t),
                            ("QuotaPeakPagedPoolUsage", ctypes.c_size_t), ("QuotaPagedPoolUsage", ctypes.c_size_t),
                            ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
                            ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
                            ("PagefileUsage", ctypes.c_size_t), ("PeakPagefileUsage", ctypes.c_size_t)]
            c = Counters()
            c.cb = ctypes.sizeof(Counters)
            if ctypes.windll.psapi.GetProcessMemoryInfo(wintypes.HANDLE(int(proc._handle)), ctypes.byref(c), c.cb):
                return c.PeakPagefileUsage / 2**30
        else:
            with open("/proc/%d/status" % proc.pid) as f:
                for line in f:
                    if line.startswith("VmHWM:"):
                        return int(line.split()[1]) / 2**20
    except Exception:
        pass
    return 0.0


def read_baseline(path):
    counts = collections.Counter()
    if not os.path.exists(path):
        return counts
    with open(path, encoding="utf-8") as f:
        lines = f.read().splitlines()
    for line in lines:
        if not line.strip() or line.startswith("#"):
            continue
        key, _, n = line.rpartition(" | ")
        counts[key] = int(n)
    return counts


def write_baseline(path, counts, examples):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("# The placement gate's known leftovers (tools/test/placement_gate.py --update writes it).\n"
                "# <planet> | <audit mode> | <kind> | <what> | <how many>; TOTAL is a run's own problem count.\n"
                "# A key seen more often than this fails the release check. Fix what's real, then --update.\n")
        for key in sorted(counts):
            if examples.get(key):
                f.write("# e.g. %s\n" % examples[key])
            f.write("%s | %d\n" % (key, counts[key]))


def compare(seen, base, planets, modes, examples=None):
    """(new, gone): keys seen more often than the baseline has them, and
    the baseline's keys, of the planets and modes run, seen less often."""
    examples = examples or {}
    new, gone = [], []
    for key, n in sorted(seen.items()):
        if n > base.get(key, 0):
            new.append("%s: %d (known %d)  e.g. %s" % (key, n, base.get(key, 0), examples.get(key, "")))
    for key, n in sorted(base.items()):
        p, m = key.split(" | ")[:2]
        if p in planets and m in modes and seen.get(key, 0) < n:
            gone.append("%s: %d (known %d)" % (key, seen.get(key, 0), n))
    return new, gone


# What one audit holds at its biggest, GB: a planet's bake, grid and the tiles
# its walks load (the gate prints each run's: Corellia's --quests shares
# reach 2.2 GB, the people audit's towns 1.3). The gate starts a run
# only while the runs going and it fit in --mem: past that the machine pages
# and every run crawls.
MEM_GB = {"--quests": 1.6, "--caves": 1.3, "--placements": 1.3, "--kills": 1.3, "people": 1.3}
QUEST_MEM_GB = {"Corellia": 2.3, "Tatooine": 1.8, "Naboo": 1.8}
INSTANCE_MEM_GB = 0.4


def mem_cost(planet, mode, instances, on_planet=()):
    if planet in instances and planet not in on_planet:
        return INSTANCE_MEM_GB
    if mode == "--quests":
        return QUEST_MEM_GB.get(planet, MEM_GB[mode])
    return MEM_GB.get(mode, 1.2)


def free_gb():
    """The memory free now, GB (None if it can't be read)."""
    try:
        if sys.platform == "win32":
            import ctypes

            class Status(ctypes.Structure):
                _fields_ = [("dwLength", ctypes.c_ulong), ("dwMemoryLoad", ctypes.c_ulong),
                            ("ullTotalPhys", ctypes.c_ulonglong), ("ullAvailPhys", ctypes.c_ulonglong),
                            ("ullTotalPageFile", ctypes.c_ulonglong), ("ullAvailPageFile", ctypes.c_ulonglong),
                            ("ullTotalVirtual", ctypes.c_ulonglong), ("ullAvailVirtual", ctypes.c_ulonglong),
                            ("ullAvailExtendedVirtual", ctypes.c_ulonglong)]
            st = Status()
            st.dwLength = ctypes.sizeof(Status)
            if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(st)):
                return st.ullAvailPhys / 2**30
        else:
            with open("/proc/meminfo") as f:
                for line in f:
                    if line.startswith("MemAvailable:"):
                        return int(line.split()[1]) / 2**20
    except Exception:
        pass
    return None


def default_mem():
    free = free_gb()
    return max(2.5, free - 0.5) if free is not None else 8.0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-b", "--build", default=os.path.join(ROOT, "build", "msvc"))
    ap.add_argument("--exe", help="swbfo_hub_audit to run (default: BUILD/server/Release/swbfo_hub_audit.exe)")
    ap.add_argument("-j", "--jobs", type=int, default=min(12, os.cpu_count() or 4), help="audits at once, at most")
    ap.add_argument("--mem", type=float, default=None,
                    help="GB the audits going at once may hold together (default: the free memory less 0.5 GB)")
    ap.add_argument("--planet", action="append", help="only these planets or instances (repeatable)")
    ap.add_argument("--mode", action="append", help="only these modes (repeatable: people, quests, caves, ...)")
    ap.add_argument("--galaxy", default=os.path.join("game", "hubs", "galaxy.ini"))
    ap.add_argument("--baseline", default=os.path.join(ROOT, "tools", "test", "placement_baseline.txt"))
    ap.add_argument("--update", action="store_true", help="write the baseline from this run")
    ap.add_argument("--logs", help="keep each run's output here")
    ap.add_argument("--resume", action="store_true",
                    help="read the runs whose logs are in --logs already instead of running them again "
                         "(after a gate stopped part way, nothing changed since)")
    ap.add_argument("--timeout", type=int, default=5400, help="seconds one run may take (a Corellia --quests share: 30-40 min on a busy machine)")
    args = ap.parse_args()
    exe = args.exe or os.path.join(args.build, "server", "Release", "swbfo_hub_audit.exe")
    if not os.path.exists(exe):
        exe2 = os.path.join(args.build, "server", "swbfo_hub_audit")  # (a single-config build)
        if os.path.exists(exe2):
            exe = exe2
        else:
            print("no %s: build swbfo_hub_audit" % exe)
            return 2
    if not os.path.exists(os.path.join(ROOT, "game", "imported_assets", "terrain")):
        print("no game/imported_assets/terrain under %s: the planets' bakes are needed" % ROOT)
        return 2
    instances = instances_of(args.galaxy)
    on_planet = instance_planets(args.galaxy)
    planets = args.planet or PLANETS + instances
    # (A mode's name with or without its dashes: "quests", "--quests".)
    modes = [m if m == "people" or m.startswith("--") else "--" + m for m in args.mode] if args.mode else MODES
    # The slowest first (Tatooine's and Naboo's walks), so the pool ends
    # together. The people audit runs a town at a time (--town): Corellia's
    # whole planet is half an hour in one run, its towns minutes each.
    slow = {"--quests": 0, "people": 1, "--caves": 2, "--placements": 3, "--shuttleports": 4, "--clone-bays": 5}
    towns = {p: towns_of(args.galaxy, p) for p in planets if p not in instances} if "people" in modes else {}
    jobs = []
    for p in planets:
        for m in modes:
            if p in instances and m not in INSTANCE_MODES:
                continue
            # (An instance on a planet's own ground has that planet's
            # buildings, and only those: its planet's --caves covers them.)
            if p in on_planet and m == "--caves":
                continue
            if m == "people":
                shares = towns.get(p) or [""]
            elif m == "--caves" and CAVE_PARTS.get(p, 1) > 1:
                shares = ["%d/%d" % (i, CAVE_PARTS[p]) for i in range(CAVE_PARTS[p])]
            elif m == "--quests" and QUEST_PARTS.get(p, 1) > 1:
                shares = ["%d/%d" % (i, QUEST_PARTS[p]) for i in range(QUEST_PARTS[p])]
            else:
                shares = [""]
            for share in shares:
                jobs.append((p, m, share))
    jobs.sort(key=lambda j: (slow.get(j[1], 9), PLANETS.index(j[0]) if j[0] in PLANETS else 99))
    started = time.time()
    results = []
    # (A planet's --quests parts, as they finish: its merge runs once all have.)
    quest_parts = collections.defaultdict(list)
    scratch = tempfile.mkdtemp(prefix="placement_gate_")
    budget = args.mem if args.mem is not None else default_mem()
    print("placement gate: %d runs, at most %d at once in %.1f GB" % (len(jobs), args.jobs, budget), flush=True)
    queue = [(p, m, t, ()) for p, m, t in jobs]
    running = {}
    used = [0.0]

    def log_name(planet, mode, share):
        return os.path.join(args.logs, "%s_%s%s.log" % (planet.replace(" ", "_"), mode.lstrip("-"),
                                                        "_" + re.sub(r"\W+", "_", share) if share else ""))

    def finished(result, resumed=False):
        planet, mode, share, rc, out, secs, peak = result
        results.append(result[:6])
        print("  %-18s %-15s %-30s %4.0f s  %4.1f GB  exit %d%s" % (planet, mode, share, secs, peak, rc,
                                                                   "  (its log, --resume)" if resumed else ""),
              flush=True)
        if args.logs and not resumed:
            os.makedirs(args.logs, exist_ok=True)
            with open(log_name(planet, mode, share), "w", encoding="utf-8") as f:
                f.write(out)
        if mode == "--quests" and share not in ("", "merge"):
            path = os.path.join(scratch, "%s_%s.txt" % (re.sub(r"\W+", "_", planet), share.replace("/", "of")))
            with open(path, "w", encoding="utf-8") as f:
                f.write(out)
            quest_parts[planet].append(path)
            if len(quest_parts[planet]) == QUEST_PARTS[planet]:
                queue.insert(0, (planet, mode, "merge", tuple(quest_parts[planet])))

    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        def launch():
            # --resume: a run whose log is in --logs already is read, not run.
            while args.resume and args.logs:
                logged = [j for j in queue if os.path.exists(log_name(j[0], j[1], j[2]))]
                if not logged:
                    break
                for j in logged:
                    queue.remove(j)
                    with open(log_name(j[0], j[1], j[2]), encoding="utf-8") as f:
                        out = f.read()
                    finished((j[0], j[1], j[2], -1 if out.startswith("TIMED OUT") else 0, out, 0.0, 0.0), True)
            # The first queued run that fits (the slow ones are first); one at a
            # time whatever it holds when nothing else is going.
            while queue and len(running) < args.jobs:
                pick = None
                for i, (p, m, t, merge) in enumerate(queue):
                    if not running or used[0] + mem_cost(p, m, instances, on_planet) <= budget:
                        pick = i
                        break
                if pick is None:
                    return
                p, m, t, merge = queue.pop(pick)
                c = mem_cost(p, m, instances, on_planet)
                running[pool.submit(run, exe, args.galaxy, p, m, t, args.timeout, merge)] = c
                used[0] += c

        launch()
        while running:
            done, _ = concurrent.futures.wait(set(running), return_when=concurrent.futures.FIRST_COMPLETED)
            for fut in done:
                used[0] -= running.pop(fut)
                finished(fut.result())
            launch()
    shutil.rmtree(scratch, ignore_errors=True)
    broken = []
    seen = collections.Counter()
    examples = {}
    for planet, mode, share, rc, out, secs in sorted(results):
        total, found, ran = parse(planet, mode, out)
        what = planet + " " + mode + (" (" + share + ")" if share else "")
        town = share if mode == "people" else ""
        # (A town run's header counts the planet's towns: each must be run.)
        m = re.search(r"^%s \(.*, (\d+) towns$" % re.escape(planet), out, re.M)
        listed = len(towns.get(planet) or [])
        short = town and m and int(m.group(1)) != listed
        if rc not in (0, 1) or not ran or total is None or short:
            broken.append("%s: exit %d%s%s%s\n%s" % (what, rc, "" if ran else ", no planet header",
                                                   "" if total is not None else ", no total",
                                                   ", %s towns but %d found in the hub files" % (m.group(1), listed)
                                                   if short else "",
                                                   "\n".join(out.splitlines()[-8:])))
            continue
        for key, line in found:
            seen[key] += 1
            examples.setdefault(key, line[:220])
        seen["%s | %s | TOTAL | " % (planet, mode)] += total
    if broken:
        print("\nAUDITS THAT DIDN'T RUN (%d):" % len(broken))
        for b in broken:
            print("  " + b.replace("\n", "\n    "))
    if args.update:
        if broken:
            print("not writing the baseline: some audits didn't run")
            return 2
        old = read_baseline(args.baseline)
        # (Only the planets and modes run here are replaced.)
        kept = {k: n for k, n in old.items()
                if not any(k.startswith("%s | %s | " % (p, m)) for p in planets for m in modes)}
        kept.update(seen)
        write_baseline(args.baseline, collections.Counter(kept), examples)
        print("wrote %s: %d keys, %d faults (%.0f s)" % (args.baseline, len(kept),
                                                     sum(n for k, n in kept.items() if "| TOTAL |" not in k),
                                                     time.time() - started))
        return 0
    base = read_baseline(args.baseline)
    new, gone = compare(seen, base, planets, modes, examples)
    if gone:
        print("\nFewer than the baseline (fixed? run --update to record it): %d" % len(gone))
        for g in gone:
            print("  " + g)
    faults = sum(n for k, n in seen.items() if "| TOTAL |" not in k)
    print("\n%d runs in %.0f s, %d faults, %d known" % (len(results), time.time() - started, faults,
                                                       sum(min(n, base.get(k, 0)) for k, n in seen.items()
                                                           if "| TOTAL |" not in k)))
    if new:
        print("NEW PLACEMENT FAULTS (%d):" % len(new))
        for n in new:
            print("  " + n)
        return 1
    if broken:
        return 2
    print("placement gate: nothing new")
    return 0


if __name__ == "__main__":
    sys.exit(main())
