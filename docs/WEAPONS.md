# Weapons

Every weapon model in Galaxies, sorted into our seven categories, and how we turn them into items. Gear rules (Mk tiers, grades, the 2x curve, ammo effects) are in [Design](DESIGN.md#weapons-and-loadouts); weapon professions are in [Professions](PROFESSIONS.md).

## The categories

| Category | Slot | Profession | Archetypes (handling from Battlefront II) |
|---|---|---|---|
| Sniper | Primary | Rifles | `sniper` |
| Rifle | Primary | Rifles | `rifle_auto`, `beam` |
| Carbine / shotgun | Primary | Carbines | `carbine_burst`, `scatter` |
| Heavy | Primary | Heavy Weapons | `heavy_launcher`, `beam_cannon`, `flamer` |
| Sidearm | Sidearm | Pistols | `pistol`, `scatter_pistol` |
| Melee | Sidearm if one-handed, primary if two-handed | Melee | `melee` (one-handed), `melee_2h` (two-handed) |
| Tactical | Secondary | Heavy Weapons | `grenade`, `placed` (mines and traps), `utility` (flare and tangle pistols) |

Melee goes by size, the same way shotguns do: knives, batons, one-handed swords and knucklers are sidearms; two-handed swords, axes and polearms are primaries.

Melee is held and swung on Galaxies' own melee animations (`swgtool export-species` adds them to every species; `game/rendering/soldier.gd` plays them), by the folder of the item's Galaxies template: `sword`, `knife` and `baton` use the one-handed sword set, `2h_sword` and `axe` the two-handed one, `polearm` the polearm one, and `special` (the knucklers) the unarmed one. Each has its ready stance, four swings taken in turn (sped up from Galaxies' 1-2 s clips) and a held block. The model is held as Galaxies modeled it, undoing the quarter turn `ModelForward` gives it for Battlefront's holds. With a melee weapon out the camera goes to third person, as Battlefront's melee heroes are: Galaxies' stances hold the weapon low and to the side, out of a first-person view. A weapon whose template isn't a Galaxies melee one (or a body exported before these clips) falls back to the pistol hold with a swung arm.

An empty primary or sidearm slot holds fists (`unarmed_weapon`): one-handed melee with nothing in the hands (model `none`), on the unarmed set, a knuckler's quick punches but weaker and shorter. They level Melee like any melee weapon. A real weapon comes first: it's what a character draws on spawning, what bots hold, and what a changed loadout switches to (`preferred_hand_slot`; the client's `_refresh_weapons`), and it routes the combat profession; fists route Melee only with no real weapon.

Any weapon can be stowed (Stow / Draw Weapon, default B): stowed, a character moves on Galaxies' empty-handed clips and can't fire, throw, reload or block until it draws again (the key, or picking a weapon). Others see it stowed (`MoveState::stowed`).

## The models

Galaxies has 409 weapon templates but only 166 models: variants (quest, Corsec, "noob", Lithitanium) reuse a base model. Leaving out creature attacks, turrets, droids and lightsabers, **133 models** remain. ✅ marks the ones already in our catalog.

Model names are the files under `appearance/` in the Galaxies archives. Where a gun has a `_combined` model, that is the complete gun with its scope and stock, and it's the one Galaxies itself uses.

### Sniper (6)

| Model | Galaxies names | Notes |
|---|---|---|
| `wp_rifle_dlt20` ✅ | DLT-20, DLT-20A, CDEF Rifle | In game as the DLT-20A Longblaster |
| `wp_rifle_tusken_s01` | Tusken Rifle, Lithitanium Rifle | Slug cycler rifle (ballistic) |
| `wp_rifle_adventurer` | Explosive Shell Sniper Rifle | Explosive rounds: small blast on hit |
| `wp_rifle_ld1_combined` | LD-1 Rifle | Scoped |
| `wp_rifle_trando_hunter` | Trandoshan Hunting Rifle | |
| `wp_carbine_dxr6_combined` | Tenloss DXR-6 Disruptor Rifle, DXR-6 Carbine | Disruptor: one heavy shot, long cooldown. Galaxies gates it behind counter-sniping |

### Rifle (14)

| Model | Galaxies names | Notes |
|---|---|---|
| `wp_rifle_t21_combined` ✅ | T-21 | Heavy repeating rifle (it carries a run-speed penalty) |
| `wp_rifle_laser` ✅ | Light Laser Rifle, Laser Rifle | |
| `wp_rifle_laser_combined` | Advanced Laser Rifle | Scoped version |
| `wp_rifle_bowcaster` ✅ | Light Bowcaster, Recon Bowcaster | Battlefront II has a bowcaster base (`wok_weap_inf_bowcaster`) |
| `wp_rifle_bowcaster_combined` | Assault Bowcaster | |
| `wp_rifle_dc15` | DC-15 Rifle | Clone Wars |
| `wp_rifle_berserker` | Berserker Rifle | Slugthrower (ballistic) |
| `wp_rifle_proton` | Proton Rifle | |
| `wp_rifle_jawa_ion` | Jawa Ion Rifle | Ion damage; strong against droids and vehicles |
| `wp_rifle_massassi_ink` | Massassi Ink Rifle | |
| `wp_rifle_ewok_crossbow` | Ewok Crossbow | Slow, heavy bolt |
| `wp_rifle_lightning_cannon` | Lightning Rifle, Light Lightning Cannon | `beam`: electro |
| `wp_rifle_beam_rifle` | Beam Rifle, Heavy Acid Rifle | `beam`: bio (acid) |
| `wp_pistol_spraystick` | Spraystick | Built as a shotgun (`scatter`): a short poison spray |

The E-11 rifle has no model of its own: Galaxies uses the carbine's model for it. Our E-11 keeps Battlefront's rifle handling (`rifle_auto`), as the soldier's standard weapon.

### Carbine / shotgun (20)

| Model | Galaxies names | Notes |
|---|---|---|
| `wp_carbine_e11` ✅ | E-11 Carbine, Enhanced E-11, Lithitanium Carbine | Our E-11 |
| `wp_carbine_e11_combined` | E-11 Mark II | Scoped and stocked |
| `wp_carbine_dh17` ✅ | DH-17 Carbine, CDEF Carbine | |
| `wp_carbine_dh17_black` | DH-17 Carbine (black) | A recolor; could be a faction or Mk look instead |
| `wp_carbine_dh17_snubnose` | DH-17 Short Carbine | |
| `wp_carbine_ee3_combined` ✅ | EE-3 | Burst |
| `wp_carbine_laser_combined` ✅ | Laser Carbine | |
| `wp_carbine_elite_combined` | Elite Carbine | |
| `wp_carbine_dc15` | DC-15 Carbine | Clone Wars |
| `wp_carbine_e5` | E-5 Carbine | Clone Wars droid blaster |
| `wp_carbine_geonosian` | Geonosian Carbine | |
| `wp_carbine_proton` | Proton Carbine | |
| `wp_carbine_wookiee_s01` | Wookiee Bowcaster Carbine | |
| `wp_carbine_alliance_needler` | Alliance Needler | |
| `wp_carbine_czerka_dart` | Czerka Dart Carbine | Darts: a natural poison or ammo-effect gun |
| `wp_carbine_bothan_bola` | Bothan Bola Carbine | Snares: slows instead of damage |
| `wp_carbine_slug_carbine_s01` | Nym's Slugthrower | **Shotgun**: ballistic slugs |
| `wp_carbine_underslung` | Underslung Carbine, Rotary Underslung | **Shotgun** or burst |
| `wp_rifle_sg82` ✅ | SG-82 | **Shotgun**, already our Sonic Scattergun (Galaxies calls it a sonic rifle) |
| `wp_rifle_geonosian_drill` | Geonosian Drill | A mining tool; a short-range shotgun-like oddity |

### Heavy (6)

| Model | Galaxies names | Notes |
|---|---|---|
| `wp_hvy_launcher` ✅ | Rocket Launcher | Our plain Rocket Launcher (`wp_heavy_shoulder_launcher`), the basic one since 2026-12-24, held in both hands as a rifle (its tube doesn't reach back over the shoulder: admin report 278); the PLX-1 (`wp_heavy_rocket_launcher`, Battlefront's clone launcher) is the Republic's, an Honored blueprint |
| `wp_hvy_beam_cannon` | Heavy Particle Beam Cannon | `beam`: pierces in a line |
| `wp_hvy_stun_cannon` | Lightning Beam Cannon | `beam`: electro, chains to nearby targets |
| `wp_hvy_acid_launcher` | Acid Stream Launcher | `flamer`-style stream, bio |
| `wp_rifle_flamer` | Flame Thrower, Plasma Flame Thrower | `flamer`: short cone, sets burning |
| `wp_pistol_launcher_pistol` | Launcher Pistol (three tiers) | Small homing rockets: a light heavy weapon, or a tactical item |

### Sidearm (30)

| Model | Galaxies names | Notes |
|---|---|---|
| `wp_pistol_dl44_combined` ✅ | DL-44 | |
| `wp_pistol_d18_combined` ✅ | D-18 | Also stands in for our DH-17 and ion pistols (wrong models) |
| `wp_pistol_scout_combined` ✅ | Scout Blaster | |
| `wp_pistol_scout` | Corsec Scout Blaster | |
| `wp_carbine_dh17_combined` | DH-17 Pistol | The real DH-17 pistol model, despite the file name |
| `wp_pistol_dl44_metal` | DL-44 Metal | |
| `wp_pistol_dl44_metal_combined` | DL-44 XT | |
| `wp_pistol_cdef` | CDEF Pistol | Galaxies' starter pistol |
| `wp_pistol_de10_combined` | DE-10 | |
| `wp_pistol_deathhammer_combined` | Death-Hammer | |
| `wp_pistol_dx2` | DX-2 | |
| `wp_pistol_fwg5` | FWG-5 | |
| `wp_pistol_intimidator` | Intimidator | |
| `wp_pistol_kyd21` | KYD-21 | |
| `wp_pistol_power5` | Power5 | |
| `wp_pistol_renegade_combined` | Renegade | |
| `wp_pistol_republic_blaster` | Republic Blaster | Naboo security |
| `wp_pistol_srcombat_combined` | SR Combat Pistol | |
| `wp_pistol_striker` | Striker | |
| `wp_pistol_alliance_disruptor` | Alliance Disruptor | Disruptor |
| `wp_pistol_ionstunner` | Ion Stunner | **Ion**: the right model for our ion pistol |
| `wp_pistol_jawa` | Jawa Ion Pistol | Ion |
| `wp_pistol_geonosian` | Geonosian Sonic Blaster | Sonic burst; Battlefront II has a sonic blaster base |
| `wp_pistol_scatter_pistol` | Scatter Pistol | **Scatter** at sidearm size |
| `wp_pistol_flechette` | Flechette Pistol | Bleed |
| `wp_pistol_flare` | Flare Pistol | Utility: a flare or marker |
| `wp_pistol_tangle` | Tangle Pistol | Utility: snare |
| `wp_pistol_trando_suppressor` | Trandoshan Suppressor | Stun |
| `wp_pistol_wookiee_s01` | Wookiee Pistol | |
| `wp_pistol_wookiee_bowcaster` | Wookiee Bowcaster Pistol | |

The Flare and Tangle pistols are utility items, so they come with tactical, not as sidearms.

### Melee (47)

**Sidearm (one-handed, 22):**

| Group | Models |
|---|---|
| Knives | `wp_mle_sword_vibroblade` ✅ (Vibroblade, Jagged Vibroblade), `wp_mle_knife_dagger`, `wp_mle_knife_stone` (Stone, Janta and Donkuwah knives), `wp_mle_knife_survival`, `wp_mle_knife_trando_skinner_blade` |
| Batons | `wp_mle_baton_stun` ✅, `wp_mle_baton_gaderiffi` (and its black-metal version) |
| One-handed swords and maces | `wp_mle_sword_s01` (Sword, Nyax Sword), `wp_mle_sword_s02` (Curved Sword), `wp_mle_sword_acid_sword`, `wp_mle_sword_junti_mace`, `wp_mle_sword_marauder`, `wp_mle_sword_massassi`, `wp_mle_sword_rantok`, `wp_mle_sword_rsf`, `wp_mle_sword_ryyk_blade`, `wp_sword_1h_wookiee_sword` |
| Knucklers | `wp_sp_vibroknuckler` ✅, `wp_sp_blacksun_knuckler`, `wp_sp_massassi_knuckler`, `wp_sp_blasterfist`, `wp_sword_1h_wookiee_knuckler` |

The Vibroknuckler is now a sidearm, by the size rule. The Naktra crystal knife (`wp_melee_knife_naktra_crystal`) has no name in Galaxies and isn't an item.

**Primary (two-handed, 25):**

| Group | Models |
|---|---|
| Two-handed swords | `wp_mle_2h_sword_s01` (Curved, Grooved), `wp_mle_2h_sword_s02` (Cleaver), `wp_mle_2h_sword_s03` (Scythe), `wp_mle_2h_sword_sith`, `wp_mle_2h_sword_kashyyk`, `wp_mle_2h_sword_blacksun_hack`, `wp_mle_2h_sword_maul_s01` (Power Hammer), `wp_mle_2h_sword_axe_s01` (Two-handed Axe, Gamorrean Battleaxe) |
| Axes | `wp_mle_axe_heavy_duty`, `wp_mle_axe_vibroax` |
| Polearms | `wp_mle_lance_vibrolance` ✅, `wp_mle_lance_s01` (Cryo Lance), `wp_mle_lance_shocklance`, `wp_mle_lance_electric_polearm`, `wp_mle_lance_controller` (Lance, Nightsister Lance), `wp_mle_lance_nightsister` (Energy Lance), `wp_mle_lance_kaminoan_greatstaff`, `wp_mle_lance_kashyyk_bladestick`, `wp_mle_lance_massassi`, `wp_mle_lance_vibroaxe` (Long Vibro Axe), `wp_mle_lance_trando_pike`, `wp_mle_lance_wookiee_polearm`, `wp_mle_lance_staff_metal_s01`, `wp_mle_lance_staff_wood_s01` (Janta, Wood), `wp_mle_lance_staff_wood_s02` (Combat Staff) |

The Cryo Lance and Shock Lance are natural homes for chilled and ionized effects on melee.

### Tactical (10, plus 6 scout traps)

| Model | Galaxies names | Notes |
|---|---|---|
| `wp_grenade_c22` ✅ | C22 and C12 Fragmentation Grenades | |
| `wp_grenade_glop` ✅ | Glop Grenade | |
| `wp_grenade_class_a` | Thermal Detonator, Zicx Bug Bomb | |
| `wp_grenade_imp_detonator` | Imperial Detonator | |
| `wp_grenade_7prg` | Proton Grenade | |
| `wp_grenade_ww41` | CryoBan Grenade | Chilled |
| `wp_mine_anti_vehicle` | Anti-Vehicle Mine | `placed` |
| `wp_mine_drx55` | DRX Mine | `placed` |
| `wp_mine_xg` | XG Mine | `placed` |
| `eqp_weapon_auto_laser_trap` | Auto Laser Trap | `placed`: a small turret |

Galaxies' scout traps have their own models too: `wp_grenade_flash_bomb`, `wp_grenade_noise_maker`, `wp_grenade_sonic_pulse`, `wp_grenade_tranquilizing_dart`, `wp_grenade_webber` and `wp_grenade_enraging_spur`. They wait for the scout rework. Other utility items, such as the Flare and Tangle pistols, are tactical for now. `wp_sp_ppack_bomb` has no template; it may make a detpack.

### Left out

- **Lightsabers:** 13 hilts as one-handed, two-handed and double-bladed (about 40 `.lsb` models). They come with [Player Jedi](JEDI.md).
- Creature attacks, turrets, droid and vehicle weapons: those belong to NPCs and vehicles, not items.

## Rules

- **Era:** Clone Wars weapons (DC-15, E-5) are in, available like any other. They're left over from the war.
- **Species weapons** (bowcasters, Wookiee pistols, the Trandoshan hunting rifle and pike) are locked to their species: `Species = wookiee` in the catalog. Only that species can equip one or fire it. In return a species weapon gets a bigger sidegrade budget (see Balance), so it's a little stronger than a common weapon of its archetype. NPCs aren't bound by this; a looted bowcaster can still be traded to a Wookiee.
- **Armor fits every species.** Every species wears every armor slot for its statistics. A Wookiee's or Ithorian's body doesn't show armor, and a Trandoshan's doesn't show gloves or boots; that's the cosmetic layer only. Their species traits are now small, like everyone else's.
- **Utility items** are tactical for now. Anything that was a scout's (traps, perhaps the flare) waits for the scout rework.

## Balance: the sidegrade budget

Within an archetype, weapons are different but not better. `sidegrade_score` (`core/include/swbfo/core/items.h`) turns a weapon's multipliers over its archetype into one number. The archetype itself scores 1.

**Battlefront II is the center.** An archetype is a real Battlefront II weapon, its numbers exactly (`default_archetype_weapon`, and the imported `.ini` where there is one): the automatic rifle is the Empire's E-11 (`imp_weap_inf_rifle`), the carbine the Rebels' A280 (`all_weap_inf_rifle`), and the sniper rifle, shotgun, pistol, rocket launcher and thermal detonator the Empire's; beams are the Republic's chaingun, flamers the Rebels' incinerator, mines Battlefront's landmine. So a Galaxies weapon scoring 1 is as strong as Battlefront's standard issue. `items_test` checks both ends: each archetype's numbers match the Battlefront weapon it names, and the four sides' standard issue (rifle, pistol, sniper rifle, shotgun, launcher, thermal detonator) scores within the same ±6% of its archetype (all of it is within 1%). Battlefront's award, hero and special unit weapons hit about as hard as standard issue, and each does something of its own instead ([Signatures](#signatures)); its other specialists' (the chaingun, the bowcaster and the like) are as they were there. Melee, the scatter pistol, utility shots, medpacks and jump packs have no Battlefront counterpart (lightsabers aside), so their numbers are our own.

| Term | Weight |
|---|---|
| Damage, rate of fire | in full (damage × rate) |
| Crits | their expected damage: 1 + chance × (multiplier − 1) |
| Spread, range | power −0.35 and 0.35 |
| Heat per shot | power −0.3 |
| Clip, reload time | power 0.15 and −0.15 |
| Headshot, Deflector Shield, armor, vehicle damage | power 0.25, 0.15, 0.15, 0.1 |
| Bolt velocity, swap time, aim speed | power 0.1, −0.05, 0.05 |
| Recoil | ÷ (1 + 0.1 × degrees) |
| An on-hit effect | × 1.1 |
| A carry penalty (run or sprint speed) | that speed to the power 1.5, so a slower weapon gets budget back |
| Melee reach, stagger | power 0.5 and 0.25, against the melee base |
| Melee arc, lunge, shield disruption | power 0.15 each, against the melee base |

Every weapon and ammo in the catalog must score within ±6% of its budget: 1, or 1.1 for a species weapon. `items_test` checks the whole catalog and prints each score. For example, the T-21 hits 1.42x as hard but fires at 0.78x, builds 1.15x the heat and slows its carrier to 0.94x run speed: 0.97.

## Ammo use

Nothing raises the ammunition a character carries: a stack holds 9,999 standard rounds or 99 heavy ones, a Battlefront load is its file's clips, a pouch its grenades. What used to raise it (the owner, 2026-12-27: "make all things like that a reduction of ammo use, like -10% can be every tenth shot doesnt consume an ammo charge") saves ammo instead, shown everywhere as **-N% ammo use** (`ammo_saving + 0.N`):

| Source | Ammo use |
|---|---|
| Corellian Munitions (holding Corellia, [Planet control](PLANET_CONTROL.md)) | -10% |
| Bandolier (Tactician 25 B), Ammo Webbing (medium armor 45 B) ([Perks](PERKS.md)) | -20%, -25% |
| Ubese Bandolier, Bounty Hunter Belt, Utility Belt | -25% |
| Stormtrooper Utility Belt, Marine Gloves | -20% |
| Backpacks: Travel Pack (and Ithorian) -25%, Military (and Ithorian) -15%, Bounty Hunter / Ithorian Hunter -20%, Marine -30%, Lok Revenant -20% ([Armor](ARMOR.md)) | -15% to -30% |
| Jewelry of Precision (Duralloy, Phrik, Corusca) | -4%, -5%, -6% |

- **Exact, not luck.** Each ammo charge a shot or throw spends adds the saving to the character's credit (`CombatState::ammo_credit`, thousandths); each whole charge of credit pays for one, which then isn't spent. -10% is exactly every tenth shot, -25% every fourth: 9 spent over 10 shots and 90 over 100. A scatter gun's pellets are a charge each. The credit is the character's, across every weapon, and it's kept over a respawn, so a pouch of four grenades at -20% gets its free one on the next pouch's first throw.
- **They add, up to half.** Savings add (-10% and -25%: -35%), at most -50% (`max_ammo_saving`): every other shot, so ammo still runs out. A grade doesn't scale them.
- **What it saves.** Every charge from ammo that runs out: a counted stack (a player's Std Ammo and special heavy slots), a Battlefront load in a match (its clips, a launcher's rockets), a tactical's pouch in a match (grenades, mines, wrist rockets, the Ewok's rocks). A free shot's round stays in the clip, so the HUD count doesn't drop. A clip refilled from no end (the open world's Battlefront guns, vehicles and turrets) and a gun on heat have nothing to save. A free tactical still takes its time to come out of the pouch.
- **Server-authoritative, predicted.** The saving is the loadout's (`ammo_saving_permille`: its weapons' and gear's modifiers, perks and effects being gear), the shared simulation spends it (`simulate_weapons`, `spend_ammo`), and the credit travels in the player's own state (protocol 165), so the client's count matches the server's.
- **Stacks from before.** A stack that grew past the standard under the old bonuses (to 2x) is kept as it is, never cut back, but no longer grows (`max_old_ammo_stack`).

`combat_test` (`test_ammo_saving`) checks every tenth free at -10% (9 of 10, 90 of 100), stacking (-35%: 65 of 100), the cap (-85% worn: 50 of 100), pellets, a counted stack, a clip with no end saving nothing, a pouch's credit kept over a respawn, and that what's carried is the base.

## Clips and reloads

Rifles, carbines, sniper rifles, shotguns, bowcasters and the award pistols have Battlefront II's clips and reload times (`RoundsPerClip`, `ReloadTime`): the rifles 50 rounds and 1.5 s, the sniper rifle 8 and 2 s, the shotgun 40 pellets (5 shots) and 1.75 s. Pistols, commando pistols, beams and the chaingun run on heat, as they do there (below). From 2026-12-03, while ammo was endless, until 2026-12-31 the clip guns were turned into heat guns too.

The rules are Battlefront II's, read out of its own code:

- **A reload starts by itself** when the clip is empty and the last shot's delay is over, or when ammo is picked up with the clip empty. The Reload key (R, X on a pad) starts one from a part-empty clip.
- **What's left in the clip goes back to the spare rounds** as the reload starts, so nothing is lost and the clip reads empty until it's done. It fills at the end, with what there is.
- **Put away, a reload waits.** Draw the gun again and it goes on where it was (`WeaponState::reload`). Tactical Swap's guns go on reloading holstered.
- **Rolling doesn't stop one.** Sprinting pauses it unless you have Combat Reload. ASSUMPTION: the sprint rule is ours; Battlefront II's wasn't found.
- **No zoom while the gun reloads.** The view zooms back in when it's done.
- **The reticle** (`bf2_hud.gd`, from Battlefront's own `player1reticule`): 30 ticks (`hud_clipbar_segment`) show what's left in the clip. Untouched for 6.03 s, the ring blinks for 1.02 s and fades in 0.5 s, and the next shot, reload or swap brings it back. Five red dots at the bottom show how much of a reload is left, or of the wait between a slow gun's shots (0.5 s or more). ASSUMPTION: the dots count down and the blink's rate; Battlefront's manual says only what they're for.

Ours on top of that:

- **Ammo.** A player's clips fill from the Std Ammo slot's stack. Bots, outlaws and Battlefront loadouts without a stack have no end of spare rounds, but still reload.
- **Backup power** (no standard rounds left, 80% damage) comes in clips too, and reloads as any other. A backup clip is a count under 0 in `WeaponState::rounds`.
- **What cuts heat grows a clip.** An item's `HeatMult`, its grade, a Heat Sink, Cryo ammo and a slice's `Heat` divide the clip (x0.8 heat: 25% more rounds), and `ClipMult` multiplies it (`scale_clip`), in whole shots, to at most 1.5x the stock clip (`max_heat_shots_gain`). Mk never changes it. `ReloadMult`, a slice's `Reload` and Last Stand change the reload time.
- **Heat perks on a clip.** Overclock reloads an emptied clip at once, every 20 s. Rhythm puts a shot back in the clip for each chained hit. Under Overwatch 3 of every 10 shots come from the spare rounds, and during Dead Man's Draw all of them. Deadeye and One Shot fill the clip. Cool Holster reloads a holstered pistol that has one. All of those rounds come out of what you carry.

`combat_test` checks the rules (`test_reloads`) and every clip in the catalog (`test_catalog_clips`).

| Clip | Standard | + Heat Sink | + Power Cell | Cap |
|---|---|---|---|---|
| E-11 | 50 | 63 | 65 (reload x1.15) | 75 |
| Shotgun | 40 (5 shots) | 48 (6) | 56 (7) | 56 (7) |
| Sniper rifle | 8 | 10 | 10 | 12 |

## Heat

Pistols, commando pistols, scatter pistols, beams and the chaingun run on heat, as in Battlefront II, and keep its `HeatPerShot`, `HeatRecoverRate` and `HeatThreshold`. Heat runs from 0 to 1. Each shot adds its heat per shot, and the gun cools at its recover rate every second, firing or not. At 1 it overheats and can't fire until it has cooled to its threshold. The server runs the same simulation as the client (`simulate_weapons`), so an overheated gun fires nothing however the trigger is held.

- **Net heat.** Firing non-stop, a gun cools a little between shots, so each shot really adds its heat less that (its net heat). Every heat cut (an item's `HeatMult`, a Heat Sink, Cryo ammo, its grade, a slice, Cool Running, Overwatch) multiplies the net heat, not the heat per shot. Until bug report 213 they cut the whole, which left some guns no net heat, so they never overheated.
- **The cap.** However it's cooled, a gun fires at most 1.5x its stock shots from cold before it overheats (`max_heat_shots_gain`, items.h): an item's `HeatMult`, its grade, `ClipMult`, its modules and ammo, its slice and its trainer perks all count toward it. Overwatch and Dead Man's Draw work on top while they last. Mk changes damage only, never heat. ASSUMPTION: 1.5x is our pick; the owner may move it.
- **A reload on a gun on heat.** Battlefront II's reload for a gun on heat is its overheat, so a reload change works on that (`apply_heat_recovery`, loadout.h). A reload time x0.8 cools the gun 1.25x as fast: an overheat clears in 0.8 of the time and it cools more between bursts. Its heat a shot rises to match, so it still fires as many shots from cold. That covers the Quick-Release Power Cell slice (Reload 0.8; a Master Slicer's 0.7), a Power Cell module's slower reload (ReloadMult 1.15: an overheat takes 15% longer to clear) and any trainer perk's lasting `reload`. Last Stand (reload x0.8 under 25% health) clears an overheat in 0.8 of the time while it lasts, on top of the caps. It doesn't speed the cooling between shots.
- **The rate cap.** On heat a gun keeps up at most 1.5x its stock rate (its recover rate over its heat a shot, `heat_rate_cap`). A quicker reload cools a gun at the cap only as much faster as the cap leaves room for, and never costs it shots from cold. The CDEF pistol, already at its shots cap, clears an overheat in 2.13 s with the slice (a Master Slicer's too), not 2.0 or 1.75.
- **Heat off.** A perk that takes heat off (Rhythm's 0.03 a hit, Deadeye's all of it, Overclock's vent) takes it off, but an overheated gun still fires again only at its threshold (bug report 213).
- **The tooltip** shows a gun on heat's shots from cold before it overheats and how long an overheat takes to clear, `Overheats after: 9 shots  (Recovers 2.5 s)`, and a gun with a clip `Clip: 50  (Reload 1.5 s)`. The item tooltip leaves slices out.
- **Ships' guns** have the same cap. A Weapon or Turret part's heat divides the stock gun's shots from cold, whatever the part's fire rate ([Ships](SHIPS.md), Heat).

`combat_test` (`test_heat_progression`) fires every gun on heat in the catalog for a minute at every grade, with two Heat Sinks or Power Cells, Cryo ammo, every lasting perk of its profession and a Master Slicer's slice (Overclocked Cycler, Long Coil or Quick-Release). It checks that the gun overheats, stays within the cap, and that Mk doesn't move heat, and prints the table.

| Shots from cold / shots a second over a minute | Standard | Exceptional | + Heat Sink | + 2 Heat Sinks, Cryo | + every perk, Long Coil |
|---|---|---|---|---|---|
| DL-44, Battlefront's pistol | 9 / 1.90 | 9 / 1.90 | 12 / 2.28 | 14 / 2.48 | 14 / 2.38 |
| Commando pistol | 9 / 2.83 | 10 / 3.10 | 12 / 3.40 | 14 / 3.90 | 14 / 3.72 |
| Beam rifle (its HeatMult 1.2) | 111 / 12.2 | 119 / 12.5 | 149 / 13.6 | 199 / 14.7 | 199 / 14.1 |

`test_heat_recovery` checks reload changes on the same guns (Standard, Mk I) and prints this table:

| Shots from cold, s to clear an overheat, shots a second over a minute | Plain | Quick-Release | Master Slicer's Quick-Release | Last Stand | Power Cell |
|---|---|---|---|---|---|
| DL-44, Battlefront's pistol | 9, 2.50 s, 1.90 | 9, 2.00 s, 2.25 | 9, 1.75 s, 2.40 | 9, 2.00 s, 2.25 | 12, 2.88 s, 2.08 |
| CDEF pistol (at its shots cap) | 14, 2.50 s, 2.48 | 14, 2.13 s, 2.58 (rate cap) | 14, 2.13 s, 2.58 (rate cap) | 14, 2.00 s, 2.80 | 14, 2.88 s, 2.30 |
| Beam rifle | 111, 3.20 s, 12.2 | 111, 2.56 s, 13.3 | 111, 2.24 s, 14.0 | 111, 2.56 s, 13.3 | 144, 3.68 s, 12.7 |

A Power Cell's clip (`ClipMult` 1.3) gives a gun on heat 30% more shots from cold, within the cap (a pistol's 9 to 12, the beam rifle's 111 to 144).

**Fire rates are Battlefront II's.** The simulation runs at 30 ticks a second. A gun's refire timer carries the part of a tick a shot came late by into the next shot (`count_down_refire` and `add_refire`, loadout.h), so every gun fires at exactly 1/ShotDelay on average (an item's `RateMult` in it, a salvo's shots SalvoDelay apart), each shot on the first tick at or after its time. A gun that's ready and not fired stops its timer at 0, so it banks nothing. At most one shot a tick: Battlefront's salvos with no delay between their shots (twin cannons fired together) fire a tick apart, and the time is made up on the next shot, so the rate still holds. Vehicles', starships' and turrets' weapons work the same, each on its own timer. Until bug report 213's follow-up the timer stopped at 0, so every delay was rounded up to whole ticks, plus one for an exact number of ticks: the 0.2 s rifles and pistols fired 4.3 a second for Battlefront's 5 (-14%), the 0.1 s commando and award pistols 7.5 for 10 (-25%), the chaingun 15 for 20 (-25%), the shotgun 0.97 for 1, the sniper rifle 1.2 for 1.25, the TIE fighter's cannons 10 for 12.3, and a `RateMult` that didn't reach the next tick did nothing. `combat_test` (`test_fire_rates`) fires every gun in the catalog and every vehicle's, starship's and turret's weapon for a minute and checks each is within 1% of its Battlefront II rate (all are within 0.1%). Damage per shot didn't change, so damage per second rose with the rate, for bots and NPCs too (trigger held: rifles and carbines +8 to 10% on average, up to +20%; pistols +19%, up to +33%; beams and flamers +33%; shotguns, scatter pistols and sniper rifles +2 to 3%; launchers unchanged). A gun on heat gains less over a minute, as it overheats sooner: rifles +6 to 8%, pistols +5%, shotguns and sniper rifles +2%, beams +0.5% (stock beams now overheat after 133 shots, Battlefront's number, not 295). Heat counts each shot's real time on the same timer (`full_rate_elapsed`), so the table above holds.

## How we build them

### 1. One source of truth: the catalog names the Galaxies template (done)

Each catalog weapon names its Galaxies object:

```ini
[item]
Id = wp_melee_vibrolance
Template = object/weapon/melee/polearm/shared_lance_vibrolance.iff
ModelForward = -y   ; a melee model standing along Y, laid along +Z with the guns
ModelMuzzle = front ; a model with no muzzle point: one is made at its front
```

`swgtool export-items <tre_dir> game/imported_assets` reads the catalog (`--catalog` to name another, `--only <id>` for one item). For each weapon it follows the template to the model Galaxies shows, the `_combined` one with scope and stock where there is one, and exports it to `weapons/<id>/<id>.gltf`. That path is the item's `Model` unless it names another. Adding a weapon is one catalog entry. It also exports the held props of [held_props.ini](../game/items/held_props.ini) (`--props` to name another): the scanner's survey tools and a datapad, things held that aren't items, to `props/<id>/<id>.gltf`.

This fixed the six guns that were exported without their scopes and stocks (T-21, EE-3, laser carbine, DL-44, D-18, scout blaster), and the DH-17 and ion pistols, which had been borrowing the D-18's model. The DLT-20A now uses the model Galaxies uses for it, `wp_rifle_dlt20`. Galaxies has no ion grenade, so ours shows as a glop grenade.

### 2. A contact sheet to check every model (done)

```
godot --path game --script res://tools/weapon_sheet.gd -- <output_prefix> [category | item id]...
```

It renders every catalog weapon in a soldier's hands, one image per category, six to a page, with a red ball on each gun's muzzle and the id underneath. Run it after adding weapons. (The first soldier on a page can be caught mid-pose; that's the sheet, not the weapon.)

### 3. One item per model, with variants as tiers

Galaxies' variants of one model (quest, Corsec, noob, Lithitanium, "light" or "heavy" versions) don't become separate items. They become Mk tiers and grades, or faction quartermaster stock. Recolors like the black DH-17 can be appearance options later. That keeps the catalog at about 130 weapons.

### 4. New archetypes only where handling really differs

Most weapons fit the archetypes we had. These handling styles didn't:

- **`beam`** (Rifles) and **`beam_cannon`** (Heavy Weapons): a near-instant stream that runs on heat, built on Battlefront II's chaingun (`rep_weap_inf_chaingun`: 20,000 m/s, 20 shots a second). The cannons hit harder and slow their carrier. Done.
- **`flamer`** (Heavy Weapons): Battlefront II's incinerator (`all_weap_inf_incinerator`). A pull pours 15 bursts of flame, 0.1 s apart, through a 10 m cone 45° wide, each hitting up to ten enemies in it for 30; 15 to a clip, 3 s to reload. The Galaxies flamers add their effect (the flamethrower burns, the acid launcher poisons) and slow their carrier. Done.
- **`scatter_pistol`** (Pistols): a shotgun's spread at sidearm size, on the pistol's heat instead of a clip. About a pistol's damage a second up close; five pellets that spread 5° and die out at 24 m. Battlefront II has none, so the numbers are our own. Done.
- **`melee_2h`** (Melee): two-handed swords, axes, hammers and polearms, a primary. A primary should outweigh a sidearm, so its swings are slower but hit harder: about a fifth more damage a second than one-handed `melee` (165 every 0.65 s against 115 every 0.55 s), 3.2 m of reach against 2.6, a 90° arc against 70, more stagger (0.5 against 0.35) and shield disruption (3 against 2.5), and a shorter lunge (4.5 m against 5). Done.
- **`placed`** (Heavy Weapons): a mine or trap, tossed a few meters from the tactical slot. It is Battlefront II's landmine (`com_weap_inf_landmine`): it arms 1.5 s after it comes to rest (ASSUMPTION: the game's files don't name its arming time), then goes off when an enemy (a soldier, creature or vehicle) comes within 1 m, and is gone, harmlessly, after 60 s. It kills outright: 8000, full within 4.5 m and nothing past 6.5, half again on vehicles. Three carried, 1.25 s apart. A trap (`TrapShots`, the Auto Laser Trap) covers 8 m and fires that many bolts at whoever comes near, 0.3 s apart, instead of exploding. Done.
- **`utility`** (Heavy Weapons): a tactical one-shot, three carried: a slow, lobbed bolt whose effect is the point. The Flare Pistol sets its target burning; the Tangle Pistol leaves it **tangled** (45% run speed and 60% sprint for 2.5 s, every hit). Done.

A grenade's or mine's `RangeMult` sizes its blast (its fuse or trigger, not its flight, decides where it goes off), and thrown or placed, it's drawn as its own Galaxies model. The Heavy Fragmentation Grenade has the wider blast its description promises (`RangeMult` 1.20, `DamageMult` 0.94).

The rest is the sidegrade multipliers we already have (including critical chance, swap speed, armor/shield multipliers, and light held modifiers on select melee blades), plus effects through `OnHit`, the same way ammo carries burning, chilled and ionized. The primaries added **poisoned** (bio, 8 a second for 4 s, 35% of hits) and **snared** (60% run speed for 2 s, 30% of hits). The sidearms added **bleeding** (ballistic, 6 a second for 5 s, 30% of hits) and **dazed** (70% run and sprint speed and no energy regained for 1.5 s, 25% of hits).

Still to come for these archetypes: their look. Beams and flames are drawn as bolts for now, and the particle beam doesn't pierce or the lightning cannon chain, as Galaxies' do.

### 5. Order of work

As planned in itemsideas: primaries, then sidearms, then tactical.

1. ~~**Exporter and catalog plumbing** (steps 1 and 2), fixing the existing weapons.~~ Done.
2. ~~**Primaries:** snipers (6), rifles (14), carbines and shotguns (20), heavy (6), and the `beam`, `beam_cannon` and `flamer` archetypes.~~ Done: 45 items (35 new), every one within budget. The black DH-17 (a recolor) and the DXR-6 carbine (the disruptor's model) aren't separate items. The laser carbine moved to carbine handling.
3. ~~**Sidearms:** pistols (30) and one-handed melee (22).~~ Done: 28 pistols (23 new) and 22 one-handed melee (19 new), every one within budget, and the `scatter_pistol` archetype. One-handed melee is balanced against the melee archetype as it is; two-handed melee may get its own, stronger archetype with step 4, since a primary should outweigh a sidearm.
4. ~~**Two-handed melee** (25).~~ Done: 25 items (24 new) on the new `melee_2h` archetype, every one within budget. The Vibrolance moved to it and was retuned (longer reach, a wider arc). Quest and recolor variants (the Grooved sword, the Gamorrean battleaxe, the Nightsister and Janta versions) aren't separate items. The Cryo Lance chills and the Shock Lance ionizes; the Executioner's Hack bleeds. The Trandoshan pike and Wookiee polearm are species weapons.
5. ~~**Tactical:** grenades (6), mines and the laser trap (4) with `placed`, and scout traps (6).~~ Done, but for the scout traps (they wait for the scout rework): the Thermal Detonator, Imperial Detonator, Proton Grenade and CryoBan Grenade (chilled); the DRX, XG and Anti-Vehicle mines and the Auto Laser Trap; and the Flare and Tangle pistols. 14 tactical items (10 new), every one within budget.

Mines and traps at rest can be dealt with: each has 200 health, as Battlefront's landmine does, so shots or a blast destroy it (a small, harmless burst). An enemy standing within 3 m (outside a mine's 1 m trigger, if they spot it) disarms it with the use button. A trap turns to face whoever it fires at. Bots put a mine down in front of themselves when an enemy is 10 to 30 m off, in their way, and fire a tactical shot straight at them; they don't throw from mid-roll any more (that's why a bot's grenade was sometimes lost).

How they're held: two-handed melee has its own animation set (`melee_2h`): the rifle's stance, the left hand on the haft, and the swing a slower chop from the chest. A tactical pistol (flare, tangle) is drawn and fired, held a moment in place of the weapon in hand; setting a mine down bends low, with the throw.

The scout traps still wait for the scout rework.

## Battlefront II's weapons

Every infantry weapon in Battlefront II is an item, built from the game's own numbers: lightsabers and Force powers aside (they come with [Player Jedi](JEDI.md)), and the officer's buffs, which are the Squad Leader's abilities. 111 items in `game/items/bf2_weapons.ini`, ids `wp_bf2_<side>_<weapon>`: the Republic's (19), the Separatists' (24), the Empire's (21), the Rebellion's (20), the natives' (Naboo's guards, Gungans, Ewoks, Wookiees, Tuskens and Jawas, the Gamorrean axe: 18) and the heroes' (9).

An item names its Battlefront weapon with `Bf2Base = <side>_weap_<name>` (the exported `.ini` in `game/imported_assets/items`, its statistics in full) or `Bf2Weapon` (the model only, where the numbers are ours: gadgets, placed mines, the Gamorrean axe), or says `Battlefront = yes` where Battlefront has it but not as a weapon (a class's jetpack, its numbers from the class: `gadget_weapon`). Such an item is **faithful**: it keeps Battlefront's numbers (but for the ones with [signatures](#signatures)), and the sidegrade budget doesn't apply to it (`ItemDef::battlefront`). `bf2tool export-weapon` writes the `.ini`s (`rebuild_imported_assets.py` runs it for every weapon).

What Battlefront's weapons brought that ours didn't have:

- **Bursts** (`SalvoCount`, `SalvoDelay`): one pull fires the salvo, that far apart. The award rifles fire three; Han's DL-44 two. Twin-linked vehicle guns now fire both barrels.
- **A press each** (`TriggerSingle`) and **a reload between** (`ReloadTime`) for a tactical: a wrist rocket fires one rocket a press, held or not, the next out of the pouch 2 s after it (all three left at once before, bug report 334); an Ewok's rock one every 0.5 s held.
- **Charging** (`MaxPressedTime`): held, the shot builds; let go, it fires. A charged spread fires more pellets (the bowcaster, 1 to 7), a charged mortar throws farther (40% to 100%), a charged cone hits harder.
- **Homing** (`LockOnRange`, `TurnRate`): a launcher's missile follows the enemy vehicle nearest its aim, within 5°. **Guided** missiles (Battlefront's "remote" rockets: the award launchers, Chewbacca's) follow the firer's aim instead (`Guided`, their speed in m/s).
- **Space targeting** (`core/src/server_targeting.cpp`, a starfighter's pilot, wherever it flies: a space battle, a ground battle's or a city battle's skies, since 2026-12-29):
  - Only an enemy craft in the air is ever locked, targeted or assisted onto: never a soldier, creature, ground vehicle, walker, turret or a landed or parked ship (the owner, 2026-12-29: "give starfighters the same assist wherever, but make sure that assist doesnt apply to anything on the ground"). In the open world, an enemy is a ship whose pilot you may fight (flagged for another side). A flyer's missiles without a `LockOnAngle` lock at once as a launcher's, but only on a craft in the air.
  - A starfighter's torpedoes and missiles lock as Battlefront's do. They lock on the enemy ship held within `LockOnAngle` (6°) of the guns' aim and within `LockOnRange` for `LockTime`: 3 s for torpedoes, 0.1 s for concussion missiles. Past `LockOffAngle` (10°) the lock is lost.
  - Only a locked shot homes; one fired unlocked flies straight. Over the ship being locked, the HUD shows Battlefront's rocket lock-on circle, shrinking and turning as the lock builds and red once locked.
  - **Lock Target** (Q, rebindable): a tap locks the enemy ship nearest the aim (within 30°), or the next one; holding it clears the lock. **Auto Target** (an option, on by default as at Battlefront's Normal difficulty) locks the first enemy ship you hit when none is locked.
  - The locked ship is bracketed, or pointed to from the screen's edge. It's kept within `TargetLockMaxDistanceLose` (25 km; the V-wing's 3.5 km).
  - Battlefront's lock-on panel (bottom right) shows the locked ship's type, its pilot, its health, its distance, and an arrow pointing its way (ahead is up).
  - Whoever is in a vehicle that an enemy missile homes on gets Battlefront's pulsing **Incoming Missile!**, with how far off the missile is. This works in ground battles too: a launcher's rocket homing on a tank sets it off.
  - The ship's torpedoes lock on the locked target first when it's in the cone.
  - **Bots** lock as players do, on craft in the air only. A bot after an enemy fighter fires its torpedoes or missiles only once they've locked (held in the cone for `LockTime`), so they home. At a capital ship's system it fires them straight in while it has any loaded. A bot driving a ground vehicle fires its second weapon (a tank's missiles, on the secondary button as a player's) at whatever's in a vehicle, and those home as a launcher's do.
  - **Aim assist** (`core/src/aim_assist.cpp`): a starfighter's lasers auto-aim as Battlefront's do, but they lead the target. When the guns' aim passes near an enemy ship, a bolt is sent to where it will meet that ship, allowing for the bolt's drop. Near means within the ship's radius plus 1° of reticle, times the weapon's `AutoAimSize`. The check is made both at the ship's middle and at that meeting point.
    - `AutoAimSize` is 1 where the weapon doesn't set it. The V-wing's and the tri-fighter's rapid cannons have 0.1.
    - The locked target is preferred; otherwise the ship nearest the aim. The ship the guns hold is the reticle's target: the reticle turns red over it, and its readout shows.
    - There's no sticky reticle: the ship isn't followed by your aim.
    - The client picks the ship from where it's drawn and draws its own bolts bent. The server checks the pick against where the shooter saw the ship (rewound, with 1.5× slack), then leads from where the ship is now.
    - **Aim Assist** is an option (Options, under Auto Target), on by default as at Battlefront's Normal difficulty. With it off, the client holds no ship, so no shot is bent.
    - Soldiers and ground vehicles have none.
- **Cones** (`ConeLength`, `ConeAngle`, `MaxTargets`): the Jawa and Imperial arccasters strike up to that many targets in front, in sight, at once, drawn as brief streaks. So are the flamethrowers: the incinerator, and with it every `flamer`, and Jango's and Boba's (their own: 20 lighter bursts to a pull, a quicker reload).
- **Wrist weapons** (`Model = none`): Jango's and Boba's flamethrowers and rockets show no gun in hand.

**Gadgets** go in the tactical slot, one archetype (`gadget`) whose `Gadget =` names what it does (`core::gadget_weapon`, Battlefront's numbers):

| Gadget | Use |
|---|---|
| `detpack` | Thrown; press again to set it off (1200, 0.5 to 3.5 m; ×2.5 on vehicles). Lies 60 s. |
| `timebomb` | Thrown, goes off after 5 s (1500, 3 to 6 m). One carried. |
| `turret` | Set down: a trap with 20 m reach, 100 a shot, 50 health, 60 s. |
| `drone` | Press to send it, again to blow it: it hovers 2 m up toward where its owner aims, fires on enemies within 32 m (60 a shot), and explodes (800). 100 health, 60 s. |
| `dispenser` | Drops a health or ammo pickup ahead (three carried). |
| `repair` | A beam on heat: mends, within 4 m ahead (anywhere on a vehicle's body), an allied vehicle, a command post's station, a droid companion, or a mine or turret, 100 a use, two uses a second. In the open world, where no one has a side, it mends the player's own vehicles and ships, a city battle's of their side, and those of players they couldn't fight. A ship's parts' extra hull is mended in proportion, so a ship is whole in its chassis's stock time (a 2250-health fighter from a quarter in about 8.5 s). Its Tactician experience is what it mends: 10 a 5 s of full mending, a part for topping off, none for holding it on nothing or on something whole (bug report 210). |
| `cloak` | Press to vanish, again to show. Drains 20 energy a second; firing breaks it. |
| `jetpack` | The jet trooper's (Battlefront's class keys, not a weapon there). A press lights it: 5 m/s up, with a jump on top from the ground (about 6 m on a tap), for a quarter of the tank, with at least 0.24 in it. Held in the air it hovers: gravity off, its rise or fall eased to a stop at 8 m/s² (about 7.4 m up from a held launch), flown at 1.5 times run speed (1.25 strafing) with an air acceleration of 30, 0.16 of the tank a second (4.7 s on a full one). Pressed again in the air, another launch. The tank refills 0.12 a second while it's off, faster with its grade and Mk (twice at Mk X). Falls hurt as ever (a hover down lands soft). |
| `hero_jetpack` | Jango's and Boba's, and the Mandalorian jetpack the Death Watch Bunker's Droid Engineer forge makes ([Dungeons](DUNGEONS.md), E7): the same, but 7 m/s up and 0.15 a second. |
| `dark_jumppack` | The dark trooper's: a press leaps the way its user is heading (ahead if still), 12.6 m/s on and 10.5 up (about 27 m, 5.6 m high), half the tank a leap (two on a full one), refilling 0.075 a second. Mid-leap it flies on unless steered. |

A jetpack in the tactical slot takes the back: the back slot's pack isn't shown while it's there ([Armor](ARMOR.md), Backpacks), and the Mandalorian jetpack shows its model on the back (its item's `Back`, a back prop in `game/items/held_props.ini`: Galaxies' jetpack model on the `spine3` bone, set by eye with `game/tools/pose_back.gd`), its flame coming from its two thrusters. The tank shows in the tactical slot's ring. Others see a burning jetpack's flame (Battlefront's `rep_sfx_jetpack`, every pack's) and hear its engine. Bots use them: a hover pack now and then in a fight (up and held there a moment, shooting down), up to a spot well above them, and to get unstuck; a jump pack to leap at someone 15 to 40 m off or on along a long way, never over a deadly edge. The roster's Jet Troopers carry the jet trooper's.

**Duplicates.** Where Galaxies and Battlefront share a weapon, Battlefront's wins: the E-11, DC-15, E-5 (now a rifle), DL-44, bowcaster, thermal detonator, Tusken rifle (now automatic, still ballistic), Geonosian pistol and the PLX-1 launcher keep their Galaxies ids (so nothing anyone owns changes) but take Battlefront's model and statistics.

### Signatures

Battlefront's award, hero and special unit weapons were far stronger than standard issue: the award and Jango's pistols did 1,500 damage a second against a pistol's 225, and an award rifle killed in one burst. Until 2026-12-30 ours did too. Now their damage a second is near their kind's standard issue: award and special unit weapons within about 10%, heroes' within about 20% (the owner, 2026-12-30: "bring them closer to our balance baseline of standard BF2 weapons while coming up with replacement bonuses that make them still unique and powerful"). Each has a **signature** instead, something it alone does.

| Weapon | Damage | Signature |
|---|---|---|
| Precision Pistols (the four sides') | 70, 3.5 a second: 245 a second (was 1,500) | **Quick Draw**: the first shot after it's drawn is a critical hit, once every 5 s |
| Jango's WESTAR-34 | 75, 3.6 a second: 270 (was 1,500) | **Refuel**: a kill refills a quarter of the jetpack's tank |
| Han's DL-44 | 80 twice a pull: 267 (was 667) | **Shoots First**: the opening pull on a target does 50% more, if they haven't hurt you in the last 10 s |
| Leia's Sporting Blaster | 135: 270 (was 600) | **Rallying Shot**: a headshot has your shield and those of allies within 15 m recharge 50% faster for 5 s (out of a match: your group's) |
| Royal Sporting Blaster | 125: 250 (was 600) | None: it's sold cheaply, and has its perfect aim and 500 m reach |
| Elite Rifles (the four sides'), Elite Wrist Blaster | 110 three times a pull: 363 (was 495) | **Focused Burst**: all three bolts of a burst on one target mark it for your side for 4 s |
| Boba's EE-3 | 120 three times a pull: 396 (was 495) | **Bounty Collected**: a kill restores 25% of the shield |
| Beam Rifles (the four sides') | 450 a shot: 300 (was 600: a body shot killed) | **Piercing Beam**: through whoever it hits, half damage to up to two behind |
| Droideka Twin Blasters | 55, 8 a second: 440 (was 640) | **Planted**: standing still for half a second, its spread is 0.4 times as wide; moving, 1.2 times what it was |
| Bulldog RLR | 70 and a 105 blast (was 100 and 150); the same as before to vehicles | **Concussion Rockets**: its blasts slow whoever they catch for 1.5 s |
| Flechette Shotguns (the four sides') | As it was: 496 | **Flechettes**: hits can leave their target bleeding |
| Guided launchers (the four sides') | Their side's standard launcher's: 500 and a 400 blast | **Steered Rocket**: at 45 m/s, wherever its firer aims |
| Chewbacca's launcher | The same | Steered too, and **Bowl Over**: a direct hit on an enemy's ground vehicle slows it to a quarter of its speed for 2 s, once every 8 s |

The guided launchers did 60 damage and had no blast until then. In Battlefront their rocket is a vehicle of its own, whose damage is its explosion's (500 within 22.5 m), and the export has none of that. Ours take their side's standard launcher's numbers.

On paper the Bulldog is still well over a rifle (530 a second), but it overheats soon: 211 kept up.

**How they work.** A `[signature]` in the item files has an `Id`, a `Name` and a `Description`, which the item's tooltip shows; an item names one with `Signature =`. With a `Trigger`, it's a triggered perk for that weapon's slot alone, whatever its owner has trained ([Perks](PERKS.md), Triggers), and shows by the HUD's perks when it fires. Without one, the item's own numbers do the work: `Pierces` and `PiercedDamage` (bodies a bolt goes on through, and its share of damage past each), `Guided`, `OnHit`. `signature_test` holds each weapon to its limit and tries each signature on a server. Bots with a Planted gun stand to fire it, 5 s at a time with 2 s of moving between: strafing as they do with any other, they never had its bonus (Clone Wars conquest, 24 battles each: droideka K/D 0.73 strafing, 1.53 standing; 1.39 before its damage came down).

**Where they're sold.** Each is a blueprint (see `docs/CRAFTING.md`): its faction's quartermaster, for faction points, standard issue at Friendly or Honored, award weapons at Revered (1200), heroes' at Exalted (2000). The natives' come from their towns (Moenia, Anchorhead, Mos Taike, the Dathomir trade outpost, the Ewok village), Naboo's guards' from the Royal Security Forces, Boba Fett's and the Gamorrean axe from Jabba, Han's DL-44 from Mos Eisley.
