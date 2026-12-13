# Dungeons and Heroics

**Status: in progress (2026-12-13); the user approved every decision on 2026-12-13, decision 8 as no lockout. The user chose the order on 2026-12-13: dungeons and heroics first, then the Battlefront II campaign, then player Jedi, then original Old Republic quests. Built: E4's gates, keypads, switches and containers (below), E7's forge rooms, the Death Watch Bunker (D1) but for its bomb droid, valve puzzle and jetpack, and the Geonosian Bio-Lab (D2) but for its debris and trash heap. Before it, only what the [Themeparks](THEMEPARKS.md) placed: the Death Watch Bunker and Yavin's Geonosian complex as sites, the Warren (T10) and the Quarantine Zone's prison (T9) as dungeons of their own.**

Galaxies' group content beyond the themeparks: three dungeons with quest chains of their own (the Corellian Corvette, the Death Watch Bunker, the Geonosian Bio-Lab) and the six heroics of 2007-09 (Axkva Min, the Tusken King, Exar Kun, IG-88, the Lost Star Destroyer, the Battle of Echo Base). This plan says what each was, what our files have for it, what the engine lacks, and how to build it.

Facts marked *(TE)* come from our Total Experience files (the world snapshots `snapshot/<planet>.ws` and `snapshot/dungeon1.ws`, the buildings' `.pob`s, the mobile templates). Facts marked *(web)* come from the wikis under [Sources](#sources): both describe today's emulator servers (SWG Legends and SWG Restoration), not the live game, so where they differ, and where one adds something of its own, it's said. Anything marked **proposal** is ours.

---

## The roster

| | Where | Era | Levels *(web)* | Instanced | Our files *(TE)* |
|---|---|---|---|---|---|
| **Corellian Corvette** | dungeon1 (taken from Naboo, Tatooine or Corellia) | 2004 | 75-81 elites | yes, a group's own ship | `space_dungeon_corellian_corvette` (+ `_imperial`, `_rebel`), 68 cells; 48 copies in `dungeon1.ws` |
| **Death Watch Bunker** | Endor, -4680 4330 | 2004 | 85-90 | no (its doors reset) | in our world already (65 cells) |
| **Geonosian Bio-Lab** | Yavin 4, -6450 -360 | launch | 80-93 | no | in our world already |
| **Axkva Min** | Dathomir, the Nightsister Stronghold's cave | Chapter 7, 2007 | 90 | yes | `night_sister_stronghold` at -4086 -136 (12 cells); Axkva Min's own look (`dressed_dathomir_nightsister_axkva`) |
| **Tusken King** | Tatooine, an instanced Mos Espa | Chapter 7 | 90 | yes | Mos Espa (our hub) |
| **Exar Kun** | Yavin 4, the temple at the dig site, 4846 5575 | 2008 | 90 | yes | `temple_exar_kun` (17 cells) |
| **IG-88** | Lok, Nym's Factory Compound, -7677 3511 | Chapter 7 | 90 | yes | IG-88's look (`ig_88`), droidekas, battle droids; **the compound isn't in the TE snapshot** |
| **Lost Star Destroyer** | Ord Mantell space, then aboard | 2008 | 80-90 | yes | Galaxies' Star Destroyer interior (`space_dungeon_star_destroyer`, Jump to Lightspeed's); Battlefront II's Star Destroyers in our space maps; dark troopers |
| **Battle of Echo Base** | Hoth | 2009 | 90 | yes, one faction | **Hoth isn't on the TE discs**; Battlefront II's Hoth is our battlefield, with AT-ATs, AT-STs and snowspeeders |

Left out of this plan: the Avatar Platform and the Myyydril Caverns (Kashyyyk isn't a world of ours) and Mustafar's dungeons (not on the discs).

---

## What the engine has, and lacks

Has:
- **Battles as servers of their own** (`HubNetwork::Battle`): a player is handed from the open world to a battle's `GameServer` with a ticket, with their gear, and back. A battle's `World` can be the planet's own (`world` null: "the hub's"), so a private server can stand on the open world's ground.
- **Bosses and elites** (`Boss = yes`), NPC specials (`npc_specials.ini`, [NPC abilities](NPC_ABILITIES.md)), group looting with need/greed (groups of 20), quest ambushes in waves, escorts, timed steps, collections and badges, `apply`/`use`/`emote` steps, doors and lifts in Galaxies' buildings, and Battlefront II's vehicles on Hoth.

Lacks (the engine work, [E1-E8](#engine-work)):
- An **instance**: a group's own copy of a place, entered together, with a time limit and a way out.
- **Encounters**: a boss fight's script (phases at health marks; adds in waves; a sealed room; an invulnerability until adds die; hazards on the ground; an NPC that must survive).
- **Interactive objects** with state inside an instance: terminals with codes, keypads, force walls, elevators locked until a console is used, containers that spawn a guard when opened.
- **Tokens and a vendor** that sells for them; **jewelry sets** with bonuses at 2, 3 and 4 pieces.

---

## Decisions

The user's choices (2026-12-13): each the recommendation below, except decision 8 (no lockout).

1. **Instances.** **(Recommended)** The Corvette and all six heroics are instances: a group's own server, as a battle is, on the planet's ground where the place is in our world (Axkva Min, Exar Kun, IG-88, the Tusken King's Mos Espa), or on a world of its own (the Corvette's ship from `dungeon1`; Echo Base on Battlefront II's Hoth; the Star Destroyer). The Death Watch Bunker and the Geonosian Bio-Lab stay in the open world as Galaxies had them, the bunker's doors resetting 10 minutes after they open.
2. **Which version.** The heroics are Sony's, but we only know them through the emulators' guides. **(Recommended)** Build what both guides agree on, and leave out what's plainly one server's own: Restoration's four difficulty modes, the Box of Achievements, Legends' reward boxes and permanent +1 stats per run. Where they disagree on a mechanic (Axkva Min's last fight, Suin Chalo's elements), take Legends', which keeps to the live game.
3. **Where the heroics begin.** Galaxies started them in Aurilia, on Dathomir (Chapter 7), which isn't in the TE snapshot. **(Recommended)** Each pre-quest starts at its chain's first real stop in a town we have (Axkva Min: Rohak at Dathomir's Science Outpost; the Tusken King: the Tusken Fanatic in Mos Eisley; Exar Kun: Professor Wagglehorn in Tyrena; IG-88: Kaibe at Nym's Stronghold; the Star Destroyer: its three faction officers at Yavin 4's Mining Outpost; Echo Base: a recruiter on each side at a starport). The token vendor (Sivarra Mecheaux) and a travel consultant who flies a group to the entrances (Maximillian, 2,500 credits) stand in Mos Eisley's cantina. Or **build Aurilia** at its spot on Dathomir from Galaxies' pieces: closer to the original, much more to place.
4. **Echo Base on Battlefront II's Hoth.** **(Recommended)** Galaxies' Hoth isn't on our discs; Battlefront II's is our battlefield, with its AT-ATs, AT-STs, snowspeeders, shield generator and Echo Base's hangars. Phase 1 is its battlefield (Imperials in AT-STs escorting the AT-ATs to the generator; Rebels in snowspeeders), phase 2 its hangars and tunnels (the objectives fitted to its rooms), phase 3 the transports. One faction per instance, bots for the other side.
5. **IG-88's compound, built.** **(Recommended)** Not in the TE snapshot: placed at its spot on Lok from Galaxies' walls, gates and factory buildings, a courtyard with four doors and a main gate, as the guides describe.
6. **The Star Destroyer, boarded in our space game.** **(Recommended)** The group launches into its instance in their own ships, flies to the Blackguard (a Battlefront II Star Destroyer in a space map of ours), lands in its hangar as our space battles already allow, and goes aboard through a door to Galaxies' own Star Destroyer interior, where the seven fights are. To check first: that the interior's `.pob` exports.
7. **Rewards.** **(Recommended)**
   - Experience and credits a fifth of the guides', as the [Legacy](LEGACY.md)'s and the [Themeparks](THEMEPARKS.md)'.
   - Each heroic's **token** (No Trade): Axkva Min, Mos Espa, Exar Kun, Droid Factory, Black Sun, Echo Base. Sivarra sells the **Heroism set** for tokens of every heroic (our four jewelry slots: neck, wrist, two rings; bonuses at 2, 3 and 4 pieces), the four portraits (house decor), and Jabba's Sail Barge deed (a mount, for 5 of each).
   - Boss drops as the guides list, mapped to ours: weapons, armor and schematics are equipment; paintings and statues house decor; familiars companions; nothing cosmetic-only.
   - The Corvette's nine badges and the Corvette's AV-21 landspeeder schematic; the Death Watch Bunker's Mandalorian armor and jetpack; the Acklay's, the Overlord's and Echo Base's badges.
8. **Lockouts.** **The user's choice: none.** A heroic or a Corvette mission may be run as often as a group likes. Time limits stay: an hour for the Corvette, Axkva Min and the Star Destroyer; two for the Tusken King and Exar Kun; none for IG-88 and Echo Base. (Recommended was one run a day.)
9. **Group size.** **(Recommended)** Up to 8 in an instance (the guides' groups), at least 1: a player alone may go in and fail. Levels as the guides': enemies 75-81 aboard the Corvette, 85-90 in the bunker, 90 in the heroics.

---

## Engine work

| | What | For |
|---|---|---|
| **E1** | **Instances.** `[instance]` in a hub file: its world (the planet's, a `dungeon1` copy, or a battlefield), its area and entrance, its spawns and encounters, time limit, max players. A group leader enters at the entrance (a terminal, a door, an NPC, a quest's travel item); everyone in the group within 30 m is asked to go; a new server is started, as a battle's, and they're handed to it. Leaving: an exit (an escape pod, a device, the door), the time running out, or everyone dead and released. No lockout (decision 8). *Built (2026-12-13), in `galaxy.ini` rather than a hub file (an instance belongs to no one planet): an `[instance]` (Id, Name, Bake, Hub, Minutes, MaxPlayers, Arrival, Exit = planet x z), its hub file `Instance = yes` (no battles or war terminal). A quest step's `Instance = <id>`, done, has the Galaxy start one (each trip its own server and copy) and send the player in; their group's members within 30 m get a trip offer in the group window (protocol 126: GroupSync's trip, GroupRequest's trip_accept/decline; 60 s to say yes). "N minutes left" every five minutes, then at 1 minute, 30 s and 10 s; out of time, everyone's sent to Exit. An `[exit]` panel (an escape pod) raises the quest event "escape" (its detail the instance's id) and sends its user out. Aboard, a player is saved at Exit, and a quest in the instance's steps (after the Instance step, before an escape step done) goes back to the Instance step at any other server's join: time up, logged off or the server gone, they board again. Empty for 30 s, an instance closes. Instances on worlds no planet has are baked by the rebuild script as voids (`swgtool bake-terrain --void`: flat at -1000 m, "void" in the .json; clients draw no ground there, a starfield and a far sun instead of a sky). Not yet: an entrance that's an NPC's or a terminal's own (it's a quest step's), everyone dead and released (they come back at the arrival).* | all six heroics, the Corvette |
| **E2** | **Encounters.** `[encounter]` blocks: a boss and its phases (at health marks), adds in waves (from named spots, on a timer or when the last are dead), a sealed room while it lasts (force walls), an invulnerability while adds live, an NPC that must survive (fail if it dies), a count of dead NPCs that fails it (Tusken citizens, Exar Kun's prisoners), and how it ends (a door opens, the next encounter wakes). | every boss |
| **E3** | **Hazards and boss abilities.** Ground markers (a circle that bursts after a delay: orbital strikes, Static Shock, red target circles), persistent fields (fire rings, gas), a debuff that spreads to players within a range (Green Fire, Immolation), a trap on a player (Banishment Crystal, attackable), damage reflected to attackers (Shared Pain), elemental wards (Unquenchable Wrath), cloaking with mines (Lelli Hi). Each a type in `npc_specials.ini`, with Galaxies' effects. | heroics |
| **E4** | **Interactive objects.** *Gates built (2026-12-13): a hub's `[gate]` is a doorway that's a wall from its outside to whoever it's shut to (never from inside: nobody is shut in), with a panel that opens it for ten minutes (`Reset`) for its user and their group by it: for a group with someone who's done its `Quest`, or for whoever holds its `Key` (given up); otherwise its alarm brings its `Guard`s, its `KeyHolder` carrying the key, which goes to whoever kills him. Clients are told which gates are shut to them (StructureSync), and the server's movement and theirs agree. Keypads, switches and containers built with D2 (2026-12-13): a gate's `Code` (a keypad screen; the number comes with the panel's use), a `[switch]` (a panel alone that turns a `[zone]` off for a while, taking a `Needs` item), a `[container]` (a panel alone giving each player its `Loot` table's roll or its `Item` once every `Refill` seconds). Still to build: consoles that unlock lifts or force walls, valves that flip each other.*  Terminals with a state per instance: a code shown (random each run) and a keypad that takes it; a console that unlocks a lift or opens a force wall; containers that spawn a guard when looted; a pump/valve puzzle (four terminals that flip); an R3 unit you give a module to; a choice of three numbers (highest/lowest). | the Corvette, the bunker, the Bio-Lab, the Star Destroyer |
| **E5** | **Tokens, a token vendor, jewelry sets.** Currency items per heroic; a vendor whose prices are tokens (+ credits); `Set =` on jewelry with bonuses at 2/3/4 pieces. | heroics |
| **E6** | **Escort and direct NPCs.** Send an NPC to a building (Tusken experts), friendly NPCs that fight beside the group (militia, elite medics), an NPC whose death fails the encounter. | the Tusken King |
| **E7** | **The bunker's forge rooms and the Mandalorian armor.** A room only a crafter of the matching trade may open with an Alum Mineral and a Bounty Hunter armor piece; a timed craft at a droid that ejects the group after. The armor and the jetpack are items. | the Death Watch Bunker |
| **E8** | **PvE on a battlefield.** A battle with one side players and the other the server's: objectives (destroy, capture, evacuate) counted toward a score that pays tokens, phases that move the fight. | Echo Base |

---

## The plan

### D1. The Death Watch Bunker (Endor)

Open world, in our world already.
- **Entry**: the first door needs Boba Fett's leave (any group member has talked to him in Jabba's throne room, [Legacy](LEGACY.md)); without it the terminal raises the alarm: Black Sun and Death Watch come, one carrying the passkey.
- **Sections A, B and the Mine**, each door with a security terminal: hitting it brings the key holder (Rageon Vart, Klin Nif, Fenri Dalso); the one who loots the passkey opens it for the group within 30 m; it resets after 10 minutes.
- **The Foreman's quest** (Japer Witter: Haldo, the cure from the medical droid, the dirty battery cleaned by the workshop droid, the four water pumps): an Alum Mineral, again every three days.
- **The mine's fumes** (heavy damage over time without an Augmented Rebreather, made at the rebreather room's filter dispenser and workbench from a gel packet and a looted rebreather).
- **The Overlord** in the mines: the jetpack's stabilizer, a badge. Commander D'Krn's blood sample (the Imperial quest).
- **Mandalorian armor**: crafted in the three forge rooms (Droid Engineer: helmet, bracers, jetpack; Armorsmith: chest, biceps, boots; Tailor: leggings, gloves, belt) from a Binary Liquid and a Protective Liquid Coating (rare Death Watch drops), an Alum Mineral and a looted Bounty Hunter piece. Our crafting professions map to the rooms: Armorsmith, Tailor, and the Droid Engineer's room to whoever makes droids ([Crafting](CRAFTING.md)). Its look: the Death Watch mobiles' armor, to check it can be worn.
- Enemies: Death Watch (gold, grey and red armor *(TE)*), Black Sun, droids, mine rats, all level 85-90.
- **Built (2026-12-13)**: the four doors (the hub's `[gate]`s), at the building's portals into the four locked parts its cell graph has (smallroom2, hall12, storageroom24, medroom38), their panels where SWGEmu's screenplay put the terminals; Boba Fett at Jabba's court and his quest (`dwb_boba_fett`: find the bunker); the airlock's alarm (two battle droids, one with an Airlock Passkey, ours: Galaxies' brought nothing and only Boba's leave got in); the lieutenants brought by their doors' panels with their bloodguards; 102 camps and 8 mine-rat lairs where SWGEmu's spawn map stands them (`dungeons/spawns/endor.ini`), levels 85-90; their loot (`endor_loot.ini`). Mara Jade (T4) moved to the airlock, before every door. The Foreman's quest (`dwb_foreman`, repeatable every 72 hours): Japer Witter in the mine sends you for Haldo's drill battery, to the workshop droid with it and to the four water pressure valves, for an alum mineral. The bunker's walls no longer poke up through the ramps over them (the exporter stops a wall under a floor over it), so every room past the storeroom is walked to. Then (D1, part 2):
  - **The fumes** (the hub's `[zone]` the Death Watch mine: boxes over the mine's cells, between heights -51 and -43): 8% of your health every 12 s, as bio damage, unless you wear an Augmented Rebreather or a Mandalorian helmet (`ImmuneWorn`). The **Rebreather quest** (`dwb_rebreather`, Labsoll Renuffi in the rebreather room, lab64): a looted rebreather and an alum gel packet (rare Death Watch and Black Sun drops) through the filter dispenser and the workbench, for the Augmented Rebreather (head slot). **The vents** (`dwb_vents`, ours: Galaxies had no such quest): escort a vent droid through the mine under bloodguard ambushes and the fumes clear for an hour, for everyone (`ClearsZone`).
  - **Haldo** is cured, as Galaxies let a player do: G12-4J the surgical droid gives you his cure, and Haldo hands over the battery (`Gives` on talk_to and deliver steps).
  - **Drartih Oure**, the Overlord, in smallroom35 (level 90 boss, a flamethrower): his blood for **Commander D'Krn** in Bestine (`dwb_dkrn_hideout`, then `dwb_dkrn_blood`: Imperial, for Imperial standing; his leave opens the airlock as Boba Fett's does) and the **Bane of the Overlord** badge (`col_dwb_overlord`). **Lutin Nightstalker** in Coronet sends Rebels for the kidnapped scientist in medroom37 (`dwb_lutin`).
  - **The forge rooms (E7)**: each room's door (a `[gate]` with `Trade`, a list of `Key`s kept, and `Needs`) opens for a level 85 crafter of its trade (Armorsmith, Droid Engineer, Tailor) holding one of the room's Bounty Hunter pieces and an Alum Mineral. Its Mandalorian Engineering Unit (a `[forge]`) takes the piece, an Alum Mineral, a Binary Liquid and an Emulsion Protection (rare drops from the Death Watch and their lieutenants, who also drop alum now and then) and makes the Mandalorian piece at Exceptional and the crafter's top Mk; ten seconds later the crafter and their group by it are seen out of the bunker. What the forges add over the blueprint (Exalted, Dathomir's prison) and the rare drop: a sure Exceptional at the top Mk, from a piece the bunker drops anyway.
  - Not yet: the R2-M2 bomb droid and the debris before Drartih Oure (nothing blocks the way to him yet), Galaxies' valve puzzle (valves that flip each other; the Foreman's valves open in turn), and the **jetpack** (Galaxies' Droid Engineer forge made one; we have no jetpack vehicle to give it to: it waits for one).

### D2. The Geonosian Bio-Lab (Yavin 4)

Open world, in our world already. Its seven coded doors (the guides' codes), the technician's errand for a short-circuited passkey, the gas switch, the electricity hall, the boulder and debris pile to blow up, the Unstable Reek, Nexu and the Acklay (level 93, its badge), its loot (Geonosian power cubes, schematics, relics). The Imprisoned Geonosian starts on Kashyyyk, which isn't ours: **proposal**, the magseal box's Bolotaur mount given by a quest of our own from Fen Corandel.
- **Built (2026-12-13)**, from SWGEmu's `geoLab.lua` (the lab's building-local spots through its place in our world, rotated):
  - **Eight keypad doors** (a `[gate]` with `Code`): the building's portals into the cells it locked, their keypads where it put them. A keypad's panel opens a keypad screen (Battlefront II's frame); the right number opens the door for ten minutes for the group by it, a wrong one is only refused, and the Keycard button tries a Geonosian Passkey (any door but the security office's, spent) or, at the security office, the head engineer's keycard. Clients learn which doors take a code in StructureSync (protocol 125).
  - **The codes**, from the lab's people (`dungeons/quests/geonosian_lab.ini`), each a quest with the next code in what they say, as Galaxies' conversations did: Ebotia Dived at the cave mouth (32281), the security technician (12872; kill the escaped guards and spiders), the engineer's assistant (51892; the reactor codes on a datapad, delivered to the head engineer for his keycard to the security office, 12753) and the construction worker (51892; the fire-breathing spider), the researcher in the cave room (86332; the kliknik, and a passkey), the two operating rooms' scientists (11380 and 52577; the kwi, the Force kliknik) and the dying Geonosian (78660; the Acklay). All repeatable once a day. Galaxies' heralds send people to the lab: Gardo Valdell at Yavin's Mining Outpost, Lt. Harmon Vintollo at Kaadara, Teraeza Furloti in Coronet.
  - **The traps** (a `[zone]` each, its `[switch]`es turning it off for ten minutes): the gas leak in the second hall (two gas valve terminals) and the grand cage room's fumes on its floor (the chemical storage, with a poison stabilizer from the cabinet in Genetics Lab Two), both kept out by a rebreather or a Mandalorian helmet; the electrified intersection (two power switches; electro damage).
  - **Six tech armoires** (`[container]`s: each player's share once every ten minutes): relics, power cubes, Geonosian weapons, a passkey now and then; the cabinet's poison stabilizer.
  - **Its foes** (`dungeons/spawns/yavin4.ini`), levels 80-93: crazed Geonosian guards, the biogenic security force, Imperial observers (they leave you be), alert droidekas at the doors, cavern spiders, enhanced kliknik and kwi, Force kliknik, the fire-breathing spider (89, a boss) and the Acklay (93, a boss, its badge: Acklay Slayer). Their creatures' lairs have no den (`Den = no`). Loot in `yavin4_loot.ini`: Geonosian relics and power cubes (junk worth selling), the Geonosian sonic blaster, carbine and drill, chitin armor, the passkey.
  - **The way in and the way to the Acklay:**
    - The lab's rock stands on a skirt of floor at Galaxies' ground (82.3 m), with a ramp up its west side to the cave mouth. Our stand-in terrain rose 10-25 m over both, burying the mouth, and nothing outside led in. A level `[trail]` at the skirt's height (in `yavin4_mining_outpost.ini`, laid by the bake) runs from the low ground to the south-east, round the rock's south end, to the ramp's foot. The heralds' quests end there.
    - The end cave's sill, on the way to the Acklay, is flat on top, 0.77 m over the floor, and its corridor side rose at 55.7 degrees: past the 55 we walk up (Galaxies' movement followed a floor at any slope). An export-time building patch (`tools/swg/building_patch.cpp`, which can now change a Galaxies cell's floor) lowers its top 0.25 m, to 45 degrees; the drawn sill stays.
  - Not yet: the electrified trash heap, the boulders and drums to blow up (Galaxies' destructible debris; nothing blocks the way here), the Unstable Reek and Nexu (not in SWGEmu's lab), and the Bolotaur proposal (we have no Bolotaur mount yet).

### D3. The Corellian Corvette

An instance of `dungeon1`'s ship, one of three looks by faction. All nine missions:
- **Before**: the giver (nine, by faction and mission, at their Galaxies spots), the document hunt (three possible spots each), the Travel Authorization, the faction's pilot (DS-297 at the Emperor's Retreat, Klaatu at Jabba's Palace, Lt. Lance at the hidden Rebel base).
- **Aboard**: the elevator (the spare droid's maintenance module, the R3 unit and the electricity, the security console), then Destroy (the operations disk, the bridge code, fuel highest, hyperdrive lowest, engines lowest), Assassinate (the port code, the target) or Rescue (the cell code, both prisoners), then an escape pod before the hour is up.
- Containers with a super battle droid inside each, the armory's code.
- **Built (2026-12-13), part 1: the ships and the way out.** `dungeon1` baked as a void and its three Corvettes exported (the rebuild script's `bake dungeon1` and `city dungeon1`: 58 doors and 4 lifts a ship), one instance a faction in `galaxy.ini` (`corvette_neutral`, `corvette_imperial`, `corvette_rebel`: an hour, 8 players), coming aboard at the ship's cell 1 (building -42.9 0 0.1, where Galaxies put a boarding group). Each ship's hub (`hubs/instances/corvette_<faction>.ini`) has its six escape pods (SWGEmu's Escape Pod Controls: two on the main deck, four on the lower one by the pod bays), out to the faction's drop point: Jabba's Palace on Tatooine (-5842 -6191), outside the Emperor's Retreat on Naboo (2445 -3913), the Rebel hideout on Corellia (-6460 5972). `galaxy_test` checks that every arrival and pod panel stands on a deck.
- **Built (2026-12-13), part 2: aboard.** Each ship's locks, consoles, containers and crew, from SWGEmu's corvetteSpawnMaps (the hubs, the crews in `hubs/dungeons/spawns/corvette_<faction>.ini` and the loot in `hubs/dungeons/corvette_loot.ini` are written by a script kept with the research notes, `make_corvette_hubs.py`). New in the engine (E4's): a `[console]`, a panel alone that says its Text, prints a door's code (Tells; the door's `Code = random`, five figures picked each run), sets a flag (Sets) that a door or another console names in Requires (a comma list, all of them; LockedText until then), takes its Needs once (MissingText without them: the operations disk), gives an Item once a player, wakes its Guard at its first use and raises a quest Event for everyone aboard; with a Choice (lowest or highest) it's a setting: its three values (Values, or Galaxies' random middle, 35 over and 10 under) in its name, keyed in on its keypad, a wrong one "running normally". A container's Guard comes out each time it's looted. Indoor camps' members stand only on their camp's floor (never past a wall nor a storey down). The ship: the seven locked rooms (the officer-deck elevator, disabled until the meeting room's Elevator Control; the meeting room, until the SECURITY CONSOLE past the electricity; the armory's back room, both officer quarters, the prisoners' and the bridge by the codes computers two, six, seven, eight and four print, four once rebooted with Operations Disk #4 from the tech chest upstairs), the electrified floor and the R3 unit that shorts it out given the spare droid's maintenance module, the fuel intake (highest of 30, 50, 80), the hyperdrive (lowest of 20, 40, 60) and the engine settings (lowest, once both are set: event `corvette_engines`), the journal and the faction computers' notes, six containers (the module, the disk, four of Galaxies' loot with the AV-21 power plant uncommon), the two prisoners, and 77 crew (CorSec, Rebel or Novatrooper by ship; SWGEmu's levels kept in their order on NGE's CL75-82, the crates' super battle droids 83, the Assassinate target a boss). `services_test` runs the consoles; `galaxy_test` checks every panel by a deck, every lock's way in, every flag set and code told, and runs a ship with a player aboard: its crew all on their own decks.

### H1. Axkva Min

Pre-quest **The Nightsister Headdress**: Rohak, the scroll of heraldry and its three waves, the four shards (the Patriots' torch, Dantooine's Dark Jedi statue, the bloodline skull in the cave, the Singing Mountain gong) and the fusing at Blueleaf Temple: the Key of Exile. The instance: the Nightsister Stronghold's interior (to check its rooms take five fights), down from the cave past an Elder and two Spellweavers. Nandina and Gorvo, Lelli Hi, Kimaru, Suin Chalo and her four elementals, Axkva Min and her Banishment Crystals.

### H2. The Tusken King

Pre-quest **Tusken Scholar** and **Tusken Relics** (the relic cave west of Fort Tusken). The instance: Mos Espa, our hub's town, on a server of its own. Phase 1 the buildings cleared in order with Kav Goldor alive; phase 2 citizens walking to the Hotel and experts sent to staff six buildings (each a help: militia, medics, Y-wing bombing runs, decoy droids, a buff, a heal), raids on the buildings, ten deaths fail it; phase 3 five Warlords, then the King and his Honor Guards.

### H3. Exar Kun

Pre-quest **Controlling Spirit** (Tyrena, Talus's silent outpost and Magnus Grenz, the Yavin dig site's medallion). The instance: down the dig site's brazier into the temple (to check its 17 cells hold seven chambers, or add Galaxies cave rooms below). The Open Hand of Hate, the Minder of Weak Wills, the Caretaker of Lost Souls with the Executioner and the prisoners, the Clenched Fist of Hate, the Four Horsemen, the Wordbearer, the Massassi Blade and Exar Kun. Walter Emanus's journal pages, a collection.

### H4. IG-88

Pre-quest **Nym's Slicer** (Kaibe, Tupit and Galody on Endor, the Security Mainframe). The compound built ([decision 5](#decisions)), the retinal scanner, the Tao-Ni guards. Four phases in the courtyard: explosive battle droids from four doors, a droideka at each door, the two giant flamethrower droids and their mouse droids, IG-88 with droidekas that keep him invulnerable.

### H5. The Lost Star Destroyer

Pre-quest (the escape pod on Yavin 4, the flight recorder's wire puzzle, the Black Sun stronghold on Endor). Boarding in our space game ([decision 6](#decisions)). Aboard: Krix Swiftshadow and the grenadiers, the dark trooper waves and the Squad Leader, the second waves, Flight Officer Oakata (optional), Watch Captain Prat and the IT-O droids, the Black Sun Boarders, Commander Kenkirk, Grand Admiral Sait. The Four Sages of Dwartii (a collection).

### H6. The Battle of Echo Base

On Battlefront II's Hoth ([decision 4](#decisions)), Imperial or Rebel. The three phases, the objectives scored for tokens (all of them: Champion of Echo Base), the Wampa cave.

---

## Phases

| | What | Needs |
|---|---|---|
| **P1** | The Death Watch Bunker and the Bio-Lab: E4 (terminals, codes, containers), the bunker's quests, Mandalorian armor (E7) | nothing new for instancing; a start without the big engine work |
| **P2** | E1 instances, E2 encounters, E3 hazards: the Corvette (D3) as the first instance | P1's E4 |
| **P3** | Axkva Min, Exar Kun, IG-88 (with E5 tokens and the vendor) | P2 |
| **P4** | The Tusken King (E6) | P3 |
| **P5** | The Lost Star Destroyer (space boarding into an instance) | P3 |
| **P6** | Echo Base (E8) | P3 |

Checks for each: unit tests for the engine parts (instances, encounters, objects); `quest_test` for each chain; `swbfo_hub_audit --quests` for every step's spot; a run of each instance with bots standing in for a group where they can (the [balance simulator](../server/) for boss fights); a look in game.

---

## Sources

Research inventories, compiled from the guides and kept outside the repo: `E:\swbfo_work\dungeons\corvette.md`, `dwb_geonosian.md`, `heroics.md`.

- [swgr.org (SWG Restoration)](https://swgr.org/wiki/): the Corellian Corvette instance, the Death Watch Bunker, heroics, Axkva Min, Exar Kun, the Tusken King army, the Lost Star Destroyer and its pre-quest, Echo Base, Nym's Slicer, the Nightsister Headdress, Controlling Spirit, Tusken Scholar and Relics, heroic jewelry, lockouts, difficulty modes.
- [swglegends.com (SWG Legends)](https://swglegends.com/wiki/): the Death Watch Bunker, the Foreman and Rebreather quests, Mandalorian armor, the jetpack, the Overlord, the Geonosian Caves and walkthrough, the Imprisoned Geonosian, the Acklay, Axkva Min, the Tusken Army, Exar Kun, IG-88, the Lost Star Destroyer, the Battle of Echo Base, Heroic Ready, Aurilia, Sivarra Mecheaux.
