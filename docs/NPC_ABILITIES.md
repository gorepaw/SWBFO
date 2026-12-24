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

## Tests

- `core/tests/npc_special_test.cpp`:
  - book parsing, ranks and aliases;
  - every `Specials` / `Spit` in the spawn files resolving;
  - knockdown and stun rests, poison, dizzy and intimidate on the flair, spits on the wire and hurting;
  - a creature's tell, clip and knockdown in the population.
- `game/tests/stage12_test.gd`:
  - every `npc:` look names a special, and every `[state]` is a known state;
  - the spit and state renderer runs.
