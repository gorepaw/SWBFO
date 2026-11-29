# The Legacy Questline

**Status: Phase 1 under way (2026-11-28).** This is the plan for porting Galaxies' Legacy Questline, the long multi-planet story that starts in Mos Eisley, into the game.

## Decisions

These are the user's choices (2026-11-28):

- **A faithful port.** We keep Galaxies' quests, NPC names, places, step order and branches.
- **Text is shortened** from what the original quest text must have said, so it fits our UI. Each quest gets a two-to-three sentence summary, one line per step for the tracker, and a short turn-in line.
- **The user writes custom starting quests** that come before the Legacy and fill its gaps. The Ilsa Marn chain in `tatooine_quests.ini` came from Stage 5 and is a candidate to be replaced by them.
- **Space legs queue one of our space battles**, with an option to **skip** them until space play is more solid. Every space leg in the original also has a ground version, and skipping leads to that version rather than just passing the step.

## Source

The Legacy came out after *The Total Experience*, so its quest tables aren't in our Galaxies files. The encrypted Restoration archives and the leaked server source are off-limits. So the port is rebuilt from walkthroughs: SWGAide's 18-part *NGE Legacy Quest Guide*, its Jabba's Theme Park page, and swgr.org.

A full inventory, quest by quest, is kept **outside the repo** because it's compiled from a third-party guide. It has every quest's giver, steps, coordinates (in Galaxies coordinates, like our `Position =`) and rewards, with the guide's typos marked. It lives in `E:\swbfo_work\legacy\`:

- `README.md`
- `tatooine.md`
- `naboo.md`
- `corellia_talus_rori.md`

## Scope

| Part | Where | Levels | Quest log entries |
|---|---|---|---|
| 1. The Beginning | Tatooine: Mos Eisley | 1-14 | 31 |
| Jabba's Theme Park (required before part 2's "Tracking the Head") | Jabba's Palace, Wayfar | 18-22 | 7 parts |
| 2. Rebel/Imperial route | Tosche Station, Lars homestead, Mos Espa, Mos Entha, Jabba's Palace | 14-22 | 23 |
| 3-5. Royal Security Forces, droid modules | Naboo: Kaadara, Keren, Theed, Moenia, Dee'ja Peak | 22-30 | 54 |
| *The original Legacy ends here (Medal of Bothawui, or the Emperor's Fist)* | | | |
| 6-12. CorSec | Corellia: Coronet, Tyrena, Kor Vella, Doaba Guerfel | 30-39 | 72 |
| 13-16 | Talus: Nashal, Dearic | 40-43 | 26 |
| 17. Droid factory, then the Right Handless Man case | Corellia, then Rori: Narmle | 45-54 | 18 |
| 18 | Coronet, Kor Vella, Lok | 65 | 4 |

That's about 235 quest log entries. Roughly 40 are "talk to X" hand-offs and 45 are optional side quests.

Nym's Themepark is **not** part of it (only swgr.org links them). Part 18 needs the Meatlump Themepark's opening quest, which the guide doesn't cover.

## How it's built

### Data layout

- `game/hubs/legacy/quests/<planet>.ini` holds the Legacy's quests, one file per planet, in the usual `[quest]`/`[step]` format. Every planet's hub loads the whole folder (`Quests = legacy/quests`), so a Legacy quest is known wherever the player is.
- `game/hubs/legacy/sites/<planet>.ini` lists the planet's Legacy sites out in the country. Each `[site]` is exported with the planet's towns as an `export-city --site` area. Its `[place]`s are Total Experience templates (caves, bunkers) standing where Galaxies' servers spawned them. A site's rooms more than 6 m under the terrain keep the terrain over them.
- `game/hubs/legacy/spawns/<planet>.ini` holds the Legacy's enemies (its gangs and named foes) and their camps. The planet's hub loads it after its own spawn file (`Spawns =` repeats), so the planet's lairs and camps keep their mission ids. A camp with `Missions = no` is a quest's own (a named foe), so mission terminals don't send players there.
- Each quest says where it happens: `Planet = tatooine` on the `[quest]`, overridden by a step's own `Planet =` (for example, "report to Tchorshel on Naboo").
- Legacy NPCs stand in their town's file (`anchorhead.ini`, `kaadara.ini`, ...) as `[npc]`s, positioned from the guide's coordinates and checked against the city export.

### Quest system additions (core::QuestBook)

| Feature | For | Phase |
|---|---|---|
| Quests that span planets: definitions known everywhere, steps only counted on their own planet, waypoints only shown there | everything after part 2 | 1a |
| Finished quests kept on other planets (`tidy` deleted any whose definition the planet didn't know: a live bug) | everything | 1a |
| Several quest files per hub, and a folder (`Quests =` repeated) | the legacy folder | 1a |
| `Excludes =`: quests that rule each other out | Bib's offer, the mayor's three chains, Rebel/Imperial contacts, Typho's routes, Runaways space/ground | 1a |
| `Next =`: completing a quest starts the next by itself | the chain's hand-offs; quests given by comm | 1a |
| `Comm =` on a quest or step: a message from a named speaker when it starts | Han, Bib, Jabba, Panaka, Joth, Taarna, ... | 1a; the comm window, 1b |
| `use` steps: interact with a quest object placed in the world (terminal, datapad, crate, bomb, panel) | in most quests | 1b |
| Choosing one reward item from several | about 20 quests | 1c (done) |
| `battle` steps: queue a space battle, with Skip | the 4 space legs | 1d (done) |
| Timers and checkpoint races | the Lars bomb, Darklighter Cache, Pod Retrieval's races | 1e (done) |
| Using an item on a person, creature or bandit (`apply` steps) | Remodeling, Runaways | 1e (done) |
| Ambushes (`Ambush`, `TimeoutAmbush`), in waves | the Lars bomb's womp rats; later Talus's blood trail and Narmle's gundark statue | 1e (done) |
| Follow-without-attacking, fights that end in surrender, don't-kill rules, photographing a target, quests offered only to Rebels or Imperials | where they occur | 1e, when the content needs them |

### Content conventions

- **Ids:** `legacy_<part>_<slug>`, e.g. `legacy_1_a_speeder_for_me`. Jabba's are `jabba_<n>_<slug>`.
- **Levels:** Galaxies' level goes into `Level` unchanged: its levels are ours (decided 2026-11-28). The profession curve was lengthened 8x for that (`professions.ini` `[curve]`: Base 800, PerLevel 120, 661,320 to level 100). Doing every Tatooine and Naboo quest (Galaxies 1-28, one branch of each choice) with the kills they ask for comes to about combat level 28; the first levels lag a little behind, which missions and the rest make up.
  - Everything but the open world's kills, the hits taken there, and quests is multiplied by `Pace = 8` (`ProfessionBook::xp_pace`), so battles, missions, contracts, crafting, salvaging, merchant and pilot experience keep the pace they had. Saved characters' profession experience was multiplied by 8 (database schema 11), so everyone kept their levels.
- **Rewards:**
  - Credits come from the guide.
  - XP is a fifth of the guide's (on the 8x curve, about the quests' own levels).
  - Items map onto our catalog. Under the no-cosmetic-only-items rule, hats and costume rewards become equipment (or are dropped).
  - Guild faction rewards (Jabba, the RSF, CorSec, the swoop racers) are `Reputation` and `Rank` (phase 1e): the guide's faction points times 20.

## Phases

1. **The quest system**
   - [x] 1a. Quests across planets, `Excludes`, `Next`, `Comm`, several quest files per hub, and the `tidy` fix. Core only, with tests (`quest_test`: `test_legacy_book`, `test_server_chain`).
     - New keys: `[quest]` takes `Planet`, `Excludes`, `Next`; `[step]` takes `Planet`, `CommFrom`, `Comm`. A hub's `Quests =` can repeat and can name a folder.
     - A hub run on its own, without the galaxy, has no planet. It treats every quest as local, so another planet's Legacy steps would count there.
   - [x] 1b. `use` steps and quest objects, and the comm window (protocol 61). Tests: `quest_test` (`test_use_steps`, `test_server_use`, and comms in `test_server_chain`); `stage5_quest_test.gd` draws the comm window.
     - A use step: `Kind = use`, `Object =` (its name), one `Position =` per object (`x z`, or `x z height` for one up a floor or down in a bunker), and optionally `Template =` (its look), `Count =` (how many of them; default all), `Gives =` (an item each use gives) and `Radius =` (reach, default 3 m). The quest file header in `tatooine_quests.ini` lists the keys.
     - Each object can be used once. The step's progress is a mask of the objects used, so the journal's saved format doesn't change. The log sends the current step's unused objects, and the waypoint points at the nearest.
     - Objects are per player: only someone on that step sees them. The client puts the template's model there if the planet's city export has that template anywhere (most terminals, crates and datapads stand in some town), else a small hologram, with a quest chevron over it. An object without a height stands on the floor under it, measured down from the player's height. One with a height stands on the floor at or below it (a cave's floor slopes), and can be used from up to 10 m under that height but not from a floor above (2026-11-28).
     - Comms reach the client in the quest sync (the latest 4, each with an id, so each is shown once). They're shown one at a time in a panel at the left ("Incoming transmission", the speaker, the text), and go to the log.
     - Templates no town places get their models too (2026-11-28): the city export (`swgtool export-city`) reads the hub's quest files, exports every `[step]` `Template` on that planet (its own or its quest's `Planet`) that its towns don't place, and lists them under `looks` in `<bake>.objects.json`; the client looks there after the towns' objects. A template that's a building or a creature still shows the hologram. Every look Tatooine's and Naboo's quests use stands in a town of theirs already (they were picked that way), so their lists are empty for now; later parts can use any template. A changed quest file also re-runs its planet's city export in the player build's recipe (`step_key` hashes a hub's `Quests` files).
     - Still to do: timed uses (a progress bar) are 1e.
   - [x] 1c. Reward choice. Tests: `quest_test` (`test_reward_choice`, `test_server_choice`); `stage5_quest_test.gd` picks and claims one.
     - A quest lists `Choice =` items (2 to 8) next to its fixed `Item =`s. When its steps are done it waits in the journal on the choice: the tracker says so, and the quest log shows a button per item and Claim Reward. Choosing completes it: the fixed reward, the chosen item, and its `Next` quests. Galaxies also had the window open by itself at turn-in; ours waits in the log.
     - The waiting quest is a journal entry past its last step and not done, so saved characters keep their format and a choice not yet made survives logging out. Quests that require it stay locked until the choice is made.
   - [x] 1d. `battle` steps and Skip (protocol 66). Tests: `quest_test` (`test_battle_steps`, `test_server_battle`); `stage5_quest_test.gd` confirms a skip.
     - A battle step: `Kind = battle`, `Battle = space` (the default) or `ground`, `Count`, and optionally `Win = yes` (only a victory counts) and `SkipTo =` (the ground version's quest id). It counts battles fought to the end from this planet's hub; leaving early doesn't count. Its waypoint is the nearest terminal that queues for that kind of battle.
     - A battle ends while its players are still in it, so the hub keeps each result by name and applies it when they're back, as it does their battle notice.
     - Every battle step can be skipped from the quest log (Skip Battle, then Confirm Skip; the tracker says so). With a `SkipTo`, the quest gives way to that one, taken in its place even though the two exclude each other; without one, the step passes. When space play is solid enough, the plan is to keep Skip only where the original had a ground version.
   - [ ] 1e. The special mechanics, each when its content comes up.
     - [x] **Lifts** (protocol 69, 2026-11-28). Tests: `services_test` (`test_lift`), `stage13_naboo_test.gd` (the vault's lift).
       - `swgtool export-city` writes each placed building's elevator cells (cells named `elevator…`) to `<bake>.lifts`: a footprint and the floors it stops at (floor heights more than a metre apart). Naboo has 21, six of them in Borvo's vault; the town buildings' lifts work too.
       - The World loads them with the map collision (`World::lift_at`, `lift_stop`), so server and client agree. Standing in a lift, the interact key rides up a floor (down from the top floor, or with crouch held); the server moves the player (`ServiceRequest::lift`) and the client jumps there as after travel. The hub shows the key to press.
     - [x] **Timers and checkpoint races** (protocol 70, 2026-11-28). Tests: `quest_test` (`test_timers_and_races`, `test_server_timers`, and the shipped ones in `test_tatooine_quests`); `stage5_quest_test.gd` draws the tracker's clock and builds a gate.
       - Any step can take `Time =` (seconds to finish it in, from its start). `Timed = yes` on the steps after it carries the same countdown on (Darklighter Cache's 15 minutes cover the looters and the terminals). Out of time, the quest goes back to the step whose `Time` it was (or `Timeout =`, a step number at or before it), with the clock started again, and says `TimeoutText`.
       - A race step: `Kind = race`, `Time`, and one `Position =` per checkpoint in order (2 to 32; `Radius` default 12 m). The first is the start: the clock runs from reaching it. Checkpoints count when passed on the way between two quarter-second checks, so a fast swoop doesn't skip one. Out of time, it's back to the start.
       - The server keeps each running clock in the journal entry (`QuestProgress::deadline`, its own seconds) and runs it in `QuestBook::tick`. Clocks aren't saved: back in the game, a timed step's clock starts over.
       - The quest log sends the seconds left and the limit; the tracker counts down under the step (red in the last 30 s), and shows a race's limit before its start. A race's next two checkpoints stand in the world as rings of light, the next one bright.
       - Pod Retrieval's courses aren't in the guide (only the beacons): we laid them out on open ground round Mos Entha, checked for buildings and slopes along every leg. Limits (70, 60 and 80 s) suit a speeder bike; a runner can't make them. **To check in game:** the Final Race leaves the Lucky Despot's plaza through the east gate's archway, which the footprint check counts as solid.
     - [x] **Using an item on someone** (protocol 71, 2026-11-28): Galaxies' "drag it onto". Tests: `quest_test` (`test_apply_steps`, `test_server_apply`, and Remodeling and Runaways in `test_tatooine_quests`).
       - An apply step: `Kind = apply`, `Item =` (carried), and `Npc =` (a hub person) or `On =` (a kill target: a creature or bandit type, a gang; optionally in an `Area`), with `Count`. `Consume = yes` takes one item per use; `Defeats = yes` defeats each creature or bandit it's used on (credited to the player: experience, loot, kills for other quests). Each creature or bandit counts once.
       - A `[quest]`'s `Grant =` items are handed over when it's taken (EV-9D9's datadisc). Quest items go back when it's done or abandoned, as before.
       - Standing in talking reach of one it's for, the interact key uses the item instead of talking (`QuestRequest::apply`, the entity). The hub says "Press E to use the Override Chip on Binary Load Lifter". The server checks the item, the reach and the target. A use that defeats checks first that it counts, so the kill can't count for the next step too.
     - [x] **Ambushes** (2026-11-28; server only, no protocol change). Tests: `quest_test` (`test_ambush_steps`, `test_server_ambush`, the Lars bomb in `test_tatooine_quests`), `wildlife_test` (`test_ambush`).
       - `Ambush = type count [waves]` on a step springs it when the step starts (on taking the quest, for its first step); `TimeoutAmbush` on a step with a `Time` springs it when the clock runs out. The type is a creature or bandit type id of the planet's spawns.
       - The hub's population spawns them (`WorldPopulation::spawn_ambush`) 15 to 22 m round the player, already after them, even a kind that never starts a fight. Like a bounty mark's, their dead stay dead. They're ordinary creatures and bandits otherwise: experience, loot, and kills for quests.
       - The server keeps each player's ambushes (`GameServer::AmbushRun`). When a wave is all dead the next comes, round where the player is then ("Another wave!"). A minute after the last falls (time to loot), or 10 minutes after it began, or once the player is 300 m away or gone, the rest are taken back.
       - A click-to-spawn ambush (Narmle's statue) is a use step followed by a step with the `Ambush`.
     - [x] **Guild factions** (2026-11-28; no protocol change). Tests: `quest_test` (`test_group_rewards`, `test_server_groups`); `stage5_quest_test.gd` (the Standing tab), `stage13_naboo_test.gd` (the RSF's quartermaster).
       - `game/items/guild_factions.ini` (in the catalog): Jabba the Hutt, the Swoop Racers, the Royal Security Forces (ranks Private to Lieutenant) and CorSec. Standing is kept with the factions' and towns' (`group:<id>`, the same seven standings); a rank as `rank:<id>`.
       - A `[quest]`'s `Reputation = <group> <amount>` and `Rank = <group> <rank>` (never lowered) are given on completion. Amounts are the guide's faction points times 20; a group's quests the guide gives none for get 1000. From the Legacy so far: Jabba about 11,400 (Honored), the swoop racers 3000 (Friendly), the RSF about 20,000 and Lieutenant.
       - A `[quartermaster]` with `Group =` sells the `[blueprint]`s with that `Group` for standing with it, as a town's does. Jabba's stands by Bib Fortuna in the throne room, the swoop racers' by Draknus in Mos Entha, the RSF's by Pooja Naberrie in Theed. Moved to them from the towns: Jabba gets Wayfar's cleaver and Mos Eisley's EE-3 and Bounty Hunter Armor; the racers get Mos Entha's renegade and scatter pistols; the RSF gets Theed's RSF sword. CorSec's pistol stays at Coronet until CorSec's part comes. Where a standing came down, the old price stays.
       - The quest log's Standing tab shows each group: its standing, how far to the next, and the rank. Not yet: a quest offer listing its reputation reward (a protocol change), and quests that need a standing.
2. **Sites and data checks**
   - [x] Check every site against the *Total Experience* snapshots. The checker is `E:\swbfo_work\legacy\site_check.py` and writes `sites.md` next to it. Results, 2026-11-28, for 97 sites:
     - **About 14 exist as the Legacy's site.**
       - 9 interiors: Jabba's palace, Theed palace, the Squill cave, Lok's droid-engineer cave, Coronet's Capitol, the Wayfar and Moenia cantinas, Tosche Station, the hermit's house.
       - About 5 outdoor spots: the krayt skeleton, the Sarlacc, the Lars homestead's harvesters, the Gungan ruins by Boss Nass, a tent camp on Lok.
     - **Everything else was server-spawned in Galaxies.** That's about 75 sites, including nearly every bunker, cave, camp and lab. The other snapshot "hits" are coincidences (Jedi shrines, gravestones, guild halls). Only Kashyyyk has buildout tables in *The Total Experience*.
     - **Templates exist to place them with.** *The Total Experience* has generic interiors: caves `general/cave_01..08` (plus the damprock, ice and mirror variants) and `tatooine/cave_tatooine_style_*`; bunkers `general/bunker_imperial_*`, `bunker_rebel_*`, `bunker_small_outpost_*`, `bunker_research_facility_01`, `bunker_warren_01`. It also has some that match by name: `naboo_pirate_bunker`, `rori_cobral_bunker`, `rori_garyn_bunker`, `corellia_nyax_bunker`, `corellia_drall_cave`, `talus_*_bunker`, `lok_evil_droid_engineer_cave`, `tatooine_tusken_bunker`.
     - **City exports only cover towns** (the hub and its `Town =` areas). So even the sites that are in the snapshot but outside a town (Jabba's palace, the Squill cave, Lok's cave) aren't in the game yet.
   - [x] **Site export tooling** (2026-11-28):
     - `export-city --site`, a hub file's `[place]`, deep rooms keeping their terrain (`site_room_depth`, 6 m), and site areas winning over a town's.
     - `rebuild_imported_assets.py` reads `game/hubs/legacy/sites/<planet>.ini`.
     - Tested on Tatooine with the Squill cave, Jabba's palace and a placed small-outpost bunker for Viagon Shinn. All three export with their interiors and doors. The bunker opens only an 11 × 18 m entrance patch; the cave opens about 1,300 m² over its shallow parts (still to be checked in game).
   - [ ] **Every Legacy site in the export.** The site files are written: 74 sites on Tatooine, Naboo, Corellia, Talus, Rori and Lok, 67 of them with placed objects.
     - They come from a generator kept with the inventory (`E:\swbfo_work\legacy\make_sites.py`), which picks templates by size (see the inventory README) and reports each placement's terrain.
     - A building or bunker on more than 6 m of relief moves to the flattest spot within 80 m, at least 25 m from the site's other buildings. Galaxies flattened the ground under its points of interest; our bake keeps the terrain as it was. Quest steps inside a site get positions from our placed building, not the guide's.
     - Caves stay where the guide puts them, in their hillsides. So do small props.
     - Camps aren't placed: Galaxies' camp templates name no model (its server assembled them from props), so camps are our bandit-camp spawns, with props later if wanted.
     - Exported and installed (2026-11-28): all 67 placements are in their planets' objects, and the asset check finds nothing missing. Still to do: a look at each site in game (cave mouths, bunker entrances on their ground, the moved buildings). One data file (planned: `game/hubs/legacy/sites.ini`) with each site's planet, centre and radius, and for a missing site the template to place, its position and its yaw. `rebuild_imported_assets.py` exports them like towns: `export-city` gets each site as an `--area`, plus a new option to place templates the snapshot lacks. That gives them the same collision, interior rooms and terrain holes as town buildings. Caves may need the terrain shaped around their mouths; check with the first one. `tools/swg` is shared with the distribution/backend session, so coordinate with it first.
   - [ ] The enemies the Legacy names (swoop gangs, Valarians, Skaak Tippers, Mummers, ...) against our spawn files.
   - [ ] Legacy rewards against the item catalog.
3. **Content, part by part.** Each part ships playable: NPCs placed, quests written, sites and enemies in place.
   - [ ] Part 1 (Mos Eisley; follows the user's starting quests)
     - [x] The main line, 12 quests (2026-11-28): A Speeder For Me (Han's four wrecks), Talk to Pall, Bib's Offer, Short Walk, Respect, Find Dunir, Special Delivery, Find Reimos, Digital Infection, Shipping Out (a pick of seven weapons), and Starting the Search (Rebel or Imperial, excluding each other).
       - **Trehla Keelo offers the first quest for now.** In Galaxies, Han called on landing; here the user's starting quests will hand off to it with `Next`.
       - **People:** 8 in Mos Eisley, Captain Bastra in Anchorhead and Commander Barrezz in Bestine, at the guide's coordinates, with Total Experience looks (Tatooine's people export has them). **Enemies:** the swoop gang (a camp south-east of town; the guide gives none) and Durr Roddack and Brok Ziamzun (camps at the guide's spots), in `legacy/spawns/tatooine.ini`. **Item:** Jabba's Coin.
       - **Bib's Offer** takes the guide's first answer only ("do what he says"); its other two branches aren't in the guide.
       - **Jabba faction** is standing with Jabba (Respect 1000, Special Delivery 400, Digital Infection 500, Shipping Out 1500). **Left out of rewards:** the Vehicle Customization Kit (cosmetic), the Multi-Scope and the Bio-Sensitive Paste (nothing like them in the catalog). The XP-38 landspeeder is our XP-34. Experience and credits are a fifth of the guide's.
       - **Still to check in game:** White Thranta Shipping's terminals and receptionist stand outside the placed warehouse (and the guide's terminal spots, where nothing stands), until its rooms are looked at; the medical computer's coordinates are a guide typo, so it's put with the others. The tests check every person, item, enemy and quest link the quests name (`quest_test`), and that the hub loads them (`stage5_quest_test.gd`).
     - [x] The side chains, 25 quests (2026-11-28): If It Helps (from Vourk), the mayor's choice of three (Wild Vermin, Menacing Hooligans, Tusken Raiders, excluding each other), and the three chains.
       - **Animal Control** (Entha Kandela): The Census, Give me Some Skin, Bug Hunt, Dem Bones, Rill Thing, Mighty Mites, then the mayor. The guide gives the infested areas no coordinates, so the census visits the planet's own vermin lairs around town.
       - **Tusken Raiders in Mos Eisley** (Purvis Arrison): four Tusken Recon quests (chained with `Next`), then Zealots, Soldiers and Warriors, then the mayor.
       - **Hoodlums, Hoodlums Everywhere** (Peawp R'dawc): No Respect!, Moisture Thieves, Run Out the Gunrunners, Pod Investigations, Identity Theft, and Thieves and Thugs and Hoodlums, Oh My! (Viagon Shinn), then the mayor.
       - The mayor's choice only points the way: the three givers offer their chains to anyone, so none of the content is locked behind the choice.
       - **Enemies:** tempest rills and rockmites (Total Experience has both looks), Tusken zealots, soldiers and warriors (camps at the guide's recon points), desert swoopers and their leader, scavengers, water thieves, gunrunners, error-prone battle droids, escaped criminals, and Viagon Shinn's gang. **Items:** infected skins, worrt bones, rockmite egg sacks, vaporator keypads, stolen ID cards.
       - **Placed without the guide's coordinates:** the rill and rockmite lairs, the desert swooper leader's camp ("nearby"), and the crashed prison shuttle.
       - **Camps can stand indoors:** a camp's `Height` (game y) puts its members on the floor at or below it, not on the terrain. Shinn's guards and Shinn stand on the floor by the bunker's inner door (y -6.8, from the export). The guide puts Shinn "at the bottom"; that waits for a look at the bunker's rooms in game.
   - [x] Jabba's Theme Park, 7 quests (2026-11-28): Reelo Baruk, Ree-Yees, Ephant Mon, Porcellus, Barada, Bib Fortuna, then Jabba, each requiring the one before. Part 2's Tracking the Head will require `jabba_7_jabba` (the original's Badge of Trust).
     - **Jabba's court** stands in his palace (people in `wayfar.ini`, the nearest town), with Galaxies' own looks for Jabba, Bib Fortuna, Reelo Baruk, Ephant Mon, Porcellus, Barada and EV-9D9's template for later. Their heights are the palace floors by the nearest inner door in the export; Ree-Yees has no spot in the guide. **Romo Vax** waits in Wayfar's cantina.
     - **Enemies and camps:** tier-4 Valarian thugs at their compound west of Bestine, an Alkhara camp by the palace (the guide gives none), the sand splitters at their cave, the Sennex pirates, guards and slavemasters (in the bunker's lower room), Porcellus's game (rock beetles, mountain squill, dragonet runts, zucca boar; dune lizards are the planet's), the Valarian pod racers (in their bunker's lower rooms) and Doane Watki, the Wayfar spies, Dewall Paez, Romo's henchmen and Romo, and Lady Valarian's seven lieutenants at the guide's spots.
     - **Items:** Ree-Yees's bell, Sennex key chips, doctored fuel cells, Romo's data disk. **Jabba faction:** 1000 standing per part. **Rewards left out:** the Stolen Ring and Planetary Positioning System (nothing like them), Barada's kit (cosmetic). Bib's Boots are marauder raider boots.
     - **Guide typos:** the bell is put at the sand splitters' cave (the guide's -6978 -5577 is 150 m off), and the Sennex cargo room is the placed bunker's lower room.
     - **Still to check in game:** the court's places and floors, the camps at the sand splitters' cave mouth, and Romo Vax at his hideout.
   - [x] Part 2 (20 entries), in three slices:
     - [x] **Tosche Station to Watto**, 9 quests (2026-11-28): Tosche Station, Lar's Homestead, Flowers for Shmi (optional, from Sorna), Jawa Tracks, Valarian Haul, Darklighter Cache, Rebel Spy or Agent of the Empire (Jem Lavar offers the version for the side met in Starting the Search), and Go See Watto. Both sides' Starting the Search hand off to Tosche Station.
       - **People:** Cuan Talon, Sorna, Janus, Zef Ando, FA-2PO, the Darklighter guard and Jem Lavar (in `anchorhead.ini`), and Watto in Mos Espa. The Total Experience has no Toydarian, so a merchant stands in for Watto.
       - **Enemies:** raiders at Janus's warehouse (the planet's Desert Demons), modified battle droids at Zef's harvester, sand people by the sandcrawler, the Valarian smugglers' depot (two camps, one at its pallets), Valarian looters at the Darklighter cave, and the gunrunners around Jem. **Item:** the Jawa encryption keys.
       - **Timers (phase 1e, done):** five minutes for the harvester's droids and bomb, fifteen for Darklighter Cache. When it goes off, ten greater desert womp rats come (`TimeoutAmbush`, phase 1e). **Not yet:** the Grace of Shmi buff. **Rewards:** the gadgets are our weapon and armor modules; Hugo's Bodyspray (cosmetic) and Valarian Haul's Rebel faction are left out.
       - **Placed without the guide:** Shmi's grave and Zef's datapad (by the homestead), the Jawa leader's datapad (at the sandcrawler), and the cache's five terminals (around the cave mouth until its rooms are checked).
     - [x] **Watto's errands**, 7 quests (2026-11-28): Watto's Bargain, Body Building (a speeder bike), Leg Work, Pod Retrieval, Repo Man, Squill Diving (a pick of seven weapons), each requiring the one before, all from Watto; and Wald's Woes (optional, from Wald).
       - **People:** Wald, Pegin Dulin, Syndil Na'Marr, Pah and Qord D'Baelor in Mos Espa; An'Kwee and Draknus in Mos Entha; C4-ZX at the Jawa traders, the injured miner and the downed pilot out west.
       - **Enemies:** junk thieves west of Mos Espa, Tuskens at the miners' camp, the Tusken camp (its tent is placed) and the podracer wreckage, Kleetus by Pah's speeder, squill in the Squill cave, greater mynocks and the Laser Flit gang. **Items:** Watto's missing part, swoop parts.
       - **Lairs can stand indoors too:** a lair's `Height` puts its creatures on the floor at or below it, as a camp's does. The cave's squill are on the floor of its deepest placed room (y about 90, by the snapshot's squill lair), and so is the old man's part: the guide's room (35 -213) isn't in the snapshot's cave. To check in game.
       - **Races (phase 1e, done):** the three are checkpoint races against the clock, on courses we laid out from the guide's beacons. **Rewards left out:** the Glycogen Supplements, Fitness Drink, Easy Reference Book Chip and Infrared Electrobinoculars (nothing like them). The races' Swoop faction is 3000 standing with the swoop racers, Pod Retrieval's. The miners' camp has no spot in the guide (put north-west of the Jawa traders).
     - [x] **EV-9D9 and the droid**, 6 quests (2026-11-28): Tracking the Head (from Jabba; needs Squill Diving and `jabba_7_jabba`), Shock Rods (Malakili), Remodeling (EV-9D9), Runaways (Space) or Runaways (Ground), and Putting It Together (Watto; both Runaways hand off to it).
       - **Runaways** is the original's choice: EV-9D9 offers both versions, which exclude each other, and the space version's battle step (`Battle = space`, any space battle from a Space Terminal) skips to the ground version.
       - **People:** EV-9D9 and Malakili in the palace (`wayfar.ini`), the binary load lifter walking the Valarian high-security area (`bestine.ini`). **Enemies:** Tuskens at the hermit's house, Jundland eopies (for livers), Rando M'Cabe in his building, three runaway droids in the Darklighter cave (none of them fight unless pressed). **Items:** eopie livers, the override chip.
       - **Items used on someone (phase 1e, done):** the override chip goes into the load lifter, and EV-9D9 hands over a datadisc that shuts each runaway droid down (the original had them killed after). **Not yet:** Shock Rods' parts come in order (the original let them come in any). **Rewards:** the gadgets are armor modules; the Re-assembled R2 Unit is a companion droid. The pilot route to Tracking the Head (Jabba faction from space missions) isn't ported.
   - [ ] Parts 3-5 (Naboo; Parts 3 and 4 done), in `legacy/quests/naboo.ini` and `legacy/spawns/naboo.ini` (Theed's hub loads it; its towns hold the people)
     - [x] **Part 3's opening: Panaka and Typho**, 10 quests (2026-11-28): To Naboo (Rebel: Wilson Tchorshel; Imperial: Lt. Maximilian Vox, both in Kaadara), The Tip-Off, Tipping the Balance, Report to Lieutenant Colonel Typho, his three routes (Typho: Stronghold, Typho Police Work, or the royal marine way: Patrolling for Typho, then Naboo Pirates Attack), and Report to Pooja Naberrie.
       - **From Tatooine:** Putting It Together names both To Naboo versions as `Next`, and only the side met in Starting the Search starts. A `Next` quest that isn't open to the player (another side's, or already taken) now passes quietly instead of asking them to make room in the journal (`QuestBook::open_to`).
       - **Typho's routes** exclude each other. Patrolling's space battle skips to the Stronghold; Pirates Attack's skip just passes its battle (its route already excludes the Stronghold).
       - **People:** Tchorshel, Vox and Colonel Panaka in Kaadara, Typho in Keren, Pooja Naberrie on the plaza before Theed Palace (the guide's spot, outside the building). The Total Experience has Pooja's own look; Panaka and Typho wear Royal officer and security looks (its RSF captain and officer are female).
       - **Enemies:** the Skaak Tippers and Jonni Skaak (at the war bunker, its lower room, the weapons meeting, and the hideout's grounds, middle floor and bottom), and the Maulers (reusing Naboo's own) at the stronghold, with Mauler Lords and the Usurper in our placed bunker's rooms, and Police Work's two camps. **Items:** the Skaak radio and weapon crates, Mauler communiques and decoder.
       - **Rewards:** the Targeting Assistance Memory Stick is a precision barrel module; the RSF Jacket is padded armor; the Fragmentation Grenade is ours. Left out: the Filled Pastry (nothing like it). The RSF badges are ranks with the RSF, and Naboo security faction is standing with it (phase 1e). The guide gives no experience for Typho's routes, so they get about Tip-Off's.
       - **Simplified:** the radio is "activated" by going to the meeting it points at; the eleventh Skaak's radio drops from the next one after ten.
       - **Still to check in game:** the device in the war bunker's basement (y −220) and the Skaaks in its lower room (−213), the hideout's floors (−233, −241), the stronghold bunker's rooms (y 27 and 23; it stands about 115 m north of the guide's stronghold), and the RSF computer up in Theed Palace (y 18).
     - [x] **Pooja's tasks**, 17 quests (2026-11-28), both offered by Pooja Naberrie:
       - **The terrorist attack:** Report to Major Franchels, Help with the Aftermath (terrorists, seven bombs, the hospital's pallets to six medical droids), Report to Sergeant Bragg, Tap the Communication of the Four Major Criminals (each gang's hideout and antenna panel), Report to Lieutenant Dunnels, Neural Boosters (fifteen Xharnoh plants, nightspider venom, Mummer toxins, the refining station), Report to Sergeant Brunser, Bring Terror to the Terrorists (the Mummer bunker's nine bombs, Crimson Vaighn and Jaye Hawkson).
       - **Hugo Eckner's son:** Go Speak with Hugo Eckner, Everyone Hates Borvo, Go to Toff Henrou, Doing Skaak Tipper Dirty Work, Return to Hugo, Go to Jorgellansel, Doing Darkwalker Deeds, Back to Hugo, Rescue Karl Eckner (three codes in order, then Hugo and Pooja).
       - **People (all in `theed.ini`):** Franchels, Bragg (in the cantina), Dunnels (upstairs in the palace), Brunser (by the starport hangar), Hugo (inside the palace), Toff Henrou (behind the cantina; the guide gives no spot), Jorgellansel, and Karl at the bottom of the Darkwalker cave.
       - **Interiors from the export's portals:** each placed cave's and bunker's rooms, with their floors, come from the building's portals (where two cells meet). The quests' panels, terminals and bombs and the gangs' camps stand in those rooms. The war bunker's device moved to its basement (y −220) this way.
       - **Enemies:** terrorists, the Darkwalkers (with Scoffs, Ruffals, Sentinels, and Solon Gaw, Critolus Masse and Marcus Gaw in the deep rooms), the Skaak compound's Freejacks, Vanguards and researchers, the Mummers (Salvers, Banes, Toxers, Crimson Vaighn, Jaye Hawkson), Borvo's gang and Kerollus Preen (in the bunker's basement; the guide's spot is far from it), and nightspiders. **Items:** nightspider venom, Mummer toxins, droid parts crates, Darkwalker security cards, Skaak research notes.
       - **Rewards:** Brunser's Inertial Fluctuator Kit and High Power Barrel are armor-plating and precision-barrel modules. Left out: the Personal Poison Inoculator, Hugo's Bodyspray, the Theed Crest, and the badges. Doing Darkwalker Deeds has no reward in the guide; it gets Toff's.
       - **Still to check in game:** everything indoors: the cave's rooms (its mouth faces north at −4290 4368; Karl is in the dead end at about −4350 4135), the compound's and the two bunkers' rooms, Hugo's and Dunnels's floors in the palace, and Bragg's alcove.
     - [x] **The escaped murderer: Lt. Khartoor**, 4 quests (2026-11-28), ending Part 3: Report to Lt. Khartoor, Find an Escaped Murderer, Chase an Escaped Murderer, Catch the Escaped Murderer.
       - **Opens after both of Pooja's tasks:** Bring Terror and Rescue Karl each name Report to Lt. Khartoor as `Next`, and it requires both, so whichever chain ends second starts it.
       - **The hunt:** Hunnos's peddlers south-west of Theed, six stash crates on the West Side, his brother's ledger at the speeder wreck, Derm Worrit in Borvo's bunker (its rooms, y 17.5), Corellian ale from the cantina for his father Ados by the falls; then the Muskeg Gungans' three camps and Dubbin Sharr, eight Skaak Tippers and seven Mummers; then the ranch's pirate savages, butchers and muggers, and Hunnos.
       - **Places:** five of the guide's six stash spots fall inside Theed's buildings, so each crate stands in the street nearest it (1 to 18 m). The guide's ale crates are at the cantina's front door; ours are just inside, in the foyer. The **ranch** is a new site: a small Naboo house below the cliffs (`legacy/sites/naboo.ini`), 42 m north-west of the guide's spot, which has 6.3 m of relief. Hunnos is in its back room (floor y −193.3). The Muskeg camps are a site too, so the snapshot's Gungan ruins there get exported. The speeder wreck isn't in the snapshot; the ledger is a datapad at the guide's spot.
       - **People (in `theed.ini`):** Lt. Sundria Khartoor by the mission terminals near the starport (an RSF security look), and Ados Jarkey. **Enemies:** the peddlers, Derm Worrit, the Muskeg Radicals, Fanatics and Zealots and Dubbin Sharr (the Total Experience's Gungan looks), the ranch's hired guns and Hunnos Jarkey. **Item:** Corellian ale.
       - **Rewards:** the Vita-Protein Injection is a Performance Stim; Pooja's Grenade is a thermal detonator. Left out: the RSF Lieutenant badge.
       - **Still to check in game:** the ranch house and Hunnos's room, the Gungan looks (exported without separate clothes), the West Side crates (one is beside a raised walkway at y 25), Khartoor's street (y 6), and Derm Worrit's room.
     - [x] **Part 4: the RSF computer, droid modules 1-2**, 3 quests (2026-11-28): RSF Mainframe (Pooja opens it after the escaped murderer), Old Republic Droid Modules: The Mouse Droid, and Borvo's Battle Droid. Each module's quest starts when the last one ends at the RSF computer (the Typho Police Work terminal in Theed Palace).
       - **The Mouse Droid:** one Old Republic mouse droid (passive) in the Kaadara hideout's computer room (floor y −241.4); destroying it gives the Positional Awareness Triangulator Chip. The guide's spot (6610 7104) lies outside our placed hideout.
       - **Borvo's Battle Droid:** Borvo the Hutt in the back room of Moenia's cantina (the guide's spot is its front door), then his vault: eight security terminals and the droid control terminal in our placed warren's rooms, from their floor nodes in the export. The vault holds battle droids, an IG assassin droid, murra, a rancor and the Enraged Acklay (in the deepest room you can reach). The guide's R2 units are left out.
       - **Lifts:** the warren's lower floors (below y −22.6) are reached only by lift. The quest was placed before lifts existed (1e), so it keeps to the four floors you can walk to; its deeper rooms are open now and could take the acklay and the control terminal.
       - **Rewards:** experience and credits only, as in the guide. **Item:** the triangulator chip.
       - **Still to check in game:** the mouse droid's room, Borvo's back room, the vault's terminals and the acklay's room.
   - [ ] Parts 6-12 (Corellia)
   - [ ] Parts 13-16 (Talus)
   - [ ] Parts 17-18 (Corellia, Rori, Lok), plus the Meatlump Themepark's opening quest

## Open items

- Missing from the guide: Bib's "Find Trehla" and pilot-trainer branches, the Jonni Skaak side quest, the Meatlump Themepark opening quest, and a few spots without coordinates.
- Creature tiers mean two things: missions show a lair's tier as level 1 + 8 x (tier - 1) (tier 4 is level 25), while bounty and faction missions take a tier every 25 levels; and every planet's creatures run tiers 1-4 (Lok 5). With levels now Galaxies', planets should climb (Corellia and Talus 30-45, Rori 45-55, Lok 65) and the level-gap modifier DESIGN.md describes is still to be written.
- Mission ids (`mission:lair:3`) mean a different lair on each planet. A mission taken on one planet and carried to another is wrong today. This is unrelated to the Legacy, but turns up next to the planet work.
