# Ships: Loadouts, Chassis & the Shipwright

**Status: being built (2026-12-07): S1 to S4 done; S5's turret parts and first tuning (500 points to win, 50 a capital ship system) done; see [Phases](#phases).** This is the ships overhaul. Space battles stop handing out Battlefront II's hangar ships. Each player keeps up to **5 ship loadouts**, the way they keep 5 ground loadouts. A ship is a **chassis** bought from a faction quartermaster, which gives the frame and the base stats, fitted with **parts** the **Shipwright** crafts, which give the weapons and the stats above base. Bots fly flat, unfitted ships, so players keep the edge in a fight that is already hard. Builds on [Design](DESIGN.md), [Professions](PROFESSIONS.md), [Perks](PERKS.md#shipwright), [Crafting](CRAFTING.md) and the space battles of Stage 11 ([Roadmap](ROADMAP.md)).

Anything marked **proposal** is a number or rule of ours, a starting value to be tuned in play and with `swbfo_balance`.

---

## Decisions

The user's choices (2026-12-07):

1. **Five ship loadouts per character**, like the ground loadouts. **Bots fly flat ships**: the stock Battlefront class, no parts, no shields.
2. **Faction quartermasters sell the chassis.** A chassis is the ship's frame (its model) and its base stats. Only its own faction's quartermaster sells it, but it flies for whichever side its pilot fights on (user decision 2026-12-08). Every manned starfighter wears its side's insignia hologram, the one soldiers wear on the ground, so friend and foe read at a glance whatever the ship looks like.
3. **Shipwright parts decide the weapons** and add stats above base. A chassis with no weapon part has no guns.
4. **Arrival: on foot, as before.** Players still spawn in their hangar on foot. Where Battlefront parked its ships there are now **summon pads**, ship-sized marked spots where a player summons one of their own ships, and where bots summon theirs.
5. **One loaner of each base ship stays in each hangar** (4 a side: fighter, interceptor, bomber, transport) for whoever has no ship for that side. Where a hangar had only those 4 spots, the loaners are pushed closer together (without clipping) to make room for pads.
6. **Chassis keep their Battlefront class's stats.** An A-wing stays fast and fragile, a Y-wing a tough bomber. Parts add on top.
7. **Galaxies' starships come as more chassis** ([Part 7](#part-7-galaxies-starships), S6; user decisions 2026-12-23). Galaxies' mounts include no ships. Jump to Lightspeed's player ships are in the Total Experience files, built from separate parts. They add a cheap starter tier, a neutral tier the Shipwright crafts, and faction ships above Battlefront's, with stats from a Battlefront class of the same role scaled by tier.
8. **The Getting Started line gives a basic fighter.** An early quest gives a starter fighter with basic weapon parts: from S6 step 1, any of the four Galaxies starters, whatever the player's side.
9. **Watch what removing the hangar bottleneck does** ([Monitoring](#monitoring-the-bottleneck)). Battlefront throttled flyers with a few hangar spawns on timers. Now every pilot can fly at once.

Already decided elsewhere, and kept:

- Shipwright builds starships when space flight has them ([Professions](PROFESSIONS.md)); speeders stay the Shipwright's.
- No cosmetic-only items besides bodysuits and decor: a chassis is equipment (its stats are its class's).
- Queued matches are Battlefront II's own maps; space battles are its six space maps.
- A profession adds at most 2 buttons. Shipwright stays a crafting profession with none.

---

## What exists today

| Area | Today | Where |
|---|---|---|
| Space battles | Six maps (spa1, 3, 6, 7, 8, 9), Space Assault. Pilots spawn on foot in their capital ship and walk to a hangar ship. | `game/battlefields/space_*.ini`, `conquest.cpp` |
| Hangar ships | `[vehicle_spawn]`s on the hangar post: 4 a side (one of each class) on GCW maps and up to 8 on CW ones. A ship that flies out is replaced after `SpawnTime` (5 s). | `server_vehicles.cpp` `update_vehicles` |
| Flyers | 16 Battlefront starfighters, 4 a faction. | `game/imported_assets/vehicles/*_fly_*` |
| Personal vehicles | Speeders and creature mounts are `Kind = vehicle` items, called beside their owner in the world (`Vehicle::owner`). Grade sets the hull (`vehicle_hull_factor`). | `call_vehicle`, `swg_catalog.ini` |
| Bots | Walk to the nearest free hangar ship (`choose_vehicle`); flyer AI dogfights and strafes systems (`ride`). | `bot.cpp` |
| Shipwright | Speeders only (bikes 1, landspeeders 25, BARC 50). Perks: Speeder Experimentation / Thrifty Mechanic, Speeder Mechanic / Notes, Focused Experimentation / Reinforced Hulls, Production Line / Heavy Industry, Masterwork Hulls / Test Pilot. | `professions.ini`, `schematics.ini` |
| Factions | Four war factions with quartermasters in Mos Eisley's starport. Players pick their side when they queue. | `items.h` `playable_factions`, `hubs/mos_eisley.ini` |

The roles, from the classes' own files:

| Faction | Fighter | Interceptor | Bomber | Transport |
|---|---|---|---|---|
| Empire | TIE Fighter `imp_fly_tiefighter_sc` | TIE Interceptor `imp_fly_tieinterceptor` | TIE Bomber `imp_fly_tiebomber_sc` | Shuttle `imp_fly_trooptrans` |
| Rebellion | X-wing `all_fly_xwing_sc` | A-wing `all_fly_awing` | Y-wing `all_fly_ywing_sc` | Gunship `all_fly_gunship_sc` |
| Republic | ARC-170 `rep_fly_arc170fighter_sc` | Jedi Starfighter `rep_fly_anakinstarfighter_sc` | V-wing `rep_fly_vwing` | Gunship `rep_fly_gunship_sc` |
| Separatists | Droid Starfighter `cis_fly_droidfighter_sc` | Tri-fighter `cis_fly_tridroidfighter` | Grievous's fighter `cis_fly_greviousfighter` | Droid Gunship `cis_fly_droidgunship` |

(The V-wing and Grievous's fighter carry the bomb-type ordnance and the 5000 hull on their sides, which makes them the bombers.)

---

## Part 1: Chassis

A chassis is an item, `Kind = ship_chassis`, with `Vehicle = <class>`, `Faction` and `Role`. Its base stats are its class's: hull, speeds, turn and pitch rates, boost and energy, gunner seats, and the stock weapons' looks and mounts.

**Least speed** (bug report 46). A starship (every chassis's class, and so every flyer of the space maps) flies slower than Battlefront II let it: half its class's MinSpeed, at most 15 m/s, Battlefront's slowest flyer's own (the snowspeeder's). Fighters, interceptors and bombers come down from 35 to 15 m/s, transports from 20 to 10 (`starship_min_speed`, set as the class loads, so in space battles, Orbital Assault and the open world alike). Acceleration stays as Battlefront's range gave it. The ground maps' snowspeeder and LAAT keep Battlefront's. Bots throttled back still slow only to about Battlefront's floor (a little over a third of top speed), at which their dives and runs into hangars were tuned. No ship has a floor above 15 m/s, and nothing that improves a ship raises it: an Engine lifts top speed, never the least (`derive_ship_class`), and the Hotshot pilot's speed lifts only top and boost.

**Sold by** each faction's quartermaster for Faction Points and Credits together. Faction ships are the main PvP grind, so they're dear (the owner, 2026-12-24): the fighter is 3,000 FP + 100,000 Cr at Friendly, the interceptor and bomber 3,000 FP + 200,000 Cr at Honored, the transport 3,000 FP + 200,000 Cr at Revered. The ships past the line (Part 7) are priced by the same rule: Galaxies' Civil War ships as strong as the line's at the line's price for their role, and every stronger ship (the upgraded ships and the Clone Wars veterans) at Exalted for 5,000 to 8,000 FP and 1.5 to 3.5 million credits (a fighter 1,500,000, an interceptor or bomber 2,500,000, a transport 3,500,000). The credits came down on 2026-12-28 (from 500,000, 1,000,000 and 2 to 5 million), when the quartermasters' finished gear and other wares moved from Faction Points to credits, so a ship is no longer a player's first big credit bill ([CRAFTING.md](CRAFTING.md), Finished gear). The quartermaster takes both or neither, and says which is short. A chassis is never sold back (`SellValue = 0`). The cheap way into space is a neutral starter: Wings' *A Ship of Your Own* gives one, and Vargan sells the Z-95 and TIE/In for 7,500 credits (Part 7).

| Faction | Fighter | Interceptor | Bomber | Transport |
|---|---|---|---|---|
| Rebellion | X-wing | A-wing | Y-wing | Rebel Gunship |
| Empire | TIE Fighter | TIE Interceptor | TIE Bomber | Imperial Transport |
| Republic | ARC-170 | Eta-2 Interceptor | V-wing | Republic Gunship |
| Separatists | Vulture Droid | Droid Tri-fighter | Belbullab-22 | Droid Gunship |

These are Battlefront II's own roles: its V-wing and Belbullab carry the bombs.

A chassis isn't graded: the parts carry the quality.

## Part 2: Parts

`Kind = ship_part`, crafted by the Shipwright at the Structure & Machinery Crafting Station. Each fits one **ship slot**; any part fits any chassis, so a pilot can move parts between ships.

| Slot | Does | Mk 0 (level 1) | Mk V (level 50) | Mk X (level 100) |
|---|---|---|---|---|
| **Weapon** | The pilot's guns. None: no guns. Its damage, fire rate and heat apply to the chassis's own cannon (look, sound and hardpoints stay the chassis's). | Stock damage | +50% damage | +100% damage |
| **Ordnance** | The second weapon: torpedoes, missiles or bombs, whichever the chassis carries. None: no ordnance. | Stock | +50% damage | +100% damage |
| **Engine** | Top speed and turning (never its least speed). | +4.5% speed, +6% turn and pitch | +6.75%, +9% | +9%, +12% |
| **Booster** | Boost speed and energy. | +7.5% boost, +15% energy regained | +11.25%, +22.5% | +15%, +30% |
| **Shield** | A shield over the hull: takes damage first, comes back after 4 s unhurt. Bots and loaners have none. | 15% of hull | 22.5% of hull, recharging 1.5 times as fast | 30%, twice as fast |
| **Armor** | Hull. | +5% | +57.5% | +110% |
| **Turret** | The gunner seats' guns: damage, fire rate and heat, on the transports' turrets and the TIE Bomber's tail gun. None: the chassis's own guns there. A ship without gunner seats gains nothing. | +5% damage | +57.5% damage | +110% damage |

All values are at Standard grade, and **proposals**.

**Marks.** A part is one item at every Mk, as a weapon or armor is (the Mk ladder in [Design](DESIGN.md)): a copy's Mk needs that **Pilot** level (Mk I at 10 ... Mk X at 100), checked when a ship loadout is saved and again when a battle takes its ships (a part above its pilot's level stays home). A Shipwright crafts a part at any Mk up to their own level's, a mark costing more materials and earning more experience, and a part that drops is the Mk of the level of what dropped it. Each mark adds a tenth of the part's power: its guns', ordnance's and turrets' damage, its hull, its shield's capacity and recharge (`mark_scale`, as a weapon's damage and worn gear's health). Engines and boosters gain a tenth of their gain over stock a mark instead (a ship twice as fast would fly off its maps). Fire rate, heat, reload and rounds are sidegrade stats, which no mark changes (`ship_part_mark_mods`).

**Variants** (Shipwright 50) let a part trade one stat for another: Heavy Laser Cannon (+15% damage, 15% slower fire, +15% heat), Rapid Laser Cannon (−15% damage, 15% faster fire, +20% heat), Heavy Ordnance Rack (+25% damage, 25% slower reload), and Extended Ordnance Magazine (+3 rounds) are level-learned. Nine additional variants across the remaining five slots are taught by Honored city quartermaster blueprints: Interceptor Thrusters (Coronet), Maneuvering Thrusters (Keren), Overdrive Afterburner (Lok Scrapyard), Capacitor Booster (Bestine), Heavy Deflector Array (Dantooine Mining), Quick-Cycle Shield (Theed), Reinforced Durasteel Hull (Dearic), Heavy Turret Battery (Narmle), and Rapid Point-Defense Turrets (Mos Eisley). They take marks too, their primary stat scaling as the plain part's.

The items are in `game/items/ships.ini` (one a part: `ship_weapon_cannon`, `ship_ordnance_launcher`, `ship_engine`, `ship_booster`, `ship_shield`, `ship_armor`, `ship_turret_guns`, and the variants), and their schematics are the "Ship Parts" families in `schematics.ini`. Until 2026-12-08 the parts came in four tiers, items of their own (`_mk1` to `_mk4`, made at Shipwright 1, 25, 50 and 75); the store moves those over to the part at Mk 0, II, V and VII (`sqlite_store.cpp`; bazaar listings by `move_ship_part_tier`).

**Grade** scales a part's bonus over stock, after its Mk: Flawed ×0.5, Standard ×1, Fine ×1.25, Exceptional ×1.5, Legendary ×1.75. Only the improvements scale; a variant's trade-off stays as it is. A Laser Cannon at Mk 0 is stock at any grade, so the basic loadout matches a bot's weapons. The new pilot's edge is the shield.

**Heat** works on a ship's guns as on a converted hand-held gun's ([Weapons](WEAPONS.md), Heat; `tune_ship_gun`, bug report 213). A Weapon or Turret part's heat divides the stock gun's shots from cold, whatever the part's fire rate: heat 1.15 fires 87% as many, 0.8 a quarter more. However far it's cooled, a gun fires at most 1.5x its stock shots from cold before it overheats (`max_heat_shots_gain`). The stock Laser Cannon leaves the guns as Battlefront II has them.

- **Heavy Laser Cannon** (heat 1.15): 87 to 88% of stock's shots from cold on every ship, and fewer a second over a minute. Its 15% harder hits make its damage over a minute about stock's (94 to 101%).
- **Rapid Laser Cannon** (heat 1.2): 83 to 84% of stock's shots from cold.

| Shots from cold / shots a second over a minute | Stock | Heavy (was) | Rapid (was) |
|---|---|---|---|
| X-wing | 31 / 4.10 | 27 / 3.48 (39 / 3.92) | 26 / 4.02 (26 / 4.02) |
| A-wing, TIE Interceptor, Anakin's | 65 / 6.68 | 57 / 5.68 (84 / 6.35) | 54 / 6.73 (54 / 6.73) |
| TIE fighter, ARC-170, droid fighter | 38 / 6.77 | 33 / 5.55 (42 / 6.30) | 32 / 6.48 (34 / 6.47) |
| Tri-Fighter | 53 / 7.18 | 46 / 6.32 (68 / 7.02) | 44 / 7.33 (44 / 7.15) |

The "was" numbers are from 0d1449d to 2026-12-22, when a part's heat scaled only the net heat (what a shot adds beyond what the gun cools between shots). A slower part then cooled more between shots, so the Heavy Laser Cannon overheated after more shots than stock, by a different amount on each ship. The Rapid Laser Cannon's heat 1.2 keeps it where the net-heat rule had it: only the TIE fighter's kind drop from 34 to 32. Before 0d1449d a part's heat cut the whole heat a shot, and 40% off an X-wing's cannons (51% off a TIE fighter's) would have left them no net heat, so they would never have overheated.

`ships_test` (`test_ship_heat`) fires every starship's guns for a minute with every Weapon and Turret part at every grade, and with two that halve the heat at a slower and a faster fire rate. It checks that every gun that overheats stock still does, within the cap, and that the Heavy Laser Cannon fires 85 to 90% of stock's shots from cold and no more a second. Stock, from cold: the X-wing's cannons 31 shots, the A-wing's, TIE Interceptor's and Anakin's 65, the TIE fighter's, ARC-170's and droid fighter's 38, the Tri-Fighter's and the Imperial transport's turret 53; the gunships' ball turrets and the Droid Gunship's beam overheat on every shot.

Gunner seats are the transports' (the Rebel and Republic gunships and the Droid Gunship have 3, the Imperial transport 2) and the TIE Bomber's tail gun. Unlike the pilot's guns, a seat without a Turret part keeps its stock guns, so a loaner's or a bot's gunners still fire. That's also why a basic Turret already improves on stock (S5).

## Part 3: Ship loadouts

`ShipLoadout { slot_index 0..4, name, chassis_id, part_ids{weapon, ordnance, engine, booster, shield, armor, turret} }`, kept with the character (its `ship_loadouts` extra, one line a ship). Parts and chassis in a ship loadout count as equipped, as gear in a ground loadout does: they can't be salvaged, banked, put in house storage, used as enhancements or handed in for orders, and one sold, traded, deleted or listed on the bazaar (after its confirm) leaves the ship loadout too. A ship loadout whose chassis is gone flies nothing; a missing part is just left out.

**Names** (admin report 279, `ship_loadout_names`): a ship loadout shows by its name alone, never its slot number, in the Ships tabs, the summon picker and the battle. One the player hasn't named shows its chassis's name without "Chassis" ("Vulture Droid", "X-wing"), following whatever chassis is fitted, or "Empty Ship" with none. Its name is kept blank, so a renamed chassis or a newly fitted one names it at once; a saved name still the old default "Ship N" (its own slot's) counts as blank. Two unnamed loadouts on one chassis are told apart by slot order: the later is "Vulture Droid 2" (the lowest free number from 2), as is one whose chassis name a player-chosen name already uses. Player-chosen names stay exactly as typed. The number keys 1-5 still summon by slot, the Ships tabs' order.

The hub resolves each queued player's ship loadouts (`ShipSpec`: chassis class, faction, the parts' modifiers) and hands them to the battle with the ground loadouts.

**Derived classes.** A summoned ship's stats differ from its chassis's class, so the battle makes a **derived vehicle class** for it: a copy of the chassis's class with the parts' modifiers applied (`derive_ship_class`, `core/ships.h`). It is appended to the battle's class list and the ship uses its index. Handling, weapons, prediction and the bots' AI all read classes, so all of them work unchanged. Clients learn the derived classes from a list in the snapshots, carrying the base class and the modifiers. The list is sent for a second after a change and every 2 s after that. Each client derives the same class. A derived class's index is freed when its ship is gone.

## Part 4: Hangars, pads and summoning

**Pads.** At a space battle's start, each side's hangar is planned (`plan_hangars`):

- The side's first Battlefront spawn of each of its flyer classes keeps a **loaner** (4 a side).
- Every other Battlefront flyer spawn of the side becomes a **pad**, where one fits.
- Pads are ship-shaped boxes facing the way the hangar's ships face. Each side gets one **large pad** that every ship in the battle fits, any side's (the gunship's size) and **small pads** that every ship but the transport fits. More pads are added on a 2 m grid nearest the hangar's middle, while a box fits clear of the walls, on level floor inside the hangar, 2 m from the loaners and the other pads. At most 8 pads a side (**proposal**).
- If that gives no large pad or fewer than 4 pads, the hangar is laid out afresh: the large pad first, nearest the middle; then each loaner as near where it stood as it fits; then the small pads. Of the Battlefront II maps, only Yavin's Rebel hangar needs this (two loaners move). The maps give each side 4 to 8 pads.

Server and clients run the same planner on the same map, so they agree. Clients draw each pad as a marked spot on the hangar floor, both sides' hangars' (anyone may summon on them).

A city battle's capital ships carry their space map's plan with them: the same pads and the same loaners, four a side in each of the four hangars (bug report 208, [City battles](CITY_BATTLES.md) Part 6).

**Summoning** (the Mount key, H, on a pad): a picker lists all the player's ship loadouts: any side's chassis flies for theirs. Every space battle knows all 16 chassis classes besides its map's own (`load_battlefield`), and each side's large pad takes the largest of them (the gunship), so every chassis has a pad on either side. The small pads stay sized for the side's own ships but its transport: another side's ship lands on them where it fits (a TIE on the Rebels'), else on the large pad (an ARC-170 on the Rebels'). Sizing the small pads for every side's ships too cost the tight hangars up to half their pads (Yavin's Rebels 4 to 2, Hoth's 6 to 3), so they weren't. Picking one puts that ship on the pad with the player in the cockpit. Rules:

- Only on foot, on any hangar's pad: your own side's, or the other side's once you've boarded its hangar (bug report 86; bots keep to their own side's). A pad on the ground (Orbital Assault) is still its post holder's. If the ship doesn't fit it, or another ship stands on it, the ship lands on the nearest free pad in the same hangar (or at the same ground post) that it fits, within 120 m, with you in its cockpit there. Only when no such pad exists is the summon refused ("needs a larger pad", "That pad is taken"). Before this, a player flying another side's chassis had to find the large pad themselves (live play, 2026-12-13).
- One summoned ship each: summoning again sends your last one away if it's empty.
- After your ship is destroyed, 10 s before the next (**proposal**; Battlefront's hangar spawn time was 5 s).
- In a battle, a ship left empty away from the pads for 40 s goes away, as Battlefront's ExpireTimeField did (`summoned_expire`).
- In the open world (bug report 178: summoning needs a landing pad, so a ship gone after 40 s meant a walk back to one), your ship left empty anywhere but a pad **stays where you left it for 30 minutes** (`world_ship_parked_expire` in `ships.h`); walk up to it and press Interact to get back in, which starts the 30 minutes again. It goes sooner when you summon another ship, put it away with the Mount key, log out or leave the planet. Getting out on a starport's pad still puts it away at once, since you can summon it again right there, and one left half over a pad, keeping others off it, goes after 40 s. A city battle bot's ship still goes after 40 s. Ground mounts and speeders have no timer; they stay until you put them away or log out.
- **Putting a ship away** (open world): the Mount key, or Call / Put Away on a mount in the inventory, puts away your own vehicle. A mount or speeder you have out goes first. If only your ship is out, a confirm screen asks first: "PUT YOUR SHIP AWAY? You'll need a landing pad to call it again." Put Away puts it away; Cancel keeps it. Mounts and speeders are put away without asking, since they can be called anywhere.
- Over a planet, a ship left empty in the air settles: it slows, falls and lands where it is instead of flying on at its minimum speed ([City Battles](CITY_BATTLES.md) Part 3). In space an empty ship drifts on as before.
- Only its owner pilots it; allies may take a transport's gunner seats.
- It fights for its pilot's side: its side's insignia stands over it while it's manned (`TeamTags.show_upright`, blue for yours, red for theirs), as over a soldier's head on the ground.
- Landing in a hangar and getting out works as before (marines, sabotage on foot).

**Bots** on their way to fly go to the nearest free pad their ship fits and summon a flat ship: the stock class of a role picked by weight (**proposal**: fighter 40%, interceptor 25%, bomber 25%, transport 10%). Loaners are left for players while any player of the side stands near them.

## Part 5: The Shipwright

Shipwright keeps speeders and gains ship parts. Schematics in `schematics.ini`: one per part, made at any Mk up to the crafter's level's (plus the variants, from 50), from metal, minerals, gas and salvage. Experimentation and grade work as for speeders.

Perks are renamed and widened, never removed (**proposal**):

| Level | A | B |
|---|---|---|
| 1 | **Vehicle Experimentation** (was Speeder Experimentation): +0.15 grade odds | **Thrifty Mechanic**: 20% fewer materials |
| 25 | **Vehicle Mechanic** (was Speeder Mechanic): speeders and ship parts +0.15 grade odds, 25% fewer materials | **Shipwright's Notes**: 25% more experience |
| 45 | **Focused Experimentation** | **Reinforced Hulls**: speeders and Armor parts you build give 10% more hull. It stays with the item when sold. |
| 65 | **Production Line** | **Heavy Industry** |
| 85 | **Masterwork Hulls**: Exceptional twice as likely | **Test Pilot**: speeders and ship parts a grade better |

## Part 6: Getting Started

A new quest early in the line, **Wings**, given by the starport's flight instructor (Vargan, who teaches Pilot): choose a starter fighter and get a basic Laser Cannon and Ordnance Launcher with it. Until S6 step 1 the choice is one of the four factions' fighters (TIE Fighter, X-wing, ARC-170, Droid Starfighter). From S6 step 1 it is one of the four Galaxies starters (Z-95, TIE/In, Hutt light fighter, Black Sun light fighter), whatever the player's side ([Part 7](#part-7-galaxies-starships)); Battlefront's fighters then come only from the quartermasters. Steps: put them in a ship loadout and save it, then queue for a space battle. The existing Pilot quest keeps its space step.

The quest isn't required. A player who skips it flies loaners until they buy a chassis.

---

## Part 7: Galaxies' starships

User decisions 2026-12-23. Jump to Lightspeed's player ships become chassis: a cheap starter tier, a neutral tier the Shipwright crafts, and faction ships beside and above Battlefront's. Every flyable Galaxies ship comes in except Battlefront's nine duplicates (X-wing, Y-wing, A-wing, TIE Fighter, TIE Bomber, TIE Interceptor, ARC-170, Jedi Starfighter, Grievous's ship: Battlefront's own stay) and the 150 m Corellian Corvette, which is a capital ship. Galaxies' same-model variants with nothing of their own (the Light Duty TIE, the mercenary A-wing, the basic and prototype Z-95, TIE and Hutt light, the decorated YT-1300) are left out too.

### The tier ladder

A Galaxies chassis's stats are those of a Battlefront class of the same role (its **base class**), with hull, top speed and gun damage multiplied by its tier's factor. Handling, boost, energy and the gunner seats stay the base class's.

| Tier | Factor | Ships |
|---|---|---|
| Starter | 0.75 | Z-95, TIE/In, Hutt light fighter, Black Sun light fighter |
| Neutral medium | 0.85 | Hutt medium fighter, Black Sun medium fighter |
| Neutral heavy, freighters | 0.95 | Hutt heavy fighter, Black Sun heavy fighter; YT-1300, Decimator, Firespray, YKL-37R, SoroSuub yacht, Y-8 mining ship, Hutt turret ship |
| Faction | 1.0 | Battlefront's 16; B-wing, TIE Aggressor, TIE Oppressor, TIE Advanced |
| Upgraded | 1.1 | Advanced X-wing, Advanced Z-95, Y-wing Longprobe; TIE Advanced (modified), TIE Fighter (modified), Imperial Guard TIE Interceptor; the Clone Wars veterans |

The factor is the ship's class file's `TierFactor` (default 1), applied when the class loads, so the parts multiply on top of it as on any chassis. 1.1 stays inside the Mk x1-x2 band PvP is held to.

### The ships

Roles and base classes are **proposals**, picked by how each ship flew in Galaxies.

| Ship | Galaxies template | Role | Base class | Where it comes from |
|---|---|---|---|---|
| Z-95 Headhunter | `player_z95` | fighter | X-wing | Vargan, credits; Shipwright (level 5) |
| TIE/In | `player_tie_in` | fighter | TIE Fighter | Vargan, credits; Shipwright (level 5) |
| Hutt light fighter | `player_hutt_light` | fighter | Droid Starfighter | Shipwright (level 5) |
| Black Sun light fighter | `player_blacksun_light` | interceptor | Tri-fighter | Shipwright (level 5) |
| Hutt medium fighter | `player_hutt_medium` | fighter | ARC-170 | Shipwright (level 25) |
| Black Sun medium fighter | `player_blacksun_medium` | interceptor | A-wing | Shipwright (level 25) |
| Hutt heavy fighter | `player_hutt_heavy` | bomber | Y-wing | Shipwright, dropped blueprint |
| Black Sun heavy fighter | `player_blacksun_heavy` | bomber | TIE Bomber | Shipwright, dropped blueprint |
| B-wing | `player_bwing` | bomber | Y-wing | Rebellion QM, Honored, 3,000 FP + 200,000 Cr |
| TIE Aggressor | `player_tieaggressor` | fighter | TIE Fighter | Empire QM, Honored, 3,000 FP + 200,000 Cr |
| TIE Oppressor | `player_tieoppressor` | bomber | TIE Bomber | Empire QM, Honored, 3,000 FP + 200,000 Cr |
| TIE Advanced | `player_tieadvanced` | interceptor | TIE Interceptor | Empire QM, Revered, 3,000 FP + 500,000 Cr |
| Advanced X-wing | `player_advanced_xwing` | fighter | X-wing | Rebellion QM, Exalted, 5,000 FP + 1,500,000 Cr |
| Advanced Z-95 | `player_advanced_z95` | fighter | X-wing | Rebellion QM, Exalted, 5,000 FP + 1,500,000 Cr |
| Y-wing Longprobe | `player_ywing_longprobe` | bomber | Y-wing | Rebellion QM, Exalted, 6,000 FP + 2,500,000 Cr |
| TIE Fighter (modified) | `player_tiefighter_modified` | fighter | TIE Fighter | Empire QM, Exalted, 5,000 FP + 1,500,000 Cr |
| TIE Advanced (modified) | `player_tieadvanced_modified` | interceptor | TIE Interceptor | Empire QM, Exalted, 6,000 FP + 2,500,000 Cr |
| Imperial Guard TIE Interceptor | `player_tieinterceptor_imperial_guard` | interceptor | TIE Interceptor | Empire QM, Exalted, 6,000 FP + 2,500,000 Cr |
| YT-1300 | `player_yt1300` | transport | Rebel gunship | Shipwright; blueprint from Jabba's enforcers (0.02%) |
| Decimator | `player_decimator` | transport | Republic gunship | Shipwright; blueprint from the Death Watch Bunker's Black Sun (0.1%) |
| Firespray | `player_firespray` | transport | Imperial shuttle | Shipwright; blueprint from the Death Watch Bunker's Black Sun (0.1%) |
| YKL-37R | `player_ykl37r` | transport | Rebel gunship | Shipwright; blueprint from Jabba's thugs (0.02%) |
| SoroSuub space yacht | `player_sorosuub_space_yacht` | transport | Rebel gunship | Shipwright; blueprint from Jabba's enforcers (0.01%) |
| Y-8 mining ship | `player_y8_mining_ship` | transport | (left out) | Left out for now (user, 2026-12-24): its mining rig makes it about 126 m tall, as big as the Corvette left out as a capital ship. |
| Hutt turret ship | `player_hutt_turret_ship` | transport | Droid Gunship | Shipwright; blueprint from Jabba's thugs (0.02%) and enforcers (0.04%) |

**Clone Wars veterans.** Galaxies has no Clone Wars ships of its own, so each Clone Wars quartermaster gets an upgraded version of each of its four Battlefront chassis: the same model, factor 1.1, at Exalted like every ship stronger than the line's. Their ids are their own (`chassis_republic_veteran_arc170` and so on); until 2026-12-24 six of them shared their line ship's id and shadowed it. Each is a class file `game/vehicles/veteran_<ship>.ini` holding only `Base =` the Battlefront class, its label and `TierFactor = 1.1`.

| Veteran | Republic | Separatists | Rank | FP | Credits |
|---|---|---|---|---|---|
| fighter | Veteran ARC-170 | Veteran Vulture Droid | Exalted | 5,000 | 1,500,000 |
| interceptor | Veteran Eta-2 Interceptor | Veteran Droid Tri-fighter | Exalted | 6,000 | 2,500,000 |
| bomber | Veteran V-wing | Veteran Belbullab-22 | Exalted | 6,000 | 2,500,000 |
| transport | Veteran Republic Gunship | Veteran Droid Gunship | Exalted | 8,000 | 3,500,000 |

The Galactic Civil War's extra and upgraded ships, and the veterans, repeat roles the line already has. Bots and loaners still take the line's one chassis of each role (`stock_ship_class`).

**Prices** (**proposal**): Vargan sells the Z-95 and the TIE/In for 7,500 credits each, between a swoop and a landspeeder. Every faction chassis costs Faction Points and Credits, from Friendly up (Part 1): the line's fighter is 3,000 FP + 100,000 Cr, the dearest (the veteran gunships) 8,000 FP + 3,500,000 Cr. Crafted chassis sell on the bazaar at whatever the Shipwright asks. A chassis still isn't graded, crafted or not: the parts carry the quality.

**Vargan's shop.** Vargan's trainer screen has a **Starships** button (a `ship_dealer` vendor at his spot, `game/hubs/mos_eisley.ini`). It sells the chassis that have a Credits price alone (a faction chassis, with its Faction Points price too, is its quartermaster's), and nothing else sells them.

**Blueprints.** Light and medium chassis schematics come with Shipwright levels (5 and 25). The heavy fighters' and the freighters' blueprints only drop (`game/items/blueprint_drops.ini`), and their schematics need Shipwright 50. The Hutt heavy fighter's blueprint drops from Jabba's thugs (0.02% a kill) and enforcers (0.04%) on Tatooine. The Black Sun heavy fighter's drops from the Black Sun in the Death Watch Bunker (0.2%, a dungeon's rate). The Z-95 and TIE/In have two sources, Vargan and the Shipwright (user's choice, exempt in `sources_test`).

### Looks

- **Composite models.** A Galaxies ship is a body with pieces on its hardpoints. Each ship's chassis table (`datatables/space/ship_chassis_<ship>.iff`) names, for every component, the piece and hardpoint it shows (`z95_engine_s01:engine1`). The exporter (`swgtool export-ships`) writes the body and every piece the table names as separate meshes, with their hardpoints.
- **Parts change the look.** The Engine, Booster and Weapon parts pick the matching pieces: Mk 0 to IV shows the table's first-tier piece (the `_s01` engine), Mk V and above the second (`_s02`), as Galaxies did with its component levels.
- **Cockpits.** Each ship has its own cockpit model (`cockpit/<ship>.iff`). First person draws it around the camera. Third person is unchanged.
- **Wings.** A ship's wings swing shut as it lands and open as it takes off, at Galaxies' speed (3 s). This uses the same landed pose as Battlefront's takeoff clips (`Vehicles.landed_pose`). The X-wing's S-foils shut flat and open 14° each way. The B-wing's wing hangs 12 m under the cockpit in flight and turns 90° to lie flat landed. The guns and boosters on a wing swing with it. Landed, a ship sits on its lowest point with its wings shut (`LandedBottom`), not on its open wings' tips. The B-wing lying flat reaches 12 m to one side of its cockpit, so on a tight pad its wing can overhang the next one.
- **Bots** keep flying stock Battlefront ships only.

### Freighters

The freighters fly as transports, with gunner seats on their turret hardpoints like Battlefront's gunships, so friends can man the guns. There's no walk-in interior.

- **Hulls.** Four of them (the YT-1300, Decimator, YKL-37R and SoroSuub yacht, and the Y-8 left out) are buildings in Galaxies: their templates name a POB (rooms joined by portals) and no appearance. The exporter draws the POB's outside, its cell 0. Their cockpit is the POB's cockpit or bridge room, drawn round the pilot in first person as a fighter's cockpit is, with the eye in that room: the YT-1300's is 10 m out to starboard.
- **Turrets.** A freighter's turret is three meshes: a base on the hull's `turretyaw` hardpoint, which turns; a body on the base's `turretpitch` hardpoint, which tips; and two barrels on the body (the turret piece's own client data file, `clientdata/ship/component/*.cdf`). Each is exported as a node at its hinge, the body under the base and the barrels and muzzles under the body.
- **Gunner seats.** A freighter keeps its base class's seats and weapons. The class file rewrites only its seats: each of the base's turret seats (one with a `TurretNode`) takes one of the freighter's turrets in slot order. It turns full circle, tips up from a turret on top and down from one underneath, and fires from 1 m out from its turret. A seat's eye at or under the floor is normally replaced by the pilot's; a Galaxies class keeps its own, so the belly turret fires from under the hull. So each base has as many turret seats as the ship has turrets: the Decimator's base is the Republic gunship (two), not the Imperial shuttle (one). On the client, `galaxies_ships.gd` hands each gunner seat its shown turret for `Vehicles._aim_turrets` to turn, and that turret's muzzles for its bolts. The pilot fires from every turret's barrels. The Firespray's guns are fixed, so its shuttle base's tail-gun seat has no turret. The SoroSuub yacht has no guns at all.
- **Size.** Every freighter is oversized (wider than 21 m or longer than 24 m), so it's summoned outside a hangar's mouth, and on a starport it overhangs the largest free pad.

### Oversized ships

Galaxies' ships are bigger than Battlefront's, and the hangar planner sizes its large pads for Battlefront's ships only. A Galaxies ship wider than 21 m or longer than 24 m (`oversized_ship`) is never parked on a pad. In a space hangar, summoning one from a pad puts it just outside the hangar's mouth, flying, facing out, with its pilot in the cockpit (`hangar_mouth_spot`). On a starport it lands on the largest free pad, overhanging it. That means the Black Sun medium and heavy fighters and the Hutt heavy fighter. None of step 2's ships is oversized.

### How it's built

- **Export.** `swgtool export-ships` (a step of `tools/assets/rebuild_imported_assets.py`) writes each ship to `game/imported_assets/swg_ships/<ship>/`: a glTF of the body and every piece its chassis table and client data file (`clientdata/ship/*.cdf`, its wings and fixed attachments) name, each a node; its cockpit as `<ship>_cockpit.gltf`; a JSON sidecar of bounds, eye point, hardpoints, nodes and options. For each wing, the sidecar also holds its pivot, its axis, the degrees and seconds it takes to shut, and the nodes hung on it, plus the ship's box with its wings shut (`shut_bounds`). A wing's record (the client data file's `WING`) is its template, the degrees it opens, the seconds that takes and a sound. Its `PSOR` gives where it rests shut: the B-wing's wing rests turned 90°. Galaxies models are about 1.28x life size, so they're scaled by 0.78, which makes the Galaxies X-wing and Y-wing match Battlefront's.
- **Classes.** `tools/assets/galaxies_ship_classes.py --step N` writes `game/vehicles/swg_ship_<ship>.ini` from the sidecars: `Base =` its base class, `TierFactor`, its own model, bounds, eye point, engine glows and contrails, and `Drop = chunk damage` (the base's wreck pieces fit the base's model), and `LandedBottom` (its shut box's lowest point) where its wings hang lower open. A class file with `Base =` takes the base's file, with its own keys over the base's and its own sections in place of the base's of the same kind (`load_vehicle_class`).
- **Battles.** In the open world the server and the clients load the `swg_ship_*.ini` and `veteran_*.ini` files with the rest of `game/vehicles`. A space battle adds them after its 16 chassis classes (`load_galaxies_ships`). So any chassis can be summoned anywhere a Battlefront one can.
- **Freighters.** A ship with no appearance but a POB is drawn from the POB's outside, with its cockpit room as its cockpit. A turret piece (one on a `turretyaw` hardpoint) is exported with its client data's body and barrels as nodes at their hinges, and the sidecar's `turrets` give each one's slot, tipping node and position. `galaxies_ship_classes.py` writes a freighter's `[seat]`s from its base's, with its turrets' nodes, limits and eyes. export-ships recipe version 3.
- **Looks.** The client shows a ship's pieces from its derived class's modifiers (`ship_looks`: engine and booster tier, cannon kind and tier, ordnance), so no extra data goes over the network. `game/rendering/galaxies_ships.gd` hides and shows the nodes and moves the guns' firing points to the shown pieces' muzzles.

---

## Monitoring the bottleneck

Battlefront's hangars held 4 to 8 ships a side, each replaced 5 s after it flew out, and the bots' walk to them was slow. Removing that limit can change a space battle. What to watch:

| Risk | Signal | Where |
|---|---|---|
| Everyone flies; nobody boards or defends on foot | share of a side's soldiers aloft; boarding kills and system kills on foot vs from ships | match telemetry (`space` fields) |
| Bomber swarms wreck capital ships too fast | time to first critical system and to victory; bombers' share of summons | telemetry; `swbfo_balance` space runs |
| Pads jam (ships sitting on them) | time from reaching a pad to a launch; summons refused for "pad taken" | telemetry |
| Server load: 64 flyers, more bolts and missiles | tick time in space battles with full sides | `perf_probe`, server tick log |
| Bots crowd the sky so players can't find targets, or the reverse | bots aloft per side; player K/D in space | telemetry; balance sim |
| Shields make players untouchable to bots | player deaths per minute aloft, vs before | telemetry |

**Telemetry** (S4) watches each side of a space battle from when it goes live (`SpaceSideTelemetry`, `GameServer::space_telemetry`; the `match_space` table):

- **Aloft:** its pilots at a flyer's controls, sampled once a second: the peak, the average, the bots among them, and their share of the side's soldiers alive.
- **Summons** by role, **loaner launches** (a hangar's loaner flown out), **pads refused** (taken, or too small for the ship), and the **time on a pad** (from a summon until the ship is 15 m off its pad).
- **Enemy systems destroyed:** from ships (a starfighter's or a transport's seat), on foot, or other (a turret, a linked destruction), and the time to the first.
- **Players' deaths aloft** and their minutes aloft, for deaths a minute.

`swbfo_server --telemetry` prints these, per faction, in a space section. `swbfo_balance` records them too (`balance_space`) and its report ends with the same section. Its first campaign (2026-12-05, before S1) is the hangar-limited baseline for durations, scores and K/D; a `--space` run on the current build gives the numbers to compare.

**First findings** (2026-12-07; bots only, 8 a side, after S4). These are from 45 battles to 180 points and 17 to 250. Each run was cut short.

- **Battles end far sooner.** They average about 2.7 min to 180 points and 3.8 min to 250. Before S1 they took about 18 min, many timing out. Time grows about in step with the score limit. No battle timed out.
- **It's a dogfight.** About 12 to 17 ships per side are aloft, 40 to 58% of the soldiers alive. Kills in ships decide it: 4 enemy systems fell in 45 battles at 180 points and 4 in 17 at 250. None fell on the Galactic Civil War maps.
- **Summons:** bombers 34 to 40%, fighters about 32%, interceptors about 21%, transports about 10%. A summon waits about 1.5 s on a pad, and 5 to 7 summons are refused a battle. Loaners are almost never flown.
- **Sides:** the Empire won 16 of 22 at 180 points and 7 of 9 at 250, sweeping Hoth. The Separatists won 18 of 23 at 180 points, but only 4 of 8 at 250. Aim assist and bots' lock-on came in between the baseline and these runs, so these numbers can't be compared to the baseline directly.

So the first tuning is (S5) **ScoreLimit = 500** and **SystemPoints = 50**. SystemPoints makes each critical system and frigate worth 50 in place of Battlefront's 18, and a ship's engines share their 50. Ship kills stay at 2 and soldier kills at 1. A capital ship's systems keep a real share of the points to win. Both are set per battlefield (`game/battlefields/space_*.ini`).

**Levers** if it goes wrong: pads per side, the summon cooldown, a cap on a side's ships aloft (a summon waits for a slot), bomber weight for bots, shield strength.

---

## Phases

| Phase | What | Status |
|---|---|---|
| **S1** | Core: chassis and part kinds, `ShipLoadout` (a character extra), `ShipSpec` hand-off, derived classes and their snapshot list, shields, hangar planner (loaners plus ship-shaped pads), summoning, flat bot ships, a protocol bump. Tests. | done |
| **S2** | Content: 16 chassis items, faction quartermasters' stock, part items and Shipwright schematics, perk updates, the Wings quest. | done |
| **S3** | Client: a Ships tab in Gear & Loadouts (5 slots: chassis plus 6 parts, the ship's stats), pads drawn in hangars, the summon picker (the Mount key on a pad), a shield bar on the flight HUD; a summoned ship drawn as its base class. | done |
| **S4** | Monitoring: telemetry's space fields and report, the balance simulator's space fields and report. | done |
| **S5** | Tuning from S4's numbers; turret parts for the gunner seats. | turret parts done (Turret Guns; protocol 105). First tuning: 500 points to win, 50 a system or frigate ([findings](#monitoring-the-bottleneck)). The next release is playtested by hand. |
| **S6** | Galaxies' starships ([Part 7](#part-7-galaxies-starships)), in three releases: **1)** the composite-ship exporter, cockpits, tier scaling, the starters and the neutral fighters, the Wings change; **2)** the Empire's and Rebellion's extra and upgraded ships, the Clone Wars veterans; **3)** the freighters (gunner seats, oversized summons). | step 1 built (2026-12-23): exporter, 8 classes, the neutral chassis, Vargan's shop, Shipwright schematics, heavy blueprints, the Wings change. Step 2 built (2026-12-24): 10 Galaxies Civil War classes and chassis, 8 Clone Wars veterans, wings that shut landed. Step 3 built (2026-12-24): 6 freighters (the Y-8 left out for now), POB hulls and cockpit rooms, turrets for the gunner seats, blueprint drops |
