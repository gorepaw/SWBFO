# Tools

Offline asset tools. Nothing here contains game data.

## Build

Requires Visual Studio 2022 (C++ workload) and CMake 3.28+. zlib is fetched at configure time.

```powershell
cmake --preset msvc
cmake --build --preset msvc-release
ctest --preset msvc-release
```

## Rebuilding game/imported_assets

`game/imported_assets/` is never committed: everything in it is exported from your own installs. One script runs every export the game needs, in order:

```powershell
cmake --build build\msvc --config Release --target swgtool bf2tool
python -I tools\assets\rebuild_imported_assets.py --swg E:\swg_te\extracted\Star_Wars_files `
  [--bf2 "<Battlefront>\GameData\Data\_lvl_pc"] [bf2 maps vehicles swg planets check]
```

- `--swg`: a folder of unencrypted Galaxies `.tre` archives (*The Total Experience*'s, extracted as in [Manifests](#manifests)). `--bf2`: Battlefront II's `_lvl_pc`. It defaults to the Steam install's.
- `--list` prints every command without running anything. Each step's output goes to a log; failures are listed at the end. The last phase, `check`, confirms that every `imported_assets` path named by the repo's data and code exists.
- Run it from the repository root. A full rebuild takes about 10 minutes and about 5 GB.
- `--emit-recipe <file>` writes the same steps as JSON for the launcher ([Distribution](../docs/DISTRIBUTION.md)): argv with `{tools}`, `{bf2}`, `{swg}` and `{scratch}` placeholders, run from an install dir laid out like the repo root, each with a key that changes when its command does, plus the `check` phase's required paths. The space maps' options and the space vehicles are worked out while emitting, from your Battlefront II and `imported_assets` (Battlefront's data is the same on every release), so it needs a full export first.

Where its commands come from, so a new asset is added by recording it, not by remembering a command line:

| What | Recorded in |
|---|---|
| Conquest maps | the battlefield file's `; bf2tool export-map ...` comment line |
| Other modes (CTF, 1-Flag, Deathmatch) | [`tools/assets/mode_exports.txt`](assets/mode_exports.txt), read off the mission scripts |
| Space maps (Space Assault rules) | worked out from the mission scripts each run by [`tools/assets/space_assault.py`](assets/space_assault.py) |
| Vehicles and turrets | the battlefield file's `; for <side> <class>, ...` line; the space maps' own spawns |
| Soldiers' kits | the battlefield files' `Loadout = ../imported_assets/loadouts/<side>_<class>.ini` |
| Battlefront's character models (the bodysuits) | the catalog's `Model = characters/<name>/...` (a model or a soldier class; its side file by its prefix, natives' by their planet's: `tat_` in `des`, `gen_` in `geo`, `hot_` in `snw`, `nab_` in `gun`), in the `swg` phase: each gets Galaxies' body clips with `--swg` (below) |
| Weapons, armor, clothing | the catalog's `Template =` (`swgtool export-items`) |
| Held props (survey tools, datapad) | `game/items/held_props.ini` (`swgtool export-items`) |
| Planets, towns, people | `game/hubs/galaxy.ini` (`Bake`, `Hub`) and each hub's `[hub]` and `Town =` files |
| Species, stormtrooper, natives, HUD, audio, effects | `rebuild_imported_assets.py` itself (the clip lists and armor pieces the client uses) |

[`tools/assets/bf2_lua.py`](assets/bf2_lua.py) decodes Battlefront's compiled mission scripts (`mission.lvl`, Lua 5.0), including their tables. It's how the mode and Space Assault options are read: `python -I tools\assets\bf2_lua.py <_lvl_pc>\mission.lvl spa8g_ass` prints the Hoth space mission's calls.

[`tools/assets/dye_palettes.py`](assets/dye_palettes.py) writes `game/items/dye_palettes.ini`: which dye color ([Crafting](../docs/CRAFTING.md), Dyes) each exported palette entry counts as, and each dyeable item's colors. Run `python -I tools\assets\dye_palettes.py` from the repo root after the `swg` phase exports armor or clothing, or when `game/items/dyes.ini` changes, then commit the file. It holds only ids and indices.

## swgtool

```
swgtool list <archive.tre>
swgtool manifest <dir> --name <name> --source <text> -o <out.tsv>
swgtool coverage <manifest.tsv> <dir> [--missing <out.tsv>]
swgtool verify <x.sources> [--missing <out.tsv>]
swgtool groups <manifest.tsv> [--list <group>]
swgtool iff <archive.tre|dir> <path> [--full]
swgtool iff-check <dir>
swgtool datatable <dir> <path.iff> [--match <text>]
swgtool extract <dir> <path> <out_file>
swgtool extract-list <dir> <list.txt> <out_dir>
swgtool export-character <dir> <out_dir> --name <name> --sat <path.sat>... [--weapon <path.lod>] [--body-clips [--clips-from <ini>]]
                         [--bf2-lvl <ingame.lvl> --bf2-bank <bank> --anim <name>...]
swgtool export-species <dir> <out_dir> [--bf2-lvl <ingame.lvl>] [--species <id>] [--max-hairs <n>]
swgtool export-items <dir> <out_dir>
swgtool export-vehicles <dir> <out_dir>
swgtool bake-terrain <dir> <out_prefix> --trn <path.trn> --center <x> <z> --samples <n> --spacing <m>
                     [--snapshot <path.ws>] [--lake-beds <path.ws>] [--pad-ramps <degrees>]
                     [--fit-objects <path.ws>] [--trails <hub.ini>]...
swgtool terrain-trace <dir> --trn <path.trn> --at <x> <z>
swgtool export-water <dir> <out_prefix> --trn <path.trn>
swgtool ground-preview <dir> <bake_prefix> --trn <path.trn>
swgtool export-building <dir> <out_dir> --pob <path.pob> --name <name>
swgtool pob-check <dir>
swgtool snapshot <dir> <path.ws> [--match <text>] [--near <x> <z> <radius>] [--inside <id>]
swgtool export-city <dir> <bake_prefix> --snapshot <path.ws> --center <x> <z> --radius <m> [--hub <hub.ini>]
```

`<dir>` is a folder of `.tre` archives, every copy trusted (your own Total Experience extraction), or a **`.sources` file** for anyone else's install:

```
manifest C:\...\tools\manifests\swg-total-experience-2005.tsv
source D:\SWGEmu
source E:\swg_cache\total_experience
```

Then every archive in every source is read, but only SOE originals are used: for each path, the copy the reference install loads (its highest-priority archive's), matched by size when indexed and by SHA-256 when read. A modified copy is passed over for another source's; a path nobody has byte for byte fails when read; files the reference lacks don't exist. Archives that can't be opened are skipped with a warning. This is how the launcher reads players' folders ([Supported game versions](../docs/ARCHITECTURE.md#supported-game-versions)).

- **verify**: how much of the reference a `.sources` file's folders supply as SOE originals: a `group <name> <found> <total>` line per content group, then a summary. Exit code 3 if any `base` file is missing. `--missing` lists them.
- **extract-list**: every path in a list file (one per line, `#` comments) into `<out_dir>` under its file name; the rebuild's Galaxies music and ambience (`game/audio/swg_audio_files.txt`).
- **list**: print every file in a TRE archive (uncompressed size, stored size, compressed flag, path).
- **manifest**: hash the uncompressed contents of every file in every `.tre` under `<dir>` and write a reference manifest. Refuses to write if any archive or file fails to read.
- **coverage**: compare an install against a reference manifest. For each reference file it reports `matched` (byte-identical at the same path), `moved` (identical, but only under another path), `changed` (path exists, contents differ), or `absent`, plus a per-folder breakdown and a count of install files that aren't in the reference.

- **groups**: count a manifest's unique files per content group (`base`, `jtl`, `rotw`, `tow`), or list one group's paths with `--list`. `coverage` also reports matches per group.
- **iff**: print the chunk tree of one IFF file inside an archive (or, given a directory, in whichever of its archives has it), with a hex preview of each chunk's data, and its text where it's mostly text (template parameters, file names).
- **iff-check**: parse every IFF file in every archive under `<dir>` and print per-extension counts, failures, and root form names. On the Total Experience set, all 130,954 IFF files parse with no failures.

- **export-vehicles**: Galaxies' personal vehicles (the speeder bike, the swoop, the X-34, XP-34 and AV-21 landspeeders, the BARC speeder), each its most detailed mesh as a glTF with its hardpoints (`hp_player`, where its rider sits; `hp_engine_*`), into `<out_dir>/<id>/<id>.gltf`; the world's vehicle classes (`game/vehicles/*.ini`) use them from `game\imported_assets\swg_vehicles`.

- **export-character**: build a glTF character from Galaxies files in every `.tre` under `<dir>`. The first `.sat` (e.g. a species body) defines the skeleton. Every further `.sat` (armor, clothing) is skinned to it. What's worn over the body hides what it covers, by Galaxies' occlusion zones (each mesh's `OZN` zone names, `OZC` zone combinations, which its triangles' `OITL` entries name, `ZTO` the zones it covers, and `FOZC` those that, all covered, hide it whole): a mesh's triangles whose zones are all covered by meshes of a higher occlusion layer are left out. With `--body-clips` it also gets the Galaxies clips every species has (dancing, music, swimming, empty-handed, melee: `swg/body_clips.h`) and with `--clips-from` an ini's `Animation =` lines (the actions'): the stormtrooper bodysuit dances and works as anyone does. A stormtrooper's body is all under its armor; a Twi'lek's hair covers her head's own lekku and skull cap. For what the game puts on later (`export-species`, `export-items` write through it too), `<name>.occlusion.json` lists each mesh's layer, zones and its triangles' combinations (see `swg/character_export.h`); `game/rendering/swg_occlusion.gd` hides the covered triangles the same way. An optional weapon `.lod` attaches to the `hold_r` joint, with its hardpoints as child nodes (`hp_muzzle`, `hp_scope`, ...). With `--bf2-sabre <_lvl_pc dir>`, Battlefront's saber banks go in `<name>_melee.gltf` beside it, retargeted onto its skeleton, as `export-species --bf2-sabre` gives a species (a Galaxies bodysuit's melee combos and stance; Battlefront's own bodysuits share `characters/bf2_melee/`, `bf2tool export-character all all_inf_soldier --saber-banks`: the banks whole on its soldier's bones, which every Battlefront body plays as they are). Writes `<name>.gltf`, `<name>.bin`, and one PNG per texture (decoded from DDS) into `<out_dir>`. Write output only to gitignored folders such as `game/imported_assets/`. Example: a human male in stormtrooper armor with an E-11:

  ```powershell
  swgtool export-character E:\swg_te\extracted\Star_Wars_files game\imported_assets\characters\stormtrooper `
    --name stormtrooper --sat appearance/hum_m.sat --sat appearance/armor_stormtrooper_helmet_m.sat ... `
    --weapon appearance/lod/wp_carbine_e11.lod
  ```

  The retarget picks its joint mapping by the skeleton's joints: Galaxies' humanoid one (all_b, which the Gamorrean's shares), or the Jawa's, the Ewok's or the Geonosian's, each with its own joint names (the Geonosian's legs bend twice: its upper knee takes Battlefront's calf). The natives (`game/battlefields/*.ini` `[natives]`) are exported this way, each with the stormtrooper's clip list: `--name jawa --sat appearance/jawa_m.sat` (likewise `gamorrean_m`, `ewok_m`, `geonosian_m`) into `game/imported_assets/characters/<name>`.
  With `--bf2-lvl`, `--bf2-bank`, and one or more `--anim`, Battlefront II animations are retargeted onto the character and written as glTF animations, e.g. `--bf2-lvl <Battlefront>\GameData\Data\_lvl_pc\ingame.lvl --bf2-bank human_0 --anim human_rifle_stand_idle_emote_full --anim human_rifle_stand_runforward`. Clips play in place. `--bf2-bank` can be given more than once (clips are looked for in each; the first gives the skeleton). The client (`game/rendering/soldier.gd`) uses these: from `human_0`, `human_rifle_stand_*` (`idle_emote_full`, `runforward`, `runbackward`, `shoot_full`, `reload_full`, `shoot_secondary_full`, `hitfront`, `death_forward`, `death_backward`) and `human_rifle_crouch_*` (`idle_emote_full`, `walkforward`, `walkbackward`, `shoot_full`, `reload_full`, `hitfront`); from `human_1`, `human_rifle_diveforward` (the roll), `human_rifle_jump`, `human_rifle_fall` and `human_rifle_landsoft`.

  With `--template <object/mobile/...iff>` instead of `--name` and `--sat`, a person by their object template: its appearance (a body) and what its client data file (`.cdf`) says it wears (`WEAR`: clothes, hair, a suit of armor's pieces), named by the template's file.

  With `--swg-anim <path.ans>` (repeatable), Galaxies' own animations are sampled onto the skeleton and written as glTF animations named by their files (`all_b_loc_walk_male`, `all_b_idl_sitting_chair_idle`, ...): both the plain format (`KFAT`) and the compressed one (`CKAT`), whose rotations were worked out from the files (`swg/keyframe_animation.cpp`). Their keys turn each joint from its bind pose, and a joint that slides (an astromech's tool arms out of its body) gets its own translation channel: R2-D2 (`characters/swg_r2d2/`) plays only these. `game/tools/pose_clips.gd` screenshots a character's clips.

  Colors: Galaxies' customizable shaders (`CSHD`) tint their texture by palette colors (`TFAC`: a customization variable, a palette, a default index), one (`MAIN`) or, for a "color2" effect, two (`MAIN` and `HUEB`) blended by the texture's alpha. The character's materials keep their textures with the default `MAIN` color as their base color, and `<name>.colors.json` describes each one's colors and palettes for the client to choose (`game/rendering/swg_colors.gd`). A garment's bare skin (an owner proxy shader, `OPST` "body") is drawn with the body's own material. A face is a texture Galaxies composites at runtime (a mesh's `TRTS`: a texture renderer, `.trt`): layers of skin, highlights, brows, makeup, freckles or tattoos, each a texture (a style variable's choice) times a palette's color, copied or blended into its rectangle of the face's texture; the colors file lists them (`"layers"`) and the client composites them as it draws (`game/rendering/swg_face.gdshader`). Transparency is the shader's effect's (hair blends): blended, cut out at alpha 0.5 (a "punchout" pixel program), or added to what's behind (blend factors one and one: glowing panels, screens), which glTF has no mode for, so such a material is BLEND, unlit, with extras `{"blend": "add"}`, and the client draws it so (`game/rendering/swg_add.gdshader`).

  Not handled yet: occlusion zones (hiding body triangles under armor), and LOD levels below the most detailed. Blend shapes (`BLTS`/`BLT `) are exported as glTF morph targets (`targetNames` in mesh extras).

- **export-species**: export all 10 playable Galaxies species (male and female) into `<out_dir>/<species>_<gender>/` with their body/face blend shapes, `.colors.json` palettes and texture renderers, up to `--max-hairs` (default 12) hair attachment glTFs under `hairs/`, `<species>_<gender>.species.json` customization metadata from `datatables/customization/customization_data.iff` and `allow_bald.iff`, and Battlefront II's 44 soldier animation clips retargeted onto each species' skeleton (`--bf2-lvl`): the rifle's 19 (`human_0`, `human_1`), the pistol's 6 (`human_3`: run, shoot and reload standing, walk, shoot and reload crouched), the bazooka's 10 (`human_2`) and riders' 9 (`human_4`: `human_speederbike_9pose`, `human_barc_9pose`, `human_stap_ride`, `human_speederbike_sit`, the turret gunners' `human_minigun_9pose` and `human_dishcannon_9pose`, and `human_drive`, `human_drivesnowspeeder`, `human_ride`; their names found by hashing guesses, `bf2tool anims <ingame.lvl> human_4 <names...>`). And Galaxies' own swimming, sampled on each species' skeleton: `all_b_loc_swim` (stroking along) and `all_b_idl_tread_water` (Battlefront's soldiers don't swim). With `--bf2-sabre <_lvl_pc dir>`, Battlefront's saber banks whole (`human_sabre` from all.lvl, `human_doublesabre` from jed.lvl, `vader` from imp.lvl: 69 clips named by `bf2tool saber-clips`' hashing), each retargeted from its bank's own skeleton (Vader's is taller), go in a file of their own beside the species' (`<species>_<gender>_melee.gltf`: its skeleton and the clips), as the emotes do (docs/JEDI.md).

- **bake-terrain**: evaluate a planet's procedural terrain (`.trn`) over a square region. Heights, ground textures, roads and water tables are evaluated; flora, colors, environments and rivers aren't. It writes:
  - `<out_prefix>.r32`: float32 heights, row-major, rows along +Z.
  - `<out_prefix>.shaders`: one byte per sample, the ground-texture family as an index into the JSON's `shader_families`, 255 for none.
  - `<out_prefix>.json`: grid origin, spacing, height range, and the texture families with their texture file names.
  - `<out_prefix>_textures/`: the families' textures as PNG.
  - `<out_prefix>_preview.png` (shaded relief) and `<out_prefix>_ground_preview.png` (relief tinted by each family's look, its first texture's average color, and blue where water stands; the game's minimap), both north up. `ground-preview` redraws the latter from a bake as it stands (its `.r32`, `.shaders` and `.json`), without baking.
  - `<out_prefix>.water`, if the terrain has water: its water tables, a line each: name, surface height, point count, the outline's x z pairs in game space, then its texture (its Galaxies water shader's main texture, written to `<out_prefix>_textures/`) and meters per repeat. A table is the header's global water table or a polygon or rectangle boundary's local one (decoded from Naboo's file: after the boundary's feathering, BPOL 0005 has enabled, height, shader size and shader; BREC 0003 enabled, a water type, height, shader size and shader). `core::load_bake` reads them; `export-water` writes just this file, without baking.

  With `--snapshot`, compares the baked heights against the world snapshot's placed objects. Example, 4 km around Mos Eisley at 4 m:

  ```powershell
  swgtool bake-terrain E:\swg_te\extracted\Star_Wars_files game\imported_assets\terrain\tatooine_mos_eisley `
    --trn terrain/tatooine.trn --center 3500 -4800 --samples 1025 --spacing 4 --snapshot snapshot/tatooine.ws
  ```

  The fractal noise is Galaxies' own (seeded random numbers, gradient noise, its octave combinations; `swg/terrain.h`, `Fractal`), so the bake matches the snapshot's objects across the planet, not only on flattened ground. What was inferred rather than read from the files or Galaxies' code is marked ASSUMPTION in `swg/terrain.h`.

  With `--pad-ramps <degrees>`, ground beside a building pad (a layer under 400 m across that flattens) is ramped up or down to it, no steeper than that slope, out to 60 m: Galaxies' pads meet its ground about level, but the stand-in noise the bakes used before Galaxies' own could leave one on a ledge (Bestine's Imperial outpost had a 52-64 degree climb to its gate). It ramps only land within 24 m of the pad's height (in full within 12 m), as the land lies over 5 x 5 samples, so mesas and valleys beside a town stay; other pads' flat tops and roads' beds keep their heights; where pads of different heights are too close for the slope, the ground goes halfway. The log gives the pads, samples moved, and samples moved part way (`swg/terrain.h`, `PadRamps`). Check a planet against the snapshot before turning it on: with Galaxies' noise it no longer brings Tatooine's objects closer to the ground. `rebuild_imported_assets.py` uses it on the planets in `PAD_RAMP_PLANETS` (none now).

  With `--fit-objects <path.ws>`, the bake is brought to the ground the snapshot's placed objects stand on, where the stand-in noise used before put it elsewhere: Kor Vella's mesa holed down to 5 m under buildings at 84-86 m, Tyrena's west side in a valley 23 m under its walls, a hill 50-80 m over Nym's Stronghold's walls, a ridge over Deeja Peak's walkway to its shuttleport. An object counts only among others (3 within 16 m) and within 3 m of their median height, so a flagpole on a tower, plates on a table or a pier in a canyon tell nothing; effects, waterfalls, cave walls, wreckage, rocks and lake stilts are left out by name. Where objects count, the ground's height is a plane through them (weighted within 24 m): ground within 1 m of it stays, ground 3 m or more off is brought to it - as far as the objects round it stand off the bake themselves, so a terraced town's plaza they stand on keeps its height over the street beside it - and land beside what moved is ramped at 35 degrees, out to 80 m. Spans (bridges, walkways) carry their walked decks (their floors' triangles): ground under a deck is cut to 0.3 m beneath it, its banks at 70 degrees, if another span lies within 40 m and 4 m of its height (a lone piece is left out); ahead of a chain's free end the cut rises from the deck at 35 degrees, as wide as the deck, 40 m out, so the way off it climbs to the ground beyond (Deeja Peak's walkway ends 20 m under its plaza's corner), and the ground there is raised to the deck, level for 8 m (or as far as the ground ahead, within the 40 m, comes back up to it) and then falling away (and to the sides) at 35 degrees, so the deck lands on ground (the same walkway's other end stops 30 m short of its shuttleport's pad, over a dip in the noise). The log gives the objects and spans counted, the free ends, and the samples raised, lowered, raised to free ends, cut and ramped (`swg/terrain.h`, `ObjectFit`); check the snapshot line (`--snapshot`) before and after. `rebuild_imported_assets.py` uses it on the planets in `FIT_OBJECT_PLANETS` (none now: with Galaxies' noise the bake meets the objects, and the fit raised the ground up to 55 m under Corellia's bridges).

  With `--trails <hub.ini>` (it repeats), ground is laid level or cut into a way up where a place we put people at needs it: a level pad for what we place in the mountains (Dathomir's Quarantine Zone camps, IG-88's compound on Lok), or a way up where the ground walls a place in. Each `[trail]` section of the file (a town's hub file, a Legacy sites file) gives `Points = x z[ y], ...` (Galaxies x z, comma-separated; a height pins the trail there, else it follows the ground; between two points given heights it runs straight from one to the other, a causeway, or with the same height at both ends, a level pad) and `Width` (6 m by default). Along the line the ground is brought to a profile no steeper than 30 degrees, level across a bed as wide as the trail, and the land beside is banked at 35 degrees out to 60 m, so the trail neither climbs a cliff nor runs in a trench too steep to step out of. Trails are laid after `--fit-objects`. The log gives the trails laid, the samples on their beds and the samples banked (`swg/terrain.h`, `lay_trails`). `rebuild_imported_assets.py` passes each of a planet's hub files (its towns', its Legacy sites', its landmarks') that has a `[trail]` section.

- **terrain-trace**: print every layer and affector that touches one point, in order, with the layer's amount there and the resulting height and ground texture. For working out what the rules do, e.g. `--trn terrain/tatooine.trn --at 3550 -4780` (central Mos Eisley).

- **export-building**: export a portalized building (`.pob`) to `<name>.gltf` with one node per cell. Each cell holds its render mesh plus two collision meshes without materials: `<cell>_floor` (walkable triangles from the cell's `.flr`) and `<cell>_walls` (3 m quads rising from the floor's uncrossable edges). The `<name>.json` sidecar lists the portal polygons and, per cell, its portal links, door styles, and lights. Cell meshes may be meshes, LOD lists, component appearances, or redirects (`.msh`, `.lod`, `.cmp`, `.apt`). Example, the Mos Eisley cantina:

  ```powershell
  swgtool export-building E:\swg_te\extracted\Star_Wars_files game\imported_assets\buildings\thm_tato_cantina `
    --pob appearance/thm_tato_cantina.pob --name thm_tato_cantina
  ```

  It also writes `<name>.collision`: the floor triangles and walls again, in a compact binary for `core::World` (the game server and clients' movement). Its format belongs to `core/` (`swbfo/core/world.h`).

  Not handled yet: doors and the objects placed inside cells.
- **pob-check**: parse every building and floor, and load every cell mesh. On the Total Experience set: 223 buildings (2,669 cells, 12,617 lights) and 3,896 floors load. 93 files are deleted by later patches (shipped empty), and 3 buildings use an older layout (`PRTO 0001`) that isn't supported.
- **extract**: write one file out of the archives as stored, for looking into a format. Only to gitignored places.
- **datatable**: print a datatable (`DTII`): its columns with their types, then a row per line, those containing `--match` text only.
- **snapshot**: list a world snapshot's top-level objects (id, position, yaw in degrees, number of objects inside, template), filtered by template substring and/or distance. For example, `--match cantina` finds the Mos Eisley cantina at (3432.35, 5.00, -4818.13), yaw 38.09. A building's object template names its `.pob` (`portalLayoutFilename`). `--inside <id>` lists what's inside an object instead, with the cell it's in: a building holds its cells, a cell its furniture.

- **export-city**: export a city: the objects the world snapshot places within `--radius` of `--center` (buildings, walls, props, terminals), next to the terrain bake it stands on. Each object's template names its look (`appearanceFilename`, or `portalLayoutFilename` for a building), set in it or in a template it derives from. It writes:
  - `<bake_prefix>_city/`: a glTF per model with its textures (a customizable shader's colors baked at their defaults: a base color, or a two-color one's texture as `<material>.hue.png`). Buildings as `export-building` writes them (every cell, its lights and sidecar); the rest as their appearance's most detailed mesh.
  - `<bake_prefix>.objects.json`: each object's model, position and rotation in game space (bf2tool's map objects' format), buildings and the hub's war terminals marked. A building's furniture (what the snapshot puts in its cells) follows it, with the cell whose lights light it; and its doors, one per doorway naming a door style (`datatables/appearance/door_style.iff`: the door's model, how far it slides, how fast, and how near someone must come), placed at the doorway's hardpoint.
  - `<bake_prefix>.holes`: where the buildings' rooms are (every cell's floor but the outside's), on a 25 cm grid: there's no terrain there (`core::TerrainHoles`), as in Galaxies a room has none; the cantina's main room is a meter under the street. Taken away under the walked floors (`.flr`); hidden, drawn away only, where the terrain stands above a drawn floor (the cell's render mesh, facing up: it reaches the walls, where the walked floor stops short) or above part of a cell a floor covers, so it doesn't show along a sunken room's walls.
  - `<bake_prefix>.collision`: what stops characters and shots, in the map collision format `core::World` loads next to a bake (so the hub's server and clients collide with the city with nothing else to load): each model's collision extent (its collision mesh, boxes, cylinders; composite and detail extents), the floors it names (roofs, stairs, a building's every cell), facing up, and walls where a floor can't be left, facing both ways.

  With `--hub`, the hub's war terminals stand in the city too, on the terrain: each `[recruiter]` with a `Template` (an object template) and `Yaw`; so do its `[service]`s and `[vendor]`s with a `Template` (what Galaxies' servers spawned: Naboo's banks' terminals), at their `Height` if they give one, marked `"hub": true`. The people of the hub file's `Town =` files are exported with its own. And its people (`[npc]` and `[crowd]` templates) are exported to `<bake_prefix>_city/people/`, a character each (as `export-character --template`) with Galaxies' clips `walk` (a woman's walk for a female body), `idle` and `sit`. A creature's clips are named by its skeleton (`bantha_loc_walk.ans`): its walk, standing breathe, and for `sit` its kneel (else its lie: a bantha lies on its side). The log gives a creature's collision radius (its creature template's `collisionRadius`), for the hub file's `[npc]` `Radius`. The creatures it places (a skeletal appearance: rontos, saddled dewbacks) are exported as people are, into `people/`, marked `"creature": true`, each a solid upright prism: its template's collision radius and height, or (a static creature's template gives none) its meshes' bind-pose bounds, half the narrower width and the height. The client draws them breathing (their idle, looped). Its particle effects (`.prt`: PEFT, emitter groups of emitters) are described in `particles/<name>.json` (`swg/particle_export.h`), their textures beside them, and listed `"particles": true`; the client draws each emitter as a `CPUParticles3D` (`game/rendering/swg_particles.gd`). Read from the effects, not documented (ASSUMPTION, `swg/particle_effect.h`): an emitter's 16 waveforms (four floats a point: when, the value, how far it randomly falls below and rises above) in a fixed order, the 7th its radius, 9th spread, 10th rate, 11th speed, 15th lifetime, 16th gravity (below 0: rising); its particle's color ramp, alpha and speed over its life, its quad's size; its texture as a sprite sheet (frames, grid, frames a second). Sound markers (`pt_sound*`, a note in Galaxies' tools) aren't drawn. Mos Eisley, 700 m around its middle (2,663 objects: 900 of them furniture, 140 doors; 314 models, 93,886 collision triangles, in 10 seconds):

  ```powershell
  swgtool export-city E:\swg_te\extracted\Star_Wars_files game\imported_assets\terrain\tatooine_mos_eisley `
    --snapshot snapshot/tatooine.ws --center 3500 -4800 --radius 700 --hub game\hubs\mos_eisley.ini
  ```

  A whole planet's towns go into one export on the planet's bake (Stage 13): `--area <name> <x> <z> <radius>` once per town instead of `--center`/`--radius`, and `--hub` once per town file (each one's terminals and people). The rooms' terrain holes are written as a patch per town (`core::save_terrain_hole_patches`), since one grid spanning towns kilometers apart would be gigabytes. Tatooine's seven towns, centers and radii from the snapshot's building clusters (12,889 objects: 5,374 furniture, 861 doors; 580 models, 406,042 collision triangles, 20 MB of holes, in 35 seconds):

  ```powershell
  swgtool export-city E:\swg_te\extracted\Star_Wars_files game\imported_assets\terrain\tatooine `
    --snapshot snapshot/tatooine.ws `
    --area "Mos Eisley" 3500 -4800 700 --area Anchorhead 75.2 -5351.5 280 --area Bestine -1167.7 -3673.8 380 `
    --area "Mos Espa" -2922.4 2236.7 430 --area "Mos Entha" 1462.3 3167.1 420 --area "Mos Taike" 3849.8 2339.3 180 `
    --area Wayfar -5163.5 -6555.5 180 `
    --hub game\hubs\mos_eisley.ini --hub game\hubs\anchorhead.ini --hub game\hubs\bestine.ini `
    --hub game\hubs\mos_espa.ini --hub game\hubs\mos_entha.ini --hub game\hubs\mos_taike.ini --hub game\hubs\wayfar.ini
  ```

Supported archives: TRE `0005` (retail discs) and plain `0006`. SWG Restoration's `0006` archives encrypt their file data and are reported as unsupported. We don't decrypt them.

## bf2tool

```
bf2tool tree <file.lvl> [--depth <n>]
bf2tool list <file.lvl> <tag>
bf2tool check <dir>
bf2tool skeleton <file.lvl> <bank>
bf2tool anims <file.lvl> <bank> [name...]
bf2tool combos <side.lvl> [combo]
bf2tool saber-clips <_lvl_pc dir> <side> <bank>
bf2tool export-combos <_lvl_pc dir> <out dir>
bf2tool odf <file.lvl> [class]
bf2tool export-loadout <_lvl_pc dir> <side> <soldier class> -o <loadout.ini> [--items <dir>]
bf2tool export-weapon <_lvl_pc dir> <side> <weapon class> -o <imported_assets dir>
bf2tool export-map <_lvl_pc dir> <map> -o <out dir> [--mode conquest|assault|ctf|1flag|deathmatch|xl] [--layer <sublevel>] [--skip <layer>]...
                   [--death <region>]... [--open <object>]... [--team <post>=<n>]... [--disable <barrier>]...
                   [--drop-boundary <path>]... [--set <object>.<property>=<value>]...
                   [--flag <object>=<0|1|2>]... [--flag-capture <region>=<1|2>]... [--drawn-walls <model>]...
bf2tool export-hud <_lvl_pc dir> -o <out dir>
bf2tool export-loadscreens <_lvl_pc dir> -o <out dir>
bf2tool export-effects <_lvl_pc dir> -o <out dir> [--map <map>]...
bf2tool export-audio <_lvl_pc dir> -o <out dir>
```

Battlefront II munged files (`.lvl`) are `ucfb` chunk trees: `lvl_` sub-levels holding models (`modl`), textures (`tex_`), skeletons (`skel`), animations (`zaa_`/`zaf_`), entity classes (`entc`/`ordc`/`wpnc`/`expc`), and more.

- **tree**: print the chunk tree with sizes and `NAME`s, to `--depth` levels (default 3).
- **list**: print the size and name of every chunk with a given tag, e.g. `bf2tool list side\rep.lvl modl`.
- **check**: parse every `.lvl` under `<dir>` and count content chunk types. On the Steam install, all 191 files (4.7 GB) parse with no failures.
- **skeleton**: print an animation bank's skeleton (`zaf_`) with rest world positions, e.g. `bf2tool skeleton ingame.lvl human_0`.
- **anims**: list an animation bank's clips (`zaa_`): name hash, frames, bones. Names given on the command line are matched by hash, e.g. `bf2tool anims ingame.lvl human_0 human_rifle_stand_runforward`.
- **combos**: a side file's melee combos (`comb` chunks, `bf2/combo.h`) written back in Battlefront's .combo syntax: `State`s, the clip each plays, `Transition`s on buttons and postures, `Attack`s with their damage frames, `Deflect`s. Each is named by the saber whose `ComboAnimationBank` names it ("human_sabre melee imp_hero_darthvader": bank, weapon set, combo), found in the same sub-level. The side files hold 11: Luke, Vader, the Emperor, Mace Windu, Aayla Secura, Obi-Wan (Anakin's too), Ki-Adi-Mundi, Yoda, Darth Maul, Count Dooku and Grievous.
- **saber-clips**: a saber bank's clips (`human_sabre`, `human_doublesabre`, a hero's: `vader`, `yoda`...) by name, found by hashing what every side file's combos play and the soldier postures and moves (`bf2::saber_clip_candidates`): `<bank>_<clip>_full` for the two base banks, `<hero>_sabre_<clip>_full` for a hero's (`vader_sabre_stand_attack1a_full`, which overrides `human_sabre`'s). 35 of human_sabre's 39 are named, 19 of human_doublesabre's 23, all of Vader's 15.
- **export-combos**: every side file's combos as `<out dir>/<combo>.combo` (`game/imported_assets/combos`; `<combo>.<bank>.combo` for a bank other than human_sabre), each once by name and bank, the first side to have one winning (a combo differs between side files: cis.lvl's Maul has a held third hit jed.lvl's double-saber Maul hasn't). Each file first lists the clips it plays, `ClipFrames("stand_attack1a", 31, "vader_sabre_stand_attack1a_full")`: the clip, its length in frames and the name it plays as, from the hero's own bank (the other bank in its sub-level: `vader`) where it has one, else the base bank's, else human_sabre's. An `_upper`/`_lower` pair is one clip played in halves (the legs may walk while the arms swing); only the whole is in the banks. `core/melee_combo.h` reads these files.
- **odf**: list a file's ODF classes (munged into `entc`/`ordc`/`wpnc`/`expc` chunks: a `TYPE` name, a `BASE` parent, and `PROP` entries of a 32-bit FNV-1a hash of the lowercase property name plus a string value), or print one class's properties. Names are resolved from a list of documented ODF keys; unknown ones print as hashes.
- **export-loadout**: write a Battlefront soldier's kit as a test loadout. Each weapon becomes an item file (`core::load_weapon`) in `--items` (default: `items` beside the loadout's folder), and the loadout file (`core::load_loadout`) names them: the first two primary weapons as the primary and the sidearm, the first grenade (Battlefront's weapon channel 1) as the secondary. Inheritance is resolved across `side/<side>.lvl` and `ingame.lvl`. The soldier's own health and speed aren't exported: characters have no classes, and their statistics come from their gear. Supported: cannons firing bolts or bullets (including shotguns' pellets per shot), launchers firing missiles, and grenades (thrown or lobbed, like mortars). Each weapon's ordnance and explosion are followed, and its spare ammo (`WeaponAmmo`) is kept. Mines, detpacks, turrets, droids, buffs and flamethrowers are skipped and listed. The output is game data from your install: write it to `game/imported_assets/`. Example, the Imperial rifleman's kit:

  ```powershell
  bf2tool export-loadout "<Battlefront>\GameData\Data\_lvl_pc" imp imp_inf_rifleman -o game\imported_assets\loadouts\imp_inf_rifleman.ini
  ```

  Then pass it to the server and clients with `--loadout`. The battlefield `game/battlefields/mos_eisley_outskirts.ini` uses nine kits; export them all with:

  ```powershell
  foreach ($side in "imp", "all") { foreach ($class in "rifleman", "rocketeer", "sniper", "engineer", "officer") {
    bf2tool export-loadout "<Battlefront>\GameData\Data\_lvl_pc" $side "$($side)_inf_$class" -o "game\imported_assets\loadouts\$($side)_inf_$class.ini" } }
  ```

  (The Rebel officer's kit has no supported weapons, so it fails and isn't used. Weapons shared between kits, like pistols and thermal detonators, are one item each: the last kit exported sets their spare ammo.)

  The Clone Wars battlefields (`game/battlefields/geonosis.ini`) use the Republic's and the Separatists' kits:

  ```powershell
  foreach ($class in "ep2_rifleman", "ep2_rocketeer", "ep2_sniper", "ep2_engineer", "ep3_officer", "ep2_jettrooper") {
    bf2tool export-loadout "<Battlefront>\GameData\Data\_lvl_pc" rep "rep_inf_$class" -o "game\imported_assets\loadouts\rep_inf_$class.ini" }
  foreach ($class in "rifleman", "rocketeer", "sniper", "engineer", "officer") {
    bf2tool export-loadout "<Battlefront>\GameData\Data\_lvl_pc" cis "cis_inf_$class" -o "game\imported_assets\loadouts\cis_inf_$class.ini" }
  ```

- **export-weapon**: write one Battlefront weapon (`<side>_weap_<name>`, resolved across `side/<side>.lvl` and `ingame.lvl`) as `items/<class>.ini`, the file a catalog item's `Bf2Base` or `Bf2Weapon` names, and its models (held, and the ordnance it fires or puts down) as glTFs in `weapons/bf2/`, a model's `hp_fire` as its muzzle (`Model`, `OrdnanceModel`). Besides what `export-loadout` writes: bursts (`SalvoCount`, `SalvoDelay`), charging (`MaxPressedTime`, a charged spread's most pellets), lock-on (`LockOnRange`, `TurnRate`; `Guided` for remote rockets), and cones (`ConeLength`, `ConeAngle`, `MaxTargets`, the arc casters). What the game doesn't fire as such (mines, detpacks, droids, dispensers, cutters) gets only its name and models (`Projectile = none`); its item says what it does (`Gadget =`). `rebuild_imported_assets.py` runs it for every weapon the catalog names. Example, the Jawa arccaster:

  ```
  bf2tool export-weapon "<Battlefront>\GameData\Data\_lvl_pc" des tat_weap_inf_jawa_arccaster -o game\imported_assets
  ```

- **export-map**: write a Battlefront II map (`<map>.lvl`, e.g. `dag1`) for the game. Out come:
  - its terrain as a heightfield bake (`<map>.r32`/`.json`, the format `swgtool bake-terrain` writes), with its texture layers (`terrain_layers`: texture and tiling), their weights (`<map>.splat0.png`: RGBA = four layers' weights per sample), its baked lighting (`<map>.light.png`), the sky (`sky_domes`: the dome and the models drawn with it, in order, each with its Offset, MovementScale and RotationSpeed), fog (`fog`: whether the sky gives a fog color; Utapau's doesn't, and has none), fog cloud and lights (`environment`: the sun, the second global light where the map names one, lamps), and its water (`water`: each layer's height and its surface as rectangles in game space, with the look: textures, animated normal maps, colors, fresnel);
  - every object's placement in game space and its model (`<map>.objects.json`, models in `models/` as glTF in game space, textures in `textures/` as PNG). Models come from the map's file, then `ingame.lvl` for shared props like command posts;
  - every object's collision, placed, as one triangle file (`<map>.collision`, `core::MapCollision`), each triangle marked for what it stops: characters, shots and/or vehicles (collision file version 3; in an older file vehicles meet what characters do). The server and clients load it next to the bake. A capital ship's hangar shield (`VehicleCollision = CLEAR`) stops soldiers but not starfighters;
  - a game mode's command posts as a map file for battlefields (`<map>_conquest.ini`: starting teams, capture regions, spawn points and the post object's place, `Console = `), the map's damage regions (`DamageRegion = <health a second>`, a shape and `vehicles <health a second>`: Battlefront's "damageregion" class, damagerate times personscale for soldiers on foot and times vehiclescale for vehicles, whose crews it spares; Mustafar's lava, and Polis Massa's vacuum, which names no vehiclescale), with the map's AI barriers that stop soldiers (`Barrier = `, four corners), which bots avoid where they can.

  A map without terrain (aboard Tantive IV: its `tern` chunk is just a name) gets a flat stand-in ground 60 m under its lowest object, square around everything, marked `hidden` in the json (the client doesn't draw it), with a death region over it in the map file for whoever falls off. On every map, soldiers die more than 2.5 m under a water surface (a death region under each stretch of water, down to the stand-in or under the terrain): they can't swim in Battlefront. Shallower is waded: Yavin's river (a spawn point on its bed is 2 m under), Jabba's rancor pit's pool; Kamino's sea, Naboo's canals and Felucia's pond are deeper.

  Other game modes' layers are left out, and so is any `--skip` layer, e.g. the other era's props. What the mode's mission script changes comes as options, read off the script (compiled Lua 5.0 in `mission.lvl`, its numbers 4-byte floats): `--death <region>` for each `AddDeathRegion`, `--open <object>` for each `KillObject` (left out, and a command post with it; also objects fought open, Kashyyyk's barricades), `--team <post>=<n>` for each `SetObjectTeam` and `--disable <barrier>` for each `DisableBarriers`. `--drop-boundary <path>` leaves a boundary path out: the Death Star's cuts through the station's south end, where two of its posts are; sealed, with its falls death regions, it needs none. `--drawn-walls <model>` adds the walls a model draws (its faces steeper than 60 degrees, not glowing or light ones) to the map's collision, stopping soldiers only: Battlefront's own collision leaves some out, and soldiers walked through them off the map (Tantive IV's escape pods and its front deck's outer corners, bug report 75). `--set <object>.<property>=<value>` for each `SetProperty` on an object: Kamino's script locks some of its pod rooms' doors (`IsLocked`: those are kept shut, their collision the map's), and names CP2's spawn path and capture region. Hoth's conquest, for one, hands CP3 and CP6 to the Empire (on Hoth, team 1), removes CP7 and turns off the walkers' and bombers' barriers; `game/battlefields/hoth.ini` has its command line. Game data from your install: write it to `game/imported_assets/maps/`. Dagobah:

  ```powershell
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" dag1 -o game\imported_assets\maps\dag1 --skip dag1_gunship
  ```

  Then `swbfo_server --battlefield game/battlefields/dagobah.ini --bots 12` runs a match on it, and `net_demo.gd -- imported_assets/maps/dag1/dag1 ...` draws it.

  **Other game modes (Stage 11).** `--mode ctf|1flag|deathmatch|xl` with `--layer <sublevel>` (the name the mode's mission script passes to `ReadDataFile` after the map's lvl: `kamino1_1CTF`, `hoth_XL`, `kas2_tdm`; matched by its hash, FNV-1a over `c | 0x20`) exports that mode's layer: its own command posts (in flag and Deathmatch layers, Battlefront's Hunt, spawn-only `com_bldg_controlzone_ctf` posts: a spawn path and a team, no capture region; written at the post itself, not at a region a script points them at), vehicle spawns and death regions. A flag mode's flags come from the script's `ObjectiveCTF` / `ObjectiveOneFlagCTF` tables as `--flag <object>=<owner>` (0 neutral, 1, 2) and `--flag-capture <region>=<team>` (the side that scores there), written as `Flag = <owner> x y z` and `FlagCapture = <team> <shape> x y z sx sy sz` and 9 rotation numbers. In two-flag CTF flag N is team N's, and its home region is where team N scores. Only the mode's map file is wanted: export into a scratch folder and copy `<map>_<mode>.ini` next to the map's conquest export (`game/imported_assets/maps/<map>/`). A battlefield file offers the mode with `Mode = <mode> <map file>` (`core::load_battlefield`: the mode's posts, vehicle spawns and flags over the conquest map's; everything else stays the conquest export's). The commands, read off the Galactic Civil War script where there is one, else the Clone Wars one (the two agree on everything but death regions' case on Coruscant and eight barriers on Polis Massa; posts' teams are numbers, the same in both eras):

  ```powershell
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" cor1 -o <scratch>\cor1 --mode ctf --death Death --death Death1 --death Death2 --death Death3 --death Death4 --set LibCase1.MaxHealth=1000 --set LibCase2.MaxHealth=1000 --set LibCase3.MaxHealth=1000 --set LibCase4.MaxHealth=1000 --set LibCase5.MaxHealth=1000 --set LibCase6.MaxHealth=1000 --set LibCase7.MaxHealth=1000 --set LibCase8.MaxHealth=1000 --set LibCase9.MaxHealth=1000 --set LibCase10.MaxHealth=1000 --set LibCase11.MaxHealth=1000 --set LibCase12.MaxHealth=1000 --set LibCase13.MaxHealth=1000 --set LibCase14.MaxHealth=1000 --disable SideDoor1 --disable MainLibraryDoors --disable SideDoor2 --disable SIdeDoor3 --disable ComputerRoomDoor1 --disable StarChamberDoor1 --disable StarChamberDoor2 --disable WarRoomDoor1 --disable WarRoomDoor2 --disable WarRoomDoor3 --flag flag1=1 --flag-capture Team1FlagCapture=1 --flag flag2=2 --flag-capture Team2FlagCapture=2 --layer cor1_CTF --death DeathRegion1
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" dag1 -o <scratch>\dag1 --mode ctf --team flag2_effect=2 --team flag1_effect=1 --flag ctf_flag1=1 --flag-capture flag1_home=1 --flag ctf_flag2=2 --flag-capture flag2_home=2 --layer dag1_ctf
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" geo1 -o <scratch>\geo1 --mode ctf --flag flag1=1 --flag-capture flag1_home=1 --flag flag2=2 --flag-capture flag2_home=2 --death deathregion --death deathregion2 --death deathregion3 --death deathregion4 --death deathregion5 --layer geo1_ctf
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" kas2 -o <scratch>\kas2 --mode ctf --flag flag1=1 --flag-capture flag1_home=1 --flag flag2=2 --flag-capture flag2_home=2 --disable disableme --set woodl.MaxHealth=15000 --set woodr.MaxHealth=15000 --set woodc.MaxHealth=15000 --set gatepanel.MaxHealth=1000 --set gatepanel.MaxHealth=2200 --disable seawalldoor1 --disable vehicleblocker --disable woodl --set woodl.MaxHealth=1800 --disable woodc --set woodc.MaxHealth=1800 --disable woodr --set woodr.MaxHealth=1800 --layer kas2_tdm
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" mus1 -o <scratch>\mus1 --mode ctf --disable 1 --disable BALCONEY --disable bALCONEY2 --disable hallway_f --disable hackdoor --disable outside --flag FLAG1=1 --flag-capture FLAG1_HOME=1 --flag FLAG2=2 --flag-capture FLAG2_HOME=2 --disable Bridge --layer mus1_ctf
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" myg1 -o <scratch>\myg1 --mode ctf --disable corebar1 --disable corebar2 --disable corebar3 --disable shield_01 --disable shield_02 --disable shield_03 --disable corebar4 --disable dropship --disable coresh1 --flag flag1=1 --flag-capture flag1_home=1 --flag flag2=2 --flag-capture flag2_home=2 --disable shield_ --layer myg1_ctf --death deathregion
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" nab2 -o <scratch>\nab2 --mode ctf --disable camveh --disable turbar1 --disable turbar2 --disable turbar3 --disable cambar1 --disable cambar2 --disable cambar3 --flag flag1=1 --flag-capture FlagHome1=1 --flag flag2=2 --flag-capture FlagHome2=2 --layer naboo2_CTF --death Waterfall
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" pol1 -o <scratch>\pol1 --mode ctf --disable Barrier300 --disable Barrier337 --disable Barrier338 --disable Barrier339 --disable Barrier340 --disable Barrier341 --disable Barrier336 --disable Barrier313 --flag flag1=1 --flag-capture Team1FlagCapture=1 --flag flag2=2 --flag-capture Team2FlagCapture=2 --layer pol1_CTF --death deathregion1
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" tat2 -o <scratch>\tat2 --mode ctf --flag ctf_flag1=1 --flag-capture flag1_home=1 --flag ctf_flag2=2 --flag-capture flag2_home=2 --open CP1 --open CP2 --open CP3 --open CP4 --open CP5 --open CP6 --open CP7 --open CP8 --layer tat2_ctf
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" dea1 -o <scratch>\dea1 --mode 1flag --set Dr-LeftMain.IsLocked=1 --set dea1_prop_door_blast0.IsLocked=1 --disable start_room_barrier --disable dr_left --disable circle_bar1 --disable circle_bar2 --disable BridgeBarrier --disable Barrier222 --death deathregion --layer dea1_CTF-SingleFlag --death DeathRegion01 --death DeathRegion02 --death DeathRegion03 --death DeathRegion04 --death DeathRegion05 --flag flag=0 --flag-capture Team2Cap=1 --flag-capture Team1Cap=2
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" end1 -o <scratch>\end1 --mode 1flag --layer end1_1flag --death deathregion --flag flag=0 --flag-capture team1_capture=1 --flag-capture team2_capture=2
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" fel1 -o <scratch>\fel1 --mode 1flag --layer fel1_1ctf --flag flag=0 --flag-capture flag_capture1=1 --flag-capture flag_capture2=2
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" hot1 -o <scratch>\hot1 --mode 1flag --death fall --open CP7OBJ --open shieldgen --open hangarcp --open enemyspawn --open enemyspawn2 --open echoback2 --open echoback1 --open shield --disable conquestbar --disable bombbar --layer hoth_ctf --death Death --flag flag=0 --flag-capture Team2Capture=1 --flag-capture Team1Capture=2
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" kam1 -o <scratch>\kam1 --mode 1flag --open cp2 --open cp1 --team cp11=2 --team cp22=1 --set cp22.SpawnPath=NEW --set cp22.CaptureRegion=death --set cp11.CaptureRegion=death --open cp3 --open CP4 --open CP5 --team cp6=2 --team cp7=1 --set Kam_Bldg_Podroom_Door33.IsLocked=1 --set Kam_Bldg_Podroom_Door32.IsLocked=1 --set Kam_Bldg_Podroom_Door34.IsLocked=1 --set Kam_Bldg_Podroom_Door35.IsLocked=1 --set Kam_Bldg_Podroom_Door27.IsLocked=0 --set Kam_Bldg_Podroom_Door28.IsLocked=1 --set Kam_Bldg_Podroom_Door36.IsLocked=1 --set Kam_Bldg_Podroom_Door20.IsLocked=0 --disable frog --disable close --disable open --disable FRONTDOOR2-3 --disable FRONTDOOR2-1 --disable FRONTDOOR2-2 --disable FRONTDOOR1-3 --disable FRONTDOOR1-1 --disable FRONTDOOR1-2 --layer KAMINO1_1ctf --death deathregion --flag flag=0 --flag-capture lag_capture2=1 --flag-capture lag_capture1=2
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" tan1 -o <scratch>\tan1 --mode 1flag --death turbinedeath --disable barracks --open blastdoor --disable liea --layer tan1_1flag --flag flag=0 --flag-capture 1flag_team1_capture=1 --flag-capture 1flag_team2_capture=2
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" tat3 -o <scratch>\tat3 --mode 1flag --layer tat3_1flag --flag 1flag_flag=0 --flag-capture 1flag_capture1=1 --flag-capture 1flag_capture2=2
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" uta1 -o <scratch>\uta1 --mode 1flag --disable Barrier445 --layer uta1_1flag --death deathregion --flag flag=0 --flag-capture Flag_capture1=1 --flag-capture Flag_capture2=2
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" yav1 -o <scratch>\yav1 --mode 1flag --open TempleBlastDoor --disable StopTanks --death death1 --death death2 --death death3 --death death4 --death death5 --death death6 --death death7 --death death8 --layer Yavin1_CTF_CenterFlag --flag flag=0 --flag-capture Team1Capture=1 --flag-capture Team2Capture=2
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" end1 -o <scratch>\end1 --mode deathmatch --layer end1_hunt --death deathregion
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" geo1 -o <scratch>\geo1 --mode deathmatch --death deathregion --death deathregion2 --death deathregion3 --death deathregion4 --death deathregion5 --layer geo1_hunt
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" hot1 -o <scratch>\hot1 --mode deathmatch --death fall --disable conquestbar --disable bombbar --open CP7OBJ --open shieldgen --open hangarcp --open enemyspawn --open enemyspawn2 --open echoback2 --open echoback1 --open shield --layer hoth_hunt --death Death
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" kas2 -o <scratch>\kas2 --mode deathmatch --disable disableme --open ctfbase1 --open ctfbase2 --set woodl.MaxHealth=15000 --set woodr.MaxHealth=15000 --set woodc.MaxHealth=15000 --set gatepanel.MaxHealth=1000 --set gatepanel.MaxHealth=2200 --disable seawalldoor1 --disable vehicleblocker --disable woodl --set woodl.MaxHealth=1800 --disable woodc --set woodc.MaxHealth=1800 --disable woodr --set woodr.MaxHealth=1800 --layer kas2_hunt
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" nab2 -o <scratch>\nab2 --mode deathmatch --disable cambar1 --disable cambar2 --disable cambar3 --disable turbar1 --disable turbar2 --disable turbar3 --disable camveh --layer naboo2_hunt --death Waterfall
  bf2tool export-map "<Battlefront>\GameData\Data\_lvl_pc" tat2 -o <scratch>\tat2 --mode deathmatch --layer tat2_hunt
  ```

  **Clone Wars battlefields.** Battlefront II's Clone Wars conquest missions (`<map>c_con`) set up the same posts, regions, barriers and doors as the Galactic Civil War ones (`<map>g_con`), so one conquest export serves both; `game/battlefields/<map>_cw.ini` lists the Republic and the Separatists in the order the Clone Wars script numbers them (`SetupTeams`: on Coruscant, Kamino, Naboo, Polis Massa, Utapau and Yavin the Separatists are team 1). The Phase II clones' kits: `export-loadout <_lvl_pc> rep rep_inf_ep3_<class>` for rifleman, rocketeer, sniper, engineer and jettrooper (the officer's is `rep_inf_ep3_officer`).

  **Space Assault.** `--mode assault` exports a space map (`spa1` ... `spa9`, its sky from `spa_sky.lvl` picked by the map). Its rules come from its mission script (`spa<N>g_ass` or `spa<N>c_ass`), as options, all worked out by `tools/assets/space_assault.py`:
  - `--score-limit 180`.
  - `--extents`, `--fly-height <min>,<max>`, `--landing <region>` (the hangars) and `--death <region>`.
  - `--turret-mainframe <mainframe>=<turrets>` (LinkedTurrets).
  - `--shield <generator>=<objects>` (LinkedShields).
  - `--link <object>=<objects>` (LinkedDestroyables: destroying the one destroys the others).
  - `--system <object>=<owner team>:<kind>:<points>:<label>` for each critical system. Points come from ObjectiveSpaceAssault's `gSpaceAssaultSystems_template` for the side that scores it, and internal systems are worth 18. The shield generators (`shieldgen`) and turret mainframes (`autodefense`) are listed too, worth 0.

  A capital ship's turrets (`*_bldg_frigateturret`, `*_prop_shipturret`) live in the map's own level, so `export-vehicle` takes `spa/<map>` as their side.

  **Textures from the map.** `export-vehicle ... --map <map>` (repeatable) also reads `<map[0:3]>/<map>.lvl`, after the side file, for what the side file leaves out. For example, Mos Eisley's barge turret's `tat_skiff01` texture is only in `tat/tat2.lvl`. The rebuild script passes every map that places the vehicle.

  **Map turrets' yaw node.** A map turret's `TurretNodeName` node is exported without its rest turn, because Battlefront turns it to the aim itself. The barge turret's `aimer_01` rests half turned: kept, the barrel would point backward and the gunner's `hp_active_01` would hang in the air in front of the gun. A vehicle's gunner turret keeps its rest turn (the Imperial shuttle's tail gun rests facing back).

  **Tow cable.** `export-vehicle` keeps a seat whose weapon is a `towcableweapon` (the snowspeeder's rear gun, its harpoon written as a bolt) and marks it `TowCable = <LockOnRange> <LockTime>`: the server makes that gunner's shot harpoon an enemy AT-AT in reach (`core/src/server_tow.cpp`).

  **Beams.** A weapon firing Battlefront's `beam` ordnance (the dwarf spider droid's, the fighter tanks' turret lasers, the beam turrets', the gunships' ball turrets) is written as a bolt that reaches its ordnance's `Range` (500 m for `com_weap_veh_beam_ord`, not the weapon's `MaxRange` of 150, which stays as how far bots shoot it) in a tenth of a second, with `BeamTime` (the ordnance's `LifeSpan`): the client draws it whole from the gun to what it hit for that long (bug report 168). A `fatray` (the Geonosian turret's) is a fast bolt to the weapon's `MaxRange`, as before.

  **Its end.** `export-vehicle` writes how a vehicle is drawn as it's destroyed (`game/rendering/vehicles.gd`): `DeathSound`, its explosion's `ExplosionSound` and `ExplosionOffset` (an AT-ST's head), a walker's `FinalExplosionEffect`, `FinalExplosionSound` and `FinalExplosionOffset` (from `FinalExplosion`, as its `death01` fall ends), `DestroyedModel` (a turret's wreck, from `DestroyedGeometryName`), and a `[chunk]` per `ChunkSection`: its model (`ChunkGeometryName`, written next to the vehicle's, in the vehicle's space), `Speed`, `UpFactor`, `Omega`, `Trail` (`ChunkTrailEffect`), `TerrainEffect` (`ChunkTerrainEffect`), `Smoke` (`ChunkSmokeEffect`) and `SmokeAt` (its `ChunkSmokeNodeName` hardpoint). `export-effects` exports the chunks' smoke and landing bursts with the rest. `DeathAnimationExplosion` isn't written: none of the shipped walkers' names an explosion class in their levels. Galaxies' vehicles (`game/vehicles`) name client effects instead (`SwgExplosion`, `SwgDamageEffect`), which the rebuild's "vehicle effects" step exports with `swgtool export-effects` into `effects/swg_vehicles/`.

  **Wheels and treads.** Battlefront II doesn't turn a vehicle's wheels: it scrolls the texture of what a model node draws. `export-vehicle` writes a `[wheel]` per `WheelSection`: `Node` (its `WheelTexture`, which names a model node, not a texture), `Materials` (what that node draws: the segments hanging from it or skinned to it alone, else the texture named most like it, since the snail tank's tread segment is skinned to its body's root bone), and `VelocToU`, `VelocToV`, `OmegaToU`, `OmegaToV`: texture coordinates a second for each m/s ahead and each radian a second of turn (positive to the left). `game/rendering/vehicles.gd` scrolls the node's mesh, else those materials' surfaces, by the drawn model's speed and turn. Only two shipped vehicles have them: the Hailfire (`wheel_left` and `wheel_right`: U 0.4 a m/s, -1.1 and +1.1 a radian, so the hoops run against each other turning on the spot) and the snail tank (`cis_tank_tread_tracks`: V -0.833 a m/s). The AAT, the fighter tanks and the rest hover or walk.

  How the map is read (`bf2/level.h`): the terrain chunk (`tern`) gives the grid (cells, meters per cell), the texture layers (`LTEX`, tiling in `SCAL`) and 8x8-cell patches, row-major from the -x,-z corner. The grid is centred on the origin in x but lies one cell further along +z: placed so, the maps' path nodes stand on it (on Endor 187 of 219 within 10 cm, against 85 centred; the same one-cell shift on every map with terrain) and their posts, rocks and barriers sit on it. A patch's vertices carry the heights and baked light; its `INFO` lists the layers it uses (up to three), and a compressed copy of its vertices holds their weights in spare bytes (color alpha, normal w, position w, for the first, second and third listed layer). World layers (`wrld`, also inside the `lvl_` sublevels that hold game modes and era props) give object instances and regions (type, name, a 3x3 rotation and position, size, and hashed properties). `path` chunks are config records grouped by sublevel, and store z the other way around from the world layers; so do the lights (`lght`). `sky_` holds the fog and the sky dome.

  Water: the terrain chunk's `WATR` is a grid of square cells centred on the map, which may reach past the terrain: `INFO` (cells per side, an unknown 2, the cell size, half the grid's extent along x and z, an unknown 1), a `LAYR` per water layer (name, an unknown 10, height, U and V velocity, U and V repeat, RGBA color) and `WMAP` (4 bits per cell, two cells a byte, the first in the high nibble; rows along +z from the -x,-z corner). Dagobah's is 128 cells of 16 m. The grid's size, centring and nibble order were settled by matching Dagobah's wet cells to its swamp pools; heights agree with other maps' (Yavin's river at -72.5 m over terrain from -74.5). The map's world effects are `fx__` config records, `Effect("Water")` (main texture, animated normal map frames, refraction and reflection colors, fresnel) and `Effect("FogCloud")` (sprite texture, a ring's range, color, drift, height, size, count) among them.

  Models (`bf2/model.h`): a `modl` has segments, each with a material (flags: alpha-tested, transparent, double-sided, glowing, ...; up to four textures), Direct3D triangle strips, and vertex buffers in several layouts, plain and compressed (the plain ones are read). Strips keep Direct3D's winding, which glTF's matches in Battlefront's own space (the game's: nothing is mirrored). Skinned props (e.g. recharge droids) are drawn in their bind pose.

  Transforms (`XFRM`, in world layers, skeletons and primitives) store a 3x3 rotation as its three columns (the local axes), then a position. That was settled by fitting collision boxes to their models, the crashed X-wing to the ground, and the cave to the terrain's cut holes.

  Collision: a `coll` is a model's collision mesh, as vertices (`POSI`) and an AABB tree (`TREE`) whose leaves are convex polygons of vertex indices. A `prim` lists a model's primitives (box: half extents; cylinder: radius and full height along local y; each on a bone). A primitive's name flags what it stops: `p_-so-trunk` (or `p_so-collision`, Geonosis's hangar) stops soldiers and ordnance, and a name without flags (`p_cube`, `p_vehicle`) stops everything. ASSUMPTION: collision meshes stop all three. Unless the object's class says otherwise: `SoldierCollision`, `OrdnanceCollision` and `VehicleCollision` list what each meets (`CollisionMesh`, primitives' names, or `none`/`CLEAR`); a primitive flagged `v` only (`p_-v-wall`) stops vehicles only. Naboo's buildings list their boxes for vehicles and the mesh for soldiers and ordnance (CP1's spawn points are on a floor inside one's boxes); the invisible walls (`com_inv_col_*`) stop no ordnance. Doors (class `door`: Polis Massa's, Tantive IV's, Mustafar's, Kamino's, Jabba's palace's cells, the Death Star's; 77 of them) open as soldiers come. Their classes name their opening (`AnimationName`, a bank, and `Animation`, its clip: "open"), where it's triggered (`AnimationTrigger`: a hardpoint of the model and a radius, `hp_door 3`) and their sounds (`OpenSound`, `CloseSound`, `LockedSound`), names found by hashing candidates. A door's model is written with a node per bone and its clip as a glTF animation; the map file gets a `Door` line (its trigger, radius, the clip's length, and a box around its collision that stops ordnance) and its object in `objects.json` a `"door"` (its index and clip). Soldiers pass doors, so their collision is left out; the server opens them and a shut one stops shots (`core::Door`). A post's AllyPath (where its holder's friendly locals spawn) becomes `AllySpawnPoint = x z y` lines. Natives' loadouts come from their Battlefront side files like soldiers': `export-loadout <_lvl_pc> ewk ewk_inf_trooper` (and `geo geo_inf_geonosian`, `wok wok_inf_warrior`, `wok wok_inf_mechanic`). What a mission script does when an object is destroyed comes as options too: `--kill-plays <object>=<animation group>` (the group plays when it's destroyed and rewinds when it stands; the objects it moves get their collision at both ends, switched with it: Kashyyyk's gate, Mustafar's lava platform), `--kill-stops <object>=<group>` (a looping group paused while it's destroyed: Tantive IV's turbines), `--kill-removes <object>=<death region>` (the region only while it stands) and `--regen <object>=<health a second>` (it mends, and grows back once destroyed: Tantive IV's console); `--start-plays <group>` (what the group moves stands where it leaves it) and `--timed-death <region>=<first>,<on>,<off>` (a death region a timer turns on and off: the Death Star's compactor). A destroyed object's animation moves what it moves from its first keys (standing) to its last (destroyed), turning it too (angles about x, then y, then z: ASSUMPTION). A destructible's MaxHealth may come from `--set <object>.MaxHealth=` (Coruscant's script sets its shelves'). World animations: an `anim` is INFO (name, length, loop and local flags) then `POSK` and `ROTK` keys (time, x, y, z: rotations in radians, then an interpolation byte and two spline handles); an `anmg` is INFO (name, play at start) then `ANIM` (animation, object). Objects they move get `"animations"` in `objects.json` (keys in game space). Compiled mission scripts were read with their string and number constants (Lua 5.0, numbers 4-byte floats). What can be destroyed (class `destructablebuilding` with `MaxHealth`) gets a `Destructible` line (health, its collision's bounds, its explosion's Damage and radius, its name) and a `"destructible"` in `objects.json` (its index, wreck model and explosion effect); its collision triangles carry its part (`MapCollision::Triangle::part`, collision file version 2), and its wreck's (`DestroyedGeometryName`) the negative. Names found by hashing: `DestroyedGeometryName`, an explosion's `DamageRadius`, `PushRadius`, `ShakeRadius`, and the chunk and damage-effect properties (`ChunkGeometryName`, `ChunkSpeed`, `ChunkUpFactor`, `ChunkOmega`, `ChunkPhysics`, `ChunkTerrainEffect`, `ChunkTerrainCollisions`, `ChunkTrailEffect`, `DamageStartPercent`, `DamageStopPercent`, `DamageEffect`, `DamageEffectScale`, `DamageInheritVelocity`, `DamageAttachPoint`, `DamageEffectSound`). Textures (`tex_`) store each mip level in one or more Direct3D formats (DXT1/3/5, 32-, 16- and 8-bit); the best one decodable is used.

  AI data: a world layer's `BARR` chunks are barriers (`INFO`: `NAME`, `XFRM`, `SIZE` with half extents along local x and z, `FLAG` with the classes kept out: 1 soldiers, 2 hover, 4 small, 8 medium, 16 huge, 32 flyers). The `plan` chunk is the AI's hub graph: `INFO` (hub count, connection count, class count), `NODE` (per hub: a 16-byte name, position, radius, 8 connection slots, then per class a count of tables of one byte per hub) and `ARCS` (per connection: a 16-byte name, from and to hubs, class flags, 4 more bytes). Only barriers are exported; bots plan on their own grid.

- **export-hud**: write Battlefront II's HUD for the game's UI (`game/ui/bf2_hud.gd` draws it). Out comes `hud.json`: its layouts (`layouts`: `hudtransforms`, `1playerhud` ... `4playerhud`, each a tree of elements and properties), its fonts (`fonts`: glyph metrics, pages as PNG), its English strings (`strings`, by key hash) and the textures and models the layouts name (`textures/` as PNG, `models/` as glTF), plus `ingame.lvl`'s `powerupitem` models (dropped health, ammo, dual and energy canisters) and every texture in `common.lvl` (the menus' buttons, borders and icons). Game data from your install: write it to `game/imported_assets/hud/`:

  ```powershell
  bf2tool export-hud "<Battlefront>\GameData\Data\_lvl_pc" -o game\imported_assets\hud
  ```

- **export-loadscreens**: write Battlefront II's loading screens (`game/ui/loading_screen.gd` draws them). Every texture of `_lvl_pc\load\*.lvl` goes to `textures/` as PNG: each map's backdrops (`tat2.lvl`: `mos_1` ... `mos_4`; 16:9 art squeezed into a 1024 x 1024 texture's middle three quarters), `load.lvl`'s tip box (`loadtipsbox_pieces`, 12 x 12 pieces) and blinking `loading` light, `common.lvl`'s title backdrop (`loadscreen`). `loadscreens.json` lists each load file's backdrops (`maps`, by file stem) and holds `load.lvl`'s `load` config (`layout`, the HUD layouts' encoding): its `Map` records name each map's load file (`spa1` ... `spa9` all `load\spa`). The tips are core.lvl's strings (`level.common.tips.1` ... `54`, in `hud.json`). Game data from your install: write it to `game/imported_assets/loadscreens/`:

  ```powershell
  bf2tool export-loadscreens "<Battlefront>\GameData\Data\_lvl_pc" -o game\imported_assets\loadscreens
  ```

  How the HUD is read (`bf2/hud.h`): a `hud_` chunk in `ingame.lvl` is a tree of config records, as world effects are: keywords are hashes of their names, recovered by hashing candidate words (`Group`, `BarBitmap`, `BitmapRect`, `TextFont`, `FadeInTime`, ...; a few remain unknown). A record's values are floats or strings, a string's value being its offset to a block of NUL-terminated strings after the values: `Rect(0.088, 0.111, "Center", "Center", "Viewport")`. Fonts (`font` in `core.lvl`): `HEAD` gives the glyph count and line height, `FBOD` 24 bytes a glyph (character, page, advance, x offset, width, top and bottom rows, then u0 u1 v0 v1), `FTEX` the pages. Strings (`Locl`, one per language): entries of a key hash (FNV-1a of the dotted key, e.g. `common.victoryin`), a size and UTF-16 text.

  `export-map` also writes the health and ammo droids (class "powerupstation") into the map file (`Powerup = x y z radius delay health ammo`, from PowerupDelay, SoldierHealth, SoldierAmmo and Radius, 3 m where the class sets none) and with their objects (`powerup` in `<map>.objects.json`: also IdleRotateSpeed, IdleWaitTime, IdleWobbleFactor and the map icon), for drawing.

  `export-map` also writes each command post's hologram with its object (`hologram` in `<map>.objects.json`): the insignia models per side (`HoloImageGeometry`), and the hologram class's (`HoloOdf`) height, size, turn rate, light radius and friendly, enemy and neutral colors, plus the post's map icon (`MapTexture`). Property names were recovered by hashing candidates, as the HUD's were.

  `export-map` also writes the map's minimap image (`minimap` in its json: `<map>_map`, or named for the map's world layers: Yavin's `yavin1_map`). Where it lies isn't stored with it; a battlefield file says (`Minimap`). Dagobah's was fitted to its playable outline (the `hell_bush` path), which the image's light area matches.

- **export-effects**: export Battlefront II's weapon, ordnance and explosion effects (`fx__` chunks in `ingame.lvl` and `side/*.lvl`) as `<name>.json` for `game/rendering/bf2_effects.gd`, along with their particle and laser textures (`textures/` as PNG) and shared ordnance and muzzle-flash models (`models/`: `com_weap_missile`, `com_weap_inf_grenadethermal_ord`, `com_sfx_muzzleflash` as glTF). With `--map <map>` (repeatable), that map's level too, for what its destructibles name: their damage effects (`DamageEffect`), their chunks' trails (`ChunkTrailEffect`) and their explosions' effects. Vehicles' and turrets' effects come too: smoke and fire as they're hurt (`DamageEffect`), hover wakes (`WakeEffect`) and walkers' footfalls (`StompEffect`; the AT-AT's is in Hoth's level). For every map with destructibles, and Hoth: `--map kas2 --map mus1 --map tan1 --map kam1 --map cor1 --map dea1 --map nab2 --map dag1 --map hot1`. Effect chunks identify themselves by a 4-byte `NAME` hash using FNV-1a over `c | 0x20` (`bf2/effect.h`). Game data from your install: write it to `game/imported_assets/effects/`:

  ```powershell
  bf2tool export-effects "<Battlefront>\GameData\Data\_lvl_pc" -o game\imported_assets\effects
  ```

- **export-audio**: export Battlefront II's weapon, impact, explosion, door, pickup, droid, command post, voice-over, and music sounds from `sound/` (`common.bnk`, `global.lvl`, `shell.lvl`, and `sound/*.lvl`) as PCM16 `.wav` files in `sfx/`, `vo/`, and `music/`, plus `sounds.json` for `game/audio/bf2_audio.gd`. Sound banks (`SampleBank`, PCM16 mono) and streams (`emo_` in `StreamList`, mono and stereo IMA ADPCM) are indexed by seeking through `ucfb` and `lvl_` chunks without loading full archives into memory, and `snd_` config records (`SoundProperties`, `SoundStreamProperties`, `SoundStream`, `SoundLayered`) are resolved across `Inherit` chains using 32-bit FNV-1a hashes over `c | 0x20` (`bf2/sound.h`). Vehicles' engines (`EngineSound`) are `SoundParameterized` records: a `SoundLayered` set of loops, each layer's pitch and gain scaled by `ParameterGraph`s (`ControlPoint`s) of the vehicle's `Speed`, `Acceleration`, `TurnOnTime`, `TurnOffTime` and `Health`; they're written as `"kind": "engine"`, their layers with their `controls`. Walkers' step sounds (a key whose name is hashed, `0x97157af6`) come too. Game data from your install: write it to `game/imported_assets/audio/`:

  ```powershell
  bf2tool export-audio "<Battlefront>\GameData\Data\_lvl_pc" -o game\imported_assets\audio
  ```

Animation data uses its own block format inside `BIN_` (byte-reversed tags) and identifies bones and clips by name hash (`bf2/hash.h`). See `bf2/animation.h` for the stream encoding.

## Manifests

`manifests/` holds reference manifests: one line per file with `sha256 size archive path`. See [Supported game versions](../docs/ARCHITECTURE.md#supported-game-versions).

| Manifest | Source | Files |
|---|---|---|
| `swg-total-experience-2005.tsv` | *Star Wars Galaxies: The Total Experience* (LucasArts, 2005), 5 CDs, cabinets extracted with unshield 1.6.2 | 173,289 entries, 140,103 unique paths, 5.4 GiB uncompressed |

To reproduce it from your own discs:

```powershell
unshield -d <extracted> x <cabs>\data1.hdr
swgtool manifest "<extracted>\Star_Wars_files" --name swg-total-experience-2005 --source "..." -o out.tsv
```

## Data Pond

`tools/pond/pond.py` (the Desktop shortcut "SWBFO Data Pond") serves http://127.0.0.1:8650/ to this machine only. It reads every data file under `game/` (with Battlefront II's imported data) and lists each record with what `tools/pond/derive.py` works out about it.

- **Editing.** Every hand-written `.ini` under `game/` that git tracks can be edited on its record's page. Click a value to change it (Enter saves, Esc cancels), ✕ removes a field, and the last row adds one. Edit text opens the whole section as text. Copy (with a new Id), New after and Delete work on records, and New section on a file. Imported Battlefront II data (`game/imported_assets`) is read-only. The bot roster is edited in the Roster Editor.
- **Drafts.** Edits are drafts, kept outside the repository in `%LOCALAPPDATA%\swbfo_pond` (`SWBFO_POND_STATE` moves it), and the pages show the files with them in. A draft holds the file as HEAD had it, so when HEAD moves it's merged onto the new one (`git merge-file`). Uncommitted edits peers make in the working tree show too, and edits go on top of them.
- **Checks.** `swbfo_roster check-game` (`server/roster_tool.cpp`) loads a copy of `game/`'s data files with the drafts written over it, as the server does: the galaxy, each planet's and instance's hub with its towns, quests and spawns, the item catalog, the roster, professions, specialists, crafting, vehicles and battlefields. It runs after each edit (about 20 seconds) and lists only what the drafts broke, not what HEAD already has.
- **Commit.** Drafts & commit (`#/drafts`) shows each changed file's diff, a message that names the changes (which you can edit), Commit and Discard. The commit holds only the drafted files, is built from HEAD in a temporary index, and is authored by the repository's git user alone. Its message starts "Data Pond: ". Each draft is also merged into the working tree, so peers' uncommitted edits to the same files stay. It refuses when a draft clashes with HEAD or with a peer's uncommitted edit on the same lines. Nothing is pushed: the release loop pushes `main`.

`tools/pond/inidraft.py` holds the drafts, the commit and the check for the Data Pond and the Roster Editor's Civilians tab. `python -I tools/pond/inidraft_test.py` tests them in a throwaway repository.

## Roster Editor

`tools/roster/roster.py` (or `roster.cmd`, the Desktop shortcut "SWBFO Roster Editor") serves http://127.0.0.1:8660/ to this machine only. It edits `game/items/bot_roster.ini`, where every bot of every side is written out (the file's header says what each key holds; `core/include/swbfo/core/bot_roster.h` reads it).

- **Bots.** Each side's tab lists its bots, with search. Open one to edit its name (Random name draws from the old name styles in `tools/roster/names.json`), its species, its body (height, sliders, styles, colors, hair, as in the character creator; option lists from `game/imported_assets/species`, read by `tools/roster/species.py`), its gear's Mk (one for all its weapons, armor and shields) and whether it fights in every battle. New bot, Duplicate and Delete; a side can have any number.
- **Loadouts.** Each bot has five. Each one edits its own name, its weight (how often a life takes it against its other loadouts, shown as a share; killed, a bot still takes its rocket launcher more often), its three weapons and shield, its armor piece by piece (a piece a slot), each with its grade (Flawed to Legendary), and its look: an optional bodysuit, shown over everything, or, without one, the body in its armor, with look items shown in place of the armor slot by slot. The lists offer only what the side can carry and wear.
- **Many at once.** Selected bots take one edit across all their loadouts: replace an item with another, set grades, set the gear's Mk, put on a bodysuit, put them in every battle or take them out, delete.

- **Civilians.** The Civilians tab shows, planet by planet, every look its people wear: town NPCs (each named, with its town) and crowds. Each look has a picture and a list of who wears it. Any NPC's look can be changed, a crowd's looks added or removed, and a look replaced across the planet. Colours (skin, and each piece's cloth) can be fixed for a look on a planet instead of rolled per person; they're kept in `game/hubs/people_looks.ini`, which the client reads (`game/rendering/people_looks.gd`). Looks come from any planet's town export, and a look another planet exported is drawn from there. These edits have their own drafts and commit ("Civilians: "), checked with `swbfo_roster check-game` as the Data Pond's are.

- **Drafts.** Every edit is a draft, kept outside the repository in `%LOCALAPPDATA%\swbfo_roster` (`SWBFO_ROSTER_STATE` moves it). It survives a restart. Undo and redo work within a session.
- **Checks and preview.** `swbfo_roster` (`server/roster_tool.cpp`; `cmake --build build\msvc --config Release --target swbfo_roster`) checks each draft against the item catalog through the game's own code (`check_bot_roster`). It also prints what each loadout shows (`resolve_worn_models`). The page shows the problems on the bots they belong to, marks the bots that changed, and describes the change in words (`tools/roster/describe.py`; the same change across many bots is said once). The editor uses the newest `swbfo_roster.exe` it finds, or the one given with `--exe`.
- **Commit.** Commit writes one commit on `main` that holds only the roster file. It's authored by the repository's git user, with no other names, and carries a message that describes the change (which you can edit before committing). The commit is built from HEAD in a temporary index, so other work in the checkout, staged or not, stays as it was. If a peer's commit lands at the same moment, the editor tries again on the new HEAD. The editor refuses to commit while the draft has problems, while the file has edits in the working tree it didn't make, or when HEAD's roster has changed since the draft began (it offers to commit anyway). Nothing is pushed: the release loop pushes `main` and releases it ([Distribution](../docs/DISTRIBUTION.md)), and the game and server carry the roster they're built with.
- **History.** History lists the file's commits and marks the ones not yet pushed. Any of them can be loaded as a draft.
- **Pictures.** Each loadout has a picture of how a battle shows it: its bodysuit, or its body in its armor and looks. A Godot worker (`game/tools/roster_thumbs.gd`, its window off the screen) draws each new look as soon as it's needed, into the draft folder, and quits after ten minutes with nothing to draw. The pictures are made from Battlefront II's and Galaxies' models, so they're never committed.

`python -I tools/roster/roster_test.py` tests the file reader and writer, the body options, the change descriptions and the commit path, in a throwaway repository.
