# Themeparks

**Status: built (2026-12-12), every part but what T2's and T3's "Not yet" lists still hold and the Clone Relics' Nym starmap (T10). Before it: only what [Legacy](LEGACY.md) ported (Jabba's Theme Park, the Meatlump Themepark's opening). The user approved every recommendation and proposal in [Decisions](#decisions) on 2026-12-11.**

Galaxies' themeparks are its long, hand-written quest chains: a cast of named characters in one stronghold, each giving a handful of missions, ending in a badge and rewards. This plan lists every one Galaxies had, what our files and the web say about each, and how to port the rest.

Facts marked *(TE)* come from our Total Experience files (`tools/manifests/swg-total-experience-2005.tsv`, `string/en/*.stf`, the world snapshots `snapshot/<planet>.ws`). Facts marked *(web)* come from the wikis listed under [Sources](#sources). Anything marked **proposal** is ours.

---

## The roster

Galaxies' own themeparks, in the order they're levelled:

| Park | Planet, start | Era | Levels *(web)* | Here today |
|---|---|---|---|---|
| **Jabba's** | Tatooine: Jabba's Palace, Reelo Baruk at -5899 -6226 | launch; NGE redo | 25-30 (ours 18-22) | **Done**: the NGE version, 7 parts ([Legacy](LEGACY.md)) |
| **Nym's** | Lok: Nym's Stronghold, 475 4766 | launch (Nym, Kole, Jinkins); revamped later ("Stronghold of the Lok Revenants") | 58-65 | **Done** (T2, 2026-12-11); its collections T6 (2026-12-12) |
| **Meatlump** | Corellia: Coronet, the Meatlump Hideout at -516 -4436 | Chapter 10 / GU10 | 65-72 | **Done** (T3, 2026-12-11) after the [Legacy](LEGACY.md)'s opening (part 18); its collections T6 (2026-12-12) |
| **Imperial** | Naboo: the Emperor's Retreat, Kaja Or'Zee at 2407 -3945 | launch; NGE redo | 75+ (Legends: 85+) | **Done** (T4, 2026-12-11); its badges T6 (2026-12-12) |
| **Rebel** | Corellia: the hidden Rebel base, -6508 5985; then Lok, Dantooine, Yavin 4 | launch; NGE redo | 75+ (Legends: 80+) | **Done** (T5, 2026-12-11) |
| **Marauder** | Endor: the Marauders' Stronghold (Szingo at -4618 -2294); Restoration starts it from Cindel at the Research Outpost (3153 -3462) | NGE | 80+ | **Done** (T7, 2026-12-12): SWG Legends' version, from the stronghold |
| **Witches of Dathomir** | Dathomir: Omogg's Representative at the Trade Outpost, 552 3074 | GU18.2 (prologue) and GU19, December 2010 | 80+ | **Done** (T8 and T8b, 2026-12-12) |
| **Quarantine Zone** | Starts in Mos Eisley (Jabba's Comlink on a dead biologist, 3327 -4999); the zone is an Imperial quarantine on Dathomir | NGE (update not found) | not given (ours 80-92) | **Done** (T9a-T9c, 2026-12-12): the story, the zone's rules and its side content |

Three more are filed as themeparks by the emulator wikis, but each is an emulator team's own work, not Galaxies':

| Park | Whose | What it is *(web)* |
|---|---|---|
| Valarian | SWG Legends (only their wiki lists it; to confirm) | Lady Valarian at the Lucky Despot: Kavas's and Ind's chains, then Valarian's own (Thrust, Parry, Fencing), CL 85 |
| Jedi Themepark | SWG Legends (dev updates 2020-02 and 2025-05) | Prologue for everyone (Advar Relby, Aurilia; Master Koa, Yavin 4) and "Rise of the Forgotten" for Jedi, with heroics |
| Celestial Temple | SWG Restoration ("Restoration exclusive custom content") | Crafter questlines on Yavin 4 for elite harvester and cargo-hold schematics |

### What the Total Experience files hold

The client files a good deal under `theme_park`. All of it was dumped with our STF parser's format (`tools/swg/string_table.cpp`) for this plan:

- **Imperial, pre-NGE**: `theme_park_imperial/*.stf` holds the whole conversation of all seven givers (Kaja Or'Zee, Loam Redge, Lord Hethrir, Thrawn, Veers, the Emperor, Darth Vader), and `quest_details.stf` holds the summary of each of the 38 missions ("LORD HETHRIR wants you to KILL the counterfeiter and RETURN with the HOLODISC"). There are templates for the givers, the Emperor's Hands, the Royal Guard and the retreat's herald.
- **Rebel, pre-NGE**: `theme_park_rebel/*.stf` holds eleven givers (C-3PO, Qual'do Herm, Lt. Lance, Wedge, Leia, Nien Nunb, Han, Ackbar, Mon Mothma, Dodonna, Luke) and 48 mission summaries. `theme_park_corellia/qualdo.stf` is Qual'do Herm's recruit conversation.
- **Jabba's, pre-NGE**: 27 mission summaries and the givers' conversations, with G-5PO and 8-LOM (the reset NPC). The NGE version is the one we ported.
- **Nym's, pre-NGE**: `static_npc/lok/nym.stf` (Nym's four jobs: the Bloodrazors, the Canyon Corsairs' diversion, the stolen Imperial data, the AT-AT), `theme_park_nym/messages.stf` (Kole's filtered gases, Jinkins's droid memory module, the research lab's pass key, hard drive and IMGGCUs, a card game) and the technicians' conversations. The NGE version's opening (Jinkins's mine filter, Kole's research data and IMGGCUs) grew out of this.
- **Shared**: `theme_park/messages.stf` (completion and reset lines), the three **record keepers** (`conversation/theme_park_record_keeper_*.stf`: they reset a player's service so they can redo a park), `theme_park_name.stf` and `theme_park_detail.stf` (the famous characters' names and look-at text).
- **Nothing** for Meatlump, Marauder, Witches or the Quarantine Zone, which came after the Total Experience. Their looks are partly missing too (below).

The world snapshots place every themepark building already, at the wikis' coordinates:

| Site | Snapshot template, position *(TE)* |
|---|---|
| Emperor's Retreat | `naboo/shared_emperors_retreat.iff`, 2421 -3941 (its rooms: Vader's, Hethrir's, the Emperor's, the inquisition chamber; `thm_nboo_thed_emp_retreat_*`) |
| Hidden Rebel base | `military/shared_rebel_hideout_themepark.iff`, -6506 5990 |
| Nym's Stronghold | `lok/shared_nym_stronghold.iff`, 475 4790; Nym's mercenary bunker (916 -4185) and pirate cave (-2996 -668); General Otto's base (-1871 -3085) |
| Abandoned Rebel base, Dantooine | `military/shared_military_abandoned_police_station_rebel.iff`, -6827 5539 |
| Temple of Exar Kun | already a landmark (`landmarks/yavin4.ini`) |
| Marauders, Endor | the NGE stronghold is in Endor's snapshot after all (King Terak's `dant_large_rock_hut`, Charal's `dant_large_mudhut`, the tents, -4790..-4552 x -2305..-2241); also `general/shared_endor_marauder_orphans_cave.iff`, -6926 689 |
| Nightsister and Singing Mountain strongholds | already landmarks (`landmarks/dathomir.ini`) |
| Lucky Despot | `tatooine/shared_lucky_despot.iff`, 3383 -4595 |

### Content filed under `theme_park` that isn't a themepark

These are smaller quest sets, but the client keeps them with the themeparks. They're [T10](#t10-the-smaller-sets-optional), since built; what Galaxies' other quest givers had is [T11](#t11-galaxies-own-quest-givers-and-the-last-set-pieces):

- **Bestine**: the museum curator's four thefts (a Tusken robe, a chief miner's armor, a mineral scanner, a piece of the Hutts' first feast) and Om Aynat's four escorts (a supplier, an advocate, a chef, a Dune-Hearts client) *(TE: `theme_park_bestine/*`)*.
- **Cries of Alderaan**: the Galactic Civil War story arc's acts 2 and 3, Rebel and Imperial, about Dr. Vacca's Dead Eye drug (decoders, a grav unit repair, a flora warehouse, a research facility to blow up) *(TE: `theme_park/alderaan/act2`, `act3`)*.
- **The Warren**: the Imperial research facility dungeon on Dantooine (passkeys, cell 21342, Colonel Bors Teraud) *(TE: `theme_park/warren/*`)*.
- **Racing**: six timed tracks: Mos Espa (Tatooine), Agrilat Swamp (Corellia), Keren (Naboo), Lok, Narmle (Rori) and Nashal (Talus) *(TE: `theme_park/racing/racing.stf`)*.
- **Epic quests**: Hero of Tatooine (the Mark of Altruism, the hermit and the farmer's family), the Krayt Skull (Borvo the Hutt and Huff Darklighter), the Zicx bug bomb (Rori), and the Clone Relics' Nym starmap *(TE: `quest/hero_of_tatooine/*`, `epic_quest/*`, `quest/ground/ep3_clone_relics_nym_starmap_*`)*.
- **The royal kidnapping**: one noble to free from pirates *(TE: `theme_park/royal_kidnapping/nobles.stf`)*.

---

## Decisions

The user's choices (2026-12-11), each the recommendation below:

1. **Which version of the Imperial and Rebel parks.**
   - **(Recommended) The NGE versions**, as with Jabba's: they're the parks the Legacy hands players to, they're levelled like the NGE planets we climb to ([Legacy](LEGACY.md): planets climb to NGE ranges), and the Rebel park's every step has coordinates *(web)*. Their dialogue is written by us from the walkthroughs.
   - Or **the pre-NGE versions**: every line is Galaxies' own *(TE)*, 38 and 48 missions from one stronghold each. But the missions' destinations were the server's, so we'd place all of them ourselves.
   - Either way, the pre-NGE text gives each famous character their own voice in greetings and look-at text.
2. **Whether a faction park needs the player declared.** The NGE parks need the player Imperial or Rebel and on duty/combatant. **Proposal:** the player's side (`Standing = rebellion ...`, as Valarian Haul already uses) and nothing about duty, since our faction PvP is opt-in. A player who's neither gets the record keeper's "you don't have the proper standing".
3. **The emulator teams' parks (Valarian, Jedi, Celestial Temple).** **Recommended: left out.** They're other fan projects' own writing, not Galaxies'. A Lady Valarian chain of our own, written fresh, is possible later.
4. **The smaller sets (T10).** **Recommended: in, after the eight parks**, the Bestine and Hero of Tatooine sets first, since Tatooine is the starting planet.
5. **Parks whose enemies have no look in our files.** Meatlumps, deathtroopers and the undead, the Voidsisters and the Lok Revenants aren't in the Total Experience. **Proposal:** stand-ins from Galaxies' own humanoid templates, as the Meatlump stooges already use (`corellia_spawns.ini`: Aqualish and Trandoshan thugs), named for what they are.

---

## How it's built

Each park is built the way the [Legacy](LEGACY.md) was, and with its engine:

- **Research first, kept outside the repo.** A quest-by-quest inventory (giver, steps, coordinates in Galaxies coordinates, rewards, the guides' typos marked) in `E:\swbfo_work\themeparks\<park>.md`. It's compiled from third-party guides, so it stays out of the public repo, as the Legacy's does. Sources in order: our TE strings, swgr.org's and swglegends.com's park and quest pages, then other walkthroughs. swg.fandom.com and the old Stratics archive refuse automated fetches (HTTP 402 and 403), so pages from them come in by hand if needed.
- **Data layout**, as the Legacy's: `game/hubs/themeparks/quests/<planet>.ini`, `sites/<planet>.ini` (`export-city --site` areas for the strongholds, camps and bunkers) and `spawns/<planet>.ini`, loaded by every hub (`Quests =` repeats). Givers stand in their town's or site's file as `[npc]`s.
- **Factions and currencies**: each park's patron is a guild faction (`game/items/guild_factions.ini`, `group:<id>`, ranks as titles) with a quartermaster. Galaxies' park currencies (Meatlump Lumps, Nym's tokens, the clans' favor) become that group's standing, spent at its quartermaster.
- **Rewards**: experience and credits a fifth of the guides', as the Legacy's. Since bug report 150 (2026-12-20) the experience is two fifths: it doubled everywhere but the Legacy. Items map to ours. Nothing cosmetic-only: paintings, rugs and graffiti are house decor (the decor exception, [Housing](HOUSING.md)); wearables become equipment with stats; a badge is a completed-quest id plus a rank title.
- **Levels**: a park's enemies are its own level, whatever the planet's range (as Jabba's 18-22 court on Tatooine).
- **Checks**: `quest_test` for each chain; `swbfo_hub_audit --quests` (every spot reached) and `--kills` (each kill step clearable without respawns); `fit_spawns` for camps; a look in game at each stronghold's rooms.

### Engine additions

What the parks need that `core::QuestBook` doesn't do yet:

| Feature | For | Phase |
|---|---|---|
| **`escort` steps**: a quest person follows the player to a place, at walking pace, and must arrive alive. The step fails (back to its start) if they die or are left behind (80 m for 10 s), and an `Ambush` can spring on the way | Imperial (prisoners, the governor, the handmaiden), Rebel (scientists, defectors), Bestine (Om's four), Witches, the pre-NGE Jabba lines Legacy talked around | T1, done |
| **Record keepers**: a person who resets a park's quests (completed ids and their items) so it can be done again, with the warning Galaxies used | each park (Wurson Harro, Falton Molard, 8-LOM in TE) | T1, done |
| **Branching endings**: one choice ruling out the others, each with its own badge and reward, and a way back to try another | Marauder's three endings (SWG Restoration's; not built, T7), the Witches' clan choice, Valarian's Kavas or Ind | T1, done (`Excludes =` and a reset) |
| **Daily repeatables**: a repeatable quest with a cooldown (`Cooldown = 20h`) | Nym's and Kole's and Jinkins's dailies, the Meatlump maintenance area, the Witches' group repeatables | T1, done |
| **Group steps**: a kill or use step that counts for everyone in the group in range (groups of 20) | Marauder, Witches, Quarantine Zone bosses | T1, done (kill steps already count for the kill party) |
| **Collections**: a set of quest objects found across the world, giving a badge when the set is done | Meatlump (dolls, lingo, news), Nym's 25 collections, the Quarantine Zone's camps | T6, done |
| **Zones**: an area that refuses vehicles and mounts, a hazard on whoever is in it without an effect, and flights between camps found on foot | Quarantine Zone | T9b, done |
| **`emote` steps**: an emote (typed in chat, `/hug`) done at each of a step's people, once each, in any order, each pleased by its own emotes | Twelve Angry Meatlumps | 2026-12-12, done |
| **Townspeople as targets**: an `apply` step on any of a town's walking crowd (`On = citizen`), and a chance each use that the person reports it (`Caught`): the item taken if it's consumed, a note, and an ambush | the Meatlump Recruiter | 2026-12-12, done |

#### The quest file's keys for them (T1)

An escort step:

```ini
[step]
Kind = escort
Npc = Lt. Marrek                 ; who follows: their name in the journal and over their head
Follower = object/mobile/shared_dressed_rebel_trooper_human_male_01.iff   ; their look
Start = -4821 4170               ; where they wait (Galaxies x z [height])
Position = -4790 4320            ; where they're taken
Radius = 10                      ; how near the place counts as there (8 by default)
Health = 900                     ; their health (600 by default)
Ambush = rebel_extract_ambush    ; springs when they start to follow, not when the step begins
Text = Take the lieutenant to the extraction point.
```

- Each player on the step has their own follower, standing at `Start` until the player comes within 6 m. Then they follow: walking when near, running when more than 6 m behind, stopping 2.5 m short.
- Enemies near a follower fight them as they would a player: wildlife and camps aim at them, hostile bolts and melee hit them. Players' shots pass through them, and killing one gives nothing.
- The step goes back to its start, the follower standing at `Start` again 8 s later, if they die or if the player is down or more than 80 m from them for 10 s. The journal says which.
- Arriving within `Radius` of `Position` completes the step; the follower goes when the quest moves on, or when the player leaves.
- `swgtool export-people` gives each planet's hub the `Follower` looks of the escort steps on it (as it does `Template`s).

A park's quests, its record keeper and a daily:

```ini
[quest]
Id = nym_arena
Park = nym                       ; this quest belongs to Nym's Themepark

[quest]
Id = nym_record_keeper
Repeatable = 1
Resets = nym                     ; finishing it forgets every quest of the park
Summary = ...                    ; the warning, as Galaxies' record keepers gave it

[quest]
Id = nym_daily_weeds
Repeatable = 1
Cooldown = 20                    ; hours before it's offered again (needs Repeatable)
```

- `Resets` (repeatable, one per park) forgets the journal entries of every quest with that `Park`, finished or not, so the park can be played again from its first quest. Branching endings are `Excludes =` between the endings, with the record keeper to try another.
- A quest's finishing time is kept (the `finished` column of the quests table). A repeatable with `Cooldown` isn't offered again until that many hours have passed since; its giver says when ("Nym has The Arena for you again in 19 h 40 min.").
- Kill steps already count for everyone in the killer's kill party (the group), so group kill steps need nothing new.

#### The quest file's keys for collections (T6)

```ini
[quest]
Id = col_ml_rank
Collection = Meatlump            ; a collection, in this category of the journal's Collections tab
Title = Meatlump Rank
Requires = ml_first_time         ; open once these are done (and any Standing met)
PiecesFrom = Meatlump Safe, Meatlump Locked Container   ; each use of such an object gives a piece still needed
Badge = Meatlump Investigator Badge                     ; optional; any quest may have one too
Xp = 12000                       ; the reward when the last slot's done

[step]                           ; each [step] is a slot, done in any order
Kind = collect
Item = quest_ml_rank_dunder      ; a piece: held, it goes into the collection (taken)
Text = Meatlump Dunder Insignia

[step]
Kind = quest                     ; another quest or collection done
Target = ml_bugging

[step]
Kind = event                     ; objects of that name used, for any quest
Target = use
Detail = Meatlump Safe
Count = 12
```

- A collection has no giver. Once its `Requires` are met, `QuestBook::settle` puts its slots in the journal, each a quest of its own (`<id>/1`, `<id>/2`...), so each keeps its own progress and is saved like any quest. Slots of any kind work: kill (with an `Area`), collect, use (their objects stand in the world, as an active quest's), talk_to, event and quest.
- When the last slot is done, the collection completes with its reward and badge. A collection can be another's slot (`Kind = quest`), so badge collections nest.
- Collections and their slots aren't counted against the journal's twelve quests. They aren't in the Active or Completed lists or the tracker.
- The journal's Collections tab lists the badges earned, then every collection the hub knows by category: each slot's progress and the reward. Unopened collections are greyed.
- A reward `Item = collection:<id>` gives one piece of that collection the player still needs, picked at random, and nothing once the collection is done (Ran Machado's weeds).
- A `quest` slot can't name a repeatable quest without a `Cooldown`, because such a quest leaves the journal as soon as it's done (`quest_test` checks).


#### The hub file's keys for zones (T9b)

```ini
[zone]                           ; in a hub or town file
Name = the Quarantine Zone
Area = -7750 -7850 -5810 -6250   ; a Galaxies box: x0 z0 x1 z1
NoVehicles = yes                 ; no vehicle or mount called, boarded or ridden in it
Hazard = max_health * 0.85       ; a debuff kept on whoever is in it (repeated: its modifiers)
HazardName = Blackwing Infection
HazardMinutes = 5                ; how long it lasts once they leave
Immune = Blackwing Inoculation   ; an effect, by name, that keeps the hazard off (a quest's BuffName)
ImmuneHint = Get inoculated: Dr. Zahara Cody at Camp Alpha, or any camp's 2-1B.

[service]
Name = Camp Beta
Type = camp_travel               ; a zone's flights: only to other camp_travel points
Detail = 100|col_qz_camps/2      ; the fare, and the quest done once the camp has been found
Position = -6296 -7533
```

- Each second, the server tells a player when they enter or leave a zone, takes them out of any vehicle in one that refuses them, and keeps its hazard on them unless they carry the `Immune` effect.
- Calling a vehicle or getting into one inside a `NoVehicles` zone is refused with a notice.
- A `camp_travel` point lists only the other `camp_travel` points, each at its own fare. Flying to one whose quest isn't done is refused: "Nobody flies you to Camp Beta until you've found it on foot." The quest is a collection slot (`<collection id>/<n>`), a go_to step.

---

## Phases

Ordered by level and by what each needs from the last.

### T0: Research inventories

- One inventory per park in `E:\swbfo_work\themeparks\`, from the sources above. The Imperial park's NGE pages (per-quest givers and steps) and Nym's revamp's 15 quests are the thinnest on the web so far. swgr.org has a page per quest; read those.
- For each park, the list of enemies and their looks (Total Experience template, or a stand-in per decision 5), and of sites to export.

### T1: Engine

The table above: `escort` steps, record keepers, branching endings, cooldowns, group steps. Each comes with `quest_test` cases (an escort reaching the end, being killed, being left behind; a reset; a cooldown).

### T2: Nym's Themepark (Lok, 58-65)

- **Opening**: Vana Sage (3 quests), Jinkins (3: Sergeant Moore, the mine filter, find Kole), Kole (3: Moore again, the research data and IMGGCUs, see Nym). The research lab's pass key, hard drive and IMGGCUs, and Jinkins's droid memory module, are the TE messages' own.
- **Nym's chain**: 15 quests, from Beat Opponents in Arena to Envoy *(web, swgr.org)*. The four side-quest people (Mako Ghast, Stuvany Inglen, Grenz Zittoun, Rek Thelcar) and Ran Machado's weeds.
- **Sites**: Nym's mercenary bunker and pirate cave, the Imperial mine, Otto's base (all in the snapshot). The Rebel park's Lok leg uses the same places.
- **Faction**: `group:nym` and its quartermaster (Nym's Slugthrower Carbine, Jinkins's J-1 Rifle, the Lok Revenant Backpack as equipment, the decor).
- Nym's four pre-NGE jobs *(TE)* can become his repeatables: they fit the dailies.

**Built (2026-12-11)**, in `game/hubs/themeparks/{quests,spawns,sites}/lok.ini`, with the people in `lok_nyms_stronghold.ini`:

- **All 38 quests.** All but the record keeper are `Park = nym`:
  - the 9 opening quests;
  - Nym's 15;
  - the 12 side quests;
  - Ran Machado's weeds, as the park's daily (`Cooldown = 20`);
  - Vana Sage's **A Clean Slate**, the record keeper (`Resets = nym`, once Envoy is done).
- **Rewards:** two fifths of the guides' experience (doubled, bug report 150) and a fifth of their credits. 1000 `group:nym` standing for each mission and 250 for each errand. Ranks are Fringer, Lok Revenant, Arena Champion and Nym's Emissary. Envoy gives Nym's Slugthrower.
- **Ralia Reeven** is Nym's quartermaster. She sells the Slugthrower's blueprint at Honored; it moved there from the town's stock.
- **Sites:**
  - the Sulfur Lake Pirate Hideout, the Imperial Mine and the Imperial Research Facility (the snapshot's `lok_nymstheme_pirate_cave`, `mining_cave_01` and `lok_nymstheme_mercenary_bunker`);
  - the Great Maze;
  - Kimogila Town's ruins;
  - Dak Vox's camp, which is placed.
- **Heights inside:** every height inside the caves, the bunker, the palace and the cantina is read from the building's cell floors (`.flr`) at the guides' waypoints. Where a guide gives a height, it matches the floor to within a meter.
- **Enemies:**
  - The Sulfur Lake Pirates wear Blood Razor outfits.
  - The miners wear the Mandalorian-bunker miners' outfits.
  - The facility's guards are Galaxies' mercenaries.
  - Every named elite and boss is a camp that comes back.
- **Engine:** ambushes sprung indoors now come from round the player's room, on its floor and in sight, 4-10 m off. Before, they came from 15-22 m out, which inside a cave is in the rock or on the hillside above (`WorldPopulation::spawn_ambush`).
- **Changes from Galaxies:**
  - **The arena** is the room behind Nym's throne. Galaxies' was on the roof, up a radial-menu ladder.
  - **Faulk's riddles** are answered by talking to him.
  - **Ambushed fights** (the arena, Kimogila Town, the Envoy) go back to their start if they aren't won in time. Nothing else would bring their enemies back.
  - **Cale Serasai** waits in Kimogila Town's ruins, 60 m north of the guide's marker. Kimogila Town is only in later Galaxies, so the snapshot has just its ruins.
  - **The water plant's machines**, the Envoy's landing terminal and the weeds have no coordinates in the guides, so they stand where ours put them.
- **Not yet:**
  - the J-1 Rifle and the decor (no models in our files);
  - Nym's allies fighting beside you in the Envoy;
  - Save Me's timer failing back to Ralia. Out of time, its clock restarts.
- **The Kusaks** (2026-12-12): ten named kusaks, tame hub creatures. Runt, Bedhead, Blinky, Scarecrow and Slobbers stand by the weed bin south of Ralia Reeven's post. Troubles is at the foot of the hill to the east, at 664 4989 (the hill is ringed by cliffs). Wart Face, Gargle, Ding and Speedbump wander between the weed patches. The collection (`col_nym_kusaks`) is a slot a kusak, each fed a Sweetroot (an `apply` step). Ran Machado's daily gives one Sweetroot a run, along with its weed. All ten give the Kusak Keeper Badge and the **Lok Revenant Backpack**, a back-slot pack. Its model is the Bounty Hunter Pack's, a stand-in (decision 5).
- **The deep rooms under Sulfur Lake** (fixed 2026-12-12): `swbfo_hub_audit --quests` read the pirate hideout's middle and left branch as shut in. That was the bridge, the south rooms, the hacker's and the droid's rooms, and the lowest room. The cause was the lake, not the nav grid's layers: the water's swim floor stood in for the ground there, so nothing under it existed. The cave floors were invisible to bots, and a player walking in would have floated up to the surface. Deep water now ends at its bed: under it, feet more than 2 m below the bed walk the floors there (`World::swim_floor_at`, its `y`). The nav grid's scan carries on below a lake's bed. The audit now reaches everything there. One hiding place moved 4 m onto the ledge above its dip.
- **Still to check in game.** Walk the cave from its mouth to the droid's room, under the lake, and watch the pirates in the deep rooms chase you. Also check indoor ambushes there and in the arena: the escort's pirates, and the arena's five.

### T3: The Meatlump Themepark (Corellia and beyond, 65-72)

- The rest after the opening that's already in: Vani Korr in Coronet's medical centre, then the Meatlump Hideout bunker (-516 -4436): its seven parts, the five hideout people's quests (Map Maker, Ordnance Technician, Locksmith, Armorer, Food Supply Clerk) and the master quest, Muddle the Meatlumps (ten camps across the galaxy, twelve bombs in cities).
- The King's and Hraykken Bender's side quests (Bender's Revenge At Last replaces the stand-in in Legacy part 18), and the lower maintenance area's four repeatables.
- **Faction**: `group:meatlump`. Lumps become its standing, spent at the Meatlump vendor (the lanterns and grills as decor blueprints, the helmet as armor).
- The collections wait for T6's collection feature; the quests don't.

**Built (2026-12-11)**, in `game/hubs/themeparks/quests/corellia.ini` and `themeparks/{spawns,sites}/<planet>.ini` for Corellia, Talus, Rori, Naboo, Tatooine and Lok. The people stand in `coronet.ini`; Sul Prine stands in `dearic.ini`. The hubs that host a step load the themeparks' quests: Coronet, Mos Eisley, Theed, Dearic, Narmle, Nym's Stronghold, the Science Outpost and the Research Outpost.

- **26 quests**, all `Park = meatlump`:
  - **Vani Korr's seven parts** and **Your First Time**: the bombs in Joben crates on six planets, then Kiyan Riner, the droid farmer, the Moops and Strilath Farles, Gramo Murah's base, the old Meatlump and Kaiya Merel, the rogue Meatlumps, and Dephax's Pronks on Rori.
    - The Legacy's Corellian Times Investigations names Part 1 as its `Next`. Vani also gives Part 1 to anyone who finished that quest before the change.
  - **Meet the Meatlumps**, from the King. It hands on to the Legacy's Revenge at Last!, which used to follow Corellian Times Investigations directly.
  - **The five helpers:** the Map Maker's lunch, the Ordnance Technician's parts, the Locksmith's infiltrator, the Armorer's delivery and the Food Supply Clerk's Ragtags. Each starts that helper's camp quest by `Next`: the ten camps on Corellia, Lok, Talus, Rori, Naboo and Tatooine.
  - **The lower maintenance level's four repeatables:** Destroy All Droids, Destroy Non-Security Droids, Find the Supplies and Rescue the Lost Meatlump (an escort). Each is timed at 10 minutes.
  - **Two dailies** (`Cooldown = 20`): Bugging the Meatlumps and Chef Schlump's Wine-O.
  - **Halden Wes's Muddle the Meatlumps** (repeatable), at the Corellia Times. It covers the hideout's two of everything, then each planet's camps and bombs, a step a planet, ending with Dathomir's and Endor's bombs.
- **Rewards:**
  - Experience is two fifths of the guides' (doubled, bug report 150), credits a fifth.
  - `group:meatlump` standing is 1000 for each mission, 250 for each errand, and 100 for each of Galaxies' Lumps a quest paid.
  - Ranks are Dunder, Lunk, Donk, Simp and Nerp, given along the story and by Muddle.
- **The Meatlump Vendor** in the King's hall is the group's quartermaster. It sells the vibroknuckler's blueprint at Friendly, which moved there from Bela Vistal: the street gang's weapon, which our stooges carry.
- **The hideout is the Warren's interior** (`shared_bunker_warren_01`), placed where the Legacy's stand-in bunker stood (-535 -4287), since the NGE hideout isn't in our files.
  - Its rooms span the guides' hideout waypoints: the King's (-545 -4288) and Hraykken's (-536 -4286) fall in its big hall at -32.
  - The main level is at -24, the King's hall at -32, and the lower maintenance level at -56, down the lift in the Map Maker's room.
  - Everyone stands at the guides' spot where that's on a floor, otherwise in the nearest room. Heights are the cells' floors.
  - The Legacy's site entry moved to `themeparks/sites/corellia.ini`. Hraykken and the King moved down into the hall.
- **Sites placed:**
  - each camp's tent and fire;
  - Gramo Murah's base;
  - Kiyan Riner's hovel;
  - the rogue Meatlumps' camp;
  - Dephax's weapons facility on Rori: a bunker at the guides' spot, which isn't in the snapshot.
- **Enemies:**
  - Meatlumps and Ragtags wear Galaxies' thug outfits (decision 5).
  - The lower level holds S-1 security droids (tracker droids) and Ragtag looters over its fourteen boxes. The security droids turn only on those who come close.
  - The jobs bring malfunctioning repair droids and rogue power droids in six waves of six.
  - Strilath surrenders (`Surrenders`).
  - The bosses are camps that come back.
- **Changes from Galaxies:**
  - **The lower level** isn't an instance: its guards are always there.
  - **Order:** each quest runs a step at a time. Part 1's bombs and Muddle's camps go a planet a step, in the order given.
  - **The puzzles** (word scrambles, wire cutting, cryptograms, sliders) are just used.
  - **One variant:** the CL 64-89 and CL 90 versions are one, at the CL 64-89 spots.
  - **Part 1** has one bomb each in Mos Espa and Dearic, not two.
  - **Lost fights** go back a step after 10 minutes (Time/Timeout).
  - **Destroy Non-Security Droids** doesn't fail for killing security droids.
  - **Kiyan Riner's hovel** is the guide's "-1914 20 -125" read as -1914 -125.
  - **Moved off unreachable ground** (hub_audit --quests):
    - Gramo Murah and his stash sit in the hollow below his hillside base (the guides' stash, 6442 7404, is on the slope).
    - The smuggler's shuttle and Charl Sstena wait east of Coronet (542 -4504), not in the south-west water.
    - The rogue camp is north-west of Coronet, past the river (-638 -4044).
    - Muddle's Lok bomb is in the Lok camp. The guides' spot (123 4891, two floors down) is a building that isn't in the snapshot.
- **The last three (2026-12-12),** in the T3b block of `themeparks/quests/corellia.ini` and `collections.ini`, with their people in `coronet.ini`'s T3b block (the hideout's floors, read from its cells):
  - **Twelve Angry Meatlumps**, a daily from Balia Alloo. The Lonely, Unappreciated, Ignored, Heartbroken, Insulted, Gloomy, Bored, Snubbed, Thankless, Nervous, Grouchy and Unlucky Meatlumps stand round the hideout. Each is cheered up by the right emote typed in chat (`/hug` the Lonely one, `/apologize` to the Insulted one), each once, in any order. A wrong emote says it doesn't do it for them. It's an `emote` step: in Galaxies it was the same emotes, done by radial menu.
  - **The Recruiter**, a daily from Recruiter Joe. He gives a stack of Meatlump Manifestos, to hand to 20 of Coronet's townspeople (an `apply` step on the crowd). Each one handed over has a 15% chance the townsperson waves down CorSec: two CorSec officers come for the player, and that one doesn't count.
  - **Snugli's Reconnaissance**, a collection (`col_ml_recon`), with Snugli Explevey standing in the hideout. Each slot photographs installations on one planet (up to five; `use` steps, within 8 m). They're the snapshot's installations nearest each planet's hub, ten planets. It's the Investigator badge's fifth collection again, as in Galaxies.
- **Not yet:**
  - the Droolers' Lump buff;
  - the Corellia Times vendor's puzzle tools;
  - the vendor's lanterns, grills, graffiti and helmet (NGE items not in our files).

### T4: The Imperial Themepark (Naboo and beyond, 75+)

- By decision 1. **NGE**: Kaja Or'Zee at the Emperor's Retreat. 15 quests: Imperial Spy, The Spy's Handler, The Force-Sensitive Twi'lek, Find the Missing Imperial Courier, Thwarting the Rebels, Rebel Starships, Downed Imperial Transport, Investigating the Destruction of the Death Star, Informant Meetings, The Emperor and the Queen I-III, Darth Vader's Inquiries I-III *(web)*. The per-quest steps come from T0.
- **The retreat**: exported as a site with its rooms, the givers in their own rooms (Hethrir's, Vader's, the Emperor's), the Royal Guards and Emperor's Hands at the doors *(TE templates)*.
- **Rewards** *(web)*: the AT-AT and TIE pilot survival suits, the Imperial forest camouflage armor (equipment), the Lightweight Military Pack, the Droidsmith's Tool Set, the Imperial Badge of Merit and Medallion of Service (rank titles).

**Built (2026-12-11)**, in `game/hubs/themeparks/quests/naboo.ini` and `themeparks/{spawns,sites}/<planet>.ini` on nine planets. The Retreat's people stand in `theed.ini`; the others stand in their planet's hub file (Coronet, Dearic, Narmle, Nym's Stronghold, the Research, Science and Mining Outposts, Dantooine's Imperial Outpost). The Mining Outpost and Dantooine's Imperial Outpost now load the themeparks' quests and spawns too.

- **15 quests**, all `Park = imperial`, each requiring the one before:
  - **Kaja Or'Zee:** Imperial Spy (the eight tower panels, the requisition terminal, DS-779, Herand's terminal on the lower level, two traitors, then Herand) and The Spy's Handler (the comm array, the Rebel cell in Naboo's southern swamps, its data disk).
  - **Inquisitor Loam Redge:** The Force-Sensitive Twi'lek (Zalbar Jyvun on Endor; Captain Jeza Goloc and six crates at Lok's Rebel camp) and Find the Missing Imperial Courier (Rogan Fel at Bela Vistal, the courier, the Gravestone Bandits north of Tyrena, then Major Kolzaar's Rebels as ambushes).
  - **Lord Hethrir:** Thwarting the Rebels (the Imperial Outpost on Talus, a sentry's helmet east of Nashal, the advocate and the operative).
  - **Captain Thrawn:** Rebel Starships (the repair shop offices in Kor Vella, Captain Eirt Astar, trackers on three X-wings) and Downed Imperial Transport (the wreck on Rori, Winthazen, Keeloo, the techno-thieves' rocket, nine commandos).
  - **Colonel Veers:** Investigating the Destruction of the Death Star (Major Dare Nekor's bunker on Talus; the pilots on Lok, Dathomir and Yavin 4) and Informant Meetings (the trap on Dantooine; Verls Tarrk within 10 minutes).
  - **The Emperor:** The Emperor and the Queen I-III (Vurrha Jantsk on Endor, the Dantooine datadisk, Kaadara's operative; Theed Palace's terminals and technicians, Queen Kylantha; Vurrha turns, General Nire east of Dee'ja Peak).
  - **Darth Vader:** Darth Vader's Inquiries I-III (the Narmle courier turns; Mara Jade in the Death Watch Bunker; Ahnyx Pollard outside Moenia; Maru, Elrad, the Death Star debris and Magus Jocle on Yavin 4; the force crystal in the Nightsister cave, Kenobi's hut).
- **Who may take it:** `Standing = empire friendly` on each quest (decision 2), so a player whose side is the Empire, on duty or not. quest_test checks that no standing or a Rebel's doesn't open it.
- **Rewards:**
  - Experience two fifths of the guides' (46,400 rising to 56,800; doubled, bug report 150); no credits, as in Galaxies.
  - **Imperial Forest Camouflage**: eight new armor pieces in `swg_catalog.ini`. They are scout trooper armor started on the palette's olive (`Paint`), light, with their own resist spread. One piece per quest, as Galaxies gave them. Galaxies' left and right biceps and bracers are one piece each here, so the second biceps quest gives the utility belt and the second bracers quest gives none.
  - The AT-AT and TIE pilots' survival suits are our AT-AT driver and TIE pilot bodysuits (part III of the Emperor's quests, part III of Vader's).
  - Not built: the Lightweight Military Pack (we have no back slot) and the Droidsmith's Tool Set (no tool sets).
  - The two badges came with T6: Thwarting the Rebels gives the Imperial Medallion of Service, and Darth Vader's Inquiries III the Imperial Badge of Merit.
- **The Retreat** is a site (the snapshot's `emperors_retreat`, 23 cells), with its eight guard towers and DS-779's Lambda shuttle on the pad.
  - Its rooms carry their names: the foyer, main hall, meeting room, library and Vader's room on the main floor (292.1); the Emperor's room upstairs (312.3, his lift); the lower level's inquisition chamber and workshops (282.1, the back lift).
  - Everyone stands at the guides' spot, each of which falls on a floor: Kaja in the foyer, Redge in the meeting room, Hethrir in the library, Vader in his room, the Emperor upstairs, and Thrawn and Veers on the rear balcony.
  - Thrawn and Veers have no look of their own in our files: an admiral's and a colonel's uniform stand in. The Royal Guard and an Emperor's Hand are Galaxies' own.
- **Sites:**
  - From the snapshot: the Retreat, its towers, Rori's wreck, the walled yard north of Tyrena, the Death Watch Bunker (65 cells; Mara Jade in its observation room, -7.6) and Yavin's Geonosian complex (Fen Corandel in its first cave cage, 59.5). Theed Palace (the Queen, floor 33), the Nightsister cave (the crystal, 53) and Kenobi's hut were already in.
  - Placed: the Rebel camps (Naboo's swamps, Moenia, Nire's, Lok, Corellia's base with three X-wings, Nashal's five sentry camps, Rori's commandos, Yavin's two) and Zalbar's camp.
  - Seven bunkers, each the Imperial-style bunker Dephax's facility uses (its bottom room 21 m down): Kor Vella's repair shop offices, Lok's Rebel camp, the Talus Rebel bunker, the techno-thieves', Vurrha Jantsk's, the Dark Jedi bunker and Dantooine's two.
- **Enemies:** Rebels at levels 81-88 in each planet's faction loot, with bosses at 9,000 health that come back. Also Imperial traitors, the Gravestone Bandits, techno-thieves, Theed's security technicians, Jantsk mercenaries (an ambush), Magus Jocle's acolytes, and Spiderclan sisters in the crystal room.
- **Changes from Galaxies:**
  - **The Retreat** isn't an instance: its traitors are always on the lower level.
  - **Vurrha Jantsk's bunker** is one bunker for her three steps; she's a contact until part III, when she turns (`Turns`) and her mercenaries come.
  - **Mara Jade** is met in the Death Watch Bunker without Boba Fett's leave or the Section A passkey.
  - **General Nire's hideout** (the guides' "6890 80") is placed east of Dee'ja Peak. **The nine commandos** (no planet given) are placed north of the wreck on Rori.
  - **The Kor Vella offices** stand north of the ruins' fillers, the server in their bottom room rather than at the guides' -3362 3344.
  - **The informant's trap** and Kolzaar's arrival are ambushes; a lost fight goes back a step after 10 minutes.
  - **Moved off unreachable ground** (hub_audit --quests):
    - Our guard towers stand on spikes of terrain, so each access panel is at the foot of its tower's hill.
    - The Talus Rebel bunker is on the flat south of the guides' spot, whose slope buried its door.
    - Two of the swamp cell's camps are on the higher ground north of it; two of Nashal's sentry camps are off a ravine and a cliff edge.
    - The Dark Jedi bunker on Yavin 4 stands south-west of the guides' spot (5163 424), where the hillside doesn't bury its entrance, and Jocle's acolytes wait at its bottom with him. T4's first Yavin 4 audit was run as `--planet yavin4`, which checks nothing; the planet is `"Yavin 4"`.

### T5: The Rebel Themepark (four planets, 75+)

- By decision 1. **NGE**, with every step's coordinates *(web, swgr.org)*:
  - **Corellia, the hidden base**: C-3PO (Medical Supplies; The Spy's Contact List, to Naboo and Moenia), Qual'do Herm (The Ithorian Scientist), Wedge (Stolen Starships), Leia (Officer Defection; Using the Security Codes, on Talus; Selonian Advocate Murdered).
  - **Lok, Nym's cantina**: Nien Nunb (the translator's parts from Canyon Corsairs; the bounty hunter Vekis), Han Solo (Making Peace with Nym; the Imperial base on Lok: 8 banners, 4 generators, General Otto).
  - **Dantooine, the abandoned Rebel base**: Captain Ackbar (Meeting the Sympathizer; Transmission to Yavin IV), Mon Mothma (Haven't Given Up Dantooine: three generals in an Imperial bunker).
  - **Yavin 4, the Temple of Exar Kun**: Dodonna (AT-ST Destruction, Bomb Squad, Covering an X-Wing), Luke (A Force Crystal, The Altar and the Crystal, A Force for Good).
- **Rewards**: the camouflage armor pieces, as the Imperial's, from `group:rebellion`'s quartermaster.

**Built (2026-12-11)**, in the T5 block of `game/hubs/themeparks/quests/corellia.ini` and `themeparks/{spawns,sites}/<planet>.ini` on six planets. Its people stand in their planet's hub file: Coronet (the hideout, Zanedi, Bela Vistal's two), Theed (Bertos Goodner), Dearic (Erisi), Nym's Stronghold (the cantina, Vekis, Mahar Spince, General Otto), Dantooine's Imperial Outpost (the abandoned base, the sympathizer) and the Mining Outpost (the temple camp, the hermit).

- **19 quests**, all `Park = rebel`, each requiring the one before (the guides' order; they don't say which quests need which):
  - **C-3PO:** Medical Supplies (the medical centre's packs, three guard posts, the guard captain) and The Spy's Contact List (the Imperial post by Lake Paonga on Naboo, its disk, Bertos Goodner outside Moenia's starport).
  - **Qual'do Herm:** The Ithorian Scientist (T'licl Zanedi outside the Imperial warehouse in Corellia's Riverlands; its disk, compound and the researchers' notebook).
  - **Wedge Antilles:** Stolen Starships (the logistics officer at Bela Vistal's shuttleport turns; the Imperial hangar in the eastern hills, three terminals).
  - **Princess Leia:** Officer Defection (two shuttles' flight recorders, three comm arrays and the defector at Bela Vistal), Using the Security Codes (Erisi in Dearic, the Imperial command post on Talus, Dearic's terminal; it ends there, Leia's last words coming over the comm) and Selonian Advocate Murdered (Nomi's datapad in Nashal's market).
  - **Nien Nunb:** Helping Nien Nunb (eight decoder parts from the Canyon Corsairs; Vekis turns).
  - **Han Solo:** Making Peace with Nym (Jorund's camp, six crates, Jorund; Mahar Spince turns at the torch) and Imperial Base on Lok (the Imperial Outpost's 8 banners and 4 generators; General Otto turns).
  - **Admiral Ackbar:** Meeting the Sympathizer (he turns at the Gungan ruins) and Transmission to Yavin IV (the relay in the west, stormtroopers then their captain as ambushes).
  - **Mon Mothma:** Haven't Given Up Dantooine (the probe droid at the cave mouth in the east; the Imperial bunker in the west, its three officers).
  - **General Dodonna:** AT-ST Destruction (the patrol, the walker, an ambush), Bomb Squad (six bombardiers and their leader near the Blueleaf Temple) and Covering an X-Wing (stormtroopers, then dark troopers, as ambushes).
  - **Luke Skywalker:** A Force Crystal (the temple's main floor, possessed Rebel troopers as an ambush), The Altar and the Crystal (the woolamanders, the temple hermit) and A Force for Good (five blueleaf shrubs).
- **Who may take it:** `Standing = rebellion friendly` on each quest (decision 2), so a player whose side is the Rebellion, on duty or not. quest_test checks that no standing or an Imperial's doesn't open it.
- **Rewards:**
  - Experience two fifths of the guides' (16,000 for the errand, then 44,800 rising to 55,000; doubled, bug report 150); no credits, as in Galaxies.
  - **Rebel Assault Forest Camouflage**: seven new armor pieces in `swg_catalog.ini`, Rebel assault armor started on its palette's dark olive and brown (`Paint`), light, with the Imperial camouflage's resist spread. The assault set has no belt, so neither has this. The guides name only The Spy's Contact List's left biceps (a choice of three camouflages); our biceps are one piece, and the Rebel one is given. The rest come every few quests: gloves (Wedge), bracers (the security codes), boots (Nien Nunb), helmet (the base on Lok), leggings (Mon Mothma), chest (the last).
  - The Rebel fleet trooper's and X-wing pilot's suits (our bodysuits) for the base on Lok and Covering an X-Wing.
- **The bases** are sites from the snapshot, both the police-station building the Rebels use (12 cells, ground floor 1 m up, upper floor 7 m up):
  - **The Hidden Rebel Base** (`rebel_hideout_themepark` in its walled compound): C-3PO in the main hall, Qual'do Herm in the room to his left, Wedge across from him, the medical centre in the room behind, Leia upstairs.
  - **The Abandoned Rebel Base** (`military_abandoned_police_station_rebel`, 190 m south of the guides' waypoint, which is the base's edge): Ackbar in the back room, Mon Mothma upstairs.
  - Nien Nunb sits in a cantina alcove and Han in its private room (floor 11.0). Dodonna and Luke stand at a placed camp outside the Temple of Exar Kun (already a landmark).
- **Sites:**
  - From the snapshot: both bases, the Gungan ruins, the transmission relay's walls and the probe droid's cave mouth on Dantooine.
  - Placed: three Imperial-style bunkers (the Riverlands warehouse, the Talus command post, the Dantooine bunker), a guard house at the Lake Paonga post and at the Corellia hangar (with a TIE bomber), Jorund's and the corsairs' camps, the temple camp and the downed X-wing.
- **Enemies:** stormtroopers at levels 81-88 in each planet's faction loot (Imperials now, for Rebels to fight), bosses at 9,000 health; the AT-ST (12,000) and probe droid as creatures, woolamander lairs, Canyon Corsairs, Jorund's thieves, dark troopers and possessed Rebel troopers.
- **Characters:** Galaxies has looks for C-3PO, Leia, Wedge, Han, Ackbar, Mon Mothma, Dodonna and Luke. Nien Nunb has none (a Sullustan Rebel's stands in), nor Qual'do Herm (an Aqualish officer's). Tyrena's Legacy C-3PO is a C-3PO too, so either one offers both droids' quests.
- **Changes from Galaxies:**
  - **The Ithorian scientist's warehouse** is on Corellia (the guides give no planet; the archive's Riverlands warehouse), a placed bunker, its disk in the foyer and the compound at the bottom.
  - **Stolen Starships' terminals** stand on the shelf below the mesa the guides spread them over, which no one can climb. Its Imperial officers are one officer who turns at Bela Vistal, a town.
  - **People who turn** (`Turns`) stand in for the guides' fights in towns and at meetings: the logistics officer, Vekis, Mahar Spince, General Otto and the sympathizer.
  - **Nomi's body** is her datapad where she died. **Mon Mothma's three officers** are all in the one bunker. Officer Defection has no fight.
  - **Moved off unreachable ground** (hub_audit --quests):
    - The Dantooine bunker is on the flat south of the guides' generals; on the first spot's slight slope its rooms were shut in. A placed bunker's entrance is on its north side, and ground standing over its floor there buries it.
    - The Talus command post's two upper databases are in the bunker's middle room, between the ramps (13.8 m down), not in the foyer's corners.
    - The force crystal is on the temple's main floor: the lower hall under the guides' spot is shut in.

### T6: Collections

The collection feature (a set of found objects, a badge at the end), then the Meatlump and Nym collections T2 and T3 left out.

**Built (2026-12-12).** The engine is described under the quest file's keys above. The collections are in `game/hubs/themeparks/quests/collections.ini`, and the pieces in `swg_catalog.ini` (59 quest items). Every hub that loads the themeparks' quests knows them. Wayfar, the one hub with quests that doesn't, shows none.

- **Nym's Stronghold** (open after Speak with Choster):
  - **Peacekeeper:** Rek Thelcar's three quests. Badge: Lok Revenants Peace Keeper.
  - **Pirate:** Stuvany Inglen's three. Badge: Lok Revenants Brigand.
  - **Elite Slayer:** Mako Ghast's three. Badge: Lok Revenants Elite Bounty.
  - **Boss Slayer:** Grenz Zittoun's three. Badge: Lok Revenants Boss Bounty.
  - **Assassin:** both slayers. Badge: Lok Revenants Assassins.
  - **Stronghold Weed Whacker:** ten weeds. Ran Machado's daily gives one still needed each time, so it takes ten days. Badge: Stronghold Weed Whacker.
  - **Enemies of Nym:** the three dungeons cleared: 15 Sulfur Lake Pirates, 14 miners, 10 mercenaries and the mine's 6 and the lab's 4 droidekas.
  - **Content Master:** the Emissary's and Arena Champion's quests and the five collections above. It opens **Nym's Badge of Honor**, a quest from Nym.
- **The Meatlumps** (open after Your First Time):
  - **Code Breaker:** Muddle the Meatlumps' 12 safes, 12 lockers and 12 target maps, and Bugging the Meatlumps. Badge: Meatlump Code Breaker.
  - **Saboteur:** Muddle's 12 bombs, 12 weapons caches and 12 food crates. Badge: Meatlump Saboteur.
  - **The three dolls** (hench, officer, King), and **Doll Collector** for all three. Badge: Meatlump Doll Collector.
  - **Rank** (8 insignia), **Uniform** (5), **News** (10 articles) and **Lingo** (10 scraps), and **Investigator** for all four. Badge: Meatlump Investigator.
  - **Where the pieces come from:**
    - Each Muddle safe or locker opened gives a piece the player still needs. Muddle has 24 of them, so two runs fill the collections. Galaxies' were random loot, about twenty runs.
    - The Meatlump Vendor sells five pieces for credits at Friendly: the helmet, the officer doll's left leg, the hench and King dolls' stuffing, and article 8.
    - The King gives two: the hench doll's right arm and article 9. Talking to him is that slot.
- **Badges** shown in the Collections tab also come from quests: the two Imperial ones (T4) and Nym's Badge of Honor.
- **Changes from Galaxies:**
  - **Kill counts** are what each dungeon holds, so clearing it once is enough. Galaxies counted 25 to 60 a slot.
  - **Galaxies' single-counter collections** (Safe, Container, Target Map, the three Sabotages) are slots of their badge's collection here, not collections of their own. The per-collection experience is folded into the badge's.
  - **Rewards:** experience and standing. Badges have no title yet.
  - **Not built:**
    - the decor rewards (the Graffiti, the Rug, Nym's Revenge, the Mounted Slugthrower, the finished dolls: no models in our files);
    - the J-1 Rifle (no model). The Content Master gives experience and standing instead.
  - The Investigator needs all five collections, as in Galaxies (the Reconnaissance since 2026-12-12).
  - **The Kusaks** and **the Reconnaissance** were built on 2026-12-12 (T2, T3).

### T7: The Marauder Themepark (Endor, 80+)

- Scholar Szingo (3), Fightmaster Jorak (3), Charal (4) and King Terak (5) *(web)*, each handing on to the next. Two side chains: Meplee's (the Marauder armor pieces) and the Lizardman's (the CZ-25 weapons).
- **Which version.** The park is told two ways:
  - **SWG Legends' is built.** It is the live NGE park: the stronghold off the Towani wreck, Szingo first, and King Terak's war with the Ewoks as the end.
  - **SWG Restoration's is not.** Its opening from Cindel at the Research Outpost, and The Final Choice (side with the Ewoks, betray Charal, or side with the Marauders, a badge for each and one for all three), are that team's own writing (decision 3).

**Built (2026-12-12).**

- **Files:**
  - The quests and the park's badge are in `game/hubs/themeparks/quests/endor.ini`. The Research Outpost's hub already loads that folder.
  - The enemies are in `themeparks/spawns/endor.ini`, the sites in `themeparks/sites/endor.ini`, and the people in `endor_research_outpost.ini`.
  - The 13 quest items are in `swg_catalog.ini`, and the standing (`group:marauder`, King Terak's Marauders, no ranks) is in `guild_factions.ini`.
- **The Marauder Stronghold** is the snapshot's: King Terak's rock hut, Charal's mudhut, and Szingo's and Jorak's tents, at the guides' places (a site of 140 m round -4670 -2273). The two crashed ships and the traitors' and the pirates' camps are placed.
- **The chain** (23 quests, levels 80-87):
  - **Scholar Szingo:**
    - Eliminate the Local Pirates: their camp 400 m east, ten computers from the crewmen, then the captain and lieutenants.
    - Eliminate the Marauder Traitors: the camp south-west, and its leader.
    - Eliminate the Arachne: drones, webmasters and five eggs at the rock formation in the far east.
  - **Fightmaster Jorak:**
    - Bloodseeker Mites: the swarm west of the stronghold, and Chirping Death.
    - Blurrgs: the herd by the north-eastern lake, and Three Toe.
    - Mantigrue: the Elder Mantigrue in the far south-east.
  - **Charal:**
    - The Ewok Spleen: ten, from the Bright Tree warriors.
    - Find Charal's Servant: three places north, ending at Lizardman's lake, with an Ewok ambush there.
    - Another Ewok: the lake village east, and its young Ewok.
    - Com-Link from the Survivors: ten pieces from the shuttle's survivors.
  - **King Terak:**
    - The Ewok Shaman's Staff: the shaman's village by the south-eastern lake (on its north-eastern shore: the lake hut stands in 10 m of water).
    - Punish Indar: at the traitors' camp.
    - Another Crashed Ship: the survivor turns into the stranded smuggler, then the ship's ten parts.
    - **Battle for Marauder Stronghold** I and II:
      - The Ewoks come at the north valley and the southern pass (ambushes, two waves each). Then from the east, with their warchief.
      - The second part gives a choice of King Terak's weapons.
  - **Meplee:**
    - Heirloom: the traitor lieutenant.
    - Meal: fifteen blurrg flanks.
    - Charal's Orders: Maygo, and the orders off the traitors. It needs Terak's first quest.
    - Freeing Meplee: the warmaster's key. It needs Another Crashed Ship.
    - They give the left and right biceps (one piece here), the bracers and the helmet.
  - **Lizardman** (after Find Charal's Servant):
    - Ballad: Ranta, an apprentice scholar east of the stronghold.
    - Discovering a Remedy and Finishing the Concoction: Endor's beasts and gatherers.
    - Freeing Lizardman: Charal's marauders in four waves, then a choice of three weapons.
  - **Marauder Themepark** (a collection): Battle II, Freeing Meplee and Freeing Lizardman. Badge: Marauder Themepark Badge.
- **Rewards:** experience two fifths of the guides' (doubled, bug report 150), credits a fifth. Each main quest gives 1,000 Marauder standing, each side quest 500, and the badge 2,000.
- **Enemies** (levels 80-87, bosses at 6,500-9,000 health that come back in five minutes):
  - Humanoids: the local pirates, the traitor marauders and their leaders, Indar and the warmaster, the crash survivors, and Charal's marauders.
  - Ewoks, all Galaxies' dressed Ewoks with lances, crossbows and the shaman's and warchief's electric polearms: the Bright Tree warriors, the lake village, the shaman's village, the Panshee gatherers, and the raiders.
  - Creatures: arachnes, bloodseekers, blurrgs, the elder mantigrue, hanadaks, and a young gorax.
  - Loot is Endor's own tables.
- **Changes from Galaxies:**
  - **Places the guides don't give** are ours, at the distance SWG Legends gives: the pirates' camp, both crashes, the traitors' camp, the battle valleys, Ranta, the gatherers and the gorax.
  - **Indar** is fought alone, at the traitors' camp.
  - **Ambushes** are kill steps after a `go_to`. Lost (ten minutes, a death, left behind), they go back to the `go_to` and spring again. So the waypoint alone is always enough.
  - **The remedy's ingredients** are fewer: 3 knettleroots, 6 mattberries, 5 pine nuts, 4 venra roots and 2 scrubworts, then 3 merek claws, 3 bordok hooves and the gorax's liver. The guides' counts grew Endor's own mantigrue and gurreck lairs to 8-10 (hub_audit --kills).
  - **Rewards are our items:**
    - Meplee's Style-2 Marauder pieces are the warlord biceps, bracers and helmet.
    - King Terak's Lance, Sword and Blade are our lance, marauder sword and two-handed cleaver.
    - The CZ-25 a, b and c are our Czerka dart carbine, adventurer rifle and scout blaster. The CZ-25 has no model.
  - **Not built:** the dailies and a record keeper. The sources don't describe either.

### T8: The Witches of Dathomir (Dathomir, 80+)

- The prologue (Walkabout I-II, Rubina's missions) and the clan choice: the Singing Mountain Clan or the Nightsisters, with the strongholds already landmarks. Then the common storylines: the Corrupted Rancor, the Spiderclan Queen Mother, the Voidsisters, and the crafter and entertainer quests *(web)*.
- **Factions**: `group:smc` and `group:nightsister`, their standings excluding each other, with Rubina's eight missions to go back to neutral.
- **Looks**: 52 nightsister templates *(TE)*; the Voidsisters are stand-ins (decision 5).

**Built (2026-12-12).** Both wikis tell the live park, and it is the one built. The crafter and entertainer quests are T8b, below.

- **Files:**
  - The quests are in `game/hubs/themeparks/quests/dathomir.ini`. The Science Outpost's hub loads that folder.
  - The enemies are in `themeparks/spawns/dathomir.ini`, the sites in the new `themeparks/sites/dathomir.ini`, and the people in `dathomir_science_outpost.ini`.
  - The two standings (`group:smc`, `group:nightsister`, no ranks) are in `guild_factions.ini`, and the 5 quest items in `swg_catalog.ini`.
- **The prologue** (level 80), from Omogg's Representative at the Trade Outpost:
  - **Walkabout I:** holograms of the Misty Falls (by the snapshot's falls), the open plains, and a crashed spaceship 1 km on. Rubina's Mindspeech comes in on the way.
  - **Walkabout II:** the floating bridge to the Singing Mountain (the snapshot's catwalks), the jungle in the north, and the red rock outcrop over the Nightsister stronghold. Then Rubina, at her shrine by the lake (from the snapshot).
- **Rubina's tasks** (repeatable, level 85). Each comes in two versions, one for each clan:
  - **The four tasks:**
    - **Toil and Trouble:** three each of five herbs round her lake.
    - **Eliminate the Mutant Rancors:** five teeth, from the ravine west of the Cave of Mutations.
    - **Eliminate Members of the Spider Clan:** five emblems, from the jungle in the north.
    - **Hearts and Minds:** an Outcast Witch argued round, three answers for the clan's way.
  - **Turning in:** the herbs, teeth and emblems go into the clan's storage basket by Rubina.
  - **Standing:** each task gives +400 standing with its clan and -400 with the other. Eight make a player Friendly; eight for the other clan bring them back to neutral, and eight more make them its Friend, as Rubina's meter worked.
- **The strongholds** (the landmarks'; their people on the cells' floors at the guides' places, upstairs where the guides say):
  - **Travel to the Nightsister Stronghold / the Singing Mountain:** Rubina's, once Friendly. The gatekeeper gives the Nightsister Respected or Singing Mountain Trusted badge.
  - **Every stronghold quest needs the player Friendly with the clan** (`Standing`), so switching sides shuts the first park until they switch back.
  - **The herbalist's Toil and Trouble** and **the culinarian's Hunting Bolma:** repeatable daily.
  - **The corrupted rancor** (the rancor handler):
    - The Whole Truth: three samples of blood in the Cave of Mutations.
    - Part II: Kyrisa and her caged mutation in its far room. Badge: Purification.
    - The Greater Good: a group's, daily. The Corrupted Rancor Mutation, 30,000 health. Badge: Rancor Euthanasia.
  - **The Spiderclan Queen Mother** (Leandra or Azzenaj):
    - Lost: the herb field, the trampled plants, and the trail to the Spiderclan cave, which is the landmarks' Nightsister Cave. The guides' places for ...And Found are inside it.
    - ...And Found: the Nightcloak witch in its far room, four jailers and the captive at the bottom, then five acolytes.
    - Everybody Hates the Spiderclan: six Obfuscatrixes and the Matron in the breeding cave. Badge: Arachnophobia.
    - The Hunting Party: a group's, daily. The three Queen's Guards (9,000 health each), then the Queen Mother (20,000). Badge: Spiderclan Regicide.
  - **The clan mother** (Gethzerion or Aujante K'Lee):
    - A Tale of Two Clans: five of the other clan; +250 standing with hers, -250 with theirs. Daily.
    - Outlaws: five of the Spider Clan. Daily.
    - **The Voidsisters:**
      - Recon: Amaya Kymeri at the snapshot's hut.
      - Her daughters, each of whom talks, then turns:
        - Naija: five malkloc meat, then the fenced altar.
        - Denkra: the village's four things set burning, at the guides' places.
        - Thestriel: her lair.
      - Badges: the First, Second and Third Sister of the Void.
      - The Last Recruit: back to the clan mother. Badge: Sisters of the Void.
      - The line is one clan's only (`Excludes`), as Galaxies' Ghost Witch allowed.
- **Places:**
  - **The Cave of Mutations** is a placed cave (cave_02, its far room 66 m down) at the guides' mouth, 1823 1993.
  - **The breeding cave** is a placed cave_03 at the guides' -190 308.
  - **Also placed:** the crashed spaceship, the hunting hut, the altar's fences, the village's three huts and the Spellweaver's tent.
  - **Ours** where the guides give none: the Walkabout's stops, the ravine, the jungle camps, the herb field, the hut, the altar, Thestriel's lair and Denkra's village's huts.
- **Enemies** (levels 80-96):
  - Mutant rancors (4,200 health).
  - The Spider Clan as Galaxies' spider Nightsisters: witches, jailers, acolytes, the Nightcloak witch, Obfuscatrixes, brood guards and the Queen's Guards. The Queen Mother is the gaping spider queen.
  - The reanimated dead, and the three Kymeri sisters, as Galaxies' Nightsisters.
  - Loot is Dathomir's own tables.
- **Rewards:**
  - Experience: no guide gives any. Ours is 12,000 for Rubina's tasks, 18,000-22,000 for the prologue, and 40,000-60,000 for the storylines (doubled, bug report 150).
  - Credits only where the guides give them, a fifth: Toil and Trouble 400, and the two group fights 800.
  - Standing: +500 for each stronghold quest.
- **Changes from Galaxies:**
  - **No trade goods.** Galaxies' quests paid in Dathomir Amber, Spider Silk, Rancor Teeth, Whuffa Leather, herbs and Random Valuables, and its two clan vendors took nothing else. Here it is experience, standing and badges, and there are no vendors.
  - **Not built:**
    - The vendors' stock: the four witch weapons, the clan clothing schematics and the decor. None is in our files.
    - Rubina's decor rewards and the collections for repeating tasks.
    - Kais's and Vhaunda's fishing: there is no fishing.
  - **Hearts and Minds** has one Outcast for each clan's version, not one of seven at random. Rubina's rancor-or-spider task isn't random: each is its own quest.
  - **The group fights** don't check that the player is in a group. The bosses are sized for one: 30,000 and 20,000 health, against 9,000 for a park boss.
  - **A negative standing** now reads "-400 ... standing" (it read "+-400").
- **Checks:** hub_audit on Dathomir finds every spot reachable (197) and nothing to look at for kills. Rubina's herbs grow on the lake's banks; its bed reads as water.
- **Still to check in game:**
  - The two placed caves' mouths.
  - Kyrisa's and the Matron's rooms.
  - The upstairs people in the Nightsister stronghold.
  - The bosses' size in their rooms.
- **T8b, the crafter and entertainer quests (built 2026-12-12):**
  - **The crafter altars** (Sage N'um and Sage Ha'zel, on their floors at the guides' places):
    - Four quests in turn: Inner Calm, Dominance, Wisdom and Power.
    - Each altar is a quest object out in the country round its stronghold, four for each clan, ours.
    - **The steps:** examine the altar (its riddle is the step's text), craft its part, repair it with the part (`Needs`), and report.
    - **The blueprint:** the first quest grants Blueprint: Altar Repair Parts (`quest_wd_altar_blueprint`, used from the inventory). It teaches the four parts to any of the eight crafting professions: 32 blueprint schematics in `schematics.ini`, required level 25.
    - The `craft` event counts the part.
    - The fourth gives the badge Unlocking the Past.
    - Galaxies' riddle values (attribute targets met by experimentation) aren't checked: any part made counts.
    - Allya's Holocron (decor) isn't given.
  - **Soothe the Savage Beast** (Rancor Tamer Diax and Rancor Tamer Zideera), repeatable daily:
    - Find the wild rancor.
    - Perform for it (the Entertainer's Perform: the `ability` event, `ent_perform`).
    - Lead it to the clan's corral as an escort, at walking pace, within 30 minutes.
    - It gives the Piper badge. Galaxies gave it after five completions, and a collection can't count repeats.
    - The salve isn't modelled. The rancor turning wild is the escort failing.
  - **Who may take them:** none is barred, but only a crafter can make the parts, and only an Entertainer can Perform.
  - **crafting_test** now allows schematics for quest items to be blueprints, and blueprints with quest_ ids to be free (they're granted, not sold).

### T9: The Quarantine Zone (Tatooine to Dathomir)

The NGE park. Only swgr.org tells it quest by quest; SWG Legends' wiki has an overview. Neither says which parts are live and which are an emulator team's, and neither gives experience. It came after the Total Experience, so none of it is in our files: no strings, no buildings, no looks for the dead.

- **T9a**: the prologue, the zone's places and people, the dead, and the storyline.
- **T9b**: the zone's rules: no vehicles, the infection, and the camp flights.
- **T9c**: the side content: the 19 topside bosses, the Undead Rancor, Deliver Radio, Forward Watch and the collections.

**Built (2026-12-12): T9a and T9b.**

- **Files:**
  - The story is in the T9 block of `game/hubs/themeparks/quests/dathomir.ini`, and the prologue in the new `themeparks/quests/tatooine.ini`.
  - The zone's sites and pads are in `themeparks/sites/dathomir.ini`, its enemies in `themeparks/spawns/dathomir.ini`, and its people, services and `[zone]` in `dathomir_science_outpost.ini`.
  - The prologue's people are in `mos_eisley.ini` and `mos_taike.ini`, its Lok sites in `themeparks/sites/lok.ini`, and Titus Sypknee in `themeparks/spawns/tatooine.ini`.
  - The camps' collection is in `themeparks/quests/collections.ini`. There is one quest item (the comm module).
- **The prologue, Something is Obviously Wrong** (three quests, level 30, `Park = quarantine_prologue`):
  1. **Policeman Happer** stands by the dead biologist behind Mos Eisley's Biolab. The comlink by the body is Jabba's; Bib Fortuna speaks over it. The satchel holds Derg Prantis's disk, for Cale Herron in Mos Taike.
  2. **The Frame:** demand 3000 credits of Lady Valarian upstairs at the Lucky Despot. Her assassin Titus Sypknee comes as an ambush.
  3. **The Datapad:** Cale's Outpost on Lok (a placed camp at the guides' spot), Derg's Laboratory (a placed bunker, the datapad in its basement), Tyla Gallamby at the zone's starport, and back to Cale. Badge: Mysterious Science Datapad.
- **The zone** is where Galaxies had it, Dathomir's south-west corner, at the guides' coordinates:
  - **The starport**, east of the zone, has the shuttle pad and Lambda, a travel terminal on the planet's network, a cloning tent (a terminal to keep a clone at), and each side's contact.
  - **The gate** is held by Lt. Liam Waurie.
  - **Five camps**, Alpha to Epsilon, each with tents, a 2-1B, and a flight point.
  - **The Research and Prison Facility** is a placed Warren (`bunker_warren_01`): Level 1 at 20-28 m down, Level 2 at 52-76, Level 3 at 84. It stands 66 m north of the guides' -7349 -7310, where the mountain keeps 22 m over its shallowest room.
  - **The administrative building** is a placed Imperial bunker south of it, with rooms on two floors.
  - **Level pads:** the zone's mountains (300-580 m, slopes everywhere) have no flat ground big enough for a camp. Each place stands on a pad laid at its center's height and banked round: a two-point `[trail]` with heights, which the bake already lays (`--trails`). There are 14: the starport, the gate, the five camps, Epsilon's Lambda, the two buildings' doors and the four wrecks.
- **The storyline**, 13 quests at levels 80-92, `Park = quarantine`, each handing on to the next (`Next`):
  - **Mysterious Meeting Request** has three versions, which rule each other out (`Excludes`):
    - Captain Piett's, for a player whose side is the Empire (`Standing = empire friendly`);
    - Han Solo's, for the Rebellion;
    - Guri's, for Black Sun, open to anyone.
  - **Get Inoculated:** Waurie at the gate, then Dr. Zahara Cody at Camp Alpha. Her serum is the Blackwing Inoculation, a 60-minute buff. Each camp's 2-1B renews it (Booster Shot, repeatable).
  - **Speak to Trig**, then **Find the Stormtroopers**: through Gamma and Delta to HX-138 at Epsilon.
  - **Rescue Survivor:** four escorts. Each stormtrooper is brought to the nearest camp, with an ambush when they start to follow.
  - **Shuttle Parts:** four wrecks across the zone, a part beside each. Taking it springs the dead.
  - **Administrative Access:** Inquisitor Klex Fulgor; five bodies on the bunker's two floors; the administrator who rises with the key.
  - **Research Facility, Level 1:** the command console, the damaged module, a comm module from the death troopers, then the console again.
  - **Research Facility, Level 2:** six cryogenic storage units, Dr. Jin's console, the Undead Cryogenic Laboratory Scientist in the small room off the lab, then the console again.
  - **Look for Clues:** two dead scientists and the command console. Dr. Nomi Rhane calls.
  - **Stupid Vents!:** six vents on Level 2, each springing the dead, then the lower-level console.
  - **What Next?:** Dr. Griffax Jin in Experimental Lab 2 on Level 3 talks, then turns (30,000 health, a group's). Then the escape hatch console.
  - **Escape:** out by the hatch, Rhane escorted to Epsilon, then aboard the Lambda.
  - **Debrief** has three versions; only the one for the side met comes (`Next` passes the others quietly). Each gives:
    - 2,000 credits and the swoop;
    - 1,000 standing with the Empire or the Rebellion, for those two sides;
    - the Quarantine Zone Survivor badge (Imperial, Rebel or Black Sun).
  - **Waurie** resets the park (`Resets = quarantine`) so it can be played for another side. The prologue keeps its own park, so it isn't asked again.
- **T9b, the zone's rules** (the engine's, under the zone keys above):
  - **No vehicles or mounts** past the gate (the `[zone]`'s box).
  - **The Blackwing Infection:** -15% health and energy and -5% run speed, on anyone in the zone without the inoculation. It lasts 5 minutes after leaving.
  - **The Rodian Smuggler's flights**, from the starport and between the camps. The fares are Galaxies' 100-2000 credits, a fifth. Each camp is flown to once it's been found on foot (the Quarantine Zone Camps collection: a go_to slot for each camp, 12,000 experience when all five are found).
- **Enemies:**
  - The dead get stronger the deeper in: Infected Prisoners and Convicts by the gate (72-73); Undead Prisoners and Stormtroopers round Gamma and Beta (80-81); Undead Officers and Death Troopers round Delta and Epsilon (85-86).
  - In the facility: Death Troopers on Level 1, Undead Researchers on Level 2, Death Trooper Commanders on Level 3 (88-90). Its bosses are the administrator, the cryogenics scientist and Jin (88-95).
  - Looks are Galaxies' own (decision 5): the prison's prisoners, stormtroopers, an Imperial medic and officers. The death troopers are stormtroopers in black armor.
- **Rewards:** experience is ours, since the guides give none: 12,000-18,000 for the early quests, rising to 60,000 for Jin and the debrief (doubled, bug report 150). Credits are a fifth of the guides' (the debrief's 10,000 is 2,000; Jin 1,000).
- **Changes from Galaxies:**
  - **The facility** is the Warren, not the NGE's own building. Its levels and rooms carry the guides' steps: the command console on Level 1, the cryogenics lab and Jin's office on Level 2, Experimental Lab 2 on Level 3.
  - **The zone's walls** are two lengths at the gate; a wall round 2 km of mountains would hang in the air. The zone's edge is its `[zone]` box.
  - **The starport** isn't a town: the 44 towns each have a city quartermaster. Its cloning tent is a terminal to keep a clone at, not a facility the dead are sent to.
  - **The Flare S Swoop** is our swoop. Galaxies' model isn't in our files, and Galaxies gave it only the first time; here every debrief gives one.
  - **Bib Fortuna** speaks over the comlink, since he stands in Jabba's Palace already. **Cale Herron** waits in Mos Taike; on Lok, his strongbox at the outpost stands in for him.
  - **Not built:** the Blackwing Corvette (an instanced dungeon), and the faction points (standing stands in).
- **Checks:**
  - **hub_audit on Dathomir:** all 288 spots reached, and nothing to look at for kills. The first run found the Epsilon steps and the Lambda's hatch shut in, because the camp's pad and the Lambda's overlapped at different heights and made a pit. They are one pad now. The escape hatch console moved out of a wing reached only by lift.
  - **hub_audit on Tatooine:** all 248 spots reached. **On Lok:** the outpost and the laboratory are reached. The 11 shut in are the pirate hideout's deep rooms, as at T2.
  - **Every point in the Warren and the bunker** stands on a floor (checked against the exported models).
  - **The tests:** `quest_test`, `hub_test`, `services_test`, `crafting_test`, `wildlife_test` and `specialist_test` pass. `hub_test` checks a `[zone]`'s box, name and hazard; `services_test` checks the camp flights' rules and that a zone's hazard lands within a second and a half.
  - **The Godot tests** pass (stage 5 and the travel screen, with a camp fare).
  - **The servers** for Dathomir, Tatooine and Lok start, warning only about people on other planets and escort followers.
- **Still to check in game:**
  - The pads' look in the mountains: their banks, and whether the camps' tents sit level.
  - The Warren's floors at its depth: no stair or lift opening onto the mountain.
  - The infection's notice and its effect on the bars, and the flights' list at a camp.

- **T9c, the side content (built 2026-12-12):**
  - **Files:** the T9c blocks of the same files (sites, spawns, quests and collections for Dathomir, the science outpost's hub file, and the catalog's four radios).
  - **The 19 topside bosses** stand where the guides put them, from Fenn Kay'lay by the gate (level 74) to Vina Maljazara by the administrative building (95). Each has two of the dead with them, the kind that walks that part of the zone. Galaxies gave no levels; these rise with depth.
    - Each keeps 35 m off the zone's places, buildings and wrecks.
    - The 11 with no flat ground near their spot have a small pad of their own (a `[trail]`, 14 m wide). Their spots are pinned in the generator, since after the bake the pads read as flat ground.
  - **The Undead Rancor** (95, 40,000 health, a group's) is loosed from its pen's containment terminal, south of the facility, on a pad of its own. HX-138 gives it once the story is done, daily, with the Undead Rancor Slayer badge.
  - **Deliver Radio:** Jeb Maris at Camp Alpha hands over four radios, one for someone at each of the other camps (`deliver` steps).
  - **Forward Watch** at each camp, daily: twelve of the dead that walk there, in three waves of four (an ambush with waves), at 74-87 by camp.
  - **The zone's south-east reach**, where Vil Burren waits past the gate's line, is a second `[zone]` box of the same name, so the infection and the vehicle rule hold there too.
  - **Collections** (Quarantine Zone):
    - **The Blackwing Dead:** 10 of the Infected, 20 of the Blackwing dead and 15 death troopers, anywhere in the zone. The counts are what the zone holds, as for the other collections.
    - **The Zone's Bosses:** all 19.
    - **Blackwing Bane:** the camps, the dead, the bosses, Deliver Radio and the rancor. It gives the Blackwing Bane badge.
  - **Not built:** the guides' heroic instance in the Corvette, and the zone's weekly quests from the emulator teams.
  - **Checks:**
    - hub_audit on Dathomir reaches all 308 spots and finds nothing to look at for kills. The collections' first counts (20 of each gang) grew a gate-road camp from 3 to 11 enemies; at 10/20/15 no camp of the zone grows.
    - `quest_test`, `hub_test` and `services_test` pass, and the Dathomir server starts with only the warnings from before (people on other planets and an escort's follower).
  - **Still to check in game:** the boss pads on the slopes, and the rancor's size in its pen.

### T10: The smaller sets (optional)

After the parks, by decision 4: Bestine's museum and Om Aynat, Hero of Tatooine, the Krayt Skull, the Cries of Alderaan arc (Rebel and Imperial), the Warren, the six racing tracks (the `race` step already exists), the royal kidnapping, and the Zicx bug bomb. Each has its own text in TE. The Clone Relics' Nym starmap isn't built: it needs Kashyyyk, which our galaxy doesn't have.

**T10a, Hero of Tatooine (built 2026-12-12).** From swglegends.com's walkthrough (swgr.org has no page) and the Total Experience's own conversations; 13 quests at level 40, `Park = hot`.

- **Files:**
  - The quests are in the T10a block of `game/hubs/themeparks/quests/tatooine.ini`, the enemies in `themeparks/spawns/tatooine.ini`, and the sites in `themeparks/sites/tatooine.ini`.
  - The people are in `mos_eisley.ini`.
  - The four Marks are decor (`game/items/placeables.ini`). The explosives and the ring are in the catalog.
- **The Hermit** lives deep in the Squill Cave (the Legacy's site), in its deepest east room at the guides' spot. He asks for the squill skull from the cave's upper passage (squill round it), then sets the four trials.
  - **The Mark of Courage** starts by itself (`Next`).
  - The other three each have their giver.
- **The Mark of Altruism** (the Moisture Farmer, east of Mos Taike):
  - The Altruism cave is the snapshot's `tatooine_beetle_cave`, with the Legacy's Sennex (level 19, as Galaxies had them) in three of its halls and rock beetles in a fourth.
  - Search the crate at the right-hand passage's end for the explosives. Set them in the rocky crevice by the end room (`Needs`).
  - Lead the farmer's wife out at a walk (an escort, with a Sennex ambush). Her daughter is in the text only, since an escort has one follower.
  - Paying the ransom, Galaxies' wrong answer, isn't offered.
- **The Mark of Intellect** (Tearfin in Mos Eisley, one of the guides' seven towns):
  - Question her six smugglers in turn. Each answer comes as the next step starts (a comm).
  - Then point one out: five quests from Tearfin, ruling each other out. Only the thief lies, and the answers fit only one liar, Teevo Kass.
  - A wrong pick resets the questioning (`Resets = hot_intellect`), where Galaxies waited half an hour.
  - The smugglers' names and answers are ours: the guide gives only the pattern ("both of them are lying").
- **The Mark of Courage:** the Wild Bladeback Boar, a boss (level 40) with a herd of Desert Razorbacks. Zucca boars stand in for both looks.
  - The guides' spot west of Mos Espa (-5824 1500) is a hilltop with cliffs all round, and their second spot is in a canyon. The boar is on the nearest broad gentle ground, the basin floor 370 m south-west.
- **The Mark of Honor** (the pirate leader):
  - His bunker east of Mos Eisley isn't in our snapshot: Naboo's pirate bunker stands in at the guides' spot, with pirates (30-33) at its door and in three rooms.
  - He turns on you (`Turns`), fights until he gives up (`Surrenders`), then sends you to the rancher's house (the snapshot's own).
  - There: the rancher's wife, then the intercom outside the room downstairs.
  - Then two quests from the wife, ruling each other out. Warn her (the Mark), or distract her: the pirates escape, and the park's Honor part resets.
  - **The rancher's house and its walled yard** stand at 180 m, where our terrain dipped to 141 under them. A level pad at the floor's height (a `[trail]`, which the Tatooine bake now lays) puts the ground under them.
- **The Mark of the Hero:** the Hermit, once all four are done. The ring Mark of the Hero is ring jewelry, with mitigation, effect resistance and 2% health; Galaxies' Restore Life isn't modelled. The badge is Hero of Tatooine.
- **Rewards:** twice the guide's 23,530 experience (bug report 150), split across the quests. No credits, as in Galaxies. One badge for each Mark and one for the hero.
- **Checks:**
  - **hub_audit on Tatooine:** 265 spots checked and nothing to look at for kills.
    - The intercom in the rancher's house reads as shut in: it's behind the house's doors, the audit's known case.
    - The first run found two more places shut in. The house and its yard stood on our terrain's dip, so even the yard's gate read as shut in until the pad. The boar's spot at the guides' coordinates is a hilltop.
  - `quest_test`, `hub_test`, `services_test` and `crafting_test` pass. crafting_test now lets decor named `decor_themepark_` be quest rewards rather than an Architect's.
  - The Tatooine server starts, warning only about people on other planets and the escort's follower.
- **Still to check in game:**
  - The rancher's house on its new pad, and walking down to the intercom.
  - The Altruism cave's halls with the Sennex in them, and the escort out at a walk.
  - The pirate bunker's rooms.
  - Tearfin's six smugglers standing clear of Mos Eisley's moisture harvester.


**T10b, Bestine's museum and Om Aynat (built 2026-12-12).** Both are small pre-NGE sets the guides barely cover: the steps and lines are the Total Experience's (`theme_park_bestine/curator`, `static_npc/tatooine/om_aynat`), and the two givers' spots and looks are the guides' and SWGEmu's mobile files (`dressed_tatooine_lilas_dinhint`, `dressed_tatooine_om_aynat`). Eight quests, `Park = bestine_museum` and `om_aynat`.

- **Files:** the T10b blocks of `themeparks/quests/tatooine.ini` and `themeparks/spawns/tatooine.ini`, Lilas Dinhint in `bestine.ini`, Om Aynat in `mos_entha.ini`, and the four artifacts and the ale in the catalog.
- **Lilas Dinhint's thefts** (the museum's curator, in his office off the foyer at the guides' spot). Four in turn, levels 11-14:
  - The Tusken Raider robe from the assault on Fort Tusken.
  - Chief miner Melnea Arnthout's armor.
  - An antique mineral scanner.
  - The dried meat left from the Hutts' first feast.
  - Each artifact's tracking beacon leads to a thief's camp in the desert round Bestine: a Jawa; a hired thief who had an "arrangement" with the curator; one waiting for a fence; and a prospector who took the meat for a gemstone. Each comes with a hanger-on of the Legacy's.
  - The thief's line is the Total Experience's, as a comm. The artifact drops from them (`collect`).
  - Galaxies' beacons pointed at random mission spots: these four places are ours, 500-700 m out.
- **Om Aynat's escorts** (his food stand, the café by the guides' spot in Mos Entha, where the NGE moved him from Bestine). Four in turn, levels 6-9, each found 250-400 m out and led back, with two womp rats on the way:
  - The Sand Dragon 'Fresher rep.
  - His legal advocate, in the Talusian Flatbread lawsuit.
  - The Fallen Star's late chef, for Moff Tour Aryon's banquet.
  - A Dune-Hearts client the curator's broken messenger droid sent astray.
- **Rewards:** experience and credits are ours (neither guide gives them).
  - The Bottle of Corellian Ale is a treat: 5% stamina for 30 minutes.
  - The proclamation, the photograph and the recording rod were Galaxies' junk to sell, so they come as credits: no item is only for show.
- **Checks:**
  - hub_audit on Tatooine reaches the four thieves' camps and finds nothing to look at for kills. The one spot shut in is still T10a's intercom inside the rancher's house.
  - `quest_test`, `hub_test`, `services_test` and `crafting_test` pass.
  - The Tatooine server starts, warning only about people on other planets and the escorts' followers.
- **Still to check in game:** Om Aynat by the café's table, and the escorts' walk into Mos Entha.

**T10c, the Krayt Skull (built 2026-12-12).** From swglegends.com's guide (spots, levels and Borvo's credits) and the Total Experience's own conversations (`epic_quest/krayt_skull/*`); the looks are Galaxies' own (`borvo`, `dressed_borvos_*`, `huff_darklighter`, `dressed_darklighter_niece`, `darklight_guard`). Nine quests: Borvo's five on Naboo and Corellia (levels 25-27, `Park = krayt_skull_borvo`), then Huff's four on Tatooine (level 30, `Park = krayt_skull_huff`).

- **Files:**
  - Borvo's quests are in the T10c block of `themeparks/quests/naboo.ini`, Huff's in `themeparks/quests/tatooine.ini`; the enemies in `themeparks/spawns/naboo.ini` and `tatooine.ini`; the Darklighter estate's site in `themeparks/sites/tatooine.ini`.
  - Borvo's guard is in `moenia.ini` (Borvo himself is the Legacy's), the CorSec captain and Detective Maerzen in `coronet.ini`, and Huff, his two guards and his friend Tavin Rook in `anchorhead.ini`.
  - The five quest items are in the catalog, and the skull is decor (`placeables.ini`).
- **Borvo's guard** (in Moenia's cantina, beside Borvo):
  - Bring in the wounded Dagorel from west of Moenia, with two of Moenia's police after him (an escort).
  - Stop Frangee, the undercover cop, on his way to his ship. His badge drops from him.
- **Detective Niksel** (Corellia): show Frangee's badge to Captain Thale Dustrunner in Coronet's Capitol, who takes you for Niksel.
  - The witness Aldalad is dead at his pickup point. Detective Maerzen, at his landing north-east of Coronet, has the seized credits in a strongbox.
  - The captain tells you to take them to HQ; you take them to Borvo's guard instead (`apply`, consumed).
- **Borvo:**
  - Kill the Imperial assault squad at their downed shuttle in the swamps (the guides' spot), five troopers with a sergeant.
  - Kill his old partner Montrus at the meeting Borvo set up, and bring back the necklace. The reward is the Tusken King's Rifle, a quest item with someone's initials on the stock.
- **Huff Darklighter** (his estate south-west of Anchorhead, the snapshot's own house, now a site):
  - Show the rifle to Huff's guard at the door (`apply`, consumed).
  - His test: carry the estate's documents to Tavin Rook in Anchorhead's square (`Grant`, then `apply`), and come back.
  - Huff: bring his niece home from the ridge north-west of the estate, with three of Jabba's goons hunting her. The codephrase "Biggs is Alive in Spirit" is in the text.
  - Huff: kill Jabba's slaver at the meeting spot, with two hands.
- **Our places:** Galaxies picked Aldalad's pickup, Maerzen's landing, Tavin Rook's spot and the slaver's meeting spot at random; ours are fixed. The guides' Sennex slave bunker (70 -5256) is inside our Anchorhead, so the slaver is 700 m south-west of the estate.
- **Left out:** borvo_guard2's opening (fetch Borvo's antique bowl from CorSec's property stash), a variant of the first job.
- **Rewards:**
  - Borvo's credits are the guide's 1,000, 2,000, 2,000, 2,000 and 5,000; the experience is near twice the guide's 4,318 a quest (bug report 150). Huff's credits are ours.
  - The Polished Krayt Dragon Skull came after our snapshot: Galaxies' `skeleton_krayt_head_style_01` stands in (decision 5). It's a real krayt's head, 5 m long.
  - With it comes a Tusken Cycler Rifle, "one of my rifles".
- **Checks:**
  - **hub_audit:** Naboo (375 spots), Corellia (516) and Tatooine (270) reach every quest spot, apart from T10a's intercom inside the rancher's house, and find nothing to look at for kills.
    - The first Naboo run found the Quarantine Zone camp collection's five visits checked on Naboo too: they had no `Planet`, so they counted at those coordinates on any planet. They now name Dathomir.
  - `quest_test`, `hub_test`, `services_test` and `crafting_test` pass.
  - The Naboo, Corellia and Tatooine servers start, warning only about people on other planets and the escorts' followers.
- **Still to check in game:**
  - Borvo's guard beside Borvo in Moenia's cantina, and Dagorel's walk in through its doors.
  - The captain in the Capitol's lobby, on its sunken floor.
  - The niece's walk down from the ridge to the estate's door.
  - The krayt skull's size in a house.

**T10d, the Cries of Alderaan (built 2026-12-12).** Galaxies' 2003-04 story arc about Dr. Vacca's Dead Eye serum, all three acts for each side. The lines are the Total Experience's (`theme_park/alderaan/act2/*`, and `conversation/coa3*` for Act 3); Act 1's fragments, Act 3's places, the badges and the faction points are swglegends.com's; the looks and levels are SWGEmu's mobile files. 23 quests: 12 Rebel (`Park = coa_rebel`, `Standing = rebellion friendly`), 11 Imperial (`Park = coa_imperial`, `Standing = empire friendly`), levels 15-38.

- **Files:**
  - The Rebel quests are in the T10d block of `themeparks/quests/corellia.ini`, the Imperial ones in `themeparks/quests/tatooine.ini`; enemies in `themeparks/spawns/` (Corellia, Tatooine, Yavin 4, Dantooine), places in `themeparks/sites/` for the same four.
  - People: `tyrena.ini`, `bestine.ini`, `yavin4_mining_outpost.ini` and `dantooine_imperial_outpost.ini`. The quest items are in the catalog.
- **One coordinator a side** where Galaxies had five: the Rebel Coordinator in Tyrena's square and the Imperial Coordinator in Bestine (both at the guides' spots).
  - Their Information Officers wait in the city's Commerce Guild hall and the Tactical Officers in its Combat Guild hall, as the coordinators say. The guides put the Imperial Information Officer in Narmle; ours is in Bestine.
  - Off world, each side has one headquarters at the guides' spot: the Rebels on Yavin 4 (the Rebel Commander, then Princess Leia and Dr. Vacca), the Empire on Dantooine (the Imperial Commander, then Colonel Veers).
- **Act 1, Codes:** the four fragments of an encoded transmission drop from four of the planet's gangs (the Rebels': Meatlumps, Hidden Daggers, Flail and CorSec Deserters; the Empire's: Desert Demons, Valarian Syndicate, Alkhara Bandits and Jabba's Syndicate). Assembled and brought to the coordinator: the Project Dead Eye badge and 500 faction points.
- **Act 2, Loyalties (Rebels):**
  - Skimmer's friend in Tyrena has her encoded disk.
  - The decoder's six obsolete parts come from scavengers north-west of Tyrena; the coordinator builds it, where Galaxies had the player craft it.
  - Drive five bounty thugs off Lyda Skims east of Tyrena, and hear her story.
  - The disk goes to the Rebel Commander on Yavin 4, who sends you against the Imperial relay station 2 km off: its captain drops the pass-key, and the interface override device (`Grant`) sends the Princess's message from the terminal inside (`Needs`). Badge: Vacca's Allegiance, 750 faction points.
- **Act 2, Loyalties (Empire):** the informant in Bestine; the Rebel slicer south-west of Bestine, whose message drops from her; the message to the Imperial Commander on Dantooine (`deliver`); then the Drall camp, eight Drall with their Rebel guard. Same badge and points.
- **Act 3, Dead Eye (both), once Act 2 is done** (Vacca thanks the Rebel who sent him the message):
  - The Information Officer's briefing.
  - Off world, pass yourself off as one of Jabba's people with his lookout, then repair the broken-down caravan's grav unit 1.2 km on and take its disk. The guide's dialogue quiz is in the lookout's comm; wrong answers aren't modelled.
  - The Tactical Officer's flora warehouse outside the city: Galaxies' outpost shed, as the guide describes, with two guards at the door and five inside. Open the drum for the Alderaanian flora, set the self-destruct at the terminal in the same room, hand the flora in for 50 faction points. A repeatable raid comes after (`Cooldown = 20`).
  - Then Leia or Veers off world. Rebels hold the research facility 2 km south of the outpost against three waves of four strike troopers (`Ambush`), then meet Vacca. Imperials kill the eight Rebels guarding theirs, north of the outpost, and set its self-destruct at the outside terminal.
  - Badge: Cries of Alderaan: Final Chapter, 750 standing with the side and 75 faction points.
- **Stand-ins (decision 5):** placed buildings, since none of these places is in the snapshot: the outpost shed for both warehouses, an Imperial storage shed for the relay station, the Imperial research bunker for both research facilities, tents for the headquarters, a landspeeder and swoops for the caravans. Veers's own look came after our snapshot: an Imperial colonel's stands in.
- **Left out:** the Dead Eye schematic the Rebels' recruiters gave out, which needs Galaxies' science crafting; Act 1's first-to-decode contest; the acts' faction bonus for the winning side.
- **More than 255 kinds of people a hub:** Corellia's hub had 252 of the 255 person looks a hub could hold, too few for these five. The cap was a leftover from when a look went out in one byte: the protocol has sent looks past 255 in two bytes for some time (`net::max_looks`, 1024). A hub may now hold 768, leaving a quarter for the companions' looks that come after it, and `hub_test` loads one with 300.
- **Checks:**
  - **hub_audit:** Corellia (526 spots), Yavin 4 (74) and Tatooine (280) reach every quest spot, apart from T10a's intercom inside the rancher's house, and find nothing to look at for kills. Dantooine's are with T10e's below.
    - The first Corellia run found the flora warehouse's five back rooms shut in: the hillside where it first stood put them under the hill. It now stands on level ground 80 m away.
  - `quest_test`, `hub_test`, `services_test` and `crafting_test` pass.
  - The Corellia, Tatooine, Yavin 4 and Dantooine servers start, warning only about people on other planets and the escorts' followers.
- **Still to check in game:**
  - The flora warehouse on its new ground, and the guards inside.
  - The caravans' vehicles standing clear of the road's rocks.
  - The three waves at the Rebels' research facility.

**T10e, the Warren (built 2026-12-12).** Colonel Bors Teraud's Imperial research facility on Dantooine, where his cyborg experiments got loose. Every line, terminal and item name is the Total Experience's (`theme_park/warren/*`, `warren_item_*`); the spots, the order, the badges and the faction points are swglegends.com's walkthrough; the cast's looks and the enemy roster are SWGEmu's mobile files (`dungeon/warren/*`), which use Galaxies' own `warren_*` looks. Nine quests, levels 60-66, `Park = warren`, open to anyone.

- **Files:** the quests are in a new `themeparks/quests/dantooine.ini`, the enemies in the T10e block of `themeparks/spawns/dantooine.ini`, and the Warren's site (its name, no building) in `themeparks/sites/dantooine.ini`. O'Evitt Piboi, Phy Hudgen, M'anx Try, Dirk Maggin and Mirla are in `dantooine_imperial_outpost.ini`, Captain Heff in `theed.ini`. The quest items are in the catalog.
- **The building:** the snapshot's own `bunker_warren_01`, with Galaxies' 133 furnishings (drums, skeletons, terminals), on the terrain's "Warren Flattening Layer" (height 1.0). The guide's spots, read with the building at yaw 0, are turned into its frame (Galaxies -546.7 -3846.2, turned 20.6°), and each falls in its room (`floors.py`): the main room 28 m down, the Master Control Room and droid lab 20 m down, the labs and the control room 52 m down, Teraud's quarters 68 m down, Mirla's hiding place 76 m down, and the reactor and creature labs 84 m down.
- **The quests:**
  - *The Warren* (O'Evitt Piboi, 270 m north-east of the door): his Main Entry Passkey (`Grant`) opens the access panel (`Needs`). Get past the loyalists in the entry hall and hear Phy Hudgen out.
  - *The Master Control Room* (Phy Hudgen): search the main room's dead worker, metal chest, locker and MagSeal container for the four pass-keys. Take the Turret Sequence from the worker who died by the elevator and speak it to the turret terminal in the droid lab. Then put a pass-key in each of the Master Control Room's four terminals.
  - *Teraud's Treachery* (Phy Hudgen): download experiments #1046, #1173 and #1230 from three terminals, and the Encryption Key from its generator.
  - *Reactor Core Overload* (M'anx Try): take a control rod from each of the two storage drums 84 m down and bring them to M'anx. Throw the two lockdown override switches, insert the rods in the reactor core, and download Teraud's own log (Entry 1784) in the Master Control Center.
  - *Evidence for the Empire* (Phy Hudgen, once both are done): the four disks and the key go to Captain Heff in the Theed Palace. Badge: Warren: Imperial Hero, and 500 standing with the Empire (the guide's 500 Imperial faction points).
  - *Mirla* (Phy Hudgen): take her husband's letter from a dead worker in the main room, clear the debris in front of her hiding place, and give it to her. Badge: Warren: Compassion.
  - *Cell 21342* (Mirla): deal with Jerrd Sonclim, the cell's guard; speak Mirla's password at the cell door; search Inquisitor Janna bel Arde's body for her Imperial Communication Disk, and take it to Captain Heff.
  - *Colonel Bors Teraud* (Dirk Maggin, the dying loyalist) and *Doctor Knag* (M'anx Try): the two bosses, Teraud (68) in his quarters across from the control room and Knag (66) in the creature labs.
- **Enemies (levels 60-66, Dantooine's range; the guide's "60+"):** Teraud's loyalists, loyalist cyborgs and commanders; his scientists and an insane computer scientist; the Inquisitor's stormtroopers and officers, who shoot anyone on sight; crazed irradiated workers; cyborg huurtons, slice hounds, tusk cats, dune lizards and a bol; the droid lab's agro-droids; and the altered AT-ST 84 m down. They drop Dantooine's loot.
- **What's ours:** Galaxies' elevator locks and the turret are quest steps here, not locked doors: nothing stops a player walking ahead, but each step's objects only work in order. The passwords spoken in spatial chat are use steps. Left out: the two unstable creatures that dropped DNA for Galaxies' Bio-Engineers (a narglatch and a hawkbat), and the Rare Melee Weapons collection's White Thranta Lance.
- **Checks:**
  - **hub_audit on Dantooine** reaches all 100 quest spots (T10d's and T10e's) and finds nothing to look at for kills; the Warren's three levels are joined by its six elevators (lifts).
    - The first run found 44 spots shut in: we had placed a second Warren over the snapshot's own, which we'd missed. Ours is gone and every spot turned into the snapshot's frame.
  - **Every point in the Warren** stands on its room's floor (`floors.py`, against the exported model).
  - `quest_test`, `hub_test`, `services_test` and `crafting_test` pass.
  - The Dantooine and Naboo servers start, warning only about people on other planets.
- **Still to check in game:**
  - Riding the Warren's elevators down, and the cast in their rooms.
  - Phy Hudgen beside Galaxies' own furnishings in the entry hall.
  - Captain Heff in the Theed Palace.

**T10f, Racing (built 2026-12-12).** Galaxies' six timed swoop tracks. The checkpoints and the coordinators' spots are SWGEmu's racetrack screenplays (`screenplays/racetracks/*.lua`); their Lok Marathon matches swglegends.com's checkpoint list to the meter. The coordinators' lines, every leg's name and the badges are the Total Experience's (`theme_park/racing/racing`, `conversation/racing_*`, `badge_n`). Each coordinator is a protocol droid, as in SWGEmu. Six quests, `Park = racing`.

- **Files:** the quests are in a new `themeparks/quests/racing.ini`, each naming its planet; the coordinators stand in `mos_entha.ini`, `coronet.ini`, `keren.ini`, `lok_nyms_stronghold.ini`, `narmle.ini` and `nashal.ini`.
- **The tracks** (`race` steps, from the coordinator and back; legs and straight-line length):
  - The Mos Espa Circuit (Tatooine, north of Mos Entha): 16 legs through Beggar's Canyon, 8.6 km.
  - The Agrilat Swamp Circuit (Corellia): 14 legs, 4.7 km.
  - The Keren Street Race (Naboo): 11 legs over Keren's bridges and streets, 1.8 km.
  - The Lok Marathon (from Nym's Stronghold): 18 legs round the volcano and back, 23.5 km.
  - The Narmle Memorial Rally (Rori): 16 legs through Narmle and out, 2.2 km.
  - The Nashal River Race (Talus): 17 legs along the waterways, 10.5 km. Vehicles hover over deep water, so it can be ridden.
- **The clock:** Galaxies gave the badge to the day's fastest racer. We have no daily leaderboard, so each track has a time limit instead, its straight-line length at 15 m/s: 575, 315, 120, 1570, 150 and 700 seconds. Any speeder beats it (the guides' timed runs average 17-19 m/s) and a runner doesn't. Finishing inside it gives the track's badge (Racing: Mos Espa Track Champion and so on), 1500 XP and 500 credits, once a day (`Repeatable`, `Cooldown = 20`).
- **Checks:**
  - `quest_test` loads all six (a `race` step allows 32 checkpoints; the Lok Marathon has 19).
  - The Tatooine, Corellia, Naboo, Lok, Rori and Talus servers start with their coordinators.
  - hub_audit doesn't walk race checkpoints, so the tracks themselves are unchecked.
- **Still to check in game:** a run of each track on a speeder against its limit, and the Nashal River Race's legs over water.

**T10g, the royal kidnapping (built 2026-12-12).** Galaxies left this one unfinished: a transmission said pirates were holding members of Naboo's royal family for ransom at -1500 -1730, but the guide found nothing there. The Total Experience has the noble's lines (`theme_park/royal_kidnapping/nobles`), and SWGEmu has the three nobles and the pirates (`misc/naboo_kidnapped_noble_0*`, `naboo/naboo_dread_pirate`, `naboo_pirate_*`), so we finish it as one quest, level 22, `Park = royal_kidnapping`.

- **Files:** the quest in the T10g block of `themeparks/quests/naboo.ini`, the pirates in `themeparks/spawns/naboo.ini`, their camp in `themeparks/sites/naboo.ini`. The RSF Communications Officer (in the Theed Palace, beside Captain Heff) and the three nobles are in `theed.ini`.
- **The quest:** the officer took the transmission. Deal with the five pirates at the hideout (their dread pirate leads them), tell the nobles they're free (the noble takes you for another pirate first, as in Galaxies), and report back: 250 standing with the RSF. The transmission's own words aren't in the Total Experience's strings: the officer gives it in ours.
- **Checks:**
  - hub_audit on Naboo reaches every quest spot (376) and finds nothing to look at for kills.
  - `quest_test` passes, and the Naboo server starts.
- **Still to check in game:** the hideout's tents and crates on the slope, and the nobles in the palace.

**T10h, the Zicx bug bomb (built 2026-12-12).** Goru Rainstealer's grenade, made of live Zicx in Sarlacc bile. The lines are the Total Experience's (`epic_quest/zicx_bug_bomb/rori_goru_rainstealer`, `spawning/static_npc/tato_zicx_jowir`, `tato_zicx_palu`); the spots, enemies and rewards are swglegends.com's guide; Goru, Jowir, Palu and Feinu wear Galaxies' own looks. Four quests, levels 30-32 (the guide's "30 and higher"), `Park = zicx`.

- **Files:** the quests are in the T10h block of `themeparks/quests/tatooine.ini`, the Valarian thieves and swoopers in `themeparks/spawns/tatooine.ini`; Goru in `narmle.ini`, Jowir, Palu and Feinu in `wayfar.ini`. The bomb and the quest items are in the catalog.
- **The quests:**
  - *A Special Weapon* (Goru, in the courtyard south-west of Narmle's starport): his calling card (`Grant`) goes to Jowir Ar'Lensa in Wayfar, on Tatooine.
  - *Specially Processed Spice* (Jowir): six Valarian thieves on the palace road north-west of Wayfar; an assassin carries his spice. Reward: a jar of Zicx bugs.
  - *Palu's Sister* (Palu, across town): drive off the four swoopers holding her sister Feinu just outside town and walk her home (`escort`). Reward: the Treated Protective Coverall.
  - *The Zicx Bug Bomb* (Palu, once both are done): wearing the coverall, extract a jar of bile from the Sarlacc in the Pit of Carkoon (the coverall is used up), and bring both jars to Goru on Rori.
- **The bomb** (`wp_grenade_zicx`, Galaxies' own `grenade_bug_bomb`): a grenade with a 30% wider blast and the bio grenade's poison on a hit, paid for in damage (0.83 of a grenade's) to stay within the sidegrade budget. Only the quest gives it: the grenade family's schematics leave it out (`Exclude`).
- **What's ours:** the coverall is a quest item the bile step takes, where Galaxies made it wearable clothing with disease resistance for 24 hours (we have no disease resistance to give).
- **Checks:**
  - hub_audit on Tatooine reaches the thieves' road, the swoopers' spot and the Sarlacc (280 spots, apart from T10a's intercom) and finds nothing to look at for kills.
  - `quest_test`, `hub_test`, `services_test` and `crafting_test` pass. crafting_test now names the bomb beside the traps among the neutral weapons nobody crafts.
  - The Tatooine and Rori servers start, warning only about people on other planets and Feinu's escort.
- **Still to check in game:** the bomb's model in hand and its throw, and Feinu's walk into Wayfar.

### T11: Galaxies' own quest givers and the last set pieces

**Built 2027-01-01** (the owner: "is there other random set pieces like that dj for jabbas palace that we just havent implemented yet?", then "ok do all the rest"). What the archives hold that nothing in the game used. 36 quests. The lines, people, order and kinds of job are Galaxies' (`static_npc`, `conversation` and `quest` strings); the givers stand at SWGEmu's spots. Galaxies picked each job's place afresh, so those are ours.

**T11a, Corellia's spies and smugglers** (levels 30-39, 27 quests):

- **Sergeant Tarl and Captain Pellaeon** (Coronet's south civilian hall, `Park = pellaeon`): seven jobs. Pellaeon's need an Imperial in good standing.
- **Irenez and Garm Bel Iblis** (Coronet's Capitol, `garm_bel_iblis`): three jobs for anyone, then seven for a Rebel in good standing.
- **Corran Horn** (Doaba Guerfel's combat guild, `corran_horn`) and **Hal Horn** (by the steps of Tyrena's civilian hall, `hal_horn`): three each.
- **Two moved off their Galaxies spots:** the first step of Coronet's north civilian hall and of Tyrena's is a hair over the 0.5 m a player walks up, so you'd have to jump it. Coronet's south hall has the same rooms and can be walked into.
- **Zakarisz Ghent** (Doaba Guerfel's cantina, `talon_karrde`): four jobs for Talon Karrde, who sits in Mos Eisley's cantina.
- Ten camps and some ambushes of their own; the camps are never a terminal mission's (`Missions = no`).

**T11b, Tatooine** (9 quests):

- **Bestine's election** (`bestine_election`, levels 12-18): Governor Tour Aryon, then Victor Visalis's campaign or Sean Trenwell's (`Excludes`): three pieces of evidence for a vote, dirt on the rival, and a last job. Victor's is the Tusken Executioner in Fort Tusken's lower hall. Sean's is the log of the Red-Sin Valon, whose wreck is the snapshot's own, south-east of Bestine, and had never been exported.
- **The museum's showcase** (`bestine_museum`): the six artists in Mos Eisley, Mos Entha, Mos Espa and Wayfar. You keep a copy of the painting you pick.
- **Life Day** (`life_day`, level 5): Kkatamk in Anchorhead sends you to four Wookiees in the Lake Retreat's courtyard. The orb or one of three paintings.
- **Left out:** the election's monthly vote with a winner who changes the town, Sean's Hutt informant, Victor's stones, and Galaxies' weapon rewards. Life Day is all year, once a character.

**T11c, people, beasts and wrecks** (scenery):

- Chewbacca with Han Solo in Nym's cantina; 4-LOM and an RA-7 droid at Jabba's; an RA-7 in the Emperor's Retreat; the Jawa Traders' five droids, one of them Darth Maul's probe; a varactyl in Mos Espa; two tauntauns in the Rebels' Echo Base.
- The Dim-U: a nun in Mos Entha, and an open-air chapel of seven and a bantha south of it.
- In the cantinas ([CANTINAS.md](CANTINAS.md)): Talon Karrde, a Gotal and an Arcona in Mos Eisley's, a Nautolan in Kaadara's, and the nine murder mystery guests in Kaadara's hotel.
- Wrecks, composed of Galaxies' debris in `themeparks/sites/`: a TIE fighter and the X-wing it fought (Tatooine, 4200 -2920 and 4417 -2795), an AT-AT (Lok, -1500 -2320) and droid fighters (Naboo, 1169 -1202).
- **Already in the game:** the Geonosian bunker (the Bio-Lab, Yavin 4) and Luke Skywalker (the Rebel camp, Yavin 4). **Not here, by earlier decisions:** the Avatar Platform and the Myyydril Caverns (Kashyyyk), and the Force-sensitive village.

**Files:** the `T11a`, `T11b` and `T11c` blocks of the towns' hub files and of `themeparks/quests`, `spawns` and `sites`; the quest items in the catalog; the decor in `items/placeables.ini`.

---

## Sources

- **Ours**: `tools/manifests/swg-total-experience-2005.tsv`; the string tables `string/en/theme_park*/`, `conversation/theme_park_record_keeper_*`, `static_npc/lok/nym.stf`; the snapshots `snapshot/<planet>.ws` (`swgtool snapshot`).
- **Web** (read 2026-12-11):
  - [swgr.org: Theme Parks](https://swgr.org/wiki/theme_parks/), and its pages for the [Imperial](https://swgr.org/wiki/imperial-theme-park/), [Rebel](https://swgr.org/wiki/rebel_theme_park/), [Nym's](https://swgr.org/wiki/nym_theme_park/), [Meatlump](https://swgr.org/wiki/meatlump_theme_park/), [Marauder](https://swgr.org/wiki/marauder-theme-park/), [Witches of Dathomir](https://swgr.org/wiki/witches-of-dathomir-theme-park/) and [Quarantine Zone](https://swgr.org/wiki/quarantine-zone-theme-park/) parks and the [Celestial Temple](https://swgr.org/wiki/celestial_temple/)
  - [swglegends.com: Theme park](https://swglegends.com/wiki/index.php?title=Theme_park), and its pages for [Jabba's](https://swglegends.com/wiki/index.php?title=Jabba%27s_Theme_Park), [Nym's](https://swglegends.com/wiki/index.php?title=Nym%27s_Theme_Park), [Meatlumps](https://swglegends.com/wiki/index.php?title=Meatlumps_Theme_Park), [Marauder](https://swglegends.com/wiki/index.php?title=Marauder_Theme_Park), [Witches of Dathomir](https://swglegends.com/wiki/index.php?title=Witches_of_Dathomir_Theme_Park), [Imperial](https://swglegends.com/wiki/index.php?title=Imperial_Theme_Park), [Rebel](https://swglegends.com/wiki/index.php?title=Rebel_Theme_Park), [Valarian](https://swglegends.com/wiki/index.php?title=Valarian_Theme_Park) and [Jedi](https://swglegends.com/wiki/index.php?title=Jedi_Theme_Park) parks
  - Not readable by automated fetch: [swg.fandom.com: Theme park](https://swg.fandom.com/wiki/Theme_park) (HTTP 402); the Stratics guides archived on swgemu.com (HTTP 403)

