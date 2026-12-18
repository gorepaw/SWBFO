"""What changed between two roster models (rosterfile's), in plain words: a
clause per change for the page and the commit message, and which bots
changed (for the page to mark them).

A change to one bot names it ("Kell Varo's Rifleman carries the DLT-19 in
place of the A280"); the same change across many bots is said once, with
how many ("52 loadouts of 40 Empire bots carry the DLT-19 in place of the
E-11").
"""
from collections import OrderedDict

FACTION_NAMES = {"rebellion": "the Rebellion", "empire": "the Empire", "republic": "the Republic",
                 "separatists": "the Separatists"}
ADJ = {"rebellion": "Rebel", "empire": "Empire", "republic": "Republic", "separatists": "Separatist"}
SHOWN = 4  # names listed before "and N more"


def _list(xs):
    xs = [x for x in xs if x]
    if not xs:
        return ""
    return xs[0] if len(xs) == 1 else ", ".join(xs[:-1]) + " and " + xs[-1]


def _names(xs):
    xs = list(xs)
    if len(xs) <= SHOWN + 1:
        return _list(xs)
    return ", ".join(xs[:SHOWN]) + " and %d more" % (len(xs) - SHOWN)


def _possessive(name):
    return name + ("'" if name.endswith("s") else "'s")


def _grade(g):
    return g or "Standard"


ROMAN = ["0", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X"]


def _mk(m):
    m = int(m or 0)
    return "Mk " + (ROMAN[m] if 0 <= m < len(ROMAN) else str(m))


def _body(b):
    return {k: b.get(k) for k in ("species", "gender", "height", "shape", "colors", "hair")}


def _content(b):
    return {k: v for k, v in b.items() if k not in ("name", "comment")}


def _entries(b):
    """A bot's loadouts as (where, value) pairs: what a rename keeps."""
    out = {("species",): b.get("species")}
    for i, lo in enumerate(b.get("loadouts") or []):
        out[(i, "name")] = lo.get("name")
        out[(i, "suit")] = lo.get("suit")
        for j, w in enumerate(lo.get("weapons") or []):
            out[(i, "w", j)] = w.get("id")
        out[(i, "shield")] = (lo.get("shield") or {}).get("id")
        out[(i, "armor")] = tuple(sorted(a.get("id") or "" for a in lo.get("armor") or []))
        out[(i, "looks")] = tuple(sorted(lo.get("looks") or []))
    return out


def _alike(x, y):
    """How much of one bot is another (0..1), from their _entries."""
    keys = set(x) | set(y)
    return sum(1 for k in keys if x.get(k) == y.get(k)) / max(1, len(keys))


RENAMED_AT = 0.6  # a gone and a new bot this alike are one bot renamed


def _loadout_diffs(a, b, item):
    """What changed in one loadout: (kind, *what) tuples."""
    out = []
    if a.get("name") != b.get("name"):
        out.append(("renamed", a.get("name"), b.get("name")))
    if a.get("weight", 10) != b.get("weight", 10):
        out.append(("weight", a.get("weight", 10), b.get("weight", 10)))
    slots = ("primary", "sidearm", "secondary")
    aw, bw = a.get("weapons") or [{}] * 3, b.get("weapons") or [{}] * 3
    for i in range(3):
        x, y = aw[i] if i < len(aw) else {}, bw[i] if i < len(bw) else {}
        if x.get("id") != y.get("id"):
            out.append(("weapon", slots[i], x.get("id") or "", y.get("id") or "", y.get("grade") or ""))
        elif x.get("id") and _grade(x.get("grade")) != _grade(y.get("grade")):
            out.append(("grade", x["id"], _grade(x.get("grade")), _grade(y.get("grade"))))
    x, y = a.get("shield") or {}, b.get("shield") or {}
    if x.get("id") != y.get("id"):
        out.append(("shield", x.get("id") or "", y.get("id") or "", y.get("grade") or ""))
    elif x.get("id") and _grade(x.get("grade")) != _grade(y.get("grade")):
        out.append(("grade", x["id"], _grade(x.get("grade")), _grade(y.get("grade"))))
    old = {p["id"]: _grade(p.get("grade")) for p in a.get("armor") or [] if p.get("id")}
    new = {p["id"]: _grade(p.get("grade")) for p in b.get("armor") or [] if p.get("id")}
    for pid in new:
        if pid not in old:
            out.append(("armor+", pid, "" if new[pid] == "Standard" else new[pid]))
        elif old[pid] != new[pid]:
            out.append(("grade", pid, old[pid], new[pid]))
    out += [("armor-", pid) for pid in old if pid not in new]
    if (a.get("suit") or "") != (b.get("suit") or ""):
        out.append(("suit", a.get("suit") or "", b.get("suit") or ""))
    ol, nl = a.get("looks") or [], b.get("looks") or []
    out += [("look+", x) for x in nl if x not in ol]
    out += [("look-", x) for x in ol if x not in nl]
    return out


def _phrase(d, item, many=False):
    """A diff as a predicate: of one loadout, or (many) of several."""
    v = (lambda one, more: more if many else one)  # noqa: E731
    kind = d[0]

    def graded(i, g):  # "the Legendary A280": a grade said only when it isn't Standard
        return "the %s%s" % (g + " " if g and g != "Standard" else "", item(i))
    if kind == "weight":
        return "%s %s (was %s)" % (v("weighs", "weigh"), d[2], d[1])
    if kind == "renamed":
        return "%s %s (was %s)" % (v("is called", "are called"), d[2] or "nothing", d[1] or "nothing")
    if kind == "weapon":
        _, slot, a, b, g = d
        if not b:
            return "%s no %s (was the %s)" % (v("carries", "carry"), slot, item(a))
        if not a:
            return "%s %s as %s %s" % (v("carries", "carry"), graded(b, g), v("its", "their"), slot)
        return "%s %s in place of the %s" % (v("carries", "carry"), graded(b, g), item(a))
    if kind == "shield":
        _, a, b, g = d
        if not b:
            return "%s no shield (was the %s)" % (v("has", "have"), item(a))
        return "%s %s" % (v("has", "have"), graded(b, g)) + (" in place of the %s" % item(a) if a else "")
    if kind == "grade":
        _, i, a, b = d  # a: the grade it was, or None where they differed
        return "%s %s %s at %s" % (v("has", "have"), v("its", "their"), item(i), b) + (" (was %s)" % a if a else "")
    if kind == "armor+":
        return "%s %s" % (v("wears", "wear"), graded(d[1], d[2]))
    if kind == "armor-":
        return "no longer %s the %s" % (v("wears", "wear"), item(d[1]))
    if kind == "suit":
        _, a, b = d
        if not b:
            return "%s %s own body, out of the %s" % (v("shows", "show"), v("its", "their"), item(a))
        return "%s the %s" % (v("wears", "wear"), item(b)) + (" (was the %s)" % item(a) if a else " over everything")
    if kind == "look+":
        return "%s the %s" % (v("shows", "show"), item(d[1]))
    if kind == "look-":
        return "no longer %s the %s" % (v("shows", "show"), item(d[1]))
    return str(d)


def describe(old, new, item=lambda i: i):
    """(clauses, changed) from model `old` to `new`; changed: {faction: [bot names]}
    of the new model's bots that are new or differ."""
    out, changed = [], {}
    os_ = {s.get("faction"): s for s in old.get("sides") or []}
    for s in new.get("sides") or []:
        f = s.get("faction")
        side, adj = FACTION_NAMES.get(f, f), ADJ.get(f, f)
        o = os_.get(f)
        if o is None:
            out.append("new side %s, %d bots" % (f, len(s.get("bots") or [])))
            changed[f] = [b.get("name") for b in s.get("bots") or []]
            continue
        if o.get("fallback") != s.get("fallback"):
            out.append("%s fallback model is %s" % (_possessive(side), s.get("fallback")))
        ob = OrderedDict((b.get("name"), b) for b in o.get("bots") or [])
        nb = OrderedDict((b.get("name"), b) for b in s.get("bots") or [])
        mark = changed.setdefault(f, [])
        # A bot renamed: said once, then what else changed on it. The same bot
        # first, then the most alike, if alike enough.
        renamed = {}
        gone_names = [n for n in ob if n not in nb]
        new_names = [n for n in nb if n not in ob]
        for gone in gone_names:
            for name in new_names:
                if name not in renamed.values() and _content(ob[gone]) == _content(nb[name]):
                    renamed[gone] = name
                    break
        ge = {g: _entries(ob[g]) for g in gone_names if g not in renamed}
        ne = {n: _entries(nb[n]) for n in new_names if n not in renamed.values()}
        # In order first (a renamed bot keeps its place), then any with any.
        for g, n in zip(list(ge), list(ne)):
            if _alike(ge[g], ne[n]) >= RENAMED_AT:
                renamed[g] = n
                del ge[g], ne[n]
        if len(ge) * len(ne) <= 4000:
            pairs = sorted(((_alike(ge[g], ne[n]), i, j, g, n) for i, g in enumerate(ge)
                            for j, n in enumerate(ne)), reverse=True)
            for score, _, _, g, n in pairs:
                if score < RENAMED_AT:
                    break
                if g not in renamed and n not in renamed.values():
                    renamed[g] = n
        was = {b: a for a, b in renamed.items()}
        if len(renamed) <= SHOWN:
            for a, b in renamed.items():
                out.append("%s is called %s now" % (a, b))
        else:
            out.append("%d %s bots have new names: %s" % (len(renamed), adj,
                                                          _names("%s (was %s)" % (b, a) for a, b in renamed.items())))
        mark += list(renamed.values())
        added = [n for n in nb if n not in ob and n not in renamed.values()]
        gone = [n for n in ob if n not in nb and n not in renamed]
        if added:
            out.append("%s has %s: %s" % (side, "a new bot" if len(added) == 1 else "%d new bots" % len(added),
                                          _names(added)))
            mark += added
        if gone:
            out.append("%s %s gone: %s" % (_possessive(side) + (" bot" if len(gone) == 1 else " %d bots" % len(gone)),
                                           "is" if len(gone) == 1 else "are", _names(gone)))
        bodies, every_on, every_off, counts = [], [], [], []
        marks = OrderedDict()  # new Mk -> [(bot, its old Mk)]
        groups = OrderedDict()  # diff -> [(bot, loadout name)]
        grade_was = {}  # (item, new grade) -> the grades it was
        for name, b in nb.items():
            if name not in ob and name not in was:
                continue
            p = ob[was.get(name, name)]
            if _content(p) == _content(b):
                continue
            if name not in mark:
                mark.append(name)
            if _body(p) != _body(b):
                bodies.append(name)
            if int(p.get("mark") or 0) != int(b.get("mark") or 0):
                marks.setdefault(int(b.get("mark") or 0), []).append((name, int(p.get("mark") or 0)))
            if bool(p.get("every_battle")) != bool(b.get("every_battle")):
                (every_on if b.get("every_battle") else every_off).append(name)
            pl, bl = p.get("loadouts") or [], b.get("loadouts") or []
            if len(pl) != len(bl):
                counts.append("%s has %d loadouts (was %d)" % (name, len(bl), len(pl)))
            for i in range(min(len(pl), len(bl))):
                for d in _loadout_diffs(pl[i], bl[i], item):
                    if d[0] == "grade":  # the same new grade is one change, whatever each was
                        grade_was.setdefault((d[1], d[3]), set()).add(d[2])
                        d = ("grade", d[1], None, d[3])
                    groups.setdefault(d, []).append((name, bl[i].get("name") or "loadout %d" % (i + 1)))
        for d, where in groups.items():
            if d[0] == "grade":
                olds = grade_was[(d[1], d[3])]
                d = ("grade", d[1], next(iter(olds)) if len(olds) == 1 else None, d[3])
            bots = list(OrderedDict.fromkeys(n for n, _ in where))
            if len(bots) == 1:
                lo = list(OrderedDict.fromkeys(l for _, l in where))
                who = "%s %s" % (_possessive(bots[0]), _list(lo)) if len(lo) <= 2 else \
                    "%d of %s loadouts" % (len(lo), _possessive(bots[0]))
                out.append("%s %s" % (who, _phrase(d, item, len(lo) > 1)))
            else:
                out.append("%d loadouts of %d %s bots %s" % (len(where), len(bots), adj, _phrase(d, item, True)))
        if bodies:
            out.append(("%s body changed" % _possessive(bodies[0])) if len(bodies) == 1 else
                       "%d %s bots' bodies changed: %s" % (len(bodies), adj, _names(bodies)))
        for mk, who in marks.items():
            olds = {o for _, o in who}
            was = " (was %s)" % _mk(next(iter(olds))) if len(olds) == 1 else ""
            if len(who) == 1:
                out.append("%s gear is %s%s" % (_possessive(who[0][0]), _mk(mk), was))
            else:
                out.append("%d %s bots' gear is %s%s: %s" % (len(who), adj, _mk(mk), was, _names(n for n, _ in who)))
        if every_on:
            out.append("%s %s in every battle %s fights" % (_list(every_on[:SHOWN]) if len(every_on) <= SHOWN else
                                                            "%d bots" % len(every_on),
                                                            "fights" if len(every_on) == 1 else "fight", side))
        if every_off:
            out.append("%s %s drafted at random again" % (_names(every_off), "is" if len(every_off) == 1 else "are"))
        out += counts
    for f in os_:
        if f not in {s.get("faction") for s in new.get("sides") or []}:
            out.append("side %s is gone" % f)
    if old.get("header") != new.get("header"):
        out.append("the file's notes changed")
    return out, {f: v for f, v in changed.items() if v}


def commit_message(changes):
    if not changes:
        return "Bot roster: no changes."
    return "Bot roster: " + "; ".join(changes) + "."
