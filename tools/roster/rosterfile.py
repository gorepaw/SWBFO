"""The bot roster file (game/items/bot_roster.ini) as a plain model, both ways.

  parse(text) -> model      serialize(model) -> text

The model is JSON-ready, comments kept with the section they sit above, the
header's with the file; writing back a file nobody changed gives the same
bytes. Its shape (core/include/swbfo/core/bot_roster.h has what each key
means):

  {"header": [comment lines],
   "sides": [{"comment", "faction", "fallback",
              "bots": [{"comment", "name", "species", "gender", "height": int,
                        "shape": [[slider, int]...], "colors": [[variable, int]...], "hair",
                        "every_battle": bool,
                        "loadouts": [{"comment", "name",
                                      "weapons": [item, item, item], "shield": item,
                                      "armor": [item...], "suit", "looks": [id...]}]}]}]}

  item: {"id", "grade"} (id "" for none; grade "" for Standard)

The C++ reader (parse_bot_roster) is the judge of what's valid: swbfo_roster
check runs it on what this writes.
"""
import re

SECTION = re.compile(r"^\[([^\]]+)\]\s*$")
GRADES = ["Flawed", "Standard", "Fine", "Exceptional", "Legendary"]


class RosterFileError(ValueError):
    pass


def _entries(v):
    return [e.strip() for e in v.split(",")] if v.strip() else []


def _item(text, n, key):
    w = text.split()
    if not w or (len(w) == 1 and w[0].lower() == "none"):
        return {"id": "", "grade": ""}
    if len(w) > 2:
        raise RosterFileError("line %d: %s: %r is an item id and its grade" % (n, key, text))
    grade = w[1] if len(w) == 2 else ""
    if grade and grade.lower() not in [g.lower() for g in GRADES]:
        raise RosterFileError("line %d: %s: no grade %s" % (n, key, grade))
    return {"id": w[0], "grade": grade}


def _pairs(v, n, key):
    out = []
    for e in _entries(v):
        w = e.split()
        if len(w) != 2:
            raise RosterFileError("line %d: %s: %r is a name and a number" % (n, key, e))
        try:
            out.append([w[0], int(w[1])])
        except ValueError:
            raise RosterFileError("line %d: %s: %r isn't a whole number" % (n, key, w[1]))
    return out


def new_item(iid="", grade=""):
    return {"id": iid, "grade": grade}


DEFAULT_WEIGHT = 10  # a [loadout] without a Weight (core: default_loadout_weight)
MAX_MARK = 10


def new_loadout(name=""):
    return {"comment": [], "name": name, "weight": DEFAULT_WEIGHT, "weapons": [new_item(), new_item(), new_item()], "shield": new_item(),
            "armor": [], "suit": "", "looks": []}


def new_bot(name=""):
    return {"comment": [], "name": name, "species": "human", "gender": "male", "height": 50, "shape": [],
            "colors": [], "hair": "", "mark": 0, "every_battle": False, "loadouts": []}


def parse(text):
    model = {"header": [], "sides": []}
    pending = []  # comment lines waiting for the section below them
    cur = None    # (kind, dict) the section keys go to
    side = bot = None
    seen = False
    for n, raw in enumerate(text.splitlines(), 1):
        s = raw.strip()
        if not s:
            continue
        if s[0] in ";#":
            (pending if seen else model["header"]).append(raw.rstrip())
            continue
        m = SECTION.match(s)
        if m:
            seen = True
            kind = m.group(1).strip().lower()
            comment, pending = pending, []
            if kind == "side":
                d = {"comment": comment, "faction": "", "fallback": "", "bots": []}
                model["sides"].append(d)
                side, bot = d, None
            elif kind == "bot":
                if side is None:
                    raise RosterFileError("line %d: [bot] before any [side]" % n)
                d = new_bot()
                d["comment"] = comment
                side["bots"].append(d)
                bot = d
            elif kind == "loadout":
                if bot is None:
                    raise RosterFileError("line %d: [loadout] before any [bot]" % n)
                d = new_loadout()
                d["comment"] = comment
                bot["loadouts"].append(d)
            else:
                raise RosterFileError("line %d: no section [%s] in a roster (side, bot, loadout)" % (n, kind))
            cur = (kind, d)
            continue
        if cur is None or "=" not in s:
            raise RosterFileError("line %d: %r is outside any section" % (n, s) if cur is None else
                                  "line %d: %r isn't key = value" % (n, s))
        key, value = (x.strip() for x in s.split("=", 1))
        kind, d = cur
        k = key.lower()
        if kind == "side":
            if k in ("faction", "fallback"):
                d[k] = value
            else:
                raise RosterFileError("line %d: [side] has no key %s" % (n, key))
        elif kind == "bot":
            if k in ("name", "species", "gender", "hair"):
                d[k] = value
            elif k in ("height", "mk"):
                try:
                    d["height" if k == "height" else "mark"] = int(value)
                except ValueError:
                    raise RosterFileError("line %d: %s = %s isn't a whole number" % (n, key, value))
            elif k in ("shape", "colors"):
                d[k] = _pairs(value, n, key)
            elif k == "everybattle":
                d["every_battle"] = value.lower() in ("yes", "true", "1")
            else:
                raise RosterFileError("line %d: [bot] has no key %s" % (n, key))
        else:
            if k == "name":
                d["name"] = value
            elif k == "weight":
                try:
                    d["weight"] = int(value)
                except ValueError:
                    raise RosterFileError("line %d: Weight = %s isn't a whole number" % (n, value))
            elif k == "weapons":
                e = _entries(value)
                if len(e) != 3:
                    raise RosterFileError("line %d: Weapons: three, primary, sidearm, secondary" % n)
                d["weapons"] = [_item(x, n, key) for x in e]
            elif k == "shield":
                d["shield"] = _item(value, n, key)
            elif k == "armor":
                d["armor"] = [it for it in (_item(x, n, key) for x in _entries(value)) if it["id"]]
            elif k == "suit":
                d["suit"] = "" if value.lower() == "none" else value
            elif k == "look":
                d["looks"] = [x for x in _entries(value) if x]
            else:
                raise RosterFileError("line %d: [loadout] has no key %s" % (n, key))
    if pending:
        model["trailer"] = pending
    return model


def item_text(it):
    if not it or not it.get("id"):
        return "none"
    g = it.get("grade") or ""
    return it["id"] if g in ("", "Standard") else "%s %s" % (it["id"], g)


def _sec(out, name, comment, pairs):
    out.extend(comment or [])
    out.append("[%s]" % name)
    for k, v in pairs:
        if v != "" and v is not None:
            out.append("%s = %s" % (k, v))
    out.append("")


def serialize(model):
    out = list(model.get("header") or [])
    if out:
        out.append("")
    for s in model.get("sides") or []:
        _sec(out, "side", s.get("comment"), [("Faction", s.get("faction")), ("Fallback", s.get("fallback"))])
        for b in s.get("bots") or []:
            _sec(out, "bot", b.get("comment"), [
                ("Name", b.get("name")), ("Species", b.get("species")), ("Gender", b.get("gender")),
                ("Height", b.get("height")),
                ("Shape", ", ".join("%s %d" % (k, v) for k, v in b.get("shape") or [])),
                ("Colors", ", ".join("%s %d" % (k, v) for k, v in b.get("colors") or [])),
                ("Hair", b.get("hair")), ("Mk", b.get("mark") or ""),
                ("EveryBattle", "yes" if b.get("every_battle") else "")])
            for lo in b.get("loadouts") or []:
                armor = [a for a in lo.get("armor") or [] if a.get("id")]
                _sec(out, "loadout", lo.get("comment"), [
                    ("Name", lo.get("name")),
                    ("Weight", "" if lo.get("weight", DEFAULT_WEIGHT) == DEFAULT_WEIGHT else lo.get("weight")),
                    ("Weapons", ", ".join(item_text(w) for w in (lo.get("weapons") or [])[:3])),
                    ("Shield", item_text(lo.get("shield")) if (lo.get("shield") or {}).get("id") else ""),
                    ("Armor", ", ".join(item_text(a) for a in armor)),
                    ("Suit", lo.get("suit")), ("Look", ", ".join(x for x in lo.get("looks") or [] if x))])
    out.extend(model.get("trailer") or [])
    while out and out[-1] == "":
        out.pop()
    return "\n".join(out) + "\n"
