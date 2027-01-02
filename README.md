# SWBFO

[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Linux server build](https://github.com/gorepaw/SWBFO/actions/workflows/linux.yml/badge.svg)](https://github.com/gorepaw/SWBFO/actions/workflows/linux.yml)

Non-commercial fangame: Battlefront II combat on Star Wars Galaxies planets. Godot 4 + C++. No game assets included.

> **Status: open alpha, Windows only.** You can download it and play on the hosted server at [swbfo.com](https://swbfo.com) today. Expect bugs. Characters may be reset, and the server has a player cap. You need your own copies of both games ([Requirements](#requirements)).

SWBFO is a persistent online world that combines Battlefront II (2005) and Star Wars Galaxies (2003). You walk Galaxies' planets and towns in third person, with towns, wildlife, professions, crafting, quests and housing. When you queue at a town's war terminal, you're sent into Battlefront II's own ground and space battles. Bots fill any empty slots. What you earn in battle comes back to the world with you.

Each game had what the other lacked. Battlefront II's combat had no world behind it. Galaxies' world never had good combat. Neither game is sold or supported in its original form anymore, but many people still own copies. SWBFO reads the assets from your own installs, so nothing from either game is distributed.

## Contents

- [What's in the game](#whats-in-the-game)
- [Requirements](#requirements)
- [Playing](#playing)
- [No game assets are included](#no-game-assets-are-included)
- [Building from source](#building-from-source)
- [Running tests](#running-tests)
- [Running a server](#running-a-server)
- [Repository layout](#repository-layout)
- [How it fits together](#how-it-fits-together)
- [Documentation](#documentation)
- [Roadmap](#roadmap)
- [Getting help](#getting-help)
- [Contributing](#contributing)
- [Maintainer](#maintainer)
- [Acknowledgements](#acknowledgements)
- [Legal and license](#legal-and-license)

## What's in the game

This repository has no screenshots, because they would show the games' art. Screenshots from the game are on [swbfo.com](https://swbfo.com).

**Working now** (played on the hosted alpha server):

- **Battles.** Queue at a town's War Terminal for Battlefront II's maps, played with the original game's rules. That includes Galactic Civil War and Clone Wars conquest, and other modes: Capture the Flag (each map's own two-flag or one-flag layout, from one queue) and Deathmatch (Battlefront II's Hunt). Space battles (Space Assault) start from the same terminals. Bots always play at Hard, and the sides are balanced by giving bots matching gear.
- **Orbital Assault.** A mode of our own on Endor, Hoth, Yavin 4 and Geonosis, in both eras: each side's capital ship hangs over the ground battle, pilots launch from its hangars, and knocking out its systems costs tickets.
- **City battles.** Four-way conquest battles fought in the open world, in the towns themselves, back to back on every planet, with bots on every side, vehicles at the posts and starfighters on the pads. Player cities can be attacked too.
- **Ten planets.** Tatooine, Naboo, Corellia, Talus, Rori, Dantooine, Lok, Yavin 4, Endor and Dathomir have Galaxies' terrain, towns, crowds, wildlife, camps and named minibosses. Shuttles travel between towns and starships between planets.
- **Gear, not classes.** Your loadout is a primary weapon, sidearm, secondary, tactical, armor, Deflector Shield and companion. You keep five loadouts. Every weapon is a Galaxies model that handles like a Battlefront II archetype. Gear makes you stronger only within a flat range: level 100 is about twice level 1, so aim still decides most fights. Gear can roll augment sockets.
- **Professions.** Each profession levels from 1 to 100 by doing it. You choose perks from trainers and can unlearn them for free, with a cap on how many you know at once. Combat, crafting, gathering, companion, entertainment and economy professions are all included.
- **Jedi.** Any two professions at 100, plus a quest on Dantooine, unlock the Force: lightsabers with Battlefront II's hero animations, and Push, Pull, Heal, Choke, Lightning and Saber Throw.
- **Crafting and economy.** You gather spawning resources, craft gear at workbenches with experimentation, fill crafting orders, and trade on the Bazaar. Factions have quartermasters, and reputation is split across four factions (Rebellion, Empire, Republic and Separatists) and every town.
- **Quests and group content.** A Mos Eisley tutorial questline, town quests, mission terminals, a port of the Legacy questline, the Imperial and Rebel themeparks, and dungeons and heroics (the Corellian Corvette, Axkva Min and others) run as instances.
- **Companions.** Droids and creatures bred from Bio-Engineered eggs fight beside you and level up with you.
- **Vehicles and mounts.** Battlefront II's vehicles appear in battles. Galaxies' speeders, creature mounts and starships are used in the world.
- **Player housing and cities.** You can place structures and harvesters and decorate interiors, which are scored on public leaderboards. Players can found cities and settlements, run them as a Politician, and post quests for their citizens.
- **Sabacc.** A card game against players or the house, with cards you collect as items.
- **Accounts and updates.** You create an account on swbfo.com. The launcher installs the game, finds and reads your game files, keeps itself up to date from signed release manifests, and signs you in. A new build goes out most nights, with patch notes on the site.
- **The website.** Besides the downloads and patch notes, [swbfo.com](https://swbfo.com) has a wiki whose weapon, armor, creature and quest numbers come straight from the game's code and data, and the housing leaderboards.

**In progress:** the ships overhaul and Galaxies' own starships ([SHIPS.md](docs/SHIPS.md)), the rest of player cities ([HOUSING.md](docs/HOUSING.md)), the remaining dungeons ([DUNGEONS.md](docs/DUNGEONS.md)), and fixing places in the world where buildings, caves and quest spots don't sit right on our terrain, with an automatic check for them before each release.

**Not started yet:** original Old Republic questlines, full-loot zones, and Linux and macOS clients. See the [Roadmap](#roadmap).

## Requirements

**To play:**

| | |
|---|---|
| OS | Windows 10 or 11, 64-bit. There is no Linux or macOS client. |
| Disk | About 6 GB after the game reads your installs. |
| Battlefront II (2005) | Steam, GOG or the retail disc. All three share the same data. *Battlefront Classic Collection* (2024) is a different build and isn't supported. |
| Star Wars Galaxies | Any of: *The Total Experience* discs or disc images, an old retail install, or a SWGEmu or Legends client folder. Only files that match the original 2005 *Total Experience* release byte-for-byte are used ([why](docs/ARCHITECTURE.md#supported-game-versions)). **SWG Restoration installs can't be used:** their files are encrypted, and the project won't break that encryption. |
| Account | A free account from [swbfo.com](https://swbfo.com), to play online. |

**To build:** see [Building from source](#building-from-source).

## Playing

1. Download `SWBFO-Setup.exe` from [swbfo.com](https://swbfo.com) and run it. It installs only for your user and doesn't need administrator rights. It adds SWBFO to the desktop and the Start menu.
   Windows SmartScreen may warn about an unrecognized app, because the installer isn't code-signed. Choose **More info**, then **Run anyway**.
2. Let the launcher find Battlefront II and Galaxies, or point it at them. It reads what it needs from them once, which takes about ten minutes.
3. Make an account on the website, sign in from the launcher and choose **Play online**. From then on, the launcher keeps the game up to date.

You can uninstall from Windows' installed apps. The uninstaller can keep the converted assets, so a reinstall doesn't have to read your games again.

## No game assets are included

This repository contains **no** assets from Star Wars Battlefront II or Star Wars Galaxies, and never will. That includes models, textures, sounds, maps and screenshots. The launcher's extractor reads assets from **your own legally owned installs** on your own machine. Pull requests that contain extracted or original game assets will be rejected.

- The extractor uses only Galaxies files that match the original SOE/LucasArts releases byte-for-byte. It checks them against a committed manifest of hashes, which contains no game data ([Supported game versions](docs/ARCHITECTURE.md#supported-game-versions)).
- Other fan projects' work, such as emulator servers' custom content or HD texture packs, is never extracted without that team's permission.
- This project does not use, and will not accept contributions derived from, any leaked Star Wars Galaxies source code.
- The hosted server holds the developer's own extraction and never sends it to players. The developer's portable test build, which bundles assets, is private and never published.

## Building from source

The full guide, with every flag explained, is [docs/BUILDING.md](docs/BUILDING.md). In short:

**Prerequisites:** Windows, Visual Studio 2022 (C++ workload), CMake 3.28+, Python 3, Git, and several GB of space for a Godot source build.

1. **Build the Godot editor with double precision.** A stock Godot editor can't load the extension. The pinned version is Godot 4.7.2-stable.

   ```powershell
   git clone --depth 1 --branch 4.7.2-stable https://github.com/godotengine/godot <godot-src>
   python -m venv <venv>
   <venv>\Scripts\python -m pip install scons
   cd <godot-src>
   <venv>\Scripts\scons platform=windows target=editor precision=double d3d12=no accesskit=no -j <cores>
   ```

2. **Build the C++ code:** core, server, tools, launcher and the GDExtension. zlib, SQLite, godot-cpp, nlohmann/json, unshield, Monocypher and Dear ImGui are downloaded at configure time.

   ```powershell
   cmake --preset msvc
   cmake --build --preset msvc-release
   ```

   Use the Release configuration for the game DLL. Debug and Release write the same `game/bin` DLL, and a leftover Debug DLL makes the game very slow.

3. **Import the Godot project, then run the smoke test.** On a fresh checkout, write `game/.godot/extension_list.cfg` first, because of a [known Godot 4.7.2 issue](docs/BUILDING.md#3-godot-project).

   ```powershell
   <godot> --headless --path game --import
   <godot> --headless --path game --script res://tests/smoke_test.gd
   ```

4. **Optional: Terrain3D 1.1.0,** built against the double-precision API. Without it, dev tools fall back to a plain mesh ([guide](docs/BUILDING.md#4-terrain3d-optional)).

5. **Export assets from your own installs into `game/imported_assets/`.** This folder is never committed. One script runs every export the game needs, in about 10 minutes, using about 5 GB:

   ```powershell
   cmake --build build\msvc --config Release --target swgtool bf2tool
   python -I tools\assets\rebuild_imported_assets.py --swg <folder of unencrypted Galaxies .tre files> [--bf2 "<Battlefront II>\GameData\Data\_lvl_pc"]
   ```

   See [tools/README.md](tools/README.md) for the exporters, the asset manifests and how to add a new asset.

Then open the project with `<godot> --path game -e`.

To build only the parts without Godot (`core/`, `server/` and `tools/`), for example on Linux, configure with `-DSWBFO_BUILD_GODOT=OFF`.

## Running tests

| Suite | What it covers | How to run |
|---|---|---|
| C++ | About 55 test programs in `core/tests`, `server/` and `tools/` (combat, networking, persistence, crafting, quests, housing and more) | `bash tools/test/run_core_tests.sh` |
| Godot | About 200 scripts in `game/tests` (smoke test, UI, rendering and playtest scenes) | `bash tools/test/run_gd_tests.sh <test>...`, or one at a time with `<godot> --headless --path game --script res://tests/<name>.gd` |
| Launcher | Install and update logic | `build\msvc\launcher\Release\install_test.exe`, `update_test.exe` |
| Accounts API | The Cloudflare Worker in `web/api` | `npm test` in `web/api` |

Both runners work from Git Bash and run several tests at once. `run_core_tests.sh` runs every C++ test from the repository root, 12 at a time by default (`-j 1` runs them one after another), and writes each test's output to `<build>/test_logs/`. `run_gd_tests.sh` runs Godot tests headless, each in its own scratch copy of the project.

Avoid `ctest` for the C++ tests. It runs from the build folder, so tests that load `game/...` can't find their data, and `ctest -j` lets server tests collide on UDP ports and database files. Both cause failures that aren't real. `hub_test`, `quest_test` and some Godot tests need the exported Battlefront II and Galaxies data, so they only pass on a machine with `imported_assets`.

CI ([`.github/workflows/linux.yml`](.github/workflows/linux.yml)) builds the server, core and tools on Ubuntu 24.04 with GCC 14 on every push and pull request, and runs every test that doesn't need game data. The badge at the top shows its latest result.

## Running a server

The server is a standalone C++ program, `swbfo_server`. It builds on Windows and Linux, and the hosted server runs on Ubuntu 24.04. A single process can run the whole galaxy: every planet, town and battle.

```text
swbfo_server [--galaxy <galaxy.ini>] [--db <file>] [--port 7777] [--ports <first>-<last>]
             [--auth <public key hex> --server-id <id>] [--shutdown-warning <seconds>] ...
```

You can run your own, but there's no step-by-step hosting guide yet:

- The server needs data exported from Battlefront II and Galaxies, such as terrain, collision, town and battlefield data, and item exports. Like the client, you export it from your own installs, as in [Building from source](#building-from-source), step 5.
- Without `--auth`, anyone who reaches the port can join by typing a character name. With `--auth`, players need a signed join token from an accounts service. The one in [`web/api`](web/api) is a Cloudflare Worker with a D1 database.
- Clients connect with the main menu's direct connect, or with `SWBFO.exe -- --connect <host[:port]>`.
- The systemd units, backup script and notes for the hosted server are in [`server/deploy/`](server/deploy) and [docs/BACKEND.md](docs/BACKEND.md). Game Master and admin tools are in [docs/GM.md](docs/GM.md).

## Repository layout

| Path | What's there |
|---|---|
| [`core/`](core) | Pure C++ simulation with no Godot headers: combat, movement, items, professions, crafting, quests, housing, networking protocol and SQLite persistence. Anything that persists, replicates or affects gameplay lives here. |
| [`godot/`](godot) | The GDExtension: Godot nodes that present `core` state, such as networking, rendering hooks and input. |
| [`game/`](game) | The Godot project: scenes, UI and rendering in GDScript, plus the game's data as INI files (battlefields, hubs and towns, items, professions, crafting, loadouts, vehicles). `imported_assets/` is created locally and ignored by git. |
| [`server/`](server) | `swbfo_server`, plus `swbfo_probe` (a headless test client), `hub_audit` (checks town and quest data), `balance` (a combat balance simulator) and the deployment files. |
| [`launcher/`](launcher) | The Windows launcher and installer (C++ and Dear ImGui): sign-in, install detection, asset extraction and signed updates. |
| [`tools/`](tools) | Offline asset tools: `swgtool` and `bf2tool` (archive and format readers, exporters), the extractor, asset manifests, release scripts and other utilities. |
| [`web/`](web) | [swbfo.com](https://swbfo.com): the static site (`site/`) and the accounts API Worker (`api/`). |
| [`third_party/`](third_party) | Dependency fetch rules and the double-precision Godot API dump that godot-cpp is generated from. |
| [`docs/`](docs) | Design, architecture and planning documents ([below](#documentation)). |

## How it fits together

- **Engine:** a custom double-precision build of Godot 4.7.2, for coordinates at planet scale. Gameplay code is a GDExtension built with godot-cpp 10.0.0, not engine modules.
- **Language rule:** if code persists, replicates or affects gameplay, it's C++ in `core/`. GDScript is only for UI layout, presentation and tools.
- **Networking:** the server has authority. Clients send input, and the server sends compressed snapshots over UDP, with messages split to stay under the path MTU. Each battle is its own server instance on its own port. The galaxy starts it, and admits only players holding a ticket from the town they queued in.
- **Persistence:** characters, items, loadouts, quests, professions and structures are stored in SQLite, behind an interface in `core`.
- **Assets:** assets are converted at install time from the player's own files and never modified. Lighting is modern (AgX tonemapping, fog, day and night, weather), but the meshes and textures stay as shipped.

More detail: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Documentation

These documents record design decisions and plans. Some of their status lines are older than the code, so where they disagree, trust the code and the commit history.

| Document | Topic |
|---|---|
| [Design](docs/DESIGN.md) | Pillars, combat, gear, professions, housing, economy |
| [Architecture](docs/ARCHITECTURE.md) | Engine, code layers, networking, persistence, asset pipeline, supported game versions |
| [Building](docs/BUILDING.md) | Custom Godot build, C++ build, Terrain3D, smoke test |
| [Roadmap](docs/ROADMAP.md) | Stages, what's done and what's next |
| [Distribution](docs/DISTRIBUTION.md) | Launcher, installer, extraction recipe, signed updates, releases |
| [Backend](docs/BACKEND.md) | Accounts, website, the hosted server, operations |
| [Server audit](docs/SERVER_AUDIT.md) | What the server costs to run, as measured |
| [Professions](docs/PROFESSIONS.md) and [Perks](docs/PERKS.md) | Professions from 1 to 100, and trainer perks |
| [Weapons](docs/WEAPONS.md), [Armor](docs/ARMOR.md) and [Crafting](docs/CRAFTING.md) | Item catalogs, the sidegrade budget, crafting |
| [Ships](docs/SHIPS.md) | Ship loadouts, chassis, the Shipwright |
| [Housing](docs/HOUSING.md) | Structures, harvesters, player cities |
| [Legacy](docs/LEGACY.md) and [Themeparks](docs/THEMEPARKS.md) | Questline ports |
| [City battles](docs/CITY_BATTLES.md) and [Orbital Assault](docs/ORBITAL_ASSAULT.md) | Open-world conquest, and ground and space in one battle |
| [Dungeons](docs/DUNGEONS.md) and [Jedi](docs/JEDI.md) | Group instances and heroics, and the Force |
| [Companions](docs/COMPANIONS.md), [Augments](docs/AUGMENTS.md) and [Gear scaling](docs/GEAR_SCALING.md) | Companion progression, sockets, how gear grows with level |
| [XP balance](docs/XP_BALANCE.md) and [Open-world scaling](docs/OPEN_WORLD_SCALING.md) | Experience rates, and how NPCs scale |
| [NPC abilities](docs/NPC_ABILITIES.md), [Awards](docs/AWARDS.md), [Sabacc](docs/SABACC.md) and [Lighting](docs/LIGHTING.md) | Smaller systems |
| [GM tools](docs/GM.md) | Admin accounts and Game Master commands |
| [Phase 0](docs/PHASE0.md) | The original feasibility spikes |
| [City verticality](docs/CITY_VERTICALITY.md) | Ideas for future open-world battles |

## Roadmap

The rule was battles first and the world after. Stages 1 to 13 are done: matches, characters, gear, the Tatooine loop, vehicles, professions, space combat, four factions, Clone Wars, and multi-town server scaling. Stage 14, endgame world systems, is under way: housing and player cities, Orbital Assault, and battles moved out of instances into the open world (city battles are live). For content, dungeons and heroics came first, then player Jedi; original Old Republic questlines are next. The details and the task lists are in [docs/ROADMAP.md](docs/ROADMAP.md).

## Getting help

- **Players:** ask in the [Discord](https://discord.gg/phyKtzWT9). The game also saves bug reports to `user://bug_reports/`, which you can attach.
- **Bugs and build problems:** open a [GitHub issue](https://github.com/gorepaw/SWBFO/issues). Say what you did, what you expected and what happened. For build problems, also include your OS, compiler and the commit you built.
- **Security problems:** don't post them in a public issue. Contact the maintainer privately on Discord first.

## Contributing

**If you're a real programmer, your help is extremely welcome.** SWBFO is one person working with an AI coding assistant, not a team of engineers ([Maintainer](#maintainer)). Code built that way benefits a lot from experienced human eyes. Any of these would make a real difference:

- **Code review.** Read any part of `core/`, `godot/` or `server/` and open an issue about anything that looks wrong, fragile, slow or overcomplicated. Even a short note helps.
- **C++, networking and servers:** the netcode, lag compensation, persistence, and how the server scales.
- **Godot and client performance:** the biggest open problem right now, described [below](#the-biggest-open-problem-client-frame-time-in-gdscript).
- **File formats:** Battlefront II's `.lvl` and Galaxies' IFF/TRE formats, and the exporters in `tools/` that read them.
- **Builds and tooling:** CI, the Linux server build, and cross-platform fixes.

### The biggest open problem: client frame time in GDScript

The open-world client is limited by its scripts, not by the GPU. The project's rule is that gameplay lives in C++ (`core/`) and GDScript only presents it, but the presentation layer has grown to about 74,000 lines of GDScript (`game/scenes/game_session.gd` alone is 6,700), and much of it runs every frame.

What we measured:

- Before the first round of fixes, Mos Eisley ran at 9.6 fps with the session script on and 82 fps with it off. Lowering the graphics settings changed almost nothing.
- Godot's script profiler put scripts at about 19 ms of a 32 ms frame in Mos Eisley, and about 22 ms of a 41 ms frame in a 12-a-side Kamino battle.
- Three rounds of work in December roughly doubled town frame rates:
  - scripts skip work that's off screen or far away;
  - the C++ getters stopped rebuilding large Dictionaries every call;
  - the two hottest per-frame scripts moved to GDExtension C++ (`godot/src/swbfo_pose.cpp`: the soldier's bone aiming, and the weather's sound synthesis).
- A fourth round in January 2027 took Mos Eisley from about 32 ms a frame to about 23 ms (medians over four views, the old and new builds run alternately), and its script time under the profiler from about 20 ms to about 10 ms:
  - the HUD (`bf2_hud`) keeps what each element of its layout draws until something it shows changes, instead of walking the whole layout every frame (3-6 ms in town);
  - the layout of everything over people's heads moved to C++ (`godot/src/swbfo_overhead.cpp`; 4.1 ms to 0.3 ms in a test with 271 icons and names);
  - `get_quests`, `get_remotes` and `get_bolts` reuse what they last built for whatever hasn't changed;
  - distant overhead icons are checked for cover twice a second instead of about five times, and text widths are remembered.
- On the developer's machine, with other work running on it, Mos Eisley now runs at about 40-48 fps. **Battles barely gained from the fourth round**: a 12-a-side Kamino battle still runs at about 20-30 fps, and the difference was too small to tell from noise. We'd like both well over 60.

What's still costly each frame, measured with the script profiler (which slows scripts down somewhat):

In a battle (12 a side on Kamino):

- positioning and posing the soldiers (`game_session.gd`'s `_update_remotes`, 8.6 ms, of which `_pose` and `rendering/soldier.gd` are 4.3 ms);
- bolts in flight and their effects (`_update_bolts` and `rendering/bf2_effects.gd`, about 4 ms);
- the battle HUD's fields and drawing (`battle_ui.gd`'s `_update_bf2_hud` and `bf2_hud`, about 3 ms);
- the client's list getters (`SwbfoClient.get_remotes` and friends, about 1 ms), which still hand GDScript arrays of Dictionaries. Reading those Dictionaries is part of every cost above.

In a town (Mos Eisley):

- the town update in `hub_ui.gd` (about 4 ms: overhead icons in `team_tags` 1.7 ms, quest markers 0.9 ms, placing holograms 0.5 ms);
- the people around you (`_update_remotes` and `_animate_people`, about 2.8 ms);
- the town HUD (`hub_hud`, about 1 ms), which is still redrawn whole every frame.

Help that would make a real difference:

- moving hot per-frame GDScript into the GDExtension (`godot/src/`): the soldiers' per-frame update is the best candidate now;
- replacing Dictionary-based data between C++ and GDScript with typed or packed data;
- restructuring the big per-frame scripts so they only update what changed.

The tools are in the repo:

- `game/tools/perf_probe.gd` measures a town or a battle as played, with A/B toggles.
- `game/rendering/perf_switches.gd` holds a switch for most of the optimisations already made, so each one can be measured with it turned off. Straight ports to C++ have none.
- The commit messages that mention "admin report 258" and "interpreter's time" record each round's before-and-after numbers.

If this is your kind of problem, say hello on [Discord](https://discord.gg/phyKtzWT9) first, so we can point you at a current profile and make sure nobody else is mid-change on the same script.

If you aren't sure where to start, open an issue or say hello on [Discord](https://discord.gg/phyKtzWT9). The project doesn't have a contributing guide yet, so for anything large, please ask first: many systems are already planned in [docs/](docs), and work in progress may already cover what you have in mind. Bug reports from players are just as welcome.

The asset rules are strict, and they decide what can be accepted:

- No extracted or original game assets, including screenshots, in any commit.
- Nothing derived from leaked Galaxies source code.
- Nothing taken from other fan projects without their permission.
- Gameplay code goes in C++ `core/`, with tests, and must keep the Linux CI build passing.

## Maintainer

SWBFO is built by one developer, [@gorepaw](https://github.com/gorepaw). Most of the code is written with Anthropic's Claude (Claude Code), as the `Co-Authored-By` lines in the commit history show. That's why reviews and help from experienced programmers are so welcome ([Contributing](#contributing)).

## Acknowledgements

The project depends on [Godot Engine](https://godotengine.org) and [godot-cpp](https://github.com/godotengine/godot-cpp) (MIT), [Terrain3D](https://github.com/TokisanGames/Terrain3D) (MIT), [zlib](https://zlib.net), [SQLite](https://sqlite.org) (public domain), [nlohmann/json](https://github.com/nlohmann/json) (MIT), [unshield](https://github.com/twogood/unshield) (MIT), [Monocypher](https://monocypher.org), [Dear ImGui](https://github.com/ocornut/imgui) (MIT), and the Exo 2 and Michroma fonts (SIL Open Font License). Thanks also to everyone who documented Galaxies' and Battlefront II's file formats and content over the years.

## Legal and license

The project's source code is licensed under the [MIT License](LICENSE). That license covers only code written for this project. It grants nothing for any Star Wars, Battlefront or Galaxies asset or trademark.

Star Wars and all related properties are trademarks of Lucasfilm Ltd. / Disney. Star Wars Battlefront II and Star Wars Galaxies are properties of their respective owners. This is an unofficial, non-commercial fan project. It is not affiliated with or endorsed by Lucasfilm, Disney, Electronic Arts, Sony Online Entertainment, Daybreak or Pandemic Studios. Nothing is for sale, and access is never paid.
