# Open-world scaling: the combat level against NPCs

**Status: decided by the owner (2026-12-23, Decisions at the end); built the same day (Part 3). Calibration (Part 4) is next.** The owner's rule, given while companion progression was being built ([COMPANIONS.md](COMPANIONS.md), Decisions, 2026-12-23):

> wild cretures growing 20x in health and damage from levle 10 to 90 is probably an issue in terms of the player character being able to kill them at all. keep the Mk 1-10 is 2x rule, because thats what keeps the balance in pvp. to scale with the npc's in the open world, we will probvably need to have our combat and companion profession levels give more open world npc only bonuss beyond that which we get from level differential

So:
- Mk stays x1 to x2 for gear and companions.
- What carries a character from level 10 to level 100 against the world's NPCs is a new bonus from profession levels. It applies only against NPCs, and on top of the level gap.

## Part 1: today

### What grows with level

| | Level 10 to 90 | Where |
|---|---|---|
| A player's weapon damage | x1.1 to x1.9 (Mk I to IX) | `mark_scale`, `mark_level` (Mk N needs level 10 N) |
| A player's health | 550 to 950 for a Standard medium kit (x1.73) | Mk health per piece ([GEAR_SCALING.md](GEAR_SCALING.md)) |
| A companion's health and damage | x1.1 to x1.9 | `mark_scale` on the companion's Mk; Mk N needs handling 10 N |
| Wild creatures' health (median of the planets' types, bosses left out) | 530 at 15, 1,995 at 85 (x3.8); 110 at 2, 3,020 at 90 | `*_spawns.ini` Health |
| Wild creatures' bite, a second (with `creature_bite_factor`) | 43 at 15, 117 at 85 (x2.75) | Damage, AttackCooldown, `creature_bite_factor` |
| Outlaws' health (median) | 530 at 15, 1,570 at 85 (x3) | `*_spawns.ini` Health |
| Outlaws' gun damage | flat: stock weapons (DH-17, E-11, EE-3, SG-82) at x0.5 | `open_world_npc_ranged_damage_scale` |
| Mission and hunt foes, Imperial troops | health (and for hunts, bite) x (15 + level) / (15 + type level) | `level_growth`, `scale_troops_to_planet` |

The "20x" is from level 2 to 90. From 15 to 85 the wild grows about x3 to x4 in health; the player grows x1.7.

The level gap (`level_damage_factor`: 5% a combat level, floor 10%) only measures how far apart two levels are. At equal levels it is x1, so it does nothing about the world as a whole growing faster than gear.

### What that does at equal levels

Level 15 against level 85, each fighting foes of its own level, with gear at the level's Mk:

| | Creatures | Outlaws |
|---|---|---|
| Time to kill one | x2.2 longer | x1.7 longer |
| Share of your health lost a second | x1.6 more | x0.6 (less) |
| Share of your health lost a kill | **x3.5 more** | x1 |

So high-level creatures take more than twice as long to kill and cost three and a half times as much health a kill. High-level outlaws take longer but hardly hurt.

The experience model (docs/XP_BALANCE.md, Part 3) assumes 75 kills an hour at every level. Today that can hold only at low levels.

`swbfo_balance hunt`'s first screen (E:\swbfo_balance\hunt) is too noisy by level to read a trend. Each level fights different kinds, and bots die often against creatures even at 10. It is the tool to calibrate with (Part 4), not the evidence for the problem.

## Part 2: the design

### One world curve

Every open-world NPC is meant to follow one growth curve, the one the game already grows mission foes, hunts and troops by:

> W(L) = (15 + L) / 25, the strength of a level-L NPC relative to a level-10 one (`level_growth(10, L)`)

The data already sits close to it: from 15 to 85, W rises x3.3. Creatures' health rises x3.8 and their bite x2.75; outlaws' health rises x3.

### The bonus

The owner: "just call it combat level, it goes off combat level, thsi is just the combat level system". It has no name of its own: it is part of what the combat level does, beside the level gap. In code, `combat_level_bonus`.

At combat level L it cancels the part of W that gear doesn't cover:

> G(L) = (1 + 0.01 L) / 1.1, gear's growth from level 10 (the Mk the level opens, smoothed; `gear_growth`)
>
> bonus(L) = max(1, W(L) / G(L)) (`combat_level_bonus`)

Against an NPC:
- **Damage dealt is times the bonus** (the attacker's level).
- **Damage taken is divided by it** (the victim's level).

| Level | 1 to 10 | 15 | 20 | 30 | 40 | 50 | 60 | 70 | 80 | 90 | 100 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Damage dealt | x1 | x1.15 | x1.28 | x1.52 | x1.73 | x1.91 | x2.06 | x2.20 | x2.32 | x2.43 | x2.53 |
| Damage taken | 100% | 87% | 78% | 66% | 58% | 52% | 48% | 45% | 43% | 41% | 40% |

With it, a fight against an NPC of your own level takes as long and costs the same share of your health at level 90 as at level 10 (the owner's pick: the same at every level). Overlevelled and underlevelled fights still differ by the level gap, as before.

- **It stacks by multiplying:** damage = raw x level gap x bonus, both inside `level_factor`.
- **Low levels are untouched (x1 to level 10).** The early game is what playtests tuned (bite factor, 2026-12-07; bug report 206's spits).
- **It runs to level 100**, as professions do. The experience rules count levels at most 90; this has no reason to.

### Whose level

| Who | Its level, for the bonus and the level gap |
|---|---|
| A player | the combat level (`combat_level`: the average of the held weapon's profession and the worn armor's), for damage dealt and taken alike |
| A companion | its owner's handling level (Creature Handler or Droid Operations, `handling_level`; 1 if unlicensed), what its Mk is held to |
| An NPC | its own level |

A companion used to fight at its owner's combat level, so a level-90 rifleman's untrained pet fought at 90. Now it fights at its handler's level, and its Mk (held to that level / 10) and its bonus rise together: a Mk IX companion with handling 90 fights level-90 NPCs as a Mk I one fights level-10 ones.

### Where it applies

- **Yes:** the open world, between a player or companion and an NPC (creatures, outlaws, troops, mission foes, quarries, bosses, encounter hazards and specials). It reaches what the level gap reaches (`level_factor`: an NPC with a level), with one test more: the other side must be a levelled NPC (`levelled_npc`: not a player, not a companion). NPC on NPC, neither.
- **Yes, instances (dungeons, heroics):** their foes are levelled (75 to 93) and their numbers are written down as assumptions to tune (DUNGEONS.md). Leaving them out would make them the only place where level-90 foes keep their full strength. They're retuned once with the bonus on (Part 4).
- **No:**
  - PvP of any kind, a companion against a player included;
  - queued matches (`conquest_`, already x1 for the level gap);
  - city battles' bots (not levelled NPCs: the level gap already skips them);
  - space.
- **No: damage by a share of health** (the Death Watch fumes' 8%, any percent hazard): it already scales.
- **Healing is untouched.** The bonus is damage reduction, not health. Doctors, medpacks, Second Wind and regeneration mean the same everywhere, and PvP health stays where Mk puts it.

### Outlaws onto the curve

Outlaws' guns didn't grow (Part 1), so with damage taken divided by the bonus a level-90 outlaw would do 41% of a level-10 one's share of your health. The owner: "grow with level otherwise they will hit like nothing later". Every levelled NPC's guns follow W outside matches, as creatures' bites already grow:

> gun damage = as before (x0.5 in the open world, x1 in instances) x W(level) past level 10 (`npc_gun_growth`)

At level 85, x4. With the bonus's divide by 2.4 and the player's x1.7 health, that comes out where level 10 is. Health stays as the data has it (already near W).

### Companions and Phase 6

Phase 6 (COMPANIONS.md, 5, Built) sizes species for PvP alone: a Mk X companion against a Mk X player, in matches and the open world's PvP. The bonus carries it against the wild.

### What players see

Written from the same functions the server uses, so a changed number changes the text (as `experience_help` does):
- **The character sheet** (Statistics tab, Character column): "Against NPCs: x2.43 dealt, 41% taken" under the combat level.
- **`/help combat`** (or `/help level`): the combat level, the level gap, the bonus with its numbers, outlaws' guns and where none of it applies, from core `combat_level_help` (`xp_help.h`). `/help` points to it.
- **The wiki** (built): a "How combat level works" guide (`#/combat`, in the Guides nav) from the same lines, a table by level (`combat_level_help_levels` and level 1: damage dealt, damage taken, NPC guns' growth) and the level gap's factor from -18 to +10, through the `combat` block of `swbfo_wiki_export` at each release (`derive.COMBAT`, `viewCombat` in wiki.js).

### What it leaves alone

- Mk's x1 to x2, grades, sockets, perks, every PvP number, matches and bots.
- The level gap and its experience rules.
- Kill experience. The bonus is what makes the time model's flat 75 kills an hour true at every level. It isn't a new source of experience.
- Creatures' stats and outlaws' health (apart from the audit below).

## Part 3: built (2026-12-23)

- **Core:**
  - `profession.h/.cpp`: `world_growth`, `gear_growth`, `combat_level_bonus` and their constants, beside `level_damage_factor`.
  - `GameServer::level_factor` (`server_professions.cpp`) multiplies in the bonus when a player or companion hits a levelled NPC and divides by it the other way. Every hit that had the level gap has it: `damage_npc`, `damage(Client&)`, and through them bites, spits, specials, hazards, bolts and companions' strikes.
  - `levelled_npc`; `fight_level` reads a companion's handling level; `npc_gun_growth` joins `npc_ranged_scale` in `fire_npc`.
- **Help:** `combat_level_help` (`xp_help.h/.cpp`), `/help combat` in chat.
- **Client:** `swbfo_net.cpp` adds `npc_bonus` to the player status (from the core function, no wire change); `hub_ui.gd` and `quest_screen.gd` show it.
- **Tests:** `profession_test`: the curve's values and shape, and a live level-90 character against a level-90 and an unlevelled NPC, both ways.
- No save data, wire format or protocol change.

## Part 4: calibration and audit (next)

- **`swbfo_balance hunt` on the VPS** (~/balance, nice 19; never this PC, never server data):
  - levels 10 to 90 in steps of 10, against creatures and against outlaws of the hunt's own level, before and after;
  - the target is a flat mean kill rate and a flat share of health lost a kill across levels;
  - the 15 in W and the 1.1 in G are the knobs, or a table by tens if one curve can't fit.
  - Per-archetype spreads (sabers vs guns against creatures) are XP_BALANCE.md's open question and stay separate.
- **A data audit:** an NPC type whose health or damage a second sits more than 1.5x off W at its level (against its planet's median) is listed for a look, in `swbfo_hub_audit` or a script beside it. The 20s band (median 1,050 health, above the 30s' 750) is the first such bump.
- **Dungeons:** each encounter run with a level-matched group of bots, and bosses' health retuned to their written fight lengths.

## Decisions (the owner, 2026-12-23)

1. **The same at every level:** an even-level fight against an NPC feels the same at 90 as at 10.
2. **One number from the combat level** for damage dealt and taken, not split by weapon and armor.
3. **Outlaws' guns grow with level:** "otherwise they will hit like nothing later".
4. **Companions use the handling level**, not their owner's combat level.
5. **Instances are included** and retuned.
6. **No new name:** "just call it combat level, it goes off combat level, thsi is just the combat level system".
