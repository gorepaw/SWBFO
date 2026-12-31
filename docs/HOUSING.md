# Housing, Extractors & Player Cities

**Status: being built (2026-12-07): H0 to H7 done and released (2026.12.7.2); H8: H8a and H8b done and released (2026.12.7.3); H8c to H8g done and released (2026.12.7.4; H8 complete but for Improved Job Market, which came 2026-12-27 with city mission terminals); H9 done and released (2026.12.7.4); see [Phases](#phases).** This is the Architect overhaul: player structures on the planets (houses, harvesters, generators, factories), decorating them, the shifting resource spawns that make harvesters worth owning, and player cities with the Politician. It builds on [Design](DESIGN.md) (Housing and cities), [Roadmap](ROADMAP.md) Stage 14, [Professions](PROFESSIONS.md), [Perks](PERKS.md) and [Crafting](CRAFTING.md).

Every Galaxies fact quoted here comes from the baseline files (manifest paths, `string/en/*.stf`, `datatables/*`) or is marked with its source. Anything marked **proposal** is a number or rule of ours; the user approved them all on 2026-12-06 as starting values, to be tuned in play and with `swbfo_balance`.

---

## Decisions

The user's choices (2026-12-06):

1. **Decor is look-only.** Galaxies' furniture becomes the second look-only exception after bodysuits: placed only inside structures, never worn, no stats. Functional placeables (storage, private crafting stations, vendors, network terminals) are not decor and have jobs.
2. **Upkeep: maintenance plus inactivity.** Every structure draws credits an hour from a pool its owner tops up from anywhere. An empty pool means decay, then condemned and locked. Separately, a structure whose owner has been gone **90 days** is packed up: its deed and everything in it go back to the owner.
3. **Harvesters are never attacked.** The Roadmap's "must be defended" is dropped, as in Galaxies.
4. **Player cities and the Politician are in scope** (Part 6).

Already decided elsewhere, and kept:

- Structures stand directly on the planet terrain ([Design](DESIGN.md), Housing and cities).
- Resource spawns have visible stats, finite lifespans and planetary shifts (Roadmap, Stage 14).
- One **Harvester Network terminal** manages harvesters remotely ([Professions](PROFESSIONS.md), Gathering 3).
- Nobody extracts within a radius of a city or building, player cities included (Roadmap decision 6).
- Every profession's level-1 perk is a licence; 10 non-combat perks at most; a profession adds at most 2 buttons.
- Crafted output with no combat stats gets a grade that matters (Tailor clothing, Chef meals, Architect kits). Here: deeds and functional placeables.
- No metered service is ever used past a hard cap ([no overage](#budgets-and-caps)).

---

## What exists today

| Area | Today | Where |
|---|---|---|
| Architect | Licence at 1, A/B perks at 1/25/45/65/85. Three graded kits place temporary `Deployable`s for minutes: rest spot, barricade, field camp. | `game/crafting/schematics.ini` (Architect), `game/items/swg_catalog.ini` (`Structure =`), `core/specialist.h` (`DeployKind`, `structure_of`), `game/structures/field_kits.ini` (the rest spot's Galaxies camp chairs, crate and lantern), [Perks](PERKS.md#architect) |
| Resources | 16 fixed `ResourceDef`s, each one Gaussian peak near Mos Eisley. **Not planet-aware**: every planet reads the same fields. | `game/crafting/resources.ini`, `CraftingBook::concentration_at` |
| Extraction | Manual only: 6 s standing still, 25 m between sites. The ground tires: of one resource category, a character's extractions within 25 m in the last hour pay in full 5 times, then 75%, 50% and 25%, yield and experience alike (`extract_site_factor`; [XP balance](XP_BALANCE.md)). Refused within 40 m of a structure (`World::near_structure`). The player status carries the last site and spacing; the Multi-Scanner's grid shades from red there through yellow to green at the spacing, with a ring at the edge, and red within 40 m of a structure (`extract_structure_clearance`, `World::near_structure_grid`; `multi_scanner.gd`). | `server_crafting.cpp` (`handle_gather_request`, `finish_extraction`) |
| Material Vault | Per character, `MaterialStack{resource_id, amount}`. | `material_vault` table |
| World collision | `World` is built once from the bake (terrain, map collision, lifts, trees) and shared as `shared_ptr<const World>`. Its solids sit in a packed 4 m grid. `set_destroyed` is the one piece of mutable state on a const World. | `core/world.h` |
| Buildings | `swgtool export-building` writes glTF + JSON + `.collision` from a `.pob`. The client instantiates any of them at runtime (`SwgBuilding.load_lit`). | `tools/swg/building_export.cpp`, `game/rendering/swg_building.gd` |
| Terrain | Baked per planet. The client streams 512 m chunks from the bake (`SwgTerrainStreamer`). Flora is grown from tile hashes; collidable trunks come from `<bake>.trees`. | `heightfield.h`, `swg_terrain_streamer.gd`, `swg_flora.gd` |
| Persistence | `CharacterStore` (memory + SQLite). World-wide state such as the bazaar is a blob in `get_extra(0, key)`. No structure tables, no last-login time, no mail, no inventory cap, no item wear. | `core/persistence.h`, `sqlite_store.cpp` |
| Planets | `core::Galaxy` steps every planet's `GameServer` in one process; battles run on threads of their own. | `galaxy.cpp`, `hub.cpp` |
| Datapad | Tabs: Kit, Companions, Lab, Slicing, Inspiration, Structures. (Eggs and droids are made at crafting stations: `workbench_screen.gd`.) | `game/ui/datapad_screen.gd` |

What the baseline files offer (from `tools/manifests/swg-total-experience-2005.tsv`):

- **Player buildings** (`object/building/player/`): houses in generic, Tatooine, Naboo and Corellia styles, small, medium and large, several with a second floorplan. Also guild halls, garages, two merchant tents, the city civic set (city hall/capitol, bank, cantina, cloning, hospital, shuttleport, theater, small/medium/large gardens for six planets), and a **construction-site model** for most of them (`construction/`).
- **Installations** (`object/installation/`): mineral (`mining_ore` style 1, 2, heavy), chemical (`mining_liquid` style 1–3), gas (`mining_gas` style 1–3), water (moisture vaporators: personal, medium, heavy), flora (`mining_organic` flora farm, medium, heavy) and a creature farm. Generators: fusion, photo-bio, solar, wind. Factories: clothing, food, structure, weapon. Turrets.
- **Footprints** (`footprint/building/player/*.sfp`, `footprint/installation/...`), and **terrain layers** that flatten ground under structures (`terrain/ply_tatt_house_*.lay`, `guildhall_*.lay`, `ins_all_*.lay`, ...).
- **Deeds** (`object/tangible/deed/`): player house, guild, harvester, generator, factory and city deeds.
- **329 furniture templates** (`object/tangible/furniture/`: all, modern, decorative, city, tatooine, elegant, ...).
- **Rules and labels as text**: `string/en/player_structure.stf` (lots, maintenance pool, condition, condemned, the Entry/Ban/Admin/Hopper lists, residence, vendors, power), `string/en/city/city.stf` (ranks, founding, taxes, elections, militia, specializations), `string/en/harvester.stf`, `string/en/deed.stf`.
- **The resource class tree** (`datatables/resource/resource_tree.iff`, 744 rows): Galaxies' class hierarchy down to planet classes ("Tatooinian Wild Meat"), each with min/max types, min/max pools, recycled/permanent flags, and per-attribute min/max.

---

## Part 1: Structures (the foundation)

Everything else stands on this: a structure is a persistent object on a planet, with collision, terrain and flora changes, replication and ownership.

### Structure types

New data file `game/structures/structures.ini`, one `[structure]` each:

```ini
[structure]
Id = house_tatooine_small_1
Name = Small Tatooine House
Kind = house              ; house | guildhall | merchant_tent | harvester | generator | factory | civic
Template = object/building/player/shared_player_house_tatooine_small_style_01.iff
Construction = object/building/player/construction/shared_construction_player_house_tatooine_small_style_01.iff
Footprint = footprint/building/player/shared_player_house_tatooine_small_style_01.sfp
TerrainLayer = terrain/ply_tatt_house_sml_s01.lay
Style = tatooine          ; for the workbench and quartermasters only: any style goes on any planet
Lots = 2
Maintenance = 12          ; credits an hour at Standard grade
DecorLimit = 150
Storage = 0               ; built-in storage slots (containers add more)
BuildSeconds = 45         ; construction site, then the building
```

Installation types add `Category` (the resource category harvested), `Rate` (units an hour at 100% concentration, Standard grade), `Hopper` (units), `Power` (units an hour drawn). Factories add `Station` (one of `station_for`'s kinds). Civic types add `CityRank` and `Function` (see Part 6).

A loader in `core/structures.h` (`StructureBook`), like `CraftingBook`: pure data, unit-tested.

### Lots

Every character has **10 lots** (Galaxies' number; `player_structure.stf`'s `construction_complete` reports "lots remaining"). Civic structures take none: the city owns them.

**Proposal**, lots per type: small house 2, medium 3, large 5, guild hall 5, merchant tent 1, any harvester, generator or factory 1.

### Deeds and placement

- A deed is a new item kind (`Kind = deed`, `Deed = <structure id>`). It carries the grade it was crafted at and its structure's crafted stats. Deeds trade on the bazaar like anything else.
- **Anyone may own and place a deed**; only an Architect crafts them. A Politician's licence is needed for a city hall (Part 6).
- Using a deed enters **placement mode** on the client: a translucent ghost of the exterior, the footprint outlined green or red, four rotations (Galaxies' footprints are grids, so placement turns in 90° steps), and the reason when it's red ("Too close to Anchorhead", "Too steep", "Water").
- The server re-checks everything (`check_placement`, pure, in `structures.cpp`):
  - inside the planet's bounds, not in water (`Heightfield::water_at`), not on a road (the bake's road map);
  - outside every NPC town's radius plus a margin (`HubTown`; **proposal**: 300 m), landmark, lair, camp and travel point (**proposal**: 150 m);
  - not overlapping another structure's footprint, at least 8 m between footprints (**proposal**);
  - the ground across the footprint varies by no more than the terrain layer can flatten (**proposal**: 3 m);
  - inside a player city's limits only where its zoning allows (Part 6);
  - the owner has the lots, and the planet, its cell and the owner are under their caps (see [budgets](#budgets-and-caps)).
- Placed, it stands as its **construction site** model for `BuildSeconds` and then becomes the structure (`player_structure.stf`: `construction_complete`).
- **Any style on any planet** (the user's choice, 2026-12-06): a Naboo house may stand on Tatooine.

### Placement overhaul (2026-12-23)

Built after an audit of placement as it stood. The calls below are mine, open to change.

**What was weak:**
- Only a structure's middle was checked against the world's buildings (2 m round it). A large house could put a corner through a town wall or a ruin.
- Nothing kept houses off what players are sent to outside towns: quest givers, terminals, services, workbenches, dungeon doors, zones and quest goals. A house could sit on a quest's waypoint.
- A house could go up around someone standing there, shutting them in its walls.
- A refusal said what was wrong but not where, and "too steep" didn't say by how much.
- Moving a house meant redeeding it, and redeeding waits until every piece of decor is picked up.
- A Game Master had only `/place` (in front of you, no ghost, quarter turns, nobody's), `/unplace` (the nearest) and `/deed`.

**For everyone:**
- **The whole footprint** is kept 1 m off world buildings and city structure solids (`World::building_in`). Town structures' spots (`Hub::town_structure_spot`) keep the old check of the middle only (`PlacementRules::whole_footprint = false`), so towns' shuttleports stay where they are.
- **More keepouts** (`GameServer::site_keepouts`): every quest person, vendor or service, mission terminal, workbench, War Terminal, quartermaster and gate outside a town's keepout, by `point_keepout` (30 m). Each zone, whole, plus 30 m. Each quest step's place on this planet, by its radius plus 30 m, and each of a use step's objects by 30 m. These sit beside the towns (radius + 300 m), lairs, camps and travel points (150 m).
- **Nobody standing there:** another player alive within 1 m of the footprint refuses it ("someone is standing there"). The placer may stand there: walls let anyone inside walk out.
- **Where and how much:** `placement_problem` returns why, where (what's in the way's middle) and how far round it the rule keeps. The reply carries them (`StructurePlaceReply::blocker`, `blocker_radius`), and the ghost rings a keepout or marks a spot with a post. Steep ground says "too steep (its ground varies 4.0 m; 3 m is the most)" and marks its highest or lowest point.
- **Aimed with the crosshair:** the ghost stands where the crosshair meets the ground, within reach. The wheel goes back to "in front, nearer or farther", and T follows the crosshair again.
- **Moving a house** (the terminal's Move, or `/move` at the one nearest the crosshair): its owner moves a house, guild hall or merchant tent while it stands. Decor, storage and vendors stay where they are inside it (they're kept in its own space), and so do its sign, lists, pool and condition. Moving is under placement's usual rules, with a zoned city's too, and keeps clear of everything but itself. Nobody may be inside it. The rest are refused: an installation is redeeded and placed again, since its spot is its harvest; a civic building stays where its city put it; one going up or condemned waits.

**For a Game Master** (a GM character, docs/GM.md; an admin's ordinary characters don't get these):
- **`/build <type> [player]`** builds any exported type with no deed (the start of an id lists the matches). It stands at once. With a player named, it's theirs: their lots aren't checked, and it has its deed so it packs up like any other. Without one, it's the world's: open, no upkeep, never packed up for neglect. City halls are refused, since founding a city takes its deed.
- **Looser rules** (`builder_rules`): no keepouts and no zoning, 1 m between structures, ground varying up to 12 m flattened, and a reach of 300 m. The world's edge, water, cut ground, the caps, the world's buildings and people standing there still hold.
- **Any angle:** Q and E turn by 15 degrees (Shift: 1), and R by a quarter. The yaw is kept as a float (`StructureEntry::yaw`). The store saves a quarter turn as 0 to 3, as before, and any other angle as 4 + its microradians in the same column, so there's no schema change.
- **Anyone's structure:** moved (city halls excepted: the city is where its hall is), its owner told. A Game Master is every structure's admin at its terminal, and has **GM: Pack up** there (`StructureRequest::gm_pack_up`): deed, decor and storage back to the owner, or a world structure simply gone.
- A deed is placed under a player's rules whoever places it.
- Everything a Game Master builds, moves or packs up is logged on the server.

Protocol 157. Tests: `structures_test` (`test_overhaul_rules`, `test_saved_yaw`, `test_game_master_building`, `test_moving_a_house`, and the wire).

**Left for later:** the doc's road check (the bake has no road map in core yet). Rotation at any angle for players, which Galaxies' grid footprints rule out. A Game Master's world structures as town set dressing in hub files (that's the placement editor's job).

### Terrain and flora

Galaxies flattens the ground under a structure with the terrain layer its template names. We do the same:

- **Export**: decode each structure's `.lay` (the same layer chunks the terrain evaluator reads in `.trn` files: boundaries and a flatten affector, to verify per file) into a flatten patch: a shape in structure space (rectangle or circle), a feather width, and how the height is chosen (the footprint's centre height when placed).
- **Core**: `Heightfield` gets a small set of **terrain patches**, the same pattern as its hole patches: `height_at` blends toward each patch's height inside its feather. Server and clients apply the same patches, so movement still predicts exactly.
- **Client terrain**: `SwgTerrainStreamer` rebuilds the chunks a patch touches when patches change. A 512 m chunk at LOD 0 is one rebuild.
- **Flora**: `World`'s trunk queries skip trunks inside a structure's footprint plus a margin (a mutable mask beside `flora_`), and `SwgFlora` skips growing any kind there. The `<bake>.trees` file is never rewritten.
- A structure leaves no holes in the terrain unless its export finds floors below ground (`pob-check` reports them). If any do, their hole patch joins the structure layer like a town's.

### Collision: a structure layer on `World`

`World` stays const and shared. Placed structures go into a **structure layer** it holds:

- `StructureLayer`: each placed structure's floors and walls (a house's `BuildingCollision`) or solids (an installation's collision mesh), in game space, filed in its own small grid (16 m cells, a hash map: a planet holds hundreds, not millions).
- Held as `std::atomic<std::shared_ptr<const StructureLayer>>` and replaced whole on every change, copy-on-write. Changes are rare (a placement, a removal), and readers (the server's tick, bots' threads, client prediction) never lock. `set_destroyed` is the precedent for mutable state on a const World.
- Every query looks at it too: `ground_at`, `support_at`, `resolve_walls`, `overlaps_walls`, `raycast_hit`, `walk_blocked`, `floor_between`, `inside_solid`. So does `near_structure`, which gives player structures the no-extract radius for free (Roadmap decision 6).
- **Navigation**: `NavGrid` builds cells lazily and shares them among bots. It gets `invalidate(box)` (or a version per region), called when the layer changes, so bots, creatures and the crowd route around a new house.
- **Spawns**: wildlife lairs, bandit camps and mission spawns never pick a point inside a footprint plus a margin.
- **Locked doors**: a building's doorways are crossable floor edges. Each structure's doorway edges are filed separately in the layer, tagged with the structure. `resolve_walls` takes an optional set of structures the mover may not enter, and treats their doorway edges as walls. The server passes each character's set; the client passes its own (sent with each structure as `locked_for_you`), so prediction agrees.

### Replication

Structures are drawn from far off (town buildings to 3 km), and almost never change. They don't ride in every snapshot.

- **`StructureList`** (reliable, new message): the structures within 3 km of the client, sent when it comes into range and again when one changes (a revision number per structure, like `static_key`). Each entry: id, type index, position, yaw, state (construction, standing, condemned), owner name, its sign's name, city id, condition, `locked_for_you`.
- **`StructureContents`** (reliable): a structure's placed decor and placeables, sent only to clients inside it or within 60 m, and again when they change. Each: item def, cell, transform, colors.
- **Management** goes through request/reply messages, like the bazaar's (`SpecialistRequest`): the structure terminal, the datapad's Structures tab, the Harvester Network terminal.
- The protocol version goes up once per phase that adds messages.

The client draws houses with `SwgBuilding.load_lit` (lit cells and sliding doors, as in towns), installations as props from the city export's prop path, and signs with the structure's name.

### Persistence

A new **`StructureStore`** interface beside `CharacterStore` (memory and SQLite implementations). [Architecture](ARCHITECTURE.md) puts housing in the backend service later; this interface is what moves behind it then.

| Table | Holds |
|---|---|
| `structures` | id (`PersistentId`), planet, type, owner, position, yaw, state, placed_at, grade and crafted stats (JSON), name, maintenance pool, condition, power pool, city, flags, revision, last accrual time |
| `structure_permissions` | structure, list (`admin`, `entry`, `ban`, `hopper`, `vendor`), character |
| `placed_items` | item id (an `items` row), structure, cell, position, rotation. Placed items are left out of their owner's inventory listing. |
| `stored_items` | item id, structure, container item (storage) |
| `hoppers` | structure, resource id, amount (an output hopper; a factory has input and output) |
| `resource_spawns` | Part 3 |
| `cities`, `city_people` (candidates, votes, militia and bans; citizens are worked out from residences) | Part 6 |
| `characters.last_login` (new column) | for the inactivity rule. With accounts, the account's latest login across its characters, so an alt playing keeps a main's house. |

Writes happen when something changes (placement, permissions, a decor move after the mover lets go). Pools and accruals are written by the hourly sweep. Nothing is saved per tick.

### Ownership, permissions and residence

Galaxies' lists, from `player_structure.stf`:

- **Admin**: manages and decorates. The owner is always admin and can't be removed.
- **Entry**: may enter a private building. **Ban**: may never enter, even a public one. Only buildings have these lists.
- **Hopper**: may collect from an installation's hopper. Only installations have it.
- **Vendor** (Part 7): may place a vendor here.
- **Private or public**: a house's doors are locked to everyone not on Entry or Admin. Civic buildings are always public ("This structure is always public").
- **Transfer**: to a character with the lots for it, never to a banned one.
- **Residence**: declare one house as your residence, once every 24 hours. It decides city citizenship (Part 6).

### Maintenance, condition and inactivity

As decided:

- Each structure has a maintenance rate (credits an hour: its type's, lowered by its grade, raised by city property tax). Its owner tops the pool up from their credits or bank, **from anywhere**: the structure's terminal, the datapad's Structures tab, or any Harvester Network terminal. Galaxies made you walk to it; we don't.
- The **hourly sweep** (the server, every structure on its planet, loaded area or not; data only) takes maintenance from each pool.
- **Pool empty**: condition falls (**proposal**: 5% a day), and the owner is warned at login and on the datapad (Galaxies mailed `mail_structure_damage`; we have no mail).
- **Condition 0: condemned.** It still stands but is locked: no entry, no decorating, installations stop. Paying the arrears plus a repair charge (**proposal**: 10% of a week's maintenance per 10% of condition) unlocks it ("CONDEMNED STRUCTURE", `fix_condemned_title`).
- **Inactivity**: an owner whose last login is over **90 days** ago has their structures **packed up** by the daily sweep: each one leaves the world, its deed (with its grade, condition reset) and every placed and stored item go to the owner's inventory, and its hopper to their Material Vault. Nothing is destroyed.
- **Condemned for 30 days (proposal)**: packed up the same way, so an active player who stops paying can't block land forever. The user decided "condemned and locked"; this is my addition for their review.
- **Admin removal** (moderation): an admin's `/unplace` by the structure packs it up the same way. `swbfo_server --structures <db>` lists them (read only: a planet's running server holds its own, so an offline delete would fight it).
- Maintenance is the main credit sink these systems add. Size it with `swbfo_balance` against what a character at the relevant level earns an hour (**proposal**: a small house about 10 minutes of level-appropriate missions a day).

### Redeeding

The owner can turn a standing structure back into its deed when it's empty: no placed items, empty hopper, factory stopped ("You must first empty the harvester's hopper before you may destroy it or reclaim the deed", `destroy_empty_hopper`). The deed keeps its grade; the maintenance pool is refunded. This is how a player moves house.

---

## Part 2: Houses and decoration

### Houses

- Houses are the building types (with interior cells) from the table above: generic, Tatooine, Naboo and Corellia styles; small, medium and large; the second floorplans as their own types.
- Inside, cells are lit by their own Galaxies lights through `swg_cell.gdshader`, as town buildings are. Large houses with elevator cells get lifts (`World::Lift`) from the export, as towns do.
- Every house has a **structure terminal** by its door (management, permissions, maintenance, redeed, rename).
- Grade (from the deed's craft) changes what a house costs and holds, never combat. **Proposal:** Flawed +15% maintenance; Standard as listed; Fine −10% maintenance and +10% decor limit; Exceptional −25% maintenance and +25% decor limit.
- **Guild halls**: the templates exist, but player guilds don't. Until they do, a guild hall is a large house with a bigger decor limit. Guild ownership comes with guilds.
- **Merchant tents**: a 1-lot structure for vendors (Part 7).

### Decor (the look-only exception)

- New item kind `Kind = decor`: a furniture template and a name (from Galaxies' string files). It goes indoors only; outdoor decor waits for city gardens and plazas. No dyes: none of the 329 furniture templates has a palette (Galaxies' furniture was never colorable).
- No stats, never worn: it does nothing for its owner but look, and count toward the house's Quality Score (below). A grade since 2026-12-31.
- **Catalog**: generated from the 329 furniture templates by `rebuild_imported_assets.py` (all exports live there), each with its model exported. Their models already come through the city export's furniture path (Mos Eisley places 900 pieces).
- **Where decor comes from:**
  - **Architect** schematics (cheap, small materials; leveling filler, and decor orders at artisan terminals);
  - **city quartermasters**, blueprints only (no finished decor): furniture named for a place at that place (Candle 'Theed' at Theed) and the themed sets where their theme lives (Tatooine's at Mos Espa), for credits at a reputation tier ([city reputation](CRAFTING.md)); generic furniture Architects learn by level (Architect sourcing rework, below);
  - rare **drops** (junk-dealer finds, named elites, and since 2026-12-21 the Architect's drop-only style sets: [BLUEPRINT_SOURCES.md](BLUEPRINT_SOURCES.md)), and the **Legacy rewards** left out so far as decorations only: the infected egg and the dormant hanging egg ([Legacy](LEGACY.md));
  - the bazaar.
- **Decorate mode** (client): pick an item from inventory and it appears in your current cell at the crosshair, on the floor. Move it along x, y and z, turn it (yaw, plus pitch and roll as Galaxies' rotate commands allowed), snap on or off (0.25 m, 15°), drop to the floor, pick it back up. Admins only.
- The server checks that the point is inside one of the structure's cells (over that cell's floor triangles, between its floor and ceiling) and that the house is under its decor limit.
- Decor has no collision: people walk through it, as through furniture in town rooms. It never traps anyone, and needs nothing from `World`.

### Quality (the owner, 2026-12-31)

"People compete on leaderboards for total quality and highest average quality in their house, grade has some max/range quality equivalent." It gives nothing in play: a score to compete on.

- **A piece's quality** is 1 to 100 (`decor_quality`, items.h). Its grade sets the band, and its materials' score (60%) and luck (40%) where in it:

  | Grade | Quality |
  |---|---|
  | Flawed | 1 to 25 |
  | Standard | 26 to 50 |
  | Fine | 51 to 75 |
  | Exceptional | 76 to 100 |
  | Legendary | 100 |

- **The grade** is a craft's, with gear's odds ([CRAFTING.md](CRAFTING.md), Grades): Exceptional is its own small roll, 0.8% to 3.5% before Experimentation Focus. The quality is kept in the item's json (`"quality"`). A factory rolls each craft's too.
- **Decor found, bought or made before this** is Standard, quality 38 (`item_quality`: the middle of its band).
- **What counts:** every piece placed in the house. Storage, crafting stations and terminals have jobs, so they have no quality, and what's kept in storage doesn't count.
- **Shown:** on the piece's tooltip, over it in decorate mode, and as the house's total and average at its terminal, to anyone who opens it.
- **Leaderboards** (swbfo.com/leaderboards.html, Houses): the total, and the average of houses with at least 25 pieces (`quality_average_pieces`). Each player's best standing house or guild hall counts, listed with its planet, never where it stands.

### Functional placeables (not decor)

These have jobs, so they aren't look-only:

| Placeable | Does | Graded by its crafter |
|---|---|---|
| Storage container (chest, crate, cabinet models) | Holds items (`stored_items`), for admins | Capacity |
| Private crafting station (the four kinds: Weapon & Droid, Armor & Clothing, Food & Chemical, Structure & Machinery) | A workbench (`station_makes`) for whoever may enter | Grade bonus on crafts made at it (**proposal**: Fine `grade` +0.05, Exceptional +0.1, below a perk's 0.15) |
| Harvester Network terminal | Part 4 | None |
| Vendor | Part 7 | None |
| Structure terminal | Built in, one per structure | None |

---

## Part 3: Deep resources

Harvesters need resources that move, or the first good spot is the only spot forever. The Roadmap already asks for spawns with lifespans and planetary shifts.

### Spawns

- **Classes** (new `game/crafting/resource_classes.ini`), drawn from Galaxies' `resource_tree.iff`: each class says its category, which planets it spawns on (the tree's planet classes, "Tatooinian ..."), how many of it may be active at once (the tree's min/max types and pools), and each stat's min and max.
- Galaxies has up to 11 attributes; we have 5 plain-English stats. **Proposal**, mapping: overall quality → Quality, conductivity → Conductivity, unit toughness and shock resistance → Toughness, malleability → Malleability, decay resistance → Purity. Classes without an attribute roll ours in the middle third.
- **`ResourceSpawner`** (core, deterministic from a galaxy seed and the time): keeps a set of active spawns per planet per category. **Proposal**: minerals 4, chemicals 3, gas 3, water 1, flora 3, energy 3 on each planet, never two of one class at once (each planet has one water class, so one water spawn). Each lives **6–14 days**, staggered so something on every planet changes every day or two.
- A resource class is the material: "Culsion Inert Gas" always has the same stats, wherever and whenever it spawns, and all of it stacks together in a vault or hopper. A spawn is where and when a class can be found: it goes by its class's name, carries its class's stats, and has a concentration field: **3–6 peaks** scattered across the planet's 16 km (each 300–900 m across, with the existing wave noise), so a good spot is worth looking for and is somewhere new each time.
- **Organic and salvage** stay as they are: from corpses and wrecks, by creature and gang (Foraging, Salvaging).
- **Energy** becomes an eighth category (`ResourceCategory::energy`; classes: radioactive, solar, wind, geothermal). Only generators harvest it, except radioactive, which a Surveyor can also extract by hand. The Multi-Scanner gets an Energy mode.

### Registry and the old resources

- **`ResourceRegistry`**: every spawn there has ever been, by id. A Material Vault stack's stats must outlive its spawn, so spawns are kept forever (a row each; small). `CraftingBook::find_resource` looks there.
- One registry for the galaxy. All planets step on one thread now; when planets move to processes of their own, it moves to the backend.
- The 16 static resources stay in the registry as "legacy" ones, so stacks already in vaults keep working. They stop being extractable.
- Manual extraction, the Multi-Scanner, survey missions (`JobKind::survey`) and the Surveyor's Rare Finds all switch to the planet's active spawns. The scanner lists the active spawns of its mode on this planet, with stats.

---

## Part 4: Installations

### Harvesters

| Category | Templates (personal / medium / heavy) |
|---|---|
| Mineral | `mining_ore` style 1 / style 2 / heavy |
| Chemical | `mining_liquid` style 1 / 2 / 3 |
| Gas | `mining_gas` style 1 / 2 / 3 |
| Water | moisture vaporator / medium / heavy |
| Flora | flora farm / medium / heavy |

(The creature farm stays out. Galaxies never finished it either.)

- **Placing**: anywhere a structure may stand. After placing, its terminal lists the active spawns of its category at that spot with their concentration and stats, and the owner picks one. The Multi-Scanner is how you find the spot.
- **Output**: `Rate × concentration × grade factor` units an hour, into its hopper until full. Galaxies had units per minute from base extraction rate × concentration. Our recipes use single and double digits (a median slot is 3 units, 14 at most, more for marks and focus), so ours are far smaller.
  **Proposal** (Standard grade, an hour at 100%): personal 8, medium 16, heavy 28; hoppers 300, 600, 1,000. A heavy on an 80% spot makes about 540 a day. Grade: Flawed ×0.85, Fine ×1.15, Exceptional ×1.3 on rate and hopper.
- **Spawns expire**: a harvester whose spawn is gone stops ("depleted") and says so on the datapad. Its owner points it at a new spawn there, or redeeds and moves it. That's the planetary shift working.
- **Hoppers hold several resources**: re-targeting keeps what's in it.
- **Worked out lazily**: no per-tick work. Each installation keeps its last accrual time; what it made since is worked out when it's looked at, collected from, or swept hourly: `min(rate × time, hopper room, power left, maintenance left, spawn's end)`. A thousand harvesters cost nothing between sweeps.
- **No experience from harvesters**: income, not leveling. Experience stays with doing things.
- **Never attacked** (decided).
- **Collecting**: at the harvester, or remotely at a Harvester Network terminal. Collection goes into the Material Vault. The Hopper list lets friends collect too.

### Generators and power

Galaxies' harvesters burned power; generators made it. That's what makes energy a resource worth trading, so the loop stays, but without the walking:

- Generators (fusion, solar, wind, photo-bio) harvest an energy spawn as a harvester does. Their output is power.
- **The owner's planetary grid**: each planet totals its owner's generator output and draws each harvester's `Power` from it automatically. A shortfall is shared out evenly, and the datapad shows it.
- Anyone can also deposit energy units from their vault straight into a harvester's power pool ("Deposit Power", `player_structure.stf`), so you can run harvesters without owning a generator.
- **Proposal**: 1 power = 1 energy unit; personal 2 an hour, medium 4, heavy 6; generators make `Rate × concentration` like harvesters, at personal-harvester size.

### Factories

Galaxies' manufacturing schematics become our **Recipe Presets** ([Professions](PROFESSIONS.md), Crafting 3):

- Four kinds, matching the crafting stations: weapon (Weapon & Droid), clothing (Armor & Clothing), food (Food & Chemical), structure (Structure & Machinery). A factory makes only its station's professions' schematics (`station_makes`).
- **Loading**: the owner loads one of their Recipe Presets (schematic, resources, focus, mark), sets a count, and fills the input hopper from their vault. The factory snapshots the owner's crafter level and crafting perks at loading.
- **Running**: one item every N minutes (**proposal**: 10 for Standard, faster with the factory's grade), rolled at the preset's odds like a hand craft, into the output hopper. It stops when the count is done, the input runs out, or the output hopper is full.
- **No experience** for factory output (as harvesters).
- It is what Merchants stock vendors from, and what lets one Architect supply a city's houses.

### Harvester Network terminal and the Structures tab

- **Datapad: a new Structures tab**: every structure you own or admin, on every planet. Per structure: condition, maintenance pool and hours left, power, hopper fill, its spawn and when it ends, its factory's progress. Actions: pay maintenance, deposit power, retarget a harvester, start or stop, rename, permissions.
- **Collecting needs a Harvester Network terminal**: at every town's artisan terminals, in player city halls, or placed in your house. This is the one thing you go somewhere for, and it isn't a harvester.
- Galaxy-wide: one terminal reaches harvesters on every planet ([Professions](PROFESSIONS.md): "instead of visiting every hopper across multiple planets").

---

## Part 5: The Architect overhaul

### What an Architect makes

| Workbench group | Schematics | Learned by level (no blueprint) | From city quartermasters (blueprints) |
|---|---|---|---|
| Housing | Every house type, merchant tent, guild hall | Generic houses, merchant tents, the generic guild hall | Each style's houses and guild halls at its own planet's towns (Tatooine style at Tatooine towns, ...) |
| Installations | Harvesters (5 × 3 sizes), generators (4), factories (4) | Every harvester and generator, late (50 to 85) | Each factory with its crafting station, where that work is done |
| Civic | City hall and every civic structure (Part 6) | None | Planet hubs, at higher reputation tiers |
| Furniture | Decor, storage containers, private crafting stations, the Harvester Network and vendor terminals | Every generic piece and container, a style a few levels on; the terminals (30, 50) | Furniture named for a place, at that place; the themed sets (Tatooine, Imperial, Jedi, starship) |
| Field Kits | The three existing kits | As now | As now |

- Deeds are big resource sinks: **proposal**, a small house about 60 mineral, 30 chemical and 20 flora at Standard, and harvesters about a third of that. That's what gives harvesters a market.
- Every deed and functional placeable rolls a grade (the existing grade odds, perks and focus), and the grade sets the stats above (maintenance, decor limit, rate, hopper, capacity, station bonus). Loot and vendor copies are Standard, as for every crafter.
- Experience: crafting (`base_xp` scaled up with the schematic's size), artisan orders (deeds and furniture join `craft_order` jobs) and supply runs. Placing earns nothing.

### Perks (proposal, approved 2026-12-06)

The current perks mostly serve field kits. Kits stay, but structures are now the profession. The two Field-Kit perks fold into the kits' baseline numbers, and Production Line is limited to furniture and kits (a free house is too much).

| Level | A | B |
|---|---|---|
| 1 | **Structural Experimentation** (licence): better grades (`grade` 0.15) | **Thrifty Builder** (licence): 20% fewer materials (`materials`) |
| 25 | **Efficient Design**: structures from your deeds cost 15% less maintenance | **Contract Builder**: orders and supply runs pay 50% more (`order_pay`) |
| 45 | **Deep Bore**: harvesters and generators from your deeds extract 15% more | **Production Line**: 25% chance of one more furniture or kit (`extra_item`) |
| 65 | **Focused Experimentation**: focus at half the extra (`focus_cost` 0.5) | **Seasoned Architect**: 25% more Architect experience |
| 85 | **Masterwork Structures**: Exceptional twice as likely (`exceptional`) | **Master Planner**: houses from your deeds hold 50% more decor; factories from your deeds work 25% faster |

No buttons, as now. "From your deeds" means the structure carries its crafter's id and their perk values at crafting, so a deed sold on the bazaar keeps its maker's perks.

---

## Part 6: Player cities and the Politician

Galaxies' rules come from `string/en/city/city.stf` unless a source is given. Numbers its client files don't hold are marked.

### Founding

- A Politician (their licence at 1) places a **city hall** deed (an Architect's) at least 1 km from any NPC town (**proposal**; Galaxies says only "too close to", `city_too_close`) and far enough from other cities that their limits could never overlap at full size.
- The city must gain **10 citizens within 24 hours** or its hall is removed ("you will need to acquire 10 citizens..."; `new_city_fail_body`). We return the deed rather than destroy it.
- City names are unique per planet (`city_name_new_d`), with a profanity filter and the admin tool to rename.

### Citizens and ranks

- You're a **citizen** of the city your declared residence stands in. One residence per character, so one city.
- The city's rank is worked out at a **weekly update**, one rank at most per update (the developer-era Scrapbook archive).

| Rank (`city.stf`) | Citizens (Scrapbook) | Radius (Scrapbook) | Civic structures it allows (Fandom wiki) |
|---|---|---|---|
| 1 Outpost | 10 | 150 m | City hall, small gardens |
| 2 Village | 20 | 200 m | Bank, garage, medium gardens, cantina |
| 3 Township | 35 | 300 m | Cloning facility, large gardens, hospital; a specialization |
| 4 City | 55 | 400 m | Shuttleport, theater |
| 5 Metropolis | 85 | 450 m | |

- These are Galaxies' numbers for a full server. **Proposal**: keep them in a data file with a `CitizenScale` multiplier, and run the alpha at 0.3 (3, 6, 11, 17, 26).
- **Demotion**: a structure the new rank can't support gets a week's warning and is then removed (`structure_invalid_body`, `structure_destroyed_body`), as is anything outside a reduced radius (`structure_destroyed_radius_body`). We pack up rather than destroy, and only civic buildings (their deeds back to the mayor). Players' houses outside the smaller limits stay where they are: their owners are no longer citizens (H8b's call).

### Civic structures

The mayor places them; the **treasury** pays their maintenance ("Civic structure: Maintenance handled by city", `player_structure.stf`). Each one does what its town equivalent does here:

| Structure | Does |
|---|---|
| City hall | The city terminal (management, treasury, taxes, citizenship report, militia, voting), a Harvester Network terminal, and a structure terminal |
| Bank | A bank terminal (`bank_screen.gd`) |
| Cloning facility | A clone bay: bind here, and you're cloned here when you die |
| Shuttleport | A `[service] Type = travel` point joined to the planet's shuttle network, with the city's travel fee on top |
| Cantina, theater | Entertainer venues, as town cantinas and theaters are |
| Hospital | A Doctor venue, as town hospitals are |
| Garage | A vehicle terminal: call and swap speeders and mounts (repairs too, once vehicles wear) |
| Gardens | Outdoor decor: look only, civic |
| Mission terminals (built 2026-12-27; Village, proposal) | A general Mission Terminal and the Artisan, Bounty, Entertainer and Scout Terminals, each offering what the nearest town's terminal of its kind on the planet offers (the user's, 2026-12-27), used where it stands. Decor, as the War Terminal is: `decor_city_mission_terminal[_artisan\|_bounty\|_entertainer\|_scout]` (`Terminal = mission` or `mission_<kind>`, Galaxies' terminal of each kind), made by an Architect from level 30 (proposal). Each is placed in a building inside the limits of a city that's a Village or more, one of each a city (proposals). Used within 3 m and on its floor (`GameServer::city_mission_terminal`), it offers that town terminal's work: a general terminal's lairs and camps near the town, a profession terminal's jobs, the same ones as at the town's until the window turns. A planet with no town terminal of its kind leaves it with nothing to offer. A city that falls below Village keeps them, but they offer nothing until it's a Village again. A city's Artisan Terminal is a Harvester Network terminal as well, as a town's is. Player-made quests stay on the City Quest Terminal. |
| War Terminal (built 2026-12-25; Township, proposal) | Every battle queue, ground and space, as [Design](DESIGN.md) promises player cities. Decor, as the City Quest Terminal is: `decor_city_war_terminal` (`Terminal = war`, Galaxies' HQ terminal, as most towns' War Terminals stand over), made by an Architect from level 50 (proposal). It's placed in a building inside the limits of a city that's a Township or more, one a city (proposals), and queues as a town's War Terminal does (`GameServer::city_war_terminals`, within 3 m and on its floor). A city that falls below Township keeps it, but it doesn't queue until the city is a Township again. |

### Treasury and taxes

From `city.stf`'s tax screens:

- **Income tax**: a flat fee from each citizen every week, 0–2,000 credits.
- **Property tax**: a percentage of the maintenance every structure in the city pays (**proposal**: 0–50%).
- **Sales tax**: added to prices on vendors in the city (**proposal**: 0–20%).
- **Travel fee**: the city's share on top of shuttleport tickets (**proposal**: 0–500 credits).
- Anyone may deposit into the treasury. Each week the treasury pays the city's own maintenance (by rank, more for being **registered**, more for a specialization) and its civic structures'. Short of credits, civic structures decay as players' do (`structure_damaged_body`).
- **Registered** cities show on the planetary map with their civic structures (`register_d`). Every city shows its limits on the map and says "Entering <city>" at its edge.
- **Zoning**: the mayor decides whether only citizens (plus a permit list) may place structures inside the limits.

### Mayor, elections and militia

- **Elections** run continuously. Candidates must be citizens holding the Politician licence (`register_nonpolitician`); the incumbent is entered automatically (`register_incumbent`). Citizens vote and may change their vote any time (`mayoral_vote_d`). **Proposal**: a term is 3 weeks; at its end the leader becomes or stays mayor and a new race starts.
- **Militia**: citizens the mayor appoints. They can ban visitors from the city's services (its terminals refuse them). Galaxies also let them make a visitor attackable within the limits (`city_warned`). That waits for open-world PvP rules.

### Specializations

Galaxies (rank 3 and up; one at a time, with a cooldown to change; each raises weekly city maintenance; the Politician learns which are available). Ours, with Galaxies' numbers where the effect maps onto our systems:

| Specialization | Galaxies (`city.stf`) | Ours, inside the limits |
|---|---|---|
| Improved Job Market | Missions pay 15% more | Missions and jobs taken at the city's mission terminals pay 15% more (built 2026-12-27) |
| Sample Rich | 20% bigger samples | Manual extraction yields 20% more |
| Manufacturing Center | 10% assembly bonus | Crafting at stations and factories uses 10% fewer materials |
| Research Center | 15% experimentation bonus | Crafts roll grades with `grade` +0.1 |
| Medical Center | Medical healing 10% stronger | Doctor heals 10% more |
| Entertainment District | Entertainer healing 10% stronger | Entertainer heals and buffs 10% more |
| Clone Lab | Clone insurance 20% cheaper | Cloned at the city's facility: open-world death penalty 8% instead of 10% |
| Stronghold | Militia defense bonus | A faction city's side has 50% more reinforcements (150, not 100) when other sides' cities come for its command posts ([City battles](CITY_BATTLES.md) Part 7). It took Farming Community's place (ours: Galaxies never had that working) on the Politician's 85 B perk, the user's choice of replacing one (2026-12-27); the 50% is a proposal. A sanctuary can't take it. |

### The Politician (proposal, approved 2026-12-06)

Non-combat; a licence at 1 (found a city, run for mayor, manage one); **no buttons**. Its perks are the specializations a city whose mayor knows them can choose:

| Level | A | B |
|---|---|---|
| 1 | **Civic Planner** (licence): found cities, stand for mayor, manage a city; your city's civic structures cost the treasury 15% less | **Campaigner** (licence): the same; a city you found has 48 hours, not 24, to gain its citizens |
| 25 | Improved Job Market | Sample Rich |
| 45 | Medical Center | Entertainment District |
| 65 | Manufacturing Center | Research Center |
| 85 | Clone Lab | Stronghold |

**Experience** comes from running a city: citizens joining, civic structures placed, the city ranking up, each week in office, and taxes spent on civic maintenance.

[Professions](PROFESSIONS.md) and the Roadmap list the Politician as deferred to Stage 14; this replaces those notes.

### Cities and the Civil War (later)

[Design](DESIGN.md) says cities in faction zones can hold command posts and be contested. That belongs to the open-world Civil War (Roadmap, Stage 14 item 3). A city declared as a settlement (H11) has a side, a faction city's or a sanctuary's, in the `cities` table's faction field. Command posts and player city battles come later (H11's Next).

---

## Part 7: Vendors (Merchant)

[Design](DESIGN.md) lists player-run shops. In short (a Merchant follow-up details it):

- A **vendor** is a placeable (a terminal or an NPC, as Galaxies had) in a house, merchant tent or city building where you're on the Vendor list. A Merchant has more vendors with level (**proposal**: 1, plus one at 25, 50, 75 and 100).
- Its listings show in the **bazaar's search** with the vendor's place and a waypoint ("Enable Vendor Search", `player_structure.stf`). Buying happens at the vendor, which is the reason to visit shops and cities. Sales tax applies inside a city.
- Vendors have a small maintenance of their own.
- As built (H9): a terminal for now (Galaxies' standard vendor terminal); NPC vendors are later. Anyone may put out one vendor (Merchant has no licence, so everyone is at least level 1); Merchant levels 25, 50, 75 and 100 add one each.

---

## Server, protocol and performance

### New code

| Piece | Where |
|---|---|
| Types, placement checks, harvester and factory maths, city rules (pure, no networking) | `core/include/swbfo/core/structures.h`, `core/src/structures.cpp` |
| Resource spawns and the registry | `core/include/swbfo/core/resources.h`, `core/src/resource_spawns.cpp` |
| Structure layer in `World`, terrain patches in `Heightfield` | `world.h/.cpp`, `heightfield.h/.cpp` |
| The server's side (placement, sweeps, management, replication) | `core/src/server_structures.cpp`, `core/src/server_cities.cpp` |
| Store | `StructureStore` in `persistence.h`; SQLite in `sqlite_store.cpp` |
| Protocol | `core/net/protocol.h`: `StructureList`, `StructureContents`, structure and city requests and replies |
| Client | `game/rendering/player_structures.gd` (drawing, signs, ghosts), `game/ui/structure_screen.gd` (terminal), `game/ui/decorate_mode.gd`, the datapad's Structures tab, `game/ui/city_screen.gd` |
| Exports | `tools/swg`: an `export-structures` command (buildings, installations, construction sites, footprints, terrain layers, furniture), run by `tools/assets/rebuild_imported_assets.py` |
| Admin | `swbfo_server --structures <db>` (list, inspect, remove = pack up), as `--bugs` |

### Tests

- `core/tests/structures_test.cpp`: placement rules, lots, maintenance and condition over time, condemn and unlock, inactivity pack-up, lazy harvester accrual across expiries and full hoppers, power sharing, factory runs.
- `core/tests/resource_spawn_test.cpp`: the spawner is deterministic, keeps its counts, staggers expiries, stats inside class ranges; old vault stacks still resolve.
- `core/tests/world_test.cpp` additions: walking into, up and out of a placed house behaves like a town house; a locked door stops the right people only; flattened terrain agrees between server and client; nav routes round a new structure.
- `core/tests/city_test.cpp`: founding deadline, rank changes one step a week, demotion warnings, taxes, elections.
- A Godot end-to-end test in the style of `stage7_crafting_test.gd`: place a house, enter, decorate, redeed.
- Run the test executables from the repo root, one suite at a time (`ctest` in parallel gives false failures), with the game DLL built Release.

### Budgets and caps

Nothing here uses a metered service: structures live in the VPS's database. Caps still keep the server and clients bounded, and refuse when hit rather than degrade:

- Per character: 10 lots. Per structure: its decor limit (**proposal**: small 150, medium 250, large 400).
- Per planet: **proposal** 4,000 structures; per 1 km cell: 60. Placement refuses past them.
- Login-time warnings only; no email about structures. If email warnings are wanted later, they go through the accounts Worker's capped email budget ([Backend](BACKEND.md), caps), off by default.
- Client: measure town-heavy spots with `game/tools/perf_probe.gd` once a test planet holds a few hundred structures. The open world is script-bound, so structures are drawn from lists built off the frame (`ClientLists.of`), not walked each frame.

---

## Phases

Each phase ends playable and tested. H1 to H3 make houses; H4 to H5 make extractors; H8 makes cities.

**Progress (2026-12-06):**
- **H0 done.** `swgtool export-structures` writes all 132 types in `game/structures/structures.ini` (the rebuild script's "structures" step). The viewer scene was skipped: H1's live test draws them in game instead.
- **H1 done except locked doorways**, which move to H2: door blockers only mean something once there are owners and Entry lists.
  - **Core:** `structures.h` (StructureBook, boxes, collision, patches, `apply_structures`); `World::set_structures` (a hashed layer, swapped atomically, that also clears trees); `Heightfield::set_patches`.
  - **Server:** an admin `/place <type> [quarter turns]` and `/unplace`, logged. A join token's admin role grants these; on a server without accounts, every player has them.
  - **Sync:** `StructureSync` / `StructureAck` (protocol 90). After a change, the hub's street nav forgets the area.
  - **Client:** `rendering/structures_view.gd` draws each structure through `SwgCity.add_objects` (its doors and rooms work like the town's), rebuilds the terrain chunks under it, and clears flora in its circle.
  - **Tests:** `structures_test`; `game/tests/structures_live_test.gd`, which places a Tatooine house in the desert by Mos Eisley.
  - Placed structures aren't saved yet: `StructureStore` is H2.
- **H2 part 1 done: deeds, placement, the store.**
  - **Deeds:** item kind `deed` (`Deed = <structure id>`). `game/items/deeds.ini` has one for each of the 54 types a character places (civic deeds come with cities, H8). It's written by `tools/assets/make_deeds.py`, and `structures_test` checks it's complete. Admins hand them out with `/deed <type>` until Architects craft them (H6).
  - **Placement:** `check_placement` (pure, `structures.cpp`) checks the planet's edge (50 m), water, cut ground, steepness (3 m across the ground), keepouts (each town's radius + 300 m; lairs, camps and travel points + 150 m), 8 m to another structure, 60 to a 1 km square, and a building under its middle. The server adds the owner's lots (10, counted over every planet), 64 m reach, and alive, not in a battle. Roads aren't checked: the bake has no road map yet.
  - **Protocol 93:** `StructurePlaceRequest` (check only, or place) and `StructurePlaceReply`. `StructureEntry` gains its owner (sent as a table), sign name (24 characters at most), state, seconds left building, condition and `locked`.
  - **Store:** `StructureStore` (`persistence.h`; memory, and SQLite tables `structures` and `structure_permissions` beside the versioned ones). A planet's structures come back when its server starts. An admin's structures are saved too (nobody's: no lots, no upkeep).
  - **Construction:** a deed's structure stands as its construction site (`<type>_construction`, exported in H0) for its type's BuildSeconds, by the clock. The finished building's walls stand from the start.
  - **Pack-up:** `/unplace` on an owned structure gives its deed back (same grade) to the owner's inventory, online or not.
  - **Client:** the inventory has a Deeds tab with Place. `ui/placement_mode.gd` stands a see-through ghost of the outside in front of the player, its ground green or red with the server's reason over it, re-checked 4 times a second as it moves. R turns it, the wheel moves it nearer or farther, click places, Escape or right-click cancels. `structures_view.gd` draws the site, then the building.
  - **Cap:** one `StructureSync` carries a whole planet, so a planet holds 1,000 structures (`max_structures_synced`, `PlacementRules::per_planet`) until structures are sent by range (`StructureList`, 3 km).
  - **Tests:** `structures_test` (rules, lots, the wire, a deed placed, built, saved, brought back by a new server, packed up); `game/tests/structures_deed_test.gd` (the live flow by Mos Eisley).
- **H2 done: ownership.** Part 1 above, and:
  - **Terminal (protocol 94):** `StructureRequest` / `StructureReply` (`StructureDetail`). Anyone may look. The owner and admins rename its sign, make it public or private, edit the Entry and Ban lists and pay in. Only the owner chooses admins, hands it over (to a character with the lots who isn't banned), declares it home (once a day; extras `residence`, `residence_at`) and redeeds. Names on the lists must belong to real characters, 50 to a list. The client's `ui/structure_screen.gd` opens at any of its doors (3.5 m), or anywhere round an installation, which has none. It asks the server again every 2 s while open, and closes if you walk 8 m off.
  - **Locked doorways:** `export-structures` writes each building's passable portals out of its outdoor cell as `[door] Quad` (46 types, every house and guild hall). `structure_collision` turns them into door faces pointing out. `World` files them per structure (`visit_doors`), and `resolve_walls` / `MoveParams::locked_structures` apply only the ones locked to that mover. They're walls from outside and nothing from inside, so anyone locked in walks out. Server and client keep the same per-player list (StructureEntry's `locked`): a condemned structure is locked to everyone, its owner included.
  - **Upkeep** (`structures.h`): `structure_maintenance` (Maintenance by grade: Flawed +15%, Fine -10%, Exceptional and Legendary -25%). `accrue_upkeep` draws from the pool, then condition falls 5% a day; at 0 the structure is condemned. `pay_upkeep` pays repairs first (a week's maintenance from 0, the proposal's 10% a week per 10% of condition), and the rest goes to the pool. Upkeep starts when construction finishes.
  - **Sweep:** hourly by the unix clock (catching up at a server's first update). It saves what changed, packs up whatever's been condemned 30 days, and packs up the structures of owners away 90 days. Absence is measured from `last_login`, set at each join and while online; with accounts, the latest login across the account's characters counts.
  - **Pack-up** (`GameServer::pack_up`: inactivity, condemned, redeed, `/unplace`): the deed goes back at its grade, and the pool comes back as credits. An owner who's offline (perhaps on another planet) gets them at their next login, through the extra `structure_refund`. Their residence is cleared. Login also warns of condemned, decaying, or under-a-day structures (there's no mail yet).
  - **Admin:** `swbfo_server --structures <db> [--owner <name>] [--planet <name>]` lists them, with each owner's last login.
  - **Tests:** `structures_test` (upkeep, the doorways, the wire, and a terminal session through a server: lists, bans, public, admins, sign, pay, drawn, condemned and repaired, home, handed over and back, redeeded, the 90-day pack-up with the pool owed at login). `game/tests/structures_terminal_test.gd` puts a house up by Mos Eisley, walks to its door, opens the terminal, pays, renames and redeeds.
  - **Later:** paying from the datapad's Structures tab and Harvester Network terminals (H5); city property tax on the rate (H8); the Hopper and Vendor lists (H5, H9).
- **H3 done: decor.**
  - **Catalog:** `swgtool decor-catalog` writes `game/items/decor.ini` (the rebuild script's "decor catalog" step; a tracked file) from the furniture templates. That's 324 items: names from Galaxies' string tables, priced by style (cheap 150 to Kashyyyk's rewards 2000; storage 50% more). Five templates have no model to draw and are left out (the bacta tank, the cantina seat and others). `swgtool export-decor` exports each one's model to `imported_assets/decor/` (the "decor" step). The appearance loaders learned "no render" detail levels, particle parts in components (a lamp's glow is left out) and parts named by their whole path, so lit lamps, holograms and totems export. `export-city` 5 picks the same lamps up in towns.
  - **Item kind** `decor` (`items.h`): its Template is its look; `Container = n` makes it storage (22 chests, armoires, cabinets, bookcases and toolchests hold 50) and `Station = weapon|clothing|food|structure` a private crafting station. Decor is look-only and has no grade, but for containers and stations (H6: `is_graded_decor`). A container's capacity and a structure's decor limit go by grade (Flawed -10%, Fine +10%, Exceptional +25%).
  - **Placeables** (`game/items/placeables.ini`, hand-written): the four private crafting stations (Galaxies' station models, 6000 credits) and the Legacy eggs.
  - **Rooms:** `export-structures` 2 writes each building's cells' floors (`[room]`: cell, name, floor triangles). `decor_cell` and `decor_floor` (`structures.h`) find the room a point stands in: over a floor, from just above it to 4 m up.
  - **Store:** `StructureStore` gains structure items: a placed piece (cell, position and yaw, pitch and roll in the structure's own space) or an item in a container. In SQLite they're the `structure_items` table, which stands in for the plan's `placed_items` and `stored_items` (they leave the inventory instead of being hidden in it). Removing a structure removes them.
  - **Protocol 96:** `DecorRequest` / `DecorSync` (a structure's pieces; `StructureEntry::decor_rev` says when to ask again; the client asks for those within 100 m), `DecorEdit` / `DecorReply` (place, move, pick up) and `ContainerRequest` / `ContainerSync` (open, put, take). Repeated serials get the last answer again. The server sends a changed structure's decor to everyone within 100 m at once, and bumps everyone's StructureSync at most once a second.
  - **Rules:** only its owner and admins decorate or use its storage, standing inside it, not while it's going up or condemned. A piece goes inside a room, within 12 m, under the decor limit. Containers are used from within 4 m. Storage doesn't go in storage, nor quest items, the rescue beacon or anything equipped. A container with something in it isn't picked up. A placed station is a workbench (`station_makes`) for whoever it isn't locked to, within 3 m (`placed_stations`, beside the world's in crafting's `at_station`). Redeeding waits until the decor is picked up and the storage emptied. Every other pack-up (inactivity, condemned, `/unplace`) gives the owner every piece and stored item back first, one at a time, so a failure leaves the rest standing and nothing is given twice. Decor has no collision.
  - **Sources:** an admin's `/decor <item>` (like `/deed`). Town quartermasters sell it through `[offer]`s (`city_quartermasters.ini`): household basics at Mos Eisley, Keren and Kor Vella, stations at Mos Eisley, Theed and Coronet, and each town's style elsewhere (Tatooine's at Bestine and Mos Espa, elegant at Theed, modern at Coronet, and others). The catalog dictionary now carries every item's offers, so the natives' bodysuits show at their quartermasters too. The Legacy finale Genocide: The Queen gives both eggs. Architects make all of it but Kashyyyk's rewards and the eggs (H6). Drops (junk dealers, named elites) and Kashyyyk's rewards have no source yet.
  - **Client:** the inventory has a Decor tab with Place. `rendering/decor_view.gd` draws each piece from its export, lit by its room's lights (`SwgCity._light_furniture`, with the building `structures_view` drew). `ui/decorate_mode.gd` holds a see-through ghost on the floor where the crosshair meets it: the wheel lifts it, R/T/Y turn it (Shift: back), G snaps (0.25 m, 15 degrees), F drops it to the floor, and a click puts it there. With nothing held, the piece under the crosshair is marked: a click moves it and X picks it up. Escape lets go, then leaves. The terminal's Decorate button starts it with nothing held. Interact at a container opens `ui/container_screen.gd` (bank-like; it asks again every 2 s and closes 6 m off). Placed stations join `at_workbench`.
  - **Tests:** `decor_test` (rooms from an export, limits and capacities by grade, the store in memory and SQLite, the wire, and a session through a server: furnished, seen by a second player, moved onto a loft, the limit, a chest's rules, the station for its owner but not for one locked out, saved and brought back, packed up with everything returned). `game/tests/structures_decor_test.gd` puts a house up by Mos Eisley, walks in, places a chest and a station through decorate mode, uses the chest with the interact key, crafts at the station (the server asks for a licence, not a station), picks the station up and packs the house up.
  - **Left for later:** a datapad list of a house's decor. (A private station's grade bonus came with H6.)
- **H4 done: resource spawns.**
  - **Classes:** `tools/assets/make_resource_classes.py` writes `game/crafting/resource_classes.ini` (tracked) from Galaxies' `resource_tree.iff`: the 365 leaf classes Galaxies spawned (not recycled, not space, not the "unknown" placeholders). That's 96 minerals, 20 chemicals, 21 gases, 10 waters, 180 flora and 38 energy. Energy is the Mineral branch's 8 radioactives, plus each planet's wind, solar and geothermal (`Generator = true`). Creature resources stay with the corpses. Attributes map as Part 3 says; a class without one rolls ours in the middle third.
  - **Spawner** (`resources.h`, `resource_spawns.cpp`): `resource_spawns(classes, rules, seed, planet, now)` is deterministic. Each planet has slots per category (`resources.ini [spawns]`: minerals 4, chemicals 3, gas 3, water 1, flora 3, energy 3). Each slot runs one spawn after another, 6 to 14 days each. A slot's chain starts at a hashed offset before the epoch (2026-12-02), so the 17 change one at a time: over 60 days, never more than 3 days pass without a change. A spawn takes a class from those of its category that spawn anywhere or on that planet; the slots sharing a pool split it (every n-th class), so a planet never has two spawns of one class at once, and a slot with no class of its own stays empty. Energy's first slot is always a radioactive one (a Surveyor's); its others are generators'. Its stats are its class's: each class rolls its one set once, from its Id, inside the ranges in `resource_classes.ini` (the same in every galaxy and every load). It has 3 to 6 peaks anywhere within 7.5 km of the planet's middle, each 300 to 900 m across, over the old wave noise. Its name is its class's, and its id is `res_` + 12 hex digits. What it yields (extraction, harvesters, generators) is its class's material, whose id is the class's (`ResourceDef::material()`; `CraftingBook::find_resource` finds it). Stacks kept under a spawn's id before this went under its class's when the database was next opened (`SqliteCharacterStore::stack_materials_by_class`: vaults, hoppers, recipe presets).
  - **Registry:** `ResourceRegistry::shared()` is one per process and safe from any thread. Every planet's server puts its spawns there, and so does the client from what it's told. `CraftingBook::find_resource` looks at the static ones, then there. The store keeps every spawn there's been (`list_resource_spawns` / `add_resource_spawn`; SQLite table `resource_spawns`, insert-or-ignore), and a planet's server loads them all at its first update. The galaxy's seed is the store's extra `resource_seed`, made at the first start.
  - **Server** (`server_resources.cpp`): with resource classes and a planet, its resources are its spawns, worked out again when the soonest ends (`update_resource_spawns`). A server without them (a match, a test) uses the static ground ones as before. Manual extraction, the Surveyor's Core Sample and Rare Finds (now the finest of the planet's) and survey missions' richest peak all use them. Hand extraction skips generators' energy ("generators harvest it").
  - **Legacy:** the 10 static ground resources are `Legacy = true`. Nobody extracts them where there are spawns, but they're still found, so vault stacks and presets of them still craft. The corpses' and wrecks' 6 are unchanged.
  - **Protocol 97:** `ResourceRequest` / `ResourceReply`. Every 10 s the client asks for the planet's spawns if its revision is stale, and sooner (1.5 s) for ids its vault or presets name that it doesn't know (32 at most; an unknown one is asked again after 30 s). The server answers each client at most twice a second. A new connection (another planet) starts from revision 0. The scanner's modes go to 6 (`scanner_modes`).
  - **Client:** `SwbfoClient.get_planet_resources`, `get_known_resources`, `get_resources_version` and `scan_terrain` (the planet's spawns; the store's scan stays for the static ones). The Multi-Scanner has an Energy mode (Galaxies' solar survey tool in hand). Its HUD lists the mode's spawns on the planet, best first, with class, stats and time left; generators' ones are marked. The workbench and Material Vault learn spawns' names and stats as the server tells of them, and the vault has an Energy filter.
  - **Tests:** `resource_spawn_test` covers the classes, the spawner (deterministic, counts, lives, staggering, ranges, planets, energy's slots, names, peaks), the registry, the store in memory and SQLite, and the wire. It also runs a planet through a server: spawns told to a client, a mineral extracted and radioactive energy by hand, 30 days on new spawns with the old one still known, and legacy ore and an ended spawn auto-filling and previewing a pistol. `stage7_crafting_test.gd` checks the resource extracted in the desert is a spawn the client knows, with its class, and that the workbench lists it.
  - **Left for later:** harvesters and generators (H5) are what spawns are for. Energy has no recipes yet. Each planet's spawns don't avoid water or towns: you can't extract in towns anyway.
- **H5 done: installations.** It ships with H6 (the user's call, 2026-12-07): until Architects make every deed, players can get only what the quartermasters sell.
  - **Maths** (`structures.h`): `installation_rate` and `hopper_capacity` by grade (Flawed x0.85, Fine x1.15, Exceptional and Legendary x1.3). `run_installations` works one owner's installations on one planet out lazily, an hour at a time from each one's `harvested_at`, split where a spawn ends. In each step a standing, running installation works if its spawn is live and its maintenance pays for that time (from its pool and `accrued_at`, so it's run before upkeep draws).
    - A generator puts Rate x concentration power into its hopper, as units of its energy spawn.
    - A harvester draws its type's Power an hour: from its own deposited power first, then from the grid, which is every generator hopper's energy. When the grid falls short, the harvesters share it out evenly.
    - The harvester then makes Rate x concentration x its powered share. Nothing goes past a hopper's capacity, and no power is drawn for what wouldn't fit.
    - `installation_status` says why one is idle: building, condemned, stopped, no spawn chosen, spawn ended, hopper full, out of maintenance, no power or low power.
  - **Generators** take any energy spawn on their planet (the radioactive one too). `Takes = radioactive|solar|wind|geothermal` in `structures.ini` would limit one to a kind, but none does: a planet has only 3 energy spawns.
  - **Store:** an installation's state (spawn, running, power, `harvested_at`, hopper) is the SQLite table `structure_installations`. It's kept apart from `structures`, so live databases need no migration. The Hopper list is `structure_permissions`' list `hopper`.
  - **Server** (`server_installations.cpp`):
    - When it runs: `run_installations_now` is called on any terminal request, on the datapad's list, at the hourly sweep (which saves them all), and before a pack-up.
    - Terminals on any planet: `GameServer::galaxy_servers`, set by `Galaxy`, reaches every planet's server in the process. A terminal or datapad request for a structure on another planet acts on that planet's live copy. Transfer, home and redeed are done only at the structure itself.
    - New actions (`StructureRequest` 15 to 21):
      - **collect** (whole units into the Material Vault; the owner, admins or the Hopper list; within 12 m of it, or at a Harvester Network terminal);
      - **deposit power** (energy from your vault into a harvester, up to 100,000);
      - **retarget** (one of the spawns it can take here; the hopper keeps what it has);
      - **start** and **stop**;
      - **Hopper list** add and remove.
    - Redeeding waits until the hopper is empty. Any other pack-up puts the hopper into its owner's vault, wherever they are.
    - No experience from any of it.
  - **Harvester Network terminals:** every town's artisan mission terminal, and a placeable Harvester Network Terminal (`placeables.ini`, `Terminal = network`, Galaxies' artisan terminal model) in a house you may enter.
  - **Protocol 100:**
    - `StructureDetail` gains the installation's spawn, status, running, concentration, rate, power, draw, powered share, hopper and capacity, spawn end, Hopper list, its owner's grid (made and drawn an hour), `can_collect`, and on a single structure's answer the spawns it could take with their concentration.
    - `StructureReply` gains `at_network` and the resources its details name. The client adds those to its registry, so another planet's spawns have names.
    - The datapad's list (`mine`) now covers every planet's structures you own, admin or collect from, worked out to now.
  - **Sources (limited until H6):** Mos Eisley's, Theed's and Coronet's quartermasters sell each personal harvester (5,000 credits) and the solar generator (6,000) at Neutral, and the network terminal (8,000) at Friendly. Medium and heavy harvesters and the other generators wait for Architects (H6). Admins' `/deed` gives any of them.
  - **Client:**
    - `ui/installation_panel.gd` draws an installation's Harvest page (status, start and stop, spawn and its time left, grid, the spawns it can take with Harvest buttons) and its Hopper page (fill, Collect and Collect all, power and Deposit buttons from the vault's energy).
    - The structure terminal's right side has Harvest, Hopper, Collectors and Admins tabs for an installation.
    - The datapad has a **Structures** tab: every structure, with condition, upkeep hours, hopper fill and status, Pay buttons, and the same panel. It opens on that tab when P is pressed at an artisan terminal, whose prompt says so.
  - **Tests:** `installation_test` covers:
    - the maths: grades, own power running out, a full hopper, a spawn ending mid-hour, maintenance running out, a grid with surplus, a shortfall shared out, one placed later;
    - the store in memory and SQLite, and the wire;
    - a two-planet session: a harvester and a generator put up from deeds, pointed at spawns and started, paid for and powered from the vault, ten hours by the clock; collected by it (refused 26 m off); Naboo's harvester listed and collected only at an artisan terminal; the Hopper list; redeeding refused with a full hopper; the sweep's save; the generator's hopper packed up into her vault.
  - **Warnings at login** (no mail): a harvester or generator its owner left running that has stopped, its hopper full, its spawn ended or without power (`installation_warning`). Stopped by hand, it says nothing. (Medium and heavy deeds and graded deeds came with H6, factories with H7.)
- **H6 done: the Architect.** It ships with H5.
  - **Schematics** (`schematics.ini`, Architect: deeds and furniture): `[family]`s with `Kind = deed` and `Kind = decor` make 355 schematics: 50 deeds (every one but the 4 factories', which wait for H7 and what factories do) and 305 pieces of furniture (every one but Kashyyyk's 24 rewards and the 2 Legacy eggs), beside the 3 field kits. Each is called `sch_<item>`.
    - **Housing:** small houses (level 10; 60 mineral, 30 chemical, 20 flora), merchant tents (20), medium houses (35; x1.5), large houses (55; x2.5) and guild halls (75; x4 and 10 salvage).
    - **Installations:** personal harvesters (5; 20 mineral, 10 chemical, 6 gas), medium (30) and heavy (60) harvesters, solar and wind generators (25), photo-bio and fusion generators (50).
    - **Furniture:** the plain set (level 1), household furniture and rustic (cheap) furniture (1), plants and pillows (5), storage (5), the town styles (15), curios (20), modern, technical and elegant (30), the network terminal (30), private crafting stations (40), and imperial, Jedi and starship furniture (50). The rest of a level 1 to 100 climb is experience: a small house is 3,200 base, a guild hall 12,000, a piece of furniture 320 to 2,400.
    - **The basics** (no blueprint): the generic small houses, the personal harvesters and the plain set with its chest (the one container). `BlueprintMatch` puts the rest of a family behind blueprints.
  - **Blueprints** (`city_quartermasters.ini`, Architect blueprints): 55 more `[blueprint]`s teach every other Architect schematic.
    - Each style's houses at its planet's towns: generic medium at Mos Eisley and large at Coronet, Tatooine's at Bestine and Mos Espa, Naboo's at Theed and Moenia, Corellia's at Coronet and Tyrena. Merchant tents are at Mos Entha. Guild halls are at Dearic and the three capitals, Revered.
    - Each medium and heavy harvester at a hub that suits what it harvests: mineral at Dantooine's mining outpost and Yavin 4's, chemical at Narmle and the Dathomir science outpost, and so on. The generators are at Mos Taike, Wayfar, Yavin 4's labor outpost and Restuss.
    - Stations and the network terminal at the three capitals. Each town's furniture where its quartermaster sells it, and curios at Dathomir's trade outpost.
    - Deeds' blueprints cost 15,000 to 80,000 credits (3,000 to 16,000 until 2026-12-28, when every city blueprint went up five times: [CRAFTING.md](CRAFTING.md), City quartermasters).
    - The quartermasters' deed and decor offers stay, so every deed is craftable (the factories' since H7), and the personal harvesters, the solar generator and all furniture are buyable too.
  - **Grades into stats:**
    - `item_takes_grade` covers deeds, and decor with a job (`is_graded_decor`: a container or a station). Those are `crafted_grade_only`: dropped or sold, Standard.
    - The deed's grade was already the structure's (maintenance, decor limit, rate and hopper since H2 to H5), as a container's was its capacity.
    - New: a private station's grade adds to the grade odds of what's crafted at it (`station_grade_bonus`: Flawed -0.05, Fine +0.05, Exceptional +0.1). `at_station` takes the best that fits among the world's (Standard) and the placed ones (`placed_stations` gives their grades).
  - **Perk rework** (proposal approved 2026-12-06; `professions.ini`, [Perks](PERKS.md#architect)):
    - The perk ids stay, so characters keep their picks: Wide Perimeter is Efficient Design (`upkeep` 0.15), Long Encampment is Deep Bore (`extraction` 0.15), Fortified Camp is Master Planner (`planner` 0.5).
    - The old kit perks are the kits' own numbers now (`swg_catalog.ini`): x1.5 reach and time, and a field camp's 15% cover. `structure_of` no longer reads old kits' marks.
    - Production Line never doubles a deed.
  - **The maker's marks:**
    - A crafted deed's json carries `maker` (the crafter's name) and, from their perks, `upkeep` 0.85, `extraction` 1.15 (a harvester or generator) and `decor` 1.5 (a structure with a decor limit).
    - Placed, the structure keeps that json (`PlacedStructure::marks`; SQLite table `structure_marks`, written only when there are any, so no migration). A redeed puts it back on the deed.
    - `structure_mark` reads a factor. `structure_maintenance`, `installation_rate` and `decor_limit` have overloads for a placed structure that multiply it in, and every server use of them goes through those.
  - **Artisan orders:** the Architect's basics join the terminals' crafting orders and supply runs, as every profession's basics do. A deed's order is for one, paid a tenth a unit of what goes into it (a small house's about 11 times a kit's).
  - **Tests:**
    - `architect_test` covers the marks' maths (with grades), the station bonus, what takes a grade, and the marks in the store in memory and SQLite.
    - Its session has an Architect with Efficient Design, Deep Bore and Master Planner make a harvester's and a house's deeds (marked as each should be, and refused a medium harvester without its blueprint). She puts the harvester up (its marks and maintenance) and redeeds it (the marks back). A Production Line Architect's 10 deeds are 10, and a deed's order asks for one.
    - `crafting_test` checks every deed but the factories' and every piece of furniture but the rewards and eggs is an Architect's, the basics are exactly the agreed set, and every other one is a blueprint taught somewhere. `specialist_test` covers the kits' new numbers.
  - **Left for later:**
    - Civic deeds (H8). (Factory deeds and Master Planner's faster factories came with H7.)
    - Showing a deed's maker and marks in its tooltip and on the structure terminal (needs a protocol field).
    - Supply runs' pay for deeds; the numbers, with `swbfo_balance` (H10).
- **H7 done: factories.**
  - **Maths** (`structures.h`): a factory's run (`FactoryRun`) is one of its owner's Recipe Presets, worked out at loading.
    - **Speed:** a craft every 10 minutes at Standard (`factory_crafts_per_hour` 6). Grade changes it as it does a harvester's rate (Flawed x0.85 to Exceptional x1.3), and its maker's Master Planner by x1.25 (the deed's `"factory"` mark).
    - **Output hopper:** holds the type's `Hopper` items (50 at Standard, by grade the same way), each stack counting as one.
    - **Lazy work:** `run_factory` works it out an hour at a time from `harvested_at`, as `run_installations` does. It runs while it stands, is running and its maintenance pays. Each craft takes its materials from the input hopper and puts its items into the output hopper. No power.
    - **Grades:** each is rolled from the run's odds with `factory_roll` (a hash of the structure, the craft and which roll), so a run comes out the same however often it's worked out.
    - **Waiting and stopping:** when materials run short or the output hopper is full, it banks a craft's time at most and waits. It stops (`running` false, "Run done") when its count is made.
    - `factory_status` says why one is idle.
  - **Loading** (`server_factories.cpp`):
    - **Rules:** owner only, by the factory (12 m) or at a Harvester Network terminal. Only one of the owner's Recipe Presets that the factory's station makes (`station_makes`: a weapon factory takes a Weaponsmith's, a Droid Engineer's or a Shipwright's), with the profession's licence, level and blueprint.
    - **Snapshot:** `plan_craft` works out the craft as a hand craft does, at the preset's Mk and focus, with the owner's crafting perks then: materials, extra copies, a Chef's portions, Production Line's chance, a Couturier's or Signature Dish's marks on Exceptional items. The factory's grade counts as a private station's (`station_grade_bonus`).
    - **Mk:** a Recipe Preset keeps the Mk chosen at the workbench when it was saved (`RecipePreset::mark`; `preset_top_mark` 255, the highest the crafter may make, for presets from before). A mark the owner may no longer make is refused at loading.
    - **Modules:** a preset keeps its modules by kind. Loading takes as many as the schematic has slots; a module that doesn't fit what it makes is refused ("X doesn't fit Y."). The odds count them as a hand craft's do, and the items carry them (`"mods"`).
    - **Materials and modules:** loading takes materials from the vault, and modules from the owner's inventory (none in a loadout), for up to the count asked (at most 1,000). Each craft uses one set of modules from the factory's stock (`FactoryRun::module_stock`, by kind, grade and marks). With none left it waits, "Out of modules". Anything it held before goes back first: materials to the vault, modules to the inventory.
    - **Refactor:** `handle_craft_request` now uses the same `plan_craft`, `craft_odds` and `craft_json`, with no change to hand crafts.
  - **New actions** (`StructureRequest` 22 to 24):
    - **Load** (the owner: `text` a preset, `amount` the count).
    - **Fill** (the owner and admins: materials for the rest of the run from your own vault).
    - **Unload** (the owner: the run cleared, the input hopper back to the vault, its modules to the inventory).
    - **Collect** takes the output hopper's items into your inventory (all of one item, every grade, or everything). The owner, admins and the Hopper list may collect, at a network terminal or by it.
    - **Start** and **stop**, as an installation's.
  - **Redeed and pack-up:** redeeding waits until the output is collected and the input unloaded. Any other pack-up puts the input into the owner's vault, and the output and modules into their inventory, wherever they are (into the store if they're offline).
  - **Store:** the SQLite table `structure_factories` (run, with its modules and their stock, and output as text: `factory_run_text`, `factory_output_text`), written only when there's any. `recipe_presets` gains a `mark` column (added to older databases, 255 for their presets).
  - **Factory deeds:** the Architect's `deed_factory_*` family (Installations, level 45; 60 mineral, 30 chemical, 10 gas, 8 salvage; 4,800 base experience) is behind blueprints at Honored for 50,000 credits each (10,000 until 2026-12-28):
    - the weapon factory at Bestine;
    - the clothing factory at Keren;
    - the food factory at Dantooine's agro outpost;
    - the structure factory at Kor Vella.

    Master Planner marks a factory's deed `"factory"` 1.25.
  - **Protocol 103:** `StructureDetail` gains a factory's preset, schematic, item, mark, count, made, the crafts its input holds, progress, grade odds, a craft's materials and modules (at most 4 kinds: how many a craft takes and how many it holds), its output (at most 16 rows) and the output's capacity. `CraftingSync`'s presets carry their Mk. `rate` is its crafts an hour and `hopper` its input. `StructureReply::resources` names the materials.
  - **Client:**
    - `installation_panel.gd` paints a factory's two pages.
      - **Run:** status, start and stop, what it makes and how far along, its odds, a craft's materials, its input with Fill and Unload, and the owner's presets for its station (with their Mk and modules) with x10 and x50 Load buttons.
      - **Output:** each stack with Collect, and Collect all.
    - The structure terminal's and datapad's tabs are called Run and Output for a factory. The datapad's list shows "made" and "output".
    - Item and schematic names come from hub_ui (`InstallationPanel.set_books`).
    - The workbench saves a preset with its Mk and its modules' kinds; loading one sets both back, with modules of those kinds from the inventory.
  - **Tests:**
    - `factory_test` covers:
      - the maths: rate by grade and mark, capacity, a half hour's crafts, materials running out and filling again, the count done, the same rolls an hour or a minute at a time, the grades by the odds, a full output hopper, maintenance running out, stopped, a perk's extra copies;
      - modules: crafts limited by the stock, "Out of modules", what's left;
      - the text, the store in memory and SQLite (presets keep their Mk, again after reopening), and the wire;
      - a session:
        - A Weaponsmith puts up a weapon factory from its deed and pays for it.
        - Refusals: starting it with nothing loaded, her Chef's preset, and Pell loading it.
        - She loads 20 pistols at Mk V, and four hours by the clock make them.
        - A Mk III preset with a module: loading 5 takes her 3 modules (3 crafts supplied), unloading gives them back, and 2 made are Mk III with the module in them.
        - Redeeding is refused while there's output. Pell on its Hopper list collects them all, and they're graded.
        - She unloads and redeeds it. Packed up by an admin, its output goes to her.
      - every factory deed being an Architect's blueprint at level 45.
    - `crafting_test` now checks that every deed is an Architect's.
    - `factories_live_test.gd`, in a live Mos Eisley session:
      - a weapon factory put up and listed with nothing loaded;
      - its Run page lists only her weapon preset;
      - starting it, and loading without the licence, are refused with reasons;
      - its Output page draws.
  - **Warnings at login:** a run that's done while its goods wait (how many), or one held up: its output hopper full, or out of materials or modules (`installation_warning`).
  - **Its goods to a vendor** (after H9): see H9's "Stocked from factories".
  - **Left for later:**
    - The numbers, with `swbfo_balance` (H10).
- **H8 plan (2026-12-07).** Cities are built in steps, each playable and tested:
  - **H8a: founding, citizens and ranks, and the Politician.**
    - The Merchant trainers taught the Politician at first (`Profession = merchant,politician`); since 2026-12-09 it has its own trainers (`Profession = politician`), a Councilor beside each of the 20 Traders. Pool noncombat, its licence at 1.
    - Its specialization perks are learnable from the start but marked `Needs = city_specializations` until H8f.
    - Rank numbers live in `game/structures/cities.ini`.
    - City hall deeds are an Architect's (level 45, as the factory deeds).
  - **H8b: civic structures.** The rest of the civic deeds (an Architect's), placed by the mayor within the limits and allowed by rank, each doing its job (Part 6, Civic structures). Demotion's week of warning, then the pack-up.
  - **H8c: treasury and taxes.** Deposits, the four taxes, civic maintenance from the treasury, registration.
  - **H8d: elections, the mayor and the militia.** Including the militia's bans from the city's services.
  - **H8e: zoning.** Only citizens and a permit list may place structures inside the limits.
  - **H8f: specializations.** The Politician's perks take effect.
  - **H8g: the map.** Cities on the planetary map, and "Entering <city>" at their limits.
- **H8a done: founding, citizens and ranks, and the Politician.**
  - **Rules** (`cities.h`, `game/structures/cities.ini`):
    - Galaxies' five ranks (10/20/35/55/85 citizens; 150/200/300/400/450 m). `CitizenScale` 0.3 makes them 3, 6, 11, 17 and 26.
    - A new city has 24 hours to gain its first rank's citizens (48 for a Campaigner's). A hall stands at least 1 km past an NPC town's edge.
    - `next_city_rank` moves a rank one step a week toward what its citizens support, never below Outpost. `in_city` tells whether a point is within its limits.
    - Names (`city_name_problem`): 3 to 24 letters, spaces, apostrophes and hyphens, unique on the planet (case and spaces aside) and no town's.
  - **Founding** (`server_cities.cpp`): a city hall deed is placed under the usual rules, plus:
    - The Politician licence.
    - Not already a mayor (any planet).
    - At least `TownDistance` past every town.
    - Two of the largest radius (900 m) from any other city, so their limits never meet.
    - The hall founds the city: `City` (store table `cities`), named "<mayor>'s City" until the mayor names it.
    - The hall takes no lots. Its upkeep is its own pool, as a house's (from H8c, the treasury's).
  - **Citizens** (`city_citizens`, worked out when asked): owners of houses and guild halls in the limits (not condemned) who declared one their residence. Where two cities' limits would meet, the nearest hall's.
  - **The city's life:**
    - **Founding:** declaring residence in a city checks it at once. When its first citizens come, the city stands, as an Outpost.
    - **Missed deadline:** the hourly sweep packs the hall up (its deed back to the mayor) and the city with it.
    - **Weekly update:** from when it stood, a rank up or down (weeks missed while the server was down count one each).
    - **Ending:** a hall packed up or redeeded ends its city.
  - **Mayor's experience** (Politician):
    - 800 for each citizen moving in, in full the first time that character lives in the city and a tenth after (`first_time`, docs/XP_BALANCE.md);
    - 4,000 when the city stands;
    - 4,000 times the rank it grows to.
    - (x8 since 2026-12-22, when the Pace went into the numbers: no one earns more or less for it.)
    - (Doubled 2026-12-20, bug report 150, as every amount here.)
    - When the mayor is offline, it goes to the store (`earn_xp_anywhere`).
  - **The Politician** (`professions.ini`):
    - Specialist category, Pool noncombat, licence at 1. Its own trainers teach it: a Councilor beside each of the 20 Traders (Mos Eisley's Councilor Dresh gives the Getting Started quest).
    - Civic Planner (`civic_upkeep` 0.15, used from H8c) or Campaigner (`campaigner`: 48 hours).
    - The eight specializations at 25 to 85 can be learned now, marked `Needs = mechanic` until H8f.
  - **Deeds:** `make_deeds.py` writes city hall deeds (three styles). They're an Architect's `deed_civic_cityhall_*` family (level 45, 6,400 base experience).
    - Blueprints sell at Honored for 12,000: Tatooine's at Mos Eisley, Naboo's at Theed, Corellia's at Coronet.
    - `/deed` hands out city halls too.
  - **Protocol 106:**
    - `StructureRequest::city_rename` (25), the mayor's.
    - `StructureDetail` gains `city` (the city it stands in) and a city hall's `CityHall`: id, name, mayor, is_mayor, rank (0 founding) and its name, citizens, the next rank's citizens, radius, time to its deadline or next update, and citizens' names (at most 100).
  - **Client** (`structure_screen.gd`):
    - A city hall's terminal opens on its **City** page: rank, mayor, citizens (of those needed, or for the next rank), the time left or to the next update, limits and citizens. The mayor gets Name the city.
    - Visitors see the page beside the terminal.
    - Any structure in a city says "In <city>".
  - **Tests:**
    - `city_test`:
      - the rules from the file; the store (memory, SQLite, reopened); the wire.
      - A session (scale 0.15):
        - Refused: a non-Politician; a spot too near a town; a mayor's second city; a city whose limits could meet hers.
        - Mara founds one (24-hour deadline). Renaming: refused for a bad name, a town's name and a non-mayor, then done.
        - Three houses are built in the limits and their owners move in. The first earns her experience; the second founds the city.
        - Vel's Campaigner city (48 hours) gains nobody and is packed up, its deed back with Vel.
        - Weekly updates: Village, then still Village, then Outpost once a citizen redeeds.
        - Experience earned while she's offline is saved. Her hall, condemned by weeks unpaid, is repaired and redeeded, which ends the city.
    - `structures_test` (city hall deeds) and `profession_test` (32 professions) are updated.
    - `city_page_test.gd`: the mayor's founding page and its rename (action 25), a visitor's Village page, and a house "In" the city.
  - **Below an Outpost's citizens** (decided 2026-12-07): a standing city whose citizens fall below an Outpost's stays an Outpost. It isn't packed up and keeps its taxes and services.
  - **Left for later:**
    - The other civic structures, and demotion's consequences (H8b).
- **H8b done: civic structures.**
  - **Rules** (`cities.ini`):
    - `CivicLimit` 1: one of each civic building a city.
    - Gardens by rank (`[rank] Gardens`, a proposal): 2, 4, 6, 8 and 10.
    - `WarningDays` 7.
  - **Putting one up** (`civic_placement_problem`): a civic deed is placed under the usual rules, plus:
    - Its placer must be the mayor of a city on the planet that stands (its first citizens come).
    - It goes up within the city's present limits.
    - The city's rank is at least the type's `CityRank`: a Village for a bank, cantina or garage; a Township for a cloning facility or medical center; a City for a shuttleport or theater; an Outpost for small gardens (medium: Village; large: Township).
    - Not past the limit.
    - The mayor owns it; it takes no lots. Its upkeep is its own pool (from H8c, topped up from the treasury). It can't be given away.
    - The mayor earns 200 Politician experience the first time for each kind in a city (and each garden past the count before). Putting one up again earns nothing.
  - **Its city** (`civic_city`): the nearest hall within the largest limits (cities' limits never meet).
    - **Supported** (`civic_problem`): its city stands, it's the mayor's, within the limits, the rank is high enough, and it's not over the limit (the latest go first when a rank's limit drops).
  - **What each does** (`civic_service`), standing and supported, as a service point named for its city:
    - Bank: a bank terminal ("Dune Sea Haven Bank").
    - Cloning facility: a cloning terminal (bind there).
    - Medical center: a clinic (patch-ups).
    - Shuttleport: a shuttle stop on the planet's network, its Detail the city's name (the travel screen, the map's towns and the location label take it).
    - Garage: a vehicle shop, as a town's.
    - Cantina: a Sabacc table ("<city> Sabacc Table"), and a stage for gigs.
    - Theater: a stage for gigs. Entertainer terminals offer gigs at a city's cantina and theater.
    - Gardens: looked at.
    - City hall: its terminal (H8a).
    - **Where:** in a building, the middle of its largest room's floor (reaching 3 to 8 m); else (the bank kiosk, the garage, the shuttle pad) the middle of its ground, reaching most of it.
  - **Sent** (`refresh_city_services`, each second): `GameServer::vendors()` is the towns' then the cities'.
    - Welcome carries the towns' only; `StructureSync::services` carries the cities' (at most 255).
    - `GameClient::vendors()` puts them back together, so every screen that reads vendors uses them unchanged.
  - **Demotion** (`check_city_warnings`, each update):
    - Once the city no longer supports one of its buildings, its mayor is told which and why, and it stops working.
    - A week later, the next update packs up those still unsupported once the week's rank is applied, deeds back to the mayor. A rank regained in time keeps them.
    - Newly unsupported ones are warned of afresh.
    - A city's end packs up all its civic buildings. Any left without a city (its hall gone while the server was down) go at the next sweep.
  - **Deeds and blueprints:**
    - `make_deeds.py` writes every civic deed: 132 in all.
    - Architect families: a Village's buildings at level 45, a Township's at 55, a City's at 65; gardens at 20, 30 and 40.
    - Blueprints at the capitals' quartermasters: a Village's at Honored for 40,000; a Township's (60,000) and a City's (80,000) at Revered (8,000, 12,000 and 16,000 until 2026-12-28).
    - Small gardens anyone makes. Each style's medium and large gardens are one blueprint set (Friendly, 15,000; 3,000 until 2026-12-28) at its planet's town.
    - `/deed` hands out any of them.
  - **Protocol** (still 106: H8a isn't released):
    - `StructureSync::services`.
    - `StructureDetail::civic_note`: what a civic building does, or "Not working: <why>." and when it's packed up.
    - `CityHall::civic` (each building and its problem) and `warning_in`.
  - **Client** (`structure_screen.gd`):
    - A civic building's terminal says what it does, or in red why not.
    - The City page lists the civic buildings and those no longer supported, with the time left. It tells a mayor with none how to put them up.
  - **Store:** `cities.warned_at`, added where it isn't yet.
  - **Tests:**
    - `city_test`: the rules, the store's `warned_at`, the wire (services, notes, civic lists).
    - `test_civic`, a session:
      - Refused: before her city stands; a non-mayor; a third garden at an Outpost; a bank before a Village, past the limits, or a second; a shuttleport before a City.
      - Her bank and cantina go up and their services reach her client. The Sabacc table stands in the cantina's room, and Ann banks credits at the city's bank. Giving one away is refused.
      - A rank lost warns and stops them; Cy back in time keeps them; lost again, a week later they're packed up, deeds back.
      - The hall redeeded packs up the gardens.
    - `crafting_test`: small gardens are basic.
    - `structures_test`: every civic type has a deed and a job.
    - `city_page_test.gd`: the Village page's civic list and warning, and a cantina that isn't working.
  - **Left for later:**
    - A garage's vehicle terminal, calling and swapping speeders (waits for vehicles to wear).
    - (Mission terminals at a Village came as decor, 2026-12-27, as War Terminals did, 2026-12-25: Civic structures. Each offers its kind's nearest town terminal's work, so the client's list of town terminals stays as it is.)
    - Where each building's service point stands, to check in play (`civic_spot`).
- **H8c done: treasury and taxes.**
  - **Rules** (`cities.ini`, all proposals to tune with `swbfo_balance`):
    - Each rank's own upkeep, credits a week from the treasury (`[rank] Upkeep`): 500, 1,000, 2,000, 3,000 and 5,000.
    - `RegisteredUpkeep` 1,000 a week more for a registered city.
    - The most each tax may be: `MaxIncomeTax` 2,000 credits a week from each citizen, `MaxPropertyTax` 50%, `MaxSalesTax` 20%, `MaxTravelFee` 500 credits.
  - **The treasury** (`City::treasury`, at most 100 million):
    - Anyone deposits at the hall (`city_deposit`). Nothing comes out but upkeep: no withdrawals.
    - It's saved whenever it changes.
  - **Upkeep from the treasury** (`maintenance_rate`, `accrue`):
    - A civic building's rate is its type's less the mayor's Civic Planner (`civic_upkeep` 0.15). The perk is read from the mayor's client, or from the saved `perks:politician` when they're away.
    - The hall's rate adds the city's own weekly upkeep (and registration's) once the city stands.
    - Each sweep tops a civic building's pool up from the treasury for what's due, then pays its repairs from it.
    - Short of credits, it decays as a player's building does, and a later deposit repairs it.
    - The mayor earns a Politician experience point for every 5 credits the treasury spends, away or not.
  - **Taxes**, the mayor's to set at the hall (`city_tax`), within the limits:
    - **Income:** at each weekly update, from each citizen, as much as they carry up to the tax. Citizens away pay from their saved credits. Weeks the server missed are charged once.
    - **Property:** a percent on top of the upkeep of every structure in the limits but civic ones, the extra paid into the treasury as it's drawn. A change first settles what's owed at the old rate.
    - **Sales:** a percent on top of what's bought for credits at a vendor while standing in the city (rounded up).
    - **Travel:** credits on top of a ticket from the city's shuttleport.
  - **Registration** (`city_register`): the mayor's toggle once the city stands. It adds upkeep; its showing on the planetary map comes with H8g.
  - **Protocol 107:**
    - `StructureRequest` `city_deposit` (26, anyone: amount), `city_tax` (27, the mayor: the tax's name and amount), `city_register` (28, the mayor: 1 or 0).
    - `CityHall` gains the treasury, the four taxes, `registered` and `weekly_upkeep` (the hall's and its civic buildings' rates for a week).
  - **Store:** the `cities` columns `treasury`, `income_tax`, `property_tax`, `sales_tax`, `travel_fee` and `registered`, added where they aren't yet.
  - **Client** (`structure_screen.gd`): a city hall's **Treasury** page, beside City, for anyone:
    - The balance, the weekly upkeep and how many weeks the balance covers, the taxes, and registration.
    - Deposit buttons (1,000, 10,000, 100,000).
    - For the mayor, Set beside each tax (a number typed) and Register or Unregister.
  - **Tests:**
    - `city_test`: the rules (upkeep, limits), the store's new columns, the wire.
    - `test_treasury`, a session:
      - Pell, no citizen, deposits; a deposit of nothing, his taxing and his registering are refused.
      - Mara's taxes: refused past a limit, below zero, or for no such tax; then set. The hall reports them and a weekly upkeep of 500 + 1,428 (the shuttleport's 1,680 less 15%).
      - Ann pays the sales tax at a vendor in the city, and the travel fee from its shuttleport.
      - A week: the treasury pays the hall's and the shuttleport's upkeep, gets 168 of property tax per house and 100 of income tax from Ann and Bo (Bo away); Cy, not a citizen, pays no income tax. Mara earns her experience.
      - Registered and short, the buildings decay. A deposit, and the next hour repairs them.
    - `test_civic` runs with no rank upkeep (it has no treasury).
    - `city_page_test.gd`: a visitor's Treasury page and deposit (26); the mayor's tax (27) and Register (28).
  - **Its ledger** (after H9; `CityLedgerLine`, the city's `ledger` column): what came into its treasury and went out, and from whom: deposits, each tax, its buildings' upkeep and repairs. A line a day for each kind and whose, merged as they come; the newest 60, none older than 30 days. Its mayor and militia see it from the Treasury page (Ledger), the week's totals above it.
  - **Tax notices** (after H9): when the mayor sets a tax, each citizen hears of it, and a citizen away hears at their next login, as they do of the income tax they paid while away (the store's `city_notices`, the newest 8).
  - Protocol 110 (from 109): `CityHall::ledger`, for its mayor and militia only.
- **H8d done: elections, the mayor and the militia.**
  - **Rules** (`cities.ini`): `TermDays` 21 (a proposal), `MaxCandidates` 20 (besides the mayor), `MaxMilitia` 20, `MaxBans` 50.
  - **The race** (`city_stand`, `city_vote`):
    - A city's first term begins when it stands.
    - The mayor stands always. Any citizen with the Politician licence who isn't mayor of another city may stand, or withdraw (their votes go with them).
    - Citizens vote for the mayor or a candidate, and may change their vote until the count. Names are matched case aside.
  - **The count** (`hold_city_election`, at the term's end; a term the server missed is counted once):
    - Only the votes of those who are citizens then count. Candidates who are no longer citizens, or are mayors elsewhere now, are out.
    - The most votes wins (`city_election_winner`): a tie keeps the mayor, else goes to whoever stood first. Nobody voting keeps the mayor.
    - A new mayor (`change_mayor`) takes the hall and the civic buildings, and leaves the militia if in it. Both are told.
    - The winner earns 1000 Politician experience when anyone voted for them.
    - Then a new race: candidates and votes are cleared, and the next term begins.
  - **The militia** (`city_militia_add`, `city_militia_remove`): citizens the mayor names. Each is told. A militia member who stops being a citizen has no powers.
  - **Bans** (`city_ban_add`, `city_ban_remove`): the mayor or the militia ban a character by name, never a citizen. They're told.
    - A banned character is refused the city's service points (`barred_from`): its bank, cloning, clinic, shuttleport, garage and Sabacc table. The towns' are theirs still.
  - **Protocol** (still 107: H8c isn't released):
    - `StructureRequest` `city_stand` (29), `city_vote` (30), `city_militia_add` (31), `city_militia_remove` (32), `city_ban_add` (33), `city_ban_remove` (34).
    - `CityHall` gains the ballot (the mayor first, with votes), `term_in`, the asker's `my_vote`, `is_citizen`, `standing`, `may_stand` and `is_militia`, and the militia and ban names (at most 64 each).
  - **Store:** `cities.term_ends`, added where it isn't yet, and the `city_people` table (role `candidate`, `vote`, `militia` or `ban`).
  - **Client** (`structure_screen.gd`): a city hall's tabs are City, Treasury, **Election** and **Militia**, for anyone. Its door lists (Entry, Banned, Admins) move to the left, below its owner's buttons.
    - Election: the count's time, the ballot with votes, Vote beside each name for citizens, and Stand for mayor or Withdraw.
    - Militia: the militia (the mayor adds and removes) and the latest bans (the mayor and militia ban and unban).
  - **Tests:**
    - `city_test`: the rules and the count (a tie to the first to stand, the mayor keeping a tie, nobody voting); the store's people (memory, SQLite); the wire.
    - `test_politics`, a session:
      - Founding: no voting.
      - Refused: Bo (no Politician), Pell (no citizen) and the mayor standing; Pell voting; a vote for someone not standing.
      - Ann stands; Bo, Ann and Cy vote, and Cy changes his vote.
      - The mayor names Bo to the militia (not Pell); Bo can't ban Ann (a citizen) or nobody, and bans Pell. Pell can't bank at the city's bank until unbanned.
      - At the count, Ann is mayor: the hall and bank are hers, the bank still works, she earns her experience, and the militia and bans carry on, saved. Mara, no citizen, can't stand. Nobody votes next term: Ann stays.
    - `city_page_test.gd`: the Election page and a vote (30); the Militia page, adding (31), unbanning (34) and banning (33); the door lists from the left.
  - **Bans reach further** (after H9; `city_banning`): a banned visitor is also refused at its players' vendors (but their own), its houses lock to them (but their own and those that make them an admin; a ban beats an Entry list or a public house), and they can't build within its limits, zoned or not.
  - **Left for later:**
    - Making a banned visitor attackable within the limits (`city_warned`): waits for open-world PvP rules.
- **H8e done: zoning.**
  - **Rules** (`cities.ini`): `MaxPermits` 50, the most on a city's permit list.
  - **Zoning** (`city_zoning`): the mayor zones the city or lifts it. Zoned, only its mayor, its citizens and those on its permit list put up structures within its limits (`zoning_problem`, after `check_placement`, for every structure but civic buildings, which are the mayor's already). The ghost shows the reason too ("<city> is zoned: ...").
    - What stands already stays. A permit only matters when a structure is put up.
  - **Permits** (`city_permit_add`, `city_permit_remove`): the mayor or the militia give a character a permit by name (exactly, as bans), never a citizen (they need none). They're told when it's given or withdrawn. A permit lasts until it's withdrawn.
  - **Protocol** (still 107: H8c isn't released): `StructureRequest` `city_zoning` (35), `city_permit_add` (36), `city_permit_remove` (37). `CityHall` gains `zoned`, the asker's `may_build`, and the permit names (at most 64).
  - **Store:** `cities.zoned`, added where it isn't yet; permits in `city_people` (role `permit`).
  - **Client** (`structure_screen.gd`): a fifth city hall tab, **Zoning**: whether it's zoned (the mayor's Zone it / Unzone it), whether the asker may build there, and the latest permits (the mayor and militia give and withdraw them).
  - **Tests:**
    - `city_test`: the store's zoning and permits; the wire.
    - The end of `test_politics`: Bo (no mayor) can't zone; Ann zones. Mara and Pell (no citizens) can't build within the limits, Bo (a citizen) can. Bo (no militia) can't give a permit; Cy (militia) can't give one to a citizen or nobody, and gives Mara one: she builds. Kept. Withdrawn, then unzoned: Pell builds.
    - `city_page_test.gd`: the Zoning page, Unzone it (35), Permit (36), a permit's Remove (37).
  - **Decided here** (easy to change): permits last until withdrawn (Galaxies' zoning rights lasted a day); the militia may give them as well as the mayor; a structure counts as within the limits where it's centred.
- **H8f done: specializations.**
  - **Rules** (`cities.ini`): `SpecializationRank` 3 (a Township, as Galaxies), `SpecializationDays` 7 (a proposal: the time between the mayor's choices), and a `[specialization]` for each (Id, Name, Perk, Effect, Upkeep, Value). Each adds 1,500 credits a week to the city's upkeep (a proposal, to tune with `swbfo_balance`).
  - **Choosing** (`city_specialize`, at the hall): the mayor, for a city at its specialization rank, takes one whose Politician perk they know. One at a time; changed again only after the cooldown. Giving it up is always allowed.
  - **Holding it:** the hourly check (`check_city_specialization`) drops it when the city falls below the rank, or its mayor no longer knows the perk (unlearned, or a new mayor without it). The mayor is told.
  - **What each does** (within the limits only: `specialization_at`):
    - **Sample Rich:** a hand extraction yields 20% more (`finish_extraction`).
    - **Medical Center:** a Doctor's heals 10% more, where the Doctor stands.
    - **Entertainment District:** an Entertainer's heals, and the inspiration they give, 10% more, where they stand.
    - **Manufacturing Center:** crafting at a station within the limits takes 10% fewer materials, and so does a factory there (its run is planned where it stands).
    - **Research Center:** those crafts roll their grades 0.1 better (the perks' `grade`).
    - **Clone Lab:** dying in the wild costs 8% of carried credits, not 10%, for anyone whose clone is kept at a cloning terminal within the limits.
    - **Farming Community:** harvesters and generators within the limits extracted 10% more (and said so). Replaced by Stronghold, 2026-12-27.
    - **Improved Job Market** (built 2026-12-27, with the city mission terminals): what's taken at one of the city's mission terminals pays 15% more. A job's pay is raised as it's taken, and saved with it. A general mission (a lair or camp, the same quest for everyone) is kept with its taker in the character extra `city_missions` (its id and how much more) until it's paid, when its credits are 15% more. Whether it pays more is fixed when it's taken: a city that gives the specialization up later doesn't take it back. **Stronghold** waited for the Civil War (built 2026-12-27, with player city battles).
  - **Perks:** the other Politician specialization perks are no longer `Needs = mechanic` (Improved Job Market too, since 2026-12-27).
  - **Protocol** (still 107): `StructureRequest` `city_specialize` (38, `text` the id, "" none). `CityHall` gains the `specialization`, `specialize_in` (the cooldown left), `specialization_rank`, and the specializations (id, name, effect, upkeep, and whether the mayor knows the perk).
  - **Store:** `cities.specialization` and `specialized_at`, added where they aren't yet (a text column defaults to '').
  - **Client** (`structure_screen.gd`): a sixth city hall tab, **Specialty**: the city's specialization (the mayor's Give it up), the cooldown or rank it waits for, and every specialization with its upkeep and effect; the mayor's Choose by those whose perk they know. The City page lists the specialty.
  - **Tests:**
    - `city_test`: the rules (eight, their perks working in `professions.ini`); the store; the wire.
    - `city_quest_test` `test_mission_terminals`: a Township that took Improved Job Market; a lair mission taken at its Mission Terminal pays 15% more and clears `city_missions`; a crafting order taken at its Artisan Terminal pays 15% more than one from the same window at the town's, and is saved so.
    - In `test_politics`: none while founding; not Ann's (no mayor), not one Mara doesn't know, nor none such; the four she knows; Research Center taken, its upkeep, working within the limits and not outside; the cooldown refusing Clone Lab, giving it up, then Clone Lab a week on, kept; Ann elected (no Clone Lab perk): the city loses it.
    - `city_page_test.gd`: the Specialty page, Choose (38 with the id) and Give it up (38 with "").
  - **Not tested end to end:** each effect's one line in its system (extraction, heals, inspiration, crafting, factories, the death penalty, installations) goes through `specialization_at`, which is tested. A full test of each would need those systems' own setups in a city.
- **H8g done: the map.**
  - **On the wire:** `StructureSync` carries the planet's cities (`CityMark`: name, its hall's position, the limits' radius, rank (0 while founding), registered; at most 64). They're worked out in `refresh_city_services`, which now runs when a city is founded, renamed or registered as well. The revision moves only when a mark or a service point changes. A rename now renames the city's service points straight away, too.
  - **The planetary map** (`world_map_screen.gd`, `hub_ui.gd`):
    - Every city's limits are ringed, a registered one's brighter.
    - A registered city is named as a town is (zoomed out), and its civic buildings' service points are marked and listed. An unregistered city's aren't on the map (they work as before).
    - A city's shuttleport no longer makes it a "town" on the map; its own label names it.
    - The map's title names the city you're within ("Dune Sea Haven, Tatooine").
  - **Its edge:** each second the server tells a player who crosses a city's limits "Leaving Dune Sea Haven" or "Entering Dune Sea Haven, a Village" ("being founded" for a founding city). Nothing is said where they came in (login, a transfer).
  - **Client:** `SwbfoClient.get_cities()`.
  - **Protocol:** still 107 (unreleased): `StructureSync`'s cities.
  - **Tests:**
    - `city_test`: the wire; in `test_politics`, the mark (name, rank, limits, unregistered), and Pell walking out ("Leaving") and back ("Entering ..., an Outpost").
    - `world_map_cities_test.gd` (new): the hub's lists (no city as a town, an unregistered city's bank unmarked, a registered one's marked) and the map painted with both cities (`<prefix>_map.png`).
  - **The radar** (after H9; `Bf2Hud.city_rings`, `battle_ui.gd`): what of each city's limits is on its disc is ringed, as on the map, a registered city's brighter. (`world_map_cities_test.gd` checks the arcs.)
- **H9 done: vendors** (Part 7; the numbers are proposals, to tune with `swbfo_balance`).
  - **The item:** `decor_vendor_terminal`, a Vendor Terminal (`Terminal = vendor` in `placeables.ini`; Galaxies' `shared_vendor_terminal_standard.iff`, exported as the bazaar kiosk). Architects make it from level 20 (blueprints at Mos Eisley, Theed and Coronet, Neutral, 2,000 Cr). Those towns' quartermasters sell it for 5,000 Cr until then.
  - **Putting one out:**
    - A structure's owner, admins and its new **Vendor list** (`StructureRequest` 39 and 40, a building's Vendors tab on its terminal) put vendors in it. It counts against the decor limit.
    - A vendor is its placer's (`StructureItem::owner`). Anyone may have `vendor_count(merchant level)` out across every planet: 1, plus one at 25, 50, 75 and 100.
    - Its owner moves it and picks it up. The structure's owner and admins may pick up anyone's vendor: it, its stock and its pool go back to the vendor's owner wherever they are (credits at the next login if they aren't here). The same happens when the structure packs up.
  - **Its stock:**
    - It's kept as the structure's items inside the vendor (as a container's), each with its price, so it stays with the structure. It isn't in the bazaar's own saved listings.
    - It holds 25 items at Standard grade, by grade as a container.
    - Its owner stocks anything they carry that isn't a quest item, the rescue beacon or in a loadout, at a price (at most the bazaar's), and takes it back.
  - **Buying** happens at the vendor (`VendorRequest`/`VendorSync`, within 4 m; not for anyone on its structure's Ban list):
    - The buyer pays the price plus the city's sales tax where the vendor stands, and the tax goes to the city's treasury.
    - The price goes to the seller with no bazaar fee: straight away if they're on its planet, else at their next login ("from your vendors' sales").
    - The seller earns Merchant XP as for a bazaar sale, and the sale counts in the bazaar's price history.
  - **Maintenance:** 4 Cr an hour from the vendor's own pool (at most 100,000 Cr), which its owner pays into at the vendor. It's drawn in the structures' hourly sweep (none while the server is down, nor in the first sweep after a start). A vendor whose pool is empty is closed: its stock waits, it isn't found in the bazaar's search, and nothing is sold.
  - **Its name:** "<owner>'s Vendor", or a name its owner gives it (40 letters). The decor sent round carries it.
  - **The bazaar's search:** every planet's open vendors' stock that matches (the item, the vendor's name, the seller), among the listings with its place: "Lyra's Vendor, Dune Sea Haven, Tatooine" (its city, or its structure's name). Its button sets a waypoint there (on another planet: "Off-world"). The waypoint shows on the HUD and the map while no quest is tracked, and clears within 4 m.
  - **Client:**
    - The vendor's screen (`vendor_stall_screen.gd`, "Press E to shop at ..."): its stock at prices with the tax added, Buy; for its owner, Take back, stocking what they carry at a price, paying its pool, and naming it.
    - `SwbfoClient.vendor_request`/`take_vendor_sync`; the catalog's decor carries `terminal`; listings carry `vendor`, `place`, `position` and `other_planet`.
  - **Store:** `structure_items` gains `owner`, `price` and `pool` (added where they aren't yet); `structure_permissions` gains the `vendor` list.
  - **Protocol:** 109 (from 108): `VendorRequest`, `VendorSync`, a listing's vendor fields, `StructureDetail::vendors`.
  - **Tests:**
    - `vendor_test` (new): counts and capacity; the fields in both stores; the wire; and through a server:
      - Ann's own vendor, and no second; Lyra refused until she's on the Vendor list, then her two (level 30) and no third.
      - Stocking; closed while unpaid; paid; found by the bazaar's search with its place and position, not by another search.
      - Ann buys (her credits down, Lyra's up); renamed; maintenance drawn hourly; saved; Ann picks up Lyra's vendor (its pool back with Lyra); the house packs up (the other back with Lyra).
    - `vendor_stall_test.gd` (new): the hub finds the vendor in reach; the screen for a buyer and its owner; the bazaar row's waypoint (`<prefix>_buyer.png`, `_owner.png`, `_bazaar.png`).
  - **Not tested end to end:** the sales tax at a vendor (it's the gear vendors' `sales_tax_on`, tested in H8c).
  - **Its look** (after H9; `VendorRequest` look, 6): its owner gives it another of Galaxies' vendor terminals' looks at the vendor (Change): the small (a bank kiosk), fancy (travel), slim (mission) and bulky (shipping) terminals, items of their own (`decor_vendor_terminal_*`, made and sold nowhere) that the vendor becomes; its stock, name and pool stay. `VendorSync::look` says which.
  - **Stocked from factories** (after H9; `VendorRequest` stock_factory, 7; Factories' on the vendor): what its owner's factories have made, wherever they stand, goes into the vendor at the price typed, each piece one stocked item, as many as it holds; the rest stay in the factories' output hoppers.
  - **Left for later:** NPC vendors and Galaxies' vendor droids (skeletal models: they need the character export). (The bazaar's saved listings, one record that each planet's server saved over the others', are now one bazaar kept by the galaxy's first server: `bazaar_home`.)
- **Architect sourcing rework (2026-12-07, the user's call).** Quartermasters were flooded with generic furniture, Mos Eisley sold Candle 'Theed', and core industry was sold as finished deeds. Now:
  - **No quartermaster sells a finished deed, piece of furniture or terminal.** The decor, deed and terminal `[offer]`s are gone (the natives' bodysuits are the only `[offer]`s left). Players buy those from Architects, at their vendors or the bazaar.
  - **What's generic is learned by level, no blueprint:** the generic medium and large houses (35, 55), the merchant tents (20) and the generic guild hall (75), and every piece of furniture without a place in its name or a theme of its own, each style a few levels on: plain, household and rustic (1), plants and storage (5), curios and the generic decor (15 to 20), technical (25), modern and the better storage (30), the city set of fountains, statues and streetlamps (35), elegant (40).
  - **The core industry is learned late, no blueprint:** the vendor terminal (30), the Harvester Network terminal and the personal harvesters (50), solar and wind generators (55), medium harvesters (65), photo-bio and fusion generators (75), heavy harvesters (85).
  - **Blueprints are for what belongs somewhere:**
    - Furniture named for a place, at that place: Candles 'Theed' (and the Jedi set's 'Theed' candle) and the Naboo lamps at Theed, 'Bestine' at Bestine, 'Dearic', 'Restuss' and 'Coronet' at their towns, the Tatooine lamp, sun symbol and tapestry at Mos Eisley, the Corellia lamps and flagpole at Coronet, the Gungan head at Moenia, the Death Watch light at Endor's smuggler outpost, and Bestine's own statue and rug at Bestine. Galaxies' 'Coruscant' lamp has no town here, and its creatures' and woods' names ('Bantha', 'Tallbirch') are no place, so those are generic.
    - The Imperial and Rebel banners and control flags at the faction quartermasters (200 Faction Points, Friendly).
    - The themed sets: Tatooine's at Mos Espa, Imperial at Talus's Imperial outpost, Jedi at Dantooine's agro outpost, starship at Endor's smuggler outpost.
    - Each style's houses, guild halls, gardens, city halls and civic buildings, as before.
    - Each factory with its private crafting station, where that work is done: weapon at Bestine, clothing at Keren, food at Dantooine's agro outpost, structure at Kor Vella (Honored; 50,000 and 15,000 credits since 2026-12-28).
  - `crafting_test` checks a deed or piece of furniture is a blueprint exactly when one quartermaster teaches it, none is sold finished, the core industry is learned at 30 or later, the generic sets aren't blueprints, and a place in a piece's name puts it at that place's quartermaster. `architect_test`'s unlearned blueprint is now a Tatooine house.
- **Fewer known (2026-12-21, the owner's call: [BLUEPRINT_SOURCES.md](BLUEPRINT_SOURCES.md)).** The generic furniture an Architect knew (224 pieces) buried a beginner's list in cosmetic variants. They now know 84: the plain set, the toolchests, one of each kind of lamp, one data terminal, the metal chairs, one rug, two streetlamps, one art piece and one technical console, pieces with a name of their own, the fountains and statues, and the core industry.
  - The rest went into style sets, one blueprint per set. The elegant set is sold at Theed, the modern at Coronet, the technical at Kor Vella, the rugs at Mos Entha and the streetlamp colours at Tyrena, all at Friendly. The rustic, lamp, household, terminal and art styles only drop: 0.01% a kill, each from 10 humanoid tables.
  - Architects who could make them before keep them, up to their level (`grandfathered_schematics`).
  - The Jedi set (Dantooine's agro outpost, Revered) now only drops.
  - Decor no longer drops as often: finished pieces such as tanning hides and the Kashyyyk trophies drop at a quarter of their old odds, and gear vendors don't sell them.
  - `crafting_test` checks the plain set and the Style 1 beds and chairs stay known, and the cheap, elegant and Style 2 pieces are blueprints.
- **H11 done: villager settlements (2026-12-24, the user's idea and calls).** A Politician can play solo, without the three players a city needs (the rules allow one character an account).
  - **Declaring.** At the terminal of one of their houses (its Villager page), a Politician with three of their own standing houses within 75 m of it declares a **settlement** there. They choose what it is, for good:
    - a **faction city** of the Rebellion, the Empire, the Republic or the Separatists: its villagers are all that side's;
    - a **sanctuary**: its villagers come from any of the four sides, and it will never hold command posts.
    - The rules are a city hall's: the Politician licence, no city of theirs already, 1 km past a town, and clear of other cities. The first declaration is worth 5,000 Politician experience.
  - **What a settlement is.** A city of rank 0, *Settlement*, named "\<mayor\>'s Settlement" until its mayor renames it. Its limits are 75 m round the house it was declared at. It has no hall, treasury, taxes, election, militia, zoning or specialization. It's on the map and radar, and walking in says "Entering ..., a Settlement".
  - **Villagers.** The mayor gives any other house of theirs within its limits to a **villager**: a named bot from the roster built into the game (`game/items/bot_roster.ini`), of the city's side (any side for a sanctuary), not housed anywhere else. Which one is fixed by the house.
    - The villager stands in the middle of the house's largest room, unarmed and idle, in their roster look.
    - They still fight in their side's battles: housing a bot doesn't take it out of the pool.
    - The house's upkeep drops to **20%** and it pays no property tax.
    - Its **deed is given up**. The house can't be redeeded, moved, given away or lived in. A Game Master's pack-up gives no deed back either.
    - For the mayor's weekly wage and experience, a villager counts as **20% of a citizen**. Toward a city's rank, villagers count whole.
    - Giving a house to a villager earns a fifth of a citizen's experience, the first time for each house.
  - **Becoming an Outpost.** A city hall put up within its limits, by its mayor, makes the settlement an Outpost at once. It needs an Outpost's citizens first (villagers count), so a missed founding deadline can't take it away. The city keeps its side. A solo Politician's 10 lots hold five small houses: four villagers and their own home reach an Outpost and no further.
  - **The Galactic Senate.** Only the Senate (the game's owner, as a Game Master) evicts a villager.
    - The house's owner files an appeal at its terminal, with a reason (a line) and an argument (up to 2,000 characters). Each account may file one every 7 days, and a house has only one open appeal.
    - A Game Master reads them with `/appeals` and `/appeals <id>`, and rules with `/judge <id> just` (evicted now, free) or `/judge <id> <credits>`.
    - The owner hears the ruling at once, or at their next login. A cost is paid at the house's terminal; then the villager moves out and the house is the owner's again to live in or redeed.
    - Appeals are kept galaxy-wide (`character_extras` of character 0, `senate_appeals`; the newest 200, closed ones dropped first).
  - **Numbers** (`cities.ini`, all proposals but the user's 20%): `SettlementRadius` 75, `SettlementHouses` 3, `SettlementWage` 0.1 (of a mayor's full weekly wage; an Outpost's is 0.25), `VillagerUpkeep` 0.2, `VillagerCitizen` 0.2, `AppealDays` 7.
  - **Code:** `server_settlements.cpp` (new); `City::faction`, `is_settlement`, `SenateAppeal` (`cities.h`); `PlacedStructure::villager`, saved as `structure_permissions` list `villager`.
  - **Protocol 161:** `StructureRequest` actions 42 to 45 and `note`; `StructureSync::villagers` (`VillagerEntry`: house, name, place, facing, worn models); `CityMark::settlement`; `StructureDetail` villager, appeal and `may_*` fields; `CityHall` settlement, faction and villagers.
  - **Client:** `SwbfoClient.get_villagers()` (each villager's body from the built-in roster, what they wear from the server); `rendering/villagers_view.gd` draws the nearest 24 within 90 m. The terminal has a Villager page (declare, give, appeal, pay) and a settlement's City page.
  - **Tests:** `city_test` (`test_settlement`, `test_appeals_text`, `test_villager_store`, the wire and rules); `city_page_test.gd` (the Villager page, the appeal form, a settlement's City page: `<prefix>_villager.png`, `_appeal.png`, `_settlement.png`); `villagers_view_test.gd`.
  - **The user's plan (2026-12-24):** at Architect and Politician 40, command posts (built: [City battles](CITY_BATTLES.md) Part 7); at 60, landing pads (built: Part 8); at 70 to 100, ships floating over a city, with interiors reached by teleport (step 1 built 2026-12-28, their part in battles next: Part 8). A faction city's villagers then defend its command posts when the Civil War comes to it. **Player city battles** run at :15 and :45, between the regular city battles, once a planet has two or more faction cities of different sides. A planet with one city, or only sanctuaries, has none.
- **H12 (built 2026-12-25; the user's calls): a player city's reputation and its citizens' quests.** Each player city (a settlement too) has a standing of its own with every character, as a town does. Its citizens write quests for others at its City Quest Terminals. Standing earned there unlocks what its mayor chooses, its quartermaster's goods, and its harder quests.
  - **The user's answers** (2026-12-25): any citizen writes quests and pays their rewards; a quest pays the credits and items its author put up (held when it's posted), the city's standing, and experience from the game, capped; its steps bring items (given to the author), kill a planet's creatures, go to a place or visit a villager, and craft items; standing unlocks perks the mayor sets, a city quartermaster and quests that ask a tier.
  - **Standing.** Kept as a town's is (`city:<id>`, the same tiers, Neutral to Exalted), shown on the city's page and the character's Reputation list. Earned from its quests (a mission's amount at the doer's level, 75 + 15 a level) and, once they exist, its player city battles (as much as the faction standing, as a town's). A city that's dissolved takes its standing with it.
  - **City Quest Terminal** (`decor_city_quest_terminal`, `Terminal = city_quests`; Galaxies' mission terminal): an Architect makes it from level 25 (no blueprint). Whoever decorates a building within the city's limits puts it there; a city keeps one for each rank (a settlement 1). Every terminal of a city offers all its quests, and takes back what a quest's steps bring.
  - **Writing a quest** (at a terminal, any citizen but a villager):
    - A title (up to 48 characters) and what the author says (up to 400), passed through the name filter's offensive words; each step's line is the game's, not typed.
    - 1 to 4 steps:
      - **Bring** N of an item (up to 100) to a terminal of the city: the items go to the author (their inventory, or kept for them if away or full).
      - **Kill** N (up to 50) of a creature that lives on the planet, anywhere, or within 300 m of a place the author marks.
      - **Go to** a place the author marks (where they stand while writing, or their map waypoint: right-click the planetary map), within 10 to 100 m across.
      - **Visit** one of the city's villagers: within 6 m of where they stand in their house.
      - **Craft** N (up to 20) of an item, the doer's own work. A Bring step after it hands them in.
    - Its reward, for each time it's done: credits (0 to 100,000), and items the author puts up (up to 10, one handed out each time; the quest can be done no more times than there are items). It's done at most 1 to 20 times; the credits for every time are held when it's posted.
    - A tier of the city's standing needed to take it (Neutral, or higher for a chain of harder quests).
    - Each citizen keeps up to 3 quests posted; a city up to 5 a rank (a settlement 5). A quest stays up 14 days. Taken down by its author or a Game Master (or out of time, or its city gone), the credits and items not given yet go back to the author (credits kept for their next login if they're away), and it leaves the journal of anyone doing it, who's told.
  - **Doing one.** Taken at any of the city's terminals (not its author), as a mission (it counts toward the 25), one at a time each. Taking it holds one of its times, so it's never short of a reward; dropping it frees the time. Its steps run as a quest's.
    - Done: the author's credits and an item, the city's standing, and experience for the first 5 city quests a day (3 u at the doer's level, about a twelve-kill mission's bonus, to the professions their loadout routes it to). Each quest is done once a character. Then the author hears it was done (now or at their next login), and gets a fifth of a citizen's Politician experience (160) if they're a Politician. Done every time it pays, it comes down.
  - **Perks** (the mayor, on the city hall's Perks page; a settlement has none, having no taxes or zoning): each set to a standing (Friendly, Honored, Revered, Exalted, or none). Those at it or better pay no sales tax at its vendors (a gear vendor in its limits, or a player's), no travel fee at its shuttleport (the fare still), and build within its limits while it's zoned. What's waived is the city's own income. Its citizens hear when one is set.
  - **City quartermaster:** a vendor whose owner is the mayor of the city it stands in (a settlement's too) is its quartermaster. The mayor sets a standing on each piece (Friendly, Honored, Revered, Exalted, or anyone; at stocking, or after with its button), and only those at it or better buy it. A piece keeps its standing if the mayor changes, but it's asked only while its owner is mayor.
  - **Build order:** (1) standing, terminals, writing, taking and paying (core and terminal screens); (2) perks and tier-gated quests; (3) the quartermaster.
  - **Step 1 built** (protocol 162): `core/city_quests.h` (the quest, its checks, its journal quest `mission:city:<n>`, the store's text in extra 0 `city_quests`); `server_city_quests.cpp` (the galaxy's board on the first planet's server, as the bazaar's; the terminal's CityQuestRequest and CityQuestSync; a quest done from `apply_quests`; the minute's sweep); the quest book answers `mission:city:` ids from it (`QuestBook::bind_city_quests`); `offensive_text` in `name_rules.h`. Client: `city_quest_screen.gd` (board and writing), the hub's `at_city_quest_terminal`. Tests: `city_quest_test`, `city_quest_screen_test.gd`. Tier-gated quests are in already.
  - **Step 2 built** (protocol 163): `City::perk_sales`, `perk_travel`, `perk_build` (RepTier values, SQLite columns of those names); StructureRequest `city_perk` (46, the mayor: `text` the perk, `amount` the tier); CityHall's `perk_*` and `my_standing`; `GameServer::city_perk_met`, used by `sales_tax_on` (now given the buyer), the shuttleport's fee and `zoning_problem`. Client: the hall's Perks tab (`structure_screen.gd`). Tests: `city_test` (store, wire, the treasury session's perks), `city_page_test.gd`.
  - **Step 3 built** (protocol 164): `StructureItem::tier` (SQLite `structure_items.tier`); VendorRequest `tier` and `set_tier` (8); VendorSync `quartermaster`, `city`, `my_standing` and each Stock's `tier`; the buy refused below it (`server_vendors.cpp`). The vendor screen shows a piece's standing, greys out what the buyer can't buy, and gives the mayor a button per piece that steps through the standings. Tests: `city_quest_test` (the mayor's vendor in her settlement), `vendor_test` (store, wire), `vendor_stall_test.gd`.

| Phase | Builds | Done when |
|---|---|---|
| **H0** Assets | `structures.ini` for every template; `export-structures` (buildings, installations, construction sites, `.sfp` footprints, `.lay` flatten patches, furniture); a viewer scene to check each one | Every structure and furniture template exports and draws; footprints and patches look right over a test bake |
| **H1** World | Structure layer on `World`; terrain patches; flora mask; nav invalidation; locked doorways; an admin `/place <type>` | World tests pass; a placed house walks like a town house on server and client; trees and grass are gone from under it |
| **H2** Ownership | `StructureStore`, replication messages, deeds and placement mode with all the rules, lots, construction sites, structure terminal, permissions, residence, maintenance, condition, condemned, inactivity, redeed, admin tool | A player places, enters, locks, pays for and redeeds a house; a 90-day-old owner's house packs up |
| **H3** Decor | Decor kind and catalog, decorate mode, storage, private crafting stations, dyes on decor, Legacy decorations | A house is furnished, others see it, a chest holds items, a station crafts |
| **H4** Resources | Resource classes, spawner, registry, energy category, scanner and survey missions on spawns, legacy resources kept | Each planet has its own rotating spawns; old vault stacks still craft |
| **H5** Installations | Harvesters, generators and the grid, hoppers, Harvester Network terminal, datapad Structures tab | A harvester fills while its owner is away, stops at a spawn's end, and is collected remotely |
| **H6** Architect | Schematics for every deed and placeable, grades into structure stats, blueprints at quartermasters, artisan orders, perk rework (after sign-off) | An Architect levels 1–100 on structures; every deed is craftable or buyable |
| **H7** Factories | Factory runs from Recipe Presets | A factory turns out graded items while its owner is away |
| **H8** Cities | Founding, citizens, ranks, civic structures and their functions, treasury and taxes, zoning, elections, militia bans, specializations, map; the Politician profession | A city founds, grows a rank, collects taxes, elects a mayor, and uses a specialization |
| **H9** Vendors | Merchant vendors in structures, bazaar search | Items sell from a house's vendor found through the bazaar |
| **H10** Balance | `swbfo_balance` runs on maintenance against income, harvesters against manual extraction, deed costs against output; play-test | Numbers signed off |
| **H11** Villager settlements | A Politician's settlement from three houses (faction city or sanctuary), villagers from the bot roster in their houses, the Galactic Senate's evictions | A solo Politician declares a settlement, houses villagers, and makes it an Outpost |
| **H12** City standing and citizens' quests | A player city's standing; City Quest Terminals; quests citizens write, with held rewards; the mayor's perks by tier; a quartermaster by tier | A citizen posts a quest, another does it at the city's terminal and earns its reward and the city's standing |

Order: H0 → H1 → H2 → H3. H4 can start beside H2 (it touches crafting, not the world). H5 needs H2 and H4; H6 needs H2 and H5; H7 needs H5; H8 needs H2 and H3; H9 needs H3.

---

## Open questions

Settled 2026-12-06 (the user approved the plan's ideas): `CitizenScale` 0.3 for the alpha; harvesters may stand inside cities where zoning permits; condemned structures pack up after 30 days.

1. **Guilds**: guild halls wait for a player guild system. Should one be planned next to cities?

## Docs to change when this is built

- [Roadmap](ROADMAP.md) Stage 14: link here; harvesters aren't attacked; the Politician isn't deferred.
- [Professions](PROFESSIONS.md): Architect, Politician, Harvester Network wording.
- [Perks](PERKS.md): the Architect and Politician tables.
- [Crafting](CRAFTING.md): deeds, decor, placeables, resource spawns.
- [Design](DESIGN.md), Housing and cities: decor is the second look-only exception (with bodysuits, [Armor](ARMOR.md)).
- [Architecture](ARCHITECTURE.md): the structure layer, terrain patches, `StructureStore`.

Sources beyond the game files: the SWG Scrapbook archive's city ranks and radii (via [swgemu.com's archive](https://www.swgemu.com/archive/scrapbookv51/data/20070127193158/index.html)) and the civic structures by rank ([SWG Wiki, Player city](https://swg.fandom.com/wiki/Player_city)).
