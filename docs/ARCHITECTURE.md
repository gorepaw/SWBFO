# Architecture

## Goals and constraints

- **End goal:** a real persistent shared world (MMO-style).
- **For now:** one developer, no backend testers for a long time. Build the architecture for the end goal without building the infrastructure early.
- **Assets:** never modified, never redistributed. Imported at runtime or install time from the player's own game files.

## Engine

- **Godot 4.7.2-stable**, custom build with `precision=double` for planet-scale coordinates. Upgrade on purpose, never implicitly.
- **godot-cpp 10.0.0-stable**, double precision, with bindings generated from an API file dumped from our own editor build (committed in `third_party/godot-api/`). Mismatched precision fails in confusing ways, so the extension enforces it with a `static_assert`, and its `.gdextension` file only lists double-precision libraries.
- **GDExtension** (not engine modules), for faster rebuilds and hot reload.
- **CMake** build, Windows-first (MSVC), kept cross-platform. Static MSVC runtime (`/MT`) everywhere. C++ exceptions stay enabled; godot-cpp's default would disable them for everything that links it.
- Setup steps: [BUILDING.md](BUILDING.md).

## Language

C++ everywhere it matters.

**Rule:** if it persists, replicates, or affects gameplay, it goes in C++ `core/`. GDScript is only for throwaway prototypes, editor tooling, and UI layout glue.

## Code layering

```
core/      Pure C++. No Godot headers.
           Simulation, entities/components, combat math, skills, crafting,
           resources, networking protocol, serialization, persistence interfaces.
godot/     GDExtension binding layer.
           Nodes that present core state: rendering, input, audio, UI hookup.
server/    Standalone game server executable: core/ without Godot.
tools/     Offline asset converters and the extractor.
game/      Godot project (scenes, UI, generated import data).
docs/      Design and architecture.
```

Why `core/` has no Godot dependency:
- If Godot's headless server can't scale to MMO size, `core/` runs inside a standalone server process without rewriting game rules.
- It can be unit tested without launching the engine.

## Networking

**Server-authoritative from day one.** Even solo play runs a local server (in the same process or a child process). The client sends input and never owns state.

Target topology:
- **World servers:** each owns one planet or one zone of a planet and simulates authoritatively.
- **Instance servers:** run conquest battles (e.g. 32v32) launched from the world, and report results back.
- **Backend service:** accounts, characters, inventory, resources, crafting, housing, economy. All durable state lives here, not in game servers.

Built in now, even with one player:
- **Interest management:** the server decides what each client can see.
- **Zones/cells:** planets split into cells with handoff boundaries. One process can own every cell for now.
- **Lag compensation:** server-side rewind for hit detection.
- **Shared protocol** defined in `core/`, versioned.

Built so far (Phase 0 spike 4): `core::GameServer` and `core::GameClient` over UDP (`core/net/`). Clients send inputs; the server simulates characters from them and sends snapshots every tick. Clients predict their own character with the same movement code and reconcile against snapshots, and interpolate everyone else. The server runs standalone (`swbfo_server`) or inside Godot (`SwbfoServer`), and tests run it with simulated latency and loss (`net::ImpairedLink`).

Combat (Stage 1): weapon state (clip, heat, cooldown, spread) and sprint energy are predicted like movement, from the same inputs. Shots become server-side bolts: plain position-and-velocity records advanced each tick and tested as segments against the world (`World::raycast`) and against characters rewound to the tick the shooter's client was showing (`MoveInput::view_tick`), so what a player hits is what they saw. Snapshots carry health, bolts in flight, and hit and kill events. Clients draw their own bolts the moment they fire and others' from snapshots; bolt looks are presentation only. Missiles and grenades are the same records with acceleration, bounces and a fuse; explosions damage everyone within their radius (rewound like bolt hits) and are sent in snapshots for drawing.

Matches (Stage 1): `core::Conquest` is the conquest rules with no networking (posts, tickets, warmup/live/ended); it's stepped by the server with the positions of living soldiers. With a battlefield (`ServerConfig::battlefield`), the server puts joining players on the smaller team; they wait until their client sends a `SpawnRequest` for a loadout and a post their team holds. Snapshots carry each character's team, loadout, life (waiting, alive, dead) and score, plus the match state. Clients load the same battlefield file for its loadouts, so they predict with the right movement and weapons.

Loadouts (`core/loadout.h`): there are no character classes. A character's abilities come from its loadout: a primary, a sidearm, a secondary (throwables and gadgets) and gear. Its statistics are the base (Battlefront's default soldier) with every carried item's modifiers applied (`stats_for`), and damage it takes is mitigated by those statistics, generally and per damage type. Weapons and gear are item files; loadouts name them. Bots (`core::Bot`) are ordinary clients driven by code instead of keys. They find their way with a `core::NavGrid`: cells where a soldier fits, each with the surfaces stacked in it (the ground, a walkway over it, a bunker's floor under the hill), worked out from the same `core::World` that movement uses (so a route is something a character can actually walk), lazily where bots search, and shared by all the bots of a battlefield. Routes stay a little inside what a soldier can do: off slopes within 5 degrees of the steepest it walks up, and off edges (a drop within a body's reach) where there's room, so a bot that strays a little doesn't slide back or fall off. A bot somewhere the grid sees no way out of (inside a hollow prop, which movement lets it walk out of) starts its route straight out to the nearest place that leads on.

Hubs (Stage 1): a hub is an open-world `GameServer` plus `core::Hub`. Clients learn the war terminals from the `Welcome` and send a `QueueRequest` at one. The hub launches battle servers (single-match `GameServer`s, in its process for now), sends players there with a `Transfer` carrying a ticket and the battlefield's name, and transfers them back when the results have shown, with a notice in their `PlayerStatus`. The battle server admits only ticket holders (`GameServer::admit`) and reports its result (`on_match_ended`). Clients follow transfers with `core::ClientSession`, which starts a fresh `GameClient` for each server. Battles are fought on Battlefront's maps, in other worlds than the hub's: the hub picks a battlefield for each battle and loads its world (`core::load_world`: the battlefield's terrain bake and map collision) on another thread while the queue counts down, and the client loads the same when it's transferred, before it says hello to the battle's server (so drawing the map, which takes seconds, doesn't time it out). Players queue for a side by name; each battlefield's teams are matched to the hub's sides by name. A player queueing while a battle of their queue goes on (same sides, space or ground, mode) joins it if their side has fewer players than the team size, and one of that side's bots leaves to make room (`BotPlayers::retire`: a dead one first), so a battle keeps its soldiers a side. A hub's people are the server's own entities (`GameServer::add_npc`): simulated as players are, from an input the hub steers them with (the crowd walks routes on a navigation grid over the streets, from place to place, lingering; set pieces stand, sit or walk a route), never saved, taking no harm. Snapshots carry each entity's look (an index into the looks the `Welcome` lists: Galaxies object templates) and pose (sitting); clients draw them from the city's export, with Galaxies' own clips. And their colors: 0 for their look's own, else a seed (the crowd's, one each) by which clients vary them alike (`SwgColors`): Galaxies' customizable shaders multiply a texture by a palette's color, or by two blended by the texture's alpha, each chosen by a customization variable; the export describes them (`<name>.colors.json`) and `swg_person.gdshader` draws them.

A planet (Stage 13): one hub server owns a whole planet, with every town on it. The hub file is the first town; `Town = <file>` lines add the others (`game/hubs/anchorhead.ini`, ...), each a `[town]` (name, center, radius, cloning facilities) plus its own people, crowd, terminals and services, read as part of the hub's. The dead are cloned at the nearest town's facility unless bound elsewhere. A `[service] Type = travel` point (shuttleports, a starport's terminal) sells a ticket to any other (`ServiceRequest::travel`), and the server moves the player there; `spawn_count` makes the client jump rather than glide. What a planet costs is kept to what players are near. NPCs no player is within `ServerConfig::npc_sim_radius` of aren't simulated (players are filed in a `core::PointGrid` each tick). Wildlife lairs and bandit camps sleep (`core::PopulationActivity`): their living members are taken out of the world, home and healed, and their dead wait to respawn until a player comes near. Each lair has a den in its middle, as Galaxies' lairs do: its creature type's `Lair` object (Galaxies' lair for the species, else a generic one), a still, destructible NPC (actor kind 5) with `lair_health_factor` times one creature's health. Hit, its creatures turn on the attacker; destroyed, it's worth `lair_xp_factor` of them, and its creatures stop coming back until it stands again (`lair_respawn_seconds`, scaled as their respawns are). A general terminal's destroy mission for a lair asks for its den: the kill target `lair:<type>`, which `creature` and `any` steps don't count. The dens' models are exported with each planet's people (`export_people`), so a planet exported before them needs its people exporting again. Each client is sent the NPCs, players and effects near it, kept a margin past the edge so nothing blinks. An entity's rarely changing strings (name, appearance, worn gear) ride along only when the client may lack them (`EntityState::static_key`, `has_static`; the client caches them). Everyone's state but the client's own is sent compact (`full_state`). Measurements and what's left: [Server audit](SERVER_AUDIT.md).

Planets (Stage 13): `core::Galaxy` runs every planet `game/hubs/galaxy.ini` names, each a `GameServer` with its own world and `Hub`, in the home server's process (as battles are), sharing the character store. Each server's `ServerConfig::planet` is kept as its characters' location, so a character who logs in on another planet's server is sent on to theirs (`GameServer::on_wrong_planet`). A starport (`[service] Type = starport`) is offered every other planet's starports as `travel_offworld` services (`Detail` = planet and fare). Buying passage (`ServiceRequest::travel`) has the destination server expect the player at its starport (`expect_arrival`), then sends a `Transfer` naming the planet (its bake's name). `ClientSession` loads that planet's world (cached) as it loads a battlefield's, and the client draws it. A hub's battles send players back to its own planet.

Water (Stage 13): a planet's water tables (`<bake>.water`, swgtool's, from its terrain's boundaries) load with its bake into `core::Heightfield` (`water_at`: the highest table over the point, where the terrain is lower). `World::ground_at` treats deep water as a floor `World::swim_depth` under its surface, so the shared movement code swims (slower, no sprint or jump) on server and client alike, with nothing in the protocol: whether a character swims follows from where it is. The client draws the tables (`swg_water.gd`) and poses swimmers from the same query (`SwbfoClient.get_swim_floor`).

Ground cover (Stage 13): Galaxies grows its trees, rocks, bushes and grass where its terrain's flora affectors say, in four kinds: collidable (trees, rocks), non-collidable (bushes, ferns), radial (grass, flowers: camera-facing cards) and far radial (tree cards seen from afar). `swgtool export-flora` evaluates them on a planet's bake samples (`TerrainGrid::flora`, the affectors' family where their layer's amount reaches half) and writes `<bake>.flora` (a byte per kind per sample: an entry of the kind's, 255 none), `<bake>.flora.json` (each kind's tile size and the entries: family, density, children with their weights, scales and sway) and the families' models (glTF) and sprites (PNG) into `<bake>_flora/`. Nothing grows within 4 m of the city export's buildings and props (export the city first). The collidable kind is grown at export, on a grid of tiles of its size (a tile takes its sample's entry and grows one child by weight with the entry's density for a chance, placed and scaled by a hash of the tile's coordinates and the kind's seed), into `<bake>.trees` (`core::FloraTrunks`: each tree's or rock's place, model and scale, filed in 96 m cells, and each model's trunk: the radius of its Galaxies collision extent below 2 m, at most 4 m, and its height; models without an extent, ferns, have none). The world loads it with the bake (`World::add_map_collision_of`), so the server and the clients' prediction both treat each trunk as an upright cylinder from the ground: it stops characters and vehicles (`resolve_walls`; one lower than a step is walked over), shots (`raycast`), and bots' and creatures' paths (`walk_blocked`, `overlaps_walls`). The client's `SwgFlora` (`game/rendering/swg_flora.gd`) draws the collidable kind from the same file, so a tree stands where it stops you, and grows the other kinds itself around the camera the same way, by the tile's hash, so every client grows the same planet. It builds them in blocks (a MultiMesh per model a block), a few a frame, and draws trees to 260 m, bushes to 70, grass to 32 and the far cards from 105 to 700 m. ASSUMPTION: Galaxies' own placement generator isn't known; this is ours. Families that float (on water) are left out. The display setting Ground Cover turns off all but the collidable trees and rocks (they still stop you, so they're still drawn).

## Persistence

- **64-bit persistent entity IDs** for everything that can be saved (characters, items, structures, resource spawns).
- **Persistence interface** in `core/`, with a SQLite implementation now and Postgres later. Gameplay code never talks to a database directly.
- Built so far (Phase 0 spike 5): `core::CharacterStore` with in-memory and SQLite implementations (`swbfo_sqlite_store`). The game server loads characters when players join and saves them when they leave, periodically, and at shutdown.
- **Data-driven definitions:** items, skills, professions, resource types, and weapons live in data files, not code. Battlefront ODFs and Galaxies datatables convert into this format. First case: `bf2tool export-loadout` reads a soldier's kit from the player's munged `.lvl` files (ODF classes are `entc`/`wpnc`/`ordc` chunks of FNV-1a-hashed properties), resolves inheritance, and writes its weapons as item files (`core::load_weapon`) and a test loadout naming them (`core::load_loadout`). Our own items (test armor so far) are in `game/items/`, our loadouts in `game/loadouts/`.

## Asset pipeline

```
player's game install  →  extractor/converters (tools/)  →  glTF + JSON sidecars  →  Godot import
```

| | Battlefront II (2005) | Star Wars Galaxies |
|---|---|---|
| Containers | `.lvl` (munged). The official Mod Tools also include many source `.msh`/`.tga`/`.odf` files | `.tre` archives of IFF-based files |
| Meshes | `.msh` | `.msh`, `.mgn` (skinned, with customization blend shapes), `.pob` (portalized buildings with interior cells) |
| Terrain | heightmap worlds | procedural `.trn` (layered rules, 16 × 16 km planets) |
| Data | `.odf` | datatables (`.iff`), string files (`.stf`) |

Battlefront's maps **are** imported, for the matches players queue into (see [Roadmap](ROADMAP.md)): terrain, models, world placements, collision and command posts, from the munged `.lvl` files. Battles built from Galaxies assets come later, with the open world.

**Who supplies what:**
- **Galaxies:** all characters (players and AI soldiers alike), so the full Galaxies character creator works for everyone. All equipment the player owns: weapons, armor, and clothing, since that's where the item variety lives. Also terrain, buildings, creatures, and crafting-era items.
- **Battlefront II:** the maps matches are played on, shooter animations, weapon handling and feel (fire modes, overheating), weapon and blaster effects, sounds, vehicles, and props. Read from the munged `.lvl` files in the player's install (`ucfb` chunk trees), not from the Mod Tools.

JSON sidecars carry the data glTF can't: ODF stats, Galaxies customization variables and palettes, POB portal/cell graphs.

Known hard problems:
- **Terrain:** Galaxies planets have no stored heightmaps. Heights come from a procedural rule tree in the `.trn` file (layers of boundaries, filters, and affectors). `tools/swg/terrain` implements that evaluator and bakes regions to heightmaps.
  - The rule structure, parameters, and operations are decoded from the files. Operation codes were inferred from layer names, e.g. "START-flat" uses op 0 = replace.
  - The fractal noise is a stand-in: the parameters are SWG's, but the noise function isn't, so dune-scale detail differs from the original. Everything set by boundaries and constant affectors (city plateaus, mesas, flattened areas) matches: baked heights agree with the world snapshot's placed objects (median error 0.00 m around Mos Eisley).
  - Matching the original noise exactly would mean recovering SWG's noise and random-number functions. That's a separate decision.
  - The same rule tree assigns ground textures (shader families) and carves roads. Bakes include a per-sample texture-family map that the terrain shader blends.
- **Buildings:** a `.pob` is a set of cells (rooms) joined by portals (doorway polygons). Cell 0 is the exterior shell. `tools/swg/building_export` writes one glTF per building, with a node per cell, plus a JSON sidecar of portals, cell links and cell lights.
  - Movement follows Galaxies' floors (`.flr`). They're convex triangles with neighbor links and per-edge flags. A character can't cross an uncrossable boundary edge, so those edges become collision walls, and the floors double as the navigation mesh. Furniture is cut out of the floor and stairs are ramps.
  - Each cell is lit only by its own lights (ambient, parallel, point). `game/rendering/swg_cell.gdshader` reproduces that for cell geometry, and characters indoors switch to their current cell's lights.
  - The same floors and walls are written to `<name>.collision` for `core/`. `core::World` combines them with the terrain for movement, so the server and clients collide with buildings identically.
- **Cities:** `swgtool export-city` places what the world snapshot places around a city. An object's template (`object/.../shared_*.iff`) names its appearance or portal layout, or leaves it to the template it derives from. Its collision is the appearance's own: the second extent of its `APPR` (a collision mesh, boxes, cylinders, or composites of them; the first only bounds it) and its floors (`FLOR`), facing up, with walls both ways where they can't be left. A prop Galaxies gave no collision extent (a harvester's pipes, a junk pile, a tent: its extent none, or only a sphere) collides as it's drawn where it stands outdoors: its lowest-detail mesh, as solids facing as drawn, up to 2 m over its foot (a canopy or a beam overhead isn't a roof the hub puts people on); furniture in rooms is still walked through. The hub's crowd wanders only where it can walk out from (`Hub::wander_point`: `NavGrid::leads_back` within a small search), not into ground shut inside a prop. A building's is its outside's extent and every cell's floor. All of it goes into one map collision file next to the terrain bake, the same format as a Battlefront map's props, so `core::World` loads it with the bake and the hub's server and clients collide with the city alike. A room has no terrain in it (Galaxies draws a building's cells apart from the world outside): the export marks where the rooms' floors are on a fine grid next to the bake (`core::TerrainHoles`), where the terrain neither holds anyone up nor is drawn; and where it would show through a floor it isn't under (a sunken room's drawn floor reaches its walls, its walked floor stops short of them), where it's hidden: not drawn, still there to stand on. Doors are drawn only, sliding open as their door styles say (`datatables/appearance/door_style.iff`); a doorway's floor edge is crossable, as in Galaxies. A planet's towns go into one export (`--area` per town): one objects file and one collision file next to the planet's bake, and a terrain-holes patch per town (`core::save_terrain_hole_patches`), since a single grid spanning towns kilometers apart would be gigabytes. `core::World` files collision in a packed grid, so the empty kilometers between towns cost 4 bytes a cell. Clients draw a town's buildings from up to 3 km, its props from 1.2 km and its furniture from 150 m.
- **Battlefront props:** each prop's collision mesh and primitives are placed and written as one triangle file per map (`bf2tool export-map`: `<map>.collision`). `core::World` loads it next to the terrain bake and files the triangles in a 4 m grid. Triangles face outward: gentle ones facing up are ground, facing down (undersides) neither ground nor wall; steep ones push characters out like walls, except one a character started a move behind (inside the prop), so nobody stays pinned inside one; shots stop at all of them. A floor too high to step onto and lower than `MoveParams::headroom` (1.5 m) over the feet stops a character too, so it doesn't walk under the edge of a root lying on the ground and into it; one higher (a canopy at head height) it walks under. Over a seam narrower than a body (a slit in Mygeeto's floor, under a spawn point; where a ramp meets Utapau's walkway, the walkway's side more than a step up), a character stands on the floor either side of it, the lower side at most a step up (`World::support_at`); past a ledge, with floor on one side only, it falls. Server and clients load the same file, so prediction still agrees.
- **Battlefront terrain cuts:** a map's terrain cutters (convex volumes: a bunker's door into a hill, Dagobah's cave mouths) are written next to the bake (`<map>.cuts`). Where the terrain's surface is inside one, `core::World` ignores the terrain (it neither holds anyone up nor stops shots) and the terrain shader discards it, so what's drawn and what's walked agree. Deep under the terrain with no floor, characters fall rather than being lifted back onto it, so a seam in a cave's floor doesn't throw them through the hill.
- **Battlefront battlefields:** each game mode is a sublevel of the map; `bf2tool export-map` takes the conquest one (named for it, or the one sublevel with command posts no other mode claims) and the era props, and writes its posts (capture region, its height range, spawn points with their heights), its boundaries (the paths the map's boundary list names, such as Felucia's four overlapping rings, or else the paths named for them: `core::Battlefield::boundaries`, inside any is in bounds; leaving them kills after a warning) the death regions the mission script adds (`--death`: boxes, spheres and cylinders where soldiers die at once), the map's own damage regions (always on: `core::DamageRegion`, so much health a second, armor or not) and each post's console (`core::CommandPost::console`: bots aim at its height, and go to it when their spot in the post is out of reach). `--open` leaves named objects out, as if destroyed (Kashyyyk's barricades, until things can be); `--set` sets an object's property as the script does (a door's `IsLocked`: Kamino's locked doors stay shut, other doors are left open).
- **Galaxies animations:** its own clips (`.ans`) play on its skeletons directly, for its people: walking, idling, sitting (`tools/swg/keyframe_animation`). A clip's rotation takes the place of a joint's bind rotation between the skeleton's pre- and post-multiply rotations; translations are offsets (only the root's move). Most clips are compressed (`CKAT`): each rotation is three components in 32 bits, sign and magnitude around an offset its channel's format bytes give, at a step the format's level sets; worked out from the files, by keys moving smoothly through a channel's middle, rotations that must stay unit length, and clips ending in the standing pose another stores plainly.
- **Skeletons:** the two games use different rigs. Battlefront's shooter animations are retargeted onto the Galaxies skeleton (`all_b.skt`) offline, in `tools/retarget/`, not with Godot's import-time humanoid retargeting. That keeps the mapping, rest-pose alignment, and weapon-hardpoint handling in our own tested code. For each mapped joint, the Battlefront bone's world rotation away from its rest pose is applied to the Galaxies rest pose after aligning bone directions. Battlefront's data is mirrored in X relative to Galaxies.
- **Customization:** rebuild Galaxies' `.mgn` blend-shape and palette-hue system in Godot.

## Supported game versions

### Battlefront II

- **Target:** the original 2005 game. The Steam, GOG, and retail disc versions share the same `.lvl` data, so all are supported.
- The official Mod Tools (source `.msh`/`.tga`/`.odf`) pair with the 2005 game and are used where available.
- **Battlefront Classic Collection (2024, Aspyr):** a different build whose data may have changed. Not supported for now. Might be evaluated later.

### Star Wars Galaxies

SWG was patched live from 2003 to 2011, so there is no single version of its files. The project defines one **reference baseline** and accepts files from any install, but only uses files that match that baseline exactly.

- **Reference baseline:** the *Total Experience* retail discs (LucasArts, 2005, 5 CDs). It's the most obtainable legitimate source and bundles the base game with its expansions.
  - The discs are a multi-volume InstallShield setup (`data1.hdr`, `data1.cab`–`data6.cab`). The reference is extracted straight from the cabinets with [unshield](https://github.com/twogood/unshield) (`unshield -d <out> x data1.hdr`), with no installer and no launcher patching, so it stays byte-exact to the discs.
  - Contents: 58 TRE archives (format version `0005`, about 3.3 GB) in the `Star Wars files` group, from `bottom.tre` and `data_*` through `patch_15_*` and the `patch_sku*` archives.
- **Reference manifest:** built once from a baseline disc install. It lists every file path and a hash (SHA-256) of each file's **uncompressed** contents. Hashes contain no game data, so the manifest is committed to the repo.
- **Per-file allowlist:** the extractor reads any install with readable SOE-format archives and checks every file inside every TRE archive against the manifest. **Only files byte-identical to SOE originals are used.** Everything else is ignored.
- **Why per-file and not per-archive:** emulator-community clients repackage everything into their own archives, mixed with their own edits and custom content. Their work is theirs. We never extract it without that team's explicit permission.
- **SWG Restoration installs can't be used.** Restoration's archives (`SwgRestoration_*.tre`, TRE `0006` with 32-byte table entries) encrypt every file's data. We do not decrypt them: that would mean circumventing their protection. A Restoration player needs another source of SOE files (e.g. retail discs) unless the Restoration team chooses to help.
- **Other community clients** (SWG Legends, SWGEmu) are untested.
- **Game content may only depend on baseline assets.** Anything a player's install lacks is reported clearly, not silently substituted.
- **Content groups.** Each reference file belongs to a group, derived from the archive it ships in (`swgtool groups`):

  | Group | Archives | Unique files (Total Experience) | Contents |
  |---|---|---|---|
  | `base` | everything not below | 125,416 (89.5%) | planets, cities, creatures, characters, weapons, armor |
  | `jtl` | `*sku1*` (Jump to Lightspeed) | 11,937 (8.5%) | starships and space assets |
  | `rotw` | `*sku2*` (Rage of the Wookiees) | 2,750 (2.0%) | Kashyyyk |
  | `tow` | `*sku3*` (Trials of Obi-Wan) | not on these discs | |

  The sku-to-expansion mapping is inferred from archive contents. A file counts as `base` if any base archive contains it.
- **Core content requires `base` only.** Hubs, battles, weapons, and armor (roadmap Stages 1–2) must not depend on expansion files. Expansion content is an optional feature that switches off cleanly when its files are missing: for example `jtl` starships as set dressing or vehicles, or `rotw`'s Kashyyyk as a later planet.
- **Excluding expansions does not make every disc set work.** Disc releases also differ by patch level (Total Experience carries `patch_00` through `patch_15`), so older discs have different versions of many base files. Supporting another disc set means adding a reference manifest for it, and the importer handling older file-format versions.
- **More references later:** if a common install is missing baseline files because SOE changed them after the disc release, another verified SOE reference manifest can be added. Each manifest records where it came from.
- **Current manifest:** [`tools/manifests/swg-total-experience-2005.tsv`](../tools/manifests/swg-total-experience-2005.tsv), built with `swgtool` (see [tools/README.md](../tools/README.md)). It has 173,289 entries covering 140,103 unique paths. A path that appears in several archives is listed once per archive. The override order between archives (which copy the client actually loads) is not yet determined.
- **Policy:** "Use files from your own install." The project never links to or distributes client packages.

The extractor reports what it found, for example: `detected: SOE client files, 97% of baseline matched (12 files missing)`.

## Rendering

- Source files are never edited. The importer **generates** Godot materials from the original textures and shader data (Galaxies normal/specular maps where present, Battlefront `.msh` material flags). Problems are fixed in the generator or in per-asset override files.
- Forward+ renderer, SDFGI for large outdoor GI, volumetric fog, SSAO, real-time sun and sky, day/night cycle.
- Battlefront II maps are drawn by `game/rendering/bf2_map.gd` from bf2tool's export: terrain layers (`bf2_terrain.gdshader`), models, the sky's models (the dome and those drawn with it, around the camera, each blended over the one before without writing depth, so the map in front hides them), fog, the sun and a second global light on soldiers (no shadows; the map's models carry their baked light), water (`bf2_water.gdshader`: murky, rippled, fading out at the shore) and the fog cloud (`bf2_fog_cloud.gdshader`: drifting sprites in a ring where the view fades into the fog). `game/tools/view_bf2_map.gd` takes screenshots of a map from given viewpoints.
- The HUD is Battlefront II's: `game/ui/bf2_hud.gd` interprets its exported layout (`1playerhud`) as Battlefront does, a tree of elements placed, colored and shown by their properties and fed by events the client sets each frame (`player1.healthFraction`, `player1.weapon1.heat`, ...). Elements whose events the game doesn't supply stay hidden. Every screen, Galaxies' included, is to look like Battlefront's, built from its art and fonts: `bf2_art.gd` draws Battlefront's text, panels and pill buttons on any canvas, and `bf2_screen.gd` is the base of the screens (spawn, scores, pause and options). Controls are Godot input actions set up from `settings.gd` (rebindable, saved in `user://settings.cfg`).
- Soldiers are animated by `game/rendering/soldier.gd` from their networked state (velocity, aim pitch, reloading, alive) and shot events: an AnimationTree layers Battlefront's upper-body clips (fire, reload, throw, flinch) over the legs' run and idle, and a SkeletonModifier3D bends the spine with the aim and turns the legs toward a strafe. It also gives the muzzle (the weapon's `hp_muzzle`) and, for first person, the eyes. `game/tools/pose_soldier.gd` screenshots a soldier in a series of states.
- Terrain drawn by **Terrain3D** (clipmap terrain, MIT, built with double precision), fed from our terrain bakes. It's presentation only: gameplay and the server take heights from our own bakes. Physics via **Jolt**.

## Legal and hygiene rules

- No game assets in the repo, ever. `.gitignore` blocks common asset formats and extraction folders.
- No leaked Galaxies source code, and nothing derived from it. Clean-room work from file formats and public community documentation only.
- Non-commercial. No donations tied to access.
