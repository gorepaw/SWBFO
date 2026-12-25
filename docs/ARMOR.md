# Armor

Every armor set in Galaxies, sorted into our three armor classes, and how we turn them into items. Gear rules (Mk tiers, grades, the 2x curve) are in [Design](DESIGN.md#weapons-and-loadouts); the armor professions are in [Professions](PROFESSIONS.md). Weapons, done first, are in [Weapons](WEAPONS.md).

## The classes and slots

| Class | Profession | What it's for | Today's sets |
|---|---|---|---|
| None (clothing) | Unarmored | The fastest feet and deepest stamina | tunic, jacket, pants, boots; 152 Galaxies pieces the Tailor makes ([CRAFTING.md](CRAFTING.md)); a Wookiee's and an Ithorian's own (below); trade, Doctor's and Force garb ([TAILORING.md](TAILORING.md): no health or general mitigation) |
| Light / Recon | Light Armor | Mobility, stamina; electro and bio | Padded ✅ (the basic), Ubese ✅ |
| Medium / Battle | Medium Armor | Balanced; laser and ballistic | Bone ✅ (the basic), Stormtrooper ✅ |
| Heavy / Assault | Heavy Armor | Protection at a slower pace; explosive, melee, ballistic | Chitin ✅ (the basic), Bounty Hunter ✅, Composite ✅ (endgame) |

A loadout's armor class is its pieces' majority, and that class's profession is the one that levels and applies (`loadout_armor_class`).

The worn slots are helmet, chest, leggings, boots, gloves, biceps, bracers, belt and back (a backpack: below); the Deflector Shield has its own. The Cosmetic Override also has a Bodysuit slot (below). Biceps and bracers are one item each, worn as a left and right pair. Every species wears every slot for its statistics; what a body can't show (a Wookiee's or Ithorian's armor, a Trandoshan's gloves and boots) only affects what shows.

### Everything is equipment

There are no cosmetic-only items but one, the bodysuit. Armor and clothing are equipment, and what one does depends on where it's slotted:

- **In the gear panel** it's worn for its statistics, and shows.
- **In the Cosmetic Override panel** it only shows, in place of what the gear has in that slot. The override has the same worn slots as the gear.

Clothing is worn like armor, with no armor's statistics: a loadout mostly in clothes is unarmored (its pieces count toward the majority as "none"). Quartermasters sell their faction's equipment for Faction Points. (`item_fits_slot`, `resolve_worn_models`; old saves' cosmetic items become the equipment, or bodysuit, they showed.)

**Species clothing.** Galaxies cut clothing for Wookiees and Ithorians, whose bodies the standard clothing doesn't fit. Ours so far is their starter clothes (2026-12-06): the Wookiee Hide Jerkin and Decorative Waist Wrap (`cloth_shirt_wke_s01`, `cloth_skirt_wke_s01`), and the Ithorian Long Sweater and Striped Pants (`cloth_shirt_ith_s01`, `cloth_pants_ith_s01`, Galaxies' default Ithorian outfit). Each is `Species =` its species, so only they wear it. It shows where their bodies hide the rest, and it's exported on their own body. A new Wookiee or Ithorian starts in their pair instead of the tunic, pants and boots, and without the spare jacket (`starter_clothes`, `ensure_starter_kit`). The character creator shows them in it too. Like the tunic, each sells for 40 credits, and any Tailor makes them (the Shirts and Trousers families).

The rest of what Galaxies cut for them is in too (2026-12-06): 112 pieces, every one both genders have and Galaxies names. They're 15 Wookiee pieces (shirts, waist wraps, gloves, hoods, a traveller's helm and the Life Day robe) and 97 Ithorian ones (shirts, trousers and shorts, skirts, jackets, vests, belts, bandoliers, hats, gloves, robes, dresses, bodysuits and a chef's apron and hats). They're made only by a Tailor holding the blueprint, which city quartermasters sell, one blueprint for each kind of piece (`city_quartermasters.ini`, Species clothing; [CRAFTING.md](CRAFTING.md), The Tailor's clothing). None is sold at a vendor. The floor-length robes and dresses and the bodysuits cover the legs (`Covers = leggings`). Left out: necklaces (jewelry isn't drawn) and underwear, and the Wookiee shoulder pads (Galaxies never named them). The Ithorian backpacks are in (below).

**The one exception: bodysuits.** A bodysuit (`Kind = bodysuit`) is a whole-body model, one of Battlefront II's soldiers, that can't be split into pieces. It's a look only: it goes only in the Cosmetic Override's Bodysuit slot, and shows in place of everything else, gear and override alike. It has no statistics, so what a loadout plays like is always its pieces. No other item is look-only: a new look is a piece of equipment.

### Backpacks

The back slot (2026-12-12) holds a backpack: clothing with `Slot = back`, in the gear or the Cosmetic Override like any worn piece. It isn't a piece of a kit: it has no armor share, and it doesn't count toward being unarmored. Its `Modifier` lines count, as jewelry's do, and they're sidegrades: more ammunition carried, stamina back faster, noticed from less far. A Tailor's grade adds its stamina as for other clothing (`build_loadout`). These are Galaxies' backpacks, each with both genders' models (`game/items/swg_catalog.ini`, Backpacks):

| Pack | Modifiers | Made by |
|---|---|---|
| Travel Pack | ammunition x1.20 | any Tailor, level 15 |
| Military Travel Pack | ammunition x1.10, stamina back x1.03 | any Tailor, level 15 |
| Tech Pack | stamina back x1.06 | any Tailor, level 15 |
| Bounty Hunter Pack | ammunition x1.15, stamina back x1.015 | any Tailor, level 15 |
| Spec-Ops Pack | ammunition x1.10, noticed from x0.92 as far | any Tailor, level 15 |
| Tribal Waist Pack (Singing Mountain Clan) | stamina back x1.04, effect resistance +2% | any Tailor, level 45 |
| Marine Armor Backpack | ammunition x1.25, run speed x0.99 | any Tailor, level 45 |
| Chiss Poacher Backpack | noticed from x0.90 as far, ammunition x1.05 | any Tailor, level 45 |
| The Ithorian Travel, Military, Hunter and Spec-Ops Packs | as the packs they're cut from | a Tailor with the Ithorian Packs blueprint (Dantooine's Agro Outpost, Honored) |
| Lok Revenant Backpack | ammunition x1.15, stamina back x1.03, effect resistance +2% | nobody: the Kusaks' collection's reward ([THEMEPARKS.md](THEMEPARKS.md), T2) |

Wookiees and Ithorians wear any pack for its statistics, but a standard one doesn't show on them; an Ithorian's own does. The rates are ASSUMPTIONs, to tune in play. Left out: Galaxies' Scout Trooper and Snowtrooper backpacks, which name no object of their own.

A jetpack in the loadout's Tactical slot ([Weapons](WEAPONS.md), gadgets) takes the back's look (2026-12-22, at the owner's request, so the two don't show at once): the back slot's pack, the gear's or the Cosmetic Override's, isn't shown while it's there, though its modifiers still count. The Mandalorian jetpack shows Galaxies' own jetpack model there (Boba Fett's, from its jetpack vehicle). Battlefront's packs show none of their own: in a match their soldiers' bodies have them.

### Jewelry

Jewelry (`Kind = jewelry`, 2026-12-06) has four gear slots: a neck, a wrist and two rings (`Slot = neck`, `wrist` or `ring`). It's the user's choice for the Legacy's quest jewelry. It isn't drawn, so the Cosmetic Override has no jewelry slots, and it's equipment like the rest. Its `Modifier` lines are sidegrades, never raw damage or health: mitigation, energy, roll cost, stagger resistance, ability cooldown and effect resistance, from Galaxies' attributes at the fixed rates `game/items/legacy_rewards.ini` lists (to tune in play). It comes from quests (the Legacy's seven pieces) and, rarely, from bosses (2026-12-06): a named elite or lair boss (`Boss = yes` on its type, 141 of them) now and then carries a piece of `game/items/jewelry_drops.ini`'s, 5% of kills at level 1 to 12% at 100 (`roll_jewelry_drop`; ASSUMPTIONs, to tune in play). Those 90 pieces come in five tiers by the least level of a boss that drops them (Bronzium 1, Chromium 20, Duralloy 40, Phrik 60, Corusca 80), in the three slots and six suffixes; of the tiers a boss has reached, the higher are likelier. There's no jewelry crafting (the user's choice), which leaves the best armor and weapons mostly crafted.

**Jewelry's stats (bug report 177, 2026-12-20).** At Galaxies' attribute rates most pieces gave under 1%, and the tooltip showed a stagger resistance of 0.03 as "+0": the Bronzium Bracelet of Strength looked worthless. The tooltip now shows shares (stagger, slow, knockback and debuff resistance, mitigation) as percents, to a tenth where they aren't whole (`ItemTooltip.format_modifier`), and the pieces are stronger. Each suffix has a first stat, its base times the tier's scale (Bronzium x1, Chromium x1.5, Duralloy x2, Phrik x2.5, Corusca x3), and from Duralloy a second stat (x1, x1.25, x1.5 of its base). The table is in `game/items/jewelry_drops.ini`'s header:

| Suffix | First stat: Bronzium / Chromium / Duralloy / Phrik / Corusca | Second stat: Duralloy / Phrik / Corusca |
|---|---|---|
| Fortitude | mitigation +1 / 1.5 / 2 / 2.5 / 3% | healing received +4 / 5 / 6% |
| Endurance | max energy +4 / 6 / 8 / 10 / 12% | energy regen +4 / 5 / 6% |
| Agility | roll stamina cost -6 / 9 / 12 / 15 / 18% | sprint drain -4 / 5 / 6% |
| Strength | stagger resist +8 / 12 / 16 / 20 / 24% | blast knockback resist +10 / 12.5 / 15% |
| Precision | ability cooldowns -2 / 3 / 4 / 5 / 6% | ammunition carried +4 / 5 / 6% |
| Fortune | debuff resist +4 / 6 / 8 / 10 / 12% | slow resist +8 / 10 / 12% |

Stagger resistance shortens every stagger and knockdown you take (a melee hit, a parried swing, a shoulder charge, a creature's or boss's knockdown) by its share: +8% is 8% shorter. Four Corusca pieces of one suffix are about a strong trainer perk's worth, and mitigation, the strongest stat, tops out at +12% over four, under half of a heavy kit's general mitigation. Quest jewelry and the Heroism set sit on the same ladder: p points of a Galaxies attribute are its base times (p + 3) / 6, so 3 points is Bronzium's value and 15 Corusca's (`legacy_rewards.ini`'s header). A jewel's stats come from its definition, never from the copy, so every piece already owned has the new ones. `loot_test` checks that no jewel has a stat under 1% (a share) or 2% (a multiplier). The values are ASSUMPTIONs, to tune in play.

Instruments (`Kind = instrument`, 2026-12-06) have one gear slot, **Instrument**: what a Musician plays when they perform, drawn only while they play (in the hands, or set down before them). Like jewelry it has no place in the Cosmetic Override, and it's equipment: each rare one adds audience reach, Inspiration or tips (PROFESSIONS.md, Instruments).

## The sets

Galaxies has 285 armor templates but 234 models: crafted, quest, "reinforced" and "insulated" variants reuse a base model. They make **26 sets** (and two fragments, below), most with 9 or 10 pieces. ✅ marks the sets in our catalog: every light, medium and heavy set, one item for each model (a pair of biceps or bracers is one item), 150 pieces in all. Their item ids are `armor_<set>_<slot>` (`armor_katarn_helmet`, `armor_marauder_raider_belt`); a set's second chest is `armor_ubese_jacket` or `armor_marine_chest_rebel` (from the Alliance quartermaster).

The class each set is in comes from our armor professions where they name it, and from Galaxies' own descriptions otherwise ("heavy armor", "lightweight", "light, modern combat"). Galaxies' own category (recon, battle, assault) is on the server, not in the client files we have. ASSUMPTION marks a guess.

### Light / Recon (6)

| Set | Models | Pieces | Notes |
|---|---|---|---|
| Padded ✅ | `armor_padded_s01_*` | 10 | The basic light set since 2026-12-24 (was medium) |
| Ubese ✅ | `armor_ubese_*` | helmet, shirt or jacket, pants, boots, gloves, bracers, bandolier | Two chest pieces (shirt, jacket); no biceps. The bandolier fills the belt slot |
| Tantel ✅ | `armor_tantel_skreej_*` | 9: no belt | "Padded Tantel" variants reuse the models |
| Scout Trooper ✅ | `armor_scout_trooper_*` | 10 | Empire |
| Marauder (nomad) ✅ | `armor_marauder_s02_*` | 9: no belt | "Lightweight, cheap, mobile" in Galaxies |
| Mabari Armorweave ✅ | `armor_zam_wesell_*` | helmet, chest, pants, boots, gloves, belt | Zam Wesell's; no biceps or bracers. ASSUMPTION: light (a mercenary's) |

### Medium / Battle (7)

| Set | Models | Pieces | Notes |
|---|---|---|---|
| Bone ✅ | `armor_bone_s01_*` | 9: no belt | Crafted from creature bone. The basic medium set since 2026-12-24 (was light) |
| Stormtrooper ✅ | `armor_stormtrooper_*` | 10 | Empire. "Reinforced" variants reuse the models |
| Marine ✅ | `armor_marine_*` | 9, plus a backpack | A Rebel chest plate too (`armor_marine_chest_plate_rebel`). Nashal's blueprint (Honored) since 2026-12-24 (Jabba's for a few hours before) |
| Rebel Battle ✅ | `armor_rebel_s02_*` | 9: no belt | Rebellion |
| Katarn (clone commando) ✅ | `armor_clonetrooper_*` | 10 | Clone Wars. Three paint schemes (Imperial, Rebel, neutral) on one model, below; ASSUMPTION: medium |
| Marauder (raider) ✅ | `armor_marauder_s03_*` | 9, plus a double bandolier | ASSUMPTION: medium |
| R.I.S. ✅ | `armor_ris_s01_*` | 9: no belt | A high-end crafted set. ASSUMPTION: medium |

### Heavy / Assault (7)

| Set | Models | Pieces | Notes |
|---|---|---|---|
| Chitin ✅ | `armor_chitin_s01_*` | 9: no belt | Crafted from insect shells. The basic heavy set since 2026-12-24 (was light, Nashal's blueprint) |
| Bounty Hunter ✅ | `armor_bounty_hunter_*` | 10 | Jabba's blueprint (Honored). Medium until 2026-12-24, then the basic heavy set for a few hours, until Chitin replaced it (the owner: too impressive for a basic). Crafted variants reuse the models |
| Composite ✅ | `armor_composite_s01_*` | 9: no belt | "A heavy armor type" in Galaxies. Endgame since 2026-12-24: twice the price, its blueprint drop-only (below) |
| Rebel Assault ✅ | `armor_rebel_s03_*` | 9: no belt | Rebellion |
| Shock Trooper ✅ | `armor_shocktrooper_*` | 10 | Empire (Galaxies' assault trooper) |
| Mandalorian ✅ | `armor_mandalorian_*` | 10, with shoes for boots | |
| Marauder (warlord) ✅ | `armor_marauder_s01_*` | 10 | ASSUMPTION: heavy, the third of the three marauder sets |

### Species sets (6) ✅

Galaxies gives Wookiees and Ithorians, whose bodies can't show the standard armor, their own sets: three each, one per class. They aren't items: each piece is a catalog `[species_armor]` section (species, class, slot, model), exported on its species' own body.

| Set | Species | Class | Pieces |
|---|---|---|---|
| Kashyyykian Ceremonial | Wookiee | Light ("some protective value") | chest, leggings, bracers |
| Kashyyykian Black Mountain | Wookiee | Medium ("moderate") | chest, leggings, bracers |
| Kashyyykian Hunting | Wookiee | Heavy ("a high level of protection") | chest, leggings, bracers |
| Ithorian Sentinel | Ithorian | Light (ASSUMPTION) | 7: no belt; biceps and bracers a pair each |
| Ithorian Guardian | Ithorian | Medium (ASSUMPTION) | 7 |
| Ithorian Defender | Ithorian | Heavy (ASSUMPTION) | 7 |

### Bodysuits (86)

Battlefront II's characters, every soldier, hero and native model in its side files, worn whole, as looks (above), from their faction's quartermaster (`suit_<side>_<name>`; ranks Neutral to Exalted, a hero at Exalted for 500 FP). The Rebel pilot and fleet trooper and the Imperial TIE pilot and AT-AT driver are the themeparks' quest rewards instead, and nobody sells them (2026-12-21, one source per item: [BLUEPRINT_SOURCES.md](BLUEPRINT_SOURCES.md)):

- **Rebellion (20):** the Rebel soldier, vanguard, engineer, marksman, pilot and fleet trooper; the Hoth trooper and marksman; the Bothan spy; the Wookiee warrior; the Ewok warrior and hunter (Endor's); Luke Skywalker (Jedi, Hoth, disguised), Han Solo (and disguised), Princess Leia, Chewbacca; Galaxies' C-3PO.
- **Empire (14):** Galaxies' Stormtrooper Armor Suit, and Battlefront's stormtrooper, shock trooper, scout trooper, gunner, officer, TIE pilot, snowtrooper, AT-AT driver and commander, dark trooper; Darth Vader, the Emperor, Boba Fett.
- **Republic (26):** the Phase I and II clones, heavy trooper, both jet troopers, ARC trooper, clone commander, Phase I pilot, sharpshooter, armored and space pilots, the Felucia trooper; the Gungan warrior; the Naboo guards (red and blue), the Queen of Naboo, the Jedi Temple's security officer; the Kashyyyk Wookiee warrior; the Jedi Knight; Anakin Skywalker, Obi-Wan Kenobi, Mace Windu, Yoda, Aayla Secura, Ki-Adi-Mundi; Galaxies' R2-D2.
- **Separatists (21):** the B1, B2 and MagnaGuard; the droideka (Battlefront's special unit, at Revered for 300 FP, with its twin blasters and its own Droideka Deflector Shield beside it); the B1's five Battlefront recolors (engineer, pilot, assault, marine and assassin droids) and six Galaxies B1s in its markings (security, fleet, desert and jungle camouflage, commander, shadow: below); the Geonosian warrior; the Sith acolyte; Count Dooku, Darth Maul, General Grievous, Jango Fett.
- **Natives (5, `Faction = neutral`):** no faction's: their towns' quartermasters sell them, for credits at a standing with the town (`[offer]`, [CRAFTING.md](CRAFTING.md), City quartermasters): each at Exalted (20,000 Cr): the Jawa at Mos Taike (Battlefront's, and Galaxies' own as the Jawa Trader), the Tusken Raider at Anchorhead, the Gamorrean guard at Mos Espa, the wampa at Dathomir's Trade Outpost (Galaxies has no ice world).

Exported by `bf2tool export-character` (the rebuild's `swg` phase, named by the catalog's `Model = characters/<name>/`): a model's name, or a soldier class's where it recolors a shared model (`OverrideTexture`: the Naboo guards, `gar_inf_soldier` red and `gar_inf_vanguard` blue). With `--swg`, each is given the Galaxies clips a species body has (every dance and instrument loop, swimming, empty-handed and melee, and what actions play, `action_looks.ini`: surveying, crafting, healing), retargeted from Galaxies' human skeleton onto its own (`retarget::retarget_to_battlefront`), so a player in a bodysuit dances, plays and works on screen as anyone does. Every body takes them but General Grievous (no spine bones for the mapping). Socials' emotes (`/wave`) aren't given yet: they play on species bodies only. Left out: the Wookiees' dreadlocks (attachments, no body), the cloaked Anakin (his cloak is cloth, which isn't exported, so he's the plain Anakin), the acklay (a quadruped several times a person's size, which Battlefront's soldier animations can't move), and Battlefront's R2-D2 and probe droid (vehicles' and props' models; Galaxies' R2-D2 is in, below). The droideka (a `walkerdroid`, not a soldier) is exported with its own bank's clips instead of the soldier and Galaxies clips (`<body>_<clip>`: idle, fold, unfold, roll, turns and its steps, the unnamed ones by hash); `soldier.gd` walks it on its steps, folds it above a run's pace and spins the ball as it goes, and draws no held weapon (its blasters are its arms). Cloth isn't exported, so the Queen of Naboo shows without her skirt and tassels, and the Sith without his cape.

Galaxies' own bodies (the rebuild's `GALAXIES_BODIES`: its battle droid, C-3PO and Jawa, `characters/swg_battle_droid/`, `swg_c3po/`, `swg_jawa/`) are exported by `swgtool export-character` as the Stormtrooper Armor Suit is, Battlefront's soldier clips retargeted onto them, and the Galaxies clips retargeted from the human's skeleton onto theirs (`retarget::retarget_galaxies`), and Battlefront's saber banks in a melee file beside them (`--bf2-sabre`, as a species has: what melee combos and the melee stance play). Battlefront's own bodysuits share one melee file, the banks on its soldier's bones (`characters/bf2_melee/`, `bf2tool export-character --saber-banks`), which `game/rendering/emote_clips.gd` lays on any of them as Battlefront does, the hips where its own stand: every bodysuit fights with the same Battlefront melee as the normal body (bug report 70); their joints go under the humanoid's names (`--humanoid-names`: the game finds a body's head, spine and arms by them). One body is many bodysuits, each in its own markings: a bodysuit's `Paint` (and dye) rides on its override (`override:<gltf>?index_texture_1=7&...`, `resolve_worn_models`), as a painted piece's does. The battle droid's twelve patterns (`index_texture_1`) are drawn in `index_color_2` over the body's `index_color_1`.

C-3PO's protocol droid skeleton is mapped onto Battlefront's soldier like the battle droid's (`retarget::protocol_droid_mapping`); it has no clavicles, so the aim turns its upper arms instead. The Jawa's is the human's.

R2-D2 (the rebuild's `GALAXIES_DROIDS`, `characters/swg_r2d2/`) can't take a soldier's clips, so it plays Galaxies' own astromech clips (`--swg-anim`, `astromech_<clip>`), sampled on its skeleton, the tool arms sliding in and out as they do there. `soldier.gd` drives it (`_pose_astromech`): standing still it stands on two legs; moving or crouched it drops its third leg and rolls on it, the fast roll above 3 m/s; firing, it puts out its power-charge arm, and its bolts leave the arm's tip (no weapon is drawn); hit, it rocks; killed, it powers down and tips over on its side. Seen from its eyes the camera is at its dome, which isn't drawn. Its hitbox is a soldier's, as every bodysuit's is.

### Left out

- **Nightsister** (one bicep) and **Singing Mountain Clan** (biceps and bracers): fragments of Force-user outfits. They wait with the Jedi decision.
- `armor_marine_backpack`: cosmetic only (no backpack slot).

## Rules

- **Classes are sidegrades, as weapon archetypes are.** Heavier armor protects more and moves slower; no class is better. Within a class, every full set has the same budget; sets differ in which damage types they resist and in a small perk of their own.
- **Species sets are how their species looks armored.** A Wookiee or Ithorian wearing armor of any class shows their own species' set of that class (a Wookiee in heavy armor looks like Kashyyykian Hunting armor), on the slots that set has. Gearing stays the same for every species, and Wookiees and Ithorians finally look armored. It goes piece by piece: each slot shows the species' piece of the class of what's worn there (or of what the Cosmetic Override has there), so mixed classes show mixed sets; other clothing, and a slot the species' sets don't have (a Wookiee's helmet), show nothing; their own clothing shows (Species clothing, above). Where a Galaxies piece leaves the wearer's skin showing (a `skin_body` surface: the Ceremonial leggings), it's drawn with the wearer's own skin.
- **Faction pieces** (the Rebel marine chest) and the bodysuits sell from their faction's quartermaster, for Faction Points. The **faction sets** are crafted instead: the Imperial quartermaster sells the blueprints of the Empire's three (Stormtrooper, Scout Trooper, Shock Trooper), the Rebel quartermaster those of the Rebels' two (Battle, Assault), each a whole set, for Faction Points, and neither sells the pieces ([CRAFTING.md](CRAFTING.md), The quartermaster). Galaxies has no Rebel light set in these files, and no clone set but the Katarn's model. The Katarn is not sold by any quartermaster: it's meant for its own questline or faction later (playnotes, 2026-11-26), so for now it's a gear vendor's, in neutral paint.
- **Crafted sets:** any armorsmith makes the three basics (Padded light, Bone medium, Chitin heavy: one of each class, since 2026-12-24); most others come from city quartermasters' blueprints, a whole set to a blueprint ([CRAFTING.md](CRAFTING.md), City quartermasters). Gear vendors and the bazaar's general store sell the basics. A new character can start in any of the three (the character creator's Starting Gear: [DESIGN.md](DESIGN.md), Character creation).
- **Composite, the endgame set (2026-12-24):** the heaviest plate, its blueprint (`bp_armor_composite`, Exalted) a rare drop and nothing else: from the level 65+ mercenaries and Nym's destroyer crews (1 in 3,300 to 7,700), and from every heroic's last boss (1 in 50; 1 in 200 at Echo Base). Those foes wear it and drop its chest, helmet and leggings too. Composite pieces cost twice what they did. Everyone else who wore it before wears Bounty Hunter armor now.
- **One item per model.** Crafted, quest, reinforced and insulated variants become Mk tiers and grades, as weapon variants did.
- **Any piece can be worn as a look:** owning it, you can put it in the Cosmetic Override, so you can wear Mandalorian looks over light-armor statistics.

## Paint ✅

A piece can come in paint schemes: Galaxies' own customization values for its model (palette colors, and a texture swap: a Katarn's plain or patterned plates). The catalog lists them by scheme, a faction's or `neutral`: `Paint = empire: index_color_1=1, index_color_2=5, index_texture_1=0`. An owned piece's scheme is in its `color_json` (`"paint":"empire"`); one with none, or one not listed, is drawn in its `neutral` scheme.

The Katarn is the only painted set: its Imperial, Rebel and neutral variants in Galaxies are one model with different values (each piece's own, from its variant's client data). One item: a gear vendor sells it in neutral paint, for Credits (no quartermaster sells it: it waits for its own questline or faction, which will hand out the Imperial and Rebel paints). A bot wears its faction's. Players have no faction of their own, so a piece keeps the paint it came in (repainting is for later: a Tailor's or Armorsmith's job).

How it gets drawn: the exporter reads a shader's texture swap (`TXTR`) and exports every choice, listing them in the model's `.colors.json` (`"swap"`); `resolve_worn_models` writes a painted piece's model as `<path>?<values>`, and the client draws it with those values. The contact sheet's "paint" page shows all three.

## Balance: the armor budget ✅

The sets were uneven (a full Stormtrooper kit gave 42% general mitigation, 18% more against lasers and 125 health; a full Ubese kit, 14% and 45 health). Now the budget fixes each class's full kit, and each slot gets its share by the full-kit weights (`defense_mark_weight`, renormalized over the eight worn slots: chest 2/7, leggings 1/5, helmet 1/7, boots 3/35, gloves, biceps, bracers and belt 1/14 each).

| Class | General mitigation | Typed resistance (spread as the set likes) | Health | Mobility |
|---|---|---|---|---|
| None | 0 | 0 | 0 | the Unarmored profession's perks |
| Light | 12% | 10% | +60 | run speed x1.02, stamina regeneration x1.05 |
| Medium | 20% | 12% | +100 | run speed x0.96 |
| Heavy | 28% | 15% | +140 | run speed x0.92, sprint x0.95 |

ASSUMPTION: these are a starting point, to be tuned in play (`armor_budget` in core). Mk tiers add health on top, on each piece's own Max Health line (bug report 204, [GEAR_SCALING.md](GEAR_SCALING.md)): its slot's Mk health weight (`mark_health_weight`: chest 0.15, leggings 0.11, helmet 0.08, boots 0.06, the four small slots 0.075 each; the Deflector Shield 0.30) x 0.1 a mark x its class's health before marks (light 460, medium 500, heavy 540), times its grade. A whole Standard kit of one class at Mk N has its class's health x (1 + 0.1 N). The armor weight that sets a heavy hitter's bonus reads the budget's health only, never Mk health.

A catalog armor item doesn't list its statistics: the loader gives it its slot's share of its class's budget. The item says only how its typed resistance is spread (`Resist = laser:0.6, ballistic:0.4`) and its one small perk, if any (a `Modifier`: a multiplier within 5%, or a little energy). The test `items_test` checks every piece (its Resist adds up, at most one perk) and that a whole Stormtrooper kit is the medium budget.

A set's identity is its typed resistance and that perk: Stormtrooper against lasers (a utility belt's energy), Composite against explosives, Padded against slugs, blades and spores, Bone against claws and slugs, Chitin against blades and blasts, sealed against acid, Ubese against electro and bio (a little more jump), Bounty Hunter a little of everything, Mandalorian a jump boost, Scout Trooper quieter footsteps (when there's a stealth system), and so on. A set's resistance follows its material too, and its recipe says what it's made of ([MATERIALS.md](MATERIALS.md), Recipes).

The three basics changed resistances with their classes (2026-12-25): Padded ballistic 0.4, melee 0.3, bio 0.3 (was ballistic and explosive 0.5 each); Bone melee 0.5, ballistic 0.3, bio 0.2 (was melee and bio 0.5); Chitin melee 0.4, explosive 0.3, bio 0.3 (was bio 0.7, electro 0.3).

## How we build them

### 1. One source of truth: the catalog names the Galaxies template ✅

As for weapons: each armor item names its Galaxies template (`Template = object/tangible/wearables/armor/ubese/shared_armor_ubese_jacket.iff`; biceps and bracers name both sides). `swgtool export-items` follows it to the model, exports the male and female versions with their colors and body-hiding data, and writes `armor/<set>/<piece>_{g}.gltf`. That replaced the hard-coded list of 58 pieces in the exporter (it exports them byte for byte the same). Galaxies names one gender's model; the other is the same name with `_m` and `_f` swapped.

### 2. A contact sheet for armor ✅

`game/tools/armor_sheet.gd`: every set worn whole by a human man and woman from the front and the back, a Wookiee and a Trandoshan (to check what they don't show), one image per set; the bodysuits and the clothing on sheets of their own.

### 3. The budget, then the sets

The class budgets and set identities first, rebalancing the four sets we have ✅; then light, medium and heavy sets ✅ (128 new items, and the pieces the first four sets were missing); then the species sets ✅ (30 pieces; the contact sheet's "species" page shows a Wookiee and an Ithorian in a light, a medium and a heavy set).

Each set's resistances and perk are in the catalog; ASSUMPTION: the ones not named above (Tantel laser and electro, Bone melee and bio, Mabari laser and ballistic with a little acceleration, Marine ballistic and laser, Katarn laser and explosive, the Marauders ballistic and laser, melee and ballistic, melee and ballistic, R.I.S. laser, electro and bio, the Rebel sets laser with ballistic or explosive, Shock Trooper explosive and laser). Scout Trooper boots make sprinting a little cheaper until there's stealth for quieter footsteps.
