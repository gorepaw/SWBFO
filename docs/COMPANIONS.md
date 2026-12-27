# Companion progression: Mk, grade, enhancement slots, companion perks

**Status: decided by the owner (2026-12-22); being built in the order of Part 3. Taming removed (admin request 241, 2026-12-23: below), with capture-alive jobs and elite tames. Built: Phase 1 (records and stats), Phase 2 (Mk progression), Phase 3 (sources), Phase 4 (enhancements), Phase 5 (companion perks), Phase 6 (the species budget); of Phase 7, the wiki and Data Pond pages, capture-alive jobs, the Creature Carrier, elites tameable and dungeon familiars.** The owner's request: "our pets, both droids and biological tames/hatched, are very one dimensional. they just have a quality. they need Mks, Grades, some sort of enhancement slot equivalent, and some sort of leveling/progression."

**No taming (the owner, admin request 241, 2026-12-23: "no taming. get rid of taming. just eggs").** Creatures come only from hatching Bio-Engineered eggs, plus dungeon familiars. Gone: the Tame button (`ch_tame`, `AbilityEffect::tame`), the unused Tranquilizer Dart effect (`AbilityEffect::tranquilize`), `tame_chance` and `tameable_tier`, taming's experience, the tamed and elite grade and enhancement slot odds (`tamed_grade_odds`, `tamed_socket_odds`, `elite_tame_health`, `npc_is_elite`), and capture-alive jobs (`JobKind::capture`, `spawn_capture`; a saved one is dropped on load). Below, what was written about taming is history. What's left:

- **Every kind is still reachable.** A kind could be tamed only if a wild creature wore its look (`companion_for_look`), and the same creature can be sampled (Sample DNA works on any creature, living or dead, at any tier), so every creature template has an egg. No kind is lost. What's lost is the named elite tame ("Old Scar the Kreetle", a better grade): eggs roll their grade from the sample's quality.
- **The level gate** is fielding: a kind's `Level` (its tier's Creature Handler 1, 25, 50, 75 or 100) and its Mk's (`companion_mark_level`). Hatching has no gate beyond the licence.
- **Where eggs come from:** a Bio-Engineer samples a creature and engineers the egg at a Food & Chemical station; eggs are items, so they trade and go on the bazaar. A new handler gets one: Getting Started's Creature Handler quest gives Beastmaster Yarsa's Kreetle Egg (`ch_starter_egg`: a catalog egg, Companion = kreetle, UseLabel = Hatch; it hatches as an egg does, Standard, no enhancement slots).
- **Creature Handler's perks** in taming's place, pending the owner's OK ([PERKS.md](PERKS.md), Creature Handler): Imprinting (1A: Mks half again as fast), Hardy Stock (65A: 10% less damage taken), Beast Master (85A: what you hatch may come out a grade or an enhancement slot better). Beast Tamer and Steady Hand learned become Imprinting and Hardy Stock (`current_perk_id`).
- **Tamed companions already in datapads stay** ("tamed" stays a readable origin). The live check (2026-12-23) found none: the one datapad on the server holds four hatched creatures and a droid.

Every companion (hatched, assembled, or a familiar) gets three layers in place of its quality:

| Layer | What it is | Set when | Changes later |
|---|---|---|---|
| **Mk** | 0 to X: the companion's level. x1 to x2 health and damage, and a companion perk chosen at each Mk | starts at Mk 0 | earned by fighting with it out |
| **Grade** | Flawed to Exceptional, x0.92 to x1.16 | hatched or built | no |
| **Enhancement Slots** | 0 to 3, for companion enhancements (sidegrades) | the same | enhancements swap in and out |

Grade and enhancement slots copy gear's rules ([AUGMENTS.md](AUGMENTS.md), [CRAFTING.md](CRAFTING.md)). The Mk is gear's power tier (`mark_scale`), but a companion earns it as eleven big levels rather than being crafted at it. Each Mk from I to X offers three companion perks, of which the companion knows one, as a profession's perk tier offers two ([PERKS.md](PERKS.md)).

## Part 1: today

The numbers come from `core/src/specialist.cpp` (`companion_stats`, `engineer_egg`, `droid_quality`), `core/src/server_specialists.cpp` (taming, assembling) and `game/professions/specialists.ini` (133 templates: 127 creatures, 6 droid chassis; 8 droid modules).

### Quality barely shows

A companion's record holds a quality (0 to 1) and three trait multipliers that come from it (health, damage, speed).

| Origin | Quality | Health trait | Damage trait |
|---|---|---|---|
| Tamed | 0.35 to 0.65 (Beast Master +0.1) | x0.97 to x1.03 | x0.97 to x1.03 |
| Hatched | the samples' (0.2 + 0.004 x Bio-Engineer level + up to 0.35 luck), +0.001 a level | x0.92 to x1.2 (x1.4 spliced, with Hybrid Vigor) | x0.91 to x1.15 |
| Assembled | 0.7 x materials + 0.003 x Droid Engineer level (+5%, +10% perks) | x0.9 to x1.15 | x0.9 to x1.15 |

A tame's quality moves its stats by 3% at most. The datapad shows "Q52", which tells a player nothing they can act on.

### The owner's level is the only growth

- **Fielded strength** is template x traits x the handler's level: health x (1 + level / 200), damage x (1 + level / 400). A level-100 Creature Handler's companion has 1.5x the health and 1.25x the damage of a novice's.
- **The companion itself never changes** after you get it. A droid can be refitted (a perk); a creature can't change at all.
- **Gear grows more:** a Mk X player has twice a Mk 0 player's health and damage, so pets fall behind their owners at the top, in matches and PvP most. In the open world a companion fights at its owner's level (`level_damage_factor`), which hides some of it against NPCs.

### Species is the main stat

| Tier | Kinds | Health (average, range) | Damage a second | Tactical-sized |
|---|---|---|---|---|
| 1 | 32 | 212 (160-280) | 9.6 | 24 |
| 2 | 39 | 401 (310-520) | 18.6 | 27 |
| 3 | 31 | 509 (390-630) | 30.1 | 23 |
| 4 | 19 | 834 (720-900) | 36.6 | 11 |
| 5 | 6 | 1,310 | 41.2 | 0 |

A tier-5 creature has six times a tier-1's health and four times its damage. The kind you like the look of is the wrong kind once you can tame a stronger one.

### Other gaps

- **No specials:** wild creatures use their Galaxies specials ([NPC_ABILITIES.md](NPC_ABILITIES.md)); the same creature tamed uses none.
- **Droid modules are power, not choices:** Armor Plating is health x1.25, Reinforced Chassis x1.4, Servo Motors speed x1.2, with little given up. Every droid of a chassis ends up with the same best modules.
- **Trading:** eggs and droids are items, so they trade. A tamed creature can't leave its datapad (until Phase 7's Creature Carrier).
- **Behaviors planned and never built:** PROFESSIONS.md (Animal Taming) promised leveling would unlock behaviors (Flank, Sniff Stealth/Mines, Fetch Loot, Interception/Stagger). Nothing does.

## Part 2: the design

### 1. Mk: the companion's progression

- **What it scales:** max health, hit damage and a support droid's healing, by `mark_scale` (1 + 0.1 x Mk: x1 at Mk 0, x2 at Mk X), as on weapons. It replaces the handler-level multipliers in `companion_stats`. Each Mk from I to X also opens that Mk's companion perk choice (3, below).
- **Every new companion starts at Mk 0,** however it was got: hatched, assembled or unpacked. There's no other way up: no crafted upgrades, no consumables.
- **Experience, from fighting only.** Counted in kill units (a kill of an enemy at the owner's combat level or above is 1), scaled by the level-gap rule against the owner's combat level ([XP_BALANCE.md](XP_BALANCE.md), 4.2), never below 10%:

  | Source | Units |
  |---|---|
  | A kill by the companion or its owner (or their group, in share range) while it's out | 1; a boss (`Boss = yes`: a lair's boss, a named elite) 3; a dungeon's boss 25 |
  | A queued battle with it in the loadout's Companion Slot, by the participation rule | 1 a minute alive, at most 20, paid at the end |

  Built: the hub's kill (`on_npc_killed`, each party member's companions out, `award_companion_kill`, `companion_kill_units`); a battle's end (`PlayerResult::companion`, `battle_pay_due`, `award_companion_battle`: the datapad in memory if they're back, else the saved one). A lair or structure (no level) counts nothing. The level-gap rule is the companions' own copy until XP_BALANCE.md 4.2 is built.

  Two companions out (The Pack, Droid Commander) each earn in full. The handler's own Creature Handler or Droid Operations experience doesn't change.
- **The curve:** Mk N to N + 1 takes 30 x (N + 1) units. Mk I comes after 30 (about 10 minutes), Mk V after 450 (about 2.5 hours) and Mk X after 1,650 (about 9 hours), at about 3 kills a minute at your level. The early Mks come fast, so a new companion is soon useful beside an established one.
- **The handler's cap:** a Mk N companion needs Creature Handler (a creature) or Droid Operations (a droid) level 10 N to field, as gear needs its profession's level (`mark_level`). Above that the datapad refuses it and says why ("Mk VI: Creature Handler 60"). A companion can't be trained beyond its owner: it earns nothing toward a Mk its owner couldn't field. A Mk V companion gains no progress toward Mk VI until its owner's Creature Handler (or Droid Operations) is 60; the datapad says so ("Mk VI at Creature Handler 60").
- **What carries:** the Mk stays with the companion when it's traded (a Creature Carrier, or a droid item), so a raised companion is worth more. A buyer below its Mk can't field it until they reach the level.

### 2. Grade

- **It replaces quality** on companions. Flawed, Standard, Fine and Exceptional scale health, damage and healing by `grade_stat_mult` (x0.92, x1, x1.08, x1.16), and names show in the grade's color, as items do. Legendary is never tamed, hatched or built: it's left for boss familiars (built: 7), as gear's is for endgame items. A Legendary companion scales by gear's Legendary `grade_stat_mult`, x1.16 for now, the same as Exceptional; when gear's Legendary multiplier is decided, companions follow it.
- **Hatched: the DNA sample's quality decides it.** Samples keep their quality (0 to 1, `dna_quality`), and it's the main thing behind an egg's grade and enhancement slots. With s the sample's quality (two samples: 0.6 / 0.4, as now; Gene Splicer the better of the two):
  - **Exceptional** is rolled first, as gear's is: (0.4% + 1.2% x s) x √m, where m = 1 + 9 x s², times Master Geneticist's 2.
  - **Flawed, Standard and Fine** share the rest on gear's bell, centered at 0.3 + 1.5 x s + 0.3 x (Bio-Engineer level / 100), stopped at 1.8.

  | Sample quality | Flawed / Standard / Fine / Exceptional |
  |---|---|
  | 0.3 (a new engineer's usual, Bio-Engineer 10) | 32 / 52.5 / 14.5 / 1 |
  | 0.6 (Bio-Engineer 50) | 11 / 49 / 38 / 2.3 |
  | 0.95 (a master's best, Bio-Engineer 100) | 3.5 / 34 / 58 / 4.7 (9.3 with Master Geneticist) |

  `specialist_test` pins these (`egg_grade_odds`). An egg costs only its samples, as now. The grade, enhancement slots and lean are rolled when the egg is engineered, so an egg traded or sold is what it will hatch into, and the Gene Lab shows the odds for the samples picked.
- **Assembled:** gear's rule exactly (AUGMENTS.md, 3): Exceptional rolled first at (0.4% + 1.2% x q) x Masterwork x √m, with q = 0.7 x materials + 0.3 x level; the rest on the bell. Droid schematics get Experimentation Focus, which costs materials as gear's does and buys Exceptional x√m and enhancement slot odds.
- **Tamed (gone with taming, admin request 241):** rolled when it bonded, like a drop:

  | Creature | Flawed / Standard / Fine / Exceptional |
  |---|---|
  | Wild | 25 / 55 / 18 / **2** |
  | Wild, Beast Master | 10 / 55 / 31 / **4** |
  | Elite: a lair's boss, a Ranger's quarry, a capture-alive job's creature | 0 / 40 / 50 / **10** |
  | Elite, Beast Master | 0 / 35 / 45 / **20** |

  The named beasts become the creatures worth hunting: "Old Scar the Kreetle" tamed is a Fine-or-better kreetle.

  Built (Phase 7: elites tameable): an elite is a creature the hub's population calls a boss (`WorldPopulation::boss_level`: a lair's `Boss = yes` creature, or a Ranger's quarry), asked through `GameServer::npc_is_elite` and tested in one place, `tame_target_is_elite`, with capture-alive jobs' creatures (`capture_job_target`). Tamed, it rolls the elite rows above (`tamed_grade_odds(true, ...)`, `tamed_socket_odds(true, ...)`). Taming's own rules still apply (the kind's tier and level against Creature Handler, `tame_chance`), and a lair's boss or a quarry adds two (a capture-alive job's creature, made for its handler, doesn't):
  - **Its level:** Creature Handler at least the elite's own combat level ("Old Scar the Kreetle is beyond you (Creature Handler 50)"). A quarry is an elite of the hunter's Ranger level, a lair's boss of its type's level.
  - **Worn down first:** bonding starts only under half its health (`elite_tame_health`, 0.5), so a boss isn't tamed in a fight's first seconds. Taming had no health floor before, only a better chance the more hurt the creature is; that still applies.

  It keeps its own name ("Old Scar the Kreetle"; a name starting "a " or "an " gives its kind's), and the notice says "elite". A Ranger's quarry bonded by the Ranger hunting it counts as taken: the hunt's job is paid and ends, as a kill would.
- **Traits become a lean.** The three trait multipliers stay, as a sidegrade that sums to nothing, named so players can read it: Balanced, Sturdy (health x1.06, damage x0.95), Fierce (damage x1.06, health x0.95) or Swift (speed x1.08, health x0.96). Rolled at birth; a spliced egg leans toward the second creature (Sturdy if it was tougher, as splicing's "hardier, a little slower" does now).

### 3. Companion perks: one of three at each Mk

At each Mk from I to X the companion learns one of three companion perks. Like a profession's perks: changing a pick is free, in the datapad, out of combat, and a companion can only pick from Mks it has reached. Ten picks across thirty options means two companions of the same kind and Mk can play very differently.

Every behavior is automatic: the companion uses it itself, so none takes an ability button (the two-button rule holds). Each behavior can be switched off in the datapad (Taunt beside a group's tank, say). The columns are themes, not trees: any mix of picks is allowed.

| Mk | A: Assault | B: Guardian | C: Cunning |
|---|---|---|---|
| I | **Ferocity:** hit damage +4% | **Toughness:** health +4% | **Fleet:** speed +8%, and its sprint lasts a quarter longer |
| II | **Quick Strikes:** attacks 5% more often | **Thick Skin:** mitigation +4 points | **Keen Senses:** recon and support reach +3 m; it picks up enemies 5 m further out |
| III | **Signature:** a creature uses its wild kind's own Galaxies specials (the `Specials` and `Spit` its spawn entries give it: a womp rat's knockdown, a kliknik's acid spit), on wildlife's timing (about every 7 s), tells and all; a kind with none gets a lunge (0.5 s stagger). A droid gets its primary function's burst (a blaster's three quick shots at x1.5, a stun emitter's 1 s stagger). | **Taunt:** every 15 s, NPCs within 10 m that are hitting its owner turn on it for 4 s. Players can't be taunted. | **Sniff:** cloaked enemies and mines within 10 m show to its owner (and their side, in a match) |
| IV | **Pounce:** on a new target it leaps or charges from up to 12 m and staggers it 0.5 s (a droid: an opening shot at x1.5) | **Bodyguard:** it takes 15% of the damage meant for its owner within 6 m | **Fetch:** out of combat, it brings in its owner's own loot within 20 m (corpses whose loot is theirs alone, round-robin's included; never a group roll) |
| V | **Ferocity II:** hit damage +4% | **Toughness II:** health +4% | **Fleet II:** speed +8% |
| VI | **Flank:** it circles to its target's side or back before attacking, +15% damage from there | **Intercept:** it charges whoever hits its owner within 15 m and staggers them 0.75 s (every 20 s at most; the stun rule's 4 s spare applies) | **Hunter's Mark:** its target takes 5% more damage from its owner |
| VII | **Rend:** its hits bleed a further 20% of the hit over 4 s | **Rally:** its owner takes 5% less damage within 8 m of it | **Distract:** whoever it hits deals 10% less damage to its owner for 3 s |
| VIII | **Bloodlust:** after a kill it attacks 20% more often for 6 s | **Thick Skin II:** mitigation +4 points | **Evasion:** a 30% chance to step out of a special's or a spit's tell |
| IX | **Ferocity III:** hit damage +5% | **Toughness III:** health +5% | **Fleet III:** speed +8%, and reach +3 m |
| X | **Go for the Throat:** +25% damage to targets under 25% health | **Last Stand:** once a fielding, at 20% health it takes half damage for 6 s | **Second Wind:** once a fielding, when its owner drops under 25% health, it gives them 15% back |

- **Support droids** (a Bacta Sprayer) read every damage perk as healing, and the Assault behaviors as their healing counterparts: Signature a burst heal, Pounce a first heal on someone x1.5, Flank +15% healing on allies under half health, Rend its heals carrying 20% more over 4 s, Bloodlust healing 20% faster for 6 s after an ally is saved from under 25%, Go for the Throat +25% healing on allies under 25%.
- **In matches:** everything works but Taunt (players can't be taunted) and Fetch (there's no loot).
- **All-in on one stat** (A at I, V and IX): +13% damage, about a grade and a half.
- **The numbers are a starting point;** Phase 6 left them as they are.

Built (Phase 5): `[companion_perk]` in specialists.ini (`CompanionPerk`: Mk, column, stat multipliers, `Behavior`), applied in `companion_stats` for each Mk reached (a support companion reads damage and attack rate as healing). Picking is `SpecialistRequest::pick_companion_perk` and switching `switch_companion_behavior` (protocol 155), from the datapad's companion detail (More, then Perks): ten rows of three, those not reached greyed but described on hover, an On / Off beside a pick it does itself. A new pick starts switched on; picks are refused in a fight, switches aren't. The behaviors run in `update_companions` (`companion_behaviors`, `companion_strike`, `companion_signature`, `companion_support_pulse`), with their numbers at the top of that code. Notes on how each was built:

- **Signature:** a creature's comes from its wild kind's spawn entries on every planet (`SpecialistBook::load_signatures` reads game/hubs' `*_spawns.ini` and npc_specials.ini beside the professions folder), so it works in matches too. The tell is the wild one's, and the hit and its states go through `special_states` credited to the owner. A spit is drawn and lands as it's thrown. A droid's blaster burst is three quick shots of half a hit each, x1.5 a hit between them, on top of its own attacks; read as x1.5 a shot, it would be close to doubling a droid's damage.
- **Taunt:** the wild's creatures and outlaws ask `GameServer::taunted_by` each update and turn on the companion while it lasts. Dungeon bosses' own targeting doesn't ask yet.
- **Sniff:** cloaked enemies within 10 m of it aren't hidden from its owner (`hidden_from`; in a match, from its side). Mines are already drawn for everyone, so there's nothing more for it to show.
- **Evasion:** a hop aside on the tell (`npc_special_tell`); blows and areas then miss it (`npc_special_hit`). Hostile spits don't hit companions at all today.
- **Fetch:** only bodies whose loot is its owner's alone (`CorpseLoot::owner_entity`); a group's rolls stay rolls.

### 4. Enhancement Slots and companion enhancements

Companions call gear's augment sockets Enhancement Slots, and its augments Enhancements (admin request 252, 2026-12-23), so a creature's don't read as equipment's. Creatures and droids alike; display text only (ids, save keys and `[companion_augment]` stay).

- **Every companion rolls 0 to 3 enhancement slots** when it's hatched or built, apart from its grade, by gear's formula (`socket_odds`: at least 1 = 16% x m^0.5, at least 2 = 6% x m^0.85, at least 3 = 1% x m^1.3):

  | Source | m | 1 / 2 / 3 enhancement slots |
  |---|---|---|
  | Hatched | 1 + 9 x s² (the sample's quality, as for grade) | s 0.3: 12 / 8 / 2%; s 0.6: 12 / 14 / 6.5%; s 0.95: 9 / 21.5 / 17.5% |
  | Assembled | 1 + 9 x focus, as gear | 10 / 5 / 1% at no focus, 8 / 22.5 / 20% at full |

  So a great sample is the way to a 3-slot creature, as full focus is to a 3-slot droid.
- **Fitting:** gear's rules. Anyone, out of combat, from the datapad, with the companion stored or fielded. Fitting over a filled enhancement slot destroys the enhancement there. Duplicates fit.
- **Worth:** each enhancement keeps its tradeoff, and each filled enhancement slot adds 2.5% to what the grade scales (health, damage, healing), as `augment_socket_bonus` does for gear.
- **Budget:** every enhancement is a sidegrade. `specialist_test` checks every triple against a companion sidegrade score, as `crafting_test` checks weapons.

Creature enhancements are a Bio-Engineer's (one an Armorsmith's), droid enhancements a Droid Engineer's. Each is a workbench schematic, group Companion Enhancements. The numbers are a starting point:

| Enhancement | Fits | Tuning | Crafter (level) |
|---|---|---|---|
| Thickened Hide Graft | creatures | mitigation +6 points, speed x0.94 | Bio-Engineer (10) |
| Adrenal Graft | creatures | attacks x1.06 as often, health x0.95 | Bio-Engineer (15) |
| Predator Musculature | creatures | hit damage x1.06, attacks x0.95 as often | Bio-Engineer (20) |
| Fleet Sinew | creatures | speed x1.10, health x0.96 | Bio-Engineer (25) |
| Regenerative Gland | creatures | mends 2% a second 5 s clear of a fight, health x0.95 | Bio-Engineer (35) |
| Venom Sac | creatures | its hits are bio damage, damage x0.95 | Bio-Engineer (40) |
| Shock Organ | creatures | its hits are electro (good against droids and shields), damage x0.93 | Bio-Engineer (50) |
| Beast Barding | creatures | mitigation +10 points, speed x0.90 | Armorsmith (30) |
| Armor Plating | droids | health x1.08, speed x0.93 | Droid Engineer (25) |
| Servo Motors | droids | speed x1.12, health x0.95 | Droid Engineer (25) |
| Scanner / Jammer | droids | spots enemies within 25 m for your side, damage x0.94 | Droid Engineer (25) |
| Overclocked Actuators | droids | attacks x1.06 as often, health x0.95 | Droid Engineer (35) |
| Targeting Matrix | droids | hit damage x1.06, attacks x0.95 as often | Droid Engineer (40) |
| Capacitor Booster | droids | healing x1.08, health x0.95 | Droid Engineer (45) |
| Ion Baffles | droids | the extra ion damage they take x0.75, damage x0.96 | Droid Engineer (50) |
| Reinforced Chassis | droids | mitigation +8 points, speed x0.92 | Droid Engineer (75) |

**Droid modules collapse into enhancement slots.** The primary function stays a fixed bay, chosen at assembly: it's what the droid *is* (Light Blaster, Repeating Blaster, Stun / EMP Emitter, Bacta Sprayer). The core and utility modules become the droid enhancements above (Armor Plating, Servo Motors, Scanner / Jammer and Reinforced Chassis keep their names and items, reworked as sidegrades), as AUGMENTS.md did to gear's modules. A chassis's `Bays` goes away.

Built (Phase 4): `[companion_augment]` in specialists.ini (`CompanionAugment`, `companion_stats`), items `ModuleFor = companion` (the 12 new ones `caug_*`, the 4 old modules keeping their `dmod_*` ids), schematics in group Companion Enhancements. Fitting is `SpecialistRequest::fit_companion_augment` (protocol 154) from the datapad's companion detail (More): pick an enhancement slot, then an enhancement carried; over a filled one it asks twice. A fielded companion takes the new stats at once (`refresh_fielded_companion`, also on reaching a Mk). `specialist_test` holds every enhancement within `companion_augment_budget` (0.06) of `companion_augment_score`: ln health + ln (damage x rate x healing) + 0.5 ln speed + ln (1 / (1 - mitigation)) + `Worth` (a utility's: spotting 0.06, mending 0.05, bio 0.05, electro 0.07, ion baffles 0.04). Healing (a support companion's 25 a pulse) now scales with Mk, grade and enhancement slots, as the doc says. Old droids' modules move into enhancement slots when read (`migrate_droid_modules`); the live check found none, so a fourth is dropped rather than returned.

### 5. Species: a sidegrade at its Mk

With Mk carrying power, species doesn't as well: gear's rule is that weapons and armor are sidegrades and Mk and grade are power.

- **The budget:** a role's (combat, recon or support) health x damage a second at Mk 0 is the same for every kind. Each template keeps its own ratio of health to damage, its speed, reach, attack rate and size, so a bantha is tough and slow and a nexu quick and fierce, with neither stronger overall.
- **Big creatures** (not tactical-sized, so open world only) get +10% on the budget. They can't go into matches and they make bigger targets.
- **Tier still gates when you can field a kind** (Creature Handler level), its mount, and its Signature (high tiers have more and stronger Galaxies specials).
- **The result:** a Mk X womp rat is as strong as a Mk X rancor, built differently. The kind you like can go all the way.

The budget's size is set in Phase 6 with the balance simulator. The aim: a Mk X Standard companion with an even spread of perks, against a Mk X player, matches what today's level-100 handler's companion does against a level-100 player (time to kill, both ways). Grade, enhancement slots and perk picks make the spread around that.

**Best case, health** (Mk 0 Standard = 1): Mk X x2 x Exceptional 1.16 x three filled enhancement slots 1.075 x Toughness I, II and III 1.13 = **2.82**; with Breeder and Pack Leader (x1.1, x1.15) 3.6. Today's best is 1.5 (handler level 100) x 1.4 (a quality-1 spliced egg with Hybrid Vigor) x 1.1 x 1.15 = 2.66, but only for that one egg; a typical tame tops out near 1.5 x 1.03 x 1.15 = 1.78. The simulator pass decides whether the base comes down to compensate.

Built (Phase 6: the species budget, 2026-12-23):

- **The rule** (the owner, 2026-12-23): an at-level companion adds 20 to 30% to its owner's damage. While one is out, the owner's own damage is x0.9 (`companion_owner_damage`), in the open world and in matches; the companion's own hits aren't. A player who wants single enemies down fastest fights without one: a companion is less precise than the owner's own shot, even when told whom to attack. How companions are controlled is unchanged.
- **The score:** a template's effective health (health / (1 - mitigation)) x damage a second (damage / attack cooldown), at Mk 0, Standard, Balanced, with no enhancements or perks (`companion_template_score`). A support droid's score is its effective health alone: every medic heals the same 25 a pulse x its power.
- **The budgets** (`companion_template_budget`, specialist.h):
  - combat 25,000;
  - recon half of that (12,500), since spotting for its side is the rest of what it does;
  - support 506 effective health;
  - not tactical-sized: +10%.
- **Every template rescaled** (`game/professions/specialists.ini`). Health and damage were first both multiplied by the square root of 12,500 / its score, so each kind kept its ratio, speed, reach, attack rate, size and mitigation. Then damage was doubled to meet the rule (below). For example:
  - a worrt went from 160 health and 12 a hit to 500 and 75;
  - a rancor from 1,310 and 83 to 622 and 78.8;
  - a droideka from 700 and 26 to 376 and 28 (its 0.3 mitigation and 28 m reach unchanged);
  - the R2 from 260 health to 456.

  `specialist_test` holds every template within 3% of its budget (`companion_budget_slack`).
- **Droid primary functions are sidegrades:** health x damage = 1, which `specialist_test` checks.
  - Light Blaster: laser damage, no longer x1.5.
  - Repeating Blaster: damage x1.2 and health x0.83 (was x1.9 and x0.9).
  - Stun / EMP Emitter: electro, no longer x1.2.
  - Bacta Sprayer: unchanged.
- **Measured** with `swbfo_balance hunt --companions` (a roster soldier at each level, its weapon and armor professions and its gear's Mk at the level; the companion at Mk = level / 10, Standard, an even spread of perks, its handler at the level). The owner's damage a fighting second alone, against an at-level companion's while it fights (its stats, the combat level bonus at its handler's level):

  | Level | Owner alone, a second | Companion, a second | Share |
  |---|---|---|---|
  | 10 | 248 | 55 | 22% |
  | 30 | 376 | 102 | 27% |
  | 50 | 580 | 151 | 26% |
  | 70 | 658 | 197 | 30% |
  | 80 | 968 | 223 | 23% |
  | 90 | 1,368 | 252 | 18% |
  | 100 | 1,832 | 276 | 15% |

  Past level 80 the owner's damage grows faster than Mk and the combat level bonus give a companion (weapons' profession perks), so the share falls under the rule there.
- **In the hunts** (one foe at a time), kills an hour with a companion out came to 1.0 to 1.17x the soldier's alone, at every level, against creatures and outlaws. In those short fights (a foe down in 1.5 to 3 s) a ranged droid deals 22 to 35% of its owner's damage and a melee creature 7 to 9%, since the creature spends most of the fight running in. Longer fights (packs, elites, bosses) close the gap.
- **Companions that exist:** they take the new numbers when next fielded. The live check (2026-12-22) found 5, all one character's.
- **The simulator's own fixes:** out in the world a bot took everyone near it for an enemy, its own companion too, and shot at it; and it aimed 1.2 m up on creatures, over a worrt's or a kreetle's head (now 0.25 m on creatures and dens: `bot_aim_height`). Open-world creature hunts run before these fixes understate a soldier's damage against creatures. Bots in the game don't field companions; only the simulator gives its soldiers one.

### 6. Perks

Same perk ids, so whoever has one keeps it (as AUGMENTS.md did).

| Perk | Today | Now |
|---|---|---|
| Beast Master (Creature Handler 85) | taming +15% likelier, tamed +10% quality | taming +15% likelier; tamed grade odds a step up and full enhancement slot odds. Since admin request 241 (pending the owner's OK): what you hatch may come out a grade better (1 in 4) and with an enhancement slot more (1 in 5) |
| Breeder (Creature Handler 1) | hatched +10% health and damage | unchanged |
| Pack Leader, Fierce Bond, Frenzy, Mend Companion, Quick Recovery, The Pack | | unchanged |
| Hybrid Vigor (Bio-Engineer 25) | spliced egg +10% health and damage | unchanged |
| Gene Splicer (Bio-Engineer 45) | a two-sample egg takes the better quality | unchanged (the better sample's quality sets grade and enhancement slots) |
| Mutation (Bio-Engineer 65) | one egg in seven +15% to a trait | one egg in seven rolls one more enhancement slot, up to 3 (gear's Socket Craft, as a mutation) |
| Master Geneticist (Bio-Engineer 85) | eggs +10% quality, samples +5% | eggs' Exceptional x2 (Masterwork); samples +5% quality |
| Precision Assembly (Droid Engineer 1) | droids +5% quality | +0.15 on the droid's grade roll (as Experimentation) |
| Extra Bay (Droid Engineer 25) | one more module bay | a droid that rolls an enhancement slot has a 15% chance of one more (Socket Craft) |
| Refit (Droid Engineer 65) | change a carried droid's modules | change a carried droid's primary function (anyone fits enhancements) |
| Masterwork Droids (Droid Engineer 85) | droids +10% quality, Exceptional x2 | Exceptional x2 (Masterwork) |
| Droid Operations perks, Hardened Circuits, Tactical Strain | | unchanged |

### 7. Trading, the datapad and mounts

- **Creature Carrier:** stores a tamed creature as an item, as an egg holds a record, so it can be traded, sold on the bazaar or banked. Everything goes with it: Mk and its progress, grade, lean, enhancement slots, enhancements and perk picks. A raised, socketed Exceptional companion becomes something a handler can sell. Droids already trade as items, and keep the same.
- **The datapad stays at 20** (`max_companions`).
- **Equipped companion (the summon key, Y):** each companion row's Equip button puts it in the active loadout's Companion Slot (`SpecialistRequest::set_companion_slot`, saved with the loadout; each loadout keeps its own); Equipped again takes it out. The equipped row's name starts with the key, "[Y]". Y fields the equipped one or stores what's out; with none equipped it fields the first companion your levels can field (its kind's level and its Mk's), and says once how to equip one; with none fieldable it says why and how. In a battle Y fields the loadout's. The button said "Slot" until bug report 302 (2026-12-26), and the owner couldn't find it.
- **In Gear & Loadouts (bug report 309, 2026-12-26):** the inventory's Companions tab lists the datapad's companions (then the eggs, droids and carriers you carry) with an Equip button each, and the gear slots end with a Companion slot. Equip, a double-click, or a companion dragged onto the slot puts it in the loadout being edited (any of the five, saved with its other slots); [x] or a right-click takes it out. On the active loadout it is the same Companion Slot as the datapad's Equip.
- **Mounts:** a mount item trained from a creature takes the creature's grade (mounts' hull already scales by grade; mounts have no Mk). Companion perks don't touch mounts.

Built (Phase 7: the Creature Carrier and dungeon familiars):

- **Packing:** the companion detail's Pack button (More, then Pack, then Sure?), `SpecialistRequest::pack_companion` (action 37, protocol 156). Refused while the companion is out at your side or you're in a fight. It leaves every loadout's Companion Slot.
- **A creature** goes into a Creature Carrier (`creature_carrier`) and uses one Empty Creature Carrier (`creature_carrier_empty`), sold by every gear vendor for 500 credits. A plain vendor item was chosen over a crafted one: the carrier is a container, not a source of power, so it needs no crafter, and "vendors basics-only" holds.
- **A droid** goes back into its droid item (`companion_droid`), with no carrier.
- **What travels:** the whole record, in the item's color_json `companion` field as eggs and droids keep theirs: name, Mk and progress, grade, lean, enhancement slots, enhancements, perk picks, behavior switches, colors, and the mount flag. A creature already trained as a mount stays trained, so one creature never gives two mount items.
- **Unpacking:** the item's Use button (Unpack; eggs say Hatch, droids Register), or the datapad's Lab tab (Eggs, droids and carriers you carry); eggs also from a Food & Chemical station's Gene Lab, beside the samples they're made from (admin report 250). It goes through `hatch_egg`, which now takes any companion item (`is_companion_item`, `carried_companion`). The carrier is used up. Refused if the datapad is at `max_companions` (20) or the handling profession isn't trained.
- **No loops:** a packed item is marked (`"packed": "1"`). Unpacking it pays no Creature Handler or Droid Operations experience and adds no Breeder bonus.
- **A buyer below its Mk** can own it but not field it (Decision D): the datapad says "Mk VI: fielding it needs Creature Handler 60".
- **Dungeon familiars** (Phase 7; [DUNGEONS.md](DUNGEONS.md): boss drops' "familiars companions"): a heroic's last boss rarely drops its familiar, an item that unpacks as a carrier does. Each is a catalog item with `Companion = <template>` (and a droid's `CompanionModule`, its primary function) and a fixed `Grade`. It unpacks at Mk 0, origin "familiar", with empty enhancement slots by grade (`familiar_sockets`: Legendary 3, Exceptional 2) and its lean rolled then. It pays the handler's experience as a hatched egg or a registered droid does, once. Existing templates only:

  | Boss (heroic) | Familiar | Kind | Fielding needs |
  |---|---|---|---|
  | The Tusken King | Tusken King's Bantha | bantha | Creature Handler 25 |
  | Axkva Min | Axkva Min's Rancor (her sisters keep rancors: Gorvo, Nandina the tamer) | rancor | Creature Handler 100 |
  | IG-88 | IG-88's Droideka (Repeating Blaster) | droid_droideka | Droid Operations 100 |
  | Grand Admiral Sait (the Lost Star Destroyer) | Grand Admiral Sait's Probe Droid (Light Blaster) | droid_probe | Droid Operations 1 |

  Each is a `Rare` on its boss's table, its only source: Exceptional 3% a kill, Legendary 0.5% (dungeons have no lockout, so they stay rare). Exar Kun, Echo Base and the Corvette have no familiar: none of our templates fits them (no Hoth creatures, no Massassi beasts), and none was invented. Familiars are Green or better, so a group rolls Need / Greed on them.
- **Tooltips:** eggs, droids, carriers and familiars show the companion inside (`SwbfoCharacterStore.companion_item`, `ItemTooltip.companion_lines`): "Companion: Mk VI · Fine · Sturdy" in the grade's color, the level fielding it needs, progress to the next Mk, its enhancement slots, how many perks are picked, and whether it's trained as a mount.

### 8. What players see

- **The datapad's companion card:** name in its grade's color; "Mk VI · Fine · Sturdy"; the Mk XP bar toward the next Mk ("45 / 120", greyed, with "Mk VII unlocks at Creature Handler 70", while its owner's level holds the Mk back; each list row has a thin one, without the note); its Enhancement Slots as small diamonds, filled or empty (in the card and at the end of each row's name); health, damage or healing, attacks a second, speed, mitigation; "Enhancements: Adrenal Graft, empty"; the companion perk picker (ten rows of three, those not reached greyed); the behavior switches.
- **Eggs, droids and carriers as items** (bazaar, loot, inventory, trade): the same lines in `item_tooltip.gd`, as gear shows its Mk, grade and sockets. An egg's grade, enhancement slots and lean are rolled when it's engineered, so the egg shows them.
- **The workbench and Gene Lab:** grade and enhancement slot odds before you make it (for a droid at the focus set; for an egg from the samples picked).
- **A fielded companion's nameplate:** its name in its grade's color and its Mk.

### 9. Data and wire

- **`CompanionRecord`:** gains `mark` (0-10), `mark_xp`, `grade`, `lean`, `sockets` (0-3), `augments`, `perks` (ten picks, 0 for none) and `behaviors_off` (a bitmask). `quality` is read from old lines for the conversion, then dropped. `format_companion` appends the fields; `parse_companion` already accepts short lines (11 fields and up).
- **`DnaSample`:** unchanged; its quality stays and now sets an egg's grade and enhancement slot odds.
- **`companion_stats`:** reads Mk, grade, lean, enhancements, enhancement slots and perks; the handler's level no longer scales it and is checked only against the Mk.
- **`specialists.ini`:** `[companion_augment]` sections; `[companion_perk]` sections (Mk, column, effect) as data; templates normalized to the budget (Phase 6); droid chassis lose `Bays`.
- **Schematics:** the enhancements; droid schematics take focus.
- **Requests:** fit an enhancement to a companion, pick a companion perk, switch a behavior, package into a carrier (`pack_companion`, protocol 156). A protocol bump.
- **The server:** `update_companions` runs the behaviors; a creature's Signature goes through the wildlife special path (`creature_special`, `server_npc_specials.cpp`), which already handles companions as NPCs. Kills and battles credit the fielded companions' `mark_xp`.

### 10. Companions that exist

- **Mk:** the owner's Creature Handler (a creature) or Droid Operations (a droid) level / 10, rounded down, with its progress toward the next at 0, the first time its owner logs in (`load_specialist_data`; an old egg or droid item when it's hatched or registered). A level-100 handler's companions come in at Mk X, at x2, which is more than today's x1.5 health and x1.25 damage. Below level 10 a companion can come out a few percent weaker at Mk 0: its owner's level already added up to 4.5% health, and a quality between grades rounds down. The live check (2026-12-22) found 5 companions on the server, all one character's (Creature Handler 3, Droid Operations 9), each 2 to 8% down in health and up to 6% in damage until it earns Mk I. That was taken over a permanent hidden bonus.
- **Perks:** none picked; the datapad says so until they are.
- **Grade from quality:** under 0.4 Flawed, under 0.7 Standard, under 0.9 Fine, else Exceptional. Today's tames (0.35 to 0.65) come out mostly Standard; good eggs and droids Fine or Exceptional, as old gear kept its grades. Unhatched eggs hatch under the new rules from the quality they carry.
- **Enhancement Slots:** droids' core and utility modules become filled enhancement slots (at most 3; a fourth comes back as an item); creatures 0.
- **Lean:** Balanced, so nothing loses a stat. What an old record's traits had over its quality's (a spliced egg's, Hybrid Vigor's, a mutation's) stays as baked-in bonuses on the record (`health`, `damage`, `speed`, `parse_companion`).

Checked with a read-only query of the live datapads (old fielded health and damage against the new), above.

## Part 3: build order

Each phase ships on its own, with its patch notes in news.json first.

1. **Records and stats:** the new fields, Mk / grade / enhancement slots / lean in `companion_stats`, the conversion, the wire, the datapad card. Every companion converted; no new content yet.
2. **Mk progression:** experience from kills and battles, the curve, the handler cap, the progress bar.
3. **Sources:** taming, eggs and droids roll grade and enhancement slots (eggs from sample quality, droids from materials and focus); odds shown at the Gene Lab and workbench.
4. **Enhancements:** the 16 enhancements, fitting, the budget test, droid modules collapsed into enhancement slots, Extra Bay and Refit reworked.
5. **Companion perks:** the thirty perks, the picker, behaviors in `update_companions` (Signatures through the specials path), switches.
6. **Species budget and balance:** templates normalized, simulator runs (matches with tactical companions, and open-world fights), numbers tuned. Built: the budget, every template and droid primary function on it, and the open-world check (5, Built). Sized on the owner's damage with the simulator's hunts (5, Built); the perks' numbers (3) are as they were.
7. **Around it:** the Creature Carrier, elites tameable, capture-alive jobs at scout terminals ([XP_BALANCE.md](XP_BALANCE.md), Creature Handler, proposed there), dungeon familiars, wiki and Data Pond pages. Built: the Creature Carrier (7), elites tameable (2), dungeon familiars (7).

   **Built: the wiki and Data Pond pages.** `swbfo_wiki_export` has a `companions` block, every figure from specialist.h's own functions: the Mk curve (`companion_mark_level`, `companion_mark_cost`, `mark_scale`), grades, leans, kill units by level gap (`companion_kill_units`), the odds of grade and enhancement slots for tames and eggs (`tamed_grade_odds`, `tamed_socket_odds`, `egg_grade_odds`, `egg_socket_odds`), each template's health, damage or healing, attack rate and speed at Mk 0, V and X (`companion_stats`, Standard grade, Balanced, no enhancements or perks), and the perks' behaviors and enhancements' scores. `derive.py` turns it into computed fields on the companion records (Job, Handler, Tactical, DPS and health at Mk V and X, healing a pulse for a medic) and in words, from their own fields, what each enhancement and perk changes (`effects_of`; Theme, Mk and Acts on its own for perks). The wiki has a Companions guide (`#/companions`: the layers, the Mk table, grade, lean and enhancement slot odds by source, the perk table by Mk and column, the enhancements, droid primary functions, kinds by tier, trading), a page for each template (stats by Mk, the wild creature it comes from), enhancement and perk, and lists with facets and presets for all three; the Data Pond lists the same kinds under Professions (Companions & pets, Companion enhancements, Companion perks). `python -I tools/pond/derive_test.py` tests the derived fields. The guide mentions the Creature Carrier in one line, and its odds table already has the elite rows.

   Removed with taming the same day (admin request 241). Built (Phase 7: capture-alive jobs, 2026-12-23): scout terminals offered Creature Handlers who can tame two "Capture Alive" jobs a window: a named elite of a wild kind they could tame, at their Creature Handler level clamped to the planet's band, within 100 m of the waypoint. Tamed, it completes the job (1.25x its kill experience in Creature Handler experience, a bounty mark's credits) and bonds at the elite row's odds (0 / 40 / 50 / 10, Beast Master 0 / 35 / 45 / 20) and an elite's enhancement slots; killed, the job fails. The taming code's only change is `capture_job_target` choosing the elite odds and `capture_job_tamed` paying the job; the rest is in the jobs code ([XP_BALANCE.md](XP_BALANCE.md), Creature Handler, has the details). No protocol change: jobs reach the terminal and the quest log as quests already.

Tests at each step: `specialist_test` (stats, the conversion, rolls, enhancement budgets, the Mk curve and cap, the wire, a live server raising a companion a Mk, picking and changing perks), `stage4_test` (tooltips), and a scripted live run fielding a raised companion.

## Decisions (the owner, 2026-12-22)

- **Progression is the Mk itself:** eleven big levels, Mk 0 to X, earned by the companion's own experience. No separate level, no Growth Serum or Chassis Upgrade Kit.
- **Companion perks:** one of three at each Mk from I to X, like profession perks (one of two).
- **DNA sample quality** stays, and is the main thing behind an egg's grade and enhancement slot odds. Companions themselves no longer have a quality.
- **A.** Species is a sidegrade at each Mk.
- **C.** Droid core and utility modules collapse into enhancement slots; the primary function stays.
- **D.** A companion above its owner's Mk is refused, and none earns progress toward a Mk its owner couldn't field (Mk V gains nothing toward Mk VI before the handling profession is 60).
- **E.** Mk comes from fighting only (no treats or data cards).
- **F.** Tamed creatures can be traded (Creature Carrier). (Since 2026-12-23 every creature is hatched; the carrier works the same.)
- **Existing companions:** Mk from the owner's handling profession level (Creature Handler or Droid Operations) / 10.

### 2026-12-23: Mk keeps gear's x2; the wild is a level bonus's job

Asked before Phase 6: the wild grows about 20x in health x damage a second from level 10 to 90 (the hubs' spawn entries: level 10s' median ~400 health and ~39 a second, level 80s' ~2,000 and ~117), but a companion's Mk gives x1 to x2 on health and on damage (x4 on the two together). One budget for every kind, sized so Mk X matches today's level-100 companion, would make a Mk 0 companion about 12x a level-1 creature. Today's companions keep up only because a kind's tier rises with its handler's level.

The owner: "wild creatures growing 20x in health and damage from level 10 to 90 is probably an issue in terms of the player character being able to kill them at all. keep the Mk 1-10 is 2x rule, because thats what keeps the balance in pvp. to scale with the npc's in the open world, we will probably need to have our combat and companion profession levels give more open world npc only bonuses beyond that which we get from level differential".

So:
- **Mk stays x1 to x2** (`mark_scale`), for players' gear and companions alike: that's what keeps PvP balanced.
- **Keeping up with the wild** becomes an open-world, NPC-only bonus from levels: combat professions' for players, the handling professions' (Creature Handler, Droid Operations) for companions, on top of `level_damage_factor`'s gap rule. Built as the combat level bonus ([OPEN_WORLD_SCALING.md](OPEN_WORLD_SCALING.md)), with Phase 6 after it: the budget is sized for PvP (a Mk X companion against a Mk X player), and the level bonus carries a companion, as it carries its owner, against the wild.
