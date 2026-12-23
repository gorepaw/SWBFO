"""What changed between two roster models (rosterfile's), in plain words: a
clause per change for the page and the commit message, which bots changed
and which named loadouts (for the page to mark them).

A change to a named loadout is said once, as its own ("the Empire's
Stormtrooper loadout carries the DLT-19 in place of the E-11"), not again for
each bot's loadout that has it. A change to one bot names it ("Kell Varo's
Rifleman has its primary at Fine"); the same change across many bots is said
once, with how many ("52 loadouts of 40 Empire bots carry the DLT-19 in place
of the E-11").
"""
from collections import OrderedDict

import rosterfile as rf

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
        for slot, e in (lo.get("own") or {}).items():
            out[(i, slot)] = (e.get("id"), e.get("grade"))
    return out


def _alike(x, y):
    """How much of one bot is another (0..1), from their _entries."""
    keys = set(x) | set(y)
    return sum(1 for k in keys if x.get(k) == y.get(k)) / max(1, len(keys))


RENAMED_AT = 0.6  # a gone and a new bot this alike are one bot renamed


def _gear_diffs(a, b):
    """What changed in a loadout's gear (two rosterfile.resolve results):
    (kind, *what) tuples."""
    out = []
    for slot in rf.WEAPON_SLOTS:
        x, y = a[slot], b[slot]
        if x["id"] != y["id"]:
            out.append(("weapon", slot, x["id"], y["id"], y["grade"]))
        elif x["id"] and _grade(x["grade"]) != _grade(y["grade"]):
            out.append(("grade", x["id"], _grade(x["grade"]), _grade(y["grade"])))
    x, y = a["shield"], b["shield"]
    if x["id"] != y["id"]:
        out.append(("shield", x["id"], y["id"], y["grade"]))
    elif x["id"] and _grade(x["grade"]) != _grade(y["grade"]):
        out.append(("grade", x["id"], _grade(x["grade"]), _grade(y["grade"])))
    for slot in rf.WORN_SLOTS:
        x, y = a[slot], b[slot]
        if x["id"] != y["id"]:
            if not x["id"]:
                out.append(("armor+", y["id"], y["grade"]))
            elif not y["id"]:
                out.append(("armor-", x["id"]))
            else:
                out.append(("armor", x["id"], y["id"], y["grade"]))
        elif x["id"] and _grade(x["grade"]) != _grade(y["grade"]):
            out.append(("grade", x["id"], _grade(x["grade"]), _grade(y["grade"])))
    if a["suit"]["id"] != b["suit"]["id"]:
        out.append(("suit", a["suit"]["id"], b["suit"]["id"]))
    for slot in rf.LOOKS:
        x, y = a[slot]["id"], b[slot]["id"]
        if x != y:
            if y:
                out.append(("look+", y))
            if x:
                out.append(("look-", x))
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
    if kind == "kit":
        return "%s the %s now (%s the %s)" % (v("is", "are"), d[2], v("was", "were"), d[1] or "nothing")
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
    if kind == "armor":
        return "%s %s in place of the %s" % (v("wears", "wear"), graded(d[2], d[3]), item(d[1]))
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


def _kit_renames(o, s):
    """{old name: new name} of the side's named loadouts renamed: one gone and
    one new with the same gear, or most of the bots' loadouts that had the gone
    one now naming the new one (a few may have been given others since)."""
    old_names = [k.get("name") for k in o.get("kits") or []]
    new_names = [k.get("name") for k in s.get("kits") or []]
    gone = [n for n in old_names if n not in new_names]
    added = [n for n in new_names if n not in old_names]
    out = {}
    for g in gone:
        og = rf.kit_of(o, g)
        for n in added:
            if n not in out.values() and (og.get("own") or {}) == (rf.kit_of(s, n).get("own") or {}):
                out[g] = n
                break
    ob = {b.get("name"): b for b in o.get("bots") or []}
    for g in gone:
        if g in out:
            continue
        now = {}
        for b in s.get("bots") or []:
            p = ob.get(b.get("name"))
            for i, lo in enumerate((p or {}).get("loadouts") or []):
                if lo.get("name") == g and i < len(b.get("loadouts") or []):
                    n = b["loadouts"][i].get("name")
                    now[n] = now.get(n, 0) + 1
        if now:
            n, count = max(now.items(), key=lambda x: x[1])
            if n in added and n not in out.values() and count * 2 > sum(now.values()):
                out[g] = n
    return out


def _describe_kits(o, s, item, out):
    """The side's named loadouts' changes into `out`; returns ({old: new}
    renames, [the named loadouts that changed or are new])."""
    f = s.get("faction")
    side = FACTION_NAMES.get(f, f)
    renames = _kit_renames(o, s)
    changed = []
    old_names = [k.get("name") for k in o.get("kits") or []]
    for g, n in renames.items():
        out.append("%s %s loadout is called %s now" % (_possessive(side), g, n))
    added = [k.get("name") for k in s.get("kits") or []
             if k.get("name") not in old_names and k.get("name") not in renames.values()]
    gone = [n for n in old_names if rf.kit_of(s, n) is None and n not in renames]
    if added:
        out.append("%s has %s: %s" % (side, "a new loadout" if len(added) == 1 else "%d new loadouts" % len(added),
                                      _list(added)))
        changed += added
    if gone:
        out.append("%s %s %s gone" % (_possessive(side), _list(gone), "loadout is" if len(gone) == 1 else "loadouts are"))
    was = {n: g for g, n in renames.items()}
    for k in s.get("kits") or []:
        name = k.get("name")
        before = rf.kit_of(o, was.get(name, name))
        if before is None or name in added:
            continue
        if name in was:
            changed.append(name)
        diffs = _gear_diffs(rf.resolve(before, None), rf.resolve(k, None))
        if diffs and name not in changed:
            changed.append(name)
        for d in diffs:
            out.append("%s %s loadout %s" % (_possessive(side), name, _phrase(d, item)))
    return renames, changed


def describe(old, new, item=lambda i: i):
    """(clauses, changed, changed_kits) from model `old` to `new`; changed:
    {faction: [bot names]} of the new model's bots that are new or differ;
    changed_kits: {faction: [named loadouts]} new or changed."""
    out, changed, changed_kits = [], {}, {}
    os_ = {s.get("faction"): s for s in old.get("sides") or []}
    for s in new.get("sides") or []:
        f = s.get("faction")
        side, adj = FACTION_NAMES.get(f, f), ADJ.get(f, f)
        o = os_.get(f)
        if o is None:
            out.append("new side %s, %d bots" % (f, len(s.get("bots") or [])))
            changed[f] = [b.get("name") for b in s.get("bots") or []]
            changed_kits[f] = [k.get("name") for k in s.get("kits") or []]
            continue
        if o.get("fallback") != s.get("fallback"):
            out.append("%s fallback model is %s" % (_possessive(side), s.get("fallback")))
        renames, changed_kits[f] = _describe_kits(o, s, item, out)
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
        groups = OrderedDict()  # diff -> [(bot, loadout label)]
        grade_was = {}  # (item, new grade) -> the grades it was
        for name, b in nb.items():
            if name not in ob and name not in was:
                continue
            p = ob[was.get(name, name)]
            if _content(p) == _content(b):
                continue
            changed_here = False
            if _body(p) != _body(b):
                bodies.append(name)
                changed_here = True
            if int(p.get("mark") or 0) != int(b.get("mark") or 0):
                marks.setdefault(int(b.get("mark") or 0), []).append((name, int(p.get("mark") or 0)))
                changed_here = True
            if bool(p.get("every_battle")) != bool(b.get("every_battle")):
                (every_on if b.get("every_battle") else every_off).append(name)
                changed_here = True
            pl, bl = p.get("loadouts") or [], b.get("loadouts") or []
            if len(pl) != len(bl):
                counts.append("%s has %d loadouts (was %d)" % (name, len(bl), len(pl)))
                changed_here = True
            for i in range(min(len(pl), len(bl))):
                a, c = pl[i], bl[i]
                nk = rf.kit_of(s, c.get("name"))
                mapped = renames.get(a.get("name"), a.get("name"))
                moved = mapped != c.get("name")
                # Both as today's named loadouts build them (a gone one: as it
                # was), so a named loadout's own change isn't said again here.
                if moved and nk is not None:
                    base = nk
                else:
                    base = rf.kit_of(s, mapped) or rf.kit_of(o, a.get("name"))
                diffs = []
                if moved:
                    diffs.append(("kit" if nk is not None else "renamed", a.get("name") or "", c.get("name") or ""))
                if a.get("weight", 10) != c.get("weight", 10):
                    diffs.append(("weight", a.get("weight", 10), c.get("weight", 10)))
                diffs += _gear_diffs(rf.resolve(base, a), rf.resolve(nk, c))
                for d in diffs:
                    changed_here = True
                    if d[0] == "grade":  # the same new grade is one change, whatever each was
                        grade_was.setdefault((d[1], d[3]), set()).add(d[2])
                        d = ("grade", d[1], None, d[3])
                    label = "loadout %d" % (i + 1) if d[0] in ("kit", "renamed") else c.get("name") or "loadout %d" % (i + 1)
                    groups.setdefault(d, []).append((name, label))
            if changed_here and name not in mark:
                mark.append(name)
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
            olds = {o_ for _, o_ in who}
            was_mk = " (was %s)" % _mk(next(iter(olds))) if len(olds) == 1 else ""
            if len(who) == 1:
                out.append("%s gear is %s%s" % (_possessive(who[0][0]), _mk(mk), was_mk))
            else:
                out.append("%d %s bots' gear is %s%s: %s" % (len(who), adj, _mk(mk), was_mk, _names(n for n, _ in who)))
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
    return out, {f: v for f, v in changed.items() if v}, {f: v for f, v in changed_kits.items() if v}


def commit_message(changes):
    if not changes:
        return "Bot roster: no changes."
    return "Bot roster: " + "; ".join(changes) + "."
