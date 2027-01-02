# Cantinas, hotels and messes: who's in them

Each `.ini` here (but `lighting.ini`) is a venue: one building in one town, the
people in it and what they say. `rendering/cantina_life.gd` builds them on each
client, near the building only. They are scenery: you walk through them and
can't click them, and the server knows nothing of them. At most 20 people are
built a venue. `plans/` names the places in each kind of building, and
`lighting.ini` lights the rooms (docs/LIGHTING.md, "Dim rooms").

Checks: `game/tests/cantina_life_test.gd` reads every venue, and
`game/tests/jabbas_court_test.gd` checks that each `clip`, `idle` and `moves` is in its person's export.

## A venue

    [cantina]
    model="thm_corl_cantina"     ; the building's model, without .gltf
    bake="corellia"              ; the planet's export
    at=Vector2(-343, -4495)      ; the building, ini x z (as the hub files)
    plan="cantina"               ; plans/cantina.ini (none: every spot says where it is)

Also in `[cantina]`, all optional:

| Key | What it is |
|---|---|
| `chair`, `tables` | The chair's model, and the tables' (in turn) |
| `seat` | The chair's hip height in meters |
| `floor` | The floor's height, if not the plan's |
| `ambience` | The crowd's sound in dB (-12) |
| `furnished` | `true`: Galaxies furnished this one, so the plan's `always` tables stay out |
| `without` | The plan's lamps and machines left out here |
| `middle` | Where its crowd is, if the building's own middle is far off (Jabba's palace): it's built from 45 m of this |

`[tables]` moves a table of the plan's or adds one; `[lamps]` adds lamps, and
`[machines]` gaming machines.

## A person: `[spot*]`

`place` takes everything from the plan's place of that name. Any key here goes
over it.

| Key | What it is |
|---|---|
| `role` | `sit`, `stand`, `bar`, `dance`, `watch` (dances when a player does), `band`, `barman`, `play` (at a machine), `walk`, `chair` (an empty one) |
| `look` | The person's export, without .gltf; none leaves the chair empty. One another planet has is borrowed |
| `at`, `face` | Where, and what they face: x z in the building model's own space. A Vector3 `at` has the floor's height as its y |
| `group` | Those with the same one talk together |
| `drink`, `instrument`, `table` | Holds a glass; plays this item; sits at this table |
| `chair` | `false`: sits on the building's own, `seat` high |
| `route`, `pause` | A walker's turns after `at`, and its stop at each in seconds |
| `clip`, `idle` | For a body with its own skeleton: what it plays in the band (Max Rebo's `emt_play_organ`), and what it does at rest |
| `moves` | Its own gestures, in turn, now and then (`emt_laugh`, the robot bartender's `emt_special_1`) |
| `colors` | Fixes some of its colors: `{"index_color_1": 52}`, a variable and a palette entry of its `.colors.json` |
| `says` | Lines said alone, now and then, to a player near |

`[talk*]`: `group` and its `lines`, said in turn by its people.

## A plan

Named places, `[tables]`, and `[lamps]` (`name=["model", Vector3(x, y, z)]`).
`always` in `[plan]` lists tables that stand in every venue of the plan, a
lantern on each and a chair at each side if nobody sits there. A lamp is only
the model: its light is a `[<section>.lamp*]` at the same place in
`lighting.ini`. The test checks that each has one.

`[machines]` (`name=["model", Vector3(x, y, z), 90]`, the last the way it faces
in degrees, 0 being +z) are the slot machines, game cabinet and roulette wheel
where Galaxies put none. They too are only models: each game is a `[service]` of
the town's hub file at the same place, `slot1` a "Slot Machine", `arcade` an
"Arcade: Brickbreaker" and `wheel` a "Roulette Wheel". The test checks that, and
that every venue has each game (the messes have no room for a wheel). `slot2`
plays nothing: a regular stands at it. A cabinet's own high scores go by where
it stands, so moving its service empties them.

## Adding a look

If no planet has the look exported, `swgtool export-people` has to make it.
Both it and `tools/assets/rebuild_imported_assets.py` read
the looks from these files. A look here with its own skeleton also gets that
skeleton's emotes (`emt_*`).
