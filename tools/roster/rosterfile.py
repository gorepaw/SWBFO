"""The bot roster file (game/items/bot_roster.ini) as a plain model, both ways.

  parse(text) -> model      serialize(model) -> text

The model is JSON-ready, comments kept with the section they sit above, the
header's with the file; writing back a file nobody changed gives the same
bytes. Its shape (core/include/swbfo/core/bot_roster.h has what each key
means):

  {"header": [comment lines],
   "sides": [{"comment", "faction", "fallback",
              "kits": [{"comment", "name", "own": {slot: entry}}],
              "bots": [{"comment", "name", "species", "gender", "height": int,
                        "shape": [[slider, int]...], "colors": [[variable, int]...], "hair",
                        "mark": int, "every_battle": bool,
                        "loadouts": [{"comment", "name", "weight": int, "own": {slot: entry}}]}]}]}

A side's kits are its named loadouts. A bot's loadout whose name is one of
its side's kits takes that kit's gear, but for what's in its "own"; one whose
name is none of them has only its own.

  slot:  one of SLOTS: "primary", "sidearm", "secondary", "shield", a worn
         slot ("helmet" ... "back"), "suit", or "look.<worn slot>"
  entry: {"id", "grade"}  its own item (id "" for none; grade "" for Standard)
         {"grade"}        a grade alone: its kit's item at it (graded slots only)

resolve(kit, loadout) gives every slot's item as built: {slot: {"id", "grade"}}.

The C++ reader (parse_bot_roster) is the judge of what's valid: swbfo_roster
check runs it on what this writes.
"""
import re

SECTION = re.compile(r"^\[([^\]]+)\]\s*$")
GRADES = ["Flawed", "Standard", "Fine", "Exceptional", "Legendary"]
WEAPON_SLOTS = ["primary", "sidearm", "secondary"]
# core worn_slots, in order (a key each: Helmet ... Back)
WORN_SLOTS = ["helmet", "chest", "biceps", "bracers", "gloves", "belt", "leggings", "boots", "back"]
GRADED = WEAPON_SLOTS + ["shield"] + WORN_SLOTS
LOOKS = ["look." + s for s in WORN_SLOTS]
SLOTS = GRADED + ["suit"] + LOOKS
KEY = {s: s.capitalize() for s in GRADED + ["suit"]}  # slot -> its key in the file
SLOT_OF_KEY = {v.lower(): k for k, v in KEY.items()}

DEFAULT_WEIGHT = 10  # a [loadout] without a Weight (core: default_loadout_weight)
MAX_MARK = 10


class RosterFileError(ValueError):
    pass


def _entries(v):
    return [e.strip() for e in v.split(",")] if v.strip() else []


def _grade_name(g, n, key):
    for x in GRADES:
        if x.lower() == g.lower():
            return x
    raise RosterFileError("line %d: %s: no grade %s" % (n, key, g))


def _is_grade(w):
    return w.lower() in [g.lower() for g in GRADES]


def _item(text, n, key):
    """An item and its grade: {"id", "grade"}; none (or nothing): id ""."""
    w = text.split()
    if not w or (len(w) == 1 and w[0].lower() == "none"):
        return {"id": "", "grade": ""}
    if len(w) > 2:
        raise RosterFileError("line %d: %s: %r is an item id and its grade" % (n, key, text))
    grade = _grade_name(w[1], n, key) if len(w) == 2 else ""
    return {"id": w[0], "grade": "" if grade == "Standard" else grade}


def _slot(text, n, key):
    """A graded slot's value: an item [grade], none, or a grade alone."""
    w = text.split()
    if len(w) == 1 and _is_grade(w[0]):
        return {"grade": _grade_name(w[0], n, key)}
    return _item(text, n, key)


def _bare(text, n, key):
    """A bodysuit's or look's value: an item id, or none."""
    w = text.split()
    if not w or (len(w) == 1 and w[0].lower() == "none"):
        return {"id": "", "grade": ""}
    if len(w) > 1:
        raise RosterFileError("line %d: %s: %r is an item id, or none" % (n, key, text))
    return {"id": w[0], "grade": ""}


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


def new_kit(name=""):
    return {"comment": [], "name": name, "own": {}}


def new_loadout(name=""):
    return {"comment": [], "name": name, "weight": DEFAULT_WEIGHT, "own": {}}


def new_bot(name=""):
    return {"comment": [], "name": name, "species": "human", "gender": "male", "height": 50, "shape": [],
            "colors": [], "hair": "", "mark": 0, "every_battle": False, "loadouts": []}


def _gear(d, k, key, value, n, slot_of):
    """A [kit]'s or [loadout]'s gear key into d["own"]; False for any other key.
    `slot_of` (an item id -> its worn slot) reads the old Weapons, Armor and
    untagged Look keys, which name no slots (older commits)."""
    own = d["own"]
    if k in SLOT_OF_KEY:
        slot = SLOT_OF_KEY[k]
        own[slot] = _bare(value, n, key) if slot == "suit" else _slot(value, n, key)
    elif k == "look":
        for e in _entries(value):
            w = e.split()
            if len(w) == 2 and w[0].lower() in WORN_SLOTS:
                own["look." + w[0].lower()] = _bare(w[1], n, key)
            elif len(w) == 1 and slot_of and slot_of(w[0]) in WORN_SLOTS:
                own["look." + slot_of(w[0])] = _bare(w[0], n, key)
            else:
                raise RosterFileError("line %d: Look: %r is a worn slot and what shows there" % (n, e))
    elif k == "weapons":  # (the old form: three, in order)
        e = _entries(value)
        if len(e) != 3:
            raise RosterFileError("line %d: Weapons: three, primary, sidearm, secondary" % n)
        for slot, x in zip(WEAPON_SLOTS, e):
            own[slot] = _item(x, n, key)
    elif k == "armor":  # (the old form: pieces, each on its item's slot)
        if slot_of is None:
            raise RosterFileError("line %d: Armor: each piece goes on its slot's key (Helmet = ...)" % n)
        for x in _entries(value):
            it = _item(x, n, key)
            if not it["id"]:
                continue
            slot = slot_of(it["id"])
            if slot not in WORN_SLOTS:
                raise RosterFileError("line %d: Armor: %s isn't something to wear" % (n, it["id"]))
            own[slot] = it
    else:
        return False
    return True


def parse(text, slot_of=None):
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
                d = {"comment": comment, "faction": "", "fallback": "", "kits": [], "bots": []}
                model["sides"].append(d)
                side, bot = d, None
            elif kind == "kit":
                if side is None:
                    raise RosterFileError("line %d: [kit] before any [side]" % n)
                d = new_kit()
                d["comment"] = comment
                side["kits"].append(d)
                bot = None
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
                raise RosterFileError("line %d: no section [%s] in a roster (side, kit, bot, loadout)" % (n, kind))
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
            elif k == "weight" and kind == "loadout":
                try:
                    d["weight"] = int(value)
                except ValueError:
                    raise RosterFileError("line %d: Weight = %s isn't a whole number" % (n, value))
            elif not _gear(d, k, key, value, n, slot_of):
                raise RosterFileError("line %d: [%s] has no key %s" % (n, kind, key))
    if pending:
        model["trailer"] = pending
    return model


# ------------------------------------------------------------------ resolving

def grade(g):
    """A grade as the model keeps it: "" for Standard."""
    return "" if not g or g == "Standard" else g


def kit_of(side, name):
    """The side's kit called `name` (the first, if two are), or None."""
    for k in (side or {}).get("kits") or []:
        if k.get("name") == name:
            return k
    return None


def _take(entry, base):
    if entry is None:
        return base
    if "id" in entry:
        return {"id": entry.get("id") or "", "grade": grade(entry.get("grade"))}
    return {"id": base["id"], "grade": grade(entry.get("grade"))}


def resolve(kit, lo):
    """Every slot's item as built: a loadout's own over its kit's (kit None:
    its own alone). {slot: {"id", "grade"}}; suit and looks have grade ""."""
    kown = (kit or {}).get("own") or {}
    own = (lo or {}).get("own") or {}
    none = {"id": "", "grade": ""}
    out = {}
    for slot in SLOTS:
        base = _take(kown.get(slot), none)
        out[slot] = _take(own.get(slot), base)
        if slot not in GRADED:
            out[slot]["grade"] = ""
    return out


def resolved(side, lo):
    """A bot's loadout as built, and its kit (None if it has none)."""
    kit = kit_of(side, lo.get("name"))
    return resolve(kit, lo), kit


def materialize(kit, lo):
    """`lo`'s own entries for standing alone with the gear it has now."""
    r = resolve(kit, lo)
    return {s: dict(v) for s, v in r.items() if v["id"]}


def normalize(kit, own):
    """`own` without what's the same as `kit` gives (a kit's item at another
    grade: that grade alone)."""
    base = resolve(kit, None)
    out = {}
    for slot, e in (own or {}).items():
        if slot not in SLOTS:
            continue
        b = base[slot]
        if "id" in e:
            v = {"id": e.get("id") or "", "grade": grade(e.get("grade")) if slot in GRADED else ""}
            if v["id"] == b["id"]:
                if v["grade"] != b["grade"] and v["id"]:
                    out[slot] = {"grade": v["grade"] or "Standard"}
                continue
            out[slot] = v
        elif slot in GRADED and grade(e.get("grade")) != b["grade"]:
            out[slot] = {"grade": e.get("grade") or "Standard"}
    return out


def upgrade(model, slot_of=None):
    """A model in the shape from before named loadouts (a loadout's gear in
    "weapons", "shield", "armor", "suit" and "looks": a draft saved then, or a
    page open since) in today's, in place; `slot_of` (an item id -> its worn
    slot) places the armor and looks. Returns the model."""
    for s in model.get("sides") or []:
        s.setdefault("kits", [])
        for b in s.get("bots") or []:
            for lo in b.get("loadouts") or []:
                if "own" in lo and not any(k in lo for k in ("weapons", "armor", "looks")):
                    continue
                own = dict(lo.get("own") or {})
                for slot, it in zip(WEAPON_SLOTS, lo.pop("weapons", None) or []):
                    if it and it.get("id"):
                        own[slot] = {"id": it["id"], "grade": grade(it.get("grade"))}
                sh = lo.pop("shield", None)
                if isinstance(sh, dict) and sh.get("id"):
                    own["shield"] = {"id": sh["id"], "grade": grade(sh.get("grade"))}
                for it in lo.pop("armor", None) or []:
                    slot = slot_of(it.get("id")) if slot_of and it and it.get("id") else None
                    if slot in WORN_SLOTS:
                        own[slot] = {"id": it["id"], "grade": grade(it.get("grade"))}
                suit = lo.pop("suit", "")
                if isinstance(suit, str) and suit:
                    own["suit"] = {"id": suit, "grade": ""}
                for look in lo.pop("looks", None) or []:
                    slot = slot_of(look) if slot_of and look else None
                    if slot in WORN_SLOTS:
                        own["look." + slot] = {"id": look, "grade": ""}
                lo["own"] = own
    return model


# ------------------------------------------------------------------ writing

def item_text(it):
    if not it or not it.get("id"):
        return "none"
    g = it.get("grade") or ""
    return it["id"] if g in ("", "Standard") else "%s %s" % (it["id"], g)


def _entry_text(slot, e):
    if "id" not in e:
        return e.get("grade") or "Standard"
    if slot in GRADED:
        return item_text(e)
    return e.get("id") or "none"


def _gear_pairs(own):
    own = own or {}
    pairs = [(KEY[s], _entry_text(s, own[s])) for s in GRADED + ["suit"] if s in own]
    looks = ["%s %s" % (s[5:], own[s].get("id") or "none") for s in LOOKS if s in own]
    if looks:
        pairs.append(("Look", ", ".join(looks)))
    return pairs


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
        for k in s.get("kits") or []:
            _sec(out, "kit", k.get("comment"), [("Name", k.get("name"))] + _gear_pairs(k.get("own")))
        for b in s.get("bots") or []:
            _sec(out, "bot", b.get("comment"), [
                ("Name", b.get("name")), ("Species", b.get("species")), ("Gender", b.get("gender")),
                ("Height", b.get("height")),
                ("Shape", ", ".join("%s %d" % (k, v) for k, v in b.get("shape") or [])),
                ("Colors", ", ".join("%s %d" % (k, v) for k, v in b.get("colors") or [])),
                ("Hair", b.get("hair")), ("Mk", b.get("mark") or ""),
                ("EveryBattle", "yes" if b.get("every_battle") else "")])
            for lo in b.get("loadouts") or []:
                _sec(out, "loadout", lo.get("comment"), [
                    ("Name", lo.get("name")),
                    ("Weight", "" if lo.get("weight", DEFAULT_WEIGHT) == DEFAULT_WEIGHT else lo.get("weight"))]
                    + _gear_pairs(lo.get("own")))
    out.extend(model.get("trailer") or [])
    while out and out[-1] == "":
        out.pop()
    return "\n".join(out) + "\n"
