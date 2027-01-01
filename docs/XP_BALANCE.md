# Experience balance: time to level 100

**Status: proposal, revised 2026-12-22 after the owner's notes; every decision taken (Part 10); nothing built.** The owner asked for an audit of experience against time to level 100:

- Old School RuneScape (OSRS) as the reference for how long one skill should take to max.
- A curve where the last few levels are half the work, as OSRS's "92 is halfway to 99".
- Grinds that human players find but simulations miss.
- Passive professions slower than active ones, with Entertainer the slowest.
- The Legacy never out-levelling its own content.
- Mission terminals scaled by the profession's own level, the location and the enemies to defeat, instead of combat level.

The owner's notes on the first draft (2026-12-22) are now rules here:

- **The Legacy errs on the side of not enough.** Tatooine's parts may carry a player; later parts should need a little extra. No quest's experience goes up, the Legacy's included, just to spare a grind: grind is good, only not too early.
- **Levels follow the bands agreed when the Legacy was ported** (docs/LEGACY.md) and the levels of the NPCs actually placed in the world.
- **Specialist professions earn through effective use in a fight and through terminals.** Effective use pays a lot, battles included. Terminal jobs pay steadily but are never a quick way to max.
- **Armor keeps learning only from hits taken.** A sniper who's never hit learns little armor; how fast each grows depends on how you fight. This doc rebalances that system and doesn't replace it.
- **Content always gives some experience:** being over-levelled cuts it to 10% of the full amount at most.

The numbers come from:

- the data: every spawn file, quest file, schematic and ability;
- the code paths that grant experience: `earn_profession_xp` and its callers;
- the live server's journal: how fast real players finish missions and how they do in battles;
- a time model (Part 3).

Every hour figure is an estimate for a human player. Part 9 says how to check them once built. Part 10 lists the owner's decisions.

## Part 1: findings

1. **Every profession maxes in hours today, not weeks.** On today's curve (661,320 experience to 100), honest play maxes most professions in 4 to 20 hours, and loops (Part 6) take minutes to 2 hours. Only three paths are slow:
   - queued battles: about 100 hours for a weapon;
   - armor from the open world alone: about 500 hours;
   - Pilot from riding alone: about 115 hours.
2. **The curve has the wrong shape for the goal.** Each level costs 800 + 120 per level, so the halfway point is level 69. OSRS's is 92 of 99.
3. **Missions out-earn everything by about 10 times,** because their experience is multiplied by Pace (x8) and kills aren't. The live journal shows a player clearing a stack of lair and camp missions every 1 to 3 minutes (six in 7.5 minutes at one point). At that rate a weapon reaches 100 in about 3 hours.
4. **Abilities used in queued battles earn 31% of what they earn in the open world.** Battle experience is multiplied by BattlePace (x2.5), the open world's by Pace (x8) (`profession_xp_due`). So a Doctor's heals, a Squad Leader's orders and a Bounty Hunter's darts are worth least where they matter most.
5. **The Legacy out-levels itself today.** With one weapon throughout, its quests and the kills they ask for come to about 610,000 weapon experience:
   - at the end of Naboo (quests at levels 22 to 30): weapon 53, combat level 40;
   - at the end (quests up to 65): weapon 95, combat level 79.
6. **Tatooine has nothing natural above level 12.** Its placed lairs and camps run from level 0 to 12; half are level 2 or lower. The Legacy keeps players on Tatooine until about level 22 (part 1 to 14, Jabba's Theme Park 18 to 22, part 2 14 to 22), and the 2026-12-06 decision says Tatooine runs to 25. Between 12 and 22, only the Legacy's own foes are at a player's level there. Part 5 has the full table.
7. **Content tops out at level 90.** Placed foes reach 90 (Dathomir), named bosses 82 and dungeons 85 to 93. So levels 90 to 100, which are 60% of the proposed curve's experience, are earned on content at or below 90. The level-gap rule (4.2) has to allow for that.
8. **Endgame quests and dungeons break the tail.**
   - The non-Legacy planet quests at levels 60 to 90 give 1.41 million experience, about 706,000 each to weapon and armor, more than the whole curve.
   - Dungeon quests are repeatable with no lockout. One Corellian Corvette run gives 80,000, about four levels of weapon and armor at level 80.
9. **Free loops exist.** Each of these is bounded only by a cooldown:
   - Sample DNA on the same creature, every 5 s;
   - free Master Dyer dyeing;
   - re-slicing the same item;
   - tame then release; register then release;
   - refitting the same droid.

   A bazaar sale pays price/10 with no cap, so two players can wash-trade a million credits into a full Merchant.
10. **Many abilities pay full experience with no effect.** Rally alone in town, Supply Drop, Strike, Smoke Screen, Getaway, Cloak, Evasive, Afterburner and Flares all do, and so does a powerup dispenser every 5 s. Pressed on cooldown, they level a profession in 10 to 15 hours.
11. **Mission levels come from combat level.**
    - Every job's enemies are set to the taker's combat level for damage only; their health and weapons come from the planet's archetypes.
    - Faction jobs take their tier from combat level.
    - A general mission has no upper level bound.
    - Only the Ranger's hunt already scales the way the owner wants.
12. **The experience plumbing is tangled** (Part 7):
    - Five multipliers apply on different paths.
    - Displayed rewards aren't granted rewards.
    - Faction jobs pay the held weapon only, against their comment.
    - The datapad still reads the old curve (Base 100, +15 a level), so it shows wrong levels today.

## Part 2: OSRS as the reference

Sources: OSRS Wiki experience table and training pages; Wise Old Man's main-account efficiency rates (the hours are computed from their per-bracket rates). Typical players take about twice the efficient times.

| Kind of skill | Efficient hours to 99 | Low-attention hours to 99 | Examples |
|---|---|---|---|
| Combat | 30 to 60 (with Slayer's bonus) | 100+ | Attack 61, Strength 47, Ranged 46 |
| Gathering, agility | 63 to 160 | 150 to 330 | Woodcutting 63/150, Mining 118/250+, Fishing 100/330, Agility 158/210, Runecraft 148/190 |
| Buyable (gold buys speed) | 7 to 30 | 45 to 170 | Construction 13, Herblore 23, Crafting 30, Cooking 15, Magic (alching) 165 AFK |
| Calendar-bound | 8 active hours | 3 to 4 months | Farming |

- **The curve:** each level costs about 10% more than the last; the cost doubles every 7 levels. Level 92 is 6,517,253 experience, exactly half of 99's 13,034,431. Level 50 is under 1% of 99.
- **Activity against attention:**
  - A gathering skill's click-intensive method is typically 2 to 3.5 times its AFK method (Woodcutting 2.5x, Fishing 2.6 to 3.1x, Mining 2x, Thieving 2.5x).
  - Skills with consumables run 4 to 7x faster with gold.
  - Agility, Runecraft, Hunter and Slayer have almost no gap.
- **Maxing:** about 1,000 to 1,100 efficient hours for all 23 skills; 1,500 to 5,000 for typical players.
- **Time against experience:** OSRS rates rise with level (better methods unlock), so in hours the halfway point comes earlier than 92, about level 88 to 90 for a gathering skill.
- **Low content gets trivial naturally:** a low-level method's experience is too small to matter on the steep curve. That is why this proposal can keep the level-gap rule (4.2) mild, with a floor.

## Part 3: the proposed curve

Experience from level L to L+1:

**step(L) = 500 + 16 L² + 2^((L − 18) / 4)**

- **Total to 100:** 13,140,597, each step rounded to a whole point (OSRS's 99 is 13,034,431).
- **Halfway:** level 93 is 50.2%. That is exactly OSRS's 92-to-99 on a 100-level scale: the last 7 levels are half the experience.
- **Early levels cost what they do now:**
  - Level 10 to 11 costs 2,100 (1,880 today); level 15, 4,101 (2,480).
  - The squared term carries the middle; the doubling term (every 4 levels) carries the tail.
  - 11% of the experience is in levels 1 to 65, against 3% on a pure OSRS curve, so the Legacy and the planets up to Lok still take real time.
- **The last level:** 99 to 100 is 10.7% of the total (OSRS's 98 to 99 is 9.4%).

| Level | Step to next | Total at level | Share | Today: step / total |
|---|---|---|---|---|
| 10 | 2,100 | 9,060 | 0.1% | 1,880 / 11,520 |
| 20 | 6,901 | 49,026 | 0.4% | 3,080 / 35,720 |
| 30 | 14,908 | 151,421 | 1.2% | 4,280 / 71,920 |
| 40 | 26,145 | 348,378 | 2.7% | 5,480 / 120,120 |
| 50 | 40,756 | 672,652 | 5.1% | 6,680 / 180,320 |
| 60 | 59,548 | 1,160,513 | 8.8% | 7,880 / 252,520 |
| 65 | 71,544 | 1,481,242 | 11.3% | 8,480 / 293,120 |
| 70 | 87,092 | 1,868,115 | 14.2% | 9,080 / 336,720 |
| 80 | 149,241 | 2,964,099 | 22.6% | 10,280 / 432,920 |
| 85 | 226,318 | 3,842,283 | 29.2% | 10,880 / 485,520 |
| 90 | 392,244 | 5,253,425 | 40.0% | 11,480 / 541,120 |
| 93 | 579,756 | 6,597,061 | 50.2% | 11,840 / 575,920 |
| 95 | 768,387 | 7,842,981 | 59.7% | 12,080 / 599,720 |
| 99 | 1,404,290 | 11,736,307 | 89.3% | 12,560 / 648,760 |

**Why 13 million and not a rescaled 661,000:**

- Today's open-world kill experience (about 0.45 per point of the foe's health, doubled on 2026-12-20) already lands a weapon at OSRS-like hours with this total (Part 4).
- The late-game quest and dungeon lump sums become a normal share instead of the whole curve.
- The Legacy's experience lands near its levels (Part 5).

Fewer numbers have to move.

**In hours, the halfway point is level 91 or 92** for open-world and mission play, whose experience per kill grows with level. For flat-rate sources it's level 93. That is the same relationship as OSRS's.

**What "half the experience" means on this curve:** about 4 levels at the top, one doubling. A profession that earns half of another's lags it by about 4 levels at 100 and takes about twice as long to finish. This matters for every split: assists, companions and groups (4.6).

**Saved characters keep their levels:** each profession's experience is mapped to the same level and the same fraction of it on the new curve, as schema 11 did for the 8x lengthening.

### The time model

- **Hours to 100** = the sum over levels of step(L) / (experience per hour at level L).
- **u, the unit used throughout:** one level-appropriate planet kill, after planet foes' `Xp` goes up x1.3 (Part 8): u(L) = 1.3 x (28 + 8.3 L).
  - L stops at 90, the top of the game's content (finding 7).
  - One u an hour for 100 levels is about 15,000 hours; 75 u an hour is about 200 hours, 100 about 150, 150 about 100.
- **Open-world foes:** across every planet's non-boss types, experience per kill fits 28 + 8.3 L and health fits 35 + 19.6 L.
- **Human pace, typical:** 75 kills an hour. This includes travel, looting, selling, healing, deaths and finding spawns.
- **Human pace, efficient:** 150 kills an hour, camping a camp's respawns. A solo player sees respawns 3x slower: `respawn_scale` = 4 / players nearby, capped at 3.
- **Missions:** 12 an hour typical and 30 chained. The journal shows the admin chaining 1 to 3 minutes apart and another player 15 to 25 minutes apart.
- **Battles:**
  - A human's median line in the live journal is about 5 kills, under 1 capture, and 4 to 14 deaths, so about 3,200 damage taken.
  - About 4.3 battles an hour, queues included.
- **Damage taken in the open world:** about 0.6 x (15 + 0.6 L) x 3 per kill for a typical mid-range fighter. A frontliner (melee, shotgun, heavy weapons, tanking) takes about twice that; a rifleman at range 0.4x; a sniper 0.1x.

## Part 4: rules for every profession

### 4.1 One scale: the number written is the number granted

- **Bake the multipliers in.** Pace (x8), BattlePace (x2.5) and Pilot's x5 move into the data and the constants once, so a quest's `Xp`, a schematic's `BaseXP` and an ability's `XP` are what the player gets. Then remove `xp_pace`, `battle_pace` and `battle_pilot_factor`.
- **Abilities pay the same in a battle as in the open world** (finding 4).
- **Show what is granted, split by profession.** Mission and quest rewards show "+1,200 Rifles, +1,200 Medium Armor", not today's raw pre-Pace "140 XP".

### 4.2 Level gap: content far below a profession pays less, never less than 10%

The owner's rule: being over-levelled can cut experience to 10% of the full amount, never lower. Content always gives something.

- **What counts as the content's level:**
  - a foe's level (for kills, assists and armor hits);
  - a quest's or mission's level;
  - a schematic's required level;
  - an ability's target's level;
  - a sampled or harvested creature's level.
- **The rule:**
  - Full experience until the receiving profession is more than 5 levels above the content.
  - Then 10% less for each further level: 90% at 6 above, 50% at 10.
  - The floor is 10%, reached at 14 above.
- **The profession's level counts as at most 90,** the top of the game's content. Without this, levels 95 to 100 (40% of all experience) would earn reduced experience from every foe in the game. A level-99 player fighting level-85 foes on Dathomir or in a dungeon earns full experience.
- **Repeats and loops pay the same 10% floor rather than nothing:** re-slicing the same item, taming a kind you've tamed, re-registering a droid, re-fitting a module, salvaging your own craft (Part 8). The exception is an action that does nothing at all (4.5). The floor applies to content you did, and those did nothing.
- **Exempt:** queued battles (no content level) and gathering (concentration is its difficulty).
- **Why it's mild:** the curve already makes low content worth little at high levels, as in OSRS. The rule mostly matters for quest and mission lump sums, and it stops a level-100 Bounty Hunter on Tatooine from earning more than Tatooine wages.

### 4.3 Armor learns from hits taken, rebalanced

Armor keeps learning only from damage taken, plus its half of quests, missions and battle results, as now. A sniper in the hills who's never hit learns little armor; a frontliner's armor keeps pace with their weapon.

**Today's numbers are too small for the new curve:**

- Out in the world, armor earns 1 experience per 5 points of damage taken, unpaced. At level 50 that's about 16 per kill, against the weapon's 440.
- So pure open-world play takes about 500 hours on today's curve. Armor kept up only through missions' x8 (Part 1).

**Proposed:**

1. **Open world: 6 experience per point of damage taken** (30x today; the owner's figure), still counted before mitigation so Unarmored levels as fast as Heavy.
2. **Each enemy can teach your armor at most what killing it gives** (its kill experience, over its life). Without a cap, standing among four creatures with a healer would earn about 2.4 million an hour. With it, a tank who never kills gets each enemy's worth once, until it dies and respawns.
3. **Battles: one level-appropriate kill's experience (1 u) for every 300 points of damage taken.** A life's hits count only if you hit an enemy during that life, so feeding deaths teaches nothing.
4. **Half of every quest's, mission's and battle result's experience,** as now.
5. **Group tanking pays.** In a group, the kill's experience is split, but each enemy can still teach the tank's armor its full worth. So a tank's armor grows faster than their weapon, and a sniper's weapon faster than their armor.

**Result, hours to 100 on the new curve:**

| How you fight | Open world | Lair missions | Battles | A mix (40% world, 40% missions, 20% battles) |
|---|---|---|---|---|
| Frontline (2x damage taken) | 201 (the weapon's pace) | 172 | 171 | 182 (the weapon's pace) |
| Typical mid-range | 260 | 215 | 217 | 231 (1.3x the weapon) |
| Rifleman at range (0.4x) | 646 | 442 | 323 | 466 |
| Sniper (0.1x) | about 2,600 | 950 | 429 | about 960, mostly from quest and mission shares |

The battle column assumes this much damage taken per battle:

| How you fight | Damage taken per battle |
|---|---|
| Typical (the journal's median) | 3,200 |
| Frontline | 4,500 |
| At range | 1,600 |
| Sniping | 800 |

Every weapon a player levels feeds the same armor, so a typical player's armor finishes before their second weapon.

### 4.4 Missions: the profession's level, the place, the enemies

#### Level bands

Three sources set the bands, and they agree except on Tatooine:

- **The Legacy's bands** (agreed when it was ported, docs/LEGACY.md);
- **Each planet's range** (decided 2026-12-06);
- **The NPCs actually placed:** every lair's members and den and every camp's members, counted from the spawn files.

| Planet | Legacy band | Planet range (2026-12-06) | Placed NPCs: range (middle half) | Mission band |
|---|---|---|---|---|
| Tatooine | 1 to 22 (parts 1 and 2, Jabba's Theme Park) | 1 to 25 | 0 to 12 (0 to 2); lairs and camps at 13 to 25 added 2026-12-23 (Part 9, step 7) | 1 to 25 |
| Naboo | 22 to 30 (parts 3 to 5) | 15 to 30 | 15 to 30 (17 to 22) | 15 to 30 |
| Corellia | 30 to 39 (parts 6 to 12) | 30 to 40 | 30 to 40 (31 to 36) | 30 to 40 |
| Talus | 40 to 43 (13 to 16) | 40 to 45 | 40 to 45 (41 to 43) | 40 to 45 |
| Rori | 45 to 54 (17) | 45 to 55 | 45 to 55 (46 to 52) | 45 to 55 |
| Lok | 65 (18) | 60 to 70 | 60 to 70 (61 to 66) | 60 to 70 |
| Dantooine | | 60 to 75 | 60 to 75 (62 to 71) | 60 to 75 |
| Endor | | 70 to 80 | 70 to 80 (73 to 76) | 70 to 80 |
| Yavin 4 | | 70 to 80 | 70 to 80 (71 to 76) | 70 to 80 |
| Dathomir | | 75 to 90 | 75 to 90 (77 to 82) | 75 to 90 |

- **Naboo's natural foes start at 15**, below where the Legacy arrives (22). That gives a second route through 15 to 22 for anyone who leaves Tatooine early, and needs no change.
- **Nothing is placed between 55 and 60.** Players there fight Rori's top (55) or Lok's bottom (60).

#### The frame

The same frame applies to every terminal (each profession's own section says what it means there):

1. **The mission's level** = the paying profession's level, clamped into the location's mission band. General and faction jobs pay the loadout's weapon and armor, so they use the band and the site's own level. A terminal offers a spread: one job 5 below, one at the level and one 3 above, as Galaxies' terminals listed difficulties.
2. **Enemies are grown to it.** Spawned marks, gangs, squads, guards and pirates are planet types grown to the mission's level with `level_growth` (health, damage and experience), as `spawn_quarry` already does for hunts. Today they're set to the taker's combat level for damage only, so a "level 80" mark on Tatooine has tier-1 health.
3. **Experience comes from what must be defeated.**
   - A job pays its profession a multiple of the experience of the enemies it requires, on top of those kills' own experience to the weapon and armor.
   - Non-combat jobs pay from what they demand instead (concentration, units, schematic level, audience).
   - The multiples are set so that **terminal jobs alone take about 1.75x a profession's target**: a steady way to level, never a quick one (4.5).
4. **Distance pays by time, assuming a mount.** Today's per-metre pay assumes walking; a speeder covers 300 m in 12 s.
5. **Offers are fixed per terminal per 10 minutes,** as general missions already are. Today every job terminal re-rolls on every open, which is how players find the shortest jobs.
6. **No stacking of the same work:** one dispatch or supply run per destination terminal, and one recon per site.

### 4.5 Specialist professions: effective use pays well, terminals pay steadily

**Who this covers:** Doctor, Squad Leader, Tactician, Pilot, Bounty Hunter, Smuggler, Ranger, the Force, the companion professions and, to an extent, Heavy Weapons and Melee.

None of them is meant to be leveled only at a terminal. They can't be leveled only in combat either, because their chances are limited:

- cooldowns;
- allies who need healing or orders;
- enemies in reach;
- a player who is mostly fighting with a weapon.

So:

- **Effective use pays a lot for each use,** and the same in a battle as in the open world (4.1).
- **Terminal jobs pay steadily but slower:** alone, about 1.75x a profession's target.
- **Effective use alone takes about 1.25 to 1.5x the target,** because of the limited chances.
- **The fastest way is both.**
- **What doesn't happen pays nothing:** an ability that lands on nobody, an order with no ally in combat, a smoke screen with no enemy near.

Experience for effective use on an enemy is in u of the enemy's level (the level-gap rule applies). In a queued battle, and on a bot anywhere, it's in u of the user's own level in the profession, with no gap, as a battle's kill is: a battle has no content level (4.2), and a bot has no professions, so its combat level is 1 whatever it fights like (admin report 285, 2026-12-25: a Doctor of 30 darting a battle's bot got 3, u at level 1 cut to the gap's tenth; then 312, and 625 since request 335 doubled a Doctor's heals). Support uses (heals, revives, cleanses, orders and buffs, heal auras, supplies taken, a companion's repair or overcharge) always pay in u of the user's own level in the profession, with no gap, whoever they reach, ally or yourself (the owner, 2026-12-25, after admin report 288: "i never intended combat level differential to effect healing exp"). Until then they paid in u of the ally's combat level, gapped against the user's profession level, and on yourself your own combat level: a Doctor of 30 at combat level 14 got 5 for a self-heal of about 13% of a bar (the gap's tenth of u at 14, halved), and about 10 for the same heal on an ally of 14; then 96 and 193, whatever the ally's level, and 192 and 386 since request 335.

| Use | Experience |
|---|---|
| A damaging, slowing or debuffing ability that lands on an enemy in a fight | 1 u per enemy, up to 4 a use; each enemy pays a given ability once per 30 s |
| A kill by the ability itself (grenade, mine, strike, trap, saber throw) | The kill's experience, to the ability's profession |
| Healing an ally in combat (hurt or fired within 10 s) | 4 u per full health bar healed; a Doctor's heals 8 u (the owner, 2026-12-28, request 335: "double doctoring exp from active abilities"); self-heals half (the owner's call: a quarter 2026-12-21, half 2026-12-23) |
| An order or buff reaching an ally in combat | 0.5 u per ally, up to 6; half of that on yourself in a fight too (bug report 249, 2026-12-23) |
| A supply or powerup pickup taken by an ally | 0.75 u per pickup (half of that if taken by yourself) |
| Detection (probes, Track, Motion Sensor) | 0.25 u per enemy found that the last use didn't find, up to 4 |
| An escape or defence that breaks an enemy's aim, sight or lock, or is used while under fire (Smoke, Getaway, Evasive, Flares, Cloak) | 1 u, once per 30 s |
| Repairs to an ally's droid, vehicle or ship in combat | 2 u per full hull bar restored |

The Force pays half these amounts, because its powers' cooldowns are under a second (Push's is 0.5 s).

### 4.6 Shares, groups and assists on a steep curve

On this curve "half" is 4 levels behind at 100, not 50 levels.

- **Assists:** keep their half.
- **Companions (Creature Handler, Droid Operations):** their share goes from 0.5 to 0.6 (Part 8).
- **Optional group bonus:** +10% per member past the first (up to +30%) before the split. A group of four would then roughly break even with soloing. Today's even split, with 3x faster respawns for four players, gives each member about 0.75 of solo.

## Part 5: the Legacy

### Where it stands

Today the Legacy's experience is a fifth of the guide's. The 2026-12-20 doubling left out its quests and foes, but its steps also send players after doubled planet types (Naboo's maulers).

The table assumes:

- every part done with one weapon and one armor;
- the kills its steps ask for;
- one branch of each choice (241 of 255 quests);
- Jabba's Theme Park between parts 1 and 2.

Each cell is the combat level at the end of the part. The proposed columns use the new curve and armor's hit rules (4.3), with planet foes x1.3 and the Legacy's own foes unchanged.

| Part | Agreed band | Its quests (median) | Today | Proposed, Legacy XP as is | x0.8 from Naboo on | **x0.7 from Naboo on (decided)** |
|---|---|---|---|---|---|---|
| 1 Tatooine | 1 to 14 | 1 to 14 (5) | 8 | 11 | 11 | **11** |
| Jabba's Theme Park | 18 to 22 | 18 to 20 (19) | 16 | 18 | 18 | **18** |
| 2 Tatooine | 14 to 22 | 14 to 22 (17) | 20 | 21 | 21 | **21** |
| 3 Naboo | 22 to 30 | 22 to 27 (25) | 30 | 28 | 27 | **26** |
| 5 Naboo | 22 to 30 | 26 to 30 (28) | 40 | 33 | 32 | **30** |
| 6 Corellia | 30 to 39 | 30 to 33 (31) | 44 | 34 | 32 | **32** |
| 8 Corellia | 30 to 39 | 34 to 37 (36) | 50 | 36 | 34 | **34** |
| 12 Corellia | 30 to 39 | 39 to 41 (39) | 60 | 41 | 38 | **37** |
| 13 Talus | 40 to 43 | 40 (40) | 62 | 42 | 39 | **38** |
| 16 Talus | 40 to 43 | 43 (43) | 68 | 44 | 42 | **40** |
| 17 Rori | 45 to 54 | 45 to 54 (51) | 76 | 46 | 44 | **42** |
| 18 Lok | 65 | 54 to 65 (65) | 79 | 48 | 45 | **43** |

**What the columns show:**

- **Today:** the Legacy over-levels by 12 to 25 combat levels from Naboo on, and the weapon by 25 to 40.
- **The new curve with the Legacy's experience as is:** Tatooine is right. A player ends part 2 at 21 and arrives on Naboo, whose first quests are 22. But from Naboo to Talus the Legacy alone runs 1 to 5 levels ahead of its quests: a player arrives on Corellia (30) at 33 and on Talus (40) at 41. That is "enough on its own", which the owner doesn't want.
- **x0.7 from part 3 (Naboo) on:**
  - Naboo still carries itself: a player arrives on Corellia at 30, its first quests' level.
  - From Corellia on, players fall a little behind: 2 levels by the end of Corellia, 3 entering Talus, 5 entering Rori.
  - Planet quests, missions and grinding make that up, which is the "do a little bit" the owner asked for.
- **Weapon and armor stay level with each other.** The Legacy is mostly quest experience, which splits evenly, and its fights are mostly at low levels, where each enemy's hits reach their cap.

**Rori and Lok fall well behind,** and no quest is raised to change that:

- The original jumps from Rori's 54 to Lok's 65 in six quests.
- Rori's planet quests and foes (45 to 55) and Lok's (60 to 70), with missions, close the gap.
- By then grinding is expected.

### Proposal

1. **Raise no quest's experience,** the Legacy's included. The first draft's Rori x2 and Lok x3 are dropped.
2. **Trim the Legacy's quest experience and its own foes' experience to 70% from part 3 (Naboo) on** (the owner's choice). Tatooine and Jabba's Theme Park stay as they are.
3. **The level-gap rule (4.2) is the backstop.** A player who also does missions, battles or planet quests gets less from Legacy quests once more than 5 levels above them, down to the 10% floor.
4. **Tatooine gets natural lairs and camps at levels 12 to 25** (the owner's choice, as the 2026-12-06 decision already called for), so part 2's players have something at their level there besides the Legacy's own foes.
   - Until then, Tatooine's spawned mission enemies (bounty marks, contraband pirates, wreck guards, hunts) can be grown up to 25 (4.4).
   - That gives part 2's players something at their level there.
5. **Leave the Getting Started questline's numbers as they are.** It sits at levels 1 to 4, where the curve hardly changes.

## Part 6: grinds humans find that simulations miss

None of these appear in `swbfo_balance`, which plays queued battles with bots. Each needs a person who reads a terminal, plans a route or brings a friend.

| Grind | How | Today | Fix (section) |
|---|---|---|---|
| Sample DNA on one creature | `sample_dna` checks reach and the case (100 samples), not whether that creature was sampled; discarding is free | About 460,000 to 920,000 Bio-Engineer experience an hour | Enforce the owner's rule: each creature once per player (Part 8) |
| Mission chains | General missions for every lair and camp 300 to 3,000 m out, no upper level bound, re-offered once done | About 10x grinding (Pace x8); the journal shows 6 in 7.5 minutes | Pay a quarter of the enemies' experience (4.4); level-gap rule (4.2) |
| Terminal re-rolling | Every open re-rolls job offers | The shortest recon and dispatch sites (Bestine's imperial terminals are 309 m apart: a dispatch inside one town) | Offers per 10-minute window; dispatches to another town (4.4) |
| Dispatch and supply stacking | Many jobs to the same terminal, one trip | 25 x (160 + 40 x tier) x 8 to the held weapon per trip | One per destination (4.4) |
| Gigs together | Re-rolling until two or three gigs fall at the same or neighbouring venues, then one song finishes them (25 at one venue would take 50+ re-opens, which isn't realistic) | A few times 3,200 per song | Offers per 10-minute window (4.4); gigs need an audience (Part 8) |
| AFK tanking | Standing among enemies with a healer | Small today, but it would be the fastest armor method once armor pays more per hit | Each enemy teaches armor at most its kill experience (4.3) |
| Spawn camping | Sit at a camp and kill each respawn | 120 to 200 kills an hour solo, despite the 3x solo respawn | Accepted: it's the efficient method, about 2x typical, as OSRS's ratio |
| Two-friend loops | PvP bounty opt-in cycling; Merchant wash trades; mutual heals; city move-in alts | Up to a full profession per trade (Merchant) | Per-target cooldowns and value caps (Part 8) |
| Free loops | Master Dyer; re-slice; tame / release; register / release; refit | Tailor 45 to 100 in about an hour | First time full, repeats the 10% floor (4.2, Part 8) |
| Cooldown pressing | Abilities with unconditional experience, in town | Squad Leader about 50,000 an hour, Pilot 57,600, Tactician 57,600 | Effective use only (4.5) |
| Two-spot shuffle | Survey alternates two sites 25 m apart forever, no depletion | Near-AFK gathering | Site depletion (Part 8) |
| Entertainer taper reset | Pressing Perform again restarts the taper | 17,000 to 26,000 an hour solo in an empty room | Experience from Inspiration delivered (Part 8) |
| Bought, not made | Crafting orders and supply runs accept bought or looted items | Order experience without crafting | Crafter's stamp on the item (Part 8) |
| Craft then salvage | Craft, salvage for half the materials and salvage experience, craft again | About 2x crafting experience per gathered unit, plus salvage experience | Your own crafts salvage at the 10% floor (Part 8) |
| Plain crafts out-salvage focus | A focused craft salvages for a plain one's yield, so the loop above gives back half of a plain craft's materials but a twentieth of a 100% focus craft's | Plain crafts and salvage: about 2x crafting experience per gathered unit; 100% focus crafts: about 1.05x | Accepted (the owner, 2027-01-01: "no, thats where the downside is"): salvage keeps a plain craft's yield whatever the focus, so losing the extra materials is the price of experimenting. Crafting experience itself is per material at any focus (Part 8, Crafting) |
| Dungeon repeats | Repeatable quests, no lockout (the owner's call) | 80,000 a Corvette run | Keep no lockout; size a run's pay to time (Part 8) |
| AFK in battles | The outcome pays even with no participation | 625 routed per battle today | Outcome needs participation (Part 8) |

**Human overhead the model includes and a bot wouldn't feel:**

- full inventories and vendor trips;
- deaths and the clone bay;
- healing downtime;
- finding spawns and competing with other players for them;
- battle queue times (which depend on population);
- quest-step confusion;
- social time.

It is why "typical" is about half of "efficient" throughout.

## Part 7: tangles and dead ends

1. **Five paces.**
   - Kills, hits and quests are unpaced.
   - Missions, crafting, gathering, abilities, Merchant, Politician and riding are x8.
   - A battle is x2.5 at the hub, and Pilot's is x5 on top.
   - The 2026-12-20 doubling skipped the Legacy; the 2026-12-21 halving hit crafting and dyeing only.
   - The ini comment explaining it is 15 lines.

   **Fix:** 4.1.
2. **Abilities in battles are paid at x2.5, not x8** (`profession_xp_due`'s `battle ? battle_pace() : xp_pace()`), so specialists earn 31% in battles. **Fix:** 4.1.
3. **Shown is not granted.** A mission shows `reward.experience` raw (`server_quests.cpp`, `info.experience`), before x8 and before the weapon/armor split. **Fix:** 4.1.
4. **Faction jobs pay one profession.** `pay_job`'s comment says "experience to the loadout's professions (a quest's way)". The code calls `award_xp`, which pays only `credit_profession`: the held weapon's, or Pilot's from a vehicle. General missions split weapon and armor. **Fix:** route faction jobs like general missions (4.4).
5. **The datapad reads the old curve** (`game/scenes/specialist_ui.gd`: `CURVE_BASE := 100`, `CURVE_PER_LEVEL := 15`). Its levels and the bazaar's Merchant level are wrong today: level 25 shows as about 77. **Fix now,** independent of this proposal: read the curve from the store or have the server send levels.
6. **`characters.experience` is a display-only counter.** It adds raw kills, faction jobs and battle rewards, even when they reach no profession (unlicensed, or the Force before it opens). Only the Statistics tab shows it. **Fix:** drop it, or make it the sum of profession experience.
7. **Experience for an unlicensed profession is silently dropped** (`profession_xp_due` returns `nullopt`). **Fix:** a one-time notice per profession: "Learn the Surveying licence at a trainer to earn its experience".
8. **`earn_xp_anywhere` (cities) re-implements pace and perks** without Studious, the Unlock gate or the quest event. **Fix:** one function for online and offline.
9. **Hosted or test battle servers with a store apply Pace x8, not BattlePace x2.5,** and Pilot x5 directly. Live battles are right; scripted solo checks over-pay. **Fix:** goes away with 4.1.
10. **Job formulas are scattered.**
    - Tiers (1 + level / 25) are written six times in `offer_jobs`, and rewards are inline.
    - `job_reward`'s table in `specialist.cpp` has a `track` row that nothing uses (hunts are paid with the bounty mark's formula).

    **Fix:** one mission-level and reward function per job kind (4.4).
11. **Contraband's offer tier is fixed at 1,** while its ambush tier is computed from Smuggler level when the ambush springs. **Fix:** 4.4.
12. **Job-spawned enemies show a level they don't have** (combat level for damage, the planet's archetype for health and weapons). **Fix:** 4.4, step 2.
13. **Gig audiences count listeners whose Inspiration is already full,** and gigs need no audience. **Fix:** Entertainer (Part 8).
14. **Bio-Engineer samples aren't tied to the creature.** The owner's rule is one sample per creature; nothing records which creatures a player has sampled. **Fix:** Part 8.

## Part 8: profession by profession

Each profession has:

- **Activity:** its place on the scale from most active to most passive, and its targets in hours to 100: typical / efficient / low attention.
- **Today:** its sources and hours on today's curve, and what's wrong.
- **Proposal:** the changes, and hours on the new curve.
- **Mission terminal:** today's scaling and the proposed scaling.
- **Channels** (specialists, 4.5): how long effective use alone, terminals alone and both together take.

**The activity scale:**

| Class | Professions | Typical target |
|---|---|---|
| A. Active combat, danger | weapons, Force, Bounty Hunter, Smuggler | 180 h |
| B. Active support and command | Doctor, Squad Leader, Pilot, Tactician, Ranger | 200 h |
| C. Companion command (part passive) | Creature Handler, Droid Operations | 225 h |
| D. Active non-combat | gathering 250 h; crafting 150 h (45 to 60 with bought materials: "buyable", as OSRS); Bio-Engineer 225 h | as listed |
| E. Learns from what you take | armor | the weapon's pace for a frontliner, 1.3x for a typical fighter, mostly quest shares for a sniper (4.3) |
| F. Economic and civic | Merchant 275 h of real trade; Politician about 4 months of a growing city (calendar, as OSRS Farming) | as listed |
| G. Most passive | Entertainer | about 310 h with a real audience; solo practice about 2,300 h; idle nothing |

- **Efficient against typical:** efficient play is about 1.6 to 2.5 times typical, low attention about half of typical, and fully idle nothing. This matches OSRS's activity gaps.
- **Why 180 hours for active combat, not the first draft's 150:** general missions now pay a quarter of their enemies' experience on top, not a half, so terminals aren't the quick way (4.4, 4.5). That and content stopping at level 90 move a typical weapon from 150 to about 180 hours.

### Weapons: Pistols, Carbines, Rifles, Heavy Weapons, Melee

**Activity:** A. Targets 180 / 70 to 100 / none. There's no AFK way to aim.

**Today:**

- **Sources:**
  - open-world kills (the foe's `Xp`, to the held weapon only);
  - quests and missions (half to the weapon, missions x8);
  - battles: 50 per kill to the held weapon, plus 50 per kill, 120 per capture and 500 / 300 / 200 for the result, half each to weapon and armor, all x2.5;
  - assists half;
  - dungeons.
- **Hours on today's curve:**

  | Method | Hours to 100 |
  |---|---|
  | Open world, typical | 21 |
  | Open world, camping | 10 |
  | Lair and camp missions | 8 (3 chained) |
  | Battles, typical player | 101 |
  | Battles, good player | 58 |

- **Battles are 10 to 30 times slower than missions,** so the queue (the game's core) is the worst way to level.

**Proposal:**

1. **Planet foes' `Xp` x1.3.** The Legacy's own foes stay as they are, apart from Part 5's trim. So do the dungeons' and heroics' foes: their quests' lump sums were sized to time instead (x0.65, item 6 below).
2. **General missions pay 25% of the experience of what they send you to kill,** half each to weapon and armor, on top of the kills themselves. A lair's den counts as 3 kills, plus its members. This replaces (`Xp` x count / 2 + 20 x tier) x 8.
3. **Battle experience is level-scaled,** so the queue is a real path at every level. L is the receiving profession's level.

   | Event | Experience | Goes to |
   |---|---|---|
   | A kill | 3 u(L) | the weapon |
   | A capture | 4 u(L) | half weapon, half armor |
   | A win / a loss | 10 u(L) / 4 u(L) | half weapon, half armor |
   | An assist | half the kill | as the kill |

4. **Heavy Weapons and Melee in battles,** where their chances are fewer (4.5):
   - Damage to vehicles pays Heavy Weapons 6 u per vehicle's worth of health dealt.
   - Melee kills pay 4 u, not 3, for closing the distance.
5. **The outcome pays only those who took part:** at least 3 minutes alive in it, and a kill, capture, assist or 300 damage.
6. **Dungeon runs pay about 1.5 x an hour of typical open-world play at the dungeon's level, times the run's length.** Today's lumps scale by about x0.65 (a Corvette run 52,000, not 80,000), on top of the bosses' kills.
7. **The level-gap rule (4.2) applies to kills, quests and missions.**

**Hours on the new curve:**

| Method | Hours to 100 |
|---|---|
| Open world, typical | 201 |
| Open world, camping | 100 |
| Lair and camp missions, 12 an hour | 172 |
| Missions chained, 30 an hour | 69 |
| Battles, typical player (5 kills, 1 capture) | 171 |
| Battles, good player (10 kills, 2 captures) | 93 |
| A mix (40% open world, 40% missions, 20% battles) | 182 (about 165 with the planet quests on the way) |

Time to 65 is about 20% of the total. The halfway point in hours is level 91.

**Per weapon:**

- **Melee** spends more time closing in; its perks (lunge) and the battle bonus make up for it.
- **Heavy Weapons** kill groups (camps), which offsets ammo and reloads.
- **Measure kill rate per archetype** in the open world before tuning any one of them (Part 9).

**Mission terminals:**

- **General terminal (lair and camp):**
  - **Today:** its level is the lair's or camp's own; the only gate is combat level 10 below; no upper bound; re-offered as soon as it's done.
  - **Proposed:**
    - Offers within the taker's combat level −10 to +5. The location already sets the level.
    - Pay from the defenders' experience (rule 2).
    - Credits from the same total and the distance by mount time.
    - A finished den isn't offered again until it has respawned.
- **Faction terminals (destroy, recon, dispatch):**
  - **Today:** tier = 1 + combat level / 25; squads set to combat level for damage, planet troopers for health; experience x8 to the held weapon only.
  - **Proposed:**
    - The level = the site's band at the taker's combat level, with troopers grown to it.
    - Destroy pays 25% of the squad's experience, half each to weapon and armor.
    - Recon and dispatch pay a small time-based amount (2 minutes of typical grinding at the band's level) and keep their faction standing, which is what they're for.
    - Dispatch goes to another town's terminal; one dispatch per destination.

### Armor: Unarmored, Light, Medium, Heavy

**Activity:** E. It grows with what you take: the weapon's pace for a frontliner, about 1.3x for a typical fighter, mostly quest and mission shares for a sniper.

**Today:**

- **Sources:**
  - hits taken: damage / 5 in the world, unpaced; damage / 10 x 2.5 in battles;
  - half of quest, mission and battle-reward experience.
- **Hours on today's curve:** 14 by missions, 90 by battles, about 500 by the open world alone. The live characters show armor keeping up only through missions and battles.
- **Unarmored levels as fast as Heavy,** since hits are counted before mitigation: fine as it is.

**Proposal:** 4.3, in full:

- 6 experience per point of damage taken in the world, with each enemy teaching at most its kill experience.
- 1 u per 300 damage taken in battles, in lives where you hit an enemy.
- Half of quests, missions and battle results, as now.

**Hours on the new curve:** 4.3's table. A frontliner's armor matches their weapon (182 hours in a mix); a typical fighter's takes about 230 hours; a sniper's about 960.

**Mission terminal:** none of its own. It shares the general and faction jobs with the weapon.

### Tactician

**Activity:** B (played beside a weapon). Targets 200 / 120 / none.

**Today:**

- **Kills** with grenades, mines and traps go to Tactician.
- **Gadgets that kill nothing pay 10 x 8 every 5 s,** whatever they do: a powerup dispenser pressed every 5 s is 57,600 an hour (11.5 hours to 100).
- **Repair tools already pay for what they mend** (bug report 210).

**Proposal:**

- **Kills with tacticals pay 125% of the kill's experience,** for the recharge between throws.
- **Gadgets pay for effect (4.5):**
  - a dispenser's pickup taken by an ally: 0.75 u (half if taken by yourself: a quarter until bug report 249, 2026-12-23);
  - a stealth field: 1 u while an enemy is within 30 m;
  - repairs: 2 u per hull bar.

**Mission terminal:** none today. **Proposed:** a sapper job at faction terminals: clear a minefield or plant charges on a site, with the guards grown to the site's level. It pays Tactician 1.25x the guards' experience.

**Channels:**

| Way of leveling | Hours to 100 |
|---|---|
| Effective use alone (battles, group fights) | about 260 |
| Sapper jobs alone | about 350 |
| Both | about 200 |

### Force

**Activity:** A, after the unlock (two professions at 100 and the Dantooine quest). Targets 180 / 100 / none.

**Today:**

- **Push and Pull pay 40 per target,** and 10 with nothing touched. Push's cooldown is half a second.
- **Saber Throw pays 50 for every enemy it passes through,** uncapped.
- **The Force reaches 100 in under an hour among enemies.**

**Proposal:**

- **Saber kills are weapon kills.**
- **Powers pay half 4.5's amounts:** 0.5 u per enemy affected, at most 4 a use and once per target per 30 s.
- **Nothing for a power that touches nobody.**
- **Force Heal follows Doctor's rules.**

**Mission terminal:** none. It's planned with the Jedi's own content (docs/JEDI.md), on 4.4's frame.

### Bounty Hunter

**Activity:** A. Targets 180 / 100 / none.

**Today:**

- **Abilities:**
  - Toxin Dart and Marked for Death pay full on any hostile NPC in reach, about 92,000 an hour (7 hours).
  - The seeker and recon probes pay even with nothing found.
- **NPC marks:** (240 + 80 x tier) x 8.
- **Player marks:** 800 x 8 plus 1,000 credits. Two friends can cycle opt-in and kill with no cooldown.

**Proposal:**

- **Abilities pay for effective use (4.5):**
  - darts and marks: 1 u per enemy in a fight;
  - probes: 0.25 u per new target found.
- **A mark pays its Bounty Hunter 1.25x the experience of what it took to collect:** the mark (an elite: 3 kills' worth) and its gang.
- **Player marks:**
  - pay 3 u at the mark's combat level;
  - the same mark pays a given hunter once a day;
  - the mark must have been opted in for 30 minutes.

**Mission terminal:**

- **Today:** tier = 1 + Bounty Hunter level / 25 (already the profession's level). But the gang is capped by the planet's top bandit tier and set to combat level for damage, and pay is by distance.
- **Proposed:**
  - The mark's level = Bounty Hunter level clamped to the planet's mission band.
  - The mark is a named elite of the band's humanoid type nearest that level, grown to it (`level_growth`, elite health as today), with 2 to 4 guards grown the same.
  - Pay from them (above). Credits from them and the travel time.
  - Big Game: one level higher and a bigger gang, for double credits and 1.5x experience.

**Channels:**

| Way of leveling | Hours to 100 |
|---|---|
| Effective use alone | about 250 |
| Marks alone (6 an hour, about 45 u an hour) | about 330 |
| Both | about 180 |

### Smuggler

**Activity:** A. Targets 180 / 100 / none.

**Today:**

- **Contraband:** 360 x 8 a run, about 57,000 an hour.
- **Slicing:** 120 + 2 x slice level, x 8. It's instant, and re-slicing the same item counts: about 2 hours from 50 to 100 for about 60,000 credits.
- **Abilities:** Smoke Screen and Getaway pay with no effect (about 48,000 an hour pressed on cooldown).

**Proposal:**

- **Abilities pay for effective use (4.5):** Smoke breaking an enemy's line of sight, Flashbang and EMP on enemies, Getaway while marked or hit.
- **A contraband run pays 1.5x the pirates' experience** (if they spring), plus a travel-time share.
- **Slicing:**
  - 5 u at the item's level the first time an item is sliced;
  - re-slicing the same item pays the 10% floor;
  - slicing another player's item on request pays double.

**Mission terminal:**

- **Today:** offer tier fixed at 1; the drop 300 to 900 m away; ambush tier from Smuggler level at the moment it springs; pirates set to combat level.
- **Proposed:**
  - The run's level = Smuggler level clamped to the band, with pirates grown to it.
  - The drop in another town or an outpost 600 m or more off, paid by mount time.
  - The package is lost on death, as now.
  - Hidden Compartments keeps its second package and no ambush, and then pays no ambush share.

**Channels:**

| Way of leveling | Hours to 100 |
|---|---|
| Effective use and slicing alone | about 250 |
| Contraband alone (5 runs an hour) | about 300 |
| Both | about 180 |

### Ranger

**Activity:** B. Targets 200 / 130 / none.

**Today:**

- **Hunts:** (280 + 80 x tier) x 8, and the quarry is already grown to the Ranger's level: the model this doc extends to everyone. But the level isn't clamped to the planet, so a level-100 Ranger on Tatooine hunts a worrt grown to level 100.
- **Abilities:** about 130,000 an hour among creatures; Cloak and traps about 57,000 an hour on cooldown.

**Proposal:**

- **Abilities pay for effective use (4.5):**
  - Bolas and sprung traps: 1 u per enemy;
  - Track and Motion Sensor: 0.25 u per creature the last use didn't find;
  - Cloak: 1 u with an enemy within 30 m.
- **A hunt pays 2x the quarry's kill experience** (the quarry already gives 3x a normal kill).

**Mission terminal:**

- **Today:** Ranger level, with no location cap.
- **Proposed:** Ranger level clamped to the planet's band, so the hardest hunts are on Dathomir. Everything else as today.

**Channels:**

| Way of leveling | Hours to 100 |
|---|---|
| Effective use alone | about 280 |
| Hunts alone (7 an hour) | about 350 |
| Both | about 200 |

### Squad Leader

**Activity:** B. Targets 200 / 130 / nothing AFK.

**Today:**

- **Orders pay a.xp + a quarter per extra target,** and the leader counts as a target. Rally alone in town pays.
- **Supply Drop and Strike pay unconditionally.** About 50,000 an hour pressing two keys on cooldown (13 hours).
- **In battles, all of it pays 31%** (finding 4).

**Proposal:**

- **Orders:** 0.5 u per ally in combat they reach, up to 6, so a Rally on a full squad in a fight is 3 u. On yourself, in a fight too, half of that (0.25 u: `use_self_buff_share`, bug report 249, 2026-12-23); it was nothing alone before, so a solo player couldn't level the profession. The same once-in-30-s-a-target rule and the abilities' own cooldowns (45 s) apply, so it can't be pressed faster. A self-buff meant for no one else (an Entertainer's Flourish, a Smuggler's Getaway) pays nothing new.
- **Solo Squad Leader (estimate, full-time in a fight):** Rally and Steady Rally, both on a 45 s cooldown, pay 0.25 u each a cast: 2 x 0.25 x 80 casts an hour = 40 u an hour, against about 75 for a weapon at a typical pace and the 200-hour target's roughly 75. At a combat level of 90 (1,007 XP a u), that's about 40,000 an hour, so level 100 (13,140,597 XP) in about 330 hours; at combat level 50 (576 a u) about 570 hours. Real play isn't in a fight the whole time, so expect more. It's slower than the target on purpose: a squad pays 0.5 u an ally on top. If solo is to hit the target, `use_self_buff_share` would be about 1.0.
- **Supply Drop:** 0.75 u per pickup taken by an ally, half that if taken by yourself.
- **Strike:** the full experience of the enemies it kills, plus 1 u per enemy it hits.
- **Spotter marks:** 25% of the marked enemies' kill experience.
- **The same in battles as in the open world.**

**Mission terminal:** none today (by design, PROFESSIONS.md). **Proposed:** a "lead the squad" faction job. It's a destroy job done in a group of 3 or more, and pays the Squad Leader 1.25x the squad's experience on top of the weapon's share.

**Channels:**

| Way of leveling | Hours to 100 |
|---|---|
| Effective use alone (battles and group fights; solo play gives little) | about 260 |
| Squad jobs alone | about 350 |
| Both | about 200 |

### Doctor

**Activity:** B. Targets 200 / 120 / none.

**Today:**

- **Heals pay (ability XP + healed / 5) x 8.** Self-heals pay half (the owner's call: a quarter 2026-12-21, half 2026-12-23). Defibrillator pays 3x.
- **Group fights:** about 60,000 to 150,000 an hour, so 4 to 11 hours.
- **Self-blast farming** (your own grenades, then heal): about 69,000 an hour. It paid nothing from bug report 216 to 2026-12-23; the owner brought it back (bug report 246), at half rate on yourself.
- **Battles pay 31%** (finding 4).
- **Pharmaceuticals pay crafting experience** to Doctor, which with bought materials is the fastest way.

**Proposal:**

- **A Doctor's heals pay 8 u per full health bar given back** (4.5), and the same in battles, there at the Doctor's own level (admin report 285, 2026-12-25). They paid 4 u until the owner doubled every Doctor ability's experience at its source (2026-12-28, request 335: "double doctoring exp from active abilities. at the source, not a top level multiplier"): the heals' 8 u a bar (`use_doctor_heal_bar_units`), so a Defibrillator's full bar too, and Bio Cleanse and Purge's 2 u (`use_cleanse_units`). The shares on yourself (half a heal, a quarter a cleanse), the caps and the once-per-30 s rule are as before, and no level-gap floor applies (support). Other professions' heals (Force Heal, heal camps and rest spots) keep 4 u; Lingering Bacta, Doctor's passive tiers and pharmaceutical crafting are unchanged.
- **In a battle, healing pays a little more per point of health than killing does:** a bot of 415 health is a battle kill's 3 u to whoever kills it, and 8 u to a Doctor who gives all of it back. A Doctor of 30 earns 625 for a dart's 90 on such a bot, 1,110 for a Field Dressing's 160 and 960 for a third of a bar, against 1,080 for a kill at 30 (before request 335: 312, 555 and 480; before report 285: 4, 7 and 6). Out in the world a third of an ally's bar is 2.67 u at the Doctor's own level, whatever the ally's (2026-12-25, after report 288; 1.33 u before request 335).
- **Healing pays for any health it gives back, whatever took it** (the owner's call, bug report 246, 2026-12-23): falls, hazards, your own grenades, friendly fire and enemies alike. It paid for enemy damage only from bug report 216, a friend jumping off a cliff to be healed (or self-blast) being a loop; the owner isn't worried about that loop. Never more than the health missing, half on yourself, always at the Doctor's own level with no gap, whoever's healed (the owner, 2026-12-25, after report 288), nothing at full health (refused). `Client::enemy_hurt` still tracks what enemies took, for the Defibrillator.
- **Defibrillator x3 only for an ally killed by an enemy.**
- **Cleanse and Purge only with something to remove:** 2 u for each ally freed of something (1 u until request 335, 2026-12-28), a quarter of that for yourself, at most 4 a use.
- **Pharmaceuticals pay Doctor half the crafting rate,** so crafting isn't a quick way to max Doctor.

**Mission terminal:**

- **Today:** crafting orders only (Doctor is in `artisan_order_professions`).
- **Proposed:**
  - Pharmaceutical orders on the crafting rules below, at Doctor's half rate.
  - A "field medic" job at faction terminals: go with a destroy job and keep the squad alive. It pays for healing done during it, at the healing rate.

**Channels:**

| Way of leveling | Hours to 100 |
|---|---|
| Healing alone (battles and group fights) | about 250 |
| Orders and pharmaceuticals alone | about 350 |
| Both | about 200 |

### Pilot

**Activity:** B in vehicles (combat); riding about is a trickle. Targets 200 / 120 / riding alone about 2,000.

**Today:**

- **Riding:** 12 x 8 a minute while moving at 2 m/s or more; circling counts (5,760 an hour, about 115 hours alone).
- **Abilities:** they pay unconditionally, about 57,600 an hour.
- **Battles:** x5 x 2.5; a vehicle kill pays 80 x 12.5.

**Proposal:**

- **Vehicle kills pay 3 u at the Pilot's level, as infantry kills do;** vehicle assists half.
- **Abilities pay for effective use (4.5):**
  - Field Repair: by hull restored;
  - Evasive and Flares: only under fire or locked.
- **Riding pays 0.1 u per kilometre of net travel** (displacement over 30 s windows, at most a speeder's 25 m/s counted, so circling earns nothing). Riding alone is a trickle, about 2,000 hours to 100.
- **About 200 hours in ground and space battles.**

**Mission terminal:** none today. **Proposed** for when space is ready (docs/SHIPS.md): escort, patrol and intercept jobs at starport terminals. They pay Pilot 1.25x the ships to destroy, grown to the Pilot's level within the system's band.

### Creature Handler

**Activity:** C. Targets 225 / 150 / none.

**Today:**

- **Kills while a creature is out:** half their weapon experience (unpaced, so small).
- **Companion hits:** 4 x 8 each, about 65,000 to 95,000 an hour, which dominates.
- **Taming:** (120 + 80 x tier) x 8. Release is free, so tame, release, tame is a loop.
- **Mount training:** 300 x 8 per record, repeatable by tame, train and release.

**Proposal:**

- **Kills while a creature is out pay 60% of their weapon experience** (it's about 3 levels behind at 100).
- **Companion hits stop paying.** The kill share replaces them.
- **Taming:** the first tame of each creature kind pays 10 u at its level; repeats pay the 10% floor. (Gone with taming, admin request 241, 2026-12-23: creatures come only from eggs.)
- **Mount training:** full the first time per kind, then the floor.
- **Hatching:** 2 u at the egg's level.
- **Frenzy and Mend pay for effective use (4.5).**

**Mission terminal (removed with taming, admin request 241, 2026-12-23: Creature Handler has no terminal job now):** "capture alive" jobs at scout terminals: tame a named creature. The creature's level is Creature Handler level clamped to the band. It pays 1.25x its kill experience.

- **Built 2026-12-23:** `JobKind::capture`, two a window (`capture_job_offers`) beside the hunts, offered only to a Creature Handler who knows a perk teaching a tame (Beast Tamer: `can_capture`), and refused on taking to anyone else. Its level is `mission_level` of the Creature Handler level. Taken, the creature spawns within 100 m of the waypoint (`WorldPopulation::spawn_capture`): a quarry's elite (x3 health, x1.5 bite, x3 experience, grown to the level) of the toughest wild kind up to that level that taming would allow (its tier within `tameable_tier`, its Creature Handler level reached: `capture_kind`). Tamed by its taker, the job's done (`capture_job_tamed`): `capture_job_xp` (1.25) x an elite's 3 kills at its level in Creature Handler experience, gapped as the fighting jobs are, credits as a bounty mark's (`job_reward`), the town's reputation, and the tame's own experience on top. It bonds at an elite's odds (`capture_job_target`: COMPANIONS.md, 2). Killed, the job fails ("it was killed, and had to be taken alive"); tamed by someone else, it fails for its taker. It never respawns: abandon and take another, as with a hunt. No stacking two at one waypoint (`job_same_place`). Ledger source `mission_capture`. `specialist_test` (`test_capture_alive`) pins the offers, the band clamp, the pay, the elite odds and the kill.
  - Assumptions: credits as a hunt's (a tier every 25 Creature Handler levels, `job_reward`'s mark formula); no once-a-day rule (hunts have none). On a planet with no wild kind the taker could tame, it's the toughest companion kind they could tame, standing where it spawns (as a hunt's fallback quarry).

### Droid Operations

**Activity:** C. Targets 225 / 150 / none.

**Today:**

- **Kills with a droid out:** half their experience.
- **Companion hits:** 4 x 8 each.
- **Registering:** 100 x 8, with a build, register, release loop.

**Proposal:**

- **Kills with a droid out pay 60% of their experience.**
- **Hits stop paying.**
- **Registering:** 5 u at the chassis level once per droid (its serial); repeats pay the floor.
- **Remote Repair** pays for hull restored in combat (4.5).

**Mission terminal:** none (shared with the weapon's general and faction jobs).

### Surveying

**Activity:** D. Targets 250 / 145 / low attention about 1,000.

**Today:**

- **Extraction:** (7.5 + 12.5 x concentration) x 8 every 6 s (4 s with Quick Extraction), with 25 m between sites (10 with Close Spacing).
- **Rates:** about 40,000 an hour typical and 70,000 efficient (16 and 9 hours to 100).
- **No depletion:** two sites 25 m apart can be alternated forever.

**Proposal:**

- **Extraction x1.3:** 78 + 130 x concentration, with Pace baked in.
- **Each 25 m site depletes:** full yield and experience for its first 5 extractions an hour, then a quarter less each, to a quarter.
- **On the new curve:** 52,000 an hour typical (about 250 hours) and 91,000 efficient (about 145).

**Mission terminal:**

- **Today:** tier = Surveying level / 25 + 1; concentration 0.35 + 0.1 x tier; 300 m or more out.
- **Proposed:**
  - **Concentration:** the demanded concentration is a share of the planet's own peak for that resource (location), rising with Surveying level (the profession's level): 60% of the peak at level 1, 95% at 100.
  - **Experience:** 15 extractions' worth at the demanded concentration.
  - **Distance:** paid by mount time from the terminal.

### Foraging

**Activity:** D. Targets 250 / 145 / low attention about 1,000.

**Today:**

- **Flora extraction:** as Surveying.
- **Corpse harvesting:** a flat 14 x 8 per body (4 s channel), whatever the creature's level.

**Proposal:**

- **Flora:** as Surveying (x1.3, depletion).
- **Corpses:** 60 + 15% of the creature's kill experience, so harvesting high-level creatures pays more. The level-gap rule applies.

**Mission terminal:**

- **Today:** flora surveys as Surveying; harvest missions of (15 + 10 x tier) units of a random organic.
- **Proposed:**
  - **Flora surveys:** as Surveying.
  - **Harvest missions name a creature kind of the planet near the Forager's level,** clamped to the band: "40 units of hide from narglatches". So the enemies to defeat set the level.
  - **Experience:** 3x what harvesting that many bodies pays.

### Salvaging

**Activity:** D. Targets 250 / 145 / none.

**Today:**

- **Sources:**
  - breaking an item down: 18 x 8 (10 x 8 for junk);
  - droid remains: 14 x 8;
  - wrecks: (280 + 100 x tier) x 8, after 2 + tier / 2 guards.
- **Rates:** about 35,000 an hour typical (19 hours).
- **Store-bought items can be salvaged,** so vendor, salvage, repeat pays Merchant and Salvaging at once.

**Proposal:**

- **Breakdown pays 40 x (1 + Mk) x grade.** Items bought from a vendor or crafted by yourself pay the 10% floor (the floor built 2026-12-22).
- **Droid remains pay 60 + 15% of the droid's kill experience.**

**Mission terminal:**

- **Today:** tier = Salvaging level / 25 + 1; guards from the planet's archetypes, set to combat level.
- **Proposed:**
  - **Guards** grown to Salvaging level clamped to the band.
  - **Experience:** 1.5x the guards' experience plus 10 extractions' worth for the wreck itself.
  - **Distance:** paid by mount time.

### Crafting: Weaponsmith, Armorsmith, Tailor, Chef, Architect, Shipwright (and Droid Engineer below)

**Activity:** D, "buyable". Targets 150 with your own materials / 45 to 60 with bought materials / none.

**Today:**

- **Crafting experience:** BaseXP x (1 + 0.15 Mk) x 8, instant, in batches of 10.
- **Experience per material falls with Mk:** experience is x2.5 at Mk X, but materials are x3.5 (`mark_material_step` 0.25 per Mk). So high-Mk crafting levels slower, which is backwards.
- **Rates:** about 165,000 an hour with self-gathered materials (4 hours to 100), more with bought ones.
- **Dyeing:** Master Dyer is 40 x 8 a click, free and unlimited, which takes Tailor from 45 to 100 in about an hour.
- **Orders double-dip,** which is fine, but they accept bought or looted items.

**Proposal:**

- **BaseXP x0.55, and Mk scaling from 0.15 to 0.25 per Mk** (the materials' own step), so experience per material stays level with Mk and the best experience comes from crafting at your level.
- **The level-gap rule on the schematic's required level** (4.2).
- **Experimentation Focus pays by the materials it takes** (the owner, 2027-01-01, answering a player's "should the exp gain still be the flat number despite using 10x the resources?": "no, you shouldnt get less exp for using your mats on experimentation instead of spamming"). Built:
  - A craft's experience is BaseXP x (1 + 0.25 Mk) x the materials it takes over the same craft at no focus, all slots, counted after rounding up and after the perks' discounts (Thrifty-style `materials`, Focused Experimentation's `focus_cost`): `craft_xp_material_mult`. One craft at 100% focus takes 10x the materials and pays 10x; experience per material is exactly a plain craft's at the same Mk. Droids too.
  - It was never flat on the server: since 2026-12-22 it paid x the focus multiplier itself (1 + 9 x focus). Rounding made that up to about 10% off either way: a Thrifty Gunsmith's Mk II DH-17 takes 10 materials plain and 50 at 50% focus (5x), but paid 5.5x; 3 of a slot at Mk II is 5 plain and 28 at 50% (5.6x), but paid 5.5x. The workbench showed the flat BaseXP, without Mk or focus, which is what the player saw; it shows the craft's experience now.
  - The rest scale with it: the level gap (4.2) and its 10% floor are a share of the amount, Studious and Apprentice's Share too, and the Mk factor is the same on both routes. Crafting orders pay per item delivered, not per craft's materials. A Field Workshop takes no focus.
  - Salvage doesn't follow focus: a focused craft breaks down for a plain one's yield (and your own crafts pay the 10% floor either way), so "craft then salvage" (Part 6) still favours plain crafts per gathered unit. That's deliberate (the owner, 2027-01-01): salvaging a focused craft losing most of its materials is experimenting's downside.
- **Crafted items carry their crafter** (built 2026-12-22).
  - Only your own crafts count for your orders and supply runs.
  - Your own crafts salvage at the 10% floor.
- **Dyeing pays only when the item's colours change,** once per item an hour (a minute left a loop for anyone holding many pieces). A Master Dyer's free dye pays half a paid one's (built 2026-12-22).
- **Hours on the new curve:**
  - about 150 with materials you gather (gathering levels alongside);
  - 45 to 60 with bought materials, like OSRS's buyable skills, limited by the market.

**Mission terminal:**

- **Today:** orders take their tier from the schematic's level (1 to 5) and a random Mk up to the crafter's; supply runs go to another town's terminal, paid by distance.
- **Proposed:**
  - **Orders are drawn from schematics within 15 levels below the crafter's level** (the profession's level), with the Mk near the crafter's top.
  - **The town (location) weights what it asks for:** its own trades, its planet's resources and its band's Mk. Theed asks for more clothing than Anchorhead, Dathomir's outposts for higher Mk.
  - **Pay:** order experience = 1x the craft experience; supply runs add mount travel time.
  - **One supply run per destination.**
  - **Add Shipwright, Droid Engineer and Bio-Engineer to `artisan_order_professions`.** They have no orders today.

### Droid Engineer

**Activity:** D. Targets 150 / 60 / none.

**Today:**

- **Droids pay a flat BaseXP:** a repair kit 80 x 8, a battle droid 250 x 8. It's salvage-limited, about 60,000 to 110,000 an hour.
- **Refit pays (100 + 50 per module fitted) x 8,** and refitting the same droid back and forth counts.

**Proposal:** the crafting rules above. A refit pays fully for a module that droid hasn't had before, and the 10% floor for one it has. About 150 hours.

**Mission terminal:** orders, added above: chassis and modules near the engineer's level.

### Bio-Engineer

**Activity:** D. Targets 225 / 150 / none.

**Today:**

- **Sample DNA pays (60 + 20 x tier) x 8.** Field Harvester instead gives a sample from half the creatures you kill.
- **The owner's rule is one sample per creature,** but the code doesn't enforce it.
  - `sample_dna` (`server_specialists.cpp`) checks reach, that the creature isn't a companion, and the case's room (100). Nothing records which creatures you've sampled.
  - Discarding a sample is free and works anywhere.
  - So one creature can be sampled every 5 s: about 460,000 to 920,000 an hour, the fastest loop in the game.
- **Engineering an egg pays (240 + 40 x tier) x 8** and uses one or two samples.

**Proposal:**

- **Enforce one sample per creature per player** (per spawn), the owner's rule.
- **A sample pays 75% of the creature's kill experience;** the level-gap rule applies.
- **Engineering an egg pays 4 u at the egg's level.**
- **Tissues and additives follow the crafting rules.**
- **About 225 hours:** sampling alongside hunting, plus engineering.

**Mission terminal:**

- **Today:** none.
- **Proposed:** sample requests at scout terminals: "a sample of quality 60 or better from a Dathomir rancor". The creature kind is near the Bio-Engineer's level, clamped to the band. It pays 1.5x the sample's experience.

### Merchant

**Activity:** F. Target: about 275 hours of active trading (about 13 million credits of real trade).

**Today:**

- **Buying** from vendors and quartermasters pays max(2, price / 5) x 8 (1.6 per credit).
- **Selling junk** pays the same.
- **Bazaar and player-vendor sales pay max(10, price / 10) x 8, uncapped.**
- **Wash trading:**
  - One 1,000,000-credit sale between two friends is 800,000 experience, more than level 100 today.
  - The bazaar fee (2 to 6%, halved by Tycoon) is the only cost; the player-vendor variant costs only a city's tax.

**Proposal:**

- **Sales to other players pay 1 experience per credit, up to twice the item's reference value** (catalog value x Mk x grade).
- **The same buyer and seller pay for 5 sales a day;** after that, the 10% floor.
- **Buying back an item you sold in the last day pays the 10% floor.**
- **Built 2026-12-22 (the wash-trading fix, at today's price / 10 rate):**
  - The reference value is `trade_reference_value`: the item's CostCredits, else 3 x its SellValue, else 100 credits; x its Mk scale and grade, x its quantity.
  - "Buying back" is by item kind: the seller is paid the floor when the buyer sold an item of the same kind in the last day. Bought items get new ids, so the item itself can't be followed.
  - The day is a rolling 24 hours, kept in memory on the bazaar's server (`TradeLedger`), so a restart forgets it.
  - **Open:** catalog prices are what NPC vendors charge for basic gear. A Weaponsmith's Mk V rifle sold for 20,000 credits counts about 330 (2 x 100 x 1.5 x 1.08 for an E-11), so real trade in crafted gear earns far less than the 13 million credits of trade assumed above. A better reference for crafted items (their inputs' value, or the bazaar's price history from several sellers) is needed before the 1-per-credit rate.
- **Vendor buys and junk sales pay 1 per credit** (from 1.6).
- **About 13 million credits of trade to 100:** a trader's long game, slower than any active profession, faster than Entertainer.

**Mission terminal:** none today. **Proposed:** trade contracts. Buy a set of items in one town and sell them to a quartermaster in another; they're paid by distance and value.

### Politician

**Activity:** F, calendar-bound. Target: about 4 months of running a growing city.

**Today:**

- **Milestones:** founding 500, ranks 500 x rank, citizens 100 each, civic buildings 200, elections 1,000 (each x8).
- **Upkeep spent:** 1 per 5 credits.
- **On the new curve, the milestones are about 1% of the total,** and the rest would need about 8 million credits of upkeep.
- **A citizen pays every time they move in** (24 h cooldown per character), so alt characters moving between houses farm it.

**Proposal:**

- **Weekly civic experience:** 600,000 x rank factor x (active citizens / the rank's threshold, at most 1), credited each week in office.
  - Rank factors: Outpost 0.25, Village 0.5, Township 0.75, City 1, Metropolis 1.25.
  - "Active" means logged in that week.
- **Milestones scale to the curve:** founding 20,000, each rank 50,000 x rank, each civic building 25,000, each election 150,000.
- **A citizen pays the mayor fully once per city;** moving in again pays the 10% floor.
- **Upkeep stops paying;** weekly civic experience replaces it.
- **About 4 months for an active mayor of a city that grows to City rank;** a stalled Outpost takes much longer.

**Mission terminal:** none (the city is the content).

### Entertainer

**Activity:** G, the most passive. Targets: about 310 with a real audience / 220 with a big crowd, a band and gigs / solo practice about 2,300 / idle nothing.

**Today:**

- **The pulse, every 5 s:**
  - (12 + 12 x listeners up to 8 + 6 x bandmates) x a taper from 0.25 to 0.05 over the first hour, x 8.
  - Pressing Perform again restarts the taper.
  - Listeners count even when their Inspiration is full.
- **Gigs:** 400 x 8 and 300 credits for 3 minutes by a venue, audience or not. Two or three can be finished together when their venues stand close (Part 6).
- **Rates:**

  | Situation | Rate | Hours to 100 (today's curve) |
  |---|---|---|
  | Solo with gigs | 60,000 to 90,000 an hour | 7 to 11 |
  | A crowd | 100,000 to 180,000 an hour | 4 to 7 |

- **The fastest of all professions today,** opposite to its place on the scale.

**Proposal:**

1. **The pulse pays 8 for performing, plus 24 for each minute of Inspiration it adds to a listener still building theirs.** A listener fills an hour's Inspiration in 5 minutes (`inspiration_gain`), so each new listener is worth about 1,440. A full room pays only the base until someone new arrives or a listener's buff runs down.
2. **Bandmates add 4 per pulse each** while there is a listener building.
3. **No taper and no re-press reset.** Experience follows Inspiration delivered, which is the service the profession exists for.
4. **Gigs pay by their audience.** They pay 2,400 x (1 + 0.25 per listener building Inspiration, at most x3), and 600 (a quarter) played to nobody. *Until 2026-12-28 a gig counted only while 2 or more listeners built Inspiration; a player alone in a town never had them, so a gig never began (bug report 329). Played to nobody it pays a quarter, near an empty room's practice rate once the walk between venues is counted.*
5. **Holo-emitter recordings pay half the base, with no listener share.**

**Rates on the new curve:**

| Situation | Rate | Hours to 100 |
|---|---|---|
| A busy cantina (about 15 new listeners an hour), a band of 2, a few gigs | about 42,000 an hour | about 310 |
| A big crowd, a full band and gigs back to back | about 60,000 an hour | about 220 |
| An empty room | about 5,800 an hour | about 2,300 (practice only) |

The longest typical path of any profession, as the owner asked.

**Mission terminal:**

- **Today:** flat 400 x 8 and 300 credits, with no level and no audience, at venues within 600 m.
- **Proposed:**
  - **Gig level** = Entertainer level.
  - **Location:** the venue's town by size and the venue's kind (a cantina or theatre above a street corner). Bigger towns' gigs pay more credits and ask for more listeners at higher levels: Theed, Coronet and Mos Eisley's cantinas want 4 or more at Entertainer 50+.
  - **"Enemies to defeat" are the audience to win:** pay grows with listeners, as above.

## Part 9: building it and checking it

1. **Curve and one scale:**
   - `[curve]` takes the new formula (`ProfessionBook::xp_to_next` gets the squared and doubling terms).
   - Pace, BattlePace and Pilot's factor are baked into the data and removed, so abilities pay the same in battles.
     - **Built 2026-12-22:**
       - every ability's `XP`, schematic's `BaseXP` and job's experience, and the constants in core, x8;
       - a battle's kills, captures, outcome and hits x2.5;
       - Pilot's battle x5 in its vehicle kills and assists (625 and 312);
       - `xp_pace`, `battle_pace` and `battle_pilot_factor` are gone, and a `[curve]` with Pace or BattlePace is refused;
       - jobs saved before it carry their experience as `xp` and are read x8.
     - **What changes for players:** only abilities, gadgets and marks in battles, which pay what they do in the open world (x8, not x2.5), and Pilot's abilities and riding in battles (x8, not x12.5). Everything else pays what it did.
   - Saved experience is mapped level for level.
   - The datapad reads levels from the server.
   - `profession_test` checks the table above and the mapping.
   - **The curve, built 2026-12-22, with steps 3 to 6 and 8 in the same release** (each is sized for the other: the new numbers on the old curve would be 5 to 30 times too fast, the new curve on the old numbers 20 times too slow):
     - `[curve]` takes `Square` and `DoublesFrom`/`DoublesEvery` (`XpCurve`); saved experience is mapped level for level from the old curve (database schema 12);
     - u is `level_unit_xp(level)`, the level counted at most 90 (`content_top_level`).
2. **The loops (Part 6), each with its own test.** These can go out before the rest: they're bugs on any curve. The first is one sample per creature.
   - **Built 2026-12-22:**
     - the fix-now four (one sample per creature, dyeing, re-slicing, Merchant sales);
     - mount training (taming too, until admin request 241 removed it): the first of each creature kind in full, then the floor; a refit: in full for a module the droid hasn't had (`first_time`, the "xp_firsts" extra);
     - a profession terminal's offers fixed for 10 minutes; one dispatch or supply run per destination terminal and one recon per site; dispatches to another town;
     - the ground tiring for hand extraction (Surveying and flora);
     - a battle's outcome only for those who took part (`took_part`): 3 minutes alive, and a kill, capture, assist, enemy vehicle destroyed or 300 damage;
     - a player bounty's base pay and full experience once a day per mark, and only once the mark has been opted in 30 minutes (`pvp_mark_repeat`, `bounty_opt_in_seconds`);
     - a citizen pays its mayor in full the first time that character lives in that city, then the floor;
     - crafting orders and supply runs take only items you made (their `"crafter"`, `order_counts`); ammunition carries no crafter, as a stack takes any of its item, so any counts. Breaking down your own craft, or what a vendor or quartermaster sold (a new `"bought"` stamp), pays the floor. A craft of several of anything but ammunition (a schematic's `OutputCount`, Repair Bay's and Field Kits' kits) now gives each as its own item with its crafter; until now it gave one. Items crafted before the stamp (the augments work, 2026-12-22) carry none, so they don't count toward orders.
   - **Not yet:**
     - registering droids needs nothing: a released droid is gone, so each registration is a new droid already;
   - **Since built with the curve:** healing done counts toward a battle's 300 damage, so a medic who only heals takes part; the Entertainer's taper is gone (step 8).
3. **Armor (4.3):** hit experience x30 in the world (6 a point), a per-enemy cap tied to the spawn, battle hits per 300 damage in lives that hit an enemy.
   - **Built 2026-12-22:** each enemy's hits capped at its kill experience for each of your lives (`npc_kill_xp`, else u at its level); a battle's 1 u per 300 damage taken, held until that life hits an enemy.
4. **Mission scaling (4.4):**
   - one `mission_level(profession level, band)` function;
   - grown spawns for every job;
   - reward from enemies or demands;
   - offers per 10-minute window;
   - no same-destination stacking;
   - the bands from Part 4.4's table, kept as data beside each planet's spawns.
   - **Built 2026-12-22:** `MissionBand` per planet in `galaxy.ini` (`mission_level`); jobs pay in u at the mission's level (`units_xp`), a trip 1.25 u for each minute at a speeder's 25 m/s. The level gap applies to the fighting kinds only (bounties, player marks, contraband, hunts, wrecks), so crafting orders and supply runs aren't gapped by combat level. A harvest job asks bodies, not a named creature kind: 3 times the bodies a harvest needs at your Foraging level.
5. **Specialists' effective use (4.5), shares (4.6), and the level-gap rule with its 10% floor and its cap at 90 (4.2).**
   - **Built 2026-12-22,** with these differences from 4.5's table:
     - a strike pays 1 u for each enemy it hits, up to 4, on top of its kills. (Every ability's kills, assists and damage go to its profession since 2026-12-28, the owner: "yes fix both to match the design doc": strikes, traps, clouds, toxins, area blasts, droid self-destruct and the Force's powers. So do the deaths from a wreck, which are whatever destroyed the vehicle. Until then they went to the held weapon.)
     - Force Lightning pays for the held target or the nearest enemy only;
     - a use that does harm over time (a Toxin Dart) counts as a fight of its own, since its first tick lands after the use;
     - the Tactician's repair tool pays 0.15 u at the Tactician's level for each 5 s of full mending (droids, vehicles and ships have no common hull bar), and a Tactician's kills 125%;
     - registering a droid pays each time: a registered droid is used up, so each one is a new droid.
6. **The Legacy's trim (Part 5):** `Xp` x0.7 in `hubs/legacy/quests` from part 3 on, and in `hubs/legacy/spawns` for Naboo onward. `quest_test` checks the totals. **Built 2026-12-22.**
7. **Tatooine's lairs and camps at 12 to 25** (Part 5): new creature and bandit types, and lairs and camps away from the towns, checked with `hub_audit` like the other planets' spawns.
   - **Built 2026-12-23** (`tatooine_spawns.ini`): Galaxies' own Tatooine kinds at their SWGEmu levels, 12 creatures and 13 outlaws, in 20 lairs and 6 camps where nothing was:
     - 13 to 17, two and a half to four and a half km from the towns: mutant and variegated womp rats, dune beetles, swarming lesser dewbacks, dune banthas; the Desert Demons' warband, the Alkhara raiders' rest, a Dune Stalker outpost;
     - 20 to 25, in the far east, the north and the Jundland Wastes: sunstained dune lizards, mountain and cannibal dewbacks, great squills, mountain squill hunters, bonecracker banthas and a bantha matriarch (a boss); a Tusken hunting party, and the Dune Stalkers' and Alkhara's strongholds, each with a boss.
   - Health, bite and experience go by tier and (15 + level), as Naboo's do, so the two planets meet at 15 to 25. Loot is their base kinds' tables. `hub_audit --quests` finds every new lair and camp on walkable ground a player reaches.
8. **Per-profession numbers (Part 8).** **Built 2026-12-22:** crafting, gathering, Merchant, Politician, Entertainer, companions, Bio-Engineer, dungeons and Pilot, as Part 8 says, but riding at 0.1 u a kilometre (above).
9. **Check, with humans:**
   - Add an experience ledger to the live database: per character, per hour, per profession, per source (kill, armor hit, quest, mission kind, battle, ability use, craft, gather, performance, trade, civic).
     - **Built 2026-12-23:** the `xp_ledger` table, beside the match telemetry (no schema change). Each row is what one character's profession got, perks in, in one unix hour (`hour` = unix seconds / 3600) from one source. Rows are written at each save, every 10 s.
     - Sources:
       - fighting: `kill`, `armor` (hits taken), `vehicle` (Heavy Weapons on enemy vehicles), `battle` (a queued battle's reward, at the hub);
       - quests and terminals: `quest`, and `mission_<kind>` (`mission_bounty`, `mission_player_mark`, `mission_contraband`, `mission_track`, `mission_gig`, `mission_craft_order`, `mission_survey`, `mission_harvest`, `mission_salvage_site`, `mission_supply_run` and the three `mission_faction_` kinds);
       - effective use and companions: `ability`, `sample`, `companion` (mount training, hatching, registering; `tame` until taming went, 2026-12-23);
       - crafting and gathering: `craft` (refits and hatching eggs too), `salvage` (breakdown), `gather`;
       - the rest: `performance`, `trade`, `civic`, `riding`, `slice`.
     - A companion's share keeps its source (a kill's, a quest's). `other` marks a path no source names yet: it should stay near 0.
     - Hours played in a profession, for the comparison below: the hours with any of its experience (`COUNT(DISTINCT character_id || ':' || hour)`).
   - This is real players' play, not the balance simulator, which stays separate.
   - The ledger shows each specialist's split between effective use and terminals, which 4.5's targets depend on.
   - After two weeks, compare each profession's real hours per level against Part 8's targets and tune the multiples.
   - The time model's scripts can become `tools/balance/xp_audit.py`, run on every data change. It recomputes hours by method, the Legacy table and Part 4.4's band table from the ini files.
10. **Add an open-world mode to `swbfo_balance`** for kills per hour and damage taken per kill by weapon archetype and level. The model assumes them equal by archetype.
    - **Built 2026-12-23:** `swbfo_balance hunt` and `hunt-report` (`server/balance_hunt.cpp`).
      - Each hunt is one stock bot on flat ground, holding one archetype's weapon, with gear at the level's Mk and its weapon and armor professions at the level.
      - Planet foes (every `*_spawns.ini`, bosses left out) within 3 levels come at it one pack at a time, as a quest's ambush does. A pack is taken away after 90 s or when the bot falls, and the next comes 10 s after the last falls.
      - It records kills, fighting time, health and shield lost, deaths and the kills' experience, in a database of its own.
    - **The first screen** (13 archetypes, levels 10 to 90, 30 minutes each against outlaws and against creatures) finds kill rates far from equal by archetype:
      - Against outlaws, guns that hit at once or spray kill 1.3 to 1.8 times the level's mean: beam rifles and cannons, the wrist trishot, snipers and rifles. Carbines kill 1.25 times the mean, shotguns about 1. Blades, sabers and pistols kill 0.35 to 0.7 times the mean, and take 3 to 5 times the damage a kill.
      - Against creatures it turns over. Sabers kill 3 to 5 times the mean and blades 2 to 3. Every gun is at 0.25 to 0.75 and takes about 500 damage a kill: creatures close in and bite, and a bot doesn't back off.
      - Flamers and launchers read near 0. That comes from the bot's habits, not their stats: it doesn't close to a flamer's reach, and its rockets run dry until it falls.
    - **Open, for the owner:** whether the time model takes per-archetype kill rates, or creatures and outlaws are tuned toward even rates. Bots fight differently from players, so the ledger's two weeks (step 9) should come first.
11. **Help on how experience works** (the owner's request, 2026-12-22: after everything above is done):
    - Find the help systems there are (in-game help, the wiki, the site) and build on them.
    - Cover the rules this rebalance adds that players need to know but no tooltip states: one DNA sample per creature, dyeing only when colours change, re-slicing at a tenth, the Merchant's sale caps, the 10% floor for overlevelled content, armor from hits taken, specialists' effective use, mission levels from the profession's level.
    - Generate as much of it as possible from the data, through the Data Pond and wiki pipeline in the release process, so it stays current with every change.
    - **Built 2026-12-23.** The help there was: `/help` in chat (chat commands only), each profession's Description and Earns on the profession screen and the wiki, and the wiki's pages, built from the game's data at each release.
      - `experience_help` (core `xp_help.h`) writes the rules in players' words from the constants and functions the server pays by: the curve, u, the level gap's shape (read back from `level_gap_share`), armor's rates, effective use's units and caps, dyeing, re-slicing, the Merchant's caps, mission bands. A changed number changes the text.
      - In the game, `/help xp` (or `exp`, `experience`) says it; `/help` points to it.
      - `swbfo_wiki_export` adds an `experience` block: those rules, each level's step and total, u by level, and the level gap's share by levels below. `derive.load_stats` keeps it and `build_wiki.py` writes it into `data.json`, so the release's wiki build (`--export`) brings it up to date.
      - The wiki's **How experience works** guide (`#/experience`) shows the rules, a table for each level (to the next, in all, u, kills at that level to the next), the level gap, each planet's mission band (from `galaxy.ini`) and what each profession learns from (its `Earns`).
      - `profession_test` checks the rules' shape against the numbers; `chat_test` the `/help xp` parse.

## Part 10: decisions

### Decided (the owner, 2026-12-22)

1. The curve: step(L) = 500 + 16 L² + 2^((L − 18) / 4); 13.1 million to 100; level 93 halfway.
2. The activity scale and its order, with Entertainer the longest.
3. Saved characters keep their levels.
4. One scale: Pace, BattlePace and Pilot's x5 baked into the data.
5. The level-gap rule, with its floor at 10% of the full amount: content always gives some experience.
6. Mission scaling for every terminal: the profession's level clamped to the place's band, enemies grown to it, pay from the enemies or demands, offers per 10 minutes, no same-destination stacking.
7. Armor learns only from hits taken (plus its half of quests, missions and battle results), so how fast armor and weapon grow depends on how you fight. Rebalanced, not replaced.
8. The Legacy errs on the side of not enough after Tatooine, and no quest's experience goes up to spare a grind.
9. Specialists: effective use pays well, in battles too; terminals are steady, never a quick way to max.
10. Battles' level-scaled experience and the participation rule; dungeons sized to time with no lockout; Entertainer, Merchant and Politician as written.
11. Fix now, apart from the rest:
    - the datapad's old curve;
    - one sample per creature;
    - free Master Dyer dyeing;
    - re-slicing;
    - Merchant wash trading.

12. **The Legacy's trim:** x0.7 on quest and Legacy-foe experience from Naboo (part 3) on. A Legacy-only player arrives on Corellia at its level, then runs 2 to 5 levels short.
13. **Tatooine gets natural lairs and camps at levels 12 to 25.**
14. **Armor's rate:**
    - 6 experience per point of damage taken in the world, so a typical fighter's armor takes about 1.3x the weapon's time;
    - each enemy capped at its kill experience;
    - battles at 1 u per 300 damage.
15. **The level-gap slope:** full to 5 levels above, then 10% less a level, so the floor comes at 14 above; the profession counted at most 90.
16. **Specialists' channel ratio:** terminals alone about 1.75x the target, effective use alone about 1.25 to 1.5x.
17. **Weapons at about 180 hours typical,** with planet foes x1.3.
