# Open-world scaling: a level bonus against NPCs

**Status: proposed (2026-12-23), for the owner's decisions at the end.** The owner's rule, given while companion progression was being built ([COMPANIONS.md](COMPANIONS.md), Decisions, 2026-12-23):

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

`swbfo_balance hunt`'s first screen (E:\swbfo_balance\hunt) is too noisy by level to read a trend. Each level fights different kinds, and bots die often against creatures even at 10. It is the tool to calibrate with (Part 5), not the evidence for the problem.

## Part 2: the proposal

### One world curve

Every open-world NPC is meant to follow one growth curve, the one the game already grows mission foes, hunts and troops by:

> W(L) = (15 + L) / 25, the strength of a level-L NPC relative to a level-10 one (`level_growth(10, L)`)

The data already sits close to it: from 15 to 85, W rises x3.3. Creatures' health rises x3.8 and their bite x2.75; outlaws' health rises x3.

### Veterancy (the bonus)

A character's **Veterancy** at level L cancels the part of W that gear doesn't cover:

> G(L) = (1 + 0.01 L) / 1.1, gear's growth from level 10 (the Mk the level opens, smoothed)
>
> V(L) = max(1, W(L) / G(L))

Against an NPC:
- **Damage dealt is x V** (the attacker's level).
- **Damage taken is ÷ V** (the victim's level).

| Level | 1 to 10 | 15 | 20 | 30 | 40 | 50 | 60 | 70 | 80 | 90 | 100 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| V: damage dealt | x1 | x1.15 | x1.28 | x1.52 | x1.73 | x1.91 | x2.06 | x2.20 | x2.32 | x2.43 | x2.53 |
| Damage taken | 100% | 87% | 78% | 66% | 58% | 52% | 48% | 45% | 43% | 41% | 40% |

With it, a fight against an NPC of your own level takes as long and costs the same share of your health at level 90 as at level 10. Overlevelled and underlevelled fights still differ by the level gap, as today.

- **It stacks by multiplying:** damage = raw x level gap x Veterancy. Neither replaces the other.
- **Low levels are untouched (x1 to level 10).** The early game is what playtests tuned (bite factor, 2026-12-07; bug report 206's spits).
- **It runs to level 100**, as professions do. The experience rules count levels at most 90; this has no reason to.

### Whose level

| Who | Damage dealt (x V) from | Damage taken (÷ V) from |
|---|---|---|
| A player, with a weapon | the weapon's profession (Pistoleer, Rifleman, Fencer, ...) | the worn armor's profession (none, light, medium or heavy: `for_armor`) |
| A player, with an ability, gadget, grenade or Force power | that ability's profession (Tactician, Commando, the Force, ...) | the same armor |
| A companion | its handling profession (Creature Handler or Droid Operations) | the same handling profession |

Splitting damage dealt and damage taken by weapon and armor follows how those professions already grow. Armor learns only from hits taken (XP_BALANCE.md, Part 10, decision 7), so a fighter who takes the hits gets the defence for it. A player who switches to a weapon of a low profession deals that profession's Veterancy, as they already fight at its combat level. Damage from no profession (a fall, a vehicle without one, a turret) gets x1.

### Where it applies

- **Yes:** the open world, between a player or companion and an NPC (creatures, outlaws, troops, mission foes, quarries, bosses, encounter hazards and specials). It reaches what the level gap reaches (`level_factor`: an NPC with a level), with one test more: the other side must be an NPC, not a player or companion.
- **Yes, instances (dungeons, heroics):** their foes are levelled (75 to 93) and their numbers are written down as assumptions to tune (DUNGEONS.md). Leaving them out would make them the only place where level-90 foes keep their full strength. They're retuned once with Veterancy on (Part 5).
- **No:**
  - PvP of any kind, a companion against a player included;
  - queued matches (`conquest_`, already x1 for the level gap);
  - city battles' bots (not levelled NPCs: the level gap already skips them);
  - space.
- **No: damage by a share of health** (the Death Watch fumes' 8%, any percent hazard): it already scales.
- **Healing is untouched.** Veterancy is damage reduction, not health. Doctors, medpacks, Second Wind and regeneration mean the same everywhere, and PvP health stays where Mk puts it.

### Outlaws onto the curve

Outlaws' guns don't grow (Part 1), so with damage taken ÷ V a level-90 outlaw would do 41% of a level-10 one's share of your health. Their guns follow W in the open world, as creatures' bites already do:

> open-world outlaw gun damage = x0.5 (as today) x max(1, W(level) / W(10))

At level 85, x4 on today's numbers. With Veterancy's ÷2.4 and the player's x1.7 health, that comes out where level 10 is. Health stays as the data has it (already near W).

### Companions

- A companion's Veterancy comes from its owner's handling level, both ways. Its Mk can't pass that level / 10 (Decision D), so its Mk and Veterancy rise together. A Mk IX companion with handling 90 fights level-90 NPCs as a Mk I one fights level-10 ones.
- **Proposed with it:** a companion's level gap also uses the handling level, in place of its owner's combat level (`fight_level`). Today a level-90 rifleman's untrained pet fights at level 90. Under this it fights at its handler's level, which is also what its Mk is held to.
- Phase 6 (COMPANIONS.md) can then size species for PvP alone: a Mk X companion against a Mk X player, in matches and the open world's PvP. Veterancy carries it against the wild.

### What players see

Generated from the same function the server uses, so a changed number changes the text (as `experience_help` does):
- **The profession screen:** each weapon, ability and handling profession shows "Against NPCs: +N% damage". Each armor profession shows "Against NPCs: N% less damage taken". Both at the current level, with the next tier's.
- **The character sheet:** the two numbers for the weapon in hand and the armor worn. A companion's detail view shows its own.
- **`/help veterancy`** and a wiki guide (`#/veterancy`): the rule, where it applies and doesn't, and the table above. Both come from a core `veterancy_help` and a `veterancy` block in `swbfo_wiki_export`, built at each release with the rest of the wiki.

### What it leaves alone

- Mk's x1 to x2, grades, sockets, perks, every PvP number, matches and bots.
- The level gap and its experience rules.
- Kill experience. Veterancy is what makes the time model's flat 75 kills an hour true at every level. It isn't a new source of experience.
- Creatures' stats and outlaws' health (apart from the audit below).

## Part 3: what it touches

- **Core:**
  - `profession.h/.cpp`: `world_growth(L)`, `veterancy(L)` and their constants, beside `level_damage_factor`.
  - `GameServer`:
    - `veterancy_dealt(attacker, victim)` and `veterancy_taken(attacker, victim)`, beside `level_factor`, with the tests in Part 2's Where.
    - Applied wherever `level_factor` is: `damage_npc`, `damage(Client&)`, creature bites and spits (`wildlife.cpp`), NPC specials and hazards (`server_npc_specials.cpp`), and companions' strikes (`server_specialists.cpp`).
    - The hit's profession comes from what the damage call already knows: the weapon, or the ability's or gadget's id. Where a call knows neither, it falls back to the combat level.
- **Outlaw guns:** the W factor joins `npc_ranged_scale` for bandits in the open world (`server.cpp`, where the 0.5 is applied).
- **Companions:** `fight_level` for a companion reads the handling level (if decided).
- **Client:** `godot/src/swbfo_net.cpp`, the profession screen, the character sheet and the companion detail view (`datapad_screen.gd`) show the numbers.
- **Help and wiki:** `veterancy_help` (core), `/help veterancy` (chat), the wiki export's block, `derive.py` and `build_wiki.py`.
- **Tests:**
  - `profession_test`: the curve's values, x1 to 10, the 100 end.
  - A live server:
    - a level-90 rifleman deals x2.43 to a level-90 creature and takes 41% of its bite;
    - the same hit is x1 against a player, in a match and from a percent hazard;
    - a companion's numbers come from its handling level.
  - `chat_test`: `/help veterancy`.
- No save data or wire format changes, unless the screens need a new field. Then the protocol version goes up.

## Part 4: build order

1. The curve, the server's two factors, the exclusions, tests.
2. Outlaw guns onto W.
3. Companions' level from handling (if decided).
4. Screens, `/help veterancy`, the wiki guide.
5. Calibration (Part 5).
6. Companion Phase 6, on top.

## Part 5: calibration and audit

- **`swbfo_balance hunt` on the VPS** (~/balance, nice 19; never this PC, never server data):
  - levels 10 to 90 in steps of 10, against creatures and against outlaws of the hunt's own level, before and after;
  - the target is a flat mean kill rate and a flat share of health lost a kill across levels;
  - the 15 in W and the 1.1 in G are the knobs, or a table by tens if one curve can't fit.
  - Per-archetype spreads (sabers vs guns against creatures) are XP_BALANCE.md's open question and stay separate.
- **A data audit:** an NPC type whose health or damage a second sits more than 1.5x off W at its level (against its planet's median) is listed for a look, in `swbfo_hub_audit` or a script beside it. The 20s band (median 1,050 health, above the 30s' 750) is the first such bump.
- **Dungeons:** each encounter run with a level-matched group of bots after step 1, and bosses' health retuned to their written fight lengths.

## Decisions for the owner

1. **Neutral at equal levels** (recommended): a level-90 fight against a level-90 NPC feels like level 10 against level 10, and growth shows as the level gap and gear. Or **players pull ahead a little**, e.g. V x1.1 at 90, so high levels feel stronger against the world.
2. **Split by weapon and armor** (recommended): damage dealt from the hit's profession, damage taken from the armor's. Or **one number from the combat level** for both: simpler, but a hard-hit armor profession earns nothing of its own.
3. **Outlaws' guns grow with level** (recommended), or outlaws stay as they are and become nearly harmless at high levels.
4. **A companion's level gap from its handling level** (recommended), or from its owner's combat level as today.
5. **Instances included and retuned** (recommended), or left out at their written numbers.
6. **The name:** Veterancy (recommended), Prowess or Field Experience.
