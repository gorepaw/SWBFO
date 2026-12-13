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
- **Ten planets.** Tatooine, Naboo, Corellia, Talus, Rori, Dantooine, Lok, Yavin 4, Endor and Dathomir have Galaxies' terrain, towns, crowds, wildlife and bandits. Shuttles travel between towns and starships between planets.
- **Gear, not classes.** Your loadout is a primary weapon, sidearm, secondary, armor, Deflector Shield and companion. You keep five loadouts. Every weapon is a Galaxies model that handles like a Battlefront II archetype. Gear makes you stronger only within a flat range: level 100 is about twice level 1, so aim still decides most fights.
- **Professions.** Each profession levels from 1 to 100 by doing it. You choose perks from trainers and can unlearn them for free, with a cap on how many you know at once. Combat, crafting, gathering, companion, entertainment and economy professions are all included.
- **Crafting and economy.** You gather spawning resources, craft gear at workbenches with experimentation, fill crafting orders, and trade on the Bazaar. Factions have quartermasters, and reputation is split across four factions: Rebellion, Empire, Republic and Separatists.
- **Quests.** Content includes a Mos Eisley tutorial questline, town quests, mission terminals, a port of the Legacy questline, and themepark storylines.
- **Vehicles and mounts.** Battlefront II's vehicles appear in battles. Galaxies' speeders and creature mounts are used in the world.
- **Player housing.** You can place structures and harvesters and decorate interiors. Player cities have a Politician.
- **Accounts and updates.** You create an account on swbfo.com. The launcher installs the game, finds and reads your game files, keeps itself up to date from signed release manifests, and signs you in.

**In progress:** the ships overhaul ([SHIPS.md](docs/SHIPS.md)), themeparks ([THEMEPARKS.md](docs/THEMEPARKS.md)), the rest of housing and player cities ([HOUSING.md](docs/HOUSING.md)), and bringing every planet's towns up to Tatooine's level.

**Not started yet:** command-post battles fought in the open world over territory players built, an open-world Galactic Civil War, full-loot zones, Linux and macOS clients, and Jedi, which are parked. See the [Roadmap](#roadmap).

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
| C++ core | About 40 test programs in `core/tests` (combat, networking, persistence, crafting, quests, housing and more) | Run each `build\msvc\core\Release\*_test.exe` **from the repository root, one at a time** |
| Launcher | Install and update logic | `build\msvc\launcher\Release\install_test.exe`, `update_test.exe` |
| Godot | About 60 scripts in `game/tests` (smoke test, UI and playtest scenes) | `<godot> --headless --path game --script res://tests/<name>.gd` |
| Accounts API | The Cloudflare Worker in `web/api` | `npm test` in `web/api` |

```powershell
Get-ChildItem build\msvc\core\Release\*_test.exe | ForEach-Object {
    & $_.FullName > $null; if ($LASTEXITCODE) { "FAIL $($_.Name)" } else { "ok   $($_.Name)" }
}
```

Avoid `ctest` and `ctest -j` for the core tests. `ctest` runs from the build folder, so tests that load `game/...` can't find their data. `-j` runs server tests side by side, and they collide on UDP ports and database files. Both cause failures that aren't real. `hub_test` and `quest_test` need the exported Battlefront II data, so they only pass on a machine with `imported_assets`.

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
| [NPC abilities](docs/NPC_ABILITIES.md), [Awards](docs/AWARDS.md), [Sabacc](docs/SABACC.md) and [Lighting](docs/LIGHTING.md) | Smaller systems |
| [GM tools](docs/GM.md) | Admin accounts and Game Master commands |
| [Phase 0](docs/PHASE0.md) | The original feasibility spikes |
| [City verticality](docs/CITY_VERTICALITY.md) | Ideas for future open-world battles |

## Roadmap

The rule is battles first and the world after. Stages 1 to 13 are done: matches, characters, gear, the Tatooine loop, vehicles, professions, space combat, four factions, Clone Wars, and multi-town server scaling. Stage 14, endgame world systems, is under way, with housing and player cities first. Later stages bring battles out of instances and into the open world, fought over territory players built. The details and the task lists are in [docs/ROADMAP.md](docs/ROADMAP.md).

## Getting help

- **Players:** ask in the [Discord](https://discord.gg/8amYCakcZR). The game also saves bug reports to `user://bug_reports/`, which you can attach.
- **Bugs and build problems:** open a [GitHub issue](https://github.com/gorepaw/SWBFO/issues). Say what you did, what you expected and what happened. For build problems, also include your OS, compiler and the commit you built.
- **Security problems:** don't post them in a public issue. Contact the maintainer privately on Discord first.

## Contributing

**If you're a real programmer, your help is extremely welcome.** SWBFO is one person working with an AI coding assistant, not a team of engineers ([Maintainer](#maintainer)). Code built that way benefits a lot from experienced human eyes. Any of these would make a real difference:

- **Code review.** Read any part of `core/`, `godot/` or `server/` and open an issue about anything that looks wrong, fragile, slow or overcomplicated. Even a short note helps.
- **C++, networking and servers:** the netcode, lag compensation, persistence, and how the server scales.
- **Godot and rendering:** client performance, which is mostly limited by GDScript, plus the GDExtension layer and the double-precision build.
- **File formats:** Battlefront II's `.lvl` and Galaxies' IFF/TRE formats, and the exporters in `tools/` that read them.
- **Builds and tooling:** CI, the Linux server build, and cross-platform fixes.

If you aren't sure where to start, open an issue or say hello on [Discord](https://discord.gg/8amYCakcZR). The project doesn't have a contributing guide yet, so for anything large, please ask first: many systems are already planned in [docs/](docs), and work in progress may already cover what you have in mind. Bug reports from players are just as welcome.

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
