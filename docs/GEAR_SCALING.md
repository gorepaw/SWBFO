# Gear scaling: Mk, grade, slot

**Status: implemented (bug report 204, 2026-12-21).** The owner approved Option B with the choices below; Parts 1 to 3 describe the game before it, and Part 4 the options as proposed. The report: "barely any difference between MkI and MkIII here, need at least a bit of something to go up at each step. we ran into same issue with jewelery maybe? think about how we might need to change our systemic approach and/or gear stat formulas." The screenshot compares a Padded Belt Mk III (Exceptional) with a Mk I.

This doc lists every formula that turns an item's Mk, grade, level and slot into stats, tabulates them, explains why an armor piece's Mk barely shows, and proposes changes. The numbers were computed from the formulas below, which mirror `core/src/items.cpp`.

## What was built

The owner's decisions (2026-12-21):

1. **Option B:** the loadout-wide "marks" health multiplier is gone. Each armor piece and Deflector Shield has its Mk health as flat health on its own Max Health line: piece health = grade x (slot share x class health + Mk weight x 0.1 x Mk x R) (`resolve_gear`, `mark_health`). The tooltip's "Max Health: +N% (with a full kit)" line is gone; the compare-with-equipped "(+N)" on the Max Health line shows a Mk upgrade. `mark_requirement` no longer returns "health".
2. **Mk weights with the small-slot floor** (`mark_health_weight`): shield 0.30, chest 0.15, leggings 0.11, helmet 0.08, boots 0.06, gloves, biceps, bracers and belt 0.075 each. `defense_mark_weight` keeps today's weights for `armor_slot_share`. The Unarmored, in clothing, get only the shield's.
3. **Grade multiplies the Mk part too**, as on weapons.
4. **Reference health R:** an armor piece's is its class's (`armor_mark_reference`: light 460, medium 500, heavy 540). A shield's is taken from the armor worn with it: 400 plus the worn armor's budget health (`build_loadout` works it out first and passes it to `resolve_gear`), so every whole Standard kit of one class has exactly its old health at every Mk (light 460 x, medium 500 x, heavy 540 x `mark_scale`), and a partial kit's shield multiplies what's worn, as before. Outside a loadout (a tooltip) a shield shows R = 500, and its tooltip says so ("Mk health shown over medium armor (less over light, more over heavy)").
5. **No Option C:** `mark_scale` stays linear.
6. **Sell value by Mk and grade:** `item_sell_value` = SellValue x `mark_scale` x the grade's `grade_stat_mult` (graded items only), at least 1. The server pays it (`VendorSellRequest`, one item or all junk) and the tooltip shows it (`SwbfoCharacterStore.item_sell_value`). Junk dealers still buy only junk, which has no Mk or grade, so what vendors pay today doesn't change; gear's sell value shows its Mk and grade (the report's Mk III Exceptional Padded Belt: 30 credits, a Mk I Standard one 22, a Mk 0 one 20).
7. **Jewelry** unchanged.

Mk 0 is unchanged. `armor_weight` still reads the class budget's health. Weapon knobs, ShieldScale, the x1.6 vs heavy trade and aim feel are untouched, and no game data changed. Wire formats didn't change (clients resolve item stats with the same core), so the protocol version stayed. `items_test` checks whole Standard kits (light, medium, heavy) against the old health at every Mk, an Exceptional Mk X medium kit at 1,096, a belt's line rising at every Mk, and sell values; `stage4_test` checks the tooltip and the store.

The Padded Belt's tooltip (medium then; Padded is light since 2026-12-24) now read "Max Health: +11" at Mk I and "+18" at Mk III (Standard), "+13" and "+21" Exceptional; a medium chest "+36" at Mk I and "+51" at Mk III.

## Part 1: the formulas before

### Shared

| Formula | Code | Value |
|---|---|---|
| Mk level | `mark_level` | Mk N needs level 10 N (Mk 0: level 1), in the item's own profession (`mark_profession`) |
| Mk scale | `mark_scale` | 1 + 0.1 N: x1 at Mk 0, x2 at Mk X (linear) |
| Grade multiplier | `grade_stat_mult` | Flawed x0.92, Standard x1, Fine x1.08, Exceptional x1.16, Legendary x1.16 (undecided) |
| Mk health weight | `defense_mark_weight` | Shield 0.30, chest 0.20, leggings 0.14, helmet 0.10, boots 0.06, gloves, biceps, bracers and belt 0.05 each (sum 1) |
| Armor slot share | `armor_slot_share` | The same weights over the eight worn slots (sum 0.70): chest 2/7, leggings 1/5, helmet 1/7, boots 3/35, the four small slots 1/14 (7.1%) each |

### Armor pieces

- **The piece's own lines** (`apply_armor_budget` at load, `resolve_gear` per copy): its slot share of its class's full-kit budget (`armor_budget`), times its grade for the added stats.

  | Class | General mitigation | Typed resist | Health | Mobility |
  |---|---|---|---|---|
  | Light | 12% | 10% | +60 | run x1.02, stamina regen x1.05 |
  | Medium | 20% | 12% | +100 | run x0.96 |
  | Heavy | 28% | 15% | +140 | run x0.92, sprint x0.95 |

  Mobility is the budget's multiplier raised to the slot share; grade doesn't touch it.
- **Mk does not change any of the piece's lines.** It only feeds one loadout-wide multiplier (`build_loadout`, gear entry "marks"): max health x (1 + 0.1 x the sum of weight x Mk over every armor piece and the shield worn). A full Mk X kit with a Mk X shield doubles health. Grade doesn't touch this part.
- **The tooltip** shows that part as one line, "Max Health: +N% (with a full kit)" (`item_tooltip.gd`, from `mark_requirement` in `godot/src/swbfo_store.cpp`), equal to weight x 0.1 x Mk, rounded to a whole percent. The label is misleading: it's this one piece's share, worn with anything. It isn't a set bonus.

### Weapons (including tacticals)

- `resolve_weapon`: `apply_knobs` (the item's `weapon_knobs()` multipliers: the sidegrade), then damage x grade x `mark_scale` (`scale_damage`: damage, final damage, explosion and cone damage). Grade also cools heat by half its step (Exceptional: net heat a shot / 1.08, so 8% more shots before it overheats), within the heat cap (WEAPONS.md, Heat).
- A medpack's heal and a fusion cutter's mending scale the same way. Grenades, mines and gadgets scale through their damage. Jump packs have no scaling stat.
- Rate of fire, spread, range, heat, clip and every other knob ignore Mk (the sidegrade budget).

### Deflector Shields

- Each positive added stat (capacity, recharge, typed resists, a faction shield's mitigation and +40 health) x grade.
- Capacity and recharge also x `mark_scale`. Resists and mitigation don't scale with Mk.
- The shield's 0.30 weight in the "marks" health multiplier.

### Jewelry

- No grade, no Mk (`build_loadout` adds its modifiers as written). A tier is a separate item: Bronzium (drops from level 1), Chromium (20), Duralloy (40), Phrik (60), Corusca (80).
- First stat x1 / x1.5 / x2 / x2.5 / x3 of its suffix's base. Second stat from Duralloy, x1 / x1.25 / x1.5 (bug report 177, `jewelry_drops.ini`). Heroism set pieces are fixed numbers, set bonuses fixed (f4ae94e).

### Others

| Item | Mk | Grade |
|---|---|---|
| Ship parts | power (guns, ordnance, hull, shield) x `mark_scale`; handling's gain over stock x `mark_scale` (`ship_part_mark_mods`) | yes |
| Doctor's and Force garb | every number x (1 + grade step) x `mark_scale` (a multiplier's part over 1) | yes (Couturier: step x2) |
| Everyday clothing, trade garb | none | stamina regen +2% a grade above Standard |
| Speeders and mounts | none | hull: damage taken x 1 / grade (Exceptional x0.86) |
| Instruments | none | none |

### Prices and costs

- Quartermaster finished gear: blueprint price / 4 x `mark_scale` (`quartermaster_gear_cost`).
- Crafting materials: x (1 + 0.25 N), so Mk X is 3.5x Mk 0. XP +15% a Mk.
- Sell value: the item's `CostCredits` / 4, **whatever its Mk and grade** (the screenshot's Mk III Exceptional belt: 20 credits).
- Loot: drops are Mk level / 10 unless the table pins marks. Bots: `bot_roster.ini`'s `Mk` (998 of 1,000 bots are Mk 0; one each at Mk 1 and Mk 2) and named grades.

## Part 2: the numbers before

### Padded Belt (medium, Resist ballistic 0.5, explosive 0.5)

The piece's lines, at every Mk from 0 to X:

| Grade | Mitigation | Ballistic | Explosive | Health | Run speed |
|---|---|---|---|---|---|
| Flawed | +1.3% | +0.4% | +0.4% | +7 | -0.3% |
| Standard | +1.4% | +0.4% | +0.4% | +7 | -0.3% |
| Fine | +1.5% | +0.5% | +0.5% | +8 | -0.3% |
| Exceptional | +1.7% | +0.5% | +0.5% | +8 | -0.3% |

The screenshot's Mk III Exceptional belt matches the last row. Mk I would show the same.

Its Mk health, any grade (HP on a medium wearer with 500 health before marks: 400 base + 100 from the kit):

| | Mk 0 | I | II | III | IV | V | VI | VII | VIII | IX | X |
|---|---|---|---|---|---|---|---|---|---|---|---|
| True share | 0 | 0.5% | 1.0% | 1.5% | 2.0% | 2.5% | 3.0% | 3.5% | 4.0% | 4.5% | 5.0% |
| Tooltip shows | - | 1% | 1% | 2% | 2% | 3% | 3% | 4% | 4% | 5% | 5% |
| HP | 0 | 2.5 | 5 | 7.5 | 10 | 12.5 | 15 | 17.5 | 20 | 22.5 | 25 |

Every Mk step on a belt, gloves, biceps or bracers is +0.5% of max health (about +2.5 HP). The tooltip rounds it, so Mk I and II read the same, as do III and IV, V and VI and so on. Boots (0.06) also repeat some values (1, 1, 2, 2, 3, 4, 4, 5, 5, 6). Mk I to Mk III on the belt is +5 HP.

### Chests (Standard; grade x0.92 to x1.16 on everything but run speed)

| Chest | Mitigation | Typed (total) | Health | Run speed | Mk health a step |
|---|---|---|---|---|---|
| Light | +3.4% | +2.9% | +17 | +0.6% | +2% (9.2 HP at 460) |
| Medium | +5.7% | +3.4% | +29 | -1.2% | +2% (10 HP at 500) |
| Heavy | +8.0% | +4.3% | +40 | -2.4% | +2% (10.8 HP at 540) |

A whole kit (all eight pieces and a shield, same Mk): light 460 to 920 health, medium 500 to 1,000, heavy 540 to 1,080, in steps of 46, 50 and 54. A full kit's Mk I to Mk III is +18%. It shows only as the sum of nine small lines.

### Weapons

Laser Carbine (carbine archetype 75 x DamageMult 0.95), damage a shot:

| Grade | Mk 0 | I | II | III | IV | V | VI | VII | VIII | IX | X |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Flawed | 65.5 | 72.1 | 78.7 | 85.2 | 91.8 | 98.3 | 104.9 | 111.4 | 118.0 | 124.5 | 131.1 |
| Standard | 71.2 | 78.4 | 85.5 | 92.6 | 99.8 | 106.9 | 114.0 | 121.1 | 128.2 | 135.4 | 142.5 |
| Fine | 77.0 | 84.6 | 92.3 | 100.0 | 107.7 | 115.4 | 123.1 | 130.8 | 138.5 | 146.2 | 153.9 |
| Exceptional | 82.6 | 90.9 | 99.2 | 107.4 | 115.7 | 124.0 | 132.2 | 140.5 | 148.8 | 157.0 | 165.3 |
| Standard step | | +7.1 (10.0%) | +7.1 (9.1%) | +7.1 (8.3%) | +7.1 (7.7%) | +7.1 (7.1%) | +7.1 (6.7%) | +7.1 (6.3%) | +7.1 (5.9%) | +7.1 (5.6%) | +7.1 (5.3%) |

DL-44 (45 a shot): Standard 45.0, 49.5, 54.0, 58.5, 63.0, 67.5, 72.0, 76.5, 81.0, 85.5, 90.0; +4.5 a step, the same 10% to 5.3%. Exceptional is 52.2 at Mk 0 and 104.4 at Mk X.

Weapons show every step. But grade multiplies a linear Mk scale, so its reach in Mk steps grows with Mk:

| Mk | 0 | I | II | III | IV | V | VI | VII | VIII | IX | X |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Flawed to Exceptional, in Mk steps | 2.4 | 2.6 | 2.9 | 3.1 | 3.4 | 3.6 | 3.8 | 4.1 | 4.3 | 4.6 | 4.8 |
| Exceptional at this Mk matches Standard at | I | II | III | V | VI | VII | VIII | IX | X | X | X |

### Shields (Personal Shield Generator: capacity 100, recharge 18, laser and ballistic 8%)

| Grade | Capacity Mk 0 / I / III / V / X | Recharge Mk 0 / X | Resists (any Mk) |
|---|---|---|---|
| Flawed | 92 / 101 / 120 / 138 / 184 | 16.6 / 33.1 | 7.4% |
| Standard | 100 / 110 / 130 / 150 / 200 | 18.0 / 36.0 | 8% |
| Fine | 108 / 119 / 140 / 162 / 216 | 19.4 / 38.9 | 8.6% |
| Exceptional | 116 / 128 / 151 / 174 / 232 | 20.9 / 41.8 | 9.3% |

Capacity rises 10 (Standard) a step, visibly. Its Mk health, +3% a step (15 HP at 500), shows in the same rounded line as armor's.

### Jewelry (first stat Bronzium / Chromium / Duralloy / Phrik / Corusca; step a tier)

| Suffix | First stat | Step | Second stat (Duralloy / Phrik / Corusca) |
|---|---|---|---|
| Fortitude | mitigation 1 / 1.5 / 2 / 2.5 / 3% | 0.5% | healing received 4 / 5 / 6% |
| Endurance | max energy 4 / 6 / 8 / 10 / 12% | 2% | energy regen 4 / 5 / 6% |
| Agility | roll cost -6 / -9 / -12 / -15 / -18% | 3% | sprint drain -4 / -5 / -6% |
| Strength | stagger resist 8 / 12 / 16 / 20 / 24% | 4% | knockback resist 10 / 12.5 / 15% |
| Precision | cooldowns -2 / -3 / -4 / -5 / -6% | 1% | ammunition 4 / 5 / 6% |
| Fortune | debuff resist 4 / 6 / 8 / 10 / 12% | 2% | slow resist 8 / 10 / 12% |

## Part 3: why the Mk barely shows

1. **The Mk isn't on the armor piece.** An armor piece's lines are the same at every Mk. Its Mk goes into a hidden, loadout-wide health multiplier, and the tooltip shows that as one rounded line. Grade, meanwhile, moves every line. So the tooltip makes grade look like the only thing that counts, even though one Mk step on a belt (+0.5% of max health) is worth more than one grade step (+0.1% mitigation, +0.6 HP).
2. **The 2x curve is split ten ways, then nine.** Mk 0 to X is x2 by design (DESIGN.md, Power curve), so a Mk step is +10% of base power. A weapon gets all of it in one number (+7 damage). Armor spreads it over nine slots by weight, so a belt gets a twentieth of it: +0.5% of max health, about 2.5 HP. Any system that only splits a fixed total gives the small slots almost nothing.
3. **Rounding.** The Mk health line rounds to a whole percent, so the four 0.05 slots show the same number on every other Mk. Mitigation and resists round to 0.1%. A belt's resists are 0.4 to 0.5%, so a grade step often doesn't show either.
4. **A misleading label.** "+2% (with a full kit)" reads as a set bonus that needs the whole kit. It's this piece's own share. Armor has no set bonuses (only jewelry is a `Set`), so nothing scales or stays flat with the Mk there.
5. **Grade swamps Mk higher up.** A linear Mk scale's relative step shrinks from +10% (Mk 0 to I) to +5.3% (Mk IX to X), while grade stays a fixed +16%. An Exceptional Mk V weapon beats a Standard Mk VII. On armor the Mk health ignores grade, so there it's the other way round: grade barely counts.
6. **Price ignores both.** Sell value is the same for every Mk and grade.

**Jewelry** has the same root problem, but not the Mk one. Each piece is one modest stat (sidegrades on purpose, weaker than armor). Bug report 177 fixed its worst case: shares rounded to "+0", and most pieces under 1%. Its tier steps are each +50% of base, which reads clearly for most suffixes (+4% stagger resist a tier), but Fortitude moves only 0.5% a tier and Precision 1%. Jewelry has no Mk and no grade, so two pieces of a tier are always identical. That's by design and not part of this report.

## Part 4: options

Every option leaves Mk 0 exactly as it is. Bots are Mk 0 (two at Mk 1 and 2), so `swbfo_balance` and the per-map campaigns aren't affected by any of them (B and C change those two bots slightly). None touches weapon knobs, ShieldScale, the x1.6 vs heavy armor trade (`armor_weight` reads the class budget's health, not Mk health, and must keep doing so) or aim feel.

### Option A: show the Mk honestly (display only)

- The Mk health line reads to a tenth, names the piece alone, and gives the HP for the viewer's current loadout: "Mk health: +1.5% of max health (+10 for you)". Comparing with the equipped piece shows the difference: "(+1.0%, +6)".
- The gear panel's totals add "Mk health x1.27".
- **Effect:** every Mk step changes a visible number. Belt steps are still +0.5% (about +2.5 HP), so the report's "barely any difference" stays true; it's only stated plainly.
- **Knock-on:** none on balance. A tooltip and binding change.

### Option B: the Mk on the piece, as flat health, with a floor for small slots (recommended)

Replace the loadout-wide multiplier with health on each piece:

> piece health = grade x (slot share x class health + Mk weight x 0.1 x Mk x R)
>
> R = the class's health before marks: light 460, medium 500, heavy 540 (400 base + the class kit). A shield uses R = 500.

New Mk weights, keeping the shield's 0.30 (the Unarmored, in clothing, get only the shield's) and giving the four small slots a floor of 0.075:

| Slot | Shield | Chest | Leggings | Helmet | Boots | Gloves, biceps, bracers, belt |
|---|---|---|---|---|---|---|
| Today | 0.30 | 0.20 | 0.14 | 0.10 | 0.06 | 0.05 each |
| Proposed | 0.30 | 0.15 | 0.11 | 0.08 | 0.06 | 0.075 each |

The armor stat shares (mitigation, resists, flat health, mobility, crafting cost) keep today's `armor_slot_share`; only the Mk weights change.

Padded Belt health line (medium):

| Grade | Mk 0 | I | II | III | IV | V | VI | VII | VIII | IX | X |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Flawed | 7 | 10 | 13 | 17 | 20 | 24 | 27 | 31 | 34 | 38 | 41 |
| Standard | 7 | 11 | 15 | 18 | 22 | 26 | 30 | 33 | 37 | 41 | 45 |
| Fine | 8 | 12 | 16 | 20 | 24 | 28 | 32 | 36 | 40 | 44 | 48 |
| Exceptional | 8 | 13 | 17 | 21 | 26 | 30 | 34 | 39 | 43 | 47 | 52 |
| Today, Standard (flat + Mk HP) | 7 | 10 | 12 | 15 | 17 | 20 | 22 | 25 | 27 | 30 | 32 |

The screenshot's comparison becomes "Max Health: +21 (+8)" for the Mk III Exceptional against the Mk I.

Chests, Standard (Exceptional x1.16):

| Chest | Mk 0 | I | III | V | X | Step | Today at Mk X |
|---|---|---|---|---|---|---|---|
| Light | 17 | 24 | 38 | 52 | 86 | +6.9 | 109 |
| Medium | 29 | 36 | 51 | 66 | 104 | +7.5 | 129 |
| Heavy | 40 | 48 | 64 | 80 | 121 | +8.1 | 148 |
| Shield (any) | 0 | 15 | 45 | 75 | 150 | +15 | 150 |

- **Effect:** every armor piece's health line goes up at every Mk, by +3.8 HP on the small slots (+2.5 today) and +7.5 on a chest (+10 today). The tooltip's compare-with-equipped already shows "(+N)" on changed lines, so Mk upgrades show without new UI. The "(with a full kit)" line goes. "Sidegrade stats don't change with the Mk" (DESIGN.md) still holds.
- **Full kits barely change:** a whole Standard medium kit at Mk N has exactly today's health (500, 550, 650, 750, 1,000 at Mk 0, I, III, V, X). Light and heavy differ only through the shield, whose R is 500 where today it multiplies the wearer's 460 or 540: at Mk X a light kit gets +12 HP, a heavy kit -12. Mixed kits change a little: the small slots count more, the chest, leggings and helmet less.
- **Grade on the Mk part** (as weapons already have it): a full Exceptional Mk X medium kit goes from 1,032 to 1,096 HP (+6%), at Mk V from 774 to 806. This brings armor grade level with weapon grade: today an Exceptional weapon is +16% damage but an Exceptional kit is only +16% of its small flat health.
- **TTK:** unchanged for Standard full kits at every Mk. Fine and Exceptional kits get up to +6% health at Mk X, less below. Queued battles: bots are Mk 0, so no change. Players' Mk advantage over bots is the same for full kits.
- **Flat, not a multiplier:** Mk health no longer multiplies other flat health (a faction shield's +40, `test_heavy_armor`'s +100, any later +health perk). Percentage buffs still multiply everything.
- **Crafting, vendors, loot, roster:** no change to costs, prices, drops or `bot_roster.ini`. A small-slot piece's Mk is now worth crafting for its own sake.
- **Touches:** `core/src/items.cpp` (`resolve_gear` adds the Mk health for armor and shields, `build_loadout` drops the "marks" multiplier, a new `mark_health_weight` table beside `defense_mark_weight`, which stays for `armor_slot_share`), `items.h` comments, `godot/src/swbfo_store.cpp` (`mark_requirement` drops "health"), `game/ui/item_tooltip.gd` (drops the line), `core/tests/items_test.cpp` (the Mk X kit check), docs (DESIGN Mk tiers, ARMOR budget), the wiki export's armor pages if they show Mk health. No game data changes.

### Option C: a geometric Mk curve

> Mk scale = 2^(N/10): +7.2% every step, x2 at Mk X as now.

| Mk | 0 | I | II | III | IV | V | VI | VII | VIII | IX | X |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Linear (today) | 1.000 | 1.100 | 1.200 | 1.300 | 1.400 | 1.500 | 1.600 | 1.700 | 1.800 | 1.900 | 2.000 |
| Geometric | 1.000 | 1.072 | 1.149 | 1.231 | 1.320 | 1.414 | 1.516 | 1.625 | 1.741 | 1.866 | 2.000 |
| Difference | 0 | -2.6% | -4.3% | -5.3% | -5.7% | -5.7% | -5.3% | -4.4% | -3.3% | -1.8% | 0 |
| Laser Carbine | 71.2 | 76.4 | 81.8 | 87.7 | 94.0 | 100.8 | 108.0 | 115.7 | 124.1 | 133.0 | 142.5 |

- **Effect:** grade becomes a fixed distance in Mk steps at every Mk (Fine +1.1 steps, Exceptional +2.1, Flawed -1.2), so a higher Mk always beats a lower one by the same margin. It doesn't make the belt more visible: low steps get smaller (+5.1 damage at Mk I instead of +7.1).
- **Knock-on:** every Mk I to IX item gets up to 5.7% weaker (weapon damage, medpack heals, shield capacity and recharge, ship parts, Doctor's and Force garb, Mk health), and quartermaster prices follow `mark_scale` down. Mk 0 and Mk X don't change. In queued battles, players at mid Mk are up to 5.7% weaker against Mk 0 bots in damage and health. The two Mk 1 and 2 bots lose 2.6% and 4.3%. Save data is untouched (Mk is stored, not its scale). A one-line change in `mark_scale`, plus tests and the JEDI.md, SHIPS.md and TAILORING.md tables.
- Worth doing on its own merits only if the owner wants grade to stop overtaking Mk at high levels. Independent of A and B.

### Option D: the Mk on every line (mitigation and resists too)

> piece mitigation and typed resist x (1 + 0.03 N): x1.3 at Mk X.

- To hold the 2x curve in effective health, the health curve must then end lower, and differently by class: light x1.85, medium x1.77, heavy x1.67 (mitigation compounds more on heavier armor).
- A belt's mitigation still moves only 0.03 to 0.05 points a Mk (medium 1.4% to 1.9% over ten Mks), which mostly rounds away at a tenth.
- **Knock-on:** breaks "sidegrade stats don't change with the Mk", makes heavy armor's Mk worth more than light's, and changes TTK at every Mk above 0. **Not recommended.**

### Option E: milestone stats at set Mks

- At Mk IV, VII and X a piece gains a small second stat, as jewelry gains one from Duralloy: a set's identity perk grows, or a sidegrade stat (stagger resist, debuff resist) appears.
- **Effect:** a visible jump at three Mks, not at each one.
- **Knock-on:** power above the 2x curve (or the curve trimmed to pay for it), a stat per set to design for 26 sets, more tooltip lines. Better as a later layer, if wanted, than as the fix for this report.

### Not proposed: Mk scaling a set bonus

Armor has no set bonuses. The tooltip line that looks like one is the piece's Mk health (Option A or B fixes the label). Jewelry sets (Heroism) have no Mk to scale by.

## Part 5: recommendation

**Option B, with Option A's display fixes where they still apply.**

- Every armor piece's health line rises at every Mk, by at least +3.8 HP (medium; +3.5 light, +4.1 heavy), and the existing compare-with-equipped shows it. That answers "at least a bit of something to go up at each step" without breaking the 2x curve: full kits keep today's health at every Mk (within 12 HP for light and heavy).
- Grade then counts on armor as it does on weapons.
- No game data, bot, price or balance-campaign changes. TTK changes only for Fine and Exceptional kits, by at most +6% at Mk X.
- Option A's other part, showing shares to a tenth and in the gear panel, still helps shield capacity and the remaining percent lines.

C is a separate call about grade against Mk. D and E aren't needed for this report.

## Decisions for the owner

1. **Approve Option B** (Mk health on each piece as flat health), or keep the multiplier and take Option A only.
2. **Mk weights:** the proposed floor (small slots 0.075, shield kept at 0.30), today's weights (small slots +2.5 HP a step), or all eight armor slots equal (0.0875 each, +4.4 HP a step, the chest's Mk share cut by more than half).
3. **Grade on the Mk part:** yes, as weapons have it (+6% health for a full Exceptional Mk X kit), or no (grade stays on the flat part only).
4. **Reference health:** per class for armor (460 / 500 / 540, holds today's class ratios) and 500 for the shield, as proposed; or the shield's taken from the class worn (exactly today's full kits, a little more code in `build_loadout`); or one 500 for everything (light gets a little more from Mk, heavy a little less).
5. **Option C** (geometric curve): yes or no, independent of the rest.
6. **Sell value by Mk and grade** (today flat): leave it, or scale it by `mark_scale` x grade, which raises credit income from high-Mk loot up to about 2.3x.
7. **Jewelry:** leave as it is (recommended), or step Fortitude's and Precision's tiers up further.
