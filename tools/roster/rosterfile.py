"""The bot roster file (game/items/bot_roster.ini) as a plain model, both ways.

  parse(text) -> model      serialize(model) -> text

The model is JSON-ready: every value kept as the file's text (so writing back a
file nobody changed gives the same bytes), comments kept with the section they
sit above, the header's comments with the file. Its shape, with the file's
sections (core/include/swbfo/core/bot_roster.h has what each key means):

  {"header": [comment lines], "rules": {"comment": [...], "values": [[key, value]...]},
   "armor": [{"comment", "id", "pieces": [...]}], "lists": [{"comment", "id", "words": [...]}],
   "names": [{"comment", "id", "patterns": [...]}],
   "sides": [{"comment", "faction", "bots", "fallback", "armor": {role: set}, "shield": {role: id},
              "kits": [{"comment", "name", "weapons": [3], "role", "weight", "only": [...], "shield"}],
              "looks": [{"comment", "suit", "weight", "signature", "names", "species", "special"}],
              "bots_hand": [{"comment", "name", "look", "species", "gender", "height", "muscle", "gear_tier",
                        "rotation", "loadouts": [{"comment", "kit"} | {"comment", "name", "weapons",
                        "role", "shield", "armor"}]}]}]}

Empty strings are keys left out. The C++ reader (parse_bot_roster) is the
judge of what's valid: swbfo_roster check runs it on what this writes.
"""
import re

ROLES = ["soldier", "heavy", "sniper", "engineer", "officer", "special"]
SECTION = re.compile(r"^\[([^\]]+)\]\s*$")


class RosterFileError(ValueError):
    pass


def _words(v):
    return v.split()


def parse(text):
    model = {"header": [], "rules": None, "armor": [], "lists": [], "names": [], "sides": []}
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
            if kind == "rules":
                d = {"comment": comment, "values": []}
                model["rules"] = d
            elif kind == "armor":
                d = {"comment": comment, "id": "", "pieces": []}
                model["armor"].append(d)
            elif kind == "list":
                d = {"comment": comment, "id": "", "words": []}
                model["lists"].append(d)
            elif kind == "names":
                d = {"comment": comment, "id": "", "patterns": []}
                model["names"].append(d)
            elif kind == "side":
                d = {"comment": comment, "faction": "", "bots": "", "fallback": "",
                     "armor": {}, "shield": {}, "kits": [], "looks": [], "bots_list": []}
                model["sides"].append(d)
                side, bot = d, None
            elif kind in ("kit", "look", "bot"):
                if side is None:
                    raise RosterFileError("line %d: [%s] before any [side]" % (n, kind))
                if kind == "kit":
                    d = {"comment": comment, "name": "", "weapons": ["", "", ""], "role": "", "weight": "",
                         "only": [], "shield": ""}
                    side["kits"].append(d)
                    bot = None
                elif kind == "look":
                    d = {"comment": comment, "suit": "", "weight": "", "signature": "", "names": "",
                         "species": "", "special": ""}
                    side["looks"].append(d)
                    bot = None
                else:
                    d = {"comment": comment, "name": "", "look": "", "species": "", "gender": "", "height": "",
                         "muscle": "", "gear_tier": "", "rotation": "", "loadouts": []}
                    side["bots_list"].append(d)
                    bot = d
            elif kind == "loadout":
                if bot is None:
                    raise RosterFileError("line %d: [loadout] before any [bot]" % n)
                d = {"comment": comment, "kit": "", "name": "", "weapons": ["", "", ""], "role": "", "shield": "",
                     "armor": ""}
                bot["loadouts"].append(d)
            else:
                raise RosterFileError("line %d: no section [%s] in a roster" % (n, kind))
            cur = (kind, d)
            continue
        if cur is None or "=" not in s:
            raise RosterFileError("line %d: %r is outside any section" % (n, s) if cur is None else
                                  "line %d: %r isn't key = value" % (n, s))
        key, value = (x.strip() for x in s.split("=", 1))
        kind, d = cur
        k = key.lower()
        if kind == "rules":
            d["values"].append([key, value])
        elif kind == "armor":
            if k == "id":
                d["id"] = value
            elif k == "pieces":
                d["pieces"] = _words(value)
            else:
                raise RosterFileError("line %d: [armor] has no key %s" % (n, key))
        elif kind == "list":
            if k == "id":
                d["id"] = value
            elif k == "words":
                d["words"] = _words(value)
            else:
                raise RosterFileError("line %d: [list] has no key %s" % (n, key))
        elif kind == "names":
            if k == "id":
                d["id"] = value
            elif k == "pattern":
                d["patterns"].append(value)
            else:
                raise RosterFileError("line %d: [names] has no key %s" % (n, key))
        elif kind == "side":
            if k in ("armor", "shield"):
                parts = value.split()
                if len(parts) != 2:
                    raise RosterFileError("line %d: %s = <role> <id>" % (n, key))
                d[k][parts[0]] = parts[1]
            elif k in ("faction", "bots", "fallback"):
                d[k] = value
            else:
                raise RosterFileError("line %d: [side] has no key %s" % (n, key))
        else:
            field = {"geartier": "gear_tier"}.get(k, k)
            if field == "weapons":
                w = value.split()
                d["weapons"] = (w + ["", "", ""])[:3] if len(w) <= 3 else w
            elif field == "only":
                d["only"] = _words(value)
            elif field in d and field not in ("comment", "loadouts"):
                d[field] = value
            else:
                raise RosterFileError("line %d: [%s] has no key %s" % (n, kind, key))
    if pending:
        model["trailer"] = pending
    for s in model["sides"]:
        s["bots_hand"] = s.pop("bots_list")
        for bot in s["bots_hand"]:
            # A kit's loadout is just the kit (as the editor makes one).
            bot["loadouts"] = [{"comment": lo["comment"], "kit": lo["kit"]} if lo["kit"] else lo
                               for lo in bot["loadouts"]]
    return model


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
    rules = model.get("rules")
    if rules is not None:
        _sec(out, "rules", rules.get("comment"), rules.get("values") or [])
    for a in model.get("armor") or []:
        _sec(out, "armor", a.get("comment"), [("Id", a["id"]), ("Pieces", " ".join(a.get("pieces") or []))])
    for l in model.get("lists") or []:
        _sec(out, "list", l.get("comment"), [("Id", l["id"]), ("Words", " ".join(l.get("words") or []))])
    for n in model.get("names") or []:
        _sec(out, "names", n.get("comment"), [("Id", n["id"])] + [("Pattern", p) for p in n.get("patterns") or []])
    for s in model.get("sides") or []:
        pairs = [("Faction", s.get("faction")), ("Bots", s.get("bots")), ("Fallback", s.get("fallback"))]
        armor, shield = s.get("armor") or {}, s.get("shield") or {}
        roles = ROLES + [r for r in list(armor) + list(shield) if r not in ROLES]
        pairs += [("Armor", "%s %s" % (r, armor[r])) for r in roles if armor.get(r)]
        pairs += [("Shield", "%s %s" % (r, shield[r])) for r in roles if shield.get(r)]
        _sec(out, "side", s.get("comment"), pairs)
        for k in s.get("kits") or []:
            _sec(out, "kit", k.get("comment"), [
                ("Name", k.get("name")), ("Weapons", " ".join(k.get("weapons") or []).strip()),
                ("Role", k.get("role")), ("Weight", k.get("weight")), ("Only", " ".join(k.get("only") or [])),
                ("Shield", k.get("shield"))])
        for l in s.get("looks") or []:
            _sec(out, "look", l.get("comment"), [
                ("Suit", l.get("suit")), ("Weight", l.get("weight")), ("Signature", l.get("signature")),
                ("Names", l.get("names")), ("Species", l.get("species")), ("Special", l.get("special"))])
        for b in s.get("bots_hand") or []:
            _sec(out, "bot", b.get("comment"), [
                ("Name", b.get("name")), ("Look", b.get("look")), ("Species", b.get("species")),
                ("Gender", b.get("gender")), ("Height", b.get("height")), ("Muscle", b.get("muscle")),
                ("GearTier", b.get("gear_tier")), ("Rotation", b.get("rotation"))])
            for lo in b.get("loadouts") or []:
                if lo.get("kit"):
                    _sec(out, "loadout", lo.get("comment"), [("Kit", lo["kit"])])
                else:
                    _sec(out, "loadout", lo.get("comment"), [
                        ("Name", lo.get("name")), ("Weapons", " ".join(lo.get("weapons") or []).strip()),
                        ("Role", lo.get("role")), ("Shield", lo.get("shield")), ("Armor", lo.get("armor"))])
    out.extend(model.get("trailer") or [])
    while out and out[-1] == "":
        out.pop()
    return "\n".join(out) + "\n"
