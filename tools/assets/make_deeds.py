"""Writes game/items/deeds.ini: a deed item for every player structure type
in game/structures/structures.ini that a character places (docs/HOUSING.md,
Deeds and placement), civic ones included: a Politician's city hall founds
a city (H8a); its mayor puts up the rest within its limits (H8b).

Run from the repo root after structures.ini changes:

    python tools/assets/make_deeds.py

structures_test checks every placeable type has its deed.
"""

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
STRUCTURES = ROOT / "game" / "structures" / "structures.ini"
DEEDS = ROOT / "game" / "items" / "deeds.ini"

KIND_WORD = {
    "house": "house",
    "guildhall": "guild hall",
    "merchant_tent": "merchant tent",
    "harvester": "harvester",
    "generator": "generator",
    "factory": "factory",
}


# A civic type's CityRank, as cities.ini names it.
RANK_WORD = {1: "Outpost", 2: "Village", 3: "Township", 4: "City", 5: "Metropolis"}


def sections(text):
    current = None
    for raw in text.splitlines():
        line = raw.split(";", 1)[0].strip()
        if not line:
            continue
        if line.startswith("[") and line.endswith("]"):
            if current is not None:
                yield current
            current = {"__name__": line[1:-1]}
            continue
        if current is not None and "=" in line:
            key, value = line.split("=", 1)
            current[key.strip()] = value.strip()
    if current is not None:
        yield current


def main():
    out = [
        "; SWBFO - player structure deeds (docs/HOUSING.md, Deeds and placement)",
        ";",
        "; Written by tools/assets/make_deeds.py from game/structures/structures.ini:",
        "; don't edit by hand. Read with the item catalog (swg_catalog.ini's",
        "; [include]). Each [item] is a deed (Kind = deed): used, its owner places",
        "; the structure it names (Deed) on open ground, taking its lots of their 10.",
        "; Redeeding a standing structure gives the deed back. Civic deeds: a city",
        "; hall founds a city (H8a), its mayor puts up the rest (H8b); none takes lots.",
        "; Architects craft them; admins hand them out too (/deed).",
        "",
    ]
    count = 0
    for s in sections(STRUCTURES.read_text(encoding="utf-8")):
        if s["__name__"] != "structure":
            continue
        kind = s.get("Kind", "house")
        if kind == "civic" and s.get("Function") == "city_hall":
            name = s.get("Name", s["Id"])
            out += [
                "[item]",
                f"Id = deed_{s['Id']}",
                f"Name = Deed: {name}",
                f"Description = The deed to a city hall ({name}): a Politician places it on open ground at "
                "least 1 km past any town, and founds a city round it. It takes none of your lots.",
                "Kind = deed",
                f"Deed = {s['Id']}",
                "SellValue = 250",
                "",
            ]
            count += 1
            continue
        if kind == "civic" and s.get("Function") == "command_post":
            # A faction city's command post (docs/CITY_BATTLES.md Part 7).
            name = s.get("Name", s["Id"])
            out += [
                "[item]",
                f"Id = deed_{s['Id']}",
                f"Name = Deed: {name}",
                "Description = The deed to a command post, Battlefront's control zone: a faction city's mayor "
                "(Politician 40) puts it up within its limits, 2 a rank up to 8, and the city's side holds it "
                "against the other sides' cities on its planet. Never in a sanctuary. It takes none of your lots.",
                "Kind = deed",
                f"Deed = {s['Id']}",
                "SellValue = 200",
                "",
            ]
            count += 1
            continue
        if kind == "civic" and s.get("Function") == "landing_pad":
            # A city's landing pad (docs/CITY_BATTLES.md Part 7).
            name = s.get("Name", s["Id"])
            out += [
                "[item]",
                f"Id = deed_{s['Id']}",
                f"Name = Deed: {name}",
                "Description = The deed to a landing pad: a city's mayor (Politician 60) puts it up within its "
                "limits, 1 at an Outpost and a rank more each to 4, and anyone summons a starship on it as on a "
                "starport's. It takes none of your lots.",
                "Kind = deed",
                f"Deed = {s['Id']}",
                "SellValue = 300",
                "",
            ]
            count += 1
            continue
        if kind == "civic" and s.get("Function") == "city_ship":
            # A city ship (docs/CITY_BATTLES.md Part 8): tiers 70 to 100.
            name = s.get("Name", s["Id"])
            level = int(float(s.get("PoliticianLevel", "70")))
            rank_word = RANK_WORD.get(int(float(s.get("CityRank", "2"))), "Village")
            out += [
                "[item]",
                f"Id = deed_{s['Id']}",
                f"Name = Deed: {name}",
                f"Description = The deed to a city ship ({name}): a city's mayor (Politician {level}) puts it "
                f"up within its limits once the city is {'an' if rank_word[0] in 'AEIOU' else 'a'} {rank_word} "
                "or more, one a city. It floats over the city, and anyone not banned from it boards from "
                "under it. It takes none of your lots.",
                "Kind = deed",
                f"Deed = {s['Id']}",
                f"SellValue = {level * 10}",
                "",
            ]
            count += 1
            continue
        if kind == "civic":
            # A city's other buildings (H8b): its mayor's, within its limits.
            name = s.get("Name", s["Id"])
            rank = int(float(s.get("CityRank", "1")))
            rank_word = RANK_WORD.get(rank, "Outpost")
            garden = s.get("Function") == "garden"
            what = "a garden" if garden else "a civic building"
            out += [
                "[item]",
                f"Id = deed_{s['Id']}",
                f"Name = Deed: {name}",
                f"Description = The deed to {what} ({name}): a city's mayor puts it up within its limits, "
                f"once the city is {'an' if rank_word[0] in 'AEIOU' else 'a'} {rank_word} or more. "
                "The city keeps it; it takes none of your lots.",
                "Kind = deed",
                f"Deed = {s['Id']}",
                f"SellValue = {25 if garden else 150}",
                "",
            ]
            count += 1
            continue
        if kind not in KIND_WORD:
            continue
        lots = int(float(s.get("Lots", "1")))
        name = s.get("Name", s["Id"])
        word = KIND_WORD[kind]
        lot_text = "a lot" if lots == 1 else f"{lots} lots"
        out += [
            "[item]",
            f"Id = deed_{s['Id']}",
            f"Name = Deed: {name}",
            f"Description = The deed to a {word} ({name}): used, "
            f"you choose where it stands on open ground, and it goes up there. It takes {lot_text} of your 10.",
            "Kind = deed",
            f"Deed = {s['Id']}",
            f"SellValue = {25 * lots}",
            "",
        ]
        count += 1
    DEEDS.write_text("\n".join(out), encoding="utf-8", newline="\n")
    print(f"{count} deeds -> {DEEDS.relative_to(ROOT)}")


if __name__ == "__main__":
    sys.exit(main())
