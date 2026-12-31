# NPC special attacks

Creatures, outlaws and troopers use the special attacks they had in Galaxies: a womp rat's knockdown, a kliknik's acid spit, a marksman's headshot, a Nightsister's force lightning. Galaxies' animations and effects are used, but the attacks are adapted to Battlefront's real-time combat.

The set is the pre-CU / CU one, as SWGEmu's mobiles and Galaxies' client data have it.

## Where it lives

| What | Where |
| --- | --- |
| The specials and spits | `game/hubs/npc_specials.ini` (its header documents every key) |
| Who uses which | `Specials =` / `Spit =` on each type in `game/hubs/*_spawns.ini`, `game/hubs/legacy/spawns/*.ini`, `game/hubs/faction_troops.ini` |
| The book in code | `core/npc_special.h` (`NpcSpecialBook`, the state constants, `state_look` bits) |
| Choosing and timing | `core/src/wildlife.cpp` (`creature_special`, `bandit_special`) |
| Landing them | `core/src/server_npc_specials.cpp` (states, rests, spits, armed shots) |
| What players see | `game/rendering/npc_specials.gd` (spits, state looks), `game/rendering/action_looks.gd` + `game/professions/action_looks.ini` (tells, `[state]` looks), `game/scenes/game_session.gd` (creature clips) |
| Assigning them from SWGEmu | `tools/assets/swgemu_specials.py` |

## How a special plays

Galaxies rolled dice to decide whether a special hit. Here every special has a **tell** and then lands on whoever is still in its way, so a player can step out of it, roll away from it or break line of sight.

- **Melee** (a creature's blow): the creature stops, faces its target and plays its clip (`special_1`, `special_2` or `attack`) for `Windup` seconds. It lands if the target is still within its reach plus `Reach`.
- **Area**: the same wind-up. It lands on everyone hostile within `Radius` m of the creature, plus the creature's body radius. Players' companions count.
- **Ranged** (a spit): the creature plays its `ranged` clip, then fires a server bolt from its mouth at `Speed` m/s, out to `Reach` m. A bolt can be dodged, and cover stops it. In the open world a spit, like every open-world NPC's ranged attack, does half its damage (`open_world_npc_ranged_damage_scale`, [Professions](PROFESSIONS.md)); in a dungeon instance it is whole.
- **Shot** (a humanoid's): the NPC is armed for `Windup` seconds, and its next shot carries the special. Every pellet of a shotgun counts, and so does a melee blow. `Radius` splashes it onto others near where it lands.

Every tell is also sent to clients as a field action, `npc:<Id>`, drawn from `action_looks.ini`.

A creature tries a special about every 7 s (×1 to 1.5, `special_interval`), picking a random one that is off its `Cooldown`. Creatures with a `Spit` also spit when they have line of sight. They hang back at range rather than close in.

`headshot2`-style entries are ranks: each rank past the first adds `RankDamage` to the damage factor. A type's list keeps only the highest rank of each special.

## States, Galaxies' to Battlefront's

| Galaxies | Here |
| --- | --- |
| Knockdown | Thrown back (`Knockback` m/s), then staggered: no firing, sprinting, rolling or jumping. Spared another knockdown for 8 s. |
| Stun, posture down | Staggered for `Stagger` s. Spared another for 4 s. |
| Dizzy | While dizzy, sprinting or rolling stumbles: a 0.7 s stagger, at most every 2.5 s. |
| Blind | A flashbang's white and no HUD (`effect_flag::blinded`). On an NPC (a companion), and from a flashbang on any AI: it can't see to pick anyone out or aim (`GameServer::impairment`, bug report 260). |
| Intimidate | Damage dealt ×0.75. |
| Snare | Run speed × `Snare` for `SnareTime` s. |
| Poison, disease, bleed, fire, acid | Damage over time: `DotDamage` × the plain hit, per second, for `DotTime` s. A disease also lowers max health (`MaxHealth`). |

On players these are timed effects with names ("Knocked Down", "Poisoned"), shown on the HUD. On NPCs (companions) they are the server's NPC effects.

All durations are short, to suit Battlefront's pace (Galaxies' ran 10 s and more). The values are this game's tuning, not SWGEmu's.

## What players see

- **Creature clips**: poses 4, 5 and 6 (`pose_special_1`, `pose_special_2`, `pose_ranged`) play the creature's `special_1`, `special_2` and `ranged` clips. `swgtool export-people` (version 3) exports them as Galaxies' `<skeleton>_cbt_stand_combat_attack_special_1/2` and `_cbt_attack_ranged` animations. A creature without one plays its plain attack.
- **Tells**: Galaxies' special-attack looks on the attacker as it winds up, `combat_special_attacker_*` client effects and `pt_special_attack_*` particles. Force users get the Jedi powers' effects (`pl_force_*`), some drawn on whoever is targeted.
- **Spits**: drawn as the `[spit]`'s Bolt particle and fired with its FireEffect. Each lands as its Hit particle with its HitEffect. Galaxies' `datatables/weapon/combat_effects_ranged` gives which creature weapon draws what. On the wire a spit is a bolt whose weapon byte is `0xE0 + index`, its index in the `[spit]` list.
- **States**: carried in the field's flair, `state_look` bits 2 to 10 (protocol 111 widened flair to 16 bits). Each state plays its `[state]` look on whoever has it. `Start` plays once as the state comes on, and `Loop` repeats while it lasts. The looks come from `combat_special_defender_*`, `dot_apply_*`, `dot_poisoned` / `diseased` / `bleeding` / `fire` and `pt_state_*`. Weapons' poisons, bleeds and burns (`hit:*` effects) show the same looks.

`rebuild_imported_assets.py` exports the effects. Tells go into `effects/swg_actions` (the "action effects" step, now including `Particle` .prt files). Spits and states go into `effects/swg_npc` (the "npc special effects" step). Both use `swgtool export-effects` version 2, which reads the version 0014 particle emitters these effects use.

## Where the assignments come from

In order of preference, as decided for this feature:

1. **SWGEmu's mobile scripts** (`tools/assets/swgemu_specials.py`, read from a local Core3 checkout outside the repo):
   - Creatures matched by name take their `primaryAttacks` / `secondaryAttacks`, and their spit from a `creature_spit_*` weapon.
   - Creatures matched only by family (for example, every kliknik variant) take the attacks at least 30% of that family share.
   - Humanoids matched by name take their attacks, keeping only those their weapon can use.
2. **SWGEmu's level-based skill trees**, for the game's own humanoids with no SWGEmu counterpart (generic outlaws, the Legacy's people). They use SWGEmu's own scheme: the base marksman / brawler tree, plus the weapon's profession tree past level 20, plus commando for heavy weapons.
3. Public wiki information was the next fallback. It wasn't needed: per-NPC humanoid specials aren't documented there, and step 2 is SWGEmu's own rule.

Coverage at the last run: 192 types matched by name, 147 by family, 158 by skill trees, 31 by family then trees.

Left out: `pistolmeleedefense` is a stance, not an attack. `pt_bolt_lightning` (force lightning's bolt) uses a DDS format the exporter can't read yet, so lightning uses `pl_force_lightning_begin` instead.

To re-run the assignments after editing the book:

```
python tools/assets/swgemu_specials.py <Core3>/MMOCoreORB/bin/scripts --write
```

## Outlaw packs: fewer, tougher, mixed

Admin report 380 (the owner, 2026-12-30, after dying to the sand splitter knaves' cave): "humanoid ranged enemy packs especially indoors sometimes need to have fewer but tougher enemies, and more variety of equipment and/or behaviors within the pack ... them not all moving as a single unit because they have the same gear and behaviors as eachother".

### How packs fought before

- A camp's members were all its file's `Member` lines, grown further by `QuestBook::fit_spawns` to hold what quest steps need (the knaves' camp: 5 written, 8 standing for "kill 8").
- Every member of a kind had the same gun, the same `BotSkill` and the same reaction time (0.25 s).
- One hit (or kill) called every campmate within the camp's radius + 40 m onto the attacker on the same tick.
- Every gun closed to 10 m and strafed the same way, so the whole camp arrived and opened fire together.

### Fewer but tougher (`thin_ranged_packs`, `wildlife.h`)

The hub runs it once, after `fit_spawns` and before the world is populated.

- **Which camps:** members of one kind that carry a gun (`Weapon` a pistol, carbine, rifle or heavy weapon). Not bosses, not blades or sabers, not creatures.
- **How many stand:** of n of a kind, `ceil(n x keep)`, and never fewer than half.
  - `keep` is 0.6 in a cave's or building's rooms (a camp with a `Height`), so 8 become 5, 5 become 3, 4 become 3, and 3 become 2.
  - `keep` is 0.75 out of doors, so 6 become 5 and 8 become 6.
  - 1 and 2 stay as they are.
- **Veterans:** as many as it takes are veterans (`CampSpawn::worth` 2), so the camp stands for as many as before. A veteran:
  - is named "Veteran <name>";
  - has twice its kind's health;
  - hits 1.25 times as hard (`veteran_damage`);
  - counts as two for quest kill steps, apply steps, DropFrom collect and use drops, and camp missions (`KillTags::worth`);
  - pays twice: experience, companion kill credit, and loot (its table rolled and capped twice).

A pack's total health is unchanged. It has fewer guns, and the veterans' guns hit harder. A sequential clear costs about 70 to 85% of the health it did, less again with the staggered start below.

### Parts in the fight (`PackRole`)

Every gun in a camp of two or more guns gets a part by its order. The cycle is rifleman, skirmisher, grenadier, rifleman, medic, skirmisher, rifleman, grenadier, with one medic per camp. A lone gun, a boss and a blade fight as before.

| Part | Holds at (while it sees them) | Strafe | Rolls | Pace | Reaction | Gun and extra |
| --- | --- | --- | --- | --- | --- | --- |
| Rifleman | half its FireRange, 12 to 28 m | 0.35 | rarely (0.15) | 0.8 | +0.5 s | its kind's |
| Skirmisher | 7 m | 1.0 | often (0.6) | 1.0 | +0.2 s | a DH-17 pistol\* |
| Grenadier | 16 m | 0.3 | never | 0.6 | +0.9 s | its kind's, plus `outlaw_thermal_detonator` |
| Medic | 18 m | 0.5 | as its kind | 0.8 | +0.6 s | its kind's, plus `outlaw_field_aid` |

\* An outlaw whose kind carries a common blaster (DH-17, EE-3, E-11, DLT-20A, T-21, SG-82, laser carbine or rifle, CDEF) gets the pistol. Troopers keep their issue weapon, and Tuskens, Ewoks, Wookiees, Geonosians and droids keep their own.

- **Hold range:** a gun that can't see its target closes in to 3 m until it can (`BotSkill::hold_needs_sight`).
- **Reaction:** each member also adds up to 0.6 s of its own, so two members with the same part don't fire as one.
- **Thermal detonator:** a marked spot under the target with 2 s to get off it. Radius 3.5 m, 1.2 x the gun's damage, explosive, knockback 4, stagger 0.8, every 16 s.
- **Field aid:** heals 8% of the worst-hurt ally within 20 m, every 14 s.
- **Timing of the extras:** each is first used 3 to 7 s into the fight, then every cooldown plus up to a third more. This clock is separate from the kind's own specials.

### Not all at once

- When a campmate is hit or killed, a member with a part answers the call after a delay (`pack_role_alert_delay`):
  - skirmisher: 0.3 to 1.0 s;
  - rifleman: 0.6 to 1.6 s;
  - medic: 1.0 to 2.0 s;
  - grenadier: 1.2 to 2.4 s.
- A member that is hit itself, or sees someone in its AggroRadius first, turns at once. Its reaction time still applies before it fires.

### What it leaves alone

- Quest step Counts and `fit_spawns`. Clearing the camp still meets every step, because the veterans' worth adds up to the old member count. `swbfo_hub_audit --kills` thins as the hub does, lists each camp as `THIN`, and counts veterans as two.
- The combat level and the level gap ([OPEN_WORLD_SCALING.md](OPEN_WORLD_SCALING.md)).
- Blades, bosses and encounters. Creatures have their own thinning (below).
- Bounty marks, quest ambushes, queued matches' bots, and the player's aim.

All the numbers above are ASSUMPTIONs, to tune in play.

## Big creatures: fewer, tougher

Admin report 383 (the owner, 2026-12-30, after Tatooine's "Hunt dragonet runts: 16/16" near Wayfar): "these kinds of big creatures should also come in smaller packs of more powerful individuals".

### Which lairs (`thin_big_packs`, `wildlife.h`)

The hub runs it once, after `fit_spawns` and `thin_ranged_packs`, before the world is populated.

- **Big:** a creature kind whose `creature_size` (its `Height`, or half its `Length` if that's more) is at least 3 m (`big_creature_size`), not a boss, and a living creature: droids and other machines (`mechanical_look` of its `Template`, the test that makes a body salvaged rather than harvested: the binary load lifter, the AT-ST) get no alphas.
  - In: gronda (3 m), banthas (3.45 m), dewbacks (3.65 to 4.05 m), eopies, rontos, rancors, fambaas, gorax, kimogilas, krayts and dragonets (14.6 m).
  - Out: kaadu and gualama (2.4 m), arachnes and murra (2 m), squills, rills, womp rats, kreetles and everything smaller.
- **How many stand:** of a lair's n, `ceil(n x 0.6)` (`big_pack_keep`), never fewer than half, indoors and out. 16 become 10, 8 become 5, 5 become 3, 4 become 3, 3 become 2. 1 and 2 stay as they are.
- **Alphas:** as many as it takes are alphas (`LairSpawn::veterans`, the first so many), so the lair stands for as many as before (`lair_worth`). An alpha:
  - is named "Alpha <name>";
  - is 1.15 times bigger out of doors (`alpha_growth`: drawn, hit and reaching; a cave's keeps its kind's size);
  - has twice its kind's health, and heals back to that going home;
  - bites (and uses its specials) 1.25 times as hard (`veteran_damage`);
  - counts as two for quest kill steps and the rest (`KillTags::worth`), as a veteran does;
  - pays twice: experience, companion kill credit, and loot.
- **Its den:** unchanged. Its health, its experience and a lair mission (destroy the den) are as before. A lair mission pays for what the lair stands for.
- **Quests:** `fit_spawns`, waypoints (`QuestBook::nearest_of`) and `gate_spawns` count a lair by `lair_worth`, so a step of 16 still points at the lair holding 16 and is met by clearing it. `swbfo_hub_audit --kills` thins as the hub does, lists each lair as `THIN`, and counts alphas as two.

On the live data (2026-12-30, `swbfo_hub_audit --kills`): 92 lairs on 9 planets are thinned, 353 bodies to 239 with 114 alphas (Tatooine 32, Dantooine 16, Dathomir 12, Lok 10, Corellia 9, Endor 5, Naboo 4, Talus 3, Rori 1). The dragonet runts near Wayfar, grown to 16 for the Legacy's hunt, are 10 with 6 alphas. Every kill step is still met (0 to look at).

All the numbers above are ASSUMPTIONs, to tune in play.

## Encounter pace: attack slots and a staggered start

Admin report 386 (the owner, 2026-12-30, at level 36 after the Valarian pod racers' bunker): "that ambush was nuts, im level 36 i shouldnt barely survive that, we need to figure out how to slow the pace of npc encounters". The owner chose two fixes (A and B).

### Attack slots (`attack_slots`, `wildlife.h`)

- At most 3 creatures and outlaws attack any one player at a time. The cap is `attack_slots`, one constant (`WorldPopulation::set_attack_slots` overrides it per population; 0 lifts it, for measuring).
- A player's companion shares the player's 3 slots. Those after the companion count against its owner.
- A group faces 3 per member. Slots are counted per target, not per camp.
- Bosses and minibosses (`Boss = yes`) and a Ranger's quarry always attack, and take no slot.
- An NPC waiting for a slot stays in the fight but doesn't fire, bite or use specials:
  - an outlaw holds at least 18 m off (`attack_slot_hold_gun`, within 0.9 x its FireRange), in cover where it can, and strafes less;
  - a creature circles at its reach + 3 m, 6 m at least (`attack_slot_hold_creature`), sprinting to catch up when far behind.
- A slot frees when its holder dies, is despawned, goes home (leash, chase given up) or turns on someone else.
- A holder idle for 6 s (`attack_slot_idle_seconds`: not in sight and reach of its target) gives its slot up, but only while someone waits for it. It then rests 2 s (`attack_slot_rest_seconds`) so the next one gets a turn. A lone chaser keeps its slot all the way.
- Kills, experience, loot and quest Counts are unchanged.
- Not in instances (dungeons and heroics are tuned as they are), and not for queued or city battles' bots.

### A staggered start

- When a camp first sees a player, or a quest step opens its quest-only foes around them, only the first member that sees them engages at once.
- Campmates with a part (`PackRole`) join over `pack_role_alert_delay` (0.3 to 2.4 s by part), as they do when a campmate is hit.

## Minibosses

Admin report 387 (the owner, 2026-12-30): "any named enemies could be like minibosses". The owner approved it: "make named enemies minibosses too".

### Which (`make_minibosses`, `wildlife.h`)

`load_hub` runs it once per planet hub, before the quests are fitted (so a step that needs an escort grows it back). Instances don't run it.

- Every `Boss = yes` outlaw or creature placed in a camp or lair out in the world, and in no dungeon's (spawn files read from `game/hubs/dungeons/`). Dungeon bosses are untouched.
- The lone target of a quest's kill step: the one member of a quest's own camp (`Missions = no`), a kind in no other camp. It is made a boss first.

### What a miniboss is

- **Health:** at least 4 x its escort's kind (`miniboss_kind_health`: the median health of the non-boss members of camps or lairs within 30 m of its own) and at least 3 x its planet's median for its level band (`miniboss_band_health`: non-boss outlaw or creature kinds within 5 levels of its own, `miniboss_band_levels`; within 10 if fewer than three are). Never less than written.
- **Damage:** its gun, or bite, and so its specials, x1.25 (`miniboss_damage`).
- **Size:** x1.15 out of doors (`miniboss_growth`). A creature boss's own growth is multiplied by it, within `boss_most_growth` (2.5x) and `boss_largest_size` (16 m). Indoors it keeps its size.
- **Name:** in gold on its tag (`EntityState::elite`), and "Elite" after its level in the target readout.
- **Signature attack** (`game/hubs/npc_specials.ini`), telegraphed with a marked spot to get off:
  - an outlaw's Barrage (`miniboss_barrage`): a mark under each player it fights within 30 m, 2.5 s to get off it, radius 4 m, 1.5 x its gun's damage, explosive, knockback 5. It is on its own clock, every 18 s (and up to a third more), first 3 to 7 s into the fight;
  - a creature's Crushing Slam (`miniboss_slam`), among its specials: it stands while a mark under its target shows, 2 s to get off it, radius 5 m, 2 x its bite, knockback 6.
- **Rewards:** 3 x its written experience (`miniboss_xp`), and its loot table's gear rolled for sure (`LootTableSet::roll`'s `sure_gear`). It counts as one for quests, as before.

### Its escort

- The non-boss members of camps (or lairs) within 30 m of its own (`miniboss_escort_reach`) lose one body for each miniboss there, from the camp holding the most of them.
- Never under half of what they were, and no camp or lair is emptied.
- A quest step that counts them in an area grows them back: `fit_spawns` grows the largest camp there that can grow (one holding a non-boss of the kind), not a camp of bosses alone.
- `swbfo_hub_audit --kills` lists each miniboss and each body taken as `BOSS` lines.

On the live data (2026-12-31, `swbfo_hub_audit --kills`): 222 minibosses on 10 planets (Corellia 60, Naboo 37, Tatooine 27, Dathomir 25, Lok 18, Endor 15, Talus 13, Rori 11, Dantooine 8, Yavin 4 8), one of them a lone quest target made a boss (Corellia), and 159 escort bodies fewer. Every kill step is still met (0 to look at).

All the numbers above are ASSUMPTIONs, to tune in play.

## Tests

- `core/tests/wildlife_test.cpp`, `test_ranged_packs_fewer_tougher_mixed`:
  - thinning indoors and out (blades, bosses and lone guns left alone);
  - a kill step of 8 met by the 5 left, and the camp mission's count and text;
  - the parts' skills, and a rifleman holding where one with no part closes in;
  - veterans' health, experience and kill worth, and the skirmisher's pistol;
  - the campmates' staggered turn.
- `core/tests/wildlife_test.cpp`, `test_big_packs_fewer_tougher`:
  - which kinds are big, and thinning (pairs, small kinds and bosses left alone);
  - a kill step of 16 met by the 10 left, its waypoint, and `fit_spawns` growing a thinned lair by what it's short;
  - alphas' names, size (out of doors only), health, experience and kill worth.
- `core/tests/wildlife_test.cpp`, `test_attack_slots`:
  - 3 of 8 shooting, a waiting one taking a dead holder's slot, every slot freed once they give up the chase or are despawned;
  - 8 guns hurting about as much as 3;
  - two players, 3 slots each;
  - a boss attacking without a slot, and a creature pack held to 3.
- `core/tests/wildlife_test.cpp`, `test_staggered_start`: a quest-only camp of 4 opening around a player, one engaging at once and all 4 within 3 s.
- `core/tests/wildlife_test.cpp`, `test_minibosses`:
  - which are made minibosses (open-world bosses, a lone quest target; not a dungeon's, not a lone one no quest names), their health and experience;
  - the escort a body fewer, never under half;
  - in the world: the gun x1.25, the size, worth 1, experience x3, and the gold name on the client.
- `core/tests/loot_test.cpp`, `test_sure_gear_roll`: a miniboss's sure gear roll.
- `core/tests/npc_special_test.cpp`:
  - book parsing, ranks and aliases;
  - every `Specials` / `Spit` in the spawn files resolving;
  - knockdown and stun rests, poison, dizzy and intimidate on the flair, spits on the wire and hurting;
  - a creature's tell, clip and knockdown in the population.
- `game/tests/stage12_test.gd`:
  - every `npc:` look names a special, and every `[state]` is a known state;
  - the spit and state renderer runs.
