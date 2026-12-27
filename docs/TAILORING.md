# Tailoring rework

**Status: approved by the user 2026-12-17 (decisions below); built 2026-12-17. Waiting: the simulator's Force garb, once it has saber bots (Plan, T3).** The user asked for it on 2026-12-17. Today a Tailor's clothing does one thing: its grade brings stamina back a little faster, which makes the Tailor a weaker Armorsmith. This plan gives the Tailor three lines of clothing. Each has its own job, and none of them is armor.

## The user's rules (2026-12-17)

- No Tailor piece gives damage mitigation (general) or health. That includes Mk: a Tailor's Mk never gives the Mk health that armor's does.
- **Trade garb** (non-combat) has benefits that are creative, not numbers that scale, and takes **no Mk**.
- **Doctor's and Force garb** help those professions, and they **scale by Mk** as gear normally does. On top of that they may boost **shielding**, and resist a **narrow, fitting damage type**.
- Force garb is **never a known or sold blueprint**. Its blueprints **drop from late-game Force-using NPCs**.
- Some gear keeps the **stamina-regen angle**.
- The user's calls on the draft (2026-12-17): the trade garb list as drafted; Beast Friend for creatures up to the wearer's highest profession level, capped at 90 (still useful at low levels, never against the top creatures); trade garb **keeps** the stamina-by-grade too; Force blueprints about 2% a kill.

## The three lines

| Line | What it is | Mk | Grade does | Made by |
|---|---|---|---|---|
| **Everyday clothing** | Most of today's 152 pieces, the species clothing and the backpacks: the Unarmored's kit, with mix-and-match signature pieces (2026-12-26) in the style sets and iconic species pieces (no health or general mitigation) | no | stamina back faster, as now (`clothing_stamina_mult`, Couturier) | any Tailor: the starters and one plain piece per slot known; style sets and species pieces from blueprints |
| **Trade garb** | 14 named pieces, each with one non-combat effect | no | stamina back faster, as everyday clothing's (user, 2026-12-17) | Cargo Vest & Workman's Gloves default-known; the other 12 from themed town quartermasters (2026-12-26, `Grandfather = yes`) |
| **Doctor's garb** and **Force garb** | new pieces with stats for that profession, plus shielding and one resistance | yes, gated by the **wearer's** Doctor or Force level | scales the stats, as armor's grade does | Doctor's starters (slacks, shoes) default-known; Field Surgeon's Kit (Coronet, Honored) and Field Medic's Pack (Dathomir Science Outpost, Honored). Force garb: dropped blueprints only |

Shared rules:

- Only the **gear panel** counts. In the Cosmetic Override a piece only shows, as for all equipment.
- Trade garb and Doctor's and Force garb are clothing: worn, they count toward being unarmored, like every clothing piece. Wearing them in a combat loadout is the trade-off. A crafting or gathering outfit is a loadout of its own.
- A trade effect doesn't stack with itself: two pieces with the same effect count once.
- An effect must never repeat a trainer perk's. Garb adds a way to play; it doesn't hand out a perk without spending the cap.

## Trade garb

These are existing Galaxies pieces whose names already say who they're for. Each takes the effect below (`Garb = <effect>` on the item). No Mk; its grade still brings stamina back faster, as all clothing's. Every other piece stays everyday clothing.

| Piece (id) | Slot | For | Effect | Where it hooks in |
|---|---|---|---|---|
| Workman's Belt (`cloth_belt_s04`) | belt | crafters | **Field Workshop**: craft your profession's schematics anywhere, with no station, out of combat (not droids). The inventory's Material Vault button becomes a Field Workshop button. What you make that way can't come out above Standard, and Focus does nothing. | `at_crafting_station`, grade roll |
| Workman's Gloves (`cloth_gloves_s11`) | gloves | crafters | **Steady Hands**: an item that rolls Flawed rolls again, once (each item of a batch). | grade roll (`grade_odds`) |
| Crafter's Pants (`cloth_pants_s29`) | leggings | crafters | **Apprentice's Share**: group members within 10 m trained in the same crafting profession get a quarter of the experience for what you craft. | craft XP |
| Sunguard (`cloth_hat_s10`) | helmet | Surveying, Foraging | **Prospector's Eye**: pinning a resource on the scanner (the Pin key) sets a waypoint at its richest spot within 250 m. The scanner's own reading reaches 48 m. | `scan_terrain`, hub_ui `pin_scanner` |
| Labor Jacket (`cloth_jacket_s15`) | chest | gatherers, Salvaging | **Heads Down**: while you extract, harvest or salvage (a channel), creatures and outlaws notice you only from 5 m. | channels, `notice` |
| Bristle Hide Belt (`cloth_belt_s18`) | belt | anyone in the wilds, Creature Handler | **Beast Friend**: creatures up to your highest profession level (at most 90) don't attack you first (outlaws still do). Hitting one, or your companion attacking one, ends it for that creature. | creature aggro |
| Cloak (`cloth_robe_s05`) | chest | travellers | **Traveller's Cloak**: shuttle, starport and camp-flight tickets cost nothing. A player city's own shuttle fee is still paid. | `travel_fare`, offworld fares |
| Cargo Vest (`cloth_vest_s09`) | chest | anyone | **Courier**: 26 terminal missions at once, not 25. | `max_active_missions` |
| Decorative Headdress (`cloth_hat_s13`) | helmet | Entertainer | **Parade**: moving doesn't stop a performance; sprinting still does. (There's no walk: players move at run speed.) | performance stop on moving |
| Flared Jacket (`cloth_jacket_s26`) | chest | Entertainer | **Holo-Star**: a holo-emitter records your performance at full speed, not half. | holo-emitter |
| Suit Jacket (`cloth_jacket_s11`) | chest | Merchant | **Fixer's Suit**: any vendor buys from you what a junk dealer would, at the junk dealer's price. Convenience only: nothing new can be sold. | vendor sell |
| Chef's Apron (`cloth_apron_chef_s01`) | chest | Chef | **Banquet**: dishes you cook come out as platters. Eaten, one gives its Well Fed to your group within 15 m too. | food craft (json `"platter"`), eating |
| Tipless Gloves (`cloth_gloves_s06`) | gloves | Sabacc | **Card Sharp**: in a match against the house (never against a player), you see the house's next draw. | `server_sabacc` |
| Grand Mayoral Robe (`cloth_robe_s12`) | chest | Politician | **Civic Office**: inside your city's limits, the datapad's Structures tab has a City Hall button that opens the hall's page. | datapad, structure screen (H8) |

ASSUMPTION: the pieces are picked by name; the effects are a first set, to swap or extend in play. Left out: a Pilot piece (calling a vehicle is already instant, so "Hot Start" has nothing to speed up).

## Doctor's garb

This is the Tailor's **Medical Garb** family: open schematics any Tailor can make from level 1, at any Mk up to the crafter's (`craft_max_mark`). The **wearer's Doctor level** caps the Mk that counts (`mark_profession` = doctor, `can_use_mark`). Its stats are the Doctor's, plus shielding and **bio** resistance (a doctor's own hazard). New items reuse Galaxies models, and the Doctor's Dress joins the line.

The values below are Mk 0, Standard. Mk X doubles them (`mark_scale`), and grade scales them as armor's does (`grade_stat_mult`).

| Piece | Slot | Model | Stats |
|---|---|---|---|
| Doctor's Dress (`cloth_dress_s19`, joins the line) | chest | its own | heals given +8%, Deflector Shield capacity x1.05, bio resistance +0.06 |
| Surgeon's Gloves | gloves | Long Uniform Gloves | heals given +4%, Doctor cooldowns x0.96 |
| Medic's Belt | belt | Small Pocket Belt | Doctor cooldowns x0.95, bio +0.03 |
| Field Medic's Pack | back | Tech Pack | Deflector Shield recharge x1.06, heals given +3% |
| Orderly's Slacks | leggings | Work Slacks | bio +0.04, Deflector Shield capacity x1.03 |
| Clinic Shoes | boots | Casual Shoes | bio +0.03, Deflector Shield recharge x1.03 |

A full set at Mk 0 gives heals +15%, cooldowns x0.91, bio +0.16, and Deflector Shield capacity x1.08 and recharge x1.09. At Mk X it gives about heals +30%, cooldowns x0.82 and bio +0.32.

- **Shielding is a multiplier on the worn Deflector Shield.** Without a shield it does nothing, so garb never becomes a second health bar.
- **New stats:** `heal_given` (times what the Doctor's abilities heal: dart, dressing, splash, lingering, revive) and `doctor_cooldown` (times the Doctor's abilities' cooldowns). Both are narrow on purpose: `ability_cooldown` would speed up every profession's buttons.

ASSUMPTION: every value is a starting point, to tune in play.

## Force garb

This is the Tailor's **Force Garb** family: every schematic is a `Blueprint = yes`, sold by no quartermaster, never basic, and never known at the start. A piece's Force stats count only for a wearer the Force is open to (`ProfessionDef::unlock`). The **wearer's Force level** caps the Mk that counts. Its stats are the Force pool's and Force powers', plus shielding and **electro** resistance (Force Lightning). Robes cover the legs (`Covers = leggings`). Every species wears the robes. Galaxies' Wookiee, Ithorian and Trandoshan cuts (`robe_jedi_*_wke`, `ith_robe_jedi_*`, `*_trn`) are look-only, for later: they need a per-species model on one item.

| Blueprint | Pieces | Slot | Stats (Mk 0, Standard) |
|---|---|---|---|
| Padawan Robe | `robe_jedi_padawan` | chest | Force pool +4%, Force regen +4%, electro +0.04, Deflector Shield capacity x1.04 |
| Jedi Robes | `robe_jedi_light_s01` to `s05` (five looks) | chest | Force regen +8%, Deflector Shield recharge x1.06, electro +0.05 |
| Dark Robes | `robe_jedi_dark_s01` to `s05` (five looks) | chest | Force powers +6%, Force pool +5%, electro +0.05 |
| Ascetic's Hood | Large Headwrap model | helmet | Force regen +3%, electro +0.02 |
| Meditation Wraps | Wrapped Boots model | boots | Force pool +3%, electro +0.02 |
| Ascetic's Gloves | Long Leather Gloves model | gloves | Force powers +3%, Deflector Shield capacity x1.02 |
| Jedi Sash | Dark Sash model | belt | Force powers +2%, Force regen +2%, electro +0.02 |

- **New stat:** `force_power` (times what Force powers deal and heal: Push, Pull, Choke, Lightning, Heal). Sabers and Saber Throw aren't touched, so the saber balance target ([JEDI.md](JEDI.md), J7) holds. The balance simulator has no Force users yet; its saber bots ([JEDI.md](JEDI.md), J7, next) should wear the garb.
- **No light or dark side** ([JEDI.md](JEDI.md)): the light and dark robes are two leanings (regen and shielding, or pool and power), not sides.

### Where the blueprints drop

They come from every humanoid type with a Force special (`force*` or `mindblast` in `Specials`): 63 types, levels 80 to 94. The roll is in code at the kill (loot.h `roll_force_garb_drop`), not `Rare =` lines, because six of their loot tables are shared with foes who aren't Force users. The blueprints are `[blueprint]` sections with `Drop = yes` (no Town, Group or Faction, never sold):

- Dathomir: the Nightsisters and Singing Mountain Clan.
- The Spider Clan and Kymeri witches (Dathomir themepark).
- Axkva Min's stronghold.
- The Exar Kun cult, and Exar Kun's dungeon and spirits.
- The Dark Jedi Acolytes.

The Force Kliknik (a creature) doesn't count. The odds are 0.25% a blueprint a kill (the Padawan Robe 0.5%), and twice that from a boss (`Boss = yes`). That's about 2% for any of the seven a kill. They're tradeable: a Force user who finds one can sell it or hand it to a Tailor.

- Visibility ([JEDI.md](JEDI.md), Kept out of sight): Force garb shows in no Tailor's list until they hold its blueprint, and the blueprints drop only from level-80+ foes. So a new player never sees it. A Tailor who isn't a Force user can still make it for those who are.

ASSUMPTION: the values and the odds are starting points, to tune in play.

## What changes for the Tailor

- **Perks** ([PERKS.md](PERKS.md#tailor)) stay, with these changes:
  - Fine Stitching, Masterwork Clothing and Couturier now matter for all three lines: everyday clothing and trade garb (stamina), Doctor's and Force garb (stats). Couturier's "twice its bonus" doubles the grade's step on those two lines too.
  - Lining Specialist, Contract Tailor, Master Dyer, Production Line, Focused Experimentation and Seasoned Tailor are unchanged.
- **Mk:** `item_takes_marks` takes Doctor's and Force garb. Their Mk scales their own modifiers (adds and multipliers, as a Deflector Shield's), never Mk health (`mark_health_weight` skips clothing, and `resolve_gear` gives it to armor and shields only).
- **Crafting orders:** a clothing order may name trade garb (graded as clothing). Doctor's garb may come at a Mk, as weapons and armor do.
- **Quartermasters:** finished Doctor's garb isn't sold (the Tailor's work, as clothing today), and Force garb never is.
- **Progression & Unarmored signature pieces (2026-12-26):**
  - **Style sets:** Formal Wear (Theed, Friendly), Desert Wear (Bestine, Friendly), Cold Weather Wear (Deeja Peak, Friendly), Workwear (Kor Vella, Honored), Military Surplus (Rori Rebel Outpost, Honored), Spacer Fashions (Lok Scrapyard, Honored), plus drop-only Casual Wear, Outlaw's Leathers, Traveller's Robes, and Expedition Packs. Each style set now carries 2–3 mix-and-match Unarmored signature pieces (mobility, evasion, stealth, piloting, anti-CC, cooldowns, shield tech, XP/FP — never health or mitigation), alongside starters (Alliance Flight Jacket, Bantha-Hide Boots) and four iconic species pieces (Wookiee Life Day Robe, Wookiee Traveller's Helm, Ithorian Merchant's Robe, Ithorian Ceremonial Garb).
  - **Trade & Doctor's garb:** Cargo Vest, Workman's Gloves, Orderly's Slacks, and Clinic Shoes remain default-known starters; the other 12 Trade Garb pieces, Field Surgeon's Kit (Coronet, Honored), Field Medic's Pack (Dathomir Science Outpost, Honored), and Tribal Waist Pack (Dathomir Trade Outpost, Honored) moved to town quartermaster blueprints (`Grandfather = yes`). Force garb's drop-only odds are unchanged.
- **Owned copies:** a piece that becomes trade garb keeps its grade's stamina and gains its effect. A Doctor's Dress already owned becomes Mk 0 of the line.

## Plan

- **T1, data and stats.**
  - `Garb =` on clothing, with the effects listed in one table (id, name, tooltip line).
  - `GarbLine = doctor | force` with Mk.
  - `item_takes_marks` and the Mk scaling of adds and multipliers in `resolve_gear`, gated by `mark_profession`.
  - The Force unlock gate.
  - The new stats `heal_given`, `doctor_cooldown` and `force_power`, wired where the Doctor's heals and cooldowns and the Force powers are worked out.
  - Tooltips, and the wiki and Data Pond schema (derive.py).
- **T2, Doctor's garb:** items, the Medical Garb family, Doctor's Dress into the line, and tests.
- **T3, Force garb:**
  - Items and blueprints.
  - Export of the robe models and their species cuts (`swgtool export-items`, rebuild_imported_assets.py).
  - The drop roll at the kill (`force_user_level`, `roll_force_garb_drop`), and items_test checking it.
  - The simulator's Force roster: waits for J7's saber bots. The robe models are exported (both genders, `export-items`).
- **T4, trade garb:** the 14 effects, each in its system, with a test each.
- **T5, docs:** CRAFTING.md (the Tailor's clothing, Grades, Mk tiers), ARMOR.md (the classes table), PERKS.md (Tailor), PROFESSIONS.md (Tailor, Doctor), JEDI.md (garb), and the site's guide and wiki pages.

## Open

- Nightsister clothing (shirts, pants, hats, boots, dress) is a single model, likely for one body only. The Singing Mountain Clan's has no worn model in the 2005 data. Both are left out until there's a gender rule for items ([CRAFTING.md](CRAFTING.md), Open).
