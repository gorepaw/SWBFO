# City Battles: Conquest in the Open World

**Status: being built (2026-12-13). C1 (PvP flags), C2 (the battle on the server), C3 (the client), C4 (bots), C5 (ships on the ground), C6 (ground vehicles at the posts), C7 (bot pilots), C8 (capital ships over the big cities: placed, solid, drawn, their hangars spawn points) and C9 (their systems, turrets and bot strikers) are in. See [Phases](#phases).** City battles are the design's "live conquest zones in the open world" ([Design](DESIGN.md#battles-and-hubs)). Every half hour, on each planet, one Galaxies town becomes a four-way battlefield. Its people and terminals leave, eight command posts appear in and around it, and the Rebellion, the Empire, the Republic and the Separatists fight over them until one side is left. Queued matches on Battlefront II's maps stay as they are ([BF2 maps](ROADMAP.md)).

Anything marked **proposal** is a number or rule of ours: a starting value, to be tuned in play and with `swbfo_balance`.

---

## Decisions

The user's choices (2026-12-13):

1. **A battle every half hour on each planet,** at :00 and :30, in one of its towns at random.
2. **The town's people and terminals disappear** for the battle and come back after.
3. **Eight command posts,** in and around the town.
4. **Four sides,** each against the other three: Rebellion, Empire, Republic, Separatists. **150 reinforcements each.**
5. **Everyone in the battle area fights.** A player in it, or walking into it, picks a side within 10 seconds. With no pick, they join the side they have the most reputation with (all alike: the one with the fewest players; bug report 29).
6. **The pick is a PvP flag.** Flagged players wear their side's hologram over their heads, as soldiers do in queued battles, and players flagged for different sides can hurt each other anywhere.
7. **A faction quartermaster flags you for its faction any time,** battle or not.
8. **Flags after a battle:** a flag the battle gave you ends 5 minutes after the battle (you're back to what you had). A quartermaster's flag stays until you unflag at a quartermaster, which takes effect after 5 minutes, so nobody unflags mid-fight.
9. **8 bots a side,** drafted from the queued battles' bot roster. Unlike queued battles, **no bot leaves when a player joins,** and there's no team size: players add to their side, so numbers can turn a battle.
10. **Last side standing wins, with no time limit.** A planet starts no new battle while one is still going.
11. **Nothing runs where no one is:** no battle on a planet without players, and no bots while no player is near.
12. **Landing pads are permanent, at and around every starport,** and ships work on the ground in full: summon, fly, land, strafe.

Then (2026-12-13, later):

13. **Ground vehicles at the posts:** Battlefront II's light and medium vehicles, each side its own: bikes, speeders and the AT-RT, then tanks and small walkers (the AT-ST, the hover tanks, the AAT, the hailfire). No AT-AT, AT-TE, spider walker or snail tank.
14. **Bots fly,** from their side's capital ship's hangar, and from the starport pads near the town.
15. **Capital ships over the big cities only,** one a side, in two steps: first the ships themselves (solid, a hangar to spawn in with summon pads, landing and boarding), then their systems and turrets, which cost their side reinforcements as in Orbital Assault. Orbital Assault's battlefields are too small for its ships; the open world has the room.

---

## Part 1: PvP flags

A character has a **side** (none, or one of the four) and a **kind** of flag:

| Kind | Given by | Ends |
|---|---|---|
| none | | |
| quartermaster | Talking to a faction quartermaster (Flag for the Empire) | Unflag at any faction quartermaster: 5 minutes later |
| battle | A city battle's pick (or its auto-pick) | 5 minutes after that battle ends; back to what you had before |

- **Who can hurt whom:** players flagged for different sides, anywhere in the open world. Same side, unflagged, or flagged against unflagged: never. The bounty rule (a hunter and their mark) stays as it was. Both go through one check (`GameServer::pvp_allowed`), so every weapon, blast, gadget, companion and perk follows it.
- **The hologram:** a flagged player's side insignia over their head (`EntityState::pvp_side`), blue if it's your side, red if not, as in queued battles. The world's holograms already carry all four insignia.
- **Saved** with the character (the `pvp_flag` extra): the side, the kind, a pending unflag's time, and for a battle flag, what to go back to.
- **Changing sides** at another faction's quartermaster is an unflag and a flag: the old flag stays for the 5 minutes, then the new one starts. **proposal**
- **Faction quartermasters:** only Mos Eisley has all four today. The other planets' starports getting them is a follow-up.
- **No death penalty between players:** a flagged player killed by another player loses no credits. **proposal**

## Part 2: The battle

### Schedule

- On the wall clock (UTC), at every :00 and :30, each planet with at least one player on it and no battle going starts one. **proposal:** a battle starts with a 60 s warning to the planet ("Battle for Theed in 60 s"). Its posts appear and its people leave when it goes live.
- **The town:** any of the planet's hub towns at random, not the last one again where the planet has more than one.
- **The next one on the map** (bug report 24): the next slot's town is picked as the slot before passes (not the one being fought for), and every client on the planet is told it and how long until the slot (a snapshot field sent every 5 s). While no battle is on, the map rings its area faintly and names it with its start time on the player's clock ("Next battle: Coronet, 14:30"), and lists it with the battle terminals. A battle still going at the slot holds it, as before.
- **Abandoned:** with no player in the battle area for 10 minutes, the fighting dies down: the battle ends with no winner. Without this, a battle nobody visits would never end, and no other could start on its planet. **proposal**

### The area

- A circle around the town's center, **1.5 times its radius, at least 200 m** **proposal**. Inside it, everyone fights.
- **Hidden:** the hub's people in the area (crowd, set pieces, quest people, vendors, trainers) and its terminals (war, mission, travel, bank, bazaar...). The server refuses their services; clients hide the terminal props and their holograms.
- **Kept:** buildings, player structures, wildlife.

### Posts

- **Eight, the same every battle** (bug report 41, the user: random ones would make tuning a town's fights impossible). Every town's file holds them (`BattlePost` lines, below), and its four staging points (`BattleStaging`), so each is tuned in data. They were laid out by the planner, as a battle turned 0 placed them: four inside the town (at 40% of its radius) and four on its outskirts (at its radius), the two rings turned 45 degrees apart. **proposal**
- A town with no lines (a new one) is planned the same way, at turn 0, every battle: the same layout still, until its lines are added. `swbfo_hub_audit --battle-posts` prints them for it, and counts it as a problem.
- Each is moved to the nearest open ground: walkable terrain, not on a roof or in a building, not in water, reachable on the town's streets.
- The posts are walked between both ways: one inner post that walks to and from the most others is the hub, and a post with no way to it and back from it is placed again nearby, or left out. (One way only, a post on a ledge reached every post below it and none reached it, and was taken for the hub.) A town still short of 8 (hills, walls, water) gets more spots, between the rings and inside and outside them, until it has 8 or there's nowhere left to try. Planning runs on a thread of its own, so the server never waits on it (Bela Vistal: about a minute). `swbfo_hub_audit --battle-posts` lays each town's out as the hub does, prints its posts and staging points, and checks them: each post walkable and walked to and from the others, each staging point inside the area and walked in from.
- A town file can place its own instead: `BattlePost = x z <name>` lines in its `[town]` (or `[hub]`) section. They stand on the ground players walk there (a floor's, if it's on one), the one nearest the town's middle is the hub, and the staging points are planned round them. Its `BattleStaging = x z` lines (one a side at least) are its staging points instead. The four points stay put; which side starts from which goes round: each battle hands them on a random number of quarter turns (`turn_city_staging`), so no side always has the same ground. Dathomir's Trade Outpost has both: it's built on a mountainside, its slab and buildings cover all its level ground, and the planner found open ground only below its south wall (5 posts, outside the town); the only ground walked in from is its road out west and the strip under its south-east wall.
- Named by where they stand: "Theed North", "Theed South-East Outskirts".
- All start **neutral.**
- **Capturing** is Battlefront's ([Conquest](ARCHITECTURE.md)): standing in a post takes it, faster with more (up to 3), first neutralizing it from its owner. With two or more sides in it, it's contested and nothing changes.

### Sides and reinforcements

- **150 reinforcements each.** Each death of a side's fighter in the area, player or bot, costs one.
- **Bleed:** each second, every side loses 1/30 of a reinforcement for each post it holds fewer than the side holding the most. **proposal**
- **Out:** a side with no reinforcements left is out. Its fighters can't respawn in the battle, and its players are sent to the area's edge, told so in the middle of the screen (KNOCKED OUT: why they were moved, and that they can't rejoin). Flagged for it still, they sit the rest of the battle out: walking back in, they're asked for no side and put on none (bug report 33: a Rebel back from the sky was put on the Empire's).
- **No rejoining** (bug report 43): the server keeps the side each player fought for, by character, for the whole battle. Back in the area (unflagged, on another flag, or after logging out and in), a player of a side that's out is on no side; one whose side still fights rejoins that side, never another.
- **Spectators** (bug report 43): a knocked-out player inside the area (or aboard a ship) watches as a spectator, told so in the middle of the screen (SPECTATING), and again on leaving. A spectator is unseen by every fighter (players and bots: they get no snapshot of them, so nothing targets them) and ignored by creatures; can't hurt anyone or anything (players, bots, NPCs, vehicles, ships) and can't be hurt by anything (shots and bolts pass through, blasts, mines, melee, falls); can't capture or hold a post, contest one, pick anything up, use abilities, ride, call a mount or vehicle, or summon a ship (a rider is set down on entering). Spectators still see each other and the fighters. A knocked-out player outside the area can't hurt a fighter either, nor be hurt by one. The panel shows "SPECTATING: <side> is out of the battle".
- **Its reach:** a fighter stays in the battle, at any height, out to 800 m past the area (`city_flight_margin`) or 500 m past the farthest capital ship's hull (`city_reach_past_ships`), whichever is farther (`GameServer::city_battle_reach`): a pilot shot down past the area came back at their cloning bay (bug report 29), and one up by the ships left the battle (33). Their bots play while a player is within it too. Joining still takes walking into the area, or being aboard a ship.
- **Won:** when one side is left.

### Fighters

- **Joining:** a player in the area with no flag gets the pick: four sides, 10 seconds, then the side they have the most reputation with, or with all alike the side with the fewest players (then the fewest fighters). A player flagged already joins their side without being asked.
- **Respawning:** dead in the area, a fighter picks a post their side holds, or their side's **staging point** (one per side, at the town's four compass points: outside a small town, between a big one's two rings of posts **proposal**; the same four every battle, from the town's file, the sides handed round them), so a side with no posts still respawns while it has reinforcements. A staging point is open ground inside the battle's area, with a route walking in from it to its nearest post or the hub. It is wanted at 1.35 times the town's radius but no more than 80 m past it (`city_staging_past_town`), and from there nearer in along its way, 10 m at a time, until it's within 150 m of a post (`city_staging_post_reach`), and never within 30 m of one (`city_staging_post_clear`: the Trade Outpost's, a mountain at its back, fell back to the first open ground, its square's post, and a side with no posts came back on it). A big town's inner posts stand at 40% of its radius, so Mos Eisley's points were 945 m from its middle and 350 to 570 m from the nearest post, and a side with no posts walked back from the desert; now they're 420 to 465 m out, 140 to 170 m from a post. A small town's barely move (a 200 m town's, 270 m out to 230 m). Then, none there walking in, it's pulled in a step at a time (1.15, 0.95, 0.75, 0.55, 0.35) until one walks in, with up to 8 spots 20 m apart tried a step. In the first live Bela Vistal battle the Separatists' point sat in a dell with no way out. Once their posts were lost they came back there, never died again, and were never counted. Points were also found past the area's edge (567 m out where the area ends at 555 m), and fighters there count for no side. Bela Vistal then reached all 16 points in the audit's four turns (before bug report 41 fixed each town's four).
- **No death penalty** in a battle: no credits lost. **proposal**
- **Leaving** the area: no longer a fighter, still flagged (Part 1).

### Rewards

- Every player who fought (in the area for at least 2 minutes of it) earns Faction Points with their side by where it placed (bug report 43): **1st 400, 2nd 300, 3rd 200, 4th 100** (`city_placement_points`, city_battle.h). Sides place in the order they went out: the winner 1st, the last out 2nd, the first out 4th. A battle that ends with no winner (abandoned) gives 100. The winning side also gets the battle standing; kills earn profession experience as a match's do.

### Bots

- **8 a side,** from each side's part of the queued battles' bot roster (somewhere in it at random), with its looks and loadouts, on a thread of their own like a battle's. They join the open world's server as players do, with the hub's bot ticket, but with no character: nothing of theirs is saved. Each starts at its side's respawn point, flagged for its side, and is never put on another side.
- **Only while a player is near:** they join once the battle is live and a player is within the area or 300 m of it, and leave 2 minutes after the last one goes. **proposal**
- They play as in a Conquest match: go for the nearest post their side doesn't hold for sure (now and then another, so a side spreads out), and shoot anyone flagged for another side. They spend reinforcements as players do. With its side out, a bot stands where it is until it leaves.

### What clients see

- The snapshot's `city_battle`: the town, the area, the phase, each post (place, name, owner, charge, contested) and each side's reinforcements. Sent to every player on the planet, so the map and a notice can show it from anywhere.
- The player's status: their side and flag kind, the pick's countdown, a pending unflag's countdown.
- **The sides' colors** (the user's, 2026-12-13), everywhere a side is shown: the Rebellion **green**, the Republic **yellow**, the Separatists **purple**, the Empire **red**, but **blue** to players flagged for the Empire. The panel, the post squares, the post holograms, the minimap's and world map's posts, flagged players' holograms and the flag in the loadout box all take them from one place (`CityBattleHud.side_color(side, own_side)`). Queued battles keep Battlefront's blue for friends and red for enemies.
- **The pick:** four insignia buttons and the countdown.
- **The HUD:** the four sides' reinforcements, the posts (on the minimap and the world map), and in a post Battlefront's capture display (bug report 42; queued battles use the same one, `game/ui/capture_display.gd`): its `hud_flag_timer` command-post emblem at the right edge of the screen, 30 px above the middle, with a drop shadow. It fills from the bottom in the capturing side's color as a neutral post is taken; at another side's post, the owner's color drains from the top as it's neutralized (grey above). While another side stands in it too, the top flashes to that side's color twice a second. Hidden at your own side's post, while dead and once the battle's over (BF2's `CaptureDisplay`).
- **The planetary map (M):** wherever the player is, the battle's area ringed in red, its posts in their owners' colours (once the area is big enough on screen to tell them apart), and "Battle for <town>" over it ("(soon)" during the warning, "(over)" once it ends). It is also listed with the map's places.
- **Posts in the world:** Battlefront's command post (`com_bldg_controlzone`, from an exported map) with its hologram drawn exactly as in queued battles, by the same code (`game/rendering/post_hologram.gd`, its spec from the map's post): the owner's insignia (the capturer's while it's neutral) turning over an inverted cone of light, in the owner's color, white while contested; nothing over a neutral post. No ring on the ground.

## Part 3: Ships on the ground

Landing pads stand **permanently** at and around every starport ([Ships](SHIPS.md) Part 4 for the hangars' pads).

- **Ships:** the world's vehicle classes are its own (`game/vehicles`) and then the sixteen Battlefront ships the chassis items name (`world_ship_classes` in `ships.h`, from `game/imported_assets/vehicles`), in the same order on the server and every client. A summoned ship's parts make a derived class, as in a space battle (`ship_classes` in snapshots).
- **Pads:** the hub plans 4 by each starport when it starts (its travel terminals of one name; their middle), on rings 6 m apart from 40 to 260 m out: level ground (within 1 m over the pad and a 1 m margin, under 10 degrees), not water, not a floor, under no roof, clear of walls and structures, each clear of the others. The first is large (every ship fits), the rest small (every ship but the transports), each facing away from the starport. Where that finds no spot, a second pass goes out to 416 m on ground a little rougher (1.5 m, 15 degrees). All 29 starports get 4 pads, in under 50 ms each. They reach the client in the Welcome, and are drawn as marked spots, always shown.
- **Pads by hand:** `LandingPad = x z yaw large|small` (Galaxies x z and yaw, degrees) in a town's section places its starport's pads; a starport within that town's radius gets those instead of the plan. They stand on the ground there, or on a town's floor up to 12 m over the terrain. `swbfo_hub_audit --pads` prints each starport's pads as `LandingPad` lines, checks the hand-placed ones (open and level, rougher, or what's in the way), and where the plan puts one more than 150 m out, suggests lines packed by the pads' boxes rather than the plan's circles, on plazas too (no more than 3 m over the terrain, so no rooftop). `--pad-map` draws what keeps a pad off each spot 6 m apart round a starport. Six towns place theirs, from those suggestions: Tyrena (farthest 166 m planned, 96 m now), Doaba Guerfel (322 m to 141 m, three within 72 m), Nashal (244 m to 72 m), Restuss (190 m to 174 m, three within 69 m), Yavin 4's Labor Outpost (160 m to 138 m) and Dathomir's Science Outpost (its small pads 190-220 m to 81-141 m; no large one fits nearer than 294 m). The Rori Rebel Outpost and Endor's Smuggler Outpost keep the plan (nothing nearer suggested).
- **Summoning:** on a pad, on foot, the Mount key opens the ship picker (your ship loadouts) instead of calling your mount. The ship is yours alone, flies for no side, and anyone may summon on any pad. Your last ship, if empty, goes; the pad must be clear and big enough.
- **Flying:** over the whole planet, under a ceiling of 1500 m over the ground (`open_world_flight_ceiling`). Landing anywhere flat enough; getting out with the ship on any starport's pad puts it away, and left empty anywhere else it goes after 40 s. A ship left empty in the air (its pilot jumped out) doesn't fly on at its minimum speed: it slows, falls (at most 30 m/s), comes down the last 15 m at its landing speed and lands where it is, so it can be got back into (`settle_empty_flyer`, `vehicle.h`). Destroyed, your next ship waits as in a space battle.
- **Fighting:** ship guns hit only what PvP allows: creatures and NPCs, and players flagged against you. A player's ship or speeder is hurt by another player only where they may hurt its rider (or, empty, its owner). Strafing a city battle is the point.
- Bots don't summon ships in city battles at first. **proposal**
- **Bandits let ships go:** a bandit gives up whoever it's after once they are 150 m off (300 m when hitting back at a sniper), so a player flying over a camp doesn't drag its bandits across the desert. Bandits chasing a ship replanned their routes over the open desert every half second, and on Tatooine that stalled the whole planet (1-1.7 s server passes, the rubber-banding a pilot saw).

### Shuttleports

Every town holds city battles, so every town is on its planet's shuttle network. A town with no travel terminal of its own (no shuttleport, starport or camp flight within its radius) gets a **civic shuttleport** when the hub starts: its planet's style (`civic_shuttleport_tatooine` on Tatooine, Lok and Dathomir; `_naboo` on Naboo, Rori, Endor and Yavin 4; `_corellia` elsewhere), or the type a town's `ShuttleportType` names. It stands where its file says (`Shuttleport = x z [quarter]`, Galaxies x z, quarter turns), or else on the open ground nearest the town's middle within its radius (at least 150 m): clear of the keepouts, of walls, floors and other structures (sampled every 3 m), of the landing pads and of the town's crowds, people and terminals, on rings 6 m apart, four ways round.

It is the town's own structure: public, owned by no one, never saved (it is put up again every start) and never packed up. Its travel terminal, named `<Town> Shuttleport`, is one of the towns' services (sent in the Welcome), so tickets cost the planet's fare and no city fee. Eight towns get one: Wayfar and Mos Taike (Tatooine), the Imperial Prison (Dathomir), the Pirate Outpost (Lok) and Endor's four villages (the Gondula fishing and lakeside villages, the Panshee and southeast Panshee villages). The log says where each went (`<town>'s <type> put up at x y z`) or why one couldn't (`<town>: no shuttleport (...)`).

**Set down off the pad:** Galaxies' shuttleport models (all three styles share one collision) wall their landing pad round with a closed 3 m barrier, and the travel terminal stands in the middle of it, so a shuttle that set travellers down at the terminal shut them in (all eight towns did, Wayfar's first reported). A shuttleport type's `Arrival = x z` (structures.ini, its own space as its export's Bounds) is where a shuttle sets them down instead: `9.5 -1`, in the walkway just outside the pad's east barrier, about 10 m from the terminal (within its 21 m reach). It applies to every shuttleport structure, a town's or a player city's. `swbfo_hub_audit --shuttleports` puts each planet's town shuttleports up as the hub does and walks out from all twelve spots a shuttle sets people down at; `--town` draws a shut-in one's ground.

## Part 4: Ground vehicles at the posts

Battlefront II's own vehicles (`game/imported_assets/vehicles`), each side's (decision 13):

| Side | Light | Medium |
|---|---|---|
| Rebellion | speeder bike (`imp_hover_speederbike`, as on Endor) | combat speeder (`all_hover_combatspeeder`) |
| Empire | speeder bike (`imp_hover_speederbike`) | AT-ST (`imp_walk_atst`), hover tank (`imp_hover_fightertank`) |
| Republic | BARC speeder (`rep_hover_barcspeeder`), AT-RT (`rep_walk_oneman_atst`) | fighter tank (`rep_hover_fightertank`) |
| Separatists | STAP (`cis_hover_stap`) | AAT (`cis_hover_aat`), hailfire (`cis_tread_hailfire`) |

- **The world's vehicle classes** take them after its sixteen ships (`world_ground_classes`, `ships.h`), in the same order on the server and every client, so nothing already numbered moves.
- **A spawn beside every post** (**proposal**), planned with the posts: open, level ground for the vehicle 12 to 30 m from the post (clear of its capture ring), walked to from it. An inner post's spawn gives its holder a light vehicle; an outskirts post's, in a town of 250 m and more, a medium one (**proposal**), else a light one. Where a side has two of a kind, a spawn picks one at random each time.
- **Its holder's:** a post's spawn gives a vehicle to the side holding it, and none while it's neutral. Destroyed, or left empty away from its spawn for 40 s (Battlefront's `ExpireTimeField`), it comes again after 60 s (`SpawnTime`). An idle one at its spawn goes over to a post's new holder at once, as in a match.
- **Riding:** only fighters of its side get in (**proposal**: Battlefront's vehicles are their team's). Anyone flagged against its side may shoot it, as they may its rider; empty, it's its side's.
- **Bots drive them** as in a match: one near a free vehicle of its side takes it now and then and drives it at the posts it goes for. Out of a fight it goes for one within 40 m; in one (a town's always full of enemies) only one within 15 m (**proposal**). A free vehicle within 45 m of a player of its side is left to them.
- **When the battle ends** they all go, ridden or not; their riders are set down beside them.

## Part 5: Bot pilots

- **The air share** (**proposal**, Orbital Assault's): at each spawn a quarter of a side's bots are pilots, while fewer than a quarter of its fighters are in the air.
- **Where a pilot gets its ship:** its side's capital ship's hangar where the town has capital ships (Part 6), else the nearest starport pad within 600 m of the battle's area (**proposal**); with neither, it fights on foot. Bots fly flat ships, their side's stock (as in space): of the world's sixteen ships, its side's (`all_`, `imp_`, `rep_`, `cis_`), of a role rolled as in space, read off the class as `stock_ship_class` does (`world_stock_ship_class`). Only a bot summons a stock ship, and only in a live battle, on a pad within reach of it. A pilot who died asks to come back at its side's post nearest the pad (its staging point if that's nearer: the held post nearest it), runs there without sidestepping (a flag carrier's way: it shoots only those ahead), and summons on the pad. Its ship flies for its side and goes with the battle. The bots' walking grid reaches 660 m past the area for it.
- **What it flies for:** the battle below (strafing runs on the posts its side doesn't hold, as Geonosis' flyers do), and any flyer of another side that comes near. Over a capital ship town, boarding and systems too (Part 6, C9).
- **Edges:** pilots stay within the area plus 800 m (**proposal**), and turn back before the flight ceiling.

## Part 6: Capital ships over the big cities

- **The big cities** (decision 15): towns of 400 m and more (**proposal**): Theed, Mos Eisley, Keren, Kor Vella, Coronet, Tyrena, Doaba Guerfel, Deeja Peak, Dearic, Mos Espa, Mos Entha, Nym's Stronghold and Vreni Island.
- **Four ships, one a side:** the Empire's Star Destroyer and the Rebellion's Mon Calamari cruiser from Space Yavin (spa1), the Republic's Acclamator and the Separatists' Providence from Space Kashyyyk (spa3) (**proposal**), lifted out as Orbital Assault lifts them (`lift_capital_ship`: objects, collision, turrets, systems, hangar).
- **Where they hang:** a ring (the user's pick after bug report 33: placed one by one, each as near as it fit and at its own height, they looked haphazard). Each ship is a quarter turn from the next, from the first side's staging direction (each the quarter nearest its own side's), its hangar facing the town. Every hull's near edge is the same distance from the middle: the least that keeps each 100 m clear of the battle's area and of the others (**proposal**). All four share one keel height: 400 m over the town's middle, and 150 m over the highest ground under any of them. A city's four ships are 1.2 to 2.9 km long; a ship that would leave the terrain gets none. `plan_city_ships` (city_ships.h) turns each so its hull's middle lies beyond its hangar seen from the town, and walks each out along its direction until its hull's outline is the ring's distance from the middle, the ring widening 25 m at a time until no two hulls come within 100 m.
- **Solid while the battle runs:** their collision goes into the world for the battle and comes out after (`World::set_battle_collision`: a layer of its own, as player structures', that every query sees). Flying into one is flying into a wall. The snapshot's battle carries only where each hangs (`CityShipPlacement`: side, place, turn); the server and every client lift the same ships from it (`lift_city_ship`: Orbital Assault's `lift_capital_ship` into a stand-in battlefield, the space maps read once a process), so they collide alike. A wreck's pieces are left out: nothing aboard is destroyed until C9. When the battle ends, anyone on foot aboard is set down on the ground under them, and ships left empty in a hangar are put away.
- **The hangar** (C8) is a spawn point for its side, as in Orbital Assault: players and bots spawn there on foot, summon on its pads (players their own ships, bots their stock), and take off. Landing in another side's hangar and fighting aboard works as in space. Its pads are the space map's hangar's (`plan_hangars` there), moved with it, its side's only to summon from, though drawn for everyone (bug report 32: an enemy boarding the Star Destroyer saw no pads); they follow the starports' in the open world's pads. A player who's dead sees where they'll come back under the battle's panel and presses H to choose between their side's hangar and the nearest post (`request_spawn`'s post 254, `city_hangar_spawn`; the choice holds for the battle). A bot pilot who died comes back in its side's hangar when it has one; a pilot alive on the ground still walks to a starport's pad. Aboard a ship counts as in the battle's area (a fighter there keeps their side), and the bots' walking grid is made anew once the ships are in the world, out past their hulls.
- **Systems and turrets** (C9): the ships' systems and automated turrets, as in Orbital Assault. A side's systems share **45** of its 150 reinforcements, and a lost ship costs **15** more (**proposal**: Orbital Assault's 30% and 10%), and its hangar is lost: its side spawns on the ground only. Losing a ship doesn't end the battle.
  - **Step 1 (done):** each ship keeps what can be destroyed aboard (`CityShip::parts`, systems, shields and the links between them), numbered across the battle's ships one after another, and its wrecks' collision, there once a part is destroyed. `CityFleet` (city_ships.h) runs them by Orbital Assault's rules (`destructibles::`, shared with Conquest): the shield takes hits first (the weapon's ShieldScale of them), emptied its generator goes, a destroyed system costs its side its share of the 45 (by Battlefront's points), and the last of them loses the ship (15 more, its hangar's pads gone, `city_hangar_of` none). Only a fighter of another side harms a ship, while the battle's live. The snapshot carries each part's health and each shield's pool as shares of their full (`city_fleet_health`, `city_fleet_shields`: for a second after one changes and every 5 s); clients take what's destroyed out of their world and draw its wreck, smoke and explosion as a match's (`Bf2Map.update_destructibles`), and the H hangar choice goes with a lost ship. An admin's `/citybattle sink <side>` (1-4 or the start of its name) destroys a side's ship's shields and systems at once, for trying it.
  - **Step 2 (done):** the automated turrets aboard. Each ship keeps the space map's turrets on it (`CityShip::turrets`: 19 on the Mon Calamari cruiser, 19 on the Star Destroyer, 17 on the Acclamator, 27 on the Providence; only those within 10 m of its hull, `city_turret_on_hull`: bug report 36, the Star Destroyer's box took in a frigate's three guns floating off it), and the server stands each as a vehicle of its side while the ship does, gone with a lost ship. A destroyed one stays down for the rest of the battle (bug report 31: they came back after their map's SpawnTime, and the player didn't like it). Their 17 classes follow the ground vehicles in the world's (`world_turret_classes`, ships.h: on the server and every client alike). They fire as Orbital Assault's automated guns do (a hazard, not a wall: 380 m, a scatter, lighter and slower), while the battle's live, at the other sides' flyers and at their fighters aboard; a destroyed turret mainframe (or what a destroy link names) stands its guns down. Their bolts are drawn leaving the barrel (the model's nearest `hp_fire` point along the bolt's path, `Vehicles.fire_point`: every vehicle gun's, bug report 31), and are their side's (`city_gun_owner` + the side), so they hurt only another side's fighters and their vehicles; nobody mans them; only another side's fighters harm them, and they cost no reinforcements. A snapshot carries them only to those within 600 m of them (a ship's pilots and boarders; not the town's a kilometre under), some 15 aboard one ship.
  - **Step 3 (done):** bot pilots go for the other sides' ships' systems. Three in ten of a side's pilots are strikers (Orbital Assault's share); a striker (or a boarder with no ship left to board), or any pilot with no enemy within 600 m, takes as its mark the nearest system within 3 km on another side's ship (not lost) that the ship's shield no longer covers (`city_ship_mark`, bot.h): an outside one, since what's inside (the shield generator, consoles, the turret mainframe) is boarders'. It chases the nearest point of the system's bounds straight in, as it would a flyer hanging still, pulls up 80 m short of the hull and comes round again, and fires once its nose is on it and nothing but the system (or the hull right at it) is in the way. With every shield up, they fight the battle below.
  - **Boarders (done):** four in ten of a side's pilots over a big town are boarders (Orbital Assault's share, and its cap: while fewer than an eighth of the side are on foot aboard that ship). A boarder flies for the nearest other side's ship (not lost) with something inside left to destroy, to a point 350 m out in front of its hangar's mouth (the hangars face the town), then straight in, throttled back; over the deck well inside it gets out, as a player would (`Bot::city_board_flight`). On foot aboard it goes for the systems inside, the shield generator first and the turret mainframe last (`Bot::city_boarding`), to the nearest floor it can see the system from, and fires on it once nothing else is in the way and no enemy is in sight. With nothing left there, or after two minutes aboard, it goes back to the battle below (off the ship's edge). The ship's own guns in its hangar fire on it all the while. The bots' nav grid reaches out over the ships' decks. The fleet's battlefield (`CityFleet::field`) carries the ships (their team their side) and their hangars' landing regions for this.
- **Clients** draw the ships as Orbital Assault does (`capital_ships.gd`, its haze), from the snapshot's battle: the town's four ships, where each hangs.

---

## Phases

| Phase | What | Status |
|---|---|---|
| C1 | PvP flags: sides and kinds, the quartermaster's flag and unflag, `pvp_allowed`, the hologram over flagged players, saved with the character | done |
| C2 | The battle on the server: schedule, town, area, hidden people and services, posts, sides, picks, respawns, reinforcements, the end, rewards; `city_battle` in snapshots | done |
| C3 | The battle on the client: the pick, the HUD, posts in the world and on the maps, terminals hidden, the quartermasters' Flag and Unflag | done |
| C4 | Bots: 8 a side, only while players are near | done |
| C5 | Ships on the ground: starport pads, summoning, flight over a planet, landing | done |
| C6 | Ground vehicles at the posts: the world's ground classes, spawns planned with the posts, given to a post's holder, riding and damage rules, bots driving them (Part 4) | done |
| C7 | Bot pilots from the starport pads near the town (Part 5) | done |
| C8 | Capital ships over the big cities, step 1: lifted, placed, solid, drawn; the hangar a spawn point with summon pads; bot pilots launch from it (Part 6) | done |
| C9 | Capital ships, step 2: systems and turrets cost reinforcements; a lost ship loses its hangar (Part 6) | done |
