# Orbital Assault: Ground and Space in One Battle

**Status: being built (2026-12-28): O0 (War Terminals), O1 (measurements), O2 (core, Yavin 4 in both eras), O3 (client) and O4 (bots) done; O5 (Hoth, Endor and a campaign) under way: Hoth and Endor are in; O6 (Geonosis, and every map in both eras) built. See [Phases](#phases).** Orbital Assault is a battle mode of our own, fought on Battlefront II's three large ground maps (Endor, Hoth, Yavin 4) and on Geonosis, each in both eras: the Empire against the Rebellion, and the Republic against the Separatists. Each side's capital ship hangs in the sky above the battlefield. Soldiers fight for the command posts on the ground. Pilots launch from their capital ship's hangar, or from landing pads on the ground where they fit, to fight the starfighters, strafe the ground and knock out the enemy capital ship's systems. Builds on [Ships](SHIPS.md) (loadouts, chassis, summon pads), the space battles and modes of Stage 11 ([Roadmap](ROADMAP.md)), and the ground flyers bots already fly (Geonosis).

Anything marked **proposal** is a number or rule of ours: a starting value, to be tuned in play and with `swbfo_balance`.

---

## Decisions

The user's choices (2026-12-12 and 13):

1. **The mode is called Orbital Assault.** It sits beside Space Assault and Hero Assault.
2. **Capital ships float above the large ground maps,** and **landing pads like the hangars' summon pads go onto them,** so players summon their own ships on the ground.
3. **All battle terminals are War Terminals** (done 2026-12-12). The Ground Battle Terminals and the starports' Space Terminals are one kind: every [recruiter] queues for every mode, ground and space, so a mode that is both needs no terminal of its own. The starports' travel terminals were already separate and are unchanged.
4. **The midsize maps are left alone** (2026-12-13): no Orbital Assault, no pads, Conquest on them unchanged.
5. **Endor is in** (2026-12-13). Where its forest leaves no room for a pad, it has none; its pilots launch from the hangar.
6. **Losing a capital ship doesn't end the battle** (2026-12-13): it costs tickets and the hangar. Ending it outright would turn the mode into a race to zerg the other capital ship in space. The ground has to matter at least as much as the air ([Part 5](#part-5-scoring)).
7. **500 reinforcements a side** (2026-12-13), not Conquest's 250.
8. **Four maps, both eras** (2026-12-28: "add geonosis and make all four work for both sets of factions"). Geonosis is in, the one exception to decision 4. Endor, Hoth, Yavin 4 and Geonosis are each fought by the Empire and the Rebellion and by the Republic and the Separatists. Battlefront II fought Hoth and Endor only in the Galactic Civil War and Geonosis only in the Clone Wars, so a Republic or Separatist player queueing for Orbital Assault always got Yavin 4. Those eras are new battlefields of ours on the same map exports (Part 1).

Already decided elsewhere, and kept:

- Queued matches are Battlefront II's own maps; team sizes are its mission scripts' ([BF2 maps](ROADMAP.md)).
- Ships are the players' own (five ship loadouts, chassis and Shipwright parts) with one loaner of each base ship per hangar; bots fly flat ships ([Ships](SHIPS.md)).
- Lasers lead, no sticky reticle, bots lock; missile warnings work on the ground too.

---

## What exists today

| Area | Today | Where |
|---|---|---|
| War Terminals | Every hub `[recruiter]` is `Type = both` (the default): Conquest, Capture the Flag, Deathmatch; Space Assault, Orbital Assault, any ground mode. A mode decides ground or space (`net::Recruiter::queues_space`). | `hub.cpp`, `war_terminal_screen.gd` |
| Space battles | Six maps (spa1, 3, 6, 7, 8, 9), Space Assault: 500 points to win, 50 a capital ship system. Capital ships, their systems, turrets, hangars and shields are part of each space map's objects. | `game/battlefields/space_*.ini`, `conquest.cpp` |
| Hangars and pads | `plan_hangars` lays out loaners and ship-shaped summon pads in each side's hangar; the Mount key on a pad summons a ship from your loadouts. Landing in a hangar and fighting aboard on foot work. | `server_vehicles.cpp`, [Ships](SHIPS.md#part-4-hangars-pads-and-summoning) |
| Flyers on ground maps | Geonosis' gunships and starfighters and Hoth's snowspeeders; bots take them, cruise 40 m up, make strafing runs and avoid the ground (d178d68). | `bot.cpp` `ride` |
| Flight ceiling | `FlyHeight` (Battlefront's) bounds flyers' height; the space maps set it, the ground maps don't. | `conquest.cpp` |

---

## Part 1: Maps

Battlefront II's ground maps by their playable size (each map's minimap extent):

| Size | Map | Across | Eras | Space map of the same planet |
|---|---|---|---|---|
| Large | Endor | 852 m | GCW | none |
| Large | Hoth | 799 m | GCW | spa8 (GCW) |
| Large | Yavin 4 | 674 m | GCW, CW | spa1 (GCW) |
| Midsize, in (decision 8) | Geonosis | 448 m (its minimap; the soldiers' boundary is about 600 m) | CW | none |
| Out (midsize, left alone) | Kamino (553 m), Mygeeto (553 m), Kashyyyk (504 m), Utapau (455 m), Naboo (430 m) | | | |
| Out (small or indoor) | Felucia (374 m), Dagobah, Mos Eisley, Mustafar, Death Star, Coruscant, Tantive IV, Polis Massa, Jabba's Palace | | | |

- **The terrain reaches well past the play area** (Endor's, Hoth's and Yavin's terrain is 2 km a side), so there is ground under a capital ship parked past the edge of the fighting.
- **A capital ship comes from its era's space maps, not its planet's.** The GCW maps (spa1, 8, 9) hold the Empire's and the Rebellion's, and the CW maps (spa3, 6, 7) the Republic's and the Separatists'. Any ground map can host either era. Where the planet has a space map, that map's ships are used (Hoth: spa8's; Yavin 4: spa1's in the GCW), otherwise **proposal** spa1's for the GCW (Endor) and spa3's for the CW (Yavin 4).
- **First map: Yavin 4** (built in O2). It's large, open, fought in both eras, and has its own space map. Then Hoth and Endor (GCW, O5).
- **The other eras (O6, decision 8):** `hoth_cw.ini` and `endor_cw.ini` (the Republic and the Separatists) and `geonosis_gcw.ini` (the Empire and the Rebellion) are battlefields of ours on the same map exports as `hoth.ini`, `endor.ini` and `geonosis.ini`. They have the same posts, pads, modes, minimap, post names and team sizes. Battlefront has no mission for them, so which side takes which part is ours (**proposal**, `ASSUMPTION:` in each file). On Hoth the Separatists take the Empire's part and attack from the snowfield. On Endor the Republic takes the Rebellion's part and attacks out of the forest with the Ewoks. On Geonosis the Empire takes the Republic's part and attacks from the south, and the Geonosians fight for the Rebellion. Each is offered in every mode its map has, not only Orbital Assault, and the hub lists them with the others, so each side pair's queue gets all four maps.
- **Their vehicles** are the map's own spawns, each class swapped for the other era's class in its part by `VehicleSwap = <side> <class> <new side> <new class>` lines. The spawn keeps its place, post and timer. Where Battlefront's dual-era maps pair two classes on one spawn, the swap follows that pairing (Mos Eisley: AT-ST and AAT; Kashyyyk and Yavin 4: speeder bike, STAP and BARC speeder; Yavin 4 and Mygeeto: the two hover tanks). Otherwise the swap goes by role:

  | Battlefield | Attacker | Its vehicles | Capital ships | Pads |
  |---|---|---|---|---|
  | Hoth (CW) | Separatists | Separatists: spider walkers for the AT-ATs, AATs for the AT-STs. Republic: V-wings for the snowspeeders (a gunship doesn't fit Echo Base's hangar), BARC speeders for the tauntauns. The base's turrets as they are. | Providence (east), Acclamator (west), from Space Kashyyyk | 4, as Hoth's |
  | Endor (CW) | Republic | Republic: BARC speeders for the Rebellion's speeder bikes. Separatists: STAPs for the Empire's bikes, AATs for the AT-STs. | Acclamator (north-west), Providence (south-east), from Space Kashyyyk | 4, as Endor's |
  | Geonosis (CW) | Republic | Battlefront's own: hover tanks, AT-TE, gunships, the Jedi interceptor; STAPs, hailfire droids, spider walkers, vultures, a tri-fighter | Acclamator (south), Providence (north), from Space Kashyyyk | 4 |
  | Geonosis (GCW) | Empire | Empire: hover tanks, an AT-AT for the AT-TE, TIE bombers for the gunships, a TIE interceptor. Rebellion: speeder bikes for the STAPs, combat speeders for the hailfire droids and spider walkers (it has no walker), X-wings for the vultures, an A-wing for the tri-fighter. | Star Destroyer (south), Mon Calamari cruiser (north), from Space Yavin | 4, as Geonosis' |

## Part 2: The capital ships

- **Lifted out of their space maps.** A capital ship is its space map's objects, collision, turrets, systems (with their `ShieldPool`, shield and destroy links), hangar post, `[vehicle_spawn]`s and landing regions, inside a box around the ship. **They're cut out when the battlefield loads,** not exported again: the space map's export already holds all of it (its `.objects.json`, its `.collision` triangles with their destructible parts, its `_assault.ini`). The battlefield file names the space map, the team whose ship to take, and where to put it:

  ```ini
  CapitalShip = <team> <space battlefield> <x> <y> <z> <yaw>
  ```

  The ship's box is found from its hull models (below). The server and the clients run the same cut on the same files, so they agree on where everything is. The space map's frigates and the other side's ship are left behind.
- **Measured (O1, 2026-12-13)** from the hull models (`imp_cap_stardestroyer1`–`4`, `all_cap_rebelcruiser` and `2`, `rep_cap_assultship` to `4`, `cis_fly_fedcruiser` to `4`). The same ship measures the same on every map it's on:

  | Ship | Side | On | Length | Width | Height | Hangar over its keel |
  |---|---|---|---|---|---|---|
  | Star Destroyer | Empire | spa1, 8, 9 | about 2.1 km | 1.2 km | 546 m | 153 m |
  | Mon Calamari cruiser | Rebellion | spa1, 8, 9 | about 2.9 km | 0.9 km | 420 m | 178 m |
  | Acclamator | Republic | spa3, 6, 7 | about 1.2 km | 0.6 km | 257 m | 85 m |
  | Providence | Separatists | spa3, 6, 7 | about 1.5 km | 0.2–0.4 km | 394 m | 95 m |

  (Boxes of the models as placed, so a ship lying at an angle on its map measures a little larger: these are the axis-aligned ones.)
- **None fits over a battlefield, and they can't be shrunk.** The large maps' battle areas are 674–852 m across, on 2 km of terrain, and the Galactic Civil War's ships are longer than the whole terrain. Scaling a ship down would shrink its hangar, corridors and doors, which players walk through and fight in. So each ship keeps its size.
- **Where they hang:** each side's ship lies **along its end of the battle area,** its hangar side facing in, just past the soldiers' boundary. Its hull reaches out over the terrain beyond, and past the terrain's edge where it must. Its keel is 350–450 m above the ground under its hangar (`modes_test` checks). Pilots fly about 0.5–1 km from their hangar to the fight.
- **Yavin 4 (O2):** each ship is turned so its long side runs across the valley (east-west) and its hangar opens toward the battle (`modes_test` flies a ray out of each hangar toward the ruins and checks that it meets nothing). The Empire's Star Destroyer, or the Separatists' Providence, lies north of the Landing Zone. The Rebellion's Mon Calamari cruiser, or the Republic's Acclamator, lies south of the temple. Their keels are 372–394 m up. The Providence's hangar runs through the ship, open on both sides.
- **Hoth (O5):** the Star Destroyer lies east over the snowfield, past the Forward Camp; the Mon Calamari cruiser west, behind Echo Base and its mountains. Both come from Space Hoth (spa8), where the ships lie at other angles than in Space Yavin, so each yaw was found by measuring which way its hangar opens. The soldiers' area is 985 m across here, so each hangar is about 1 km from the battle's middle.
- **Endor (O5):** Space Yavin's ships, since Endor has no space map of its own. The battle runs from the Empire's Shield Bunker in the south-east to the Rebels' Outpost in the north-west, so the ships lie across that line: the Star Destroyer south-east, the Mon Calamari cruiser north-west.
- **Hoth and Endor in the Clone Wars (O6):** the Galactic Civil War's places, with Space Kashyyyk's ships (as Yavin 4's Clone Wars battle has them). The Acclamator and the Providence ride lower, since their hangars sit 85–95 m over their keels against 153–178 m. On Endor the Acclamator lies 150 m farther out than the Mon Calamari cruiser: its box reaches farther toward the battle from its hangar.
- **Geonosis (O6):** the battle runs south to north up the canyon, so the ships lie across it: the Republic's Acclamator or the Empire's Star Destroyer south past the Spire Bunker, the Separatists' Providence or the Rebellion's Mon Calamari cruiser north past the CIS Rear Bunker. Each box stops 60–70 m short of the soldiers' boundary. Geonosis has no space map, so the Clone Wars ships come from Space Kashyyyk and the Galactic Civil War's from Space Yavin, as on Endor.
- **On all four maps** each ship's box stops short of the soldiers' ground, its keel is 360–420 m over the ground under its hangar, its whole box stays more than 200 m over the terrain under it, and from every hangar pad a fighter has a clear way out (`modes_test`, all eight battlefields).
- **To check in O3:** what a player sees past the terrain's edge from a hangar 400 m up, and whether the far ground needs more of Battlefront's horizon scenery.
- **The hangar is a spawn post** that can't be captured, as in a space battle. Players spawn there on foot, as in space, and take a loaner or summon a ship on its pads. Landing in the enemy hangar and fighting aboard works as in space.
- **Systems** are the space map's own, with their health and links. Each capital ship has **seven scored groups**, each worth Battlefront's 18 points: its engines (all of them together), life support, bridge, communications, sensors, and the two interior consoles (life support and engines). Its shield generator and autodefense score nothing but do what they do in space.

## Part 3: Ground landing pads

- **Placed by hand in the battlefield file,** since a planner can't judge terrain:

  ```ini
  Pad = <x> <z> <yaw> large|small
  ```

  A pad's footprint has to be level (within 1.5 m) and clear: no wall, tree, rock or vehicle spawn on it, nothing over it within 40 m, and no harmful region. `modes_test` checks this for every pad of every Orbital Assault battlefield. A pad's size comes from the battle's ships: a large one fits the largest, a small one every ship but the transports.
- **Where:** each side starts with a large and a small pad, at its home post and at a forward post, each only where a level, clear footprint fits. A map may have fewer, or none: Endor's forest may leave no room, and then its pilots launch only from the hangars (decision 5).
- **Yavin 4 (O2, moved in O3), the same in both eras:** the Landing Zone's broken ground fits only a small pad, so the attackers' large one stands out west of the Bazaar. The temple's large pad stands east of it, off the plaza where the speeders park, and the Reflecting Pool has a small one. The ruins and the viaduct between them have no room for any pad (searched every 2 m round CP1 and the viaduct). O3's screenshots found the first temple and Reflecting Pool spots among trees and parked speeders, which the check didn't count until then.
- **Hoth (O5):** the Empire's large pad stands behind the Forward Camp and its small one by the Bunker. The Rebellion's large pad is out on the snow north of Echo Base's door: the hangar has a roof, and the ground above it is the mountain. Its small pad is by the Outpost. No pad stands at the Shield Generator, a post nobody can capture, since its pad would be the Rebellion's for good.
- **Geonosis (O6), the same in both eras:** the Republic's (or Empire's) large pad stands north of the Spire Bunker and its small one west of the Techno Union Ship. The Separatists' (or Rebellion's) large pad stands east of the CIS Rear Bunker and its small one west of the CIS Bunker. Found with the search below, with the gunships' and fighters' spawns kept off them. The Hangar's apron is the defenders' anyway, and the Cliff Bunker in the middle has only broken ground.
- **Endor (O5):** the forest has room after all (decision 5), in clearings with no trunk, rock or parked bike on the footprint and no collision overhead (its branches have none). The Rebellion's large pad is in the clearing south of the Rebel Outpost, its small one off the East Trail. The Empire's large pad is north-east of the Shield Bunker, its small one by the Camp.
- **Searching for spots** (O5): every 2 m round each post out to 220 m, keeping the footprints that are level to 1.2 m, have nothing over them for 150 m and are clear of walls and vehicle spawns. A footprint must also be within 12 m of its post's height, which keeps out the mountain over Echo Base, and at least the pad's radius plus 8 m from the post, so the capture point stays clear.
- **A pad at a post belongs to whoever holds the post.** A neutral post's pad summons nothing. Taking a pad post in the middle lets your pilots summon at the front, so the ground fight decides where the air war starts.
- **Same rules as the hangars' pads:** the Mount key summons from your ship loadouts, a pad holds one ship at a time, and a large pad fits every ship. There are no loaners on the ground (**proposal**); they stay in the hangars.
- Ground vehicles (speeders, tanks, Battlefront's own spawns) stay as the map has them.

## Part 4: Flight

- **The flight ceiling** is 150 m over the higher capital ship's top, set when the battlefield loads (Yavin 4: about 1,100 m). Past it, a flyer is held down, as in space. On other ground maps there's no ceiling, as before.
- **The flight boundary** is wider than the soldiers' boundary, so the capital ships and the airspace round them are in bounds. `FlyBounds = x0 z0 x1 z1` gives pilots their own box, with the usual out-of-bounds timer. It must lie inside the terrain (Yavin 4: to 24 m inside its edge, ±1,000 m): at the terrain's edge a flyer is stopped dead, and the stop wrecks it (`modes_test` checks the box). Pilots in Orbital Assault ignore the map's death regions: Yavin 4's is a 175 m wall against soldiers climbing out of the valley, and it shot down fighters crossing it. The ships' boxes are always in bounds, for soldiers too. `modes_test` checks a pilot stays in bounds all the way from each hangar to the ruins. The client's "Return to the battlefield!" warning uses the same test as the server (`SwbfoClient::in_battlefield`): a pilot is checked against `FlyBounds`, everyone else against the map. Before this, it judged pilots by the soldiers' boundary, so it showed all the way between the ground and the ships (live play, 2026-12-13).
- **Speed:** starfighters keep their class's stats. Geonosis already flies them over a ground map. If a 670–850 m battlefield turns out too small for space speeds, the first thing to try is a top speed below some height over the ground, not a change to the ships.
- **The capital ships draw from far off** (O3): the client draws each from its space map's objects inside the ship's box, moved as the server's cut moves them (`game/rendering/capital_ships.gd`), with its destructibles and doors renumbered so they show damage and open. The camera's far plane (16 km) already reaches them.
- **Haze:** a ground map's fog ends a few hundred meters out (Yavin's at 350 m), so under it a ship 0.5–2 km away would be flat fog colour. The ships' materials leave the scene's fog out and take a haze of their own instead, rising with the camera's distance from each ship to 60% (**proposal**) at four fog ends away, and none from inside a hangar.
- **Frame time** (O3, `perf_probe` on an RTX 4060 with the server hosted in the game): Yavin 4 in Orbital Assault 32–34 fps, in Conquest 37–40. The ships cost about 3 ms of rendering. Most of the first measurement's gap (22–26 fps) was the session script reading the client's vehicle list eight times a frame; it now reads it once (`ClientLists`), which helps every battle. The rest is the ships' extra turrets and loaners in the per-vehicle code that space battles already run.

## Part 5: Scoring

Conquest's rules, with the capital ships added (built in O2; `SystemTickets` and `ShipLossTickets` in a battlefield file change the 150 and the 50):

- Each side starts with **500 tickets** (reinforcements; decision 7), twice Conquest's 250 for the bigger battle. A death costs one, and holding more posts bleeds the other side, as in Conquest. The bleed keeps the map's Conquest rate (**proposal**), so a battle runs longer than Conquest on the same map; the first campaign measures how much longer (Part 8).
- **Space must not decide the battle alone** (decision 6). A whole capital ship costs its side **200 tickets, 40% of the start**, so the ground posts and their bleed still decide most battles.
- **Its systems share 150 of those tickets,** split by Battlefront's own points (O1): life support, the bridge, communications, sensors and the two consoles cost **21 each**, and its engines **24 together**: 8 each on a Star Destroyer (3), 4 on a Mon Calamari cruiser (6), 24 on an Acclamator (1), 12 on a Providence (2).
- **A capital ship with every critical system destroyed is lost:** its side loses the other 50 tickets, and its hangar post goes neutral, so the side can no longer spawn there. Every player is told. **It doesn't end the battle:** the side fights on from the ground, and its pilots summon on the ground pads it holds.
- Telemetry watches what share of each side's lost tickets came from systems (Part 8). These costs come down if the air war decides too many battles.
- A side wins when the other runs out of tickets, or by holding every ground post for `VictoryTime`. The hangar posts can't be captured, and they count neither for the bleed nor for holding every post, so that is a ground-only win.

## Part 6: Bots

Built in O4 (`Bot`, `core/src/bot.cpp`). `modes_test` (`test_orbital_assault`) checks the ways they take: from every hangar spawn point a walk to a summon pad, from every hangar pad a way out, and for every system inside a ship a spot to fire on it from, walked to from the deck.

- **The air share** (**proposal**): at each spawn, a quarter of a side's bots are pilots, but only while fewer than a quarter of its side are in the air (O5). A pilot who lives keeps flying, so with the roll alone a side whose pilots won the dogfights drained into the air: in O5's first campaign 13 to 20 of 32 flew, the posts were left to 9 or 10, and that side lost every battle (Part 8). A pilot spawns in its side's hangar while the ship has one, walks to a free summon pad on the deck and summons a ship. With the hangar gone, it spawns at a post whose ground pad its side holds and summons there; with neither, it fights on foot. A pilot who finds no pad free takes another ship, never a transport (only the one large pad fits those). The rest of the side never spawns in a hangar: soldiers there walked off its edge toward the posts below.
- **Stranded in the hangar** (O5): a pilot still on foot in its own hangar after 45 s (**proposal**; the walk to a pad takes 10-20 s) goes back to spawn at a post its side holds on the ground (`GameClient::redeploy`), at no ticket's cost. The server grants that only to a bot standing in its own capital ship. Waiting for good, it never died and so never spawned again, and its side drained into its hangar: that happened in the campaign when a simulator bug put the hangars in the wrong place, and every pad taken would do the same. `swbfo_balance --orbital-trace` counts them (`gave up on a pad`).
- **Boarders** (O5): a pilot boards the enemy's capital ship only while fewer than an eighth of its side (**proposal**; 4 of 32) stand on foot aboard it, checked when it spawns and again as it flies in; otherwise it strikes the ship's systems from outside or fights below. A boarder goes back to spawn at a post its side holds on the ground once nothing it can fire on is left aboard (after 10 s) or after 120 s aboard (both **proposals**). Unlike a stranded pilot, it goes as a death: its ticket is spent and it waits out the respawn, as a player boarder would have to die to leave. Boarders used to stay aboard for good, so in campaign 2 the losing side drained into the enemy's ship instead of the air: on Hoth 10 to 11 of the Empire's 32 stood in the Rebel ship, 15 or 16 were left for the posts, and it lost every battle. `swbfo_balance --orbital-trace` counts them (`boarders sent back`).
- **Out of the hangar:** a pilot lifts off its pad and leaves by a way its whole hull clears (`hangar_launch`: rays at its middle, wingtips, top and bottom, out past the ship's box), taking the clear direction nearest the battle. Aimed straight at the battle, fighters from the Mon Calamari cruiser's side pads flew into the lip of its mouth.
- **Missions** (**proposal**, shares of the pilots): 40% board, 30% strike the enemy ship's systems from outside, 30% fight the battle below, as ground flyers already do (Geonosis).
  - *Boarders* fly to a point 350 m out in front of the enemy hangar's mouth, line up, come in throttled back, set down on the deck and get out. On foot they go for the systems inside: the shield generator first, because the outside systems' shields fall with it; then the consoles; the turret mainframe last. Each system's firing spot is worked out once per battle (`boarding_spots`): the nearest floor beside it from which a shot meets it, and that a walk from the deck reaches. The nearest floor alone isn't enough: for two of the four shield generators it is down in the generator's pit, under the walkway, with no way down. The defenders know who is shooting their inside systems, and turn on them.
  - *Strikers* go for the nearest outside system no shield covers, torpedoes first, or for an enemy flyer that comes nearer. Behind a standing shield there's nothing to strike: the pools hold 200,000–500,000 and refill while the generator stands. So until the boarders bring the generator down, strikers fight the battle below.
- **Edges:** pilots turn back 150 m (or 4 s of flight) before the flight boundary, or 20 m before the terrain's edge if that comes first. Getting out of a flyer follows space's rule aboard a capital ship (only set down in a hangar) and the ground's rule everywhere else.
- Bots fly flat ships, as everywhere else.
- **From the ground** (O5), a bot in a ground vehicle fires on a flyer only within 250 m, Battlefront's MaxRange for those cannons. Turrets are made for it and have no such limit. Their bolts reach 600 m, and in O5's first Endor battle bots on speeder bikes shot down 11 of the Rebellion's 33 lost pilots, some of them 500 m up.

**Measured** (O4: Yavin 4, Galactic Civil War, 8 bots a side, seed 7; `swbfo_balance run --modes orbital --orbital-trace`, sampled each second). Before O4, nobody flew, nobody spawned in a hangar and no system fell.

| | Empire | Rebellion |
|---|---|---|
| Flying, on average | 4.0 | 9.1 |
| On foot aboard its own ship / the enemy's | 2.6 / 0.8 | 2.0 / 1.3 |
| Ships summoned (all in the hangar) | 88 | 106 |
| Kills from flyers (of them, other flyers) | 49 (43) | 76 (75) |
| Pilots lost | 77 | 61 |
| Boardings (out of a flyer, on foot in the enemy ship) | 12 | 39 |
| Deaths no one is blamed for (the hangars' automated turrets) | 3 | 12 |
| Its ship's systems that fell | turret mainframe 539 s, shield generator 543 s, life support and its console 559 s, sensors 567 s | none |

The Rebellion won on tickets at 585 s. The air war is almost all dogfighting: flyers rarely hit soldiers, and strikers wait on the boarders for the shields. O5's campaign looks at both, and at why the Empire keeps fewer of its pilots in the air.

## Part 7: Queue and terminal

- **A new `GameMode`, `orbital_assault`** (id `orbital`, value 6; 5 stays retired with XL, and the wire refuses it). A battlefield offers it with `Mode = orbital` (no layer: it plays on the Conquest posts) and its `CapitalShip` lines. Its tickets are `Tickets.orbital` (default 500).
- **It queues as a ground battle** (`queues_space` is false for it): the battle is fought on a ground map. The War Terminal gets a sixth mode button, *Orbital Assault*. "Any Mode" never picks it, so nobody lands in it by accident.
- It is one more queue (by era and side, like the others). Bots fill a battle's empty places as always, so a thin queue still starts.
- **Team size:** the map's Conquest `TeamSize` (**proposal**). Pilots come out of it; the mode doesn't add places.
- **The spawn screen's map** draws each hangar post inside its frame, at the edge toward where the ship really is (`spawn_screen.gd`). The ships float past the minimap's edges, so before this, the hangars were drawn outside the frame.
- **Loading:** the hub works out the bots' ways (the nav grid and the boarding spots, `prepare_bot_navigation`) in the background with the battle's world, not on its own loop when the battle starts. On the loop, Yavin 4's Clone Wars battle held the galaxy up 13 s, and the player sent there timed out (live play, 2026-12-13).

## Part 8: Telemetry

- `swbfo_server --telemetry` and `swbfo_balance` record, per side: ground kills against air kills, systems destroyed and when, capital ships lost, summons by pad (hangar or ground, and which post), time spent in the air, and how often a battle ends by tickets lost to systems versus on the ground.
- The first campaign compares Yavin 4 in Orbital Assault with Yavin 4 in Conquest: battle length, how the win splits between sides, and K/D for soldiers and pilots.

**O5's first campaign** (2026-12-13, the VPS; 6 Orbital Assault and 4 Conquest battles a map, `--orbital-trace --detail`; data on `E:\swbfo_balance\oa5`). Yavin 4's Orbital Assault battles were played again after a simulator fix: each thread kept one world per terrain, so Yavin 4's two eras swapped capital ships, and 5 of the 6 Clone Wars battles had no hangar where the pads were.

| Map | Orbital Assault | Length | Ends | Conquest | Length |
|---|---|---|---|---|---|
| Yavin 4 (GCW) | Rebellion 5-1 | 540 s | tickets 4, every post 2 | Rebellion 3-1 | 282 s |
| Yavin 4 (CW) | Republic 5-1 | 466 s | every post 4, tickets 2 | Republic 3-1 | 298 s |
| Hoth | Empire 6-0 | 1192 s | tickets 6 | Empire 4-0 | 396 s |
| Endor | Empire 6-0 | 633 s | every post 4, tickets 2 | Rebellion 3-1 | 398 s |

- **Yavin 4 and Hoth lean as their Conquest does,** more so in the longer battle. Endor turns over: its Conquest favours the Rebellion.
- **The losing side over-flew.** On Hoth the Rebellion averaged 20.2 in the air and 8.7 on the ground, on Endor the Rebellion 13.3 and 10.4, on Yavin 4 (CW) the Separatists 16.5 and 9.3, while the other side kept about 2 in the air. Its pilots won the dogfights, lived, and kept flying while a quarter of each spawn joined them. It wasn't the team order: the over-flying side was listed first on two maps and second on one. Hence the air share's cap (Part 6), which the next campaign measures.
- **Battles run 1.6 to 3 times Conquest's,** Hoth's longest (about 20 minutes).

---

## Phases

| Phase | Work | State |
|---|---|---|
| **O0** | War Terminals: every battle terminal queues for every mode; Ground Battle and Space Terminals merged; the mode, not the terminal, decides ground or space. Tests: `quest_test` (`test_war_terminal_queue`). | done (2026-12-12) |
| **O1** | Measure each era's capital ships in their space maps: sizes, hangars, systems (Part 2). Finding: none fits over a battlefield, so they hang along its ends; they're cut from the space maps at load, with no new export. | done (2026-12-13) |
| **O2** | Core: `GameMode::orbital_assault`, `CapitalShip =` (the load-time cut and its transform) and `Pad =` in battlefield files, pads owned by their post, the flight bounds and ceiling, scoring (Part 5), the War Terminal's mode button. Yavin 4 in both eras. Tests: `modes_test` (`test_orbital_assault`). Protocol 121. | done (2026-12-13) |
| **O3** | Client: capital ships drawn from far off (the space map's objects inside each ship's box, moved, hazed by distance), ground pads drawn (our side's blue, others dim), the summon key and ship insignia, the HUD's ship banner and systems' ticket costs; frame time checked on Yavin 4 (Part 4). `perf_probe` takes a mode and screenshots (`SWBFO_PROBE_SHOTS`). | done (2026-12-13) |
| **O4** | Bots: the air share, hangar launches, systems, landing and boarding, ground pads (Part 6). Also fixed: hangar spawns put on the ground below the ship, the bots' walking grid not reaching into the ships, pilots taken for soldiers by the server's bounds check. Tests: `modes_test` (`test_orbital_assault`). | done (2026-12-13) |
| **O6** | Geonosis, and every map in both eras (decision 8): `hoth_cw.ini`, `endor_cw.ini`, `geonosis_gcw.ini`; Geonosis' ships, pads and flight box in both eras; `VehicleSwap` lines for the other era's vehicles on a map's spawns. All three are listed in the hub, so each side pair's Orbital Assault queue has four maps, and each is offered in every mode its map has. Tests: `modes_test` (`test_orbital_assault` on all eight battlefields, the ships' clearance over the terrain, and every map offered to both side pairs) and `vehicle_test` (`test_vehicle_swaps`). The balance campaign for the new four is still to run. | built (2026-12-28) |
| **O5** | Hoth and Endor (pads where they fit); a `swbfo_balance` campaign and tuning. Part 1: Hoth's and Endor's ships and pads (Parts 2 and 3), ground vehicles' reach on flyers (Part 6), and pads another side holds drawn mid-grey, since a light grey vanished on Hoth's snow. Tests: `modes_test` (`test_orbital_assault`, all four battlefields). Campaign 1 (Part 8): one-sided, the losing side drained into the air; fixed by capping the air share, plus a stranded pilot's redeploy (Part 6; `match_test`'s `test_orbital_redeploy`) and the simulator's world cache. Campaign 2 (the cap): Hoth, Endor and Yavin 4 CW flipped to the other side, still one-sided, the losing side now drained into boarding the enemy's ship; fixed by a boarding share and boarders sent back (Part 6; `match_test`'s `test_orbital_redeploy`). Campaign 3 measures that. | under way |

## Open decisions

None now. The midsize maps, Endor and a lost capital ship were settled 2026-12-13 (decisions 4 to 6), and the four maps in both eras 2026-12-28 (decision 8). Which side takes which part on the new eras' battlefields, and their vehicle swaps, are **proposals** to look at in play.
